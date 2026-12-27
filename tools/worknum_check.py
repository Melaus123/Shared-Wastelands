#!/usr/bin/env python3
"""worknum_check.py - does any line a player or host can see still carry one of the makers' own work numbers?

usage: python -I tools/worknum_check.py <run folder, log file or built .dll / .exe> [...]     (exit 0 = clean, 1 = a number was found)

A .dll or .exe given is read as its text strings (6 or more printable characters, ASCII or UTF-16, from the program's data
sections - binary_strings): the captions and window text the player DLL and the world server show, which no run collects.
Each string holding a work reference is printed with its file offset.

Reads, in each run folder given (evidence/<run>/), every file a player or host can read that the harness collects (RUN_FILES:
the game and world-server logs log-*.txt, log-store.txt, store-helper-*.txt, the loader's loader-*.txt, the admin security
logs log-admin-security-*.log, each game's player-*.cfg, session-*.cfg and status-*.txt, server-refused-*.txt, and the
world folders' own text files worldfile-*), or the files given, and prints each line that still holds a work reference: a work item number (T-1587), a run id (T3463), a
finding id (F2514), a decision number (decision 52, owner 2091 a), a review tag (review-b10), a probe number (P351), a plan step (P7i, P105g), a hypothesis (H069),
a source place (store.cpp:812), a short plan or step code (PP3, M11a, E38, (P25), M11 C5), or one of the old numbered line labels ([M5], [P033], [PROBE] P351).
Also flagged: a label naming one of the makers' own work steps (fold 2, review fold, part 2 fold 2, piece 3 build 4,
inv5 phase 1, [TALK] stage 4, [LEAD] step 6, attempt 3c, a4 fold 1) - real wording (a health band's '(step 2)', a
travel 'step 0.5', a retry's 'attempt 3', an armour piece, the raid's 'phase 0 -> 1') is not.

The work number rule is a copy of swworknum::Scrub in src/common/worknum.h - a line is flagged when Scrub would
change it. Both are tested on the same cases, src/common/worknum_cases.txt (tools/test_worknum_check.py and the
offline suite's t1583_worknum_cases). The work step labels (WORK_STEP) are this checker's alone: Scrub does not take
them out, so the source text must not carry them (tools/test_worknum_check.py holds their cases).
"""
import glob
import os
import re
import struct
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CASES = os.path.join(ROOT, "src", "common", "worknum_cases.txt")

OLD_LABEL = re.compile(r"\[(?:M\d+[a-z]?|P\d+L?|K\d|R\d|PP\d+|H\d{3}|C\d|S\d|D\d|G\d)\]|\[PROBE\] P\d")

# A label naming one of the makers' own work steps (what is left of "T-164 part 2 fold 2" once Scrub took the number).
WORK_STEP = re.compile(
    r"\bfold (?:\d+[a-z]?\b|#\d|round \d|[A-Z]\d|[a-z]:)"          # fold 2, fold 13c, fold #8, fold round 2, fold M2, fold b:
    r"|\b(?:review|age) fold\b"                                       # review fold, machine age fold
    r"|\b[A-Za-z]*\d[A-Za-z0-9]*'? fold\b"                            # mmo5 fold, stand1 fold, N1 fold, PP6' fold, P26s1 fold
    r"|\(fold[;:)]"                                                   # (fold; ...) - its number cut
    r"|\bpart \d+ fold\b|\(part \d+\)"                                # part 2 fold 2, (part 2)
    r"|\bpiece \d+ build \d+|\((?:[A-Z]\d+ )?piece \d+\)"             # piece 3 build 4, (piece 3), (E35 piece 3)
    r"|\b[a-z]+\d+ phase \d+"                                         # inv5 phase 1
    r"|\bP\d+ stages? \d+|\[TALK\] stages? \d+"                       # P26 stage 5, [TALK] stage 0
    r"|\] step \d+[a-z]?\b|\bstep \d+[a-z]? (?:note|fix attempt)\b|\(step \d+;"   # [LEAD] step 6, step 5 note, (step 3; ...
    r"|\battempt \d+[a-z]\b|\battempt \d+ (?:fold|tripwire)\b|\ba\d+ fold \d"     # attempt 3c, attempt 3 fold 1, a4 fold 2
    r"|(?:\(|; )attempt \d+; "                                       # (attempt 2; ...) - a retry count reads (attempt 3) / , attempt 3,
)


def _dig(c): return "0" <= c <= "9"
def _up(c): return "A" <= c <= "Z"
def _low(c): return "a" <= c <= "z"
def _word(c): return c != "" and (_dig(c) or _up(c) or _low(c) or c == "_")
def _at(s, i): return s[i] if 0 <= i < len(s) else ""


def _open_before(s, i):
    return i == 0 or s[i - 1] in " ([,;/\n\t"


def _digits(s, i):
    k = i
    while k < len(s) and _dig(s[k]):
        k += 1
    return k - i


def _number_tail(s, j):
    while True:
        if _at(s, j) == " " and _low(_at(s, j + 1)) and not _word(_at(s, j + 2)) and _at(s, j + 2) in ("", ")", ":", ",", "\r", "\n"):
            j += 2
            continue
        more = False
        for sep in (" / ", "/", ", ", " and "):
            n = len(sep)
            if s.startswith(sep, j) and _digits(s, j + n) >= 2 and not _word(_at(s, j + n + _digits(s, j + n))):
                j += n + _digits(s, j + n)
                more = True
                break
        if not more:
            return j


def _hex(c): return _dig(c) or "A" <= c <= "F"


def _in_address(s, i):
    """worknum.h InAddress: i is inside a memory address as the mod's logs print one - 16 hex digits in comma groups of 3
    ('0,000,000,1F0,D36,6D0', '0,000,000,0D9,C02,F80_ExitGameButton'), whose groups 'D36' / 'C02' read as step codes."""
    a = i
    while a > 0 and (_hex(s[a - 1]) or (s[a - 1] == "," and a >= 2 and _hex(s[a - 2]))):
        a -= 1
    b = i
    while b < len(s) and (_hex(s[b]) or (s[b] == "," and _hex(_at(s, b + 1)))):
        b += 1
    if b - a != 21 or _word(_at(s, a - 1)):
        return False
    return all((s[k] == ",") if (k - a) % 4 == 1 else _hex(s[k]) for k in range(a, b))


def _short_code(s, i):
    """worknum.h ShortCode: PP3, PP6', M11a, E38, E22b-3, C2-b, S2-62, W3-g ... standing alone; a hex byte stays, and so
    does a group of a printed memory address (InAddress)."""
    if not _open_before(s, i):
        return i
    if i > 0 and s[i - 1] == "," and _in_address(s, i):
        return i
    c = s[i]
    j = i + 1
    if c == "P":
        if _at(s, i + 1) != "P":
            return i
        j = i + 2
    elif c not in "MECSKDWLRQUJNGA":
        return i
    d = _digits(s, j)
    if d == 0 or d > 2:
        return i
    e = j + d
    tail = False
    if _low(_at(s, e)) and not _word(_at(s, e + 1)):
        e += 1
        tail = True
    if _at(s, e) == "'":
        e += 1
        tail = True
    if _at(s, e) == "-":
        if _low(_at(s, e + 1)) and not _word(_at(s, e + 2)):
            e += 2
            tail = True
        elif _dig(_at(s, e + 1)) and _digits(s, e + 1) <= 2 and not _word(_at(s, e + 1 + _digits(s, e + 1))):
            e += 1 + _digits(s, e + 1)
            tail = True
    if _word(_at(s, e)):
        return i
    if j == i + 1 and "A" <= c <= "F" and d == 1 and not tail:
        return i
    return e


def _label_code(s, i):
    """worknum.h LabelCode: a P with 1-2 digits right after "(" or a bracket label's "] "."""
    if s[i] != "P" or i == 0:
        return i
    if not (s[i - 1] == "(" or (i >= 2 and s[i - 1] == " " and s[i - 2] == "]")):
        return i
    d = _digits(s, i + 1)
    if d == 0 or d > 2 or _word(_at(s, i + 1 + d)):
        return i
    return i + 1 + d


def _joined_code(s, i):
    """worknum.h JoinedCode: a step code joined to a reference just found (M11 C5, F1688 D1); Chain's only."""
    if not _up(s[i]):
        return i
    d = _digits(s, i + 1)
    if d == 0 or d > 2:
        return i
    e = i + 1 + d
    if _low(_at(s, e)) and not _word(_at(s, e + 1)):
        e += 1
    if _word(_at(s, e)):
        return i
    return e


def _extra_tag(s, i):
    """worknum.h ExtraTag: a review finding tag (H-4, L-6, U-13, C-1, M-2, P-16, D-2), a dashed finding id (F-15863), a review
    round's name (READOUT-b, AUD-b), a review rank tag (HIGH-2) (review MED 1, review LOW 5, review 1), and a decision list's leftover
    sub-letters (the 'a / 1517 a' of 'owner 1512 a / 1517 a', '/ 1513 a'). i is not inside a word."""
    c = s[i]
    if not _open_before(s, i) and not (_dig(c) and _at(s, i - 1) in ("/", " ")):
        return i
    if c in "HLUCMPDF" and _at(s, i + 1) == "-":
        d = _digits(s, i + 2)
        if c != "F" and 1 <= d <= 2 and not _word(_at(s, i + 2 + d)):
            return i + 2 + d
        if c == "F" and 4 <= d <= 5 and not _word(_at(s, i + 2 + d)):
            return i + 2 + d
    if _up(c):
        j = i
        while _up(_at(s, j)):
            j += 1
        if j - i >= 3 and _at(s, j) == "-" and _low(_at(s, j + 1)) and not _word(_at(s, j + 2)):
            return j + 2
        d = _digits(s, j + 1)
        if s[i:j] in ("HIGH", "MED", "LOW") and _at(s, j) == "-" and 1 <= d <= 2 and not _word(_at(s, j + 1 + d)):   # HIGH-2
            return j + 1 + d
    if c == "r" and s.startswith("review ", i):
        j = i + 7
        for rank in ("MED ", "LOW ", "HIGH "):
            if s.startswith(rank, j):
                j += len(rank)
                break
        d = _digits(s, j)
        if 1 <= d <= 2 and not _word(_at(s, j + d)):
            return j + d
        return i
    if _low(c) and not _word(_at(s, i + 1)) and s.startswith(" / ", i + 1):
        d = _digits(s, i + 4)
        if 3 <= d <= 4:
            j = i + 4 + d
            if _at(s, j) == " " and _low(_at(s, j + 1)) and not _word(_at(s, j + 2)):
                j += 2
            return j
        return i
    if _dig(c) and _at(s, i - 1) == " " and _at(s, i - 2) == "/":   # "/ 1513 a" - a plain "50/100 h" stays
        d = _digits(s, i)
        if 3 <= d <= 4 and _at(s, i + d) == " " and _low(_at(s, i + d + 1)) and not _word(_at(s, i + d + 2)):
            return i + d + 2
    return i


def _token(s, i):
    n = len(s)
    c = s[i]
    prev = s[i - 1] if i > 0 else " "
    if _word(prev):
        return i
    sc = _short_code(s, i)
    if sc > i:
        return sc
    lc = _label_code(s, i)
    if lc > i:
        return lc
    xt = _extra_tag(s, i)
    if xt > i:
        return xt
    if c == "T":
        if _at(s, i + 1) == "-":
            d = _digits(s, i + 2)
            if d < 2 or d > 5 or _word(_at(s, i + 2 + d)):
                return i
            j = i + 2 + d
            while True:
                if _at(s, j) != " " or not _up(_at(s, j + 1)) or not _dig(_at(s, j + 2)):
                    break
                k = j + 2 + _digits(s, j + 2)
                if _at(s, k) == "-" and _dig(_at(s, k + 1)):
                    k += 1 + _digits(s, k + 1)
                if _at(s, k) not in (" ", ":", ")", ",", ";", "", "\r", "\n"):
                    break
                j = k
            return j
        d = _digits(s, i + 1)
        if 3 <= d <= 5 and not _word(_at(s, i + 1 + d)) and (_open_before(s, i) or prev == "-"):
            return i + 1 + d
        return i
    if c in "FPH":
        d = _digits(s, i + 1)
        e = i + 1 + d
        ok = (3 <= d <= 5) if c == "F" else d == 3
        if c == "P" and 1 <= d <= 3 and _low(_at(s, e)):
            k = e
            while k < e + 2 and _low(_at(s, k)):
                k += 1
            if not _word(_at(s, k)):
                e, ok = k, True
        if ok and not _word(_at(s, e)) and _open_before(s, i):
            return e
        return i
    if c in "dD":
        if s.startswith("ecisions ", i + 1):
            j = i + 10
        elif s.startswith("ecision ", i + 1):
            j = i + 9
        else:
            return i
        d = _digits(s, j)
        if d == 0 or (_word(_at(s, j + d)) and not _low(_at(s, j + d))) or (_at(s, j + d) == "-" and _dig(_at(s, j + d + 1))):
            return i
        j += d
        if _low(_at(s, j)) and not _word(_at(s, j + 1)):
            j += 1
        elif _word(_at(s, j)):
            return i
        return _number_tail(s, j)
    if c in "oO":
        if not s.startswith("wner ", i + 1):
            return i
        j = i + 6
        dec = s.startswith("decision ", j) or s.startswith("rule ", j)
        if dec:
            j += 9 if s.startswith("decision ", j) else 5
        d = _digits(s, j)
        if d == 0 or (not dec and d < 3) or (_at(s, j + d) == "-" and _dig(_at(s, j + d + 1))):
            return i
        j += d
        if _low(_at(s, j)) and not _word(_at(s, j + 1)):
            j += 1
        elif _word(_at(s, j)):
            return i
        return _number_tail(s, j)
    if c == "r" and s.startswith("review-", i) and _word(_at(s, i + 7)):
        j = i + 7
        while j < n and (_word(s[j]) or (s[j] == "-" and _word(_at(s, j + 1)))):
            j += 1
        return j
    if _word(c):
        j = i
        while j < n and _word(s[j]):
            j += 1
        if _at(s, j) != ".":
            return i
        e = j + 1
        if s.startswith("cpp:", e) or s.startswith("inl:", e):
            e += 4
        elif s.startswith("h:", e):
            e += 2
        else:
            return i
        d = _digits(s, e)
        if d == 0 or _word(_at(s, e + d)):
            return i
        return e + d
    return i


def _chain(s, b):
    while True:
        more = False
        for k, sep in enumerate((" / ", "/", ", ", "; ", " and ", " + ", " ")):
            m = len(sep)
            if not s.startswith(sep, b) or b + m >= len(s):
                continue
            e = _token(s, b + m)
            if e == b + m and k in (0, 2, 6):   # " / ", ", ", " ": a step code joined to the reference just found
                e = _joined_code(s, b + m)
            if e > b + m:
                b = e
                more = True
                break
        if not more:
            return b


def _span(s, a, b):
    L = s[a - 1] if a > 0 else ""
    R = _at(s, b)
    close = ")" if L == "(" else ("]" if L == "[" else "")
    frm, to = a, b
    if close:
        if R == close:
            frm, to = a - 1, b + 1
            if a >= 2 and s[a - 2] == " ":
                frm = a - 2
            elif (a < 2 or s[a - 2] == "\n") and _at(s, b + 1) == " ":
                to = b + 2
        elif s.startswith(": ", b) or s.startswith(", ", b) or s.startswith("; ", b):
            to = b + 2
        elif s.startswith(" - ", b):
            to = b + 3
        elif R in (":", " "):
            to = b + 1
        return frm, to
    if R in (")", "]"):
        if a >= 2 and s[a - 2:a] in (", ", "; "):
            frm = a - 2
        elif a >= 3 and s[a - 3:a] == " - ":
            frm = a - 3
        elif L == " ":
            frm = a - 1
        return frm, to
    if L == "-" and R == "-":
        return frm, b + 1
    if L == "-":
        return a - 1, to
    if R == "-" and _word(_at(s, b + 1)):
        return frm, b + 1
    if s.startswith(": ", b) or s.startswith(", ", b):
        return frm, b + 2
    if R == " " and L in (" ", "", "\n", "\t"):
        return frm, b + 1
    if R in ("", "\r", "\n", ":"):
        if R == ":":
            to = b + 1
        if a >= 3 and s[a - 3:a] == " - ":
            frm = a - 3
        elif a >= 2 and s[a - 2:a] in (", ", "; ", ": "):
            frm = a - 2
        elif L == " ":
            frm = a - 1
        return frm, to
    if L == " ":
        frm = a - 1
    return frm, to


def scrub(s, start=0):
    """swworknum::Scrub: the line with every work reference taken out (from `start` on)."""
    n = len(s)
    if not any(_dig(ch) for ch in s[start:]):
        return s
    out = []
    copied = 0
    any_ = False
    i = start
    while i < n:
        e = _token(s, i)
        if e == i:
            i += 1
            continue
        b = _chain(s, e)
        frm, to = _span(s, i, b)
        frm = max(frm, copied, start)
        out.append(s[copied:frm])
        any_ = True
        copied = min(to, n)
        i = copied if copied > i else i + 1
    if not any_:
        return s
    out.append(s[copied:])
    return "".join(out)


def load_cases(path=CASES):
    """[(line, expected)] from the shared case file."""
    cases = []
    with open(path, encoding="utf-8") as f:
        for raw in f:
            ln = raw.rstrip("\r\n")
            if not ln.strip() or ln.startswith("#"):
                continue
            if ln.startswith("= "):
                cases.append((ln[2:], ln[2:]))
            else:
                a, _, b = ln.partition(" => ")
                cases.append((a, b))
    return cases


def line_problem(line):
    """'' when the line is clean, else what is left in it."""
    m = OLD_LABEL.search(line)
    if m:
        return "old label %s" % m.group(0)
    m = WORK_STEP.search(line)
    if m:
        return "work step label %s" % m.group(0)
    if scrub(line) != line:
        return "work number"
    return ""


# The run folder's player-visible files, by the names tools/run-T102.ps1 gives them (Copy-GameLogs, Copy-HelperStoreLogs,
# Copy-PlayerFiles, Copy-WorldFolderTexts). Kenshi's own files (mods-list-*, mods-cfg-*, kenshi*.log) and the harness's
# (harness.log, commands-*, world-servers.txt) are not read unless named.
RUN_FILES = ("log-*.txt", "log-store.txt", "store-helper-*.txt", "loader-*.txt", "log-admin-security-*.log",
             "player-*.cfg", "session-*.cfg", "status-*.txt", "server-refused-*.txt", "worldfile-*")


# T-1583: a built program (.dll / .exe) is read as its text strings - every on-screen caption, window text and log line format
# the player DLL or the world server can show sits in it as one. A string is a run of 6 or more printable ASCII characters
# (tab too), or the same as UTF-16 (each character followed by a 0 byte: the Windows wide text the dialogs use).
BINARY_EXT = (".dll", ".exe")
MIN_STRING = 6
_ASCII_RUN = re.compile(rb"[\x20-\x7e\t]{%d,}" % MIN_STRING)
_WIDE_RUN = re.compile(rb"(?:[\x20-\x7e\t]\x00){%d,}" % MIN_STRING)


def _unwind_ranges(data, pe, opt, secs):
    """[(start, end)] file ranges of the program's exception-unwind data (x64): the exception table (.pdata, data directory 3:
    12-byte entries of function begin, function end, unwind-info address) and each UNWIND_INFO block an entry points to - a
    4-byte head, CountOfCodes 2-byte codes rounded up to 4 bytes, then the 12-byte parent entry when the chained flag (4) is
    set, or the 4-byte handler address when a handler flag (1 / 2) is set; a chained parent block is followed too. MSVC puts
    these blocks inside .rdata between the strings, and their bytes can read as text (codes 'p', tab, 'P' and then a handler
    address ',U3').
    The handler's own data after its address is not dropped (its length depends on the handler). [] when there is none."""
    if opt < 2:
        return []
    dirs = 112 if struct.unpack_from("<H", data, pe + 24)[0] == 0x20B else 96   # PE32+ (64-bit) or PE32 optional header
    if opt < dirs + 8 * 4:   # no exception directory in the optional header
        return []
    rva, size = struct.unpack_from("<II", data, pe + 24 + dirs + 8 * 3)

    def off(r):
        for va, vsize, raw, rsize in secs:
            if va <= r < va + max(vsize, rsize) and r - va < rsize:
                return raw + r - va
        return None

    base = off(rva) if rva and size else None
    if base is None:
        return []
    out = [(base, min(base + size, len(data)))]
    todo = [struct.unpack_from("<I", data, e + 8)[0] for e in range(base, min(base + size, len(data)) - 11, 12)]
    seen = set()
    while todo:
        u = todo.pop()
        if u in seen:
            continue
        seen.add(u)
        o = None if u & 1 else off(u)   # low bit set: it points to another table entry (inside the table, already dropped)
        if o is None or o + 4 > len(data):
            continue
        flags, count = data[o] >> 3, data[o + 2]
        end = o + 4 + 4 * ((count + 1) // 2)
        if flags & 4 and end + 12 <= len(data):
            todo.append(struct.unpack_from("<I", data, end + 8)[0])
            end += 12
        elif flags & 3:
            end += 4
        out.append((o, min(end, len(data))))
    return out


def _cut(ranges, holes):
    """ranges with every part that lies in one of holes taken out."""
    out = []
    holes = sorted(holes)
    for a, b in ranges:
        for h0, h1 in holes:
            if h1 <= a or h0 >= b:
                continue
            if h0 > a:
                out.append((a, h0))
            a = max(a, h1)
        if a < b:
            out.append((a, b))
    return out


def text_ranges(data):
    """[(start, end)] of the file the strings are read from. In a Windows program (PE) only its sections that are not machine
    code: the compiled code (.text) read as text is a stream of short codes - bytes such as 'D8l$Pu' or 'L9d$Ht' are
    instructions, and 'D8' / 'L9' read as step codes - while every text string the program shows sits in a data section
    (.rdata, .data, .rsrc). The exception-unwind data in those sections is taken out too (_unwind_ranges). Anything that is
    not a PE file is read whole."""
    try:
        if data[:2] != b"MZ":
            raise ValueError
        pe = struct.unpack_from("<I", data, 0x3C)[0]
        if data[pe:pe + 4] != b"PE\0\0":
            raise ValueError
        nsec, opt = struct.unpack_from("<H", data, pe + 6)[0], struct.unpack_from("<H", data, pe + 20)[0]
        sec = pe + 24 + opt
        out, secs = [], []
        for k in range(nsec):
            h = sec + 40 * k
            vsize, va, size, raw, flags = struct.unpack_from("<IIII", data, h + 8) + struct.unpack_from("<I", data, h + 36)
            secs.append((va, vsize, raw, size))
            if flags & (0x20 | 0x20000000):   # IMAGE_SCN_CNT_CODE / IMAGE_SCN_MEM_EXECUTE: machine code
                continue
            if size and raw < len(data):
                out.append((raw, min(raw + size, len(data))))
        return _cut(out, _unwind_ranges(data, pe, opt, secs))
    except (ValueError, struct.error):
        return [(0, len(data))]


def binary_strings(data):
    """[(offset, 'ascii' | 'utf16', text)] - the printable strings of a program's bytes (its data sections), in file order."""
    out = []
    for a, b in text_ranges(data):
        out += [(m.start(), "ascii", m.group(0).decode("ascii")) for m in _ASCII_RUN.finditer(data, a, b)]
        out += [(m.start(), "utf16", m.group(0).decode("utf-16-le")) for m in _WIDE_RUN.finditer(data, a, b)]
    out.sort()
    return out


def is_binary(path):
    return path.lower().endswith(BINARY_EXT)


def binary_hits(path):
    """[(offset, kind, what is left, text)] for each string of the program that holds a work reference."""
    with open(path, "rb") as f:
        data = f.read()
    hits = []
    for off, kind, text in binary_strings(data):
        why = line_problem(text)
        if why:
            hits.append((off, kind, why, text))
    return hits


def log_files(arg):
    if os.path.isdir(arg):
        out = []
        for pat in RUN_FILES:
            out += glob.glob(os.path.join(arg, pat))
        return sorted(set(out))
    return [arg]


def main(argv):
    if not argv:
        print(__doc__)
        return 2
    found = 0
    files = 0
    for arg in argv:
        for path in log_files(arg):
            files += 1
            if is_binary(path):
                for off, kind, why, text in binary_hits(path):
                    found += 1
                    if found <= 200:
                        print("%s@0x%x (%s): %s: %s" % (path, off, kind, why, text[:240]))
                continue
            with open(path, encoding="utf-8", errors="replace") as f:
                for no, raw in enumerate(f, 1):
                    ln = raw.rstrip("\r\n")
                    why = line_problem(ln)
                    if why:
                        found += 1
                        if found <= 200:
                            print("%s:%d: %s: %s" % (path, no, why, ln[:240]))
    print("worknum_check: %d file(s), %d line(s) or program string(s) with a work number" % (files, found))
    return 1 if found or not files else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
