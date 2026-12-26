/*****************************************************************************/
/*                                                                           */
/*                                  access.c                                 */
/*                                                                           */
/*               The accesses of the simulated CPU to its data               */
/*                                                                           */
/*                                                                           */
/*                                                                           */
/* (C) 2026, Krzysztof Heim                                                  */
/*                                                                           */
/* This software is provided 'as-is', without any expressed or implied       */
/* warranty.  In no event will the authors be held liable for any damages    */
/* arising from the use of this software.                                    */
/*                                                                           */
/* Permission is granted to anyone to use this software for any purpose,     */
/* including commercial applications, and to alter it and redistribute it    */
/* freely, subject to the following restrictions:                            */
/*                                                                           */
/* 1. The origin of this software must not be misrepresented; you must not   */
/*    claim that you wrote the original software. If you use this software   */
/*    in a product, an acknowledgment in the product documentation would be  */
/*    appreciated but is not required.                                       */
/* 2. Altered source versions must be plainly marked as such, and must not   */
/*    be misrepresented as being the original software.                      */
/* 3. This notice may not be removed or altered from any source              */
/*    distribution.                                                          */
/*                                                                           */
/*****************************************************************************/


/* sim816 */
#include "access.h"
#include "cpu65816.h"

#include <stdio.h>
#include <string.h>



/* The bytes that Watch() was called for */
static unsigned char Watched[0x10000];

/* The file for the accesses, stderr if there is none, and their count there */
static FILE* OutFile = 0;
static unsigned OutCount = 0;



void Watch (unsigned Addr, unsigned Count)
/* Print all accesses to these bytes from now on */
{
    while (Count-- > 0) {
        Watched[Addr++ & 0xFFFF] = 1;
    }
}



int WatchOut (const char* Name)
/* Write the accesses to this file, but not more than 200000 of them. Return
** false if it can't be created.
*/
{
    OutFile = fopen (Name, "w");
    return OutFile != 0;
}



static void Note (char Kind, unsigned Addr, unsigned Size)
/* Print an access to the watched bytes */
{
    if (Addr < 0x10000 && (Watched[Addr] || (Size == 2 && Watched[(Addr + 1) & 0xFFFF]))) {
        if (OutFile == 0) {
            fprintf (stderr, "%c %04X %u\n", Kind, Addr, Size);
        } else if (OutCount < 200000) {
            fprintf (OutFile, "%c %04X %u\n", Kind, Addr, Size);
            ++OutCount;
        }
    }
}



static unsigned Word (unsigned Addr)
{
    return Mem[Addr & 0xFFFF] | Mem[(Addr + 1) & 0xFFFF] << 8;
}



int CheckAccess (int OneBank)
/* Look at the data that the next instruction reads and writes. Return false if
** OneBank is set, and an instruction in the native mode reaches data outside of
** bank 0. (Instructions with long addresses are for that, and may do it.)
*/
{
    static const uint8_t index_ops[] = { 0x84,0x94,0x8C, 0x86,0x96,0x8E, 0xA4,0xB4,0xAC,0xBC, 0xA6,0xB6,0xAE,0xBE, 0xC4,0xCC, 0xE4,0xEC };
    CPU816Regs R;
    unsigned pc = CPU816PC ();
    CPU816GetRegs (&R);
    unsigned o = Mem[pc], b = Mem[(pc + 1) & 0xFFFF], w = b | Mem[(pc + 2) & 0xFFFF] << 8, lo = o & 0x1F, ea = 0;
    int m = R.E || (R.P & 0x20) ? 1 : 2, x = R.E || (R.P & 0x10) ? 1 : 2, r = 1, wr = 0, size = m, large = 0;
    unsigned d = (R.D + b) & 0xFFFF, data = (unsigned)R.DB << 16;
    if ((o & 3) == 1 || (o & 0xF) == 3 || (o & 0xF) == 7 || (o & 0xF) == 0xF || lo == 0x12) {       /* ORA AND EOR ADC STA LDA CMP SBC */
        if (o >> 5 == 4) { wr = 1; r = 0; }
        switch (lo) {
        case 0x01: ea = data | Word ((d + R.X) & 0xFFFF); break;
        case 0x03: ea = (R.SP + b) & 0xFFFF; break;
        case 0x05: ea = d; break;
        case 0x07: case 0x17: ea = Word (d) | (unsigned)Mem[(d + 2) & 0xFFFF] << 16; ea += lo == 0x17 ? R.Y : 0; large = 1; break;
        case 0x0D: ea = data | w; break;
        case 0x0F: case 0x1F: ea = (w | (unsigned)Mem[(pc + 3) & 0xFFFF] << 16) + (lo == 0x1F ? R.X : 0); large = 1; break;
        case 0x11: ea = (data | Word (d)) + R.Y; break;
        case 0x12: ea = data | Word (d); break;
        case 0x13: ea = (data | Word ((R.SP + b) & 0xFFFF)) + R.Y; break;
        case 0x15: ea = (d + R.X) & 0xFFFF; break;
        case 0x19: ea = (data | w) + R.Y; break;
        case 0x1D: ea = (data | w) + R.X; break;
        default: return 1;
        }
    } else {
        int index = memchr(index_ops, (int)o, sizeof index_ops) != 0;
        if (index) { size = x; wr = o < 0xA0; r = !wr; }
        else if ((lo == 6 || lo == 0xE || lo == 0x16 || lo == 0x1E) && o >> 5 != 4 && o >> 5 != 5) wr = 1;      /* ASL ROL LSR ROR DEC INC */
        else if (o == 0x04 || o == 0x0C || o == 0x14 || o == 0x1C) wr = 1;                                       /* TSB TRB */
        else if (o == 0x64 || o == 0x74 || o == 0x9C || o == 0x9E) { wr = 1; r = 0; }                             /* STZ */
        else if (o != 0x24 && o != 0x2C && o != 0x34 && o != 0x3C) return 1;                                      /* BIT */
        switch (o == 0x14 || o == 0x1C ? o - 0x10 : o == 0x9C ? 0x0C : lo) {
        case 4: case 6: ea = d; break;
        case 0xC: case 0xE: ea = data | w; break;
        case 0x14: case 0x16: ea = (d + (o == 0x96 || o == 0xB6 ? R.Y : R.X)) & 0xFFFF; break;
        default: ea = (data | w) + (o == 0xBE ? R.Y : R.X); break;
        }
    }
    if (r) {
        Note ('r', ea, size);
    }
    if (wr) {
        Note ('w', ea, size);
    }
    return !(OneBank && !R.E && !large && ea > 0xFFFF);
}
