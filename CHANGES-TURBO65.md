# Turbo65: differences from cc65

Turbo65 0.1 preview is based on the master branch of cc65 of 18 December 2026 (commit 568b49d47), which is newer than V2.19.
Turbo65 was made with the help of AI.

## New

- **A code generator for the 65816** (`src/cc65/n816*.c`). `cc65 --cpu 65816` made code for the 65C02 before; now it makes 16-bit code for the native mode. For the old behaviour use `--cpu 65C02`.
- **A code generator for the 65C02 and the 6502** (`src/cc65/n8sel.c` and the parts of the 65816 that don't depend on the CPU), switched on with `--turbo` of cc65 and cl65. Its routines are the modules `n8b*` of the target's library.
- **cl65 compiles a whole program at once** for the 65816, and for the 65C02 and the 6502 with `--turbo`. New options: `--small`, `--fast` (for all CPUs), `--zp-frame`, `--no-whole-program`, `--target-lib`.
- **sim816**, a simulator for the 65816, and the target `sim816`.
- **n816.lib**, the runtime of the 16-bit code.
- **small.lib**: shorter and slower multiplications and divisions for all CPUs. `cl65 --small` links it in front of the other libraries; with `ld65`, name it first in a group: `--start-group small.lib n816.lib sim816.lib --end-group`.
- cc65: `--program-info`, `--program-info-out`, `--zp-frame`, `--no-warnings`. ld65: `--program-info-out`, `--program-info-lib`, `--zp-overflow-out`. ca65: `.fopt comment, "program-info: ..."`. cl65 uses these.
- `-V` prints the version of Turbo65 and the version of cc65 it is based on.
- `make test816`.

## Multiplication, division and numbers as text

The routines for all CPUs are new: they need fewer steps for small numbers, and whole bytes are skipped. Average cycles for random numbers, with the call:

| | 6502 before | now | 65816 before | now |
|---|---:|---:|---:|---:|
| 16 * 16 bits | 632 | 505 | 377 | 283 |
| 16 / 16 bits | 716 | 384 | 264 | 140 |
| 16 bits / a number below 256 | 527 | 398 | 464 | 286 |
| 32 bits / a number below 256 | 2783 | 908 | 926 | 666 |
| 32 / 32 bits, both below 65536 | 2402 | 754 | 438 | 199 |
| `ltoa`, 10 digits | 11145 | 5303 | | |

A program with them gets some 10 to 240 bytes longer, not with `--small`. The compiler for the 65816 calculates `a / b` and `a % b` of the same numbers once, uses short routines for numbers below 256, and multiplies instead of dividing a small number by a constant.

The entries of the library are the same as before, and they use no other bytes of the zero page, with two exceptions: `itoa` also uses `ptr1` and `ptr4`, `ltoa` also `ptr4`. New modules, for those who link their own selection: `udiv16by8`, `udiv32by8`, `mulhigh` (runtime), `n8mul8`, `n8div8`, `n8ldivide`, `n8sdivide` (n816.lib).

## Errors of cc65 that are repaired

They give wrong results without a message, mostly for all CPUs. The master branch of cc65 had them too.

- The value of `a op= b`, `++a` and of an assigned bit-field, for example of `(a <<= 5) ? 1 : 2` with a `char`.
- Signed division by a power of two for negative numbers, conversions between `signed char` and `unsigned char`, constant expressions with more bits than the type has.
- Bit-fields in comparisons, shifts, casts and `?:`; structs and arrays as results of `?:`.
- `f ().n`, a member of a struct that a function returns in the registers: the members behind it were part of its value, and a bit-field was not taken out.
- Reads of volatile objects and hardware registers that disappeared, or moved behind another access.
- `a[i] = a[2] << 8` with `i == 2`: a read moved behind a write that changes the same memory.
- Variables without a value went into the segment of a later `#pragma bss-name`.
- The optimizer for the 6502 and the 65C02 lost flags and registers that were still needed: `OptStackOps`, `OptCmp1/3/7/8/9`, `OptTest1`, `OptTransfers1/3/4`, `OptPrecalc`, `OptShift2`, `OptStore5`, `OptLongAssign`, `OptLongCopy`, and the steps for boolean values and branches.
- ld65: a library in a group that nothing is taken from made the linker stop, or lose the next library.
- `cc65_udiv32by16r16()` lost a bit of the remainder for divisors above 32767.
- `set_irq()` didn't save the runtime's variables if a module of the program has something in the zero page.

These are the issues 3035, 3040, 3074, 3077, 3080, 3081, 3082, 3083, 3086 and 3088 of cc65, and errors that random programs found. The repairs are separate from the new code generator, so they can be offered to cc65.

## Code for the 6502 and the 65C02

Without `--turbo` it is almost the same as that of cc65, apart from the repairs. In our benchmark, size and speed differ by about 1 % from the master branch of cc65.
