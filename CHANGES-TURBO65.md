# Turbo65: differences from cc65

Turbo65 0.1 preview is based on the master branch of cc65 of 18 December 2026 (commit 568b49d47), which is newer than V2.19.
Turbo65 was made with the help of AI.

## New

- **A code generator for the 65816** (`src/cc65/n816*.c`). `cc65 --cpu 65816` made code for the 65C02 before; now it makes 16-bit code for the native mode. For the old behaviour use `--cpu 65C02`.
- **cl65 compiles a whole program at once** for the 65816. New options: `--small`, `--fast` (for all CPUs), `--zp-frame`, `--no-whole-program`, `--target-lib`.
- **sim816**, a simulator for the 65816, and the target `sim816`.
- **n816.lib**, the runtime of the 16-bit code.
- cc65: `--program-info`, `--program-info-out`, `--zp-frame`, `--no-warnings`. ld65: `--program-info-out`, `--program-info-lib`, `--zp-overflow-out`. ca65: `.fopt comment, "program-info: ..."`. cl65 uses these.
- `-V` prints the version of Turbo65 and the version of cc65 it is based on.
- `make test816`.

## Errors of cc65 that are repaired

They give wrong results without a message, mostly for all CPUs. The master branch of cc65 had them too.

- The value of `a op= b`, `++a` and of an assigned bit-field, for example of `(a <<= 5) ? 1 : 2` with a `char`.
- Signed division by a power of two for negative numbers, conversions between `signed char` and `unsigned char`, constant expressions with more bits than the type has.
- Bit-fields in comparisons, shifts, casts and `?:`; structs and arrays as results of `?:`.
- Reads of volatile objects and hardware registers that disappeared, or moved behind another access.
- `a[i] = a[2] << 8` with `i == 2`: a read moved behind a write that changes the same memory.
- Variables without a value went into the segment of a later `#pragma bss-name`.
- The optimizer for the 6502 and the 65C02 lost flags and registers that were still needed: `OptStackOps`, `OptCmp1/3/7/8/9`, `OptTest1`, `OptTransfers1/3/4`, `OptPrecalc`, `OptShift2`, `OptStore5`, `OptLongAssign`, `OptLongCopy`, and the steps for boolean values and branches.
- `set_irq()` didn't save the runtime's variables if a module of the program has something in the zero page.

These are the issues 3035, 3040, 3074, 3077, 3080, 3081, 3082, 3083, 3086 and 3088 of cc65, and errors that random programs found. The repairs are separate from the new code generator, so they can be offered to cc65.

## Code for the 6502 and the 65C02

It is almost the same as that of cc65, apart from the repairs. In our benchmark, size and speed differ by about 1 % from the master branch of cc65.
