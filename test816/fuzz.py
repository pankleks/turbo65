#!/usr/bin/env python3
# (C) 2026, Krzysztof Heim. Same licence as cc65 (zlib), see LICENSE.
"""fuzz.py - random C programs: does cc65's code compute what gcc's does?

fuzz.py [--n 1000] [--seed 1] [--jobs N] [--reduce SEED] [--mode 65816|65C02|both|65C02+|6502+|turbo] [--some N]

Every program is printed twice from one tree: for cc65 as plain C, for the
compiler of this computer with a cast to the type of the C standard for an int
of 16 bits after every operation. The output (checksums) of both must be the
same with every set of options. A failure is printed with its seed; --show SEED
prints the program, --reduce SEED makes it smaller first.

Programs from seed 10000000 on also have
- arrays indexed with sums, differences, products and shifts of signed variables, negative in part, from any place in the array on:
  (a + 2)[i * 3 - j * 4], fields and rows in the same way, elements of 1, 2, 3, 4, 6 and 12 bytes, some arrays at the lowest and highest
  addresses (LOW, HIGH). The program for gcc checks each index;
- volatile objects, also at fixed addresses in the I/O page. Every access is counted: the simulator's list (address, size, read or
  write) must have the same accesses as the C program's in each statement, those of one object in the same order.
Programs from seed 20000000 on also have
- loops with a second way in, one in the other, and ways out of both (goto);
- setjmp and longjmp, also from other functions; variables keep the values they had at the longjmp;
- functions called by assembly code, signal/raise and bsearch;
- an interrupt after each 1 to N instructions that calls functions of the program;
- 2 to 4 files.
Programs from seed 30000000 on (some of them with what those from 10000000 on have) also have
- functions that begin with a loop, which changes a parameter, or with a test of the last one, and calls behind a comparison of the
  argument; the same expression several times;
- counters of a char beside limits of 16 bits, steps like v = (unsigned char) v + 3 of an int;
- a value that is stored, cut to a byte and tested; two ways that end with nearly the same code;
- loops of two or three rounds with a return before the next division;
- static variables that __asm__ reads and writes, the low byte of an address, members of returned structs;
- now and then an array of more than 32 KB.

A program that takes too long with every set of options is skipped only if the other code generator (cc65 -O for the 65C02) needs as
much time for it.

Build the tools and the libraries sim816 and sim65c02 first. Environment:
HOSTCC (gcc or clang), CC65_REF (directory of another cc65, to see whether it
has the same fault), TMPDIR.
"""
import argparse, copy, os, random, re, subprocess, sys, shutil, tempfile, time
from concurrent.futures import ThreadPoolExecutor

CNAME = {'sc': 'signed char', 'uc': 'unsigned char', 'i': 'int', 'u': 'unsigned', 'l': 'long', 'ul': 'unsigned long'}
GNAME = {'sc': 'int8_t', 'uc': 'uint8_t', 'i': 'int16_t', 'u': 'uint16_t', 'l': 'int32_t', 'ul': 'uint32_t'}
TYPES = ['sc', 'uc', 'uc', 'uc', 'i', 'i', 'i', 'u', 'u', 'l', 'ul']
SMALL = ['sc', 'uc', 'uc', 'i', 'i', 'u']
RANK = {'i': 0, 'u': 1, 'l': 2, 'ul': 3}
SIZE = {'sc': 1, 'uc': 1, 'i': 2, 'u': 2, 'l': 4, 'ul': 4}

def prom(t): return 'i' if t in ('sc', 'uc') else t
def common(a, b): return max(prom(a), prom(b), key=RANK.get)        # (a long has all values of an unsigned)

class N:
    """expression: op, type, kids, extra"""
    def __init__(s, op, t, *k, x=None): s.op, s.t, s.k, s.x = op, t, list(k), x

def lit(v, t):
    if t == 'i': return str(v) if v >= 0 else '(%d)' % v
    if t == 'u': return '%du' % v
    if t == 'l': return '%dL' % v if v >= 0 else '(%dL)' % v
    return '%dUL' % v

def E(n, g):
    """print an expression; g: for gcc"""
    k = [E(x, g) for x in n.k]
    c = '(%s)' % GNAME.get(n.t, '') if g else ''
    op = n.op
    if op == 'const': return (c + '(' + lit(n.x, n.t) + ')') if g else lit(n.x, n.t)
    if op == 'var': return n.x
    if op == 'par': return '(%s)' % k[0] if n.k[0].op == 'deref' else k[0]
    if op == 'idx': return '%s[%s]' % (n.x, k[0])
    if op == 'widx': return wide(n, k, g)
    if op == 'raw': return n.x
    if op == 'adr':             # the low byte of an address, less that of the array
        a, i, z, o = n.x
        if g: return '((uint8_t)(%s))' % (k[0] if o == '^' else '%d + %s' % (i * z, k[0]))
        return '((unsigned char)((unsigned char)((unsigned)&%s[%d] %s %s) %s (unsigned)%s))' % (a, 0 if o == '^' else i, o, k[0], '^' if o == '^' else '-', a)
    if op == 'vol': return vol(n, k, g, 'r')
    if op == 'fld': return '%s.%s' % (k[0], n.x)
    if op == 'arrow': return '%s->%s' % (n.x, k[0]) if k else '%s->%s' % n.x
    if op == 'deref': return '*%s' % n.x if not k else '%s[%s]' % (n.x, k[0])
    if op == 'cast': return '((%s)%s)' % ((GNAME if g else CNAME)[n.t], k[0])
    if op in ('+', '-', '*', '&', '|', '^'):
        if g and n.t in ('i', 'u'): return '(%s((uint32_t)%s%s %s (uint32_t)%s%s))' % (c, c, k[0], op, c, k[1])
        return '(%s(%s%s %s %s%s))' % (c, c, k[0], op, c, k[1]) if g else '(%s %s %s)' % (k[0], op, k[1])
    if op in ('/', '%'):
        return '(%s((int64_t)%s%s %s %s%s))' % (c, c, k[0], op, c, k[1]) if g else '(%s %s %s)' % (k[0], op, k[1])
    if op in ('<<', '>>'):
        return '(%s(%s%s %s %s))' % (c, c, k[0], op, k[1]) if g else '(%s %s %s)' % (k[0], op, k[1])
    if op in ('<', '>', '<=', '>=', '==', '!='):
        d = '(%s)' % GNAME[common(n.k[0].t, n.k[1].t)] if g else ''
        return '(%s%s %s %s%s)' % (d, k[0], op, d, k[1])
    if op in ('&&', '||'): return '(%s %s %s)' % (k[0], op, k[1])
    if op == 'neg': return '(%s(-%s%s))' % (c, c, k[0]) if g else '(- %s)' % k[0]
    if op == 'com': return '(%s(~%s%s))' % (c, c, k[0]) if g else '(~%s)' % k[0]
    if op == '!': return '(!%s)' % k[0]
    if op == '?': return '(%s ? %s%s : %s%s)' % (k[0], c, k[1], c, k[2])
    if op == 'call':
        return '%s(%s)' % (n.x[0], ', '.join([('(%s)%s' % (GNAME[t], a)) if g else a for a, t in zip(k, n.x[1])] + n.x[2]))
    if op in ('post', 'pre') and g and n.k[0].k[0].op == 'vol':
        v = n.k[0].k[0]; q = GNAME[n.t]
        return '({ int vo_ = %s; %s v_ = %s; vw(%d, vo_, %d, (%s)(v_ %s 1)); (%s)(v_ %s %d); })' % (
            place(v, g), q, vread(v, 'vo_'), v.x[0], SIZE[n.t], q, n.x[0], q, n.x[0], op == 'pre')
    if op == 'post': return '%s%s' % (k[0], n.x)
    if op == 'pre': return '%s%s' % (n.x, k[0])
    if op == 'asg':             # an assignment, for its value
        if g and n.k[0].op == 'vol': return assign_vol(n.k[0], n.k[1], n.x)
        l = []; P(S('=' if n.x == '=' else 'op=', n.k, x=n.x), g, 0, l)
        return '(%s)' % l[0].rstrip(';')
    raise Exception(op)

def wide(n, k, g):
    """an element: x = [array, ((offset, length) for each dimension)...], '.field' or '')"""
    name, dims, field = n.x
    o = name
    for i, (off, length, *at) in enumerate(dims):        # (at: of a pointer that points to this element)
        o = '%s[%s]' % ('(%s + %d)' % (o, off) if off else o, 'ck(%s, %d, %d)' % (k[i], at[0] if at else off, length) if g else k[i])
    return o + field

# volatile objects: x = (number, name for cc65, length or 0). For gcc they are bytes that only these functions touch
def place(n, g): return '(ck(%s, 0, %d) * %d)' % (E(n.k[0], g), n.x[2], SIZE[n.t]) if n.k else '0'
def vread(n, off): return '(*(%s *)vp(%d, %s, %d))' % (GNAME[n.t], n.x[0], off, SIZE[n.t])
def vol(n, k, g, how):
    if g: return vread(n, place(n, g))
    return '%s[%s]' % (n.x[1], k[0]) if k else n.x[1]
def assign_vol(a, b, op):
    t = GNAME[a.t]
    if op == '=': return '((%s)vw(%d, %s, %d, (%s)%s))' % (t, a.x[0], place(a, 1), SIZE[a.t], t, E(b, 1))
    old = N('var', a.t, x='v_')
    r = N(op, prom(a.t) if op in ('<<', '>>') else common(a.t, b.t), old, b)
    return '({ int vo_ = %s; %s v_ = %s; (%s)vw(%d, vo_, %d, (%s)%s); })' % (place(a, 1), t, vread(a, 'vo_'), t, a.x[0], SIZE[a.t], t, E(r, 1))

class S:
    """statement: op, expressions, blocks, extra"""
    def __init__(s, op, e=(), b=(), x=None): s.op, s.e, s.b, s.x = op, list(e), [list(q) for q in b], x

def P(s, g, ind, out):
    t = '    ' * ind
    e = [E(x, g) for x in s.e]
    op = s.op
    def block(b, i):
        for q in b: P(q, g, i, out)
    if g and op in ('=', 'op=') and s.e[0].op == 'vol': out.append('%s%s;' % (t, assign_vol(s.e[0], s.e[1], '=' if op == '=' else s.x)))
    elif op == 'mark': out.append(t + ('vw(0, 0, 1, 1);' if g else 'vo_mark = 1;'))
    elif op == '=':
        ty = s.e[0].t
        out.append('%s%s %s= %s;' % (t, e[0], '', ('(%s)%s' % (GNAME[ty], e[1])) if g else e[1]))
    elif op == 'op=':
        a, b = s.e; o = s.x
        if g:
            if o in ('<<', '>>'): r = N(o, prom(a.t), a, b)
            else: r = N(o, common(a.t, b.t), a, b)
            out.append('%s%s = (%s)%s;' % (t, e[0], GNAME[a.t], E(r, g)))
        else: out.append('%s%s %s= %s;' % (t, e[0], o, e[1]))
    elif op == 'expr': out.append('%s%s;' % (t, e[0]))
    elif op == 'text': out.append(t + s.x)
    elif op == 'goto':          # loops with a second way in
        kind, l, v, x, at, w, y = s.x
        def head(v, x): return '%sfor (%s = %s; %s %s %s; %s) {' % ('%s', v, x[0], v, '<' if x[2] > 0 else '>', x[1], {1: '++%s', 2: '%s += 2', -1: '--%s'}[x[2]] % v)
        if kind == 'until':
            out.append('%s%s = %d;' % (t, v, at)); out.append('%sif (%s) goto l%d;' % (t, e[0], l)); out.append('%st%d:;' % (t, l))
            block(s.b[0], ind + 1); out.append('%sl%d:;' % (t, l)); block(s.b[1], ind + 1); out.append('%sif (--%s) goto t%d;' % (t, v, l))
        else:
            out.append('%sif (%s) { %s = %d; %sgoto l%d; }' % (t, e[0], v, at, '%s = %d; ' % (w, y[0]) if w else '', l))
            out.append(head(v, x) % t); block(s.b[0], ind + 1)
            if w: out.append(head(w, y) % (t + '    ')); block(s.b[1], ind + 2)
            out.append('%s    l%d:;' % (t, l)); block(s.b[-1], ind + 1 + (w is not None))
            if w: out.append('%s        if (%s) goto x%d;' % (t, e[1], l)); out.append(t + '    }')
            out.append(t + '}')
            if w: out.append('%sx%d:;' % (t, l))
    elif op == 'setjmp':
        out.append('%s{ jmp_buf *old = jp; jmp_buf jb; unsigned char oa = again; jp = &jb;' % t)
        out.append('%sif (setjmp(jb) == 0) {' % t); block(s.b[0], ind + 1); out.append(t + '} else {'); block(s.b[1], ind + 1); out.append(t + '    again = oa;')
        out.append(t + '} jp = old; }')
    elif op == 'hop': out.append('%sif (%s) hop(%d);' % (t, e[0], s.x))
    elif op == 'cb': out.append(t + {'asm': 'call_it(%s);', 'raise': 'signal(3, %s_i); raise(3);', 'find': 'bsearch("a", "b", 1, 1, %s_c);'}[s.x[0]] % ('cb%d' % s.x[1]))
    elif op == 'chk': out.append('%schk((%s)%s);' % (t, 'uint32_t' if g else 'unsigned long', e[0]))
    elif op == 'ptr': out.append('%s%s = &%s;' % (t, s.x, e[0]))
    elif op == 'copy': out.append('%s%s = %s;' % (t, e[0], e[1]))
    elif op == 'if':
        if s.x:                 # the value of an assignment
            l = []; P(s.x, g, 0, l); e = ['(%s)' % l[0].rstrip(';')]
        out.append('%sif (%s) {' % (t, e[0])); block(s.b[0], ind + 1)
        if len(s.b) > 1: out.append(t + '} else {'); block(s.b[1], ind + 1)
        out.append(t + '}')
    elif op == 'for':
        v, a, z, st = s.x
        c = '<' if st > 0 else '>'
        inc = {1: '++%s' % v, 2: '%s += 2' % v, -1: '--%s' % v}[st]
        out.append('%sfor (%s = %s; %s %s %s; %s) {' % (t, v, a, v, c, z, inc)); block(s.b[0], ind + 1); out.append(t + '}')
    elif op == 'loop':          # first statement, step, 'for' or 'do'
        a = []; P(s.x[0], g, 0, a); P(s.x[1], g, 0, a)
        if s.x[2] == 'for': out.append('%sfor (%s %s; %s) {' % (t, a[0], e[0], a[1][:-1])); block(s.b[0], ind + 1); out.append(t + '}')
        else: out.append(t + 'do {'); block(s.b[0], ind + 1); out.append('%s    %s' % (t, a[1])); out.append('%s} while (%s);' % (t, e[0]))
    elif op == 'asm':           # to = from, both one byte with a fixed address
        out.append(t + ('%s = %s;' % s.x if g else '__asm__("lda %%v", %s); __asm__("sta %%v", %s);' % s.x[::-1]))
    elif op == 'while':
        v, n = s.x
        out.append('%s%s = %d;' % (t, v, n)); out.append('%swhile (%s--) {' % (t, v)); block(s.b[0], ind + 1); out.append(t + '}')
    elif op == 'do':
        v, n = s.x
        if n > 8: out.append('%s%s = %d; do ++%s; while (--%s);' % (t, v, n, s.e[0].x, v)); return
        out.append('%s%s = %d;' % (t, v, n)); out.append(t + 'do {'); block(s.b[0], ind + 1); out.append('%s} while (--%s);' % (t, v))
    elif op == 'switch':
        out.append('%sswitch (%s) {' % (t, e[0]))
        for (v, brk), b in zip(s.x, s.b):
            out.append('%s%s:' % (t, 'default' if v is None else 'case %s' % v)); block(b, ind + 1)
            out.append('%s    %s;' % (t, 'break' if brk else ''))
        out.append(t + '}')
    elif op == 'return': out.append('%sreturn%s;' % (t, (' ' + (('(%s)' % GNAME[s.x]) if g else '') + e[0]) if e else ''))
    elif op == 'walk':          # a pointer over an array
        p, arr, n = s.x
        out.append('%sfor (%s = %s; %s != %s + %d; ++%s) {' % (t, p, arr, p, arr, n, p)); block(s.b[0], ind + 1); out.append(t + '}')
    else: raise Exception(op)

class Fn: pass

class Gen:
    def __init__(s, seed):
        s.r = random.Random(seed)
        r = s.r
        s.more = seed >= 30000000; s.ro = []; s.pool = []; s.forced = set(); s.big = None
        s.new = seed >= 10000000 and (not s.more or seed % 3 == 0); s.vol = False; s.volnot = None; s.kptrs = []; s.places = {}; s.rows = []; s.elems = []; s.vols = []
        s.globs = []; s.arrs = []; s.structs = []; s.fns = []
        s.odd = seed >= 20000000 and not s.more; s.nparts = r.choice([2, 2, 3, 4]) if s.odd else 2; s.irqs = r.choice([500, 3000, 20000]) if s.odd else 0
        s.recursive = r.random() < .6           # (without: counters of loops may be static, as with #pragma static-locals)
        for i in range(r.randint(3, 8)): s.globs.append(('g%d' % i, r.choice(TYPES), r.random() < .08))
        tiny = r.random() < .35                 # small arrays: two accesses often mean the same element
        for i in range(r.randint(2, 5)): s.arrs.append(('a%d' % i, r.choice(TYPES), r.choice([2, 2, 3, 4] if tiny else [4, 8, 8, 16, 10, 7])))
        s.fields = [('f%d' % i, r.choice(TYPES)) for i in range(r.randint(2, 6))]
        # (bit-fields: less bits than an int, so they are an int in every expression)
        s.fields += [('b%d' % i, 'i', r.randint(1, 9) if r.random() < .8 else r.randint(10, 15), r.choice(['unsigned', 'unsigned', 'signed'])) for i in range(r.randint(0, 3))]
        s.nst = r.choice([2, 2, 3] if tiny else [2, 4, 5, 8])
        s.n = 0; s.ncb = 0
        if s.new:
            for a in s.arrs: s.places[a[0]] = r.choice(['', '', 'LOW', 'HIGH'])
            for i in range(r.randint(0, 2)):
                n = 'mm%d' % i; s.rows.append((n, r.choice(TYPES), r.choice([2, 3, 4, 5]), r.choice([2, 3, 3, 4, 5]))); s.places[n] = r.choice(['', '', 'LOW', 'HIGH'])
            for i in range(r.randint(0, 2)):
                n = 'e%d' % i; s.elems.append((n, r.choice(sorted(ELEMS)), r.choice([3, 4, 7, 8]))); s.places[n] = r.choice(['', '', 'LOW', 'HIGH'])
            for i in range(r.randint(1, 6)): s.vols.append((i + 1, r.choice(TYPES), r.choice([0, 0, 0, 2, 3, 4]), r.random() < .3))
        if s.more:
            s.globs.append(('gz', 'uc', False))
            if not s.new and r.random() < .1: s.big = ('uc', r.choice([33000, 36000, 40000])) if r.random() < .6 else ('u', r.choice([16500, 18000]))
        for i in range(r.randint(2, 3 if s.big else 6)): s.fns.append(s.func(i))

    def value(s, t):
        r = s.r; sz = SIZE[t] * 8
        v = r.choice([0, 1, 2, 3, 5, 7, 8, 10, 15, 16, 100, 127, 128, 255, 256, 257, 1000, 0x7FFF, 0x8000, 0xFFFF, r.getrandbits(8), r.getrandbits(16), r.getrandbits(32)])
        v &= (1 << sz) - 1
        if t in ('sc', 'i', 'l') and v >> (sz - 1): v -= 1 << sz
        if v == -(1 << (sz - 1)): v += 1
        return v

    def const(s, t=None):
        t = t or s.r.choice(['i', 'i', 'i', 'i', 'u', 'l', 'ul'])
        if t in ('sc', 'uc'): t = 'i'
        v = s.value(t if s.r.random() < .5 or t in ('l', 'ul') else s.r.choice(['uc']))
        return N('const', t, x=v)

    def small(s):
        """a term that is a number the compiler does not know: (its value, expression)"""
        r = s.r
        n, v = r.choice(sorted(OPAQUE.items())); t = {'osc': 'sc', 'ouc': 'uc'}.get(n, 'i')
        e = N('var', t, x=n); c = r.choice([1, 1, 2, 3, 4, 5, 6, 7, 8, 10, 16]) * r.choice([1, 1, -1])
        if c == 1: return v, e
        if c > 0 and c & (c - 1) == 0 and r.random() < .5: return v * c, N('<<', 'i', e, N('const', 'i', x=c.bit_length() - 1))
        return v * c, N('*', 'i', e, N('const', 'i', x=c))

    def windex(s, n, d):
        """(expression, offset): expression + offset is 0 .. n - 1, on the way there are negative numbers"""
        r = s.r
        k = r.choice([0, 0, r.randint(0, n), r.randint(0, n)])
        w = s.index(n, d)
        if w.t != 'i': w = N('cast', 'i', w)
        terms = [w]; rest = -k
        for _ in range(r.choice([0, 1, 1, 2])): v, e = s.small(); rest -= v; terms.append(e)
        if r.random() < .3 and not (s.odd and s.pure):  # two variables, one is always -the other (in an interrupt: perhaps not)
            c = r.choice([1, 2, 3, 4, 6, 7])
            for v in ('n0', 'm0'): terms.append(N('*', 'i', N('var', 'i', x=v), N('const', 'i', x=c)) if c > 1 else N('var', 'i', x=v))
        if rest:
            q = r.random()
            if q < .4: terms.append(N('const', 'i', x=rest))
            else:
                o = r.choice([1, -1]); e = N('var', 'i', x={1: 'o1', -1: 'om1'}[o])
                terms.append(N('*', 'i', e, N('const', 'i', x=rest * o)) if rest != o else e)
        r.shuffle(terms)
        e = terms.pop()
        for q in terms:
            if q.op == 'const' and q.x < 0: e = N('-', 'i', e, N('const', 'i', x=-q.x))
            else: e = N('+', 'i', e, q)
        if not k and r.random() < .2: e = N('cast', r.choice(['u', 'uc', 'sc']), e)
        return e, k

    def wild(s, d):
        r = s.r; c = r.random()
        if c < .2 and s.kptrs:
            p, t, n, k = r.choice(s.kptrs); e, o = s.windex(n, d)
            if r.random() < .5: return N('widx', t, N('-', 'i', N('cast', 'i', e), N('const', 'i', x=k - o)) if k > o else e if k == o else N('+', 'i', N('cast', 'i', e), N('const', 'i', x=o - k)), x=(p, ((0, n, k),), ''))
            return N('widx', t, N('-', 'i', N('cast', 'i', e), s.opaque(k - o)), x=(p, ((0, n, k),), ''))
        if c < .4 and s.rows:
            m, t, n1, n2 = r.choice(s.rows); a, k1 = s.windex(n1, d); b, k2 = s.windex(n2, d)
            return N('widx', t, a, b, x=(m, ((k1, n1), (k2, n2)), ''))
        if c < .6 and s.elems:
            m, w, n = r.choice(s.elems); a, k = s.windex(n, d); f, t = r.choice(ELEMS[w])
            return N('widx', t, a, x=(m, ((k, n),), '.' + f))
        a = r.choice(s.arrs); e, k = s.windex(a[2], d)
        return N('widx', a[1], e, x=(a[0], ((k, a[2]),), ''))

    def opaque(s, v):
        """an expression with this value"""
        o = s.r.choice([1, -1])
        return N('*', 'i', N('var', 'i', x={1: 'o1', -1: 'om1'}[o]), N('const', 'i', x=v * o))

    def volatile(s, d, write=False):
        r = s.r
        l = [v for v in s.vols if v[0] != s.volnot]
        if not l: return None
        i, t, n, io = r.choice(l)
        if write: s.volnot = i
        k = []
        if n:
            old = s.vol; s.vol = not write and r.random() < .3
            e, o = s.windex(n, min(d, 1))
            if o: e = N('+', 'i', N('cast', 'i', e), N('const', 'i', x=o))
            s.vol = old; k = [e]
        return N('vol', t, *k, x=(i, volname(i, t, n, io), n))

    def volstmt(s, d):
        """a statement with volatile objects, between two marks"""
        r = s.r; s.vol = True; s.volnot = None
        c = r.random(); v = s.volatile(d, True) if c < .6 else None
        if v and c < .2: q = S('=', [v, s.expr(d)])
        elif v and c < .35: q = s.opassign(v, d)
        elif v and c < .5: q = S('expr', [N(r.choice(['post', 'pre']), v.t, N('par', v.t, v), x=r.choice(['++', '--']))])
        elif v: q = s.value_of(v, d)
        elif c < .66 and s.volatile(1): q = S('expr', [s.volatile(1)])
        elif c < .75: q = S('chk', [s.expr(d)])
        elif c < .85: q = S('if', [s.cond(2)], [[S('chk', [N('const', 'i', x=1)])]] + ([[S('chk', [N('const', 'i', x=2)])]] if r.random() < .5 else []))
        else:
            s.vol = False; l = s.lval(1, None, True); s.vol = True
            q = S('=', [l, s.expr(d)]) if l else S('chk', [s.expr(d)])
        s.vol = False; s.volnot = None
        return [S('mark'), q, S('mark')]

    def index(s, n, d):
        """an index 0 .. n - 1"""
        r = s.r
        for v, lo, hi in r.sample(s.loop, len(s.loop)):
            if r.random() < .6:
                o = r.choice([0, 0, 1, -1, 2])
                if lo + o >= 0 and hi + o < n:
                    w = N('var', s.ltypes[v], x=v)
                    return w if o == 0 else N('+' if o > 0 else '-', common(w.t, 'i'), w, N('const', 'i', x=abs(o)))
        if r.random() < .3: return N('const', 'i', x=r.randrange(n))
        e = s.expr(d - 1, r.choice(['small', None]))
        if e.t in ('l', 'ul'): e = N('cast', 'u', e)
        if n & (n - 1) == 0: return N('&', common(e.t, 'i'), e, N('const', 'i', x=n - 1))
        return N('%', 'u', N('cast', 'u', e), N('const', 'i', x=n))

    def lval(s, d, want=None, write=False):
        r = s.r
        if s.new and not write and s.vol and r.random() < .45:
            e = s.volatile(d)
            if e: return e
        for _ in range(12):
            c = r.random()
            if s.more and c < .2:
                e = s.extra(write)
                if e and not (want == 'small' and SIZE[e.t] == 4): return e
                continue
            if s.new and (not write or not s.pure) and r.random() < .3:
                e = s.wild(d)
                if want == 'small' and SIZE[e.t] == 4 and r.random() < .8: continue
                return e
            if c < .5 and s.locs:
                v, t = r.choice(s.locs)
                e = N('var', t, x=v)
            elif c < .62: g = r.choice(s.globs); e = N('var', g[1], x=g[0])
            elif c < .78:
                a = r.choice(s.arrs); e = N('idx', a[1], s.index(a[2], d), x=a[0])
            elif c < .9:
                f = r.choice(s.fields)
                if r.random() < .3: b = N('var', 'st', x='s0')
                elif s.sptrs and r.random() < .6:
                    e = N('arrow', f[1], x=(r.choice(s.sptrs), f[0])); e.bits = len(f) > 2
                    b = None
                else: b = N('idx', 'st', s.index(s.nst, d), x='sa')
                if b: e = N('fld', f[1], b, x=f[0]); e.bits = len(f) > 2
            elif s.ptrs:
                p = r.choice(s.ptrs)
                e = N('deref', p[1], x=p[0]) if r.random() < .7 else N('deref', p[1], N('const', 'i', x=0), x=p[0])
            else: continue
            if want == 'small' and SIZE[e.t] == 4 and r.random() < .8: continue
            if write and s.pure and e.op != 'var': continue
            if write and s.pure and e.x not in [v[0] for v in s.locs]: continue
            return e
        if s.locs: v, t = r.choice(s.locs); return N('var', t, x=v)
        return None if write else N('const', 'i', x=3)

    def extra(s, write):
        """operands that only the programs from 30000000 on have"""
        r = s.r; c = r.random()
        if s.ro and not write and c < .6: v = r.choice(s.ro); return N('var', s.ltypes[v], x=v)
        if s.big and c < .85 and not (write and s.pure):
            t, n = s.big; at = r.choice(FAR); at = at if at < n else n - 1
            k = r.choice([0, 0, 1, 2, 5]); e = N('const', 'u', x=at - k)
            if k: e = N('+', 'u', N('var', 'i', x='o%d' % k), e)
            return N('widx', t, e, x=('bg', ((0, n),), ''))
        if write: return None if s.pure else s.raw('z%s')
        if c < .8: return s.raw('fz%s')
        a = r.choice(s.arrs); s.ro, old = [], s.ro; k = s.lval(1, 'small') if not s.vol else N('const', 'i', x=5); s.ro = old
        if k is None or SIZE[k.t] == 4 or any(x.op == 'vol' for x in nodes(k)): return None
        return N('adr', 'uc', k, x=(a[0], r.randrange(a[2]), SIZE[a[1]], r.choice('++^')))

    def raw(s, how):
        t, z, f = s.r.choice([('uc', 2, 'a'), ('sc', 2, 'b'), ('sc', 4, 'a'), ('uc', 4, 'b'), ('i', 4, 'c')])
        return N('raw', t, x=how % z + (' ().' if how[0] == 'f' else '.') + f)

    def cond(s, d):
        r = s.r
        c = r.random()
        if c < .65:
            a = s.expr(d - 1); b = s.expr(d - 1) if r.random() < .5 else s.const(prom(a.t))
            return N(r.choice(['<', '>', '<=', '>=', '==', '!=']), 'i', a, b)
        if c < .8 and d > 0: return N(r.choice(['&&', '||']), 'i', s.cond(d - 1), s.cond(d - 1))
        if c < .85: return N('!', 'i', s.expr(d - 1))
        return s.expr(d - 1)

    def expr(s, d, want=None):
        if not s.more or s.vol: return s.expr1(d, want)
        if d > 0 and s.pool and s.r.random() < .2:
            e = s.r.choice(s.pool)
            if want != 'small' or SIZE[e.t] < 4: return copy.deepcopy(e)
        e = s.expr1(d, want)
        if d > 0 and e.k: s.pool.append(e)
        return e

    def expr1(s, d, want=None):
        r = s.r
        c = r.random()
        if d <= 0 or c < .25: return s.lval(d, want) if r.random() < .75 else s.const('i' if want == 'small' else None)
        if c < .72:
            op = r.choice(['+', '+', '+', '-', '-', '&', '|', '^', '*'])
            a = s.expr(d - 1, want); b = s.expr(d - 1, want) if r.random() < .6 else s.const(prom(a.t) if want == 'small' else None)
            if r.random() < .15: a, b = b, a
            return N(op, common(a.t, b.t), a, b)
        if c < .82:
            a = s.expr(d - 1, want); t = prom(a.t); w = 31 if SIZE[t] == 4 else 15
            if r.random() < .12:                                        # a rotation
                a = s.lval(d - 1, want); t = {1: 'uc', 2: 'u', 4: 'ul'}[SIZE[a.t]]; w = 8 * SIZE[t]; k = r.randint(1, w - 1)
                v = N(r.choice('||^+'), prom(t), *[N(o, prom(t), N('cast', t, copy.deepcopy(a)), N('const', 'i', x=n)) for o, n in (('>>', k), ('<<', w - k))])
                return N('cast', t, v)
            if r.random() < .75: b = N('const', 'i', x=r.choice([1, 2, 3, 4, 5, 6, 7, 8, 9, 12, 15, r.randint(0, w)]) & w)
            else: b = s.expr(d - 1, 'small'); b = N('&', common(b.t, 'i'), N('cast', 'i', b) if SIZE[b.t] == 4 else b, N('const', 'i', x=w))
            return N(r.choice(['<<', '>>']), t, a, b)
        if c < .86:
            a = s.expr(d - 1, want)
            if r.random() < .5:
                b = s.expr(d - 1, want); b = N('|', common(b.t, 'i'), b, N('const', 'i', x=1))
            else: b = N('const', 'i', x=r.choice([3, 5, 7, 10, 11, 100, 1000, 320]))
            t = common(a.t, b.t)
            return N(r.choice(['/', '%']), t, a, b)
        if c < .89: a = s.expr(d - 1, want); return N(r.choice(['neg', 'com']), prom(a.t), a)
        if c < .93: a = s.expr(d - 1, want); return N('cast', r.choice(SMALL if want == 'small' else TYPES), a)
        if c < .95:
            a = s.expr(d - 1, want); b = s.expr(d - 1, want)
            if prom(a.t) != prom(b.t): b = N('cast', prom(a.t), b)
            return N('?', common(a.t, b.t), s.cond(d - 1), a, b)
        if c < .97: return s.cond(d - 1)
        f = [f for f in s.fns if f.pure and f.ret and (not f.static or f.part == s.part)]
        if f and not s.vol: return s.call(r.choice(f), d - 1)
        return s.lval(d, want)

    def call(s, f, d):
        return N('call', f.ret, *[s.expr(d) for p in f.params], x=(f.name, [p[1] for p in f.params], [a[3] for a in f.arrays]))

    def simple(s, d):
        r = s.r
        c = r.random()
        l = s.lval(1, None, True)
        if l is None: return S('text', x=';')
        if c < .5: return S('=', [l, s.expr(d)])
        if c < .75:
            if r.random() < .3: return s.value_of(l, d)
            return s.opassign(l, d)
        if c < .88: return S('expr', [N(r.choice(['post', 'pre']), l.t, N('par', l.t, l), x=r.choice(['++', '--']))])
        if s.pure: return S('=', [l, s.expr(d)])
        if c < .93: return S('chk', [s.expr(d)])
        if c < .97:
            a, b = s.any_struct(), s.any_struct()
            return S('copy', [a, b])
        f = [f for f in s.fns if not f.static or f.part == s.part]
        if f:
            f = r.choice(f); k = s.call(f, 1)
            if f.ret and r.random() < .8: return S('=', [N('var', *[(t, v) for v, t in [r.choice(s.locs)]][0][:1], x=None), k]) if 0 else s.assign_call(k)
            return S('expr', [k])
        return S('chk', [s.expr(d)])

    def opassign(s, l, d):
        r = s.r
        o = r.choice(['+', '+', '-', '&', '|', '^', '<<', '>>', '*', '/', '%'])
        if o in ('<<', '>>'):
            if r.random() < .8: e = N('const', r.choice(['i', 'i', 'u', 'l']), x=r.randint(1, 7 if SIZE[l.t] == 1 and r.random() < .7 else 15))
            else: e = s.expr(d - 1, 'small'); e = N('&', common(e.t, 'i'), e, N('const', 'i', x=15))
        elif o in ('/', '%'):
            if r.random() < .7: e = N('const', r.choice(['i', 'i', 'i', 'u', 'l', 'ul']), x=r.choice([1, 2, 3, 4, 8, 10, 16, 100, 128, 256, 1000, 1024])); e.x *= r.choice([1, 1, 1, -1]) if e.t in ('i', 'l') else 1
            else: e = s.expr(d - 1); e = N('|', common(e.t, 'i'), e, N('const', 'i', x=1))
        else: e = s.expr(d - 1)
        return S('op=', [l, e], x=o)

    def value_of(s, l, d):
        """v = (l op= e) OP constant, with another variable v"""
        r = s.r
        v = [q for q in s.locs if l.op != 'var' or q[0] != l.x]
        if not v or any(v and x.op == 'var' and x.x == v[0][0] for x in l.k): return s.opassign(l, d)
        v, t = r.choice(v)
        k = r.random()
        if k < .3: a = N('asg', l.t, l, s.expr(d - 1), x='=')
        elif k < .75: q = s.opassign(l, d); a = N('asg', l.t, *q.e, x=q.x)
        else: a = N(r.choice(['post', 'pre']), l.t, N('par', l.t, l), x=r.choice(['++', '--']))
        if r.random() < .5: b = s.const(prom(a.t)); a = N(r.choice(['+', '-', '&', '^', '<', '==']), 'i' if 0 else common(a.t, b.t), a, b)
        if a.op in ('<', '=='): a.t = 'i'
        return S('=', [N('var', t, x=v), a])

    def assign_call(s, k):
        v, t = s.r.choice(s.locs) if s.locs else (s.globs[0][0], s.globs[0][1])
        return S('=', [N('var', t, x=v), k])

    def any_struct(s):
        r = s.r
        if s.sptrs and r.random() < .4: return N('deref', 'st', x=r.choice(s.sptrs))
        return N('var', 'st', x='s0') if r.random() < .4 else N('idx', 'st', s.index(s.nst, 1), x='sa')

    def newloc(s, t):
        v = 'v%d' % s.n; s.n += 1
        s.decl.append((v, t)); s.ltypes[v] = t
        return v

    def stmts(s, n, depth, loops):
        r = s.r; out = []
        keep = len(s.ptrs), len(s.sptrs), len(s.kptrs), len(s.pool)
        for _ in range(n):
            c = r.random()
            if s.more and depth > 0 and r.random() < .3: out += s.morestmt(depth, loops); continue
            if s.odd and depth > 0 and r.random() < .25: out.append(s.oddstmt(depth, loops)); continue
            if s.new and not s.pure and r.random() < .2:
                q = r.random()
                if q < .75: out += s.volstmt(r.choice([1, 2, 2, 3])); continue
                if q < .85: e = s.expr(1); out += [S('=', [N('var', 'i', x='n0'), N('-', 'i', N('cast', 'i', N('&', common(e.t, 'i'), e, N('const', 'i', x=15))), N('const', 'i', x=r.choice([0, 5, 8, 15])))]), S('=', [N('var', 'i', x='m0'), N('neg', 'i', N('var', 'i', x='n0'))])]; continue
                a = r.choice(s.arrs); k = r.randint(0, a[2] - 1); p = 'p%d' % s.n; s.n += 1
                s.pdecl.append((p, a[1])); out.append(S('ptr', [N('idx', a[1], N('const', 'i', x=k), x=a[0])], x=p)); s.kptrs.append((p, a[1], a[2], k)); continue
            if depth <= 0 or c < .55: out.append(s.simple(r.choice([1, 2, 2, 3])))
            elif c < .72:
                b = [s.stmts(r.randint(1, 3), depth - 1, loops)]
                if r.random() < .5: b.append(s.stmts(r.randint(1, 3), depth - 1, loops))
                if loops and r.random() < .1 and s.canbreak: b[0].append(S('text', x=r.choice(['break;', 'continue;'])))
                a = s.simple(1) if r.random() < .12 else None
                if a and a.op in ('=', 'op='): out.append(S('if', (), b, a))
                else: out.append(S('if', [s.cond(2)], b))
            elif c < .9 and loops < 2:
                k = r.random(); t = r.choice(['uc', 'uc', 'i', 'u', 'sc'])
                v = s.newloc(t); cnt = r.randint(1, 8)
                old = s.canbreak; s.canbreak = True
                if k < .6:
                    if r.random() < .7: x = (v, r.choice([0, 0, 0, 1, 2]), 0, 1); x = (v, x[1], x[1] + cnt, r.choice([1, 1, 1, 2])); s.loop.append((v, x[1], x[2] - 1))
                    else: x = (v, cnt, r.choice([0, 0, -1] if t in ('i', 'sc') else [0]), -1); s.loop.append((v, x[2] + 1, cnt))
                    if x[3] == 2 and (x[2] & 1) != (x[1] & 1): s.loop[-1] = (v, x[1], x[2])
                    b = s.stmts(r.randint(1, 4), depth - 1, loops + 1); s.loop.pop()
                    out.append(S('for', (), [b], x))
                elif k < .75:
                    s.loop.append((v, 0, cnt - 1)); b = s.stmts(r.randint(1, 3), depth - 1, loops + 1); s.loop.pop()
                    out.append(S('while', (), [b], (v, cnt)))
                elif k < .85:
                    if t in ('i', 'u') and s.locs and r.random() < .4:            # a counter that needs both bytes
                        w, y = r.choice(s.locs); out.append(S('do', [N('var', y, x=w)], [[]], (v, r.choice([256, 300, 512, 768])))); s.canbreak = old; continue
                    s.loop.append((v, 1, cnt)); b = s.stmts(r.randint(1, 3), depth - 1, loops + 1); s.loop.pop()
                    out.append(S('do', (), [b], (v, cnt)))
                else:
                    q = r.random() < .3
                    a = ('sa', 'st', s.nst) if q else r.choice(s.arrs)
                    p = 'p%d' % s.n; s.n += 1; s.pdecl.append((p, a[1]))
                    (s.sptrs if q else s.ptrs).append(p if q else (p, a[1]))
                    b = s.stmts(r.randint(1, 3), depth - 1, loops + 1)
                    (s.sptrs if q else s.ptrs).pop()
                    out.append(S('walk', (), [b], (p, a[0], a[2])))
                s.canbreak = old
            elif c < .96:
                e = s.expr(1); vals = r.sample(range(0, 12), r.randint(1, 8)) if r.random() < .6 else [r.choice([0, 1, 5, 77, 100, 127]) + 128 * q for q in range(r.randint(1, 12))]
                if SIZE[e.t] == 1: vals = [v for v in vals if v < 128]
                if r.random() < .7:
                    e = N('&', common(e.t, 'i'), e, N('const', 'i', x=15))
                old = s.canbreak; s.canbreak = False
                x = [(v, r.random() < .8) for v in vals]
                if r.random() < .7: x.insert(r.randint(0, len(x)), (None, True))
                out.append(S('switch', [e], [s.stmts(r.randint(0, 2), depth - 1, loops) for _ in x], x))
                s.canbreak = old
            else:
                q = r.random() < .4
                p = 'p%d' % s.n; s.n += 1
                if q: a = s.any_struct(); s.sptrs.append(p)
                else:
                    a = r.choice(s.arrs); t = a[1]; a = N('idx', t, s.index(a[2], 1), x=a[0]); s.ptrs.append((p, t))
                s.pdecl.append((p, a.t)); out.append(S('ptr', [a], x=p))
        del s.ptrs[keep[0]:], s.sptrs[keep[1]:], s.kptrs[keep[2]:], s.pool[keep[3]:]         # (not set on every way)
        return out

    def morestmt(s, depth, loops):
        r = s.r; q = r.random()
        var = lambda v: N('var', s.ltypes[v], x=v)
        num = lambda v, t='i': N('const', t, x=v)
        def body(n, v=None):
            s.ro += [v] * (v is not None); old = s.canbreak; s.canbreak = v is not None
            b = s.stmts(r.randint(1, n), depth - 1, loops + (v is not None))
            s.canbreak = old
            if v is not None: s.ro.pop()
            return b
        def use(e): l = s.lval(1, None, True); return S('=', [l, e]) if l else S('text', x=';')
        if r.random() < .2:                     # a call with the value that was just compared
            f = [f for f in s.fns if f.params and not f.arrays and (not f.static or f.part == s.part) and (f.pure or not s.pure)]
            if not f: return []
            f = r.choice([g for g in f if g.params[-1][1] in 'iu'] * 3 + f); x = var(r.choice(s.locs)[0]) if s.locs and r.random() < .8 else s.lval(0, 'small')
            k = s.call(f, 0); k.k[-1] = copy.deepcopy(x)
            test = N(r.choice(['!=', '!=', '==', '<', '>=']), 'i', x, num(r.choice([0, 1, 5, 6, 100, 256])))
            return [S('if', [test], [[s.assign_call(k) if f.ret else S('expr', [k])]])]
        if q < .3 and loops < 2:                # a counter, its limit and its step have different types
            v = s.newloc(r.choice(['uc', 'uc', 'sc', 'i', 'u'])); w = s.newloc('u'); t = s.ltypes[v]; most = r.choice([20, 40, 300 if loops == 0 and depth < 3 else 30])
            lim = r.choice([num(r.choice([0, 1, 5, 100, 127, 128, 129, 200, 254, 255, 256, 257, 300, 1000]), r.choice(['i', 'i', 'u'])), N('&', 'u', N('cast', 'u', s.expr(1)), num(r.choice([7, 63, 511])))])
            k = r.choice([1, 1, 1, 2, 3, -1, -1, -2, 5]); a = N('+' if k > 0 else '-', common(t, 'i'), var(v), num(abs(k)))
            c = r.random(); cut = r.choice(['uc', 'uc', 'sc'])
            if c < .3: a.k[0] = N('cast', cut, a.k[0]); a.t = 'i'
            elif c < .6: a = N('cast', cut, a)
            step = S('=', [var(v), a]) if c < .75 or abs(k) > 1 else S('expr', [N('pre', t, N('par', t, var(v)), x='++' if k > 0 else '--')])
            test = N(r.choice(['<', '<', '!=', '<=']) if k > 0 else r.choice(['>', '!=', '>=']), 'i', var(v), lim if k > 0 else r.choice([num(0), num(-1), lim]))
            guard = S('if', [N('>', 'i', N('pre', 'u', N('par', 'u', var(w)), x='++'), num(most))], [[S('text', x='break;')]])
            first = S('=', [var(v), num(r.choice([0, 0, 1, 3, 250]) if k > 0 else r.choice([5, 100, 255, 3]))])
            return [S('=', [var(w), num(0)]), S('loop', [test], [[guard] + body(2, v) + [use(var(v))] * (r.random() < .5)], (first, step, 'for')), use(var(w)), use(var(v))]
        if q < .55:                             # stored, cut to a byte, tested
            v = s.newloc(r.choice(['u', 'u', 'i'])); t = s.ltypes[v]; e = s.expr(1); out = [S('=', [var(v), e])]; seen = [var(v), N('cast', 'uc', var(v)), N('cast', 'uc', N('>>', prom(t), var(v), num(8)))]
            for _ in range(r.randint(1, 4)):
                c = r.random()
                if c < .4: out.append(use(copy.deepcopy(r.choice(seen[:2] + seen[:1]))))
                else:
                    x = s.newloc('uc' if c < .8 else 'u'); y = var(v)
                    out.append(S('=', [var(x), N('cast', 'uc', y) if c < .6 else N('cast', 'uc', N('>>', prom(t), y, num(8))) if c < .7 else N('&', common(t, 'i'), y, num(255))])); seen += [var(x)] * 2
            x = copy.deepcopy(r.choice(seen)); c = r.random()
            if c < .5: test = x if r.random() < .5 else N('!', 'i', x)
            elif c < .75: test = N(r.choice(['==', '<', '>=', '!=']), 'i', x, num(r.choice([0, 1, 128, 255])))
            else: test = N('<', 'i', N('cast', 'sc' if SIZE[x.t] == 1 else 'i', x), num(0))
            return out + [S('if', [test], [body(1), body(1)][:r.randint(1, 2)])]
        if q < .7:                              # two ways, nearly the same
            z = s.expr(1, 'small'); a, b = s.lval(1, 'small'), s.lval(1, 'small'); o, p = r.choice(['<<', '+', '-', '>>']), r.choice(['+', '-', '^']); k = num(r.choice([1, 1, 2, 7, 8]))
            l = s.lval(1, None, True)
            if l is None or SIZE[a.t] == 4 or SIZE[b.t] == 4: return []
            def way(x): y = N(o, prom(x.t), x, k); return S('=', [copy.deepcopy(l), N(p, common(y.t, z.t), y, copy.deepcopy(z))])
            return [S('if', [s.cond(1)], [[way(a)], [way(b)]])]
        if q < .85 and loops < 2 and s.canret and s.locs:       # a return between two divisions
            x, t = r.choice(s.locs); v = s.newloc('uc')
            e = N(r.choice(['/', '%', '/', '*']), prom(t), N('var', t, x=x), num(r.choice([3, 7, 10, 100])))
            if r.random() < .3: e = N('+', prom(t), e, s.const('i')); e.t = common(e.k[0].t, e.k[1].t)
            l = s.lval(1, None, True)
            if l is None or l.op == 'var' and l.x == x: return []
            test = N(r.choice(['>', '>', '<', '>=']), 'i', N('var', t, x=x), num(r.choice([9, 100, 255, 900, 9000])))
            leave = S('return', [N('var', t, x=x)] if s.canret != 'void' else [], x=s.canret if s.canret != 'void' else None)
            out = [S('for', (), [[S(r.choice(['=', '=', 'op=']), [l, e], x=r.choice('+^-')), S('if', [test], [[leave]])]], (v, 0, r.choice([2, 2, 3]), 1))]
            if r.random() < .5: out.insert(0, S('if', [N('>', 'i', N('var', t, x=x), num(r.choice([20000, 32000])))], [[copy.deepcopy(leave)]]))
            return out
        if s.pure: return []
        v = s.newloc('uc'); s.forced.add(v); s.ltypes['gz'] = 'uc'
        if r.random() < .6: return [S('=', [var(v), s.expr(1)]), S('asm', x=('gz', v)), use(var('gz'))]
        return [S('=', [var('gz'), s.expr(1)]), S('asm', x=(v, 'gz')), use(var(v))]

    def firstloop(s):
        """the function begins with a loop that changes a parameter"""
        r = s.r; q, t = r.choice(s.locs); s.locs.remove((q, t)); s.ro = [q]
        old = s.canbreak; s.canbreak = True; b = s.stmts(r.randint(1, 3), 1, 1); s.canbreak = old
        v = N('var', t, x=q); p = prom(t); num = lambda x: N('const', 'i', x=x)
        l = s.lval(1, None, True)
        if l is not None: b.insert(0, S('op=', [l, v], x=r.choice('+^-')))
        b = [x for x in b if not (x.op == 'if' and any(y.op == 'text' and y.x == 'continue;' for z in x.b for y in z))]
        k = r.choice([1, 2, 3]); c = r.random()
        if c < .6: step = N('-', p, N('&', p, v, num(r.choice([15, 63]))), num(k)); test = N('>', 'i', v, num(r.choice([3, 9])))
        else: step = N('/', p, v, num(r.choice([2, 3, 5]))); test = N('!=', 'i', v, num(0))
        s.locs.append((q, t)); s.ro = []
        return S('loop', [test], [b], (S('text', x=';'), S('=', [v, step]), 'do' if c < .8 else 'for'))

    def oddstmt(s, depth, loops):
        r = s.r; q = r.random()
        if loops >= 2 and q < .6: q = .6 + q / 2
        def body(): return s.stmts(r.randint(1, 3), depth - 1, loops + 1)
        def counted(v):
            n = r.randint(2, 7); a = r.choice([0, 0, 0, 1, 2])
            return r.choice([(a, a + n, 1), (a, a + n, 1), (n, 0, -1), (0, n * 2, 2)])
        def inside(v, x): s.loop.append((v, x[0], x[1] - x[2]) if x[2] > 0 else (v, 1, x[0]))
        if q < .6 or s.pure:
            old = s.canbreak; s.n += 1; l = s.n; v = s.newloc(r.choice(['uc', 'uc', 'u', 'i'])); w = y = None
            if q < .2 or loops >= 2:
                s.canbreak = False; k = r.randint(1, 7); s.loop.append((v, 1, k)); b = [body(), body()]; s.loop.pop(); x = None; kind = 'until'; at = k
            else:
                s.canbreak = True; kind = 'for'; x = counted(v); at = r.randrange(min(x[0], x[1] + 1), max(x[0], x[1] - 1) + 1) if x[2] != 2 else 2 * r.randrange(x[1] // 2)
                inside(v, x); b = [body()]
                if q > .4 and loops == 0:
                    w = s.newloc(r.choice(['uc', 'uc', 'u'])); y = counted(w); inside(w, y)
                    loops += 1; b += [body(), body()]; loops -= 1; s.loop.pop()
                else: b.append(body())
                s.loop.pop()
            s.canbreak = old
            return S('goto', [s.cond(1), s.cond(1)], b, (kind, l, v, x, at, w, y))
        if q < .72:
            old = s.canbreak; s.canbreak = False
            b = [s.stmts(r.randint(2, 4), depth - 1, loops) + [S('hop', [s.cond(1)], x=r.randint(1, 9))], s.stmts(r.randint(1, 2), depth - 1, loops)]
            s.canbreak = old
            return S('setjmp', (), b)
        if q < .82: return S('hop', [s.cond(1)], x=r.randint(1, 9))
        s.n += 1; s.ncb += 1
        return S('cb', x=(r.choice(['asm', 'asm', 'raise', 'find']), s.ncb, r.random(), [r.choice([0, 1, 5, 200, 1000]) for _ in range(4)]))

    def func(s, i):
        r = s.r; f = Fn()
        f.name = 'fn%d' % i
        f.part = i % s.nparts; f.no = i
        s.part = f.part
        f.pure = s.pure = r.random() < .35
        f.static = r.random() < .3
        f.ret = r.choice(TYPES) if f.pure or r.random() < .8 else None
        f.params = [('q%d' % j, r.choice(TYPES)) for j in range(r.randint(0, 4))]
        s.locs = list(f.params); s.ltypes = dict(f.params)
        f.arrays = []                           # parameters that are arrays: every caller gives this global one
        if r.random() < .4:
            for j in range(r.randint(1, 2)): a = r.choice(s.arrs); f.arrays.append(('qa%d' % j, a[1], a[2], a[0]))
        s.globals = s.arrs; s.arrs = s.arrs + [a[:3] for a in f.arrays for _ in range(2)]
        s.decl = []; s.pdecl = []; s.ptrs = []; s.sptrs = []; s.loop = []; s.canbreak = False
        f.arr = None; s.canret = f.ret or 'void'; s.pool = []; s.ro = []; s.forced = set()
        init = []; lead = [s.firstloop()] if s.more and s.locs and r.random() < .5 else []
        if s.more and not lead and f.params and r.random() < .5:                # .. with a test of its last parameter
            v = N('var', f.params[-1][1], x=f.params[-1][0]); c = r.random()
            test = v if c < .4 else N('!', 'i', v) if c < .7 else N(r.choice(['<', '>=', '==']), 'i', v, N('const', 'i', x=0))
            lead = [S('if', [test], [s.stmts(r.randint(1, 2), 1, 1) for _ in range(r.randint(1, 2))])]
        s.pool = []
        for j in range(r.randint(1, 5)):
            t = r.choice(TYPES); v = s.newloc(t)
            init.append(S('=', [N('var', t, x=v), s.expr(1)])); s.locs.append((v, t))
        f.larr = []
        if r.random() < .25:
            t = r.choice(TYPES); f.larr.append(('la%d' % i, t, 8))
            v = s.newloc('uc')
            init.append(S('for', (), [[S('=', [N('idx', t, N('var', 'uc', x=v), x='la%d' % i), s.expr(1)])]], (v, 0, 8, 1)))
            s.arrs = s.arrs + [f.larr[0]]
        init = lead + init; f.top = s.top = len(init)
        body = s.stmts(r.randint(2, 7), 3, 0)
        s.arrs = s.globals
        f.body = init + body
        if f.ret: f.body.append(S('return', [s.expr(2)], x=f.ret))
        f.decl = list(s.decl); f.pdecl = list(s.pdecl)
        f.statics = {v for v, t in f.decl if r.random() < (.25 if s.recursive else .6)}          # (they begin as 0, and keep their values)
        def counters(l):        # a recursive call must not change the counter of a loop that runs: no static ones
            for x in l:
                if x.op in ('for', 'while', 'do'): f.statics.discard(x.x[0])
                if x.op == 'loop' and x.x[0].op == '=': f.statics -= {x.x[0].e[0].x, 'v%d' % (int(x.x[0].e[0].x[1:]) + 1)}
                if x.op == 'goto': f.statics -= {x.x[2], x.x[5]}
                for b in x.b: counters(b)
        if s.recursive or s.odd: counters(f.body)
        if s.odd and f.pure: f.statics = set()          # (called in the interrupt)
        f.statics |= s.forced
        f.again = None if f.pure or not s.recursive or r.random() < .5 else (r.random(), r.random() < .4, [r.choice([0, 1, 5, 200, 1000]) for _ in range(4)])
        s.ptrs = []; s.sptrs = []
        return f

    def mainbody(s):
        s.pure = False; s.canret = None; s.pool = []; s.ro = []; s.locs = []; s.loop = []; s.ptrs = []; s.sptrs = []; s.part = 0; s.ltypes = {}
        out = []
        for _ in range(2):
            for f in s.fns:
                if f.static and f.part != 0: continue
                k = N('call', f.ret, *[s.const(None) for p in f.params], x=(f.name, [p[1] for p in f.params], [a[3] for a in f.arrays]))
                out.append(S('chk', [k]) if f.ret else S('expr', [k]))
                out.append(S('text', x='show();'))
        return out

def nodes(e):
    yield e
    for k in e.k: yield from nodes(k)

FAR = [39999, 39005, 32767, 32768, 32769, 33001, 35999, 255, 256, 5]          # places in the large array
# numbers in variables of the other file, no one changes them
OPAQUE = {'o1': 1, 'o2': 2, 'o5': 5, 'om1': -1, 'om3': -3, 'osc': -2, 'ouc': 3}
OTYPE = {'osc': 'sc', 'ouc': 'uc'}
# structures of 3 and 6 bytes
ELEMS = {'s3': [('a', 'uc'), ('b', 'sc'), ('c', 'uc')], 's6': [('a', 'sc'), ('b', 'i'), ('c', 'uc'), ('d', 'u')]}
IO = 0xD0A0             # volatile objects in the I/O page (the simulator has plain memory there)

def volname(i, t, n, io):
    if not io: return 'vo%d' % i
    return '((volatile %s *)0x%X)' % (CNAME[t], IO + 16 * (i - 1)) if n else '(*(volatile %s *)0x%X)' % (CNAME[t], IO + 16 * (i - 1))

def newdecls(gen, g, ext):
    """what the new programs have in addition"""
    T = GNAME if g else CNAME; o = []; e = 'extern ' if ext else ''
    for w, f in ELEMS.items(): o.append('typedef struct { %s } %s;' % (' '.join('%s %s;' % (T[t], n) for n, t in f), w))
    for n, t, a, b in gen.rows: placed(gen, g, ext, o, n, '%s%s %s[%d][%d];' % (e, T[t], n, a, b))
    for n, w, k in gen.elems: placed(gen, g, ext, o, n, '%s%s %s[%d];' % (e, w, n, k))
    for n, v in OPAQUE.items(): o.append('extern %s %s;' % (T[OTYPE.get(n, 'i')], n)); o += ['%s %s = %d;' % (T[OTYPE.get(n, 'i')], n, v)] if ext is True or ext == 1 else []
    o.append('%s%s n0, m0;' % (e, T['i']))
    if g:
        o.append('void *vp(int, int, int); uint32_t vw(int, int, int, uint32_t); int ck(int, int, int);')
    else:
        o.append(e + 'volatile unsigned char vo_mark%s;' % ('' if ext else ' = 1'))
        for i, t, n, io in gen.vols:
            if not io: o.append('%svolatile %s vo%d%s;' % (e, T[t], i, '[%d]' % n if n else ''))
    return o

def placed(gen, g, ext, o, n, decl):
    if gen.places[n] and not g and not ext: decl = '#pragma bss-name (push, "%s")\n%s\n#pragma bss-name (pop)' % (gen.places[n], decl)
    o.append(decl)

HOST = '''#include <stdio.h>
#include <stdlib.h>
static FILE *vlog; static int vlines; static unsigned char vmem[8][16];
static void vnote(int c, int i, int off, int n) { if (vlines < 200000) { vlines++; fprintf(vlog, "%c %d %d %d\\n", c, i, off, n); } }
void *vp(int i, int off, int n) { vnote('r', i, off, n); return vmem[i] + off; }
uint32_t vw(int i, int off, int n, uint32_t v) { vnote('w', i, off, n); for (int k = 0; k < n; k++) vmem[i][off + k] = v >> 8 * k; return v; }
int ck(int i, int off, int n) { if (i + off < 0 || i + off >= n) exit(3); return i; }
'''

def newinit(gen, g):
    """the values at the beginning of what has no other ones"""
    r = random.Random(6); o = ['    vlog = fopen("vlog", "w");'] if g else []
    for n, t, k in gen.arrs:
        if gen.places[n]: o += ['    %s[%d] = %d;' % (n, i, r.getrandbits(7)) for i in range(k)]
    for n, t, a, b in gen.rows: o += ['    %s[%d][%d] = %d;' % (n, i, j, r.getrandbits(7)) for i in range(a) for j in range(b)]
    for n, w, k in gen.elems: o += ['    %s[%d].%s = %d;' % (n, i, f, r.getrandbits(7)) for i in range(k) for f, t in ELEMS[w]]
    P(S('mark'), g, 1, o)
    for i, t, n, io in gen.vols:
        for j in range(n or 1):
            P(S('=', [N('vol', t, *([N('const', 'i', x=j)] if n else []), x=(i, volname(i, t, n, io), n)), N('const', 'i', x=r.getrandbits(7))]), g, 1, o)
    return o

def newend(gen, g):
    o = []
    for n, t, a, b in gen.rows: o += ['    chk(%s[%d][%d]);' % (n, i, j) for i in range(a) for j in range(b)]
    for n, w, k in gen.elems: o += ['    chk(%s[%d].%s);' % (n, i, f) for i in range(k) for f, t in ELEMS[w]]
    for i, t, n, io in gen.vols:
        for j in range(n or 1):
            P(S('mark'), g, 1, o); P(S('chk', [N('vol', t, *([N('const', 'i', x=j)] if n else []), x=(i, volname(i, t, n, io), n))]), g, 1, o)
    return o

def low_first(want, log):
    """'' or what is wrong with the order of the bytes: each access of the C program has the low one first. Both lists have the same accesses"""
    def split(lines):
        o = [[]]
        for l in lines: o[-1].append(l) if l[1] else o.append([])
        return o
    for k, (x, y) in list(enumerate(zip(split(want), split(log))))[1:]:
        where = {}; count = {}
        for j, (c, i, off, n) in enumerate(y):
            for b in range(n): where.setdefault((i, off + b), []).append(j)
        for c, i, off, n in x:
            at = []
            for b in range(n): q = count.get((i, off + b), 0); count[i, off + b] = q + 1; at += where.get((i, off + b), [])[q:q + 1]
            if at != sorted(at): return 'volatile: statement %d has not the low byte first: %s%d %d.%d' % (k, c, n, i, off)
    return ''

def accesses(lines, limit):
    """[(the accesses of a statement, those of each byte in their order)], from lines (r or w, object, offset, size)"""
    out = [{}]
    for c, i, off, n in lines:
        if i == 0: out.append({}); continue
        for k in range(n): out[-1].setdefault((i, off + k), []).append((c, n))
    return out[:-1] if limit else out

def volcheck(gen, want, log, lbl, most):
    """'' or what is different: want and log: the lists of the C program and the simulator; most: bytes of an access of the CPU"""
    where = {}
    for i, t, n, io in gen.vols: where[i] = (IO + 16 * (i - 1) if io else lbl['_vo%d' % i], SIZE[t] * (n or 1))
    where[0] = (lbl['_vo_mark'], 1)
    def find(a):
        for i, (b, n) in where.items():
            if b <= a < b + n: return i, a - b
        return -1, a
    a = []; b = []
    for l in want: c, i, off, n = l.split(); a.append((c, int(i), int(off), int(n)))
    for l in log:
        c, ad, n = l.split(); i, off = find(int(ad, 16))
        if c == 'r' and i >= 0 and off + int(n) > where[i][1]: continue         # (the byte before an object may be read with 16 bits)
        if i >= 0 or c == 'w': b.append((c, i, off, int(n)))
    cut = len(a) >= 200000 or len(log) >= 200000
    x, y = accesses(a, cut), accesses(b, cut)
    if not cut and len(x) != len(y): return 'volatile: %d statements, not %d' % (len(y), len(x))
    for k, (p, q) in list(enumerate(zip(x, y)))[1:]:    # (before the first mark: the start of the program clears the memory)
                # (a long is two accesses of 16 bits, or four of 8)
        p = {o: [(c, min(n, most)) for c, n in v] for o, v in p.items()}
        if p != q: return 'volatile: statement %d has %s, not %s' % (k, short(q), short(p))
    return '' if cut or most > 1 else low_first(a, b)      # (65816: a long is written in two halves, in any order)

def short(d): return ' '.join('%s%s.%s' % (''.join(c + str(n) for c, n in v), i, off) for (i, off), v in sorted(d.items())) or 'none'

def decls(gen, g, ext):
    T = GNAME if g else CNAME
    o = []
    if not ext or g != 2: pass
    r = random.Random(5)
    e = 'extern ' if ext else ''
    if g: o.append('#include <stdint.h>')
    o.append('typedef struct { %s } st;' % ' '.join('%s %s;' % (T[f[1]], f[0]) if len(f) < 3 else '%s %s:%d;' % (f[3], f[0], f[2]) for f in gen.fields))
    for n, t, v in gen.globs: o.append('%s%s%s %s%s;' % (e, 'volatile ' if v else '', T[t], n, '' if ext else ' = %d' % (r.getrandbits(7))))
    for n, t, k in gen.arrs:
        if gen.new and gen.places[n]: placed(gen, g, ext, o, n, '%s%s %s[%d];' % (e, T[t], n, k)); continue
        o.append('%s%s %s[%d]%s;' % (e, T[t], n, k, '' if ext else ' = {%s}' % ', '.join(str(r.getrandbits(7)) for _ in range(k))))
    o.append('%sst s0, sa[%d];' % (e, gen.nst))
    if gen.new: o += newdecls(gen, g, ext)
    if gen.more:
        if g and not gen.new: o.append('int ck(int, int, int);')
        if not gen.new: o += ['%s%s %s%s;' % (e, T[{'osc': 'sc', 'ouc': 'uc'}.get(n, 'i')], n, '' if ext else ' = %d' % v) for n, v in OPAQUE.items()]
        o.append('typedef struct { %s a; %s b; } t2; typedef struct { %s a; %s b; %s c; } t4;' % tuple(T[x] for x in ('uc', 'sc', 'sc', 'uc', 'i')))
        o.append('%st2 z2%s; %st4 z4%s; t2 fz2(void); t4 fz4(void);' % (e, '' if ext else ' = {200, -3}', e, '' if ext else ' = {-100, 130, 0x1234}'))
        if gen.big: o.append('%s%s bg[%d];' % (e, T[gen.big[0]], gen.big[1]))
    o.append('void chk(%s v);\nvoid show(void);' % T['ul'])
    return o

def proto(f, g):
    T = GNAME if g else CNAME
    return '%s%s %s(%s)' % ('static ' if f.static else '', T[f.ret] if f.ret else 'void', f.name, ', '.join(['%s %s' % (T[t], v) for v, t in f.params] + ['%s *%s' % (T[a[1]], a[0]) for a in f.arrays]) or 'void')

RT = '''int putchar(int c);
%(ul)s crc;
void chk(%(ul)s v) { crc = (%(ul)s)((crc << 5) ^ (crc >> 27)) + v; }
void show(void) { static signed char i; for (i = 28; i >= 0; i -= 4) putchar("0123456789abcdef"[(unsigned)(crc >> i) & 15]); putchar(10); }
'''

ODD = '''void hop(unsigned char n) { if (jp) longjmp(*jp, n); }
unsigned long sink;
void tick(void) { %s; }
'''
ODDCC = '''typedef char jmp_buf[5];
int __fastcall__ __setjmp(jmp_buf buf);
#define setjmp __setjmp
void __fastcall__ longjmp(jmp_buf buf, int retval);
void * __fastcall__ signal(int sig, void __fastcall__ (*f)(int));
int __fastcall__ raise(int sig);
void * __fastcall__ bsearch(const void *key, const void *base, unsigned n, unsigned size, int __fastcall__ (*cmp)(const void *, const void *));
void __fastcall__ on_irq(void (*f)(void)); void off_irq(void); void __fastcall__ call_it(void (*f)(void));
'''
ODDGCC = '''#include <setjmp.h>
#include <stdlib.h>
#define on_irq(f)
#define off_irq()
#define call_it(f) f()
#define signal(n, f) f(n)
#define raise(n)
'''

def callback(gen, g, p, i, c):
    """the function that the library, or assembly code, calls: it calls one of the others"""
    T = GNAME if g else CNAME
    how, k, sel, args = c
    see = [x for x in gen.fns if (not x.static or x.part == p) and (gen.recursive or x.no < i)]
    b = ''
    if see:
        t = see[int(sel * len(see))]
        b = '%s(%s);' % (t.name, ', '.join(['(%s)%d' % (T[y], args[j]) for j, (x, y) in enumerate(t.params)] + [y[3] for y in t.arrays]))
        if t.ret: b = 'chk(' + b[:-1] + ');'
    b = 'if (again < 2) { ++again; %s --again; }' % b
    return {'asm': 'static void cb%d(void) { %s }', 'raise': 'static void cb%d_i(int n) { %s }', 'find': 'static int cb%d_c(const void *a, const void *b) { %s return 0; }'}[how] % (k, b)

def program(gen, g):
    """two source files"""
    T = GNAME if g else CNAME
    parts = []
    for p in range(gen.nparts):
        o = decls(gen, g, p); seen = set()
        if gen.odd: o.insert(0, ODDGCC if g else ODDCC); o.append('%sjmp_buf *jp;' % ('extern ' if p else '')); o.append('void hop(unsigned char n);')
        o.append('%sunsigned char again;' % ('extern ' if p else ''))
        for f in gen.fns:
            if not f.static or f.part == p: o.append(proto(f, g) + ';')
        for f in gen.fns:
            if f.part != p: continue
            def cbs(l):
                for q in l:
                    if q.op == 'cb': o.append(callback(gen, g, p, f.no, q.x))
                    for b in q.b: cbs(b)
            if gen.odd: cbs(f.body)
            o.append(proto(f, g) + ' {')
            for v, t in f.decl: o.append('    %s%s %s;' % ('static ' if v in f.statics else '', T[t], v))
            for v, t in f.pdecl: o.append('    %s *%s;' % (T.get(t, 'st'), v))
            for v, t, k in f.larr: o.append('    %s %s[%d];' % (T[t], v, k + (300 // SIZE[t] if gen.odd and f.no % 2 and not f.pure else 0)))       # (more than 256 bytes on the stack)
            for k, s in enumerate(f.body):
                if k == f.top and f.again:              # (perhaps itself) called again, in part through a pointer
                    see = [x for x in gen.fns if not x.static or x.part == p]
                    t = see[int(f.again[0] * len(see))]
                    a = ', '.join('(%s)%s' % (T[y], f.params[j][0] if j < len(f.params) and SIZE[y] == SIZE[f.params[j][1]] else f.again[2][j]) for j, (x, y) in enumerate(t.params))
                    a = ', '.join(([a] if a else []) + [y[3] for y in t.arrays])
                    c = '%s(%s)' % (('(*%s_p)' % t.name) if f.again[1] else t.name, a)
                    if f.again[1]: o.insert(o.index(proto(f, g) + ' {'), '%s%s (*%s_p)(%s) = %s;' % ('static ', T[t.ret] if t.ret else 'void', t.name, ', '.join([T[y] for x, y in t.params] + [T[y[1]] + ' *' for y in t.arrays]) or 'void', t.name) if ('PTR ' + t.name) not in seen else '')
                    if f.again[1]: seen.add('PTR ' + t.name)
                    o.append('    if (again < 2) { ++again; %s; --again; }' % (('chk(%s)' % c) if t.ret else c))
                P(s, g, 1, o)
            o.append('}')
        if p == 0:
            o.append(RT % T)
            if gen.new and g: o.append(HOST)
            if gen.more:
                o.append('t2 fz2(void) { return z2; }\nt4 fz4(void) { return z4; }')
                if g and not gen.new: o.append('#include <stdlib.h>\nint ck(int i, int off, int n) { if (i + off < 0 || i + off >= n) exit(3); return i; }')
            if gen.odd:
                o.append(ODD % '; '.join('sink += %s(%s)' % (f.name, ', '.join(['(%s)%d' % (T[t], 7 * j + 300) for j, (x, t) in enumerate(f.params)] + [y[3] for y in f.arrays]))
                                        for f in gen.fns if f.pure and (not f.static or f.part == 0)))
            o.append('int main(void) {')
            if gen.new: o += newinit(gen, g)
            if gen.odd: o.append('    on_irq(tick);')
            for s in gen.main: P(s, g, 1, o)
            for n, t, v in gen.globs: o.append('    chk(%s);' % n)
            for n, t, k in gen.arrs:
                for j in range(k): o.append('    chk(%s[%d]);' % (n, j))
            for j in ['s0'] + ['sa[%d]' % j for j in range(gen.nst)]:
                for fl in gen.fields: o.append('    chk(%s.%s);' % (j, fl[0]))
            if gen.odd: o.append('    off_irq();')
            if gen.more: o += ['    chk(%s);' % x for x in ('z2.a', 'z2.b', 'z4.a', 'z4.b', 'z4.c')]
            if gen.big: o += ['    chk(bg[%du]);' % x for x in FAR if x < gen.big[1]]
            if gen.new: o += newend(gen, g)
            o.append('    show();\n    return 0;\n}')
        parts.append('\n'.join(o) + '\n')
    return parts

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
WORK = os.path.join(ROOT, 'testwrk', '816')
TESTS = os.path.join(ROOT, 'test816')
REF = os.environ.get('CC65_REF', '')
HOSTCC = os.environ.get('HOSTCC', 'gcc')
EXE = '.exe' if os.name == 'nt' else ''

PRLIMIT = shutil.which('prlimit')
def sh(cmd, d, t=60):
    if PRLIMIT and cmd[0].startswith(os.path.join(ROOT, 'bin')): cmd = [PRLIMIT, '--as=2000000000', *cmd]       # a compiler that runs away is a fault like others
    try: p = subprocess.run(cmd, cwd=d, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=t)
    except subprocess.TimeoutExpired: return 99, b'timeout'
    except OSError: return 98, b'busy'
    return p.returncode, p.stdout

def run_gcc(parts, d, strict=False):
    for i, p in enumerate(parts): open('%s/g%d.c' % (d, i), 'w').write(p)
    if strict:
        w = ['-Werror=return-type', '-Werror=uninitialized', '-Werror=maybe-uninitialized', '-Werror=overflow', '-Werror=shift-count-overflow', '-Werror=array-bounds']
        r, o = sh([HOSTCC, '-O2', '-fwrapv', '-fsigned-char', '-fno-builtin', *w, '-c', '-o', 'g.o', 'g0.c'], d)
        for i in range(1, len(parts)): r, o = (r, o) if r else sh([HOSTCC, '-O2', '-fwrapv', '-fsigned-char', '-fno-builtin', *w, '-c', '-o', 'g.o', 'g%d.c' % i], d)
        if r: return None, 'warning'
    names = ['g%d.c' % i for i in range(len(parts))]          # (setjmp: without the optimizer the variables keep their values)
    r, o = sh([HOSTCC, '-w', '-O0' if 'jmp_buf' in parts[0] else '-O1', '-fwrapv', '-fno-strict-aliasing', '-fsigned-char', '-fno-builtin', '-o', 'g' + EXE, *names], d)
    if r: return None, o.decode(errors='replace')
    r, o = sh([os.path.join(d, 'g' + EXE)], d, .06 if 'jmp_buf' in parts[0] else 1)          # (what takes gcc a second is too long for the simulator, with interrupts much less)
    if os.path.exists(d + '/vlog'): os.replace(d + '/vlog', d + '/want.vlog')
    if strict and r == 0:               # variables that are read before they have a value: another result with other values
        # an index outside of its array (the mask has been cut off)
        sh([HOSTCC, '-w', '-O0', '-fsanitize=address,bounds', '-fno-sanitize-recover=all', '-fwrapv', '-fno-strict-aliasing', '-fsigned-char', '-fno-builtin', '-o', 'gi' + EXE, *['g%d.c' % i for i in range(len(parts))]], d)
        if sh(['env', 'ASAN_OPTIONS=detect_leaks=0', os.path.join(d, 'gi' + EXE)], d, 5) != (0, o): return None, 'bounds'
        for fill in ('zero', 'pattern'):
            sh([HOSTCC, '-w', '-O0', '-ftrivial-auto-var-init=' + fill, '-fwrapv', '-fno-strict-aliasing', '-fsigned-char', '-fno-builtin', '-o', 'gi' + EXE, *['g%d.c' % i for i in range(len(parts))]], d)
            if sh([os.path.join(d, 'gi' + EXE)], d, 2) != (0, o): return None, 'uninitialized'
    return (o if r == 0 else None), 'run %d' % r

SLOW = True       # give long programs more time

def config(cc, target):
    """the target's .cfg (8 bits: the program ends below IO) with memory for arrays at both ends"""
    c = open(cc + '/cfg/%s.cfg' % target).read()
    c = c.replace('start = $0200, size = $FFC0 - $0200 - __STACKSIZE__;', 'start = $0400, size = %s - $0400 - __STACKSIZE__;\n    LOW: file = "", start = $0200, size = $0200;\n    HIGH: file = "", start = $FDC0, size = $0200;' % ('$FDC0' if target == 'sim816' else '$D080'))
    c = c.replace('value = $0800', 'value = $1800')           # (some functions of the new programs have large frames)
    return c.replace('FEATURES {', 'SEGMENTS {\n    LOW: load = LOW, type = bss, optional = yes;\n    HIGH: load = HIGH, type = bss, optional = yes;\n}\nFEATURES {')

def run_cc(parts, d, cc, cpu, opts, tag, gen, times=1):
    files = ['c%d.c' % i for i in range(len(parts))]
    for f, p in zip(files, parts): open(os.path.join(d, f), 'w').write(p)
    target, sim = {'65816': ('sim816', 'sim816'), '6502': ('sim6502', 'sim65')}.get(cpu, ('sim65c02', 'sim65'))
    more = []; look = []
    full = cpu == '65816' or '--turbo' in opts
    if gen.new:
        open(os.path.join(d, 'new.cfg'), 'w').write(config(cc, target)); more = ['-C', 'new.cfg']
        if gen.odd: files += [os.path.join(TESTS, 'faults', f) for f in ('cb.s', 'onirq.s' if cpu == '65816' else 'onirq8.s')]
    r, o = sh([cc + '/bin/cl65', '-t', target, *more, '-Ln', tag + '.lbl', *opts, '-o', tag, *files], d)
    if r: return b'compile: ' + b' '.join(l for l in o.split(b'\n') if b'Warning' not in l)
    if more and full:
        lbl = {l.split()[2][1:]: int(l.split()[1], 16) for l in open('%s/%s.lbl' % (d, tag))}
        look = (['--one-bank'] if cpu == '65816' else []) + ['--watch-out', tag + '.vlog']
        for a, n in [(lbl['_vo_mark'], 1)] + [(IO + 16 * (i - 1) if io else lbl['_vo%d' % i], SIZE[t] * (n or 1)) for i, t, n, io in gen.vols]: look += ['--watch', '%d,%d' % (a, n)]
        if gen.odd: look += ['--irq-random', str(gen.irqs)]
    sim = os.path.join(ROOT, 'bin', sim)
    r, o = sh([sim, '-x', '400000000', *look, tag], d)
    if (SLOW or times > 1) and is_long(r, o): r, o = sh([sim, '-x', str(times * (5000000000 if cpu == '65816' else 60000000000)), *look, tag], d, 300 * times)       # a long program or an endless loop?
    if more and full and r == 0:
        m = volcheck(gen, open(d + '/want.vlog').read().splitlines(), open('%s/%s.vlog' % (d, tag)).read().splitlines(), lbl, 2 if cpu == '65816' else 1)
        if m: return m.encode()
    return o + (b'too many cycles' if is_long(r, o) else b'')

def so_far(o): return re.split(rb'sim|Error', o)[0]           # what a program has printed before it was stopped

def is_long(r, o): return r == 124 or r == 99 or b'too many cycles' in o or b'Maximum number of cycles' in o

V816 = [['-O'], [], ['--fast'], ['--small'], ['-O', '--no-whole-program'], ['-O', '--zp-frame', '6'], ['--fast', '--zp-frame', '200']]
T8 = [['--turbo', *o] for o in V816]                    # the same code generator for the 8-bit CPUs
V8 = [['-O', '-Oirs'], ['-O'], [], ['-Oirs']]

def variants(mode):
    v = []
    if mode in ('65816', 'both'): v += [('65816', o) for o in V816]
    if mode in ('65C02', 'both'): v += [('65C02', o) for o in V8]
    if mode in ('turbo', '65C02+'): v += [('65C02', o) for o in T8]
    if mode in ('turbo', '6502+'): v += [('6502', o) for o in T8]
    return v

def test(gen, d, vs, strict=False):
    """[(variant, output)] of the wrong ones; None if gcc cannot do it"""
    want, msg = run_gcc(program(gen, 1), d, strict)
    if want is None: return None, msg
    parts = program(gen, 0)
    bad = []; slow = False
    for i, (cpu, o) in enumerate(vs):
        out = run_cc(parts, d, ROOT, cpu, o, 't%d' % i, gen)
        # cc65 without its optimizer may write a branch that is too long; ca65 tells it
        if o in ([], ['--turbo']) and b'Range error' in out: continue
        if cpu != '65816' and b'memory area overflow' in out: continue          # (a very long program: more than 64 KB)
        if out != want: bad.append(((cpu, o), out))
        # what is there of a very long program is right, but it does not end: only the slowest code may be so slow
        if out != want and o in ([], ['--turbo']) and b'too many cycles' in out and want.startswith(so_far(out)): bad.pop(); slow = True
    if (slow or bad) and all(b'too many cycles' in b[1] and want.startswith(so_far(b[1])) for b in bad):
        # endless, or a long program? The other code generator tells it
        if SLOW and not (REF and bad) and b'too many cycles' in run_cc(parts, d, ROOT, '65C02', ['-O'], 'plain', gen, 2): return None, 'run 99'
        if slow and not bad: bad.append((vs[0], b'endless'))
        elif SLOW: bad = [b for b in bad if run_cc(parts, d, ROOT, *b[0], 'long', gen, 8) != want]
    if bad and REF:
        out = run_cc(parts, d, REF, '65C02', ['-O'], 'r', gen)
        if b'too many cycles' in out and all(b'too many cycles' in b[1] for b in bad): return None, 'run 99'
        if out != want: return [(b[0], b'(the unchanged compiler too) ' + b[1]) for b in bad], 'ref'
    return bad, want

def make(seed):
    gen = Gen(seed); gen.main = gen.mainbody()
    return gen

# ---- making a failing program smaller ----

def blocks(gen):
    out = [gen.main] + [f.body for f in gen.fns]
    i = 0
    while i < len(out):
        for s in out[i]: out.extend(s.b)
        i += 1
    return out

def exprs(gen):
    out = []
    def walk(l):
        for i, e in enumerate(l): out.append((l, i)); walk(e.k)
    for b in blocks(gen):
        for s in b: walk(s.e)
    return out

def reduce(gen, seed, vs, d):
    global SLOW
    SLOW = False
    def Kind(o):
        return re.sub(r"[^ ]*[0-9][^ ]*", '', o.decode(errors='replace')) if o[:7] in (b'compile', b'assembl', b'link: s') else o[:8].decode() if o[:8] in (b'volatile', b'sim816: ') and b'cycles' not in o else 'long' if b'too many cycles' in o else None
    bad, msg = test(gen, d, vs)
    if not bad: return gen, bad
    vs = [bad[0][0]]
    isref = msg == 'ref'
    kind = Kind(bad[0][1])
    end = time.time() + float(os.environ.get('SECONDS_MAX', 1e9))      # then what is left is the result
    def still(g):
        if time.time() > end: return False
        try: b, m = test(g, d, vs, True)
        except (KeyError, IndexError): return False
        if not b or (m == 'ref') != isref: return False
        return Kind(b[0][1]) == kind
    change = True; tries = 0
    while change and tries < 3000:
        change = False
        size = 8
        while size:
            bi = 0
            while bi < len(blocks(gen)):
                i = 0
                while i < len(blocks(gen)[bi]):
                    g = copy.deepcopy(gen); b = blocks(g)[bi]; tries += 1
                    cut = b[i:i + size]
                    if cut[-1].op == 'return' and i + size >= len(b): cut = cut[:-1]
                    if not cut: break
                    del b[i:i + len(cut)]
                    if still(g): gen = g; change = True
                    else: i += size
                bi += 1
            size //= 2
        # a block instead of the statement around it
        bi = 0
        while bi < len(blocks(gen)):
            i = 0
            while i < len(blocks(gen)[bi]):
                for k in range(len(blocks(gen)[bi][i].b)):
                    g = copy.deepcopy(gen); b = blocks(g)[bi]; b[i:i + 1] = b[i].b[k]; tries += 1
                    if still(g): gen = g; change = True; break
                i += 1
            bi += 1
        i = 0
        while i < len(exprs(gen)):
            l, j = exprs(gen)[i]; e = l[j]
            cand = [('kid', k) for k in range(len(e.k))]
            if e.op not in ('const',) : cand += [('c', 1), ('c', 0)]
            for c in cand:
                g = copy.deepcopy(gen); l2, j2 = exprs(g)[i]; tries += 1
                if e.t not in SIZE: continue
                k = l2[j2].k[c[1]] if c[0] == 'kid' else N('const', 'i', x=c[1])
                if k.t not in SIZE: continue
                l2[j2] = k if k.t == e.t else N('cast', e.t, k)
                if still(g): gen = g; change = True; break
            i += 1
    # declarations no one uses
    for f in list(gen.fns):
        g = copy.deepcopy(gen); g.fns = [x for x in g.fns if x.name != f.name]
        if still(g): gen = g
    return gen, test(gen, d, vs)[0]

def one(seed, vs, keep):
    d = tempfile.mkdtemp(prefix='fuzz%d-' % seed)
    try:
        gen = make(seed)
        bad, msg = test(gen, d, vs)
        if bad is None: return seed, 'skipped (too long)' if msg.startswith('run 99') else 'gcc: ' + msg[:200]
        if not bad: return seed, ''
        return seed, ('REF ' if msg == 'ref' else '') + '; '.join('%s %s: %s' % (b[0][0], ' '.join(b[0][1]), b[1][:90].decode(errors='replace').replace('\n', ' ')) for b in bad)
    except Exception as e:
        return seed, 'exception %r' % e
    finally: shutil.rmtree(d, ignore_errors=True)

def main():
    a = argparse.ArgumentParser()
    a.add_argument('--n', type=int, default=200); a.add_argument('--seed', type=int, default=1)
    a.add_argument('--jobs', type=int, default=os.cpu_count() or 4); a.add_argument('--reduce', type=int)
    a.add_argument('--mode', default='65816')
    a.add_argument('--keep', default=WORK + '/fuzz'); a.add_argument('--show', type=int)
    a.add_argument('--some', type=int, default=0, help='only so many of the variants for each program, one after the other')
    a = a.parse_args()
    tempfile.tempdir = os.environ.get('TMPDIR', WORK)
    os.makedirs(tempfile.tempdir, exist_ok=True)
    vs = variants(a.mode)
    if a.show is not None: print(program(make(a.show), 0)[0], program(make(a.show), 0)[1]); return
    if a.reduce is not None:
        d = '%s/%d' % (a.keep, a.reduce); shutil.rmtree(d, ignore_errors=True); os.makedirs(d)
        gen, bad = reduce(make(a.reduce), a.reduce, vs, d)
        p = program(gen, 0)
        print(p[0]); print('/* ---- */'); print(p[1]); print(bad, run_gcc(program(gen, 1), d)[0]); return
    def some(s): return [vs[(s * a.some + i) % len(vs)] for i in range(a.some)] if a.some else vs
    n = 0; nbad = 0; long = 0
    with ThreadPoolExecutor(a.jobs) as ex:
        for seed, r in ex.map(lambda s: one(s, some(s), a.keep), range(a.seed, a.seed + a.n)):
            n += 1
            if r.startswith('skipped'): long += 1
            elif r: nbad += 1; print('%d: %s' % (seed, r[:400]), flush=True)
    print('%d programs, %d variants each, %d with a difference, %d skipped (too long)' % (n, a.some or len(vs), nbad, long))
    sys.exit(nbad != 0)

if __name__ == "__main__": main()
