/*****************************************************************************/
/*                                                                           */
/*                                   main.c                                  */
/*                                                                           */
/*            Simulator for programs of the sim816 target (65816)            */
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



#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* common */
#include "abend.h"
#include "cmdline.h"
#include "version.h"
#include "xmalloc.h"

/* sim816 */
#include "access.h"
#include "cpu65816.h"
#include "system.h"



/*****************************************************************************/
/*                                    Data                                   */
/*****************************************************************************/



/* Exit codes, besides those of the program */
#define EXIT_TIMEOUT    124             /* More cycles than -x allows */
#define EXIT_CRASH      125             /* BRK, a wrong call of the system */

/* Options */
static int                PrintCycles = 0;
static unsigned long long MaxCycles   = 0;
static unsigned long long IRQCycles   = 0;
static unsigned           IRQRandom   = 0;
static int                OneBank     = 0;
static int                Watching    = 0;
static const char*        ProfileName = 0;
static const char*        FuncName    = 0;

/* A symbol of a label file */
typedef struct Label Label;
struct Label {
    unsigned            Addr;
    char*               Name;
    unsigned long long  Cycles;
};
static Label*   Labels     = 0;
static unsigned LabelCount = 0;

/* The cycles of each address */
static unsigned long long AddrCycles[0x10000];

/* A C function that is measured */
typedef struct Func Func;
struct Func {
    const char*         Name;
    unsigned            Addr;
    unsigned            End;
    unsigned long long  Calls;
    unsigned long long  Cycles;
    unsigned long long  Start;          /* While it runs: when it was called */
    int                 Active;
    unsigned            SP;             /* and the stack pointer */
};
static Func*    Funcs     = 0;
static unsigned FuncCount = 0;
static Func*    FuncAt[0x10000];

/* The functions that run, the last one on top */
static Func**   Active      = 0;
static unsigned ActiveCount = 0;



/*****************************************************************************/
/*                                    Code                                   */
/*****************************************************************************/



static void Usage (void)
/* Print usage information */
{
    printf ("Usage: %s [options] file [arguments]\n"
            "Short options:\n"
            "  -c\t\t\tPrint amount of executed CPU cycles\n"
            "  -h\t\t\tHelp (this text)\n"
            "  -V\t\t\tPrint the version number\n"
            "  -x num\t\tExit simulator after num cycles\n"
            "\n"
            "Long options:\n"
            "  --cycles\t\tPrint amount of executed CPU cycles\n"
            "  --functions name\tPrint calls, cycles and bytes of the C functions\n"
            "  --help\t\tHelp (this text)\n"
            "  --irq num\t\tAn interrupt every num cycles\n"
            "  --irq-random num\tAn interrupt after each 1 to num instructions\n"
            "  --one-bank\t\tAn access to data outside of bank 0 is an error\n"
            "  --profile name\tPrint the cycles of the code behind each label\n"
            "  --version\t\tPrint the version number\n"
            "  --watch addr[,num]\tPrint each access to these num bytes\n"
            "  --watch-out name\tWrite the accesses to a file, up to 200000\n"
            "\n"
            "The name is that of a label file, made by ld65 -Ln name. All is printed to\n"
            "stderr. The exit code is that of the program, %d for too many cycles, %d if\n"
            "the program does something that it must not do.\n",
            ProgName, EXIT_TIMEOUT, EXIT_CRASH);
}



static void OptCycles (const char* Opt attribute ((unused)),
                       const char* Arg attribute ((unused)))
/* Set flag to print the number of cycles at the end */
{
    PrintCycles = 1;
}



static void OptFunctions (const char* Opt attribute ((unused)), const char* Arg)
/* Measure the C functions */
{
    FuncName = Arg;
}



static void OptHelp (const char* Opt attribute ((unused)),
                     const char* Arg attribute ((unused)))
/* Print usage information and exit */
{
    Usage ();
    exit (EXIT_SUCCESS);
}



static unsigned long long GetNum (const char* Opt, const char* Arg)
/* Return a number of cycles */
{
    char* End;
    unsigned long long Val = strtoull (Arg, &End, 0);
    if (Val == 0 || *End != '\0') {
        AbEnd ("Invalid argument for %s: '%s'", Opt, Arg);
    }
    return Val;
}



static void OptIRQ (const char* Opt, const char* Arg)
/* Request interrupts */
{
    IRQCycles = GetNum (Opt, Arg);
}



static void OptIRQRandom (const char* Opt, const char* Arg)
/* Request interrupts after different counts of instructions */
{
    IRQRandom = (unsigned) GetNum (Opt, Arg);
}



static void OptOneBank (const char* Opt attribute ((unused)),
                        const char* Arg attribute ((unused)))
/* An access to data outside of bank 0 is an error */
{
    OneBank = 1;
}



static void OptProfile (const char* Opt attribute ((unused)), const char* Arg)
/* Measure the code behind each label */
{
    ProfileName = Arg;
}



static void OptVersion (const char* Opt attribute ((unused)),
                        const char* Arg attribute ((unused)))
/* Print the version of the simulator */
{
    fprintf (stderr, "%s V%s\n", ProgName, GetVersionAsString ());
    exit (EXIT_SUCCESS);
}



static void OptWatch (const char* Opt, const char* Arg)
/* Print each access to an address */
{
    unsigned Addr;
    unsigned Count = 1;
    if (sscanf (Arg, "%i,%u", (int*) &Addr, &Count) < 1) {
        InvArg (Opt, Arg);
    }
    Watch (Addr, Count);
    Watching = 1;
}



static void OptWatchOut (const char* Opt attribute ((unused)), const char* Arg)
/* Write the accesses to a file */
{
    if (!WatchOut (Arg)) {
        AbEnd ("Cannot create '%s'", Arg);
    }
}



static void ReadLabels (const char* Name)
/* Read a file of ld65 -Ln */
{
    char Line[512];
    char Sym[256];
    unsigned Addr;
    FILE* F = fopen (Name, "r");
    if (F == 0) {
        AbEnd ("Cannot open '%s': %s", Name, strerror (errno));
    }
    LabelCount = 0;
    while (fgets (Line, sizeof (Line), F) != 0) {
        if (sscanf (Line, "al %x .%255s", &Addr, Sym) == 2 && Addr < 0x10000) {
            if ((LabelCount & (LabelCount - 1)) == 0) {
                Labels = xrealloc (Labels, (LabelCount ? 2 * LabelCount : 1) * sizeof (Label));
            }
            Labels[LabelCount].Addr   = Addr;
            Labels[LabelCount].Name   = xstrdup (Sym);
            Labels[LabelCount].Cycles = 0;
            ++LabelCount;
        }
    }
    fclose (F);
}



static int CompareAddr (const void* A, const void* B)
/* For qsort: the lower address first */
{
    const Label* L = A;
    const Label* R = B;
    return L->Addr != R->Addr ? (L->Addr < R->Addr ? -1 : 1) : strcmp (L->Name, R->Name);
}



static int CompareCycles (const void* A, const void* B)
/* For qsort: the more cycles first */
{
    const Label* L = A;
    const Label* R = B;
    return L->Cycles != R->Cycles ? (L->Cycles > R->Cycles ? -1 : 1) : CompareAddr (A, B);
}



static void PrintProfile (void)
/* Print the cycles of the code between each two labels */
{
    unsigned I, Addr;
    qsort (Labels, LabelCount, sizeof (Label), CompareAddr);
    for (I = 0; I < LabelCount; ++I) {
        unsigned End = I + 1 < LabelCount ? Labels[I+1].Addr : 0x10000;
        for (Addr = Labels[I].Addr; Addr < End; ++Addr) {
            Labels[I].Cycles += AddrCycles[Addr];
        }
    }
    qsort (Labels, LabelCount, sizeof (Label), CompareCycles);
    for (I = 0; I < LabelCount && I < 40 && Labels[I].Cycles > 0; ++I) {
        fprintf (stderr, "%12" PRIu64 " %s\n", (uint64_t) Labels[I].Cycles, Labels[I].Name);
    }
}



static void FindFuncs (void)
/* The names of C functions begin with an underline. A label of data is never
** called and does no harm.
*/
{
    unsigned I;
    qsort (Labels, LabelCount, sizeof (Label), CompareAddr);
    Funcs  = xmalloc ((LabelCount + 1) * sizeof (Func));
    Active = xmalloc ((LabelCount + 1) * sizeof (Func*));
    for (I = 0; I < LabelCount; ++I) {
        if (Labels[I].Name[0] == '_' && Labels[I].Name[1] != '_' && FuncAt[Labels[I].Addr] == 0) {
            Func* F = &Funcs[FuncCount++];
            if (F > Funcs) {
                F[-1].End = Labels[I].Addr;
            }
            memset (F, 0, sizeof (*F));
            F->Name = Labels[I].Name + 1;
            F->Addr = Labels[I].Addr;
            F->End  = 0x10000;
            FuncAt[F->Addr] = F;
        }
    }
}



static unsigned GetSP (void)
/* Return the stack pointer */
{
    CPU816Regs R;
    CPU816GetRegs (&R);
    return R.SP;
}



static void CallFunc (Func* F, unsigned long long Now)
/* A function begins. If it calls itself, only the first call counts */
{
    if (!F->Active) {
        F->Active = 1;
        F->Start  = Now;
        F->SP     = GetSP ();
        ++F->Calls;
        Active[ActiveCount++] = F;
    }
}



static void EndFuncs (unsigned long long Now)
/* After an RTS: End the functions that have returned */
{
    unsigned SP = GetSP ();
    while (ActiveCount > 0 && SP > Active[ActiveCount-1]->SP) {
        Func* F = Active[--ActiveCount];
        F->Cycles += Now - F->Start;
        F->Active = 0;
    }
}



static void PrintFuncs (void)
/* Print what is known about the functions */
{
    unsigned I;
    for (I = 0; I < FuncCount; ++I) {
        const Func* F = &Funcs[I];
        if (F->Calls > 0) {
            fprintf (stderr, "%-16s %6" PRIu64 " calls %12" PRIu64 " cycles %5u bytes\n",
                     F->Name, (uint64_t) F->Calls, (uint64_t) F->Cycles, F->End - F->Addr);
        }
    }
}



static void ReadProgram (const char* Name, unsigned FirstArg)
/* Load the program */
{
    CPU816Regs R;
    unsigned char Header[12];
    unsigned Load;

    FILE* F = fopen (Name, "rb");
    if (F == 0) {
        AbEnd ("Cannot open '%s': %s", Name, strerror (errno));
    }

    /* The header is that of sim65, the number of the CPU is another one */
    if (fread (Header, 1, sizeof (Header), F) != sizeof (Header) ||
        memcmp (Header, "sim65", 5) != 0) {
        AbEnd ("'%s' is not a program for the simulator", Name);
    }
    if (Header[5] != 2 || Header[6] != 3) {
        AbEnd ("'%s' was not linked for the sim816 target", Name);
    }

    /* The program ends below the vectors of the native mode */
    memset (Mem, 0xFF, 0x10000);
    Load = Header[8] | (Header[9] << 8);
    if (fread (Mem + Load, 1, 0x10000 - Load, F) == 0 || ferror (F) != 0) {
        AbEnd ("Cannot read '%s'", Name);
    }
    fclose (F);

    CPU816Reset ();
    CPU816GetRegs (&R);
    R.PC = (uint16_t) (Header[10] | (Header[11] << 8));
    CPU816SetRegs (&R);
    SystemInit (FirstArg, Header[7]);
}



static void Crash (const char* What, unsigned Addr)
/* End with a message */
{
    fflush (stdout);
    fprintf (stderr, "%s: %s at $%04X\n", ProgName, What, Addr);
    exit (EXIT_CRASH);
}



int main (int argc, char* argv[])
{
    /* Program long options */
    static const LongOpt OptTab[] = {
        { "--cycles",           0,      OptCycles               },
        { "--functions",        1,      OptFunctions            },
        { "--help",             0,      OptHelp                 },
        { "--irq",              1,      OptIRQ                  },
        { "--irq-random",       1,      OptIRQRandom            },
        { "--one-bank",         0,      OptOneBank              },
        { "--profile",          1,      OptProfile              },
        { "--version",          0,      OptVersion              },
        { "--watch",            1,      OptWatch                },
        { "--watch-out",        1,      OptWatchOut             },
    };

    CPU816Regs R;
    unsigned I;
    const char* Name = 0;
    unsigned long long Cycles = 0;
    unsigned long long NextIRQ;
    unsigned RandomIRQ = 1;             /* Instructions to the next interrupt */
    uint32_t Random = 12345;

    /* Initialize the cmdline module */
    InitCmdLine (&argc, &argv, "sim816");

    /* Check the parameters */
    I = 1;
    while (I < ArgCount && Name == 0) {

        /* Get the argument */
        const char* Arg = ArgVec[I];

        /* Check for an option */
        if (Arg[0] == '-') {
            switch (Arg[1]) {

                case '-':
                    LongOption (&I, OptTab, sizeof(OptTab)/sizeof(OptTab[0]));
                    break;

                case 'c':
                    OptCycles (Arg, 0);
                    break;

                case 'h':
                case '?':
                    OptHelp (Arg, 0);
                    break;

                case 'V':
                    OptVersion (Arg, 0);
                    break;

                case 'x':
                    MaxCycles = GetNum (Arg, GetArg (&I, 2));
                    break;

                default:
                    UnknownOption (Arg);
                    break;
            }
        } else {
            Name = Arg;
            break;
        }

        /* Next argument */
        ++I;
    }

    /* Do we have a program? */
    if (Name == 0) {
        AbEnd ("No program file");
    }
    ReadProgram (Name, I);
    if (FuncName) {
        ReadLabels (FuncName);
        FindFuncs ();
    }

    /* Run it */
    NextIRQ = IRQCycles;
    while (1) {
        unsigned Used;
        unsigned PC = CPU816PC ();

        if (PC >= SYSTEM_BASE) {
            if (PC == SYSTEM_EXIT) {
                break;
            }
            SystemCall ();
            if (FuncName) {
                EndFuncs (Cycles);
            }
            continue;
        }
        CPU816GetRegs (&R);
        if (R.PB == 0 && Mem[PC] == 0x00) {
            Crash ("BRK", PC);
        }
        if (FuncName && FuncAt[PC]) {
            CallFunc (FuncAt[PC], Cycles);
        }
        if (NextIRQ != 0 && Cycles >= NextIRQ) {
            IRQRequest = 1;
            NextIRQ = Cycles + IRQCycles;
        }

        if (IRQRandom != 0) {
            if (!IRQRequest && (R.E || (R.P & 0x04) != 0)) {
                /* Not while an interrupt is served, and leave time for the
                ** program after it
                */
                RandomIRQ += 2;
            }
            if (--RandomIRQ == 0) {
                IRQRequest = 1;
                Random = Random * 1103515245U + 12345U;
                RandomIRQ = 1 + (Random >> 8) % IRQRandom;
            }
        }

        if ((OneBank || Watching) && !(IRQRequest && (R.P & 0x04) == 0) && !CheckAccess (OneBank)) {
            Crash ("Data outside of bank 0", PC);
        }

        Used = CPU816Step ();
        if (Used == 0) {
            /* The CPU has stopped, or waits */
            if (Mem[(PC - 1) & 0xFFFF] == 0xDB || (NextIRQ == 0 && IRQRandom == 0)) {
                Crash ("The CPU has stopped", PC);
            }
            if (NextIRQ != 0) {
                Cycles = NextIRQ;
            } else {
                IRQRequest = 1;
            }
            continue;
        }
        Cycles += Used;
        AddrCycles[PC] += Used;
        if (FuncName && Mem[PC] == 0x60) {
            EndFuncs (Cycles);
        }
        if (MaxCycles != 0 && Cycles > MaxCycles) {
            fflush (stdout);
            fprintf (stderr, "%s: More than %" PRIu64 " cycles, stopped at $%04X\n", ProgName, (uint64_t) MaxCycles, PC);
            exit (EXIT_TIMEOUT);
        }
    }

    /* The program has ended */
    if (PrintCycles) {
        fprintf (stderr, "%" PRIu64 " cycles\n", (uint64_t) Cycles);
    }
    if (FuncName) {
        PrintFuncs ();
    }
    if (ProfileName) {
        ReadLabels (ProfileName);
        PrintProfile ();
    }
    CPU816GetRegs (&R);
    return R.A & 0xFF;
}
