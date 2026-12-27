#!/usr/bin/env python3
# (C) 2026, Krzysztof Heim. Same licence as cc65 (zlib), see LICENSE.
"""run.py - the tests for the 65816 (make test816)

run.py [suite] [golden] [driver] [irq] [faults] [fuzz] [--jobs N] [--update] [--cpu 65C02|6502]

--cpu: suite and fuzz with the same code generator for the 8-bit CPUs (cc65 --turbo)

suite   the programs of ../test/val and ../test/ref, compiled by cl65 -t sim816
        with several options and run in sim816. What the ones of ref print is
        compared with the same program made by the compiler of this computer.
golden  size and cycles of the functions in bench.c against golden.txt. After a
        change that is wanted: --update.
driver  what cl65 does with a program: names with spaces, assembly files,
        libraries, -c, errors, parallel calls, a full zero page.
irq     a C function that is called in interrupts.
faults  the programs that were compiled wrongly once.
fuzz    400 random programs of four kinds (fuzz.py runs more of them).

Without a name: all. Needs the tools, the library sim816 and gcc or clang
(environment: HOSTCC).
"""
import argparse, os, re, shutil, subprocess, sys
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
WORK = os.path.join(ROOT, 'testwrk', '816')
HOSTCC = os.environ.get('HOSTCC') or next((c for c in ('gcc', 'clang', 'cc') if shutil.which(c)), 'gcc')
EXE = '.exe' if os.name == 'nt' else ''

# What the code generator doesn't support, see doc/65816.md
KNOWN = {
    'bug1209-ind-goto-rev': 'computed goto', 'bug1211-ice-move-refs-1': 'computed goto', 'computedgoto': 'computed goto',
    'trampoline': 'wrapped-call', 'trampoline-params': 'wrapped-call', 'trampoline-varargs': 'wrapped-call',
    'booltrans': '%g in asm', 'bug1252': '%g in asm', 'bug897': '%g in asm', 'optimizer-bug-pr2262': '%g in asm', 'optshift': '%g in asm',
    'bzero': '__AX__ behind a call of a function without a result',
}

TARGET, SIM, MORE = 'sim816', 'sim816', []            # --cpu 65C02, 6502: the same code generator for these (--turbo)
OPTIONS = [('none', []), ('O', ['-O']), ('small', ['--small']), ('fast', ['--fast']), ('single', ['-O', '--no-whole-program'])]


def tool(name): return os.path.join(ROOT, 'bin', name + EXE)

def run(cmd, cwd, stdin=None, timeout=300):
    """(exit code, stdout, stderr)"""
    f = open(stdin, 'rb') if stdin else subprocess.DEVNULL
    try:
        p = subprocess.run(cmd, cwd=cwd, stdin=f, stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=timeout)
        return p.returncode, p.stdout, p.stderr
    except subprocess.TimeoutExpired: return 999, b'', b'timeout'
    finally:
        if stdin: f.close()

def text(b): return b.replace(b'\r', b'')

def first(err):
    l = [x for x in err.decode(errors='replace').split('\n') if x and 'Warning' not in x and 'Note' not in x]
    return l[0][:150] if l else ''

def clean(name):
    d = os.path.join(WORK, name)
    shutil.rmtree(d, ignore_errors=True)
    os.makedirs(d)
    return d


# ---- the programs of cc65's own tests

def suite_one(kind, name, opts, work):
    """'' if it is right, else what is wrong"""
    src = os.path.join(ROOT, 'test', kind)
    c = os.path.join(src, name + '.c')
    out = os.path.join(work, name)
    if os.path.exists(os.path.join(src, name + '.cref')):       # the messages of the compiler are the test
        r, o, e = run([tool('cc65'), '-t', TARGET, *MORE, *[x for x in opts if x.startswith('-O')], '-o', out + '.s', name + '.c'], src)
        return '' if text(e) == text(open(os.path.join(src, name + '.cref'), 'rb').read()) else 'other messages'
    r, o, e = run([tool('cl65'), '-t', TARGET, *MORE, *opts, '--obj-path', work, '-o', out, c], work)
    if r: return 'does not compile: ' + first(e)
    inp = {'yaccdbg': 'yacc', 'yacc2': 'yacc'}.get(name, name) + '.in'
    inp = os.path.join(src, inp) if os.path.exists(os.path.join(src, inp)) else None
    r, o, e = run([tool(SIM), '-x', '4000000000', out], src, inp)
    if kind == 'val': return '' if r == 0 else 'exit code %d %s' % (r, first(e))
    ref = os.path.join(WORK, 'host', name + '.ref')
    if not os.path.exists(ref): return 'no reference: ' + open(ref + '.err').read()[:200]
    return '' if text(o) == text(open(ref, 'rb').read()) else 'prints something else %s' % first(e)

def host_one(name):
    src = os.path.join(ROOT, 'test', 'ref')
    out = os.path.join(WORK, 'host', name)
    r, o, e = run([HOSTCC, '-std=gnu17', '-O2', '-w', '-Wno-error=implicit-int', '-Wno-error=implicit-function-declaration', '-Wno-error=int-conversion', '-Wno-error=incompatible-pointer-types', '-funsigned-char', '-fwrapv', '-fno-strict-aliasing', '-o', out + EXE, name + '.c'], src)
    if r == 0:
        inp = os.path.join(src, {'yaccdbg': 'yacc', 'yacc2': 'yacc'}.get(name, name) + '.in')
        r, o, e = run([out + EXE], src, inp if os.path.exists(inp) else None)
        open(out + '.ref', 'wb').write(o)
    else: open(out + '.ref.err', 'wb').write(e)

def suite(a):
    names = {k: sorted(f[:-2] for f in os.listdir(os.path.join(ROOT, 'test', k)) if f.endswith('.c')) for k in ('val', 'ref')}
    clean('host')
    bad = 0
    with ThreadPoolExecutor(a.jobs) as ex:
        list(ex.map(host_one, names['ref']))
        for label, opts in OPTIONS:
            jobs = []
            for k in names:
                w = clean('%s-%s' % (k, label))
                jobs += [(k, n, ex.submit(suite_one, k, n, opts, w)) for n in names[k]]
            right = known = wrong = 0
            for k, n, j in jobs:
                r = j.result()
                if r == '':
                    right += 1
                    if n in KNOWN and k == 'val': print('  %s/%s is right now: take it out of KNOWN' % (k, n)); wrong += 1
                elif k == 'val' and n in KNOWN: known += 1
                else: print('  %s/%s: %s' % (k, n, r)); wrong += 1
            print('suite, %s: %d right, %d known not to work, %d wrong' % (' '.join(opts) or 'no option', right, known, wrong), flush=True)
            bad += wrong
    return bad


# ---- size and speed

def golden(a):
    w = clean('golden')
    lines = []
    sums = set()
    for label, opts in OPTIONS:
        r, o, e = run([tool('cl65'), '-t', 'sim816', *opts, '-g', '-Ln', 'bench.lbl', '-o', 'bench', os.path.join(HERE, 'bench.c')], w)
        if r: print(e.decode()); return 1
        r, o, e = run([tool('sim816'), '--functions', 'bench.lbl', 'bench'], w)
        sums.add(o.strip())
        size = cycles = 0
        for l in text(e).decode().split('\n'):
            m = re.match(r'(b_\w+) +(\d+) calls +(\d+) cycles +(\d+) bytes', l)
            if m:
                lines.append('%-7s %-12s %8s cycles %5s bytes' % (label, m[1], m[3], m[4]))
                cycles += int(m[3]); size += int(m[4])
        lines.append('%-7s %-12s %8d cycles %5d bytes' % (label, 'all', cycles, size))
    f = os.path.join(HERE, 'golden.txt')
    if len(sums) != 1: print('golden: different results:', sums); return 1
    lines.insert(0, 'result ' + sums.pop().decode())
    if a.update:
        open(f, 'w', newline='\n').write('\n'.join(lines) + '\n')
        print('golden: written')
        return 0
    old = open(f).read().split('\n')[:-1]
    diff = 0
    for x, y in zip(old, lines):
        if x != y: print('  was: %s\n  now: %s' % (x, y)); diff = 1
    if len(old) != len(lines): diff = 1
    print('golden: %s' % ('sizes or cycles are not those of golden.txt (if it is wanted: --update)' if diff else 'right'))
    return diff


# ---- cl65

def driver(a):
    w = os.path.join(clean('driver'), 'a name with spaces')
    os.makedirs(w)
    def put(name, s): open(os.path.join(w, name), 'w').write(s)
    put('my prog.c', '''#include <stdio.h>
extern int twice (int x);
extern int __fastcall__ add (int x, int y);
extern int lib (int x);
int main (void)
{
    int i, sum = 0;
    unsigned char unused;
    for (i = 0; i < 10; ++i) sum += twice (i) + add (i, 3) + lib (i);
    printf ("%d\\n", sum);
    return 7;
}
''')
    put('two.c', 'int twice (int x) { return x * 2; }\n')
    put('lib1.c', 'extern int help (int x); int lib (int x) { return help (x) + 1; }\n')
    put('lib2.c', 'int help (int x) { return x ^ 1; }\n')
    put('bad.c', 'int bad (void) { return nothing; }\n')
    put('add it.s', '''        .export _add
        .import popax
        .importzp ptr1
_add:   sta ptr1
        stx ptr1+1
        jsr popax
        clc
        adc ptr1
        pha
        txa
        adc ptr1+1
        tax
        pla
        rts
''')
    put('zp.c', '''unsigned a[10], b[10];
volatile unsigned r;
static unsigned f (unsigned x, unsigned y, unsigned z)
{
    unsigned i, s = 0, t = 1, u = 2, v = 3, w = 4;
    for (i = 0; i < 10; ++i) { s += a[i] * x; t ^= b[i] + y; u += s ^ t; v -= u + z; w += v ^ s; a[i] = w; }
    return s + t + u + v + w;
}
int main (void) { r = f (r, 3, 4) + f (r, 5, 6); return 0; }
''')
    # arrays of functions that never run together
    put('share.c', '''extern int use (char* p, int n);
int f1 (int x) { char b[600]; return use (b, 600) + b[x]; }
int f2 (int x) { char b[700]; return use (b, 700) + b[x]; }
int f3 (int x) { char b[800]; return use (b, 800) + b[x]; }
int main (void) { return f1 (1) + f2 (2) + f3 (3); }
''')
    put('use.c', 'int use (char* p, int n) { int i; for (i = 0; i < n; ++i) p[i] = i; return 1; }\n')
    put('check.c', '#pragma check-stack (on)\nint f (int x) { return x + 1; }\nint main (void) { return f (2); }\n')
    put('full.c', '#pragma bss-name (push, "ZEROPAGE")\nchar big[40];\n#pragma bss-name (pop)\nint main (void) { return big[3]; }\n')
    # what is known of the library's functions: also with functions of the program's own that no other one calls (exit, sleep), and with the short routines
    put('known.c', '''#include <string.h>
static char s[20], t[20];
static int one (int a, int b) { return a - b; }
static int two (int a, int b) { return strcmp (s, t) ? a : b; }
static int walk (int n, int (*f) (int, int)) { int i, r = 0; for (i = 1; i < n; ++i) { strcpy (s, t); r += f (i, n) * n; } return r; }
int main (void) { return walk (3, one) + walk (4, two); }
''')
    put('start.s', '; program-info: plain\n        .import _main\n        .export _exit\n        .export __STARTUP__ : absolute = 1\n_exit:  jsr _main\n        rts\n        .export _sleep\n_sleep: rts\n')
    cl = [tool('cl65'), '-t', 'sim816']
    all_c = ['my prog.c', 'two.c', 'add it.s']
    bad = []
    def check(what, ok):
        if not ok: bad.append(what); print('  cl65: ' + what)
    def right(name): return run([tool('sim816'), name], w)[:2] == (7, b'220\n') or run([tool('sim816'), name], w)[1] == b'220\r\n'
    def left(): return sorted(f for f in os.listdir(w) if re.search(r'\.\d+\.\d+\.', f))
    def call(*args): return run([*cl, *args], w)

    r, o, e = call('-O', '-c', 'lib1.c', 'lib2.c')
    r2 = run([tool('ar65'), 'a', 'my lib.lib', 'lib1.o', 'lib2.o'], w)[0]
    check('-c and a library', r == 0 and r2 == 0)
    r, o, e = call('-O', '-o', 'my out', *all_c, 'my lib.lib')
    check('a program in one step', r == 0 and right('my out'))
    check('each warning once', e.count(b'Warning') == 1)
    r, o, e = call('-O', *all_c, 'my lib.lib')
    check('the default name of the program', r == 0 and right('my prog'))
    r, o, e = call('-O', 'my prog.c', 'two.c', '-c')
    check('-c behind the files', r == 0 and os.path.exists(os.path.join(w, 'my prog.o')))
    r, o, e = call('-c', 'add it.s')
    check('-c with an assembly file', r == 0 and os.path.exists(os.path.join(w, 'add it.o')))
    r, o, e = call('-o', 'p2', 'my prog.o', 'two.o', 'add it.o', 'my lib.lib')
    check('linking objects', r == 0 and right('p2'))
    r, o, e = call('-O', '-o', 'p3', 'my prog.c', 'two.o', 'add it.o', 'my lib.lib')
    check('C files and objects', r == 0 and right('p3'))
    r, o, e = call('-O', '-g', '--add-source', '--create-dep', 'x.d', '-m', 'x.map', '-Ln', 'x.lbl', '-Wl', '--dbgfile,x.dbg', '-o', 'p4', *all_c, 'my lib.lib')
    check('files with information', r == 0 and right('p4') and all(os.path.getsize(os.path.join(w, 'x' + s)) > 0 for s in ('.d', '.map', '.lbl', '.dbg')))
    r, o, e = call('-O', '-o', 'no1', 'my prog.c', 'bad.c', 'two.c')
    check('an error in a C file', r != 0 and e.count(b'nothing') == 1 and not os.path.exists(os.path.join(w, 'no1')))
    r, o, e = call('-O', '-o', 'no2', *all_c)
    check('an unresolved symbol', r != 0 and b'_lib' in e and not os.path.exists(os.path.join(w, 'no2')))
    check('a missing C file', call('-O', '-o', 'no3', 'nofile.c')[0] != 0)
    check('a missing object file', call('-O', '-o', 'no3', 'two.c', 'nofile.o')[0] != 0)
    none = [tool('cl65'), '-t', 'none', '--cpu', '65816', '-O']
    r, o, e = run([*none, '-m', 'zp.map', '-o', 'zp', 'zp.c'], w)
    check('a small zero page', r == 0 and e == b'')
    r, o, e = run([*none, '-m', 'share.map', '-o', 'share', 'share.c', 'use.c'], w)
    check('arrays share memory', r == 0 and int(re.search(r'\nBSS +\w+ +\w+ +(\w+)', open(os.path.join(w, 'share.map')).read())[1], 16) < 900)
    r, o, e = run([*none, '-o', 'check', 'check.c'], w)
    check('--check-stack', r == 0 and e.count(b'--check-stack') == 1)
    sizes = []
    for i, more in enumerate((['-Oirs', '--codesize', '50'], ['--small'], ['--small', 'start.s'])):
        run([*none[:-1], '-m', 'known%d.map' % i, '-o', 'known', *more, 'known.c'], w)
        m = re.search(r'\nknown\.c\S*:\n((?: .*\n)+)', open(os.path.join(w, 'known%d.map' % i)).read())
        sizes.append(m and re.findall(r'(\w+) +Offs=\w+ +Size=(\w+)', m[1]))
    check('the same code with a start-up file and with --small', sizes[0] and sizes[0] == sizes[1] == sizes[2])
    r, o, e = run([*none, '-o', 'full', 'full.c'], w)
    check('a full zero page', r != 0 and b'overflow' in e)
    with ThreadPoolExecutor(6) as ex:
        l = list(ex.map(lambda i: call('-O', '-o', 'par%d' % i, *all_c, 'my lib.lib')[0], range(6)))
    check('parallel calls', l == [0] * 6 and all(right('par%d' % i) for i in range(6)))
    check('temporary files are left: %s' % left(), not left())

    # what an assembler file says about itself: as .fopt or as a comment, but not in an included file
    put('inc.inc', '; program-info: interrupt\n')
    def info_of(text):
        put('pi.s', text + '\n .export _pi\n_pi: rts\n .include "inc.inc"\n')
        r1 = run([tool('ca65'), '-o', 'pi.o', 'pi.s'], w)[0]
        r2 = run([tool('ld65'), '-t', 'none', '--program-info-out', 'pi.inf', '-o', 'pi', 'pi.o', os.path.join(ROOT, 'lib', 'none.lib')], w)[0]
        return r1 or [l for l in open(os.path.join(w, 'pi.inf')).read().split('\nA ')[1].split('\n') if l in ('I', 'H')]
    check('program-info: none', info_of('; nothing') == ['I', 'H'])
    for t in ('; program-info: %s', ';; program-info: %s', ' .fopt comment, "program-info: %s"'):
        check('program-info: ' + t, [info_of(t % x) for x in ('plain', 'pointers', 'interrupt', 'pointers interrupt')] == [[], ['I'], ['H'], ['I', 'H']])
    check('program-info: a wrong word', info_of('; program-info: plane') == 1)
    def use_of(text):               # is the address of a function used, or does the file only jump there?
        info_of(text + '\n .import _f')
        return re.findall(r'^([RT]) f$', open(os.path.join(w, 'pi.inf')).read(), re.M)
    plain = '; program-info: plain\n '
    check('a file that only calls a function', [use_of(plain + x) for x in ('jmp _f', 'jsr _f', ' lda _f+1,x', '.proc x\n jmp _f\n .endproc')] == [['R']] * 4)
    check('a file that uses the address of a function', [use_of(x) for x in (plain + '.addr _f', plain + 'lda #<_f', plain + 'jmp _f\n .addr _f',
                                                         plain + '.p816\n pea _f', plain + '.word _f-1', 'jmp _f')] == [['R', 'T']] * 6)

    # object files that were compiled with different knowledge about the program don't link
    f = [os.path.join(HERE, 'faults', x) for x in ('m1a.c', 'm1b.c')]
    info = ''
    for x in f:
        run([tool('cc65'), '-t', 'sim816', '-O', '--program-info-out', 'x.inf', '-o', 'x.s', x], w)
        info += open(os.path.join(w, 'x.inf')).read()
    put('all.inf', info)
    def pair(*more):
        for x, m in zip(f, more):
            o = os.path.basename(x) + '.o'
            if run([tool('cc65'), '-t', 'sim816', '-O', '--program-info', os.path.join(ROOT, 'asminc', 'library.info'), '--program-info', 'all.inf', *m, '-o', 'x.s', x], w)[0]: return 'compiler'
            if run([tool('ca65'), '-t', 'sim816', '-o', o, 'x.s'], w)[0]: return 'assembler'
        r, o, e = call('-o', 'pair', 'm1a.c.o', 'm1b.c.o')
        return '' if r == 0 else '__N8_' if b'__N8_' in e else 'linker'
    check('object files that belong together', pair([], []) == '')
    check('object files with another --zp-frame', pair([], ['--zp-frame', '4']) == '__N8_')
    check('object files with other program information', pair([], ['--program-info', 'x.d']) == '__N8_')

    # the zero page of the PC Engine is at $2000 for a pointer
    put('pce.c', 'int g (int* p) { static int n; *p += 1; return ++n > 5 ? g (p + 1) : *p; }\nint v;\nint h (int a, int b) { return g (&a) + a + b; }\nint main (void) { return v = h (v, 3) + h (4, v); }\n')
    pce = [tool('cc65'), '-t', 'pce', '--turbo', '-O', '-o', 'pce.s']
    r = run([*pce, '--program-info-out', 'pce.inf', 'pce.c'], w)[0] or run([*pce, '--program-info', os.path.join(ROOT, 'asminc', 'library.info'), '--program-info', 'pce.inf', 'pce.c'], w)[0]
    check('an address in the zero page of the PC Engine', r == 0 and '#<(zframe+8192)' in open(os.path.join(w, 'pce.s')).read())

    # each variable is in the segment that #pragma bss-name gave where it is declared
    r, o, e = run([tool('cc65'), '-t', 'none', '--cpu', '65816', '-O', '-o', 'segments.s', os.path.join(HERE, 'segments.c')], w)
    seg = ''; n = 0
    for l in open(os.path.join(w, 'segments.s')):
        m = re.match(r'\s*\.segment\s+"(\w+)"', l)
        if m: seg = m[1]
        m = re.match(r'_v_(\w+?)\d*:', l)
        if m: n += 1; check('segment of ' + m[0], m[1] == seg)
        if re.search(r'\.res\s+123', l): n += 1; check('segment of a local array with static-locals', seg == 'XX')
    check('segments', r == 0 and n == 10)
    print('driver: ' + ('%d wrong' % len(bad) if bad else 'right'))
    if not bad: shutil.rmtree(os.path.join(WORK, 'driver'))      # (make checkstyle doesn't like names with spaces)
    return len(bad)


def irq(a):
    w = clean('irq')
    bad = 0
    for label, opts in OPTIONS:
        r, o, e = run([tool('cl65'), '-t', 'sim816', *opts, '-o', 'irq', os.path.join(HERE, 'irq.c')], w)
        for n in (7001, 9511, 13001):
            r2, o, e2 = run([tool('sim816'), '--irq', str(n), '-x', '100000000', 'irq'], w)
            if r or r2 or text(o) != b'2924279640\n2924279640 ok many\n':
                print('  %s, every %d cycles: %s %s' % (label, n, o, e + e2)); bad += 1
    print('irq: ' + ('%d wrong' % bad if bad else 'right'))
    return bad

# ---- the proofs of faults that were found once

FILES = {'cbm': ['cbk.c', 'cb.s'], 'm1a': ['m1b.c'], 'irq1': ['onirq.s'], 'irq2': ['onirq.s'], 'irq3': ['irq3.s'], 'key': ['key.s'], 'entry': ['entry2.c'],
         'lib1': ['lib1.s'], 'pair': ['pairb.c'], 'table': ['table.s']}
ARGS = {'bank': ['--one-bank'], 'arr': ['--one-bank'], 'neg': ['--one-bank'], 'ptr': ['--one-bank'], 'stride': ['--one-bank'],
        'irq1': ['--irq-random', '400'], 'irq2': ['--irq-random', '100'], 'irq3': ['--irq', '20011']}
SEEDS = [20101168]                      # random programs that showed a fault
EXIT = {'fp1': 43, 'st1': 1, 'reg': 255}          # (reg: sim816 fills the memory with $FF)
PRINTS = {'cbm': b'434\n', 'l32': b'24\n', 'irq1': b'', 'irq2': b'', 'irq3': b'78\n', 'asmtab': b'78 3002\n', 'names': b'7 7 0\n3 9 300 18 7 0\n200 77 22317\n', 'sj6': b'-697430002\n'}      # (the others: what the code for the 65C02 prints)
WATCH = {'post': ('x', 'r1 w1'), 'vol2': ('v', 'r2'), 'wide': ('a', 'r2'), 'mul': ('x', 'r2'), 'reg': (0xD000, 'r2'), 'io': (0xB001, 'w1')}  # the accesses to a volatile variable

def fault_one(name, label, opts, want):
    """label 65C02: the old code generator, which tells what is right"""
    src = os.path.join(HERE, 'faults')
    w = os.path.join(WORK, 'faults')
    out = os.path.join(w, '%s.%s' % (name, label))
    target, sim, byte = ('sim65c02', 'sim65', True) if label == '65C02' else (TARGET, SIM, TARGET != 'sim816')
    files = [f.replace('onirq.s', 'onirq8.s') if byte else f for f in FILES.get(name, [])]
    if label != '65C02': opts = MORE + opts
    r, o, e = run([tool('cl65'), '-t', target, *opts, '-Ln', out + '.lbl', '-o', out, *[os.path.join(src, f) for f in [name + '.c'] + files]], w)
    if r: return 'does not compile: ' + first(e)
    args = [x for x in ARGS.get(name, []) if not byte or x != '--one-bank'] if label != '65C02' else []
    if name in WATCH and label != '65C02':
        x = WATCH[name][0]
        if isinstance(x, str): x = int(re.search(r'al (\w+) \._%s\n' % x, text(open(out + '.lbl', 'rb').read()).decode())[1], 16)
        args += ['--watch', '%d,%d' % (x, int(WATCH[name][1][1]) if byte else 1)]
    r, o, e = run([tool(sim), '-x', '900000000', *args, out], w)
    if want is None: return text(o)
    if r != EXIT.get(name, 0) and not (byte and name == 'reg') or text(o) != want: return 'exit code %d, %s %s' % (r, text(o)[:60], first(e))
    if name in WATCH:
        seen = ' '.join(l.split()[0] + l.split()[2] for l in text(e).decode().split('\n') if l)
        if byte: seen = seen.replace('r1 r1', 'r2')
        # (the first ones are those of the start-up code)
        if not seen.endswith(WATCH[name][1]) or seen.count('r') != WATCH[name][1].count('r'): return 'accesses: ' + seen
    return ''

def faults(a):
    clean('faults')
    names = sorted({f[:-2] for f in os.listdir(os.path.join(HERE, 'faults')) if f.endswith('.c')} - {f[:-2] for x in FILES.values() for f in x if f.endswith('.c')} - (set() if TARGET == 'sim816' else {'irq3'}))        # (its assembly code is for the 65816)
    options = [x for x in OPTIONS if x[0] != 'none'] + [('small1', ['--small', '--no-whole-program']), ('fast1', ['--fast', '--no-whole-program']),
                                                       ('zp0', ['-O', '--zp-frame', '0'])]
    bad = 0
    with ThreadPoolExecutor(a.jobs) as ex:
        want = {n: ex.submit(fault_one, n, '65C02', ['-O'], None) for n in names if n not in PRINTS}
        want = {n: want[n].result() if n in want else PRINTS[n] for n in names}
        jobs = [(n, l, ex.submit(fault_one, n, l, o, want[n])) for n in names for l, o in options]
        for n, l, j in jobs:
            r = j.result()
            if r: print('  faults/%s, %s: %s' % (n, l, r)); bad += 1
    for seed in SEEDS: bad += run_fuzz(seed, 1, 0, a) != 0
    print('faults: %d programs, %d wrong' % (len(names) + len(SEEDS), bad))
    return bad

def run_fuzz(seed, n, some, a):
    r, o, e = run([sys.executable, os.path.join(HERE, 'fuzz.py'), '--seed', str(seed), '--n', str(n), '--jobs', str(a.jobs), '--some', str(some), '--mode', a.cpu + ('' if a.cpu == '65816' else '+')], WORK, timeout=3600)
    if n > 1 or r: print('fuzz: from seed %d: %s' % (seed, (o + e).decode(errors='replace').strip()), flush=True)
    return r

def fuzz(a):
    return sum(run_fuzz(seed, 100, 3, a) != 0 for seed in (1, 10000000, 20000000, 30000000))

ALL = [golden, driver, irq, faults, suite, fuzz]

def main():
    os.environ['HOSTCC'] = HOSTCC
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('what', nargs='*'); p.add_argument('--jobs', type=int, default=os.cpu_count() or 2); p.add_argument('--update', action='store_true')
    p.add_argument('--cpu', default='65816', choices=['65816', '65C02', '6502'])
    a = p.parse_args()
    if a.cpu != '65816':
        global TARGET, SIM, MORE
        TARGET, SIM, MORE = 'sim' + a.cpu.lower(), 'sim65', ['--turbo']
        a.what = a.what or ['faults', 'suite', 'fuzz']
    names = {f.__name__: f for f in ALL}
    for n in a.what:
        if n not in names: p.error('no test %s' % n)
    os.makedirs(WORK, exist_ok=True)
    bad = [f.__name__ for f in ALL if (not a.what or f.__name__ in a.what) and f(a)]
    print('test816: ' + ('NOT RIGHT: ' + ', '.join(bad) if bad else 'all right'))
    sys.exit(1 if bad else 0)

if __name__ == '__main__': main()
