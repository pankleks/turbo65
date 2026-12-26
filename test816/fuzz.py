#!/usr/bin/env python3
# (C) 2026, Krzysztof Heim. Same licence as cc65 (zlib), see LICENSE.
"""fuzz.py - random C programs: does cc65's code compute what gcc's does?

fuzz.py [--n 1000] [--seed 1] [--jobs N] [--reduce SEED] [--mode 65816|65C02|both] [--some N]

Every program is printed twice from one tree: for cc65 as plain C, for the
compiler of this computer with a cast to the type of the C standard for an int
of 16 bits after every operation. The output (checksums) of both must be the
same with every set of options. A failure is printed with its seed; --show SEED
prints the program, --reduce SEED makes it smaller first.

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
    if op == 'post': return '%s%s' % (k[0], n.x)
    if op == 'pre': return '%s%s' % (n.x, k[0])
    if op == 'asg':             # an assignment, for its value
        l = []; P(S('=' if n.x == '=' else 'op=', n.k, x=n.x), g, 0, l)
        return '(%s)' % l[0].rstrip(';')
    raise Exception(op)

class S:
    """statement: op, expressions, blocks, extra"""
    def __init__(s, op, e=(), b=(), x=None): s.op, s.e, s.b, s.x = op, list(e), [list(q) for q in b], x

def P(s, g, ind, out):
    t = '    ' * ind
    e = [E(x, g) for x in s.e]
    op = s.op
    def block(b, i):
        for q in b: P(q, g, i, out)
    if op == '=':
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
        s.globs = []; s.arrs = []; s.structs = []; s.fns = []
        s.recursive = r.random() < .6           # (without: counters of loops may be static, as with #pragma static-locals)
        for i in range(r.randint(3, 8)): s.globs.append(('g%d' % i, r.choice(TYPES), r.random() < .08))
        tiny = r.random() < .35                 # small arrays: two accesses often mean the same element
        for i in range(r.randint(2, 5)): s.arrs.append(('a%d' % i, r.choice(TYPES), r.choice([2, 2, 3, 4] if tiny else [4, 8, 8, 16, 10, 7])))
        s.fields = [('f%d' % i, r.choice(TYPES)) for i in range(r.randint(2, 6))]
        # (bit-fields: less bits than an int, so they are an int in every expression)
        s.fields += [('b%d' % i, 'i', r.randint(1, 9) if r.random() < .8 else r.randint(10, 15), r.choice(['unsigned', 'unsigned', 'signed'])) for i in range(r.randint(0, 3))]
        s.nst = r.choice([2, 2, 3] if tiny else [2, 4, 5, 8])
        s.n = 0
        for i in range(r.randint(2, 6)): s.fns.append(s.func(i))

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
        for _ in range(12):
            c = r.random()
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
        if f: return s.call(r.choice(f), d - 1)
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
        keep = len(s.ptrs), len(s.sptrs)
        for _ in range(n):
            c = r.random()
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
        del s.ptrs[keep[0]:], s.sptrs[keep[1]:]         # (not set on every way)
        return out

    def func(s, i):
        r = s.r; f = Fn()
        f.name = 'fn%d' % i
        f.part = i % 2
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
        f.arr = None
        init = []
        for j in range(r.randint(1, 5)):
            t = r.choice(TYPES); v = s.newloc(t)
            init.append(S('=', [N('var', t, x=v), s.expr(1)])); s.locs.append((v, t))
        f.larr = []
        if r.random() < .25:
            t = r.choice(TYPES); f.larr.append(('la%d' % i, t, 8))
            v = s.newloc('uc')
            init.append(S('for', (), [[S('=', [N('idx', t, N('var', 'uc', x=v), x='la%d' % i), s.expr(1)])]], (v, 0, 8, 1)))
            s.arrs = s.arrs + [f.larr[0]]
        f.top = s.top = len(init)
        body = s.stmts(r.randint(2, 7), 3, 0)
        s.arrs = s.globals
        f.body = init + body
        if f.ret: f.body.append(S('return', [s.expr(2)], x=f.ret))
        f.decl = list(s.decl); f.pdecl = list(s.pdecl)
        f.statics = {v for v, t in f.decl if r.random() < (.25 if s.recursive else .6)}          # (they begin as 0, and keep their values)
        def counters(l):        # a recursive call must not change the counter of a loop that runs: no static ones
            for x in l:
                if x.op in ('for', 'while', 'do'): f.statics.discard(x.x[0])
                for b in x.b: counters(b)
        if s.recursive: counters(f.body)
        f.again = None if f.pure or not s.recursive or r.random() < .5 else (r.random(), r.random() < .4, [r.choice([0, 1, 5, 200, 1000]) for _ in range(4)])
        s.ptrs = []; s.sptrs = []
        return f

    def mainbody(s):
        s.pure = False; s.locs = []; s.loop = []; s.ptrs = []; s.sptrs = []; s.part = 0; s.ltypes = {}
        out = []
        for _ in range(2):
            for f in s.fns:
                if f.static and f.part != 0: continue
                k = N('call', f.ret, *[s.const(None) for p in f.params], x=(f.name, [p[1] for p in f.params], [a[3] for a in f.arrays]))
                out.append(S('chk', [k]) if f.ret else S('expr', [k]))
                out.append(S('text', x='show();'))
        return out

def decls(gen, g, ext):
    T = GNAME if g else CNAME
    o = []
    if not ext or g != 2: pass
    r = random.Random(5)
    e = 'extern ' if ext else ''
    if g: o.append('#include <stdint.h>')
    o.append('typedef struct { %s } st;' % ' '.join('%s %s;' % (T[f[1]], f[0]) if len(f) < 3 else '%s %s:%d;' % (f[3], f[0], f[2]) for f in gen.fields))
    for n, t, v in gen.globs: o.append('%s%s%s %s%s;' % (e, 'volatile ' if v else '', T[t], n, '' if ext else ' = %d' % (r.getrandbits(7))))
    for n, t, k in gen.arrs: o.append('%s%s %s[%d]%s;' % (e, T[t], n, k, '' if ext else ' = {%s}' % ', '.join(str(r.getrandbits(7)) for _ in range(k))))
    o.append('%sst s0, sa[%d];' % (e, gen.nst))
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

def program(gen, g):
    """two source files"""
    T = GNAME if g else CNAME
    parts = []
    for p in (0, 1):
        o = decls(gen, g, p == 1); seen = set()
        o.append('%sunsigned char again;' % ('extern ' if p else ''))
        for f in gen.fns:
            if not f.static or f.part == p: o.append(proto(f, g) + ';')
        for f in gen.fns:
            if f.part != p: continue
            o.append(proto(f, g) + ' {')
            for v, t in f.decl: o.append('    %s%s %s;' % ('static ' if v in f.statics else '', T[t], v))
            for v, t in f.pdecl: o.append('    %s *%s;' % (T.get(t, 'st'), v))
            for v, t, k in f.larr: o.append('    %s %s[%d];' % (T[t], v, k))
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
            o.append('int main(void) {')
            for s in gen.main: P(s, g, 1, o)
            for n, t, v in gen.globs: o.append('    chk(%s);' % n)
            for n, t, k in gen.arrs:
                for j in range(k): o.append('    chk(%s[%d]);' % (n, j))
            for j in ['s0'] + ['sa[%d]' % j for j in range(gen.nst)]:
                for fl in gen.fields: o.append('    chk(%s.%s);' % (j, fl[0]))
            o.append('    show();\n    return 0;\n}')
        parts.append('\n'.join(o) + '\n')
    return parts

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
WORK = os.path.join(ROOT, 'testwrk', '816')
REF = os.environ.get('CC65_REF', '')
HOSTCC = os.environ.get('HOSTCC', 'gcc')
EXE = '.exe' if os.name == 'nt' else ''

def sh(cmd, d, t=60):
    try: p = subprocess.run(cmd, cwd=d, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=t)
    except subprocess.TimeoutExpired: return 99, b'timeout'
    except OSError: return 98, b'busy'
    return p.returncode, p.stdout

def run_gcc(parts, d, strict=False):
    for i, p in enumerate(parts): open('%s/g%d.c' % (d, i), 'w').write(p)
    if strict:
        w = ['-Werror=return-type', '-Werror=uninitialized', '-Werror=maybe-uninitialized', '-Werror=overflow', '-Werror=shift-count-overflow', '-Werror=array-bounds']
        r, o = sh([HOSTCC, '-O2', '-fwrapv', '-fsigned-char', '-fno-builtin', *w, '-c', '-o', 'g.o', 'g0.c'], d)
        if r == 0: r, o = sh([HOSTCC, '-O2', '-fwrapv', '-fsigned-char', '-fno-builtin', *w, '-c', '-o', 'g.o', 'g1.c'], d)
        if r: return None, 'warning'
    r, o = sh([HOSTCC, '-w', '-O1', '-fwrapv', '-fno-strict-aliasing', '-fsigned-char', '-fno-builtin', '-o', 'g' + EXE, 'g0.c', 'g1.c'], d)
    if r: return None, o.decode(errors='replace')
    r, o = sh([os.path.join(d, 'g' + EXE)], d, 1)          # (what takes gcc a second is too long for the simulator)
    if strict and r == 0:               # variables that are read before they have a value: another result with other values
        for fill in ('zero', 'pattern'):
            sh([HOSTCC, '-w', '-O0', '-ftrivial-auto-var-init=' + fill, '-fwrapv', '-fno-strict-aliasing', '-fsigned-char', '-fno-builtin', '-o', 'gi' + EXE, 'g0.c', 'g1.c'], d)
            if sh([os.path.join(d, 'gi' + EXE)], d, 2) != (0, o): return None, 'uninitialized'
    return (o if r == 0 else None), 'run %d' % r

SLOW = True       # give long programs more time

def run_cc(parts, d, cc, cpu, opts, tag):
    for i, p in enumerate(parts): open('%s/c%d.c' % (d, i), 'w').write(p)
    target, sim = ('sim816', 'sim816') if cpu == '65816' else ('sim65c02', 'sim65')
    r, o = sh([cc + '/bin/cl65', '-t', target, *opts, '-o', tag, 'c0.c', 'c1.c'], d)
    if r: return b'compile: ' + b' '.join(l for l in o.split(b'\n') if b'Warning' not in l)
    sim = os.path.join(ROOT, 'bin', sim)
    r, o = sh([sim, '-x', '400000000', tag], d)
    if SLOW and is_long(r, o): r, o = sh([sim, '-x', '5000000000', tag], d, 300)       # a long program or an endless loop?
    return o + (b'too many cycles' if is_long(r, b'') else b'')

def is_long(r, o): return r == 124 or r == 99 or b'too many cycles' in o

V816 = [['-O'], [], ['--fast'], ['--small'], ['-O', '--no-whole-program'], ['-O', '--zp-frame', '6'], ['--fast', '--zp-frame', '200']]
V8 = [['-O', '-Oirs'], ['-O'], [], ['-Oirs']]

def variants(mode):
    v = []
    if mode in ('65816', 'both'): v += [('65816', o) for o in V816]
    if mode in ('65C02', 'both'): v += [('65C02', o) for o in V8]
    return v

def test(gen, d, vs, strict=False):
    """[(variant, output)] of the wrong ones; None if gcc cannot do it"""
    want, msg = run_gcc(program(gen, 1), d, strict)
    if want is None: return None, msg
    parts = program(gen, 0)
    bad = []; slow = False
    for i, (cpu, o) in enumerate(vs):
        out = run_cc(parts, d, ROOT, cpu, o, 't%d' % i)
        # cc65 without its optimizer may write a branch that is too long; ca65 tells it
        if o == [] and b'Range error' in out: continue
        if out != want: bad.append(((cpu, o), out))
        # what is there of a very long program is right, but it does not end: only the slowest code may be so slow
        if out != want and o == [] and b'too many cycles' in out and want.startswith(out[:out.index(b'sim')]): bad.pop(); slow = True
    if slow and bad and all(b'too many cycles' in b[1] and want.startswith(b[1][:b[1].index(b'sim')]) for b in bad): return None, 'run 99'
    if bad and REF:
        out = run_cc(parts, d, REF, '65C02', ['-O'], 'r')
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
        return re.sub(r"[^ ]*[0-9][^ ]*", '', o.decode(errors='replace')) if o[:7] in (b'compile', b'assembl', b'link: s') else 'long' if b'too many cycles' in o else None
    bad, msg = test(gen, d, vs)
    if not bad: return gen, bad
    vs = [bad[0][0]]
    isref = msg == 'ref'
    kind = Kind(bad[0][1])
    end = time.time() + float(os.environ.get('SECONDS_MAX', 1e9))      # then what is left is the result
    def still(g):
        if time.time() > end: return False
        try: b, m = test(g, d, vs, True)
        except KeyError: return False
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
