/*****************************************************************************/
/*                                                                           */
/*                                  system.c                                 */
/*                                                                           */
/*              The calls of a program to the system it runs on              */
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



#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <sys/types.h>
#include <sys/stat.h>
#if defined(_WIN32)
#  define O_INITIAL O_BINARY
#else
#  define O_INITIAL 0
#endif
#if defined(_MSC_VER)
/* Microsoft compiler */
#  include <io.h>
#else
/* Anyone else */
#  include <unistd.h>
#endif
#ifndef S_IREAD
#  define S_IREAD  S_IRUSR
#endif
#ifndef S_IWRITE
#  define S_IWRITE S_IWUSR
#endif

/* common */
#include "abend.h"
#include "cmdline.h"
#include "xmalloc.h"

/* sim816 */
#include "cpu65816.h"
#include "system.h"



/*****************************************************************************/
/*                                    Data                                   */
/*****************************************************************************/



/* The place of the C stack pointer */
static unsigned char SPAddr;

/* The first argument for the program */
static unsigned FirstArg;

/* The registers */
static CPU816Regs Regs;



/*****************************************************************************/
/*                                    Code                                   */
/*****************************************************************************/



static unsigned GetWord (unsigned Addr)
/* Read a word in bank 0 */
{
    return Mem[Addr & 0xFFFF] | (Mem[(Addr + 1) & 0xFFFF] << 8);
}



static void PutWord (unsigned Addr, unsigned Val)
/* Write a word in bank 0 */
{
    Mem[Addr & 0xFFFF]       = (uint8_t) Val;
    Mem[(Addr + 1) & 0xFFFF] = (uint8_t) (Val >> 8);
}



static unsigned Pop (void)
/* Get a parameter from the C stack */
{
    unsigned SP = GetWord (SPAddr);
    PutWord (SPAddr, SP + 2);
    return GetWord (SP);
}



static int Handle (unsigned FD)
/* cc65 has 16 bits for a file handle, -1 must stay -1 */
{
    return FD == 0xFFFF ? -1 : (int) FD;
}



static char* GetName (unsigned Addr)
/* Get a file name */
{
    static char Buf[1025];
    unsigned I = 0;
    while ((Buf[I] = (char) Mem[(Addr + I) & 0xFFFF]) != '\0') {
        if (++I >= sizeof (Buf)) {
            AbEnd ("File name too long at address $%04X", Addr);
        }
    }
    return Buf;
}



static unsigned SysSeek (unsigned How)
/* int lseek (int fd, long offset, int whence) */
{
    static const int Whence[3] = { SEEK_CUR, SEEK_END, SEEK_SET };
    unsigned Low  = Pop ();
    unsigned High = Pop ();
    unsigned FD   = Pop ();
    if (How > 2 || FD == 0xFFFF) {
        return 0xFFFF;
    }
    return (unsigned) lseek (Handle (FD), (off_t) (int32_t) (Low | ((uint32_t) High << 16)), Whence[How]);
}



static unsigned SysOpen (unsigned ArgSize)
/* int open (const char* name, int flags, ...) */
{
    int      OFlag;
    unsigned Mode  = ArgSize > 4 ? Pop () : 0x03;
    unsigned Flags = Pop ();
    char*    Name  = GetName (Pop ());

    switch (Flags & 0x03) {
        case 0x01:  OFlag = O_RDONLY;   break;
        case 0x02:  OFlag = O_WRONLY;   break;
        default:    OFlag = O_RDWR;     break;
    }
    OFlag |= O_INITIAL;
    if (Flags & 0x10) {
        OFlag |= O_CREAT;
    }
    if (Flags & 0x20) {
        OFlag |= O_TRUNC;
    }
    if (Flags & 0x40) {
        OFlag |= O_APPEND;
    }
    if (Flags & 0x80) {
        OFlag |= O_EXCL;
    }
    return (unsigned) open (Name, OFlag, ((Mode & 0x01) ? S_IREAD : 0) | ((Mode & 0x02) ? S_IWRITE : 0));
}



static unsigned SysRead (unsigned Count)
/* int read (int fd, void* buf, unsigned count) */
{
    unsigned Buf  = Pop ();
    unsigned FD   = Pop ();
    unsigned char* Data = xmalloc (Count + 1);
    int I;
    int Res = FD == 0xFFFF ? -1 : (int) read (Handle (FD), Data, Count);
    for (I = 0; I < Res; ++I) {
        Mem[(Buf + I) & 0xFFFF] = Data[I];
    }
    xfree (Data);
    return (unsigned) Res;
}



static unsigned SysWrite (unsigned Count)
/* int write (int fd, const void* buf, unsigned count) */
{
    unsigned Buf  = Pop ();
    unsigned FD   = Pop ();
    unsigned char* Data = xmalloc (Count + 1);
    unsigned I;
    int Res;
    for (I = 0; I < Count; ++I) {
        Data[I] = Mem[(Buf + I) & 0xFFFF];
    }
    Res = FD == 0xFFFF ? -1 : (int) write (Handle (FD), Data, Count);
    xfree (Data);
    return (unsigned) Res;
}



static unsigned SysArgs (unsigned ArgV)
/* Copy the arguments below the C stack, set argv, return argc */
{
    unsigned Count = ArgCount - FirstArg;
    unsigned Table = GetWord (SPAddr) - (Count + 1) * 2;
    unsigned Addr  = Table;
    unsigned I, J;
    for (I = 0; I < Count; ++I) {
        const char* Arg = ArgVec[FirstArg + I];
        unsigned Len = (unsigned) strlen (Arg) + 1;
        Addr -= Len;
        for (J = 0; J < Len; ++J) {
            Mem[(Addr + J) & 0xFFFF] = (uint8_t) Arg[J];
        }
        PutWord (Table + 2 * I, Addr);
    }
    PutWord (Table + 2 * Count, 0);
    PutWord (ArgV, Table);
    PutWord (SPAddr, Addr);
    return Count;
}



void SystemInit (unsigned aFirstArg, unsigned char aSPAddr)
/* Tell where the arguments for the program begin on the command line, and at
** which address the program has its C stack pointer.
*/
{
    FirstArg = aFirstArg;
    SPAddr   = aSPAddr;
}



void SystemCall (void)
/* Do what the program has called, and return to it. The PC is at one of the
** addresses above, but not at SYSTEM_EXIT.
*/
{
    unsigned AX, Res, Low;

    CPU816GetRegs (&Regs);
    if (!Regs.E && (Regs.P & 0x30) != 0x30) {
        AbEnd ("A call of the system ($%04X) with 16-bit registers", Regs.PC);
    }
    AX = (Regs.A & 0xFF) | ((Regs.X & 0xFF) << 8);

    switch (Regs.PC) {
        case 0xFFF1:    Res = SysSeek (AX);                             break;
        case 0xFFF2:    Res = (unsigned) remove (GetName (AX));         break;
        case 0xFFF3:    Res = AX != 0 ? 0xFFFF : 0;                     break;  /* __osmaperrno */
        case 0xFFF4:    Res = SysOpen (Regs.Y & 0xFF);                  break;
        case 0xFFF5:    Res = AX == 0xFFFF ? AX : (unsigned) close (Handle (AX)); break;
        case 0xFFF6:    Res = SysRead (AX);                             break;
        case 0xFFF7:    Res = SysWrite (AX);                            break;
        case 0xFFF8:    Res = SysArgs (AX);                             break;
        default:
            AbEnd ("The program has jumped to $%04X", Regs.PC);
    }

    /* The result, and an RTS */
    Regs.A = (uint16_t) ((Regs.A & 0xFF00) | (Res & 0xFF));
    Regs.X = (uint16_t) ((Res >> 8) & 0xFF);
    Regs.SP = Regs.E ? 0x100 | ((Regs.SP + 1) & 0xFF) : Regs.SP + 1;
    Low = Mem[Regs.SP];
    Regs.SP = Regs.E ? 0x100 | ((Regs.SP + 1) & 0xFF) : Regs.SP + 1;
    Regs.PC = (uint16_t) ((Low | (Mem[Regs.SP] << 8)) + 1);
    CPU816SetRegs (&Regs);
}
