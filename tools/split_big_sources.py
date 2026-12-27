#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""split_big_sources.py - lets the compiler make the code of one very large source on several cores at once.

usage: python -I tools/split_big_sources.py store [items ...] --out <folder>      write the parts, then run every check on them
       python -I tools/split_big_sources.py store --check --out <folder>          check parts already written; write nothing
       python -I tools/split_big_sources.py store --list                          what was found in the source; write nothing
       python -I tools/split_big_sources.py --objects <folder of .obj files>      check the compiled objects (see OBJECTS)
       options: --src <folder> (default: src/coop-plugin beside this file's folder; the offline suite's is src/coop-test), --parts <n>
                --order <file> --compile <every source of the build>     also write the list the compiler reads (see ORDER)
exit 0 = done and every check passed, 1 = a check failed or the source holds a form this tool does not know (named with its line).

The source itself stays one file: people, tests, tools and git go on reading and changing store.cpp and items.cpp. build.bat runs this tool
and compiles the parts it makes (obj/split/store_1.cpp ...), so there is nothing to keep in step and nothing to merge.

WHAT A PART IS. The whole source again, every declaration at its own place and on its own line, with two changes:
  - the body of each function is in ONE part; every other part has only the function's declaration there (nothing at all for a
    class member defined outside its class - the class declares it). A small private function (is_small) stands in every part as
    an inline one: the compiler can then still put its few instructions where it is called, as it does in the one source;
  - each variable is defined in PART 1; the other parts have `extern` there. All start-up values of the source are therefore
    made in one object, in the source's own order, as without the split.
Types, macros, templates, inline functions and plain constants stand in every part. An #ifdef stands in every part around what
it surrounds in the source. Line numbers are the source's own, so a compiler message for store_3.cpp(4711) is store.cpp's line 4711.

Part 1 gets fewer functions than the others, because making the variables takes time too (VARIABLE).

KEPT PARTS. <out>/<source>.made holds one hash over this script, every source and header of the plugin and the parts themselves.
While it is right, the parts have passed the checks as they are: nothing is read further and nothing is written.

ORDER. The compiler takes the sources in the order it gets them, several at once, so the longest compiles must start first: those
SECONDS names stand first by its numbers, then the other sources by size. The order of the link is build.bat's own.

PRIVACY. `static` and an unnamed namespace keep a name inside one object, which the parts cannot use. An unnamed namespace
becomes sw_anon_<source>, a file-level static goes into sw_own_<source>, each with a `using namespace` - the lookup rule the
language itself gives an unnamed namespace. So a private name still cannot meet the same name in another source.
An unnamed namespace holding nothing but a type whose name the source asks for with typeid stays unnamed; one part only may use it.

OBJECTS. The compiler names each lambda by a number within its file, inside a file-specific unnamed namespace. Two parts with
the same namespace number would let the linker silently take one lambda for another; --objects reads the symbol tables of all
compiled objects and fails when two objects define the same file-private symbol, or when a private variable of a split source is
defined twice.
"""
import argparse
import bisect
import collections
import glob
import hashlib
import io
import os
import re
import struct
import sys
from concurrent.futures import ProcessPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(os.path.dirname(HERE), 'src', 'coop-plugin')
PARTS = {'store': 6, 'items': 6, 'test_main': 6, 'suite_part7': 3, 'suite_part8': 3}
# About how many seconds a source, or one part of it, takes to compile, for those a build could end up waiting for. It only
# decides which starts first: a wrong or missing number costs time, never a fault, and --objects names a file that kept the others
# waiting. command_channel.cpp is small, but nearly all of it is one function of 4800 lines.
SECONDS = {'store': 200, 'command_channel': 180, 'items': 130, 'build': 130, 'spawn': 110,
           'suite_part3': 140, 'suite_part5': 130, 'suite_part6': 130, 'suite_part2': 130, 'test_main': 100, 'suite_part7': 110, 'suite_part8': 125, 'suite_part4': 80}
VARIABLE = 38        # code characters that take as long as one variable: store's part 1 with 4649 of them took 50 s more than the others
SMALL = 200          # code characters of a private function that is kept in every part

ID = r'[A-Za-z_]\w*'


class Bad(Exception):
    pass


# ---------------------------------------------------------------------------------------------------------- reading the source

def mask(t):
    """The text with comments, directives and the insides of literals blanked (same length, same line ends), and the
    directives as (start, end, text)."""
    out = []
    dirs = []
    n = len(t)
    i = last = 0
    bol = True

    def blank(a, b, ch=' '):
        nonlocal last
        out.append(t[last:a])
        out.append(re.sub(r'[^\r\n]', ch, t[a:b]))
        last = b

    def line_end(j):
        while True:
            e = t.find('\n', j)
            if e < 0:
                return n
            if t[j:e].rstrip('\r').endswith('\\'):
                j = e + 1
                continue
            return e

    stop = re.compile(r'[\n#"\'/]|[^\s#"\'/]')
    skip = re.compile(r'[^\n#"\'/]+')
    while i < n:
        m = stop.search(t, i)
        if not m:
            break
        i = m.start()
        c = t[i]
        if c == '\n':
            bol = True
            i += 1
        elif c == '/' and t.startswith('/*', i):
            j = t.find('*/', i + 2)
            if j < 0:
                raise Bad('line %d: a comment that does not end' % (t.count('\n', 0, i) + 1))
            blank(i, j + 2)
            i = j + 2
        elif c == '/' and t.startswith('//', i):
            j = line_end(i)
            blank(i, j)
            i = j
        elif c == '#' and bol:
            j = i
            while j < n:
                if t.startswith('/*', j):
                    j = t.index('*/', j + 2) + 2
                elif t.startswith('//', j):
                    j = line_end(j)
                    break
                elif t[j] == '\n':
                    if not t[i:j].rstrip('\r').endswith('\\'):
                        break
                    j += 1
                else:
                    j += 1
            dirs.append((i, j, t[i:j]))
            blank(i, j)
            i = j
        elif c in '"\'':
            j = i + 1
            while j < n and t[j] != c:
                if t[j] == '\\':
                    j += 1
                elif t[j] == '\n':
                    raise Bad('line %d: a literal that does not end on its line' % (t.count('\n', 0, i) + 1))
                j += 1
            blank(i + 1, j, '\x01')
            i = j + 1
            bol = False
        else:
            bol = False
            m = skip.match(t, i)
            i = m.end() if m else i + 1
    out.append(t[last:])
    return ''.join(out), dirs


OPEN = {'(': ')', '[': ']', '{': '}'}
BR = re.compile(r'[()\[\]{}]')


def pairs(m, where):
    """position of each opening bracket -> position of its closing one"""
    st = []
    got = {}
    for x in BR.finditer(m):
        c = x.group()
        if c in OPEN:
            st.append((c, x.start()))
        else:
            if not st or OPEN[st[-1][0]] != c:
                raise Bad('%s: bracket "%s" closes nothing' % (where(x.start()), c))
            got[st.pop()[1]] = x.start()
    if st:
        raise Bad('%s: bracket "%s" is never closed' % (where(st[-1][1]), st[-1][0]))
    return got


class Item(object):
    """One file-level piece. kind: open, close, func, proto, var, const, type, typevar, shared, empty."""
    __slots__ = ('kind', 'a', 'b', 'body', 'scope', 'name', 'static', 'inline', 'member', 'tmpl', 'decls', 'typeend',
                 'cond', 'wrap', 'part', 'weight', 'note', 'ns', 'decls_out', 'small', 'keep')

    def __init__(self, kind, a, b, scope):
        self.kind, self.a, self.b, self.scope = kind, a, b, scope
        self.body = self.typeend = None
        self.name = self.note = self.ns = ''
        self.static = self.inline = self.member = self.tmpl = self.wrap = self.small = self.keep = False
        self.decls = []
        self.decls_out = []
        self.cond = ()
        self.part = 0
        self.weight = 0


BUILTIN = set('''bool char short int long float double unsigned signed wchar_t __int64 size_t DWORD UINT ULONGLONG LONGLONG
 BYTE WORD LONG ULONG uintptr_t intptr_t int64_t uint64_t int32_t uint32_t ULONG_PTR DWORD64'''.split())
LEAD = set('static const volatile extern inline __inline __forceinline typedef mutable register'.split())


class Source(object):
    def __init__(self, path):
        self.path = path
        self.stem = os.path.splitext(os.path.basename(path))[0]
        with open(path, 'rb') as f:
            self.t = f.read().decode('latin-1')
        self.m, self.dirs = mask(self.t)
        self.nl = [x.start() for x in re.finditer('\n', self.t)]
        self.pair = pairs(self.m, self.where)
        self.items = []
        self.anon = 'sw_anon_' + self.stem
        self.own = 'sw_own_' + self.stem
        self.macros()
        self.parse()

    def line(self, p):
        return bisect.bisect_left(self.nl, p) + 1

    def where(self, p):
        return '%s:%d' % (os.path.basename(self.path), self.line(p))

    def macros(self):
        """macros of this source whose text makes a static or a lambda where they are used"""
        self.staticmac = set()
        text = {}
        for a, b, s in self.dirs:
            x = re.match(r'#\s*define\s+(%s)(.*)' % ID, s, re.S)
            if x:
                text[x.group(1)] = mask(' ' + x.group(2))[0]
        again = True
        while again:
            again = False
            for k, v in text.items():
                if k in self.staticmac:
                    continue
                if re.search(r'\bstatic\b|\[\s*[&=]?\s*\]\s*[({]', v) or any(re.search(r'\b%s\b' % q, v) for q in self.staticmac):
                    self.staticmac.add(k)
                    again = True

    # ------------------------------------------------------------------ file-level pieces
    def parse(self):
        m, pair = self.m, self.pair
        n = len(m)
        scope = []
        p = 0
        ws = re.compile(r'\s*')
        stop = re.compile(r'[;{(\[}]')
        while True:
            p = ws.match(m, p).end()
            if p >= n:
                break
            if m[p] == '}':
                if not scope:
                    raise Bad('%s: a closing brace with no scope' % self.where(p))
                it = Item('close', p, p + 1, tuple(scope))
                scope.pop()
                self.items.append(it)
                p += 1
                continue
            if m[p] == ';':
                self.items.append(Item('empty', p, p + 1, tuple(scope)))
                p += 1
                continue
            j = p
            body = None
            typebody = None
            kind = None
            while True:
                x = stop.search(m, j)
                if not x:
                    raise Bad('%s: a declaration that does not end' % self.where(p))
                j = x.start()
                c = m[j]
                if c == ';':
                    kind = 'decl'
                    end = j + 1
                    break
                if c in '([':
                    j = pair[j] + 1
                    continue
                if c == '}':
                    raise Bad('%s: a declaration cut off by a closing brace' % self.where(p))
                head = m[p:j]
                if re.match(r'namespace\b', head):
                    kind = 'open'
                    end = j + 1
                    break
                if re.match(r'extern\s*"[^"]*"\s*$', head):
                    kind = 'openc'
                    end = j + 1
                    break
                flat = self.flat(head)
                if '=' in re.sub(r'operator\s*[^\w\s(]+', '', flat):
                    j = pair[j] + 1
                    continue
                if self.is_type_head(flat):
                    typebody = (j, pair[j] + 1)
                    j = pair[j] + 1
                    continue
                if '(' not in flat:
                    raise Bad('%s: a brace this tool does not know: %s' % (self.where(p), ' '.join(head.split())[:100]))
                kind = 'func'
                body = j
                end = pair[j] + 1
                break
            it = Item(kind, p, end, tuple(scope))
            if kind == 'open':
                it.name = head[len('namespace'):].strip()
                scope.append(it.name)
            elif kind == 'openc':
                it.kind = 'open'
                it.name = 'extern "C"'
                scope.append('"C"')
            elif kind == 'func':
                it.body = body
                self.func(it, m[p:body])
            else:
                self.decl(it, typebody)
            self.items.append(it)
            p = end
        if scope:
            raise Bad('%s: a scope is open at the end of the file' % os.path.basename(self.path))
        self.conditions()

    @staticmethod
    def flat(s):
        """bracket contents blanked (same length) and template arguments kept"""
        out = []
        d = 0
        for c in s:
            if c in ')]}':
                d -= 1
            out.append(c if d == 0 else ' ')
            if c in '([{':
                d += 1
        return ''.join(out)

    @staticmethod
    def is_type_head(flat):
        s = re.sub(r'__declspec\s*\(\s*\)', '          ', flat)
        x = re.match(r'\s*(?:template\s*<.*>\s*)?(?:(?:%s)\s+)*(struct|class|union|enum)\b(.*)$' % '|'.join(LEAD), s, re.S)
        return bool(x) and '(' not in x.group(2)

    def lead(self, s):
        """leading keywords of a declaration"""
        got = set()
        s = re.sub(r'__declspec\s*\([^()]*(?:\([^()]*\)[^()]*)*\)', ' ', s)
        for w in re.findall(r'[A-Za-z_]\w*|\S', s):
            if w in LEAD:
                got.add(w)
            else:
                break
        return got

    def func(self, it, head):
        s = head
        x = re.match(r'\s*template\s*<', s)
        if x:
            it.tmpl = True
            d = 0
            for k in range(x.end() - 1, len(s)):
                d += {'<': 1, '>': -1}.get(s[k], 0)
                if d == 0:
                    break
            s = s[k + 1:]
        lead = self.lead(s)
        it.static = 'static' in lead
        it.inline = bool(lead & set(('inline', '__inline', '__forceinline'))) or bool(re.search(r'\b(inline|__forceinline)\b', self.flat(s)))
        f = self.flat(re.sub(r'__declspec\s*\([^()]*\)', lambda q: ' ' * len(q.group()), s))
        x = re.search(r'((?:%s\s*(?:<[^()]*>)?\s*::\s*)*)(~?\s*%s|operator\s*(?:\(\s*\)|[^\s\w(]+|%s))\s*\(' % (ID, ID, ID), f)
        if not x:
            raise Bad('%s: a function whose name was not found: %s' % (self.where(it.a), ' '.join(head.split())[:120]))
        it.name = re.sub(r'\s+', '', x.group(1) + x.group(2))
        it.member = '::' in x.group(1)

    def decl(self, it, typebody):
        m = self.m
        s = m[it.a:it.b]
        lead = self.lead(s)
        it.static = 'static' in lead
        flat = self.flat(s)
        first = re.match(r'\s*(%s)' % ID, s)
        w = first.group(1) if first else ''
        if w in ('typedef', 'using', 'namespace', 'static_assert', 'template') or ('extern' in lead and '=' not in flat):
            it.kind = 'shared'
            it.tmpl = w == 'template'
            return
        if typebody:
            rest = m[typebody[1]:it.b]
            x = re.search(r'\b(?:struct|class|union|enum)\s+(?:__declspec\s*\([^()]*(?:\([^()]*\))?[^()]*\)\s*)?(%s)?' % ID, s)
            it.name = x.group(1) or ''
            if rest.strip() == ';':
                it.kind = 'type'
                return
            if not it.name:
                raise Bad('%s: a variable of a type with no name - name the type' % self.where(it.a))
            it.kind = 'typevar'
            it.typeend = typebody[1]
            it.decls = self.declarators(it, typebody[1], '')
            return
        if re.match(r'\s*(?:struct|class|union|enum)\s+%s\s*;' % ID, s):
            it.kind = 'shared'
            return
        # a prototype: name(parameters) with nothing after it but const / throw()
        f2 = re.sub(r'__declspec\s*\(\s*\)', lambda q: ' ' * len(q.group()), flat)
        x = re.search(r'(%s|operator\s*[^\s\w(]+)\s*\(\s*\)\s*(?:const\s*)?(?:throw\s*\(\s*\)\s*)?;\s*$' % ID, f2)
        if x and '=' not in re.sub(r'operator\s*\S+', '', f2) and '[' not in f2 and self.head_has_type(f2[:x.start()]):
            a = it.a + f2.index('(', x.start())
            inner = m[a + 1:self.pair[a]].strip()
            if self.is_params(inner):
                it.kind = 'proto'
                it.name = re.sub(r'\s+', '', x.group(1))
                return
            it.note = 'constructed'
        it.kind = 'var'
        it.decls = self.declarators(it, it.a, None)

    @staticmethod
    def head_has_type(s):
        return bool([w for w in re.findall(ID, s) if w not in LEAD])

    @staticmethod
    def is_params(s):
        if s in ('', 'void'):
            return True
        while re.search(r'<[^<>]*>', s):
            s = re.sub(r'<[^<>]*>', '', s)
        a = s.split(',')[0]
        if re.search(r'\x01|^[\d.\-&"\'(]', a.strip()):
            return False
        return bool(re.search(r'%s[\s*&]+(?:const\s+)?%s|[*&]\s*$|\(\s*(?:%s\s*)?\*' % (ID, ID, ID), a)) or a.split()[0].split('::')[-1] in BUILTIN

    def declarators(self, it, start, base):
        """[(name, start, end, initializer start or None)] of a variable declaration, and it.ns = its type words"""
        m = self.m
        end = it.b - 1
        out = []
        i = start
        ang = 0
        a = start
        init = None
        while i <= end:
            c = m[i] if i < end else ';'
            if init is None and c in '<>':
                ang += 1 if c == '<' else -1
            elif c in OPEN and i < end:
                if c == '{' and init is None:
                    raise Bad('%s: a brace in a declaration this tool does not know' % self.where(i))
                i = self.pair[i] + 1
                continue
            elif c == '=' and init is None:
                init = i
                ang = 0
            elif (c == ',' and ang == 0) or i == end:
                if init is not None and c == ',' and re.search(r'%s\s*<' % ID, m[init:i]):
                    raise Bad('%s: "<" in the start value of one of several variables - which comma ends it is not certain; write them as separate declarations' % self.where(i))
                out.append((a, i, init))
                a = i + 1
                init = None
            i += 1
        got = []
        for k, (a, b, ini) in enumerate(out):
            d = m[a:ini if ini is not None else b]
            f = self.flat(d)
            x = re.search(r'\(\s*(?:%s\s*)?\*\s*(?:const\s+)?(%s)' % (ID, ID), d)     # a function pointer
            if x and x.start() == f.find('('):
                nm = x.group(1)
            else:
                g = f
                q = f.find('(')
                if q >= 0:
                    if ini is not None:
                        raise Bad('%s: a declaration this tool does not know: %s' % (self.where(a), ' '.join(d.split())[:100]))
                    g = f[:q]
                    ini = a + q
                x = re.search(r'((?:%s\s*::\s*)*%s)\s*(?:\[\s*\]\s*)*$' % (ID, ID), g)
                if not x:
                    raise Bad('%s: a variable whose name was not found: %s' % (self.where(a), ' '.join(d.split())[:100]))
                nm = re.sub(r'\s+', '', x.group(1))
            got.append((nm, a, b, ini))
        it.name = got[0][0]
        if base is None:
            d = m[got[0][1]:got[0][2] if got[0][3] is None else got[0][3]]
            it.ns = ' '.join(d[:d.rfind(got[0][0].split('::')[0])].split())
        it.member = '::' in got[0][0]
        return got

    def conditions(self):
        """no #if may cut a piece: each stands wholly inside one, or wholly around whole ones"""
        st = []
        marks = []
        for a, b, s in self.dirs:
            w = re.match(r'#\s*(\w+)', s)
            w = w.group(1) if w else ''
            if w in ('if', 'ifdef', 'ifndef'):
                st.append([a, []])
            elif w in ('else', 'elif', 'endif'):
                if not st:
                    raise Bad('%s: #%s without #if' % (self.where(a), w))
                st[-1][1].append(a)
                if w == 'endif':
                    x = st.pop()
                    marks.append((x[0], x[1]))
        if st:
            raise Bad('%s: an #if that does not end' % self.where(st[-1][0]))
        starts = [i.a for i in self.items]

        def inside(p):
            k = bisect.bisect_right(starts, p) - 1
            if k >= 0 and self.items[k].a <= p < self.items[k].b:
                return k
            return None
        for a, rest in marks:
            k = inside(a)
            for q in rest:
                if inside(q) != k:
                    raise Bad('%s: an #if that starts in one piece and ends in another' % self.where(a))
            if k is not None and self.items[k].kind == 'func' and not (self.items[k].body < a):
                raise Bad('%s: an #if inside a function\'s declaration' % self.where(a))
            if k is not None and self.items[k].kind in ('var', 'typevar', 'open'):
                raise Bad('%s: an #if inside a variable\'s declaration' % self.where(a))


# ---------------------------------------------------------------------------------------------------------- deciding

CONST_WORD = re.compile(r'^(?:k[A-Z0-9]\w*|[A-Z][A-Z0-9_]*|sizeof|true|false|coop\w*|std|string|size_t|%s)$' % '|'.join(BUILTIN))


def object_const(src, d, first):
    """1 = the declared object itself is const (first = the declaration's first variable, whose text holds the type)"""
    text = src.m[d[1]:d[3] if d[3] is not None else d[2]]
    k = text.rfind(d[0].split('::')[-1])
    head = text[:k]
    if d is not first:
        t0 = src.m[first[1]:first[3] if first[3] is not None else first[2]]
        head = t0[:t0.rfind(first[0].split('::')[-1])].split('*')[0] + head
    if '(' in head:
        return False
    if '*' in head:
        return bool(re.search(r'\*\s*(?:\w+\s+)*const\b[^*]*$', head))
    return bool(re.search(r'\bconst\b', head))


class Plan(object):
    """What happens to each piece, the same for every part except where the part number decides."""
    def __init__(self, src, parts):
        self.s = src
        self.n = parts
        self.notes = []
        self.starts = [i.a for i in src.items]
        self.consts()
        self.own_names()
        self.shares()
        self.asked_by_name()

    def asked_by_name(self):
        """an unnamed namespace of a type that typeid is used on keeps having no name: the source reads the compiler's own text of it"""
        s = self.s
        asked = set(re.findall(r'\btypeid\s*\(\s*(?:%s\s*::\s*)*(%s)\s*\)' % (ID, ID), s.m))
        for k, it in enumerate(s.items):
            if it.kind != 'open' or it.name or not asked:
                continue
            inside = it.scope + ('',)
            held = []
            for q in s.items[k + 1:]:
                if q.kind == 'close' and q.scope == inside:
                    break
                held.append(q)
            names = [q.name for q in held if q.kind == 'type']
            if not asked & set(names):
                continue
            if len(names) != len(held):
                raise Bad('%s: typeid is used on a type of this unnamed namespace, which holds more than types' % s.where(it.a))
            it.keep = True
            for x in re.finditer(r'\b(?:%s)\b' % '|'.join(names), s.m):
                if it.a <= x.start() < held[-1].b:
                    continue
                q = s.items[bisect.bisect_right(self.starts, x.start()) - 1]
                if q.kind != 'func' or not q.part or x.start() < q.body or it.part not in (0, q.part):
                    raise Bad('%s: a type of an unnamed namespace that typeid is used on must be used inside the functions of one part only' % s.where(x.start()))
                it.part = q.part

    def consts(self):
        """A constant with a plain start value stands in every part; one that is made at start-up is a variable."""
        s = self.s
        made = set()
        for it in s.items:
            if it.kind not in ('var', 'typevar'):
                continue
            c = [object_const(s, d, it.decls[0]) for d in it.decls]
            if it.kind == 'var' and len(set(c)) == 1 and c[0] and it.decls[0][3] is not None and not it.member:
                words = [w.split('::')[-1] for w in re.sub(r'\b(?:static|const|volatile)\b', ' ', it.ns).replace('*', ' ').split()]
                plain = bool(words) and all(w in BUILTIN for w in words)
                for d in it.decls:
                    ini = s.m[d[3]:d[2]]
                    if ini[:1] != '=' or re.search(r'[&{]\s*%s' % ID, ini.replace('&&', '  ')):
                        plain = False
                    for x in re.finditer(ID, ini):
                        w = x.group()
                        if w in made or re.match(r'\s*\((?!\s*\))', ini[x.end():]) and w not in BUILTIN and w != 'sizeof':
                            plain = False
                        elif not CONST_WORD.match(w) and not re.match(r'(?:[uUlLfF]|0[xX])', w) and not re.match(r'\s*::', ini[x.end():]):
                            inside_sizeof = re.search(r'sizeof\s*\([^()]*$', ini[:x.start()])
                            before = ini[:x.start()].rstrip()
                            if not inside_sizeof and not before[-1:].isdigit():
                                plain = False
                if plain:
                    it.kind = 'const'
                    continue
                self.notes.append('made in part 1 (its value is not a plain constant): %s %s' % (s.where(it.a), it.name))
            elif len(set(c)) != 1:
                raise Bad('%s: constant and changeable variables in one declaration - write them as separate declarations' % s.where(it.a))
            for d in it.decls:
                made.add(d[0])
            it.note = 'const' if c[0] else ''

    def private(self, it):
        if it.kind in ('var', 'typevar'):
            return it.static or (it.note == 'const')
        return it.static

    def own_names(self):
        """file-level statics of a named scope go into sw_own_*, except a name the same scope also holds without `static`
        (another overload): inside sw_own_* it would hide that one, so it stays beside it"""
        s = self.s
        priv = collections.defaultdict(set)
        pub = collections.defaultdict(set)
        for it in s.items:
            if it.kind in ('func', 'proto', 'var', 'typevar') and it.scope[-1:] != ('',):
                names = [d[0] for d in it.decls] or [it.name]
                (priv if self.private(it) else pub)[it.scope].update(names)
            elif it.kind in ('shared', 'type') and it.scope[-1:] != ('',):
                pub[it.scope].update(re.findall(r'(%s)\s*(?:\[[^\]]*\]\s*|\([^()]*\)\s*)*[;,]' % ID, s.m[it.a:it.b]) if it.kind == 'shared' else [it.name])
        self.beside = set()
        for (h, sc), names in sorted(headers_names(s).items()):
            for w in sorted(priv.get(sc, set()) & names):
                self.beside.add((sc, w))
                self.notes.append('private name %s also stands in %s' % (w, h))
        for sc in priv:
            for w in priv[sc] & pub[sc]:
                self.beside.add((sc, w))
        for it in s.items:
            if it.kind in ('func', 'proto', 'var', 'typevar') and it.scope[-1:] != ('',) and self.private(it):
                names = [d[0] for d in it.decls] or [it.name]
                b = [w for w in names if (it.scope, w) in self.beside]
                it.wrap = not b
                if b and len(b) != len(names):
                    raise Bad('%s: write these variables as separate declarations (one of them shares its name with a public one)' % s.where(it.a))

    def makes_static(self, a, b):
        """the text holds a function-local static or a lambda"""
        t = self.s.m[a:b]
        if re.search(r'\bstatic\b(?!\s+(?:const\s+)?(?:%s)\s+\w+\s*\()' % 'void', t) and re.search(r'\bstatic\b(?!\s+const\s+(?:%s)\s+k?\w+\s*=)' % '|'.join(BUILTIN), t):
            return True
        if any(re.search(r'\b%s\b' % w, t) for w in self.s.staticmac):
            return True
        return bool(re.search(r'\[\s*[&=]?\s*(?:&?\w+\s*,?\s*)*\]\s*(?:\([^()]*\)\s*(?:->\s*\w+\s*)?)?\{', t))

    def shares(self):
        """which function goes into which part: runs of the source of about equal code size"""
        s = self.s
        mine = []
        for it in s.items:
            if it.kind in ('type', 'typevar') and self.makes_static(it.a, it.typeend or it.b):
                it.decls_out = self.inner(it)
            if it.kind != 'func':
                continue
            if it.tmpl:
                if self.makes_static(it.body, it.b):
                    raise Bad('%s: a static or a lambda inside template %s' % (s.where(it.a), it.name))
                continue
            if it.inline:
                if not self.makes_static(it.body, it.b):
                    continue
                it.inline = False
                self.notes.append('%s: inline function %s holds a static, so it is made in one part' % (s.where(it.a), it.name))
            it.weight = 60 + len(squeeze(s.m[it.body:it.b]))
            if self.is_small(it):
                it.small = True
                continue
            mine.append(it)
        if not mine:
            raise Bad('%s: no function to share out' % os.path.basename(s.path))
        first = VARIABLE * sum(len(i.decls) for i in s.items if i.kind in ('var', 'typevar'))
        lo, hi = max(i.weight for i in mine), first + sum(i.weight for i in mine)

        def fill(cap):
            k, w = 1, min(first, cap - mine[0].weight)
            for i in mine:
                if w + i.weight > cap:
                    k, w = k + 1, 0
                w += i.weight
                i.part = k
            return k
        while lo < hi:
            mid = (lo + hi) // 2
            if fill(mid) <= self.n:
                hi = mid
            else:
                lo = mid + 1
        fill(lo)
        self.mine = mine

    def is_small(self, it):
        """a private function of a few lines whose call costs about as much as its work. Not one that builds text or lists (the
        call is nothing beside that), and not one the compiler never puts into its caller (a fault guard, a fixed-place function)."""
        s = self.s
        if it.weight - 60 > SMALL or it.member or not (it.static or '' in it.scope):
            return False
        head, body = s.m[it.a:it.body], s.m[it.body:it.b]
        if 'std::' in body or '"' in body or re.search(r'\bstd::\w+[^&*]*$', head.split('(')[0]) or '...' in head or '__declspec' in head:
            return False
        if re.search(r'\b(?:__try|_?alloca|_ReturnAddress|_AddressOfReturnAddress|__asm)\b', body):
            return False
        return not self.makes_static(it.body, it.b)

    def inner(self, it):
        """functions written inside a type whose body holds a static or a lambda: such a body is made in part 1 only, as a
        definition after the type - [(start of the function, its body's start, its end, the definition's text)]"""
        s, m = self.s, self.s.m
        a = m.index('{', it.a)
        z = s.pair[a]
        out = []
        p = a + 1
        while p < z:
            x = re.compile(r'[;{(\[]').search(m, p, z)
            if not x:
                break
            j = x.start()
            while m[j] in '([':
                x = re.compile(r'[;{(\[]').search(m, s.pair[j] + 1, z)
                j = x.start()
            if m[j] == ';':
                p = j + 1
                continue
            end = s.pair[j] + 1
            head = re.sub(r'^\s*(?:(?:public|private|protected)\s*:(?!:)\s*)*', lambda q: ' ' * len(q.group()), m[p:j])
            if self.makes_static(j, end):
                f = s.flat(head)
                q = f.find('(')
                if q < 0 or '<' in f or not it.name or any(p <= d[0] < end for d in s.dirs):
                    raise Bad('%s: a static or a lambda inside type %s, in a form this tool does not know' % (s.where(j), it.name))
                close = p + q + m[p + q:].index(')') if '(' not in m[p + q + 1:s.pair[p + q]] else s.pair[p + q]
                if '=' in m[p + q:close]:
                    raise Bad('%s: a default value on a function inside type %s that holds a static - define it outside the type' % (s.where(j), it.name))
                h = f[:q].rstrip()
                nm = re.search(r'(~?\s*%s|operator\s*[^\s\w]+)$' % ID, h)
                ret = ' '.join(w for w in h[:nm.start()].split() if w not in ('static', 'inline', 'virtual', 'explicit'))
                text = ''.join(c if y == ' ' and c in ' \t' or y not in ' \r\n' else ' ' for c, y in zip(s.t[p + q:end], m[p + q:end]))
                out.append((p, close + 1, j, end, ' %s %s::%s%s' % (ret, it.name, nm.group(1).strip(), re.sub(r'  +', ' ', text) if '\x01' not in m[p + q:end] else text)))
                self.notes.append('%s: %s::%s holds a static, so its body is made in part 1' % (s.where(j), it.name, nm.group(1).strip()))
            p = end
        return out


HEADERS = {}


def included(src):
    """every header of this project the source reads, in full"""
    seen = {}
    todo = [(os.path.dirname(src.path), src.t)]
    while todo:
        folder, text = todo.pop()
        for x in re.finditer(r'^[ \t]*#[ \t]*include[ \t]*"([^"]+)"', text, re.M):
            p = os.path.normpath(os.path.join(folder, x.group(1)))
            if not os.path.isfile(p):
                p = os.path.normpath(os.path.join(os.path.dirname(src.path), '..', 'common', x.group(1)))
            if p in seen or not os.path.isfile(p):
                continue
            with open(p, 'rb') as f:
                seen[p] = f.read().decode('latin-1')
            todo.append((os.path.dirname(p), seen[p]))
    return seen


def headers_names(src):
    """(header, scope) -> names declared as functions or variables in that scope there"""
    out = {}
    for p in included(src):
        h = header(p)
        if h is None:
            continue
        for it in h.items:
            names = out.setdefault((os.path.basename(p), it.scope), set())
            if it.kind in ('func', 'proto', 'var'):
                names.update([d[0] for d in it.decls] or [it.name])
            elif it.kind == 'shared':
                names.update(re.findall(r'(%s)\s*(?:\[[^\]]*\]\s*)*[;,]' % ID, h.m[it.a:it.b]))
    return out


def header(p):
    if p not in HEADERS:
        try:
            HEADERS[p] = Source(p)
        except Bad as e:
            HEADERS[p] = None
            UNREAD.append('%s (%s)' % (os.path.basename(p), e))
    return HEADERS[p]


UNREAD = []


# ---------------------------------------------------------------------------------------------------------- writing a part

def keep_lines(t):
    return re.sub(r'[^\r\n]+', '', t)


def drop_words(m, a, b, words):
    """edits that blank the leading words of a declaration"""
    out = []
    p = a
    while True:
        x = re.compile(r'\s*(__declspec\s*\([^()]*(?:\([^()]*\))?[^()]*\)|[A-Za-z_]\w*)').match(m, p, b)
        if not x:
            break
        w = x.group(1)
        if w in words:
            out.append((x.start(1), x.end(1), ' ' * len(w)))
        elif w not in LEAD and not w.startswith('__declspec'):
            break
        p = x.end()
    return out


def no_size(text, name):
    """the [] of an array written without its size"""
    return re.search(r'\b%s\s*\[(\s*)\]' % re.escape(name), text) if '[' in text else None


def array_size(src, d):
    """number of elements of a [] array, counted in its start value"""
    ini = src.m[d[3] + 1:d[2]].strip()
    if not ini.startswith('{'):
        raise Bad('%s: %s[] has a start value this tool cannot count - write its size' % (src.where(d[1]), d[0]))
    a = src.m.index('{', d[3])
    b = src.pair[a]
    n, i, some = 0, a + 1, False
    while i < b:
        c = src.m[i]
        if c in OPEN:
            i = src.pair[i]
            some = True
        elif c == ',':
            n += 1
            some = False
        elif not c.isspace():
            some = True
        i += 1
    return n + (1 if some else 0)


def edits(plan, k):
    """the changes that turn the source into part k: [(start, end, new text)], in order"""
    s = plan.s
    m = s.m
    out = []
    here = plan.here
    first = '/* part %d of %d of %s, made by tools/split_big_sources.py for this build - change %s, not this file */ ' \
        % (k, plan.n, os.path.basename(s.path), os.path.basename(s.path))
    glob_own = any(i.wrap and not i.scope for i in s.items)
    glob_anon = any(i.kind == 'open' and i.name == '' and not i.scope for i in s.items)
    if glob_own:
        first += 'namespace %s {} using namespace %s; ' % (s.own, s.own)
    if glob_anon:
        first += 'namespace %s {} using namespace %s; ' % (s.anon, s.anon)
    out.append((0, 0, first))
    for a, b, t in s.dirs:
        x = re.match(r'(#\s*include\s*")([^"]+)"', t)
        if x and os.path.isfile(os.path.join(os.path.dirname(s.path), x.group(2))):
            out.append((a + x.start(2), a + x.start(2), here))
    opened = set()
    for it in s.items:
        if it.kind == 'open':
            if it.keep:
                continue
            sc = it.scope + (it.name,)
            if it.name == '':
                b = m.index('{', it.a)
                out.append((b, b, s.anon + ' '))
            if it.name != 'extern "C"' and sc not in opened:
                opened.add(sc)
                own = any(i.wrap and i.scope == sc for i in s.items)
                anon = any(i.kind == 'open' and i.name == '' and i.scope == sc for i in s.items)
                t = ''.join(' namespace %s {} using namespace %s;' % (w, w) for w, y in ((s.own, own), (s.anon, anon)) if y)
                if t:
                    out.append((it.b, it.b, t))
            continue
        for p, close, j, z, text in it.decls_out:
            tail = ' const' if re.match(r'\s*const\b', m[close:j]) else ''
            out.append((close, z, tail + ';' + keep_lines(s.t[close:z])))
        if it.decls_out and k == 1:
            if it.kind != 'type':
                raise Bad('%s: a type and a variable in one declaration, the type holding a static' % s.where(it.a))
            out.append((it.b, it.b, ''.join(x[4] for x in it.decls_out)))
        if it.kind not in ('func', 'proto', 'var', 'typevar'):
            continue
        e = []
        gone = False
        end = ''
        if it.kind == 'proto' or (it.kind == 'func' and (it.tmpl or it.inline or it.small)):
            a = it.a
            if it.tmpl:
                a = m.index('>', it.a) + 1
                if '<' in m[m.index('<', it.a) + 1:a]:
                    raise Bad('%s: a template of a template' % s.where(it.a))
            e += drop_words(m, a, it.b, ('static',))
            if it.small:
                e.append((it.a, it.a, 'inline '))
        elif it.kind == 'func':
            if it.part == k:
                e += drop_words(m, it.a, it.body, ('static', 'inline', '__inline', '__forceinline'))
            elif it.member:
                e.append((it.a, it.b, keep_lines(s.t[it.a:it.b])))
                gone = True
            else:
                e += drop_words(m, it.a, it.body, ('static', 'inline', '__inline', '__forceinline'))
                e.append((it.body, it.b, ';' + keep_lines(s.t[it.body:it.b])))
        else:
            e += drop_words(m, it.a, it.b, ('static',))
            if k == 1:
                if it.note == 'const' and it.kind == 'var':          # named first, so the constant is known to the other parts
                    named = []
                    for d in it.decls:
                        t = ' '.join(re.sub(r'\bstatic\b', '', m[d[1]:d[2] if d[3] is None else d[3]]).split())
                        named.append(re.sub(r'\[\s*\]', '[%d]' % array_size(s, d), t, count=1) if no_size(t, d[0]) else t)
                    e.append((it.a, it.a, 'extern %s; ' % ', '.join(named)))
                if it.kind == 'typevar':
                    e.append((it.typeend, it.typeend, '; ' + ('extern const ' if it.note == 'const' else '') + it.type_name(s)))
                for d in it.decls:
                    if no_size(m[d[1]:d[3] or d[2]], d[0]):
                        end += ' typedef char %s_size_is_right[(sizeof(%s) / sizeof(%s[0]) == %d) ? 1 : -1];' % (d[0], d[0], d[0], array_size(s, d))
            elif it.member:
                e = [(it.a, it.b, keep_lines(s.t[it.a:it.b]))]
                gone = True
            else:
                if it.kind == 'typevar':
                    e.append((it.typeend, it.typeend, '; extern ' + ('const ' if it.note == 'const' else '') + it.type_name(s)))
                else:
                    e.append((it.a, it.a, 'extern '))
                for d in it.decls:
                    x = no_size(m[d[1]:d[3] or d[2]], d[0])
                    if x:
                        e.append((d[1] + x.start(1), d[1] + x.end(1), str(array_size(s, d))))
                    if d[3] is not None:
                        e.append((d[3], d[2], keep_lines(s.t[d[3]:d[2]])))
        if it.wrap and not gone:
            e.insert(0, (it.a, it.a, 'namespace %s { ' % s.own))
            end += ' }'
        if end:
            e.append((it.b, it.b, end))
        out += e
    return sorted(out, key=lambda x: (x[0], x[1]))


def type_name(self, s):
    return re.search(r'\b(?:struct|class|union|enum)\s+(%s)' % ID, s.m[self.a:self.typeend]).group(1)


Item.type_name = type_name


def apply(t, ed):
    out = []
    p = 0
    for a, b, new in ed:
        if a < p:
            raise Bad('two changes of one place (offset %d)' % a)
        out.append(t[p:a])
        out.append(new)
        p = b
    out.append(t[p:])
    return ''.join(out)


# ---------------------------------------------------------------------------------------------------------- the checks

STATIC_EXTERN = re.compile(r'\b(?:static|extern)\b')


def squeeze(s):
    return ''.join(s.split())


def digest(s):
    return hashlib.sha1(s.encode('latin-1')).hexdigest()


def check_parts(plan, paths):
    """reads the written parts back with the same reader the source went through and compares piece by piece"""
    s = plan.s
    bad = []
    parts = [Source(p) for p in paths]
    ours = (s.own, s.anon)
    out_defs = dict(((it.name, x[4].split('::')[1].split('(')[0].strip()), it) for it in s.items for x in it.decls_out)

    def facts(q):
        """(funcs with a body, prototypes, variables made, variables only named, constants, types, statics left)"""
        f = collections.defaultdict(list)
        for it in q.items:
            sc = tuple('' if x == s.anon else x for x in it.scope if x != s.own)
            ln = q.line(it.a)
            text = q.t[it.a:it.b]
            names = [d[0] for d in it.decls] or [it.name]
            if it.kind == 'func':
                f['func'].append((sc, ln, it.name, digest(squeeze(text[it.body - it.a:])), it.inline or it.tmpl))
            elif it.kind == 'proto':
                f['proto'].append((sc, ln, it.name))
            elif it.kind in ('var', 'typevar'):
                f['var'].append((sc, ln, tuple(names), it))
            elif it.kind == 'shared' and re.match(r'extern\b', q.m[it.a:it.b]):
                f['extern'].append((sc, ln, squeeze(q.m[it.a:it.b])))
            if it.kind in ('type', 'typevar'):
                f['type'].append((sc, ln, it.name if it.kind == 'type' else it.type_name(q), digest(squeeze(re.sub(r'\bstatic\b', '', q.m[it.a:it.typeend or it.b])).rstrip(';'))))
            if it.static:
                f['static'].append((ln, it))
        return f
    src = facts(s)
    got = [facts(q) for q in parts]
    # 1. each function's body in exactly one part, unchanged; its declaration in the others
    where = collections.defaultdict(list)
    for k, g in enumerate(got):
        for sc, ln, nm, h, every in g['func']:
            where[(sc, ln, nm, h)].append(k + 1)
    want = {}
    items = {}
    for it in s.items:
        if it.kind == 'func':
            items[(it.scope, s.line(it.a), it.name)] = it
    n_every = n_one = n_small = 0
    for sc, ln, nm, h, every in src['func']:
        it = items[(sc, ln, nm)]
        w = where.pop((sc, ln, nm, h), [])
        want[(sc, ln, nm)] = 1
        if it.tmpl or it.inline or it.small:
            n_every += 1
            n_small += 1 if it.small else 0
            if w != list(range(1, plan.n + 1)):
                bad.append('%s:%d %s should stand in every part, stands in %s' % (os.path.basename(s.path), ln, nm, w))
        else:
            n_one += 1
            if len(w) != 1:
                bad.append('%s:%d %s is made in %d parts %s' % (os.path.basename(s.path), ln, nm, len(w), w))
    for (sc, ln, nm, h), w in where.items():
        t, _, f = nm.rpartition('::')
        if (t, f) in out_defs and len(w) == 1:
            continue
        bad.append('part %s holds a function the source does not have there: line %d %s' % (w, ln, nm))
    for k, g in enumerate(got):
        have = set((a, b, c) for a, b, c in g['proto'])
        for (sc, ln, nm), it in items.items():
            if not (it.tmpl or it.inline or it.small or it.member) and it.part != k + 1 and (sc, ln, nm) not in have:
                bad.append('part %d has no declaration of %s (line %d)' % (k + 1, nm, ln))
    # 2. each variable made in part 1 only, with its own start value; only named in the others
    cname = {}
    for it in s.items:
        if it.kind in ('var', 'typevar'):
            cname[(it.scope, s.line(it.a), it.decls[0][0])] = it
    nvar = sum(len(i.decls) for i in cname.values())
    for k, (q, g) in enumerate(zip(parts, got)):
        made = {}
        consts = 0
        for sc, ln, names, it in g['var']:
            key = (sc, ln, names[0])
            o = cname.get(key)
            if o is None:
                if all(object_const(q, d, it.decls[0]) for d in it.decls):
                    consts += 1
                    continue
                bad.append('part %d makes a variable the source does not: line %d %s' % (k + 1, ln, names[0]))
                continue
            a, b = o.a, o.b
            x, y = it.a, it.b
            if o.kind != 'typevar' and squeeze(STATIC_EXTERN.sub('', s.t[a:b])) != squeeze(STATIC_EXTERN.sub('', q.t[x:y])):
                bad.append('part %d: %s (line %d) is not the source\'s text' % (k + 1, names[0], ln))
            made[key] = 1
        if consts != sum(1 for i in s.items if i.kind == 'const'):
            bad.append('part %d has %d plain constants, the source %d' % (k + 1, consts, sum(1 for i in s.items if i.kind == 'const')))
        externs = set((a, b) for a, b, c in g['extern'])
        for key, o in cname.items():
            if k == 0 and o.kind == 'var' and key not in made and not (o.note == 'const' and (key[0], key[1]) in externs):
                bad.append('part 1 does not make %s (line %d)' % (key[2], key[1]))
            if k > 0 and key in made:
                bad.append('%s (line %d) is made in part %d too' % (key[2], key[1], k + 1))
            if k > 0 and not o.member and (key[0], key[1]) not in externs:
                bad.append('part %d does not name %s (line %d)' % (k + 1, key[2], key[1]))
        for ln, it in g['static']:
            if it.kind != 'var' or not all(object_const(q, d, it.decls[0]) for d in it.decls):
                bad.append('part %d line %d: "static" is left on %s' % (k + 1, ln, it.name))
        # 3. every type in every part, unchanged
        moved_out = set(a for a, b in out_defs)
        if sorted(x for x in g['type'] if x[2] not in moved_out) != sorted(x for x in src['type'] if x[2] not in moved_out):
            bad.append('part %d: the types differ from the source\'s' % (k + 1))
    # 4. every line of the source stands in at least one part, on its own line number
    lines = s.t.split('\n')
    pl = [re.sub(r'(#\s*include\s*")' + re.escape(plan.here), r'\1', q.t).split('\n') for q in parts]
    for k, x in enumerate(pl):
        if len(x) != len(lines):
            bad.append('part %d has %d lines, the source %d' % (k + 1, len(x), len(lines)))
    moved = set()
    for it in s.items:
        for p, close, j, z, text in it.decls_out:
            moved.update(range(s.line(close), s.line(z) + 1))
    if not bad:
        rub = re.compile(r'\bnamespace sw_\w+ \{\} using namespace sw_\w+;|\bnamespace %s\b|\b%s\b|\bstatic\b|\binline\b|\bextern\b|\bconst\b|[{};\s]+' % (s.own, s.anon))
        for i, x in enumerate(lines):
            if i + 1 in moved or any(x == y[i] for y in pl):
                continue
            c = rub.sub('', x)
            if c and not any(c in rub.sub('', y[i]) for y in pl):
                # a line holding the end of one part's function and the start of the next stands in two parts, piece by piece
                a = self_start(s, i)
                its = [q for q in s.items if q.a < a + len(x) and q.b > a]
                if len(its) < 2 and not (its and (its[0].kind == 'typevar')):
                    bad.append('line %d of the source stands in no part: %s' % (i + 1, x.strip()[:80]))
    return bad, dict(functions=n_one, every=n_every, small=n_small, variables=nvar)


def self_start(s, i):
    return s.nl[i - 1] + 1 if i else 0


def check_headers(src):
    """file-private state in a header of this project: one copy for each part instead of one for the source"""
    out = []
    for p in sorted(included(src)):
        h = header(p)
        if h is None:
            out.append('%s could not be read' % os.path.basename(p))
            continue
        for it in h.items:
            priv = it.static or '' in it.scope
            if it.kind in ('var', 'typevar') and priv and not all(object_const(h, d, it.decls[0]) for d in it.decls):
                out.append('%s: private variable %s' % (h.where(it.a), it.name))
            elif it.kind == 'func' and priv:
                t = h.m[it.body:it.b]
                if re.search(r'\bstatic\b(?!\s+const\b)', t) or any(re.search(r'\b%s\b' % w, t) for w in h.staticmac):
                    out.append('%s: private function %s holds a static' % (h.where(it.a), it.name))
    return out


def check_clashes(plan):
    """types, inline functions and templates of this source outside an unnamed namespace, and the statics that could not go into
    sw_own_*, against every other source of the plugin: the linker would keep one of two without a word"""
    s = plan.s
    mine = {}
    for it in s.items:
        if '' in it.scope:
            continue
        if it.kind in ('type', 'typevar') and it.name:
            mine[(it.scope, it.name)] = it
        elif it.kind == 'func' and (it.inline or it.tmpl) and not it.wrap:
            mine[(it.scope, it.name)] = it
        elif it.kind in ('func', 'var') and not it.wrap and plan.private(it):
            mine[(it.scope, it.name)] = it
    names = re.compile(r'\b(?:%s)\b' % '|'.join(sorted(set(k[1] for k in mine)))) if mine else None
    out = []
    base = os.path.dirname(s.path)
    for p in sorted(glob.glob(os.path.join(base, '*.cpp')) + glob.glob(os.path.join(base, 'net', '*.cpp')) + glob.glob(os.path.join(base, '..', 'common', '*.cpp'))):
        if os.path.normcase(os.path.abspath(p)) == os.path.normcase(os.path.abspath(s.path)):
            continue
        with open(p, 'rb') as f:
            t = f.read().decode('latin-1')
        if s.own in t or s.anon in t:
            out.append('%s uses the name %s or %s' % (os.path.basename(p), s.own, s.anon))
        if names is None or not names.search(t):
            continue
        try:
            o = Source(p)
        except Bad as e:
            out.append('not read: %s' % e)
            continue
        for it in o.items:
            if '' in it.scope or it.kind not in ('type', 'typevar', 'func', 'var'):
                continue
            q = mine.get((it.scope, it.name))
            if q is not None and not (it.kind in ('func', 'var') and it.static):
                same = squeeze(o.m[it.a:it.b]) == squeeze(s.m[q.a:q.b])
                if it.kind == 'func' and q.kind == 'func' and squeeze(o.m[it.a:it.body]) != squeeze(s.m[q.a:q.body]):
                    continue
                if not same:
                    out.append('%s and %s: %s' % (s.where(q.a), o.where(it.a), it.name))
    return out


def check_inner_externs(plan):
    """`extern` written inside a function that moves into sw_own_*: it would name a variable of sw_own_*, not of the scope"""
    s = plan.s
    return ['%s: %s declares an extern inside itself' % (s.where(i.a), i.name) for i in s.items
            if i.kind == 'func' and i.wrap and re.search(r'\bextern\b', s.m[i.body:i.b])]


# ---------------------------------------------------------------------------------------------------------- compiled objects

FUNCLET = re.compile(rb'\?(?:dtor|catch|filt|fin)\$')       # pieces of a function's error handling, named like variables


def symbols(path):
    """(name, section, storage class) of each symbol of a compiled object, the big object form included"""
    with open(path, 'rb') as f:
        d = f.read()
    if d[:4] == b'\0\0\xff\xff':
        ptab, n = struct.unpack_from('<II', d, 48)
        size, fmt = 20, '<8sIiHBB'
    else:
        ptab, n = struct.unpack_from('<II', d, 8)
        size, fmt = 18, '<8sIhHBB'
    st = ptab + n * size
    skip = 0
    for nm, val, sec, typ, cls, aux in struct.iter_unpack(fmt, d[ptab:st]):
        if skip:
            skip -= 1
            continue
        skip = aux
        if sec <= 0 or cls not in (2, 3):
            continue
        if nm[:4] == b'\0\0\0\0':
            o = st + struct.unpack_from('<I', nm, 4)[0]
            nm = d[o:d.index(b'\0', o)]
        else:
            nm = nm.rstrip(b'\0')
        if nm[:1] == b'?' and not FUNCLET.match(nm):
            yield nm.decode('latin-1'), sec, cls


HASH = re.compile(r'\?A0x[0-9a-f]{8}')
MUTABLE = re.compile(r'@(?:3|4).*[AC]$')


def waited(folder):
    """what to say when one file kept the compile going after all the others: its place in the order is wrong"""
    t = sorted((os.path.getmtime(p), os.path.basename(p)) for p in glob.glob(os.path.join(folder, '*.obj')))
    if len(t) > 8 and t[-1][0] - t[-2][0] > 20:
        return '  note: the compile waited %d s for %s alone - give it a larger number in SECONDS' % (t[-1][0] - t[-2][0], t[-1][1])
    return ''


def check_objects(folder):
    """0 = no private symbol is made by two parts of one source"""
    groups = collections.defaultdict(list)
    for p in glob.glob(os.path.join(folder, '*.obj')):
        x = re.match(r'(.+)_(\d+)$', os.path.splitext(os.path.basename(p))[0])
        if x and x.group(1) in PARTS:
            groups[x.group(1)].append((int(x.group(2)), p))
    if not groups:
        print('SPLIT OBJECTS: FAIL - no parts in %s' % folder)
        return 1
    bad = []
    hashes = collections.defaultdict(set)
    for stem, ps in sorted(groups.items()):
        seen = {}
        for k, p in sorted(ps):
            for nm, sec, cls in symbols(p):
                h = HASH.search(nm)
                if h and '<lambda' in nm:
                    hashes[h.group()].add('%s_%d' % (stem, k))
                if cls == 3 and MUTABLE.search(nm):          # a variable private to one object
                    key = HASH.sub('?A0x', nm)
                    if seen.setdefault(key, k) != k:
                        bad.append('%s: private variable in parts %d and %d: %s' % (stem, seen[key], k, nm))
                elif h and cls == 2 and MUTABLE.search(nm) and '<lambda' not in nm:
                    key = HASH.sub('?A0x', nm)
                    if seen.setdefault(key, k) != k:
                        bad.append('%s: variable of an unnamed namespace in parts %d and %d: %s' % (stem, seen[key], k, nm))
    for h, w in sorted(hashes.items()):
        if len(w) > 1:
            bad.insert(0, 'lambdas of %s share one private name space (%s): the linker would take one for another' % (', '.join(sorted(w)), h))
    for x in bad[:60]:
        print('  ' + x)
    if waited(folder):
        print(waited(folder))
    print('SPLIT OBJECTS: %s - %s, %d faults' % ('FAIL' if bad else 'ok', ', '.join('%s %d parts' % (a, len(b)) for a, b in sorted(groups.items())), len(bad)))
    return 1 if bad else 0


# ---------------------------------------------------------------------------------------------------------- the command

def inputs_hash(a, stem, paths):
    """one hash over everything that decides the parts and their checks, and the parts themselves; '' = a part is not there"""
    h = hashlib.sha256()
    files = [os.path.abspath(__file__)]
    for top in (a.src, os.path.join(a.src, '..', 'common')):
        for d, dirs, names in os.walk(top):
            dirs[:] = sorted(x for x in dirs if x.lower() not in ('obj', 'third_party'))
            files += [os.path.join(d, x) for x in sorted(names) if x.lower().endswith(('.cpp', '.h', '.inl'))]
    h.update(('%s %d %s' % (stem, len(paths), os.path.relpath(a.src, a.out))).encode())
    for p in files + paths:
        try:
            with open(p, 'rb') as f:
                h.update(p.encode('utf-8', 'replace') + hashlib.sha256(f.read()).digest())
        except OSError:
            return ''
    return h.hexdigest()


def part_paths(stem, a):
    return [os.path.join(a.out, '%s_%d.cpp' % (stem, k)) for k in range(1, (a.parts or PARTS.get(stem, 6)) + 1)]


def one(stem, a):
    """(0 or 1, what to print) for one source"""
    said = io.StringIO()
    try:
        return run_one(stem, a, lambda x: said.write(x + '\n')), said.getvalue()
    except Bad as e:
        return 1, said.getvalue() + 'SPLIT %s.cpp: FAIL - %s\n' % (stem, e)


def run_one(stem, a, say):
    made = os.path.join(a.out, stem + '.made') if a.out else ''
    paths = part_paths(stem, a) if a.out else []
    if not a.check and not a.list and os.path.isfile(made):
        with open(made, encoding='utf-8') as f:
            was = f.read().split('\n', 1)
        if was[0] and was[0] == inputs_hash(a, stem, paths):
            say(was[1].rstrip('\n').replace(': ok - ', ': ok, kept as they are - '))
            return 0
    src = Source(os.path.join(a.src, stem + '.cpp'))
    n = a.parts or PARTS.get(stem, 6)
    plan = Plan(src, n)
    if a.list:
        for x in plan.notes:
            say('  ' + x)
        for i in plan.mine:
            say('  part %d %s %s (%d)' % (i.part, src.where(i.a), i.name, i.weight))
        for i in src.items:
            if i.small:
                say('  every part %s %s (%d)' % (src.where(i.a), i.name, i.weight))
        return 0
    if len(set(i.part for i in plan.mine)) != n:
        raise Bad('only %d of %d parts would hold a function' % (len(set(i.part for i in plan.mine)), n))
    plan.here = os.path.relpath(a.src, a.out).replace('\\', '/') + '/'          # from the parts to the source's own headers
    texts = [apply(src.t, edits(plan, k)).encode('latin-1') for k in range(1, n + 1)]
    bad = []
    if not a.check:
        if not os.path.isdir(a.out):
            os.makedirs(a.out, exist_ok=True)
        if os.path.isfile(made):
            os.remove(made)
        for p in glob.glob(os.path.join(a.out, stem + '_*.cpp')):
            if p not in paths:
                os.remove(p)
    for p, t in zip(paths, texts):
        old = None
        if os.path.isfile(p):
            with open(p, 'rb') as f:
                old = f.read()
        if old == t:
            continue
        if a.check:
            raise Bad('%s is not what %s.cpp gives now' % (p, stem))
        with open(p, 'wb') as f:
            f.write(t)
    b, count = check_parts(plan, paths)
    bad += b
    bad += ['a private variable in a header would exist once for each part - ' + x for x in check_headers(src)]
    bad += check_inner_externs(plan)
    bad += ['two different things with one name - ' + x for x in check_clashes(plan)]
    for x in plan.notes:
        say('  note: ' + x)
    for k in range(1, n + 1):
        i = [y for y in plan.mine if y.part == k]
        say('  part %d: %d functions, source lines %d-%d, %d code characters%s'
            % (k, len(i), src.line(i[0].a), src.line(i[-1].b - 1), sum(y.weight for y in i), ', and every variable' if k == 1 else ''))
    for x in bad[:60]:
        say('  FAULT: ' + x)
    last = ('SPLIT %s.cpp: %s - %d parts, %d functions each in one part, %d in every part (%d of them small private ones), %d variables in part 1, %d faults'
            % (stem, 'FAIL' if bad else 'ok', n, count['functions'], count['every'], count['small'], count['variables'], len(bad)))
    say(last)
    if not bad and not a.check:
        with open(made, 'w', encoding='utf-8') as f:
            f.write(inputs_hash(a, stem, paths) + '\n' + last + '\n')
    return 1 if bad else 0


def write_order(a):
    """the list the compiler reads: the parts first, then every other source, the largest first"""
    key = lambda p: os.path.normcase(os.path.abspath(p))
    want = collections.Counter(key(p) for s in a.names for p in part_paths(s, a))
    out = key(a.out)
    parts = [p for p in a.compile if os.path.dirname(key(p)) == out]
    got = collections.Counter(key(p) for p in a.compile)
    bad = ['%s is not in the build\'s list' % os.path.basename(p) for p in sorted(want) if p not in got]
    bad += ['%s is in the build\'s list, but is no part' % p for p in parts if key(p) not in want]
    bad += ['%s stands in the build\'s list %d times' % (p, n) for p, n in got.items() if n > 1]
    bad += ['%s is compiled whole as well as in parts' % p for p in a.compile
            if key(p) in [key(os.path.join(a.src, s + '.cpp')) for s in a.names]]
    bad += ['%s is not there' % p for p in a.compile if not os.path.isfile(p)]
    for x in bad:
        print('  FAULT: ' + x)
    if bad:
        print('SPLIT ORDER: FAIL - %d faults' % len(bad))
        return 1
    def place(p):
        name = os.path.splitext(os.path.basename(p))[0]
        if p in parts:
            name = re.sub(r'_\d+$', '', name)
        return (-SECONDS.get(name, 150 if p in parts else 0), -os.path.getsize(p), p)
    order = sorted(a.compile, key=place)
    with open(a.order, 'w', encoding='ascii', newline='\r\n') as f:
        f.write('\n'.join(order) + '\n')
    print('SPLIT ORDER: ok - %d parts and %d other sources, the longest compiles first' % (len(parts), len(order) - len(parts)))
    return 0


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('names', nargs='*')
    ap.add_argument('--src', default=SRC)
    ap.add_argument('--out')
    ap.add_argument('--parts', type=int)
    ap.add_argument('--check', action='store_true')
    ap.add_argument('--list', action='store_true')
    ap.add_argument('--objects')
    ap.add_argument('--order')
    ap.add_argument('--compile', nargs='+', default=[])
    a = ap.parse_args()
    if a.objects:
        return check_objects(a.objects)
    if not a.names or not (a.out or a.list) or bool(a.order) != bool(a.compile):
        ap.error('name a source and --out; --order and --compile go together')
    if len(a.names) > 1:                                    # side by side: each source keeps one core busy for some seconds
        with ProcessPoolExecutor(min(4, len(a.names))) as pool:
            got = list(pool.map(one, a.names, [a] * len(a.names)))
    else:
        got = [one(a.names[0], a)]
    for r, text in got:
        sys.stdout.write(text)
    if any(r for r, text in got):
        return 1
    return write_order(a) if a.order else 0


if __name__ == '__main__':
    sys.exit(main())
