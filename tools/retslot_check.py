#!/usr/bin/env python3
"""Offline check (T-688): can our compiled code crash on a 16-byte aligned move to an address that is not 16-aligned?

VS2010 x64 /O2 builds some functions that return a struct by value with aligned stores (movaps / movdqa ...) into the place
the CALLER handed over for the result (the return slot), and a caller only has to line that place up for the struct's own
members. This tool reads finished machine code; it compiles and runs nothing.

What it does
  1. Finds every function with an aligned 16-byte access to anything but a constant.
  2. Follows registers and stack slots through the function's branches and says which address each access uses: one of the
     function's own arguments (return slot or other), its own stack, a global, or a pointer read from memory.
  3. For each access through an argument it analyses every direct caller and works out the address passed, modulo 16. A caller
     that passes on its own argument becomes a function with the same need, and its callers are analysed in turn.
  A FAULT is a caller whose address is known and is not lined up. Everything the tool could not follow is counted and listed.

Usage
  retslot_check.py <x.dll> [--map x.map]          a linked file with its linker map
  retslot_check.py --objs a.obj b.obj ...         object files (laid out in memory the way a linker would)
  options: --jobs N (1..6, default 6)  --all (list the safe and the unfollowed cases too)
Exit 0 = no fault, 1 = at least one fault, 2 = bad input.
"""
import argparse
import bisect
import collections
import ctypes
import heapq
import os
import re
import struct
import sys
import time
from concurrent.futures import ProcessPoolExecutor

import capstone
from capstone import x86_const as X

# ---------------------------------------------------------------------------------------------------------------- names

# ...@@ <access letter, plus E and the const letter for a member> A <calling convention> ?A|?B <class kind> = returned by value
_FREE = re.compile(r"@@(?:Y|[CDKLST])A\?[AB][UVT]")
_MEMBER = re.compile(r"@@[ABEFIJMNQRUV]E[A-D]A\?[AB][UVT]")
_FUNCLET = re.compile(r"^\?(?:dtor|catch|filt|fin)\$")
HEAP = ("??2@YAPEAX_K@Z", "??_U@YAPEAX_K@Z", "malloc", "calloc", "realloc", "??2@YAPEAX_KAEBUnothrow_t@std@@@Z")
THIRD_PARTY = {"callbacks.obj", "compress.obj", "host.obj", "list.obj", "packet.obj", "peer.obj", "protocol.obj", "win32.obj",
               "buffer.obj", "hde32.obj", "hde64.obj", "hook.obj", "trampoline.obj"}      # ENet and MinHook


def slot_arg(name):
    """0 or 1 = which argument (rcx / rdx) is the return slot, None = the name does not say a struct is returned by value."""
    if name.startswith("??_C") or _FUNCLET.match(name):
        return None
    if _FREE.search(name):
        return 0
    if _MEMBER.search(name):
        return 1
    return None


def undecorate(name):
    try:
        buf = ctypes.create_string_buffer(4096)
        if ctypes.windll.dbghelp.UnDecorateSymbolName(name.encode(), buf, 4096, 0x1000):   # name only
            return buf.value.decode("latin-1")
    except (AttributeError, OSError):
        pass
    return name


# --------------------------------------------------------------------------------------------------------------- images

class Image(object):
    """Code and data at addresses, plus function names. segs: [(va, bytes, is_code)]"""

    def __init__(self, segs, names, base=0, third=None):
        self.segs = sorted(segs)
        self.names = names                 # va -> [mangled names]
        self.base = base
        self.third = third or set()        # addresses of third-party functions
        self.notes = []
        self.code = [(va, va + len(b)) for va, b, c in self.segs if c]
        self.starts = sorted(va for va in names if self.code_end(va))

    def code_end(self, va):
        """End of the code segment holding va, 0 when va is not code."""
        i = bisect.bisect_right(self.code, (va, 1 << 64)) - 1
        return self.code[i][1] if i >= 0 and va < self.code[i][1] else 0

    def name(self, va):
        n = self.names.get(va)
        return n[0] if n else "sub_%x" % va


class Reader(object):
    def __init__(self, segs):
        self.segs = segs
        self.lo = [s[0] for s in segs]

    def read(self, va, n):
        i = bisect.bisect_right(self.lo, va) - 1
        if i < 0:
            return b""
        s = self.segs[i]
        return s[1][va - s[0]:va - s[0] + n]


def load_pe(path, mappath):
    with open(path, "rb") as f:
        d = f.read()
    if d[:2] != b"MZ":
        raise ValueError("%s is not a DLL or EXE" % path)
    pe = struct.unpack_from("<I", d, 0x3C)[0]
    nsec = struct.unpack_from("<H", d, pe + 6)[0]
    stamp = struct.unpack_from("<I", d, pe + 8)[0]
    opt = struct.unpack_from("<H", d, pe + 20)[0]
    if struct.unpack_from("<H", d, pe + 24)[0] != 0x20B:
        raise ValueError("%s is not 64-bit" % path)
    base = struct.unpack_from("<Q", d, pe + 24 + 24)[0]
    segs, pdata = [], b""
    for i in range(nsec):
        o = pe + 24 + opt + 40 * i
        nm = d[o:o + 8].rstrip(b"\0")
        vs, va, rs, rp = struct.unpack_from("<IIII", d, o + 8)
        fl = struct.unpack_from("<I", d, o + 36)[0]
        body = d[rp:rp + min(rs, vs)]
        if nm == b".pdata":
            pdata = body
        else:
            segs.append((base + va, body, bool(fl & 0x20000000)))
    names, third = collections.defaultdict(list), set()
    rx = re.compile(r"^ [0-9a-f]{4}:[0-9a-f]{8}\s+(\S+)\s+([0-9a-f]{16}) (?:f)?\s*(?:i )?\s*(\S*)")
    with open(mappath, encoding="latin-1") as f:
        for line in f:
            if "Timestamp is" in line and int(line.split()[2], 16) != stamp:
                raise ValueError("the map does not belong to this file (its time stamp differs)")
            m = rx.match(line)
            if m:
                va = int(m.group(2), 16)
                if va < base + 0x1000:
                    continue
                names[va].append(m.group(1))
                if ":" in m.group(3) or m.group(3) in THIRD_PARTY:
                    third.add(va)
    img = Image(segs, names, base, third)
    # functions the map does not name: .pdata entries at no named start (chained pieces belong to their parent)
    have, extra, rd = set(img.starts), 0, Reader(img.segs)
    for o in range(0, len(pdata) - 11, 12):
        b, e, u = struct.unpack_from("<III", pdata, o)
        if b and base + b not in have and not u & 1:
            fl = rd.read(base + u, 1)
            if fl and not (fl[0] >> 3) & 4:
                names[base + b].append("sub_%x" % (base + b))
                extra += 1
    if extra:
        img = Image(segs, names, base, third)
        img.notes.append("%d functions have no name in the map (checked as sub_...)" % extra)
    return img


def load_objs(paths):
    """A small linker: keeps the first copy of each shared inline function, places the sections, fills in the addresses."""
    objs, ext, names = [], {}, collections.defaultdict(list)
    nextva, dup = 0x10000, 0
    for path in paths:
        with open(path, "rb") as f:
            d = f.read()
        big = d[:4] == b"\0\0\xff\xff"
        if big:
            mach = struct.unpack_from("<H", d, 6)[0]
            nsec, symoff, nsym = struct.unpack_from("<III", d, 44)
            sec0, ssz = 56, 20
        else:
            mach, nsec, _, symoff, nsym, opt, _ = struct.unpack_from("<HHIIIHH", d, 0)
            sec0, ssz = 20 + opt, 18
        if mach != 0x8664:
            raise ValueError("%s is not a 64-bit object with real code (a /GL object?)" % path)
        strs = symoff + nsym * ssz
        secs = []
        for i in range(nsec):
            o = sec0 + 40 * i
            nm = d[o:o + 8].rstrip(b"\0").decode("latin-1")
            rs, rp, relp, _, nrel, _, fl = struct.unpack_from("<IIIIHHI", d, o + 16)
            if fl & 0x01000000 and nrel == 0xFFFF:
                nrel = struct.unpack_from("<I", d, relp)[0]
            secs.append((nm, rs, rp, relp, nrel, fl))
        syms, sel, leader = {}, {}, {}
        i = 0
        while i < nsym:
            o = symoff + i * ssz
            if d[o:o + 4] == b"\0\0\0\0":
                so = strs + struct.unpack_from("<I", d, o + 4)[0]
                nm = d[so:d.index(b"\0", so)].decode("latin-1")
            else:
                nm = d[o:o + 8].rstrip(b"\0").decode("latin-1")
            val, sc = struct.unpack_from("<Ii" if big else "<Ih", d, o + 8)
            typ, cls, aux = struct.unpack_from("<HBB", d, o + (16 if big else 14))
            syms[i] = (nm, val, sc, typ, cls)
            if cls == 3 and aux and val == 0 and sc > 0 and secs[sc - 1][5] & 0x1000 and sc not in sel:
                num, s = struct.unpack_from("<HB", d, o + ssz + 12)
                if big:
                    num |= struct.unpack_from("<H", d, o + ssz + 16)[0] << 16
                sel[sc] = (s, num)
            elif cls == 2 and sc in sel and sc not in leader:
                leader[sc] = nm
            i += 1 + aux
        keep = {}

        def kept(sc, depth=0):
            if sc not in keep:
                s = sel.get(sc)
                if s and s[0] == 5 and depth < 8 and 0 < s[1] <= nsec and s[1] != sc:
                    keep[sc] = kept(s[1], depth + 1)
                else:
                    keep[sc] = not (s and leader.get(sc) in ext)
            return keep[sc]
        place = {}
        for sc in range(1, nsec + 1):
            nm, rs, rp, relp, nrel, fl = secs[sc - 1]
            if nm.startswith((".debug", ".drectve", ".pdata", ".xdata")) or not rs or fl & 0x800:
                continue
            if not kept(sc):
                dup += 1 if fl & 0x20 else 0
                continue
            al = 1 << max(((fl >> 20) & 15) - 1, 0)
            nextva = (nextva + al - 1) & -al
            place[sc] = nextva
            nextva += rs
        for nm, val, sc, typ, cls in syms.values():
            if sc in place:
                if cls == 2 and nm not in ext:
                    ext[nm] = place[sc] + val
                if typ == 0x20 and secs[sc - 1][5] & 0x20:
                    names[place[sc] + val].append(nm)
        objs.append((d, secs, syms, place))
    nextva = (nextva + 0xFFFF) & ~0xFFFF
    segs = []
    for d, secs, syms, place in objs:
        for sc, va in place.items():
            nm, rs, rp, relp, nrel, fl = secs[sc - 1]
            body = bytearray(d[rp:rp + rs]) if rp and not fl & 0x80 else bytearray(rs)
            for k in range(1 if fl & 0x01000000 else 0, nrel):
                off, si, t = struct.unpack_from("<IIH", d, relp + 10 * k)
                n, val, ssc, typ, cls = syms[si]
                if ssc in place:
                    tgt = place[ssc] + val
                elif n == "__ImageBase":
                    tgt = 0
                else:
                    if n not in ext:
                        ext[n] = nextva
                        names[nextva].append(n)
                        nextva += 16
                    tgt = ext[n]
                if 4 <= t <= 9:
                    x = struct.unpack_from("<i", body, off)[0]
                    struct.pack_into("<i", body, off, x + tgt - (va + off + t))
                elif t == 1:
                    x = struct.unpack_from("<Q", body, off)[0]
                    struct.pack_into("<Q", body, off, (x + tgt) & 0xFFFFFFFFFFFFFFFF)
                elif t in (2, 3):
                    x = struct.unpack_from("<I", body, off)[0]
                    struct.pack_into("<I", body, off, (x + tgt) & 0xFFFFFFFF)
            segs.append((va, bytes(body), bool(fl & 0x20)))
    out = []                                 # neighbouring sections of one kind become one segment, gaps filled with int3
    for va, b, c in sorted(segs):
        gap = va - (out[-1][0] + len(out[-1][1])) if out else -1
        if out and out[-1][2] == c and 0 <= gap < 64:
            out[-1][1].extend(b"\xCC" * gap + b)
        else:
            out.append([va, bytearray(b), c])
    img = Image([(va, bytes(b), c) for va, b, c in out], names)
    img.notes.append("%d further copies of shared inline functions were not checked (the first copy was)" % dup)
    return img


# ----------------------------------------------------------------------------------------------- following the registers
#
# A value is None (nothing known) or (base, off, m): base + off. m == 0: off is exact; otherwise off is known modulo m.
# Bases: 's' = rsp at entry (8 modulo 16), 'k' = zero (a plain number), ('a', i) = argument i as handed in,
# ('v', address, why) = whatever the instruction at that address produced.

def norm(base, off, m):
    if m:
        off %= m
        if m == 1 and base == "k":
            return None
    return (base, off, m)


def add(v, off):
    return None if v is None else norm(v[0], v[1] + off, v[2])


def add2(a, b):
    for p, q in ((a, b), (b, a)):
        if q is not None and q[0] == "k":
            if p is None:
                return None
            m = min(p[2] or 16, q[2] or 16) if (p[2] or q[2]) else 0
            return norm(p[0], p[1] + q[1], m)
    for p, q in ((a, b), (b, a)):
        if p is not None and p[0][0] != "v" and (q is None or q[0][0] == "v"):
            return (p[0], 0, 1)              # an argument or the stack plus an unknown amount
    return None


def scale(v, k):
    """v * k as a plain number."""
    if v is not None and v[0] == "k":
        return norm("k", v[1] * k, min(v[2] * abs(k), 16) if v[2] else 0) if k else ("k", 0, 0)
    low = k & -k
    return ("k", 0, min(low, 16)) if low > 1 else None


def residue(v):
    """(address modulo m, m) for the part that is known without the caller, or None."""
    if v is None:
        return None
    m = v[2] or 16
    if v[0] == "s":
        return ((v[1] + 8) % m, m)
    if v[0] == "k":
        return (v[1] % m, m)
    return None


def join(a, b):
    if a == b:
        return a
    if a is None or b is None:
        return None
    if a[0] != b[0]:
        ra, rb = residue(a), residue(b)
        if ra is None or rb is None:
            return None
        a, b = ("k", ra[0], ra[1]), ("k", rb[0], rb[1])
    m = min(a[2] or 16, b[2] or 16)
    diff = (a[1] - b[1]) % 16
    if diff:
        m = min(m, diff & -diff)
    return norm(a[0], a[1], m)


# named 16-byte by the disassembler but needing no lining up: the unaligned moves, and the one-number compares (they read 4 or 8)
UNALIGNED = {"movups", "movdqu", "movupd", "lddqu", "comisd", "comiss", "ucomisd", "ucomiss"}
VOLATILE = ("rax", "rcx", "rdx", "r8", "r9", "r10", "r11")
ARGREG = ("rcx", "rdx", "r8", "r9")
_R64 = {}
for _n in ("ax", "bx", "cx", "dx", "si", "di", "bp", "sp"):
    for _s in ("r" + _n, "e" + _n, _n, _n[0] + "l" if _n[1] == "x" else _n + "l", _n[0] + "h" if _n[1] == "x" else _n):
        _R64[_s] = "r" + _n
for _i in range(8, 16):
    for _s in ("", "d", "w", "b"):
        _R64["r%d%s" % (_i, _s)] = "r%d" % _i


class Analyzer(object):
    def __init__(self, segs, starts, code, base, facts):
        self.rd = Reader(segs)
        self.starts, self.code, self.base = starts, code, base
        self.f = facts                       # see make_facts
        self.md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
        self.md.detail = True
        self.regs = {}
        self.funclet = False

    def reg(self, r):
        if r not in self.regs:
            self.regs[r] = _R64.get(self.md.reg_name(r)) if r else None
        return self.regs[r]

    def bounds(self, start):
        i = bisect.bisect_right(self.starts, start)
        hi = self.code[bisect.bisect_right(self.code, (start, 1 << 64)) - 1][1]
        return min(self.starts[i], hi) if i < len(self.starts) else hi

    def block(self, va, end, cache):
        """Instructions from va to the next branch: (address, next address, name, operands, registers written)."""
        if va in cache:
            return cache[va]
        out, pos, done = [], va, False
        while not done and pos < end:
            got = False
            for ins in self.md.disasm(self.rd.read(pos, min(end - pos, 400)), pos):
                got = True
                pos = ins.address + ins.size
                ops = []
                for o in ins.operands:
                    if o.type == X.X86_OP_REG:
                        ops.append(("r", self.reg(o.reg), o.size))
                    elif o.type == X.X86_OP_IMM:
                        ops.append(("i", o.imm, o.size))
                    else:
                        rip = o.mem.base == X.X86_REG_RIP
                        ops.append(("m", "rip" if rip else self.reg(o.mem.base), self.reg(o.mem.index), o.mem.scale,
                                    o.mem.disp + pos if rip else o.mem.disp, o.size, o.access))
                mn = ins.mnemonic
                out.append((ins.address, pos, mn, ops, [w for w in (self.reg(r) for r in ins.regs_access()[1]) if w]))
                if mn[0] == "j" or mn in ("ret", "int3", "ud2") or mn.startswith("loop"):
                    done = True
                    break
            if not got:
                out.append((pos, pos + 1, "(bad)", [], []))
                break
        cache[va] = out
        return out

    @staticmethod
    def addr(st, op):
        _, b, idx, sc, disp, _, _ = op
        if b == "rip":
            return ("k", disp, 0)
        v = st.get(b) if b else ("k", 0, 0)
        if idx:
            iv = st.get(idx)
            v = add2(v, iv if sc == 1 else scale(iv, sc))
        return add(v, disp)

    def load(self, st, v, site):
        """The 8-byte value at address v."""
        if v is not None and v[0] == "s" and not v[2]:
            if v[1] in st:
                got = st[v[1]]
                if got is not None:
                    return got
            elif v[1] >= 0x28 and v[1] % 8 == 0 and not self.funclet:
                return (("a", (v[1] - 8) // 8), 0, 0)
        return (("v", site, "pointer read from memory"), 0, 0)

    def store(self, st, op, val):
        v = self.addr(st, op)
        if v is not None and v[0] == "s" and not v[2]:
            for k in range(v[1] - 7, v[1] + max(op[5], 1)):
                if k in st or k >= 0x28 and k % 8 == 0:
                    st[k] = None
            if op[5] == 8:
                st[v[1]] = val

    def args(self, st, extra):
        """What the call hands over: rcx, rdx, r8, r9 and the next four on the stack."""
        out = [st.get(r) for r in ARGREG]
        sp = st.get("rsp")
        for i in range(4):
            v = self.load(st, add(sp, extra + 0x20 + 8 * i), 0) if sp is not None and not sp[2] else None
            out.append(None if v is not None and v[0] == ("v", 0, "pointer read from memory") else v)
        return out

    def step(self, st, ins, rec):
        a, nxt, mn, ops, wr = ins
        n = len(ops)
        if rec is not None and mn not in UNALIGNED and mn[0] != "v" and mn != "lea":
            for i, o in enumerate(ops):
                if o[0] == "m" and o[5] == 16:
                    rec["access"].append((a, mn, i == 0 and bool(o[6] & capstone.CS_AC_WRITE), self.addr(st, o)))
        if mn == "call":
            tgt = None
            if ops[0][0] == "i":
                tgt = ops[0][1]
            elif ops[0][0] == "m" and ops[0][1] == "rip":
                tgt = ops[0][4]
            if rec is not None:
                rec["calls"].append((a, tgt, self.args(st, 0)))
            if tgt in self.f["chkstk"]:
                return
            rv = (("v", a, "result of a call"), 0, 0)
            if tgt in self.f["heap"]:
                rv = ("k", 0, 16)            # the C library's heap lines blocks up for 16 on x64
            elif tgt in self.f["slot0"]:
                rv = st.get("rcx")
            elif tgt in self.f["slot1"]:
                rv = st.get("rdx")
            for r in ARGREG:                 # a variable whose own address goes to the callee may be changed by it
                v = st.get(r)
                if v is not None and v[0] == "s" and not v[2]:
                    st[v[1]] = None
            for r in VOLATILE:
                st[r] = None
            st["rax"] = rv
            return
        if n == 0:
            for w in wr:
                st[w] = None
            return
        d, s = ops[0], ops[1] if n > 1 else None
        if mn in ("mov", "movabs"):
            if d[0] == "m":
                self.store(st, d, st.get(s[1]) if s[0] == "r" and s[2] == 8 else None)
            elif d[1]:
                if s[0] == "i" and d[2] >= 4:
                    st[d[1]] = ("k", s[1] & 0xFFFFFFFF if d[2] == 4 else s[1], 0)
                elif d[2] == 8 and s[0] == "r":
                    st[d[1]] = st.get(s[1])
                elif d[2] == 8 and s[0] == "m":
                    st[d[1]] = self.load(st, self.addr(st, s), a)
                else:
                    st[d[1]] = None
            return
        if mn == "lea":
            st[d[1]] = self.addr(st, s) if d[2] == 8 else None
            return
        if mn == "push":
            sp = st["rsp"] = add(st.get("rsp"), -8)
            if sp is not None and not sp[2]:
                st[sp[1]] = st.get(d[1]) if d[0] == "r" else None
            return
        if mn == "pop":
            sp = st.get("rsp")
            if d[0] == "r":
                st[d[1]] = st.get(sp[1]) if sp is not None and not sp[2] else None
            st["rsp"] = add(sp, 8)
            return
        if mn == "xor" and d == s and d[0] == "r" and d[1]:
            st[d[1]] = ("k", 0, 0)
            return
        if d[0] == "r" and d[1] and d[2] == 8:
            v = st.get(d[1])
            if mn in ("add", "sub"):
                if s[0] == "i":
                    st[d[1]] = add(v, s[1] if mn == "add" else -s[1])
                else:
                    w = st.get(s[1]) if s[0] == "r" else None
                    if mn == "sub":
                        w = norm("k", -w[1], w[2]) if w is not None and w[0] == "k" else None
                        if v is not None and v[0] == "k" and w is None:
                            v = None
                    st[d[1]] = add2(v, w)
                return
            if mn == "and" and s[0] == "i":
                low = s[1] & 0xF
                st[d[1]] = None if low & 1 else ("k", 0, low & -low if low else 16)
                return
            if mn == "shl" and s and s[0] == "i":
                st[d[1]] = scale(v, 1 << min(s[1], 8))
                return
            if mn.startswith("cmov"):
                st[d[1]] = join(v, st.get(s[1]) if s[0] == "r" else None)
                return
            if mn in ("inc", "dec"):
                st[d[1]] = add(v, 1 if mn == "inc" else -1)
                return
            if mn == "imul" and n == 3 and ops[2][0] == "i":
                st[d[1]] = scale(st.get(s[1]) if s[0] == "r" else None, ops[2][1])
                return
        for w in wr:
            st[w] = None
        if d[0] == "m" and mn not in ("cmp", "test"):
            self.store(st, d, None)

    def tables(self, start, end, cache):
        """Targets of the switch tables this function reads (4-byte entries, relative to the file's start)."""
        out = set()
        for blk in list(cache.values()):
            for a, nxt, mn, ops, wr in blk:
                if mn not in ("mov", "movsxd"):
                    continue
                o = ops[-1]
                t = self.base + o[4] if o[0] == "m" and o[3] == 4 and o[1] != "rip" else 0
                if start < t < end:
                    body = self.rd.read(t, min(end - t, 16384))
                    for (x,) in struct.iter_unpack("<I", body[:len(body) & ~3]):
                        if not start <= self.base + x < end:
                            break
                        out.add(self.base + x)
        return out

    def run(self, start):
        end = self.bounds(start)
        cache, instate, work, indirect = {}, {}, [], []
        self.funclet = start in self.f["funclet"]
        st = {"rsp": ("s", 0, 0)}
        if self.funclet:
            st["rdx"] = ("k", 0, 16)         # the parent's stack frame, always lined up for 16
        else:
            for i, r in enumerate(ARGREG):
                st[r] = (("a", i), 0, 0)
        count = [0]

        def flow(to, cur):
            old = instate.get(to)
            if old is None:
                instate[to] = dict(cur)
                heapq.heappush(work, to)
                return
            new, changed = {}, False
            for k, o in old.items():
                j = join(o, cur.get(k)) if o is not None else None
                new[k] = j
                changed |= j != o
            for k in cur:                    # written on one way in only: nothing is known
                if k not in old:
                    new[k] = None
                    changed = True
            if changed:
                instate[to] = new
                heapq.heappush(work, to)

        def drain():
            while work and count[0] < 3000000:
                va = heapq.heappop(work)     # lowest address first: most ways into a block are known before it is followed
                while work and work[0] == va:
                    heapq.heappop(work)
                cur = dict(instate[va])
                blk = self.block(va, end, cache)
                count[0] += len(blk)
                for ins in blk:
                    self.step(cur, ins, None)
                a, nxt, mn, ops, wr = blk[-1]
                if mn[0] == "j" or mn.startswith("loop"):
                    if ops[0][0] == "i":
                        if start <= ops[0][1] < end:
                            flow(ops[0][1], cur)
                    elif ops[0][0] == "r":
                        indirect.append(cur)
                    if mn != "jmp":
                        flow(nxt, cur)
                elif mn not in ("ret", "int3", "ud2", "(bad)") and nxt < end:
                    flow(nxt, cur)

        def settle():
            drain()
            seen = -1
            while indirect and len(cache) != seen:
                seen = len(cache)
                tg = self.tables(start, end, cache)
                for cur in list(indirect):
                    for t in tg:
                        flow(t, cur)
                drain()

        flow(start, st)
        settle()
        for r in sorted(self.f["resume"].get(start, ())):    # where a catch block comes back to: same stack depth, rest unknown
            if r not in instate:
                deep = [s["rsp"] for s in instate.values() if s.get("rsp") and s["rsp"][0] == "s" and not s["rsp"][2]]
                bp = {s["rbp"] for s in instate.values() if s.get("rbp") and s["rbp"][0] == "s"}
                back = {0x28 + 8 * i: None for i in range(16)}
                back["rsp"] = min(deep, key=lambda v: v[1]) if deep else None
                back["rbp"] = bp.pop() if len(bp) == 1 else None
                flow(r, back)
                settle()
        rec = {"access": [], "calls": [], "seen": {}, "gaveup": count[0] >= 3000000}
        for va, s in instate.items():
            if va not in cache:
                continue
            cur = dict(s)
            for ins in cache[va]:
                rec["seen"][ins[0]] = ins[1]
                self.step(cur, ins, rec)
            a, nxt, mn, ops, wr = cache[va][-1]
            if mn[0] == "j" and ops[0][0] == "i" and not start < ops[0][1] < end:
                rec["calls"].append((a, ops[0][1], self.args(cur, 8)))
        return rec


# -------------------------------------------------------------------------------------------------- work split and verdict

_an = None


def _init(segs, starts, code, base, facts):
    global _an
    _an = Analyzer(segs, starts, code, base, facts)


def _merge(vals):
    """One instruction can sit in several overlapping blocks: keep what holds in all of them."""
    out = vals[0]
    for v in vals[1:]:
        out = join(out, v)
    return out


def _one(job):
    """job = (function, code addresses expected in it, call targets of interest) -> (function, accesses, calls, missed, error)"""
    start, sites, targets = job
    try:
        r = _an.run(start)
    except Exception as e:                   # counted in the report, never dropped
        return start, [], [], [], "%s: %s" % (type(e).__name__, e)
    acc, calls = collections.defaultdict(list), collections.defaultdict(list)
    for a, mn, wr, v in r["access"]:
        acc[(a, mn, wr)].append(v)
    for a, t, args in r["calls"]:
        if t in targets:
            calls[(a, t)].append(args)
    seen = r["seen"]                         # address -> end; a look-alike inside a decoded instruction is just its bytes
    missed = [s for s in sites if s not in seen and not any(seen.get(s - k, 0) > s for k in range(1, 15))]
    return (start, [k + (_merge(v),) for k, v in acc.items()],
            [k + ([_merge(c) for c in zip(*v)],) for k, v in calls.items()], missed, "too many steps" if r["gaveup"] else None)


# aligned moves and packed arithmetic with a memory operand
_SSE = re.compile(
    rb"(?:\x66[\x40-\x4f]?\x0f[\x28\x29\x2b\x51\x54-\x59\x5c-\x5f\x60-\x6d\x6f\x7f\xd4\xdb\xdf\xe7\xeb\xef\xfa-\xfe]"
    rb"|\x0f[\x28\x29\x2b\x51\x54-\x59\x5c-\x5f\xc6])([\x00-\xbf])", re.S)


def candidates(img):
    """function -> [addresses that look like an aligned access to anything but a global]"""
    out = collections.defaultdict(list)
    for va, body, is_code in img.segs:
        if not is_code:
            continue
        for m in _SSE.finditer(body):
            p = m.start()
            if body[p] != 0x66:
                if p and 0x40 <= body[p - 1] <= 0x4F:
                    p -= 1
                if p and body[p - 1] in (0xF2, 0xF3):        # one number only: needs no lining up
                    continue
            if m.group(1)[0] & 0xC7 == 5:                    # a global: the linker lines constants up
                continue
            i = bisect.bisect_right(img.starts, va + p) - 1
            if i >= 0:
                out[img.starts[i]].append(va + p)
    return out


def call_index(img):
    """target -> [addresses of E8 / E9 bytes that would reach it], for function starts only."""
    starts, out = set(img.starts), collections.defaultdict(list)
    unpack = struct.Struct("<i").unpack_from
    for va, body, is_code in img.segs:
        if is_code:
            for m in re.finditer(rb"[\xe8\xe9]", body[:-4]):
                p = m.start()
                t = va + p + 5 + unpack(body, p + 1)[0]
                if t in starts:
                    out[t].append(va + p)
    return out


def pointer_uses(img, wanted):
    """How often the address of each wanted function is stored in data or taken by an instruction."""
    out = collections.Counter()
    for va, body, is_code in img.segs:
        if is_code:
            for m in re.finditer(rb"[\x48\x4c]\x8d[\x05\x0d\x15\x1d\x25\x2d\x35\x3d]", body[:-4]):
                t = va + m.start() + 7 + struct.unpack_from("<i", body, m.start() + 3)[0]
                if t in wanted:
                    out[t] += 1
        else:
            skip = -va % 8
            for (q,) in struct.iter_unpack("<Q", body[skip:skip + max(len(body) - skip, 0) // 8 * 8]):
                if q in wanted:
                    out[q] += 1
    return out


def make_facts(img):
    """Address sets the analysis needs: heap allocators, the stack probe, struct-returning functions, exception blocks."""
    f = {"heap": set(), "chkstk": set(), "slot0": set(), "slot1": set(), "funclet": set()}
    for va, ns in img.names.items():
        for n in ns:
            if (n[6:] if n.startswith("__imp_") else n) in HEAP:
                f["heap"].add(va)
            elif n == "__chkstk":
                f["chkstk"].add(va)
            elif _FUNCLET.match(n):
                f["funclet"].add(va)
            elif slot_arg(n) is not None:
                f["slot%d" % slot_arg(n)].add(va)
    f["slot1"] -= f["slot0"]
    rd, res = Reader(img.segs), collections.defaultdict(set)
    for va in f["funclet"]:
        i = bisect.bisect_right(img.starts, va)
        if not any(n.startswith("?catch$") for n in img.names[va]) or i >= len(img.starts):
            continue
        body = rd.read(va, img.starts[i] - va)
        for m in re.finditer(rb"\x48\x8d\x05", body[:-4]):
            t = va + m.start() + 7 + struct.unpack_from("<i", body, m.start() + 3)[0]
            j = bisect.bisect_right(img.starts, t) - 1
            if j >= 0 and img.starts[j] != t and img.code_end(t):
                res[img.starts[j]].add(t)
    f["resume"] = dict(res)
    return f


Need = collections.namedtuple("Need", "res write site off via")   # the argument must be `res` modulo 16; via = where the access is


class Result(object):
    def __init__(self):
        self.faults = []       # (callee, arg, need, caller, call site, address modulo 16)
        self.safe = []         # same shape
        self.unknown = []      # (callee, arg, need, caller, call site, why)
        self.needs = {}        # function -> {arg: {Need}}
        self.local_bad = []    # (function, site, mnemonic, address modulo 16): its own stack or a global, not lined up
        self.untracked = []    # (function, site, mnemonic, write, why)
        self.missed = []       # (function, site): bytes that look like an aligned access, never reached
        self.errors = []       # (function, text)
        self.calls_missed = 0
        self.pointers = {}
        self.scanned = 0
        self.own = 0           # aligned accesses proven lined up on the function's own stack, a global or a fresh heap block
        self.facts = {}


def check(img, jobs=6):
    res = Result()
    res.facts = facts = make_facts(img)
    cand, idx = candidates(img), call_index(img)
    res.scanned = len(cand)
    init = (img.segs, img.starts, img.code, img.base, facts)
    size = {s: e - s for s, e in zip(img.starts, img.starts[1:])}
    pool = ProcessPoolExecutor(jobs, initializer=_init, initargs=init) if jobs > 1 and len(cand) > 50 else None
    if not pool:
        _init(*init)

    def run(js):
        js.sort(key=lambda j: -size.get(j[0], 0))
        return pool.map(_one, js, chunksize=4 if len(js) > 200 else 1) if pool else map(_one, js)
    needs = res.needs
    fresh, done = set(), set()
    try:
        for start, acc, _, missed, err in run([(s, c, frozenset()) for s, c in cand.items()]):
            if err:
                res.errors.append((start, err))
            res.missed += [(start, s) for s in missed]
            for site, mn, wr, v in acc:
                r = residue(v)
                if v is not None and v[0][0] == "a":
                    if (v[2] or 16) == 16:
                        needs.setdefault(start, {}).setdefault(v[0][1], set()).add(Need(-v[1] % 16, wr, site, v[1], start))
                        fresh.add(start)
                    else:
                        res.untracked.append((start, site, mn, wr, "argument %d plus an amount not known" % (v[0][1] + 1)))
                elif r is None:
                    res.untracked.append((start, site, mn, wr, v[0][2] if v is not None else "not followed"))
                elif r[0] % r[1]:
                    res.local_bad.append((start, site, mn, r[0]))
                elif r[1] < 16:
                    res.untracked.append((start, site, mn, wr, "lined up for %d as far as known" % r[1]))
                else:
                    res.own += 1
        while fresh:
            jobsmap = collections.defaultdict(set)
            for t in fresh:
                for s in idx.get(t, ()):
                    jobsmap[img.starts[bisect.bisect_right(img.starts, s) - 1]].add(s)
            todo, fresh = frozenset(fresh), set()
            for start, _, calls, missed, err in run([(f, sorted(s), todo) for f, s in jobsmap.items()]):
                if err:
                    res.errors.append((start, err))
                res.calls_missed += len(missed)
                for site, tgt, args in calls:
                    for arg, ns in list(needs[tgt].items()):
                        for nd in list(ns):
                            key = (tgt, arg, nd, start, site)
                            if key in done:
                                continue
                            done.add(key)
                            v = args[arg] if arg < len(args) else None
                            r = residue(v)
                            if r is not None and (r[0] - nd.res) % r[1]:
                                res.faults.append(key + (r[0],))
                            elif r is not None and r[1] == 16:
                                res.safe.append(key + (r[0],))
                            elif v is not None and v[0][0] == "a" and (v[2] or 16) == 16:
                                nn = Need((nd.res - v[1]) % 16, nd.write, nd.site, nd.off + v[1], nd.via)
                                have = needs.setdefault(start, {}).setdefault(v[0][1], set())
                                if not any((h.res, h.via, h.write) == (nn.res, nn.via, nn.write) for h in have):
                                    have.add(nn)
                                    fresh.add(start)
                            else:
                                res.unknown.append(key + (v[0][2] if v is not None and v[0][0] == "v" else "not followed",))
        # a function that gained a need after its callers were looked at is looked at again through `fresh`
    finally:
        if pool:
            pool.shutdown()
    res.pointers = pointer_uses(img, set(needs))
    return res


def kind(res, va, arg):
    if arg == 0 and va in res.facts["slot0"] or arg == 1 and va in res.facts["slot1"]:
        return "return slot"
    return "argument %d" % (arg + 1)


def report(img, res, secs, show_all=False, out=None):
    out = out or sys.stdout

    def p(s=""):
        print(s, file=out)

    def nm(va):
        n = len(img.names.get(va, ()))
        return undecorate(img.name(va)) + (" (+%d folded)" % (n - 1) if n > 1 else "") + (" (third party)" if va in img.third else "")

    def sites(rows):
        return len({(r[3], r[4]) for r in rows})

    def group(rows, title, tail):
        g = collections.defaultdict(list)
        for r in rows:
            g[(r[0], r[1])].append(r)
        p()
        p(title)
        for (f, arg), rs in sorted(g.items(), key=lambda kv: (-len(kv[1]), kv[0])):
            nd = rs[0][2]
            offs = sorted({r[2].off for r in rs})
            p("  %s [%x] through its %s, %s at offset %s%s" % (
                nm(f), f, kind(res, f, arg), "store" if any(r[2].write for r in rs) else "load",
                ", ".join("%#x" % o for o in offs[:8]), "" if nd.via == f else ", inside " + nm(nd.via)))
            rows2 = sorted({(r[3], r[4], tail(r)) for r in rs})
            for c, s, t in rows2[:40]:
                p("      from %s at %x: %s" % (nm(c), s, t))
            if len(rows2) > 40:
                p("      ... %d more" % (len(rows2) - 40))

    own = {f for f, a in res.needs.items() if any(n.via == f for s in a.values() for n in s)}
    slots = {f for f in own for i, s in res.needs[f].items() if kind(res, f, i) == "return slot" and any(n.via == f for n in s)}
    p("retslot: %d functions, %d return a struct by value, %d with an aligned access to memory (%.0f s)"
      % (len(img.starts), len(res.facts["slot0"] | res.facts["slot1"]), res.scanned, secs))
    p("needs a lined-up address from its caller: %d functions (%d through the return slot), %d more pass their own argument on"
      % (len(own), len(slots), len(res.needs) - len(own)))
    p("aligned accesses in those functions proven lined up (own stack, global, fresh heap block): %d" % res.own)
    p("call sites: %d safe, %d unknown, %d FAULT" % (sites(res.safe), sites(res.unknown), sites(res.faults)))
    if res.faults:
        group(res.faults, "FAULT (the address handed over is known and not lined up):", lambda r: "address is %d modulo 16" % r[5])
    if res.local_bad:
        p()
        p("FAULT (own stack or a global, not lined up):")
        for f, s, mn, r in sorted(set(res.local_bad)):
            p("  %s at %x: %s, address is %d modulo 16" % (nm(f), s, mn, r))
    if res.unknown:
        group(res.unknown, "Unknown callers (the address could not be worked out):", lambda r: r[5])
    called = {r[0] for r in res.safe + res.unknown + res.faults} | {n.via for f, a in res.needs.items() for s in a.values() for n in s if n.via != f}
    alone = sorted(own - called - set(res.pointers))
    if alone:
        p()
        p("No caller in this file (inlined where used; a fault only if a later build calls it): " + ", ".join(nm(f) for f in alone[:20]))
    if res.pointers:
        p()
        p("Also reachable through a stored address (those callers are not seen): %d functions" % len(res.pointers))
        for f, n in sorted(res.pointers.items())[:None if show_all else 20]:
            p("  %s: %d" % (nm(f), n))
    if show_all:
        group(res.safe, "Safe:", lambda r: "lined up")
        p()
        p("Aligned accesses the tool could not tie to an argument:")
        for f, s, mn, wr, why in sorted(set(res.untracked)):
            p("  %s at %x: %s %s, %s" % (nm(f), s, mn, "store" if wr else "load", why))
        for f, s in sorted(set(res.missed)):
            p("  not reached: %s at %x" % (nm(f), s))
    p()
    p("Not covered: %d aligned accesses the tool could not tie to an argument (in %d functions), %d look-alikes in bytes it never"
      % (len(set(res.untracked)), len({u[0] for u in res.untracked}), len(set(res.missed))))
    p("  reached as code, %d such calls, %d functions the tool gave up on. A function the compiler inlined everywhere"
      % (res.calls_missed, len({e[0] for e in res.errors})))
    p("  has no code of its own; its copies are checked as part of the functions they sit in.")
    for f, e in res.errors[:10]:
        p("  gave up: %s: %s" % (nm(f), e))
    for n in img.notes:
        p("  " + n)
    bad = bool(res.faults or res.local_bad)
    p("RESULT: %s" % ("FAULT FOUND" if bad else "no fault found"))
    return 1 if bad else 0


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("file", nargs="?")
    ap.add_argument("--map")
    ap.add_argument("--objs", nargs="+")
    ap.add_argument("--jobs", type=int, default=6)
    ap.add_argument("--all", action="store_true")
    a = ap.parse_args(argv)
    t0 = time.time()
    try:
        if a.objs:
            img = load_objs(a.objs)
        elif a.file:
            img = load_pe(a.file, a.map or os.path.splitext(a.file)[0] + ".map")
        else:
            raise ValueError("name a DLL or --objs")
        if not img.starts:
            raise ValueError("no function names found")
    except (OSError, ValueError, struct.error) as e:
        print("retslot: %s" % e, file=sys.stderr)
        return 2
    res = check(img, max(1, min(6, a.jobs)))
    return report(img, res, time.time() - t0, a.all)


if __name__ == "__main__":
    sys.exit(main())
