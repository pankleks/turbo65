# The benchmark behind the table in the README

The scripts and programs will follow as a separate repository. Until then this page says what was measured.

**Programs.** 26 small programs in C89, the same source for every compiler, without undefined behaviour for an `int` of 16 bits.
Well known ones: `aes`, `crc`, `dhry` (the statements of Dhrystone 2.1), `fannkuch`, `mandel` (fixed point), `matmul`, `pi`, `queens`, `recurse` (fib, tak, Ackermann), `sha256`, `sieve`, `sort`.
As in games: `actors`, `aiscan`, `collide`, `life`, `sprites`, `text`, `trig`, `vm` (an interpreter for byte code).
Others: `expr`, `libstr`, `lz`, `math32`, `strings`, `tree`.
`mandel`, `math32`, `pi` and `libstr` mostly measure the library.

**Measuring.** A simulator does each cycle of the CPU. It was checked with the [SingleStepTests](https://github.com/SingleStepTests).
64 KB of RAM without wait states, no multiplication unit, the whole zero page for the compiler. Start-up isn't counted.
The random numbers of a program begin with a value from outside, so a compiler can't compute the result in advance.
A result is right if it is the one of gcc on a PC. Programs with a wrong result count as wrong and have no time.

**Compilers and options**, one set of options for all programs:

| Compiler | Version | Speed | Size |
|---|---|---|---|
| Turbo65 | preview, 27 December 2026 | `--fast --zp-frame 200` | `--small --zp-frame 200` |
| cc65 | V2.19 | `-Oirs --codesize 300 -Cl` | `-Os` |
| LLVM-MOS | SDK v23.5.0 (clang 24.0.0git 5421e27) | `-O3`, `mosw65816` | `-Oz` |
| vbcc | 65816 r2 | `-O2` | `-O3 -size` |
| tcc816 | of pvsneslib 4.8.0, with 816-opt and constify | (one setting) | (one setting) |

For every other compiler several documented sets were tried, and the one with the most right results and then the best mean is in the table.
`-Cl` (static local variables) was left out for the programs with recursive functions.
In the README, speed is relative to the first cc65 column and size to the second one.

**To know.**

- Turbo65 compiles the program as a whole, in three passes. LLVM-MOS optimizes at link time, which is its default. The others compile each file on its own; each program is one file.
- The start-up file is in assembler. For Turbo65 it says `; program-info: plain` (see [65816.md](65816.md)). Without that line the compiler must expect the worst of it, and with `-O` the programs are about 18 % larger and slower: 15 % on the 65816, 25 to 28 % on the 6502 and 65C02 with `--turbo`.
- cc65 V2.19 and LLVM-MOS make 8-bit code. Only Turbo65, vbcc and tcc816 use the 16-bit registers.
- The size is that of the program's own code and constants. *Size with library* is the whole image, with the library and the start-up code. The image of tcc816 is a SNES cartridge and can't be compared.
- Turbo65 has 200 bytes of zero page for variables here. With the default of 80 bytes the results are the same for these programs.
- In tcc816 `long` has 16 bits, so its programs use `long long`. Three programs don't compile with it. Two have a wrong result with vbcc.
- Calypsi and the tools of WDC were not measured. We know nothing about their code.
- No measurement was made on a real W65C816S.

## 6502 and 65C02

The same programs, and the same settings of cc65 to compare with. The numbers are from the simulator. Eight of the programs, compiled with `--turbo` for the 65C02, were also timed on a real W65C02S: the cycles are the same within 0.7 %.

| Compiler | Version | Settings in the README |
|---|---|---|
| Turbo65 | preview, 27 December 2026 | `--turbo` with `--small`, `-O`, `--fast`; 80 bytes of zero page for variables |
| Oscar64 | commit 9408778 | `-O3 -xz -OM` (fastest), `-Os` |
| LLVM-MOS | as above | `-O3`, `-Oz` |
| vbcc | as above, target 6502 | `-O3 -speed -force-statics` |

- With `-O3 -xz -OM`, five programs give a wrong result with Oscar64 or don't come to an end: `actors`, `fannkuch`, `sort`, `sprites`, `tree`. Its means are those of the other 21, the means of Turbo65 are those of all 26. For the same 21 programs Turbo65 `-O` needs 0.32 of the time of cc65, Oscar64 0.29.
- With 200 bytes of zero page for variables the results are the same as with 80.
