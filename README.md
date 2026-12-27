# Turbo65

**A C compiler for the 6502, the 65C02 and the 65816 that makes small and fast code. Size matters. Speed too.**

Turbo65 is based on [cc65](https://github.com/cc65/cc65). Many thanks to its authors: the C front end, the assembler, the linker, the libraries and decades of work are theirs. Turbo65 adds two new code generators, made with the help of AI: one for the 6502 and 65C02, and one that uses the 16-bit registers of the W65C816S.

> **This is a preview.** Most of its tests ran in simulators and an emulator. On real hardware only small test programs for the W65C02S have run so far, **nothing yet on a real W65C816S, 6502 or C64**.
>
> For the 65816 the new code generator is always used. For the 6502 and 65C02 switch it on with **`--turbo`**; without that option they get almost the same code as from cc65.

## Results

26 small C programs, geometric mean, compared with cc65 V2.19. *Speed* is compared with its fastest settings, *size* with its smallest ones. *Size* is the program's own code and constants; *with library* adds the library and the start-up code. A compiler with wrong results is measured with its right programs only.

Please read these numbers with care:

- We wrote both the compiler and the benchmark.
- Turbo65 compiled each program as a whole, in three passes. It was allowed 200 bytes of zero page for variables (`--zp-frame 200`); with the default of 80 the results are the same.
- Versions, options, programs and method are in [`doc/benchmark.md`](doc/benchmark.md).

### 6502 and 65C02

| 6502 | Speed | Size | Size with library | Right results |
|---|--:|--:|--:|--:|
| **Turbo65 `--turbo --small`** | 2.9x | -23 % | **-38 %** | 26 of 26 |
| **Turbo65 `--turbo -O`** | 3.2x | -23 % | -36 % | 26 of 26 |
| **Turbo65 `--turbo --fast`** | 3.2x | -14 % | -30 % | 26 of 26 |
| Oscar64 `-O3 -xz -OM` | **3.5x** | -19 % | -32 % | 21 of 26 |
| Oscar64 `-Os` | 3.2x | **-32 %** | -40 % | 20 of 26 |
| LLVM-MOS `-O3` | 2.5x | +66 % | +26 % | 26 of 26 |
| LLVM-MOS `-Oz` | 2.3x | -5 % | -25 % | 26 of 26 |
| vbcc `-O3 -speed -force-statics` | 2.1x | +151 % | +88 % | 26 of 26 |
| cc65 V2.19 | 1.0x | 0 | 0 | 26 of 26 |

- **Oscar64 is faster.** In the 21 programs that it gets right with `-O3 -xz -OM`, Turbo65 `-O` needs 1.12 times as many cycles; the code is about as large. It is most clearly ahead in recursive functions and in `dhry`.
- On the 65C02 Turbo65 is about 2 % faster than on the 6502 and the code is 1 % smaller.
- With no zero page at all for variables (`--zp-frame 0`), as on a C64 or an Apple II, Turbo65 `-O` reaches 2.6x and -15 %.

### 65816

| 65816 | Speed | Size | Size with library | Right results |
|---|--:|--:|--:|--:|
| **Turbo65 `--small`** | 3.6x | **-45 %** | **-44 %** | 26 of 26 |
| **Turbo65 `-O`** | 4.1x | -42 % | -39 % | 26 of 26 |
| **Turbo65 `--fast`** | **4.5x** | -17 % | -20 % | 26 of 26 |
| LLVM-MOS `-O3` | 2.6x | +63 % | +23 % | 26 of 26 |
| LLVM-MOS `-Oz` | 2.3x | -7 % | -26 % | 26 of 26 |
| vbcc `-O2` | 1.9x | -12 % | -24 % | 24 of 26 |
| vbcc `-O3 -size` | 1.9x | -15 % | -25 % | 24 of 26 |
| tcc816 | 1.4x | +43 % | not comparable | 23 of 26 |
| cc65 V2.19 | 1.0x | 0 | 0 | 26 of 26 |

- LLVM-MOS makes 8-bit code for the 65816. It is not a 16-bit compiler for this CPU.
- **Calypsi and the WDC compiler were not measured.** Turbo65 is the fastest of the compilers we measured, no more than that.
- LLVM-MOS is still faster in some programs, most clearly in `aes`.

## Try it

**[Download it](https://github.com/pankleks/turbo65/releases)** for Windows, macOS or Linux and unpack it. The programs are in `turbo65/bin` and find their libraries by themselves; if `CC65_HOME` is set for another cc65, unset it. Or build it, with `make` and gcc or clang:

```sh
git clone https://github.com/pankleks/turbo65
cd turbo65 && make
export CC65_HOME=$PWD
```

A first program:

```sh
cat > hello.c <<'END'
#include <stdio.h>
int main (void) { printf ("Hello\n"); return 0; }
END
bin/cl65 -t sim6502 --turbo -O -o hello hello.c     # 6502
bin/sim65 -c hello
bin/cl65 -t sim816 -O -o hello hello.c              # 65816
bin/sim816 -c hello
```

`sim65` and `sim816` are small simulators that run the program, print its output and count the cycles.

For a real computer give its target, for example `bin/cl65 -t c64 --turbo -O -o hello.prg hello.c`. For your own 65816 machine begin with `-t none --cpu 65816`.

Give all C files in one command: `cl65 ... -O main.c game.c sound.s`. Turbo65 then sees the whole program, which is where much of the speed comes from. Assembler files are compiled in the same command. Separate compilation with `-c` works too, but the code is slower and larger.

| Option | Meaning |
|---|---|
| `-O` | the balance of size and speed |
| `--small` | smallest code |
| `--fast` | fastest code: also unrolls loops, takes more memory |
| `--turbo` | 6502, 65C02: the new code generator |
| `--zp-frame n` | bytes of zero page for variables, 80 by default; fewer if the target has no room |
| `#pragma codesize (push, 300)` | fast code for a few functions only |

The last one is often the best choice: build the program with `--small` and mark the few functions where the time goes. A game of ours became 8 % smaller that way at the same speed.

## An example for the 65816

```c
unsigned sum(const unsigned char *p, unsigned n)
{
    unsigned s = 0;
    while (n--) s += *p++;
    return s;
}
```

The loop, compiled with `-O` as part of a whole program:

```asm
L0002:  lda     $00,x           ; *p
        and     #$00FF
        clc
        adc     sreg            ; s +=
        sta     sreg
        inx                     ; p++
L0004:  dey                     ; n--
        bne     L0002
```

The pointer is in X, the counter in Y. cc65 keeps all three variables on its software stack and calls routines to change them.

## What works and what does not

- C as in cc65: `int` has 16 bits, `long` 32 bits, no `float`.
- For hardware code: a C function that gets into an interrupt vector by way of a table or of a function of your own is not recognised as an interrupt handler, and `op=` and `++` of a volatile bit-field read it twice.
- We work on Linux. The packages for Windows and macOS are built and tested on GitHub: small programs run in the simulators, and about 400 test files, each compiled for all three CPUs, give exactly the same code on all three systems. Nobody has used them for real work yet.

**6502 and 65C02 with `--turbo`**

- Functions are called as in cc65, so its libraries, the ready targets and your assembler files can be linked unchanged.
- Say in your own assembler files what they do: with the line `; program-info: plain` at the top a file calls only the C functions that it names, and not in an interrupt. Without it the compiler must expect the worst. A start-up file of your own that calls `_main` and has no such line makes the program 25 to 28 % slower.
- On real hardware only small test programs have run, and only on a W65C02S (see [How it is tested](#how-it-is-tested)). No program made with `--turbo` has run on a real 6502, C64 or other ready target yet. For the C64, C128 and others we checked only that programs can be linked.

**65816**

- A few things that cc65 can do are missing, for example structs of more than 4 bytes as arguments.
- Assembler files and libraries for cc65 can be linked: their functions are called with 8-bit registers, as always. But the CPU is in its native mode, so interrupt handlers and calls of 8-bit ROM routines need changes.
- Code and data of a program are in one bank of 64 KB. There are no far pointers and no far calls.
- No ready target for the SNES, the Apple IIgs or the Foenix machines. There is the simulator (`sim816`) and the generic target `none` to start from. The libraries of the other cc65 targets are for the 6502 family in its 8-bit mode.

[`doc/65816.md`](doc/65816.md) describes calls, registers, assembler functions, interrupts and the limits. [`CHANGES-TURBO65.md`](CHANGES-TURBO65.md) lists all differences from cc65, including errors of cc65 that we repaired. The documentation of cc65 is in `doc`, its own readme is [`README-cc65.md`](README-cc65.md).

## How it is tested

With the present state of the compiler:

- cc65's own test suite on all three CPUs, with five sets of options. 12 of its programs use things that the new code generators or the simulators do not support.
- 40,000 random programs, their results compared with those of gcc: 20,000 for the 65816, 10,000 each for the 6502 and 65C02 with `--turbo`, each with three of seven sets of options. 341 of them ran too long and were skipped; no other result was different. A part of the programs also checks interrupts and `setjmp`, or that each volatile object is accessed as often as the source says.
- The tests and 800 random programs with a compiler, assembler and linker built with gcc's address and undefined-behaviour checks: no memory error and no wrong result. (The check for null pointers given to `memcpy` with a length of 0 was off.)
- The 26 programs of the benchmark on all three CPUs.

`make test816` repeats a part of it: cc65's tests, 400 random programs for each CPU and a small program for each error that was found so far.

With earlier states:

- More than 140,000 random programs. They had gaps: a later review found errors that they could not show, for example in calls right behind a comparison and in accesses to volatile objects. These errors are repaired, and the random programs contain such code now.
- Complete programs, mostly games, in an emulator or a simulator: twelve for the 65816 and thirteen for the 65C02 with `--turbo`. With the present state seventeen were compiled again, but not all played again. They are not part of this repository.
- On a real W65C02S with `--turbo`: the 26 programs of the benchmark, a test of multiplication and division, and 204 random programs, at up to 8 MHz and a part also at 1 and 4 MHz. All 1,141 runs gave gcc's result, and eight programs that were timed took as many cycles as in the simulator, within 0.7 %. These programs are small (up to 10 KB) and use no interrupts, input or output.

Tests are no proof: earlier versions had passed many of them and still had errors. If your program does something wrong, please open an issue with the smallest example you can make, the command you used and the output of `cl65 -V`.

## Plans

1. Run on a real W65C816S.
2. Make the new code generator the normal one for the 65C02 and the 6502, when larger programs have run with it on real computers, also on a 6502.
3. The benchmark as a separate repository, so that anyone can repeat it.
4. A guide for adding a target.

## Licence

zlib, like cc65; see `LICENSE`. Turbo65 is a changed version of cc65 and not the original. It is not connected with or endorsed by the cc65 project.
