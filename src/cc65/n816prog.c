/*****************************************************************************/
/*                                                                           */
/*                                 n816prog.c                                */
/*                                                                           */
/*                  65816 code generator: the whole program                  */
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



/* n816prog.c - 65816 code generator, part 6: the functions of the file, and what is known of the whole program. See n816.h
**
** cc65 --program-info-out writes for every C file what its functions do. All of it together, and what is to be known of the assembly
** files and the libraries, is given to a second run with --program-info (more than one file is possible). Lines of these files:
**
**   F file name flags ret sizes zp ram    a function of a C file. flags: s static, v variadic, m main, a inline assembly code can leave
**                                         it (so it returns as cc65's functions do, and is called so), - none; ret: bytes; sizes of
**                                         the arguments, e.g. 2,1u,4 (or -); zp, ram: bytes it wants for variables and for arrays
**   C name sizes args                     it calls that function with such arguments (F, C, I: of the last F). args: one character for
**                                         each, ? is a value that may be the address of a function
**   P name arg function                   it calls that function, and argument number arg (from 0 on) is the address of a function
**   I                                     it calls through a pointer
**   T name                                the address of this function or number is used in this C file
**   V name m x, W name m x                one vote for the sizes of the registers at its entry, at its return
**   G name                                a variable of this C file
**   H name variable                       its address is stored in this variable, that is none of this C file, or (-) at an address, or
**                                         used by inline assembly code: it may run at any time, in an interrupt, if no file has a G
**                                         for the variable
**   A file                                an assembly file. After it: D name  defines, R name  refers to, I  jumps through a pointer,
**                                         H  may run in an interrupt. D name_16: a second entry of the function "name", called
**                                         in native mode with 16 bits: the last argument in A, the others on the C stack, the
**                                         result in A (4 bytes: A and X). Such a function calls no C
**                                         functions unless there is also a D name_16via
**   N name ...                            library functions that never call a function of the program
**   B name ...                            .. that may call those whose addresses are used, before they return (qsort)
**   Q name arg                            this argument of the library function is the address of an interrupt handler
**
** A function that is not in the program and in none of the last three lines may do anything with functions whose addresses are used:
** call them, and those that it gets as an argument also later, in an interrupt. So wrong code cannot come from a line that is missing.
** cc65's own library is described in asminc/library.info. If the program has its own function with a name from there, library functions
** may call that one too.
**
** From it every compiler run works out the same: which functions can be active at the same time. The others may share memory, so
** variables and arguments have fixed places in two areas, zframe in the zero page and aframe. A function's part of them lies
** behind those of all the functions that it calls. Functions that may be entered again before they return (recursion, processes)
** keep what must survive on the C stack; what may run in the interrupt and outside of it uses only the C stack.
*/

#include <stdlib.h>
#include <ctype.h>
#include <string.h>

/* common */
#include "check.h"
#include "version.h"
#include "xmalloc.h"

/* cc65 */
#include "asmlabel.h"
#include "codeseg.h"
#include "datatype.h"
#include "error.h"
#include "global.h"
#include "n816.h"
#include "output.h"
#include "segments.h"
#include "symentry.h"
#include "symtab.h"

const char** N8_ProgFiles = 0;
int N8_ProgIn = 0;
const char* N8_ProgOut = 0;
const char* N8_FileName = "";

void N8_SetFile (const char* Name)
/* (one word in the lines above) */
{
    char* N = xstrdup (Name);
    N8_FileName = N;
    for (; *N; ++N) {
        if (*N == ' ' || *N == '\r' || *N == '\n') {
            *N = '?';
        }
    }
}
int         N8_ZPSize = 80;
int         N8_DumpTrees = 0;

/*****************************************************************************/
/*                                the program                                */
/*****************************************************************************/

typedef struct {
    char*           Name;               /* 0: an assembly file */
    char*           File;
    int             Static, Variadic, Main, Ret;
    char*           Sizes;
    int             ZNeed, ANeed;
    int*            Calls;              /* numbers of functions */
    int             CallCount;
    char**          CallName;
    int             Indirect;           /* calls through a pointer */
    int             Taken, Asm, Irq;    /* its address is used; assembly code calls it; the interrupt does */
    int             Mismatch;           /* called with other arguments */
    int             InMain, InIrq;      /* what can lead to it: main(); an interrupt (its number) */
    int             Anytime;            /* .. more than one of them: it can be called while it runs */
    int             Group;              /* of functions that call each other */
    int             Cyclic;
    int             Low, Mark;          /* (search) */
    int             ZBase, ZSize, ABase, ASize, PSize;
    int             ZEnd, AEnd;         /* of all functions of the group */
    int             Votes[4][3];        /* the sizes that would be good: for EM, EX, RM, RX of Fn */
} PFn;

static PFn* P;
static int PCount, PMax;
static int Loaded = 0;
static int Asking = 0;                  /* the information is read and written: the second of three times */
static int ZTotal, ATotal;              /* bytes of zframe and aframe */

typedef struct { char* Name; int N; } Define;
static Define* Defs;
static int DefCount;

static int NewPFn (void)
{
    if (PCount == PMax) {
        PMax = PMax ? 2 * PMax : 256;
        P = xrealloc (P, PMax * sizeof (PFn));
    }
    memset (&P[PCount], 0, sizeof (PFn));
    P[PCount].Group = -1;
    return PCount++;
}

static int Defined (const char* Name, const char* End)
/* The place in Defs of the assembly function Name..End, -1: there is none */
{
    int I;
    size_t L = strlen (Name);
    for (I = 0; I < DefCount; ++I) {
        if (strncmp (Defs[I].Name, Name, L) == 0 && strcmp (Defs[I].Name + L, End) == 0) {
            return I;
        }
    }
    return -1;
}

static int FindFn (const char* Name, const char* File)
/* The function that this name means in this C file, -1: none that we know */
{
    int I;
    for (I = 0; I < PCount; ++I) {
        if (P[I].Name && P[I].Static && strcmp (P[I].Name, Name) == 0 && strcmp (P[I].File, File) == 0) {
            return I;
        }
    }
    for (I = 0; I < PCount; ++I) {
        if (P[I].Name && !P[I].Static && strcmp (P[I].Name, Name) == 0) {
            return I;
        }
    }
    I = Defined (Name, "");
    if (I >= 0 && (Defined (Name, "_16") < 0 || Defined (Name, "_16via") >= 0)) {
        return Defs[I].N;
    }
    return -1;
}

/* what is known of library functions: 'N', 'B', or the number of an argument (Q) */
typedef struct { const char* Name; int Kind; } Outside;
static Outside* Outs;
static int OutsCount, OutsMax;

static void AddOutside (const char* Name, int Kind)
{
    int I;
    for (I = 0; I < OutsCount; ++I) {
        if (strcmp (Outs[I].Name, Name) == 0) {
            Outs[I].Kind = Kind;                /* (the last line about it counts) */
            return;
        }
    }
    if (OutsCount == OutsMax) {
        OutsMax = OutsMax ? 2 * OutsMax : 512;
        Outs = xrealloc (Outs, OutsMax * sizeof (Outside));
    }
    Outs[OutsCount].Name = xstrdup (Name);
    Outs[OutsCount++].Kind = Kind;
}

static int Listed (const char* Name)
{
    int I;
    for (I = 0; I < OutsCount; ++I) {
        if (strcmp (Outs[I].Name, Name) == 0) {
            return Outs[I].Kind;
        }
    }
    return -1;
}

static int OutsideKind (const char* Name)
/* .. of a function that is not a C function of the program, -1: nothing is known */
{
    int K = Listed (Name);
    return K < 0 && Defined (Name, "_16") >= 0 ? 'N' : K;
}

static int Returns (const char* Name)
/* exit() of a start-up file: nobody needs his variables after it */
{
    return strcmp (Name, "exit") != 0;
}

static int Replaced;                    /* the program has its own version of a library function (write, malloc): others may call it */

static int CallsBack (const char* Name)
/* May it call functions whose addresses are used, before it returns? */
{
    int K = OutsideKind (Name);
    return K == 'B' || K < 0 || (Replaced && Defined (Name, "_16") < 0);
}

static int ForInterrupt (const char* Name, int Arg)
/* May it keep the function that it gets as this argument for an interrupt? */
{
    int K = OutsideKind (Name);
    return K < 0 || K == Arg;
}

static void AddCall (PFn* F, int To)
{
    int I;
    for (I = 0; I < F->CallCount; ++I) {
        if (F->Calls[I] == To) {
            return;
        }
    }
    F->Calls = xrealloc (F->Calls, (F->CallCount + 1) * sizeof (int));
    F->Calls[F->CallCount++] = To;
}

static int* Stack;
static int SP, Counter, Groups;

static void Search (int N)
/* Tarjan: the groups of functions that call each other, those that are called first */
{
    int I, K;
    P[N].Low = P[N].Mark = ++Counter;
    Stack[SP++] = N;
    for (I = 0; I < P[N].CallCount; ++I) {
        K = P[N].Calls[I];
        if (P[K].Mark == 0) {
            Search (K);
            if (P[K].Low < P[N].Low) { P[N].Low = P[K].Low; }
        } else if (P[K].Group < 0 && P[K].Mark < P[N].Low) {
            P[N].Low = P[K].Mark;
        }
        if (K == N) {
            P[N].Cyclic = 1;
        }
    }
    if (P[N].Low == P[N].Mark) {
        int Size = 0;
        do {
            K = Stack[--SP];
            P[K].Group = Groups;
            ++Size;
        } while (K != N);
        for (K = 0; Size > 1 && K < PCount; ++K) {
            if (P[K].Group == Groups) {
                P[K].Cyclic = 1;
            }
        }
        ++Groups;
    }
}

static void Reach (int N, int Irq)
/* Irq: number of the interrupt, 0: from main() */
{
    int I;
    if (Irq ? P[N].InIrq == Irq || P[N].Anytime : P[N].InMain) {
        return;
    }
    if (Irq == 0) {
        P[N].InMain = 1;
    } else if (P[N].InIrq) {
        P[N].Anytime = 1;
    } else {
        P[N].InIrq = Irq;
    }
    for (I = 0; I < P[N].CallCount; ++I) {
        Reach (P[N].Calls[I], Irq);
    }
}

static int SlotBytes (const char* Sizes, int WithLast)
/* Bytes of the fixed places of the arguments: chars take two, the last one is in a register */
{
    int Sum = 0;
    if (*Sizes == '-') {
        return 0;
    }
    while (*Sizes) {
        int S = *Sizes == '4' ? 4 : 2;
        while (*Sizes && *Sizes != ',') {
            ++Sizes;
        }
        if (*Sizes == 0 && !WithLast) {
            break;
        }
        Sum += S;
        if (*Sizes) {
            ++Sizes;
        }
    }
    return Sum;
}

static int SameSizes (const char* A, const char* B)
{
    for (;;) {
        if (*A == 'u') { ++A; }
        if (*B == 'u') { ++B; }
        if (*A != *B) {
            return 0;
        }
        if (*A == 0) {
            return 1;
        }
        ++A;
        ++B;
    }
}

static int IsFast (const PFn* F)
{
    return F->Name && !F->Variadic && !F->Main && !F->Taken && !F->Asm && !F->Irq && !F->Mismatch && strchr (F->Sizes, 'x') == 0;
}

static int HasSlots (const PFn* F)
/* Do the arguments have fixed places? (8 bits: with recursion too, what lives over the calls is copied to the C stack then) */
{
    return IsFast (F) && (N8_Byte || !F->Cyclic) && !F->Anytime;
}

static int SizeFor (const PFn* F, int What)
/* EM, EX, RM, RX */
{
    if (N8_Byte) {
        return 1;
    }
    if (Asking) {
        return 0;                       /* the votes are being collected */
    }
    if (What == 1 && strlen (F->Sizes) > 0 && F->Sizes[strlen (F->Sizes) - 1] == '4') {
        return 2;
    }
    if (What == 3 && F->Ret == 4) {
        return 2;
    }
    return F->Votes[What][1] > F->Votes[What][2] ? 1 : 2;
}

static void Frames (int Irq, int ZStart, int AStart, int* ZEnd, int* AEnd)
/* The places of all functions that only main() (0) or only this interrupt leads to; the groups are numbered from the called ones up */
{
    int G, I, J;
    for (G = 0; G < Groups; ++G) {
        int Z = ZStart, A = AStart, ZTop, ATop;
        for (I = 0; I < PCount; ++I) {
            for (J = 0; P[I].Group == G && J < P[I].CallCount; ++J) {
                const PFn* K = &P[P[I].Calls[J]];
                if (K->Group != G) {
                    if (K->ZEnd > Z) { Z = K->ZEnd; }
                    if (K->AEnd > A) { A = K->AEnd; }
                }
            }
        }
        ZTop = Z;
        ATop = A;
        for (I = 0; I < PCount; ++I) {
            PFn* F = &P[I];
            if (F->Group != G || (F->Anytime ? 0 : F->InIrq) != Irq) {
                continue;
            }
            F->ZBase = Z;
            F->ABase = A;
            if (F->Name && !F->Anytime) {
                int Free = Z < N8_ZPSize ? N8_ZPSize - Z : 0;
                F->PSize = HasSlots (F) ? SlotBytes (F->Sizes, 0) : 0;
                F->ZSize = F->ZNeed <= Free ? F->ZNeed : F->PSize <= Free ? Free & ~1 : 0;
                F->ASize = F->ANeed + F->ZNeed - F->ZSize;
            }
            if (F->ZBase + F->ZSize > ZTop) { ZTop = F->ZBase + F->ZSize; }
            if (F->ABase + F->ASize > ATop) { ATop = F->ABase + F->ASize; }
        }
        for (I = 0; I < PCount; ++I) {
            if (P[I].Group == G) {              /* (who calls one of them calls them all) */
                P[I].ZEnd = ZTop;
                P[I].AEnd = ATop;
            }
        }
        if (ZTop > *ZEnd) { *ZEnd = ZTop; }
        if (ATop > *AEnd) { *AEnd = ATop; }
    }
}

static char* Word (char** Line)
{
    char* S = *Line;
    char* W;
    while (*S == ' ' || *S == '\n' || *S == '\r') {
        ++S;
    }
    W = S;
    while (*S && *S != ' ' && *S != '\n' && *S != '\r') {
        ++S;
    }
    if (*S) {
        *S++ = 0;
    }
    *Line = S;
    return W;
}

typedef struct { char Kind; char* File; char* Name; char* Sizes; char* Third; int N; } Ref;

static char** Escaped;                  /* names of data whose addresses are used, or that assembly files know */
static int EscapedCount, EscapedMax;

static uint32_t Mix (uint32_t H, const char* T)
{
    for (; *T; ++T) {
        H = (H ^ (unsigned char) *T) * 0x01000193;
    }
    return H;
}

static char** Vars;                     /* the variables of the C files */
static int VarCount;
static uint32_t InfoHash = 0x811C9DC5;  /* of all that was read */

static void AddEscaped (const char* Name)
{
    if (EscapedCount == EscapedMax) {
        EscapedMax = EscapedMax ? 2 * EscapedMax : 256;
        Escaped = xrealloc (Escaped, EscapedMax * sizeof (char*));
    }
    Escaped[EscapedCount++] = xstrdup (Name);
}

static int ByName (const void* A, const void* B)
{
    return strcmp (*(char* const*) A, *(char* const*) B);
}

static void Load (void)
{
    static char Buf[2000];
    FILE* In;
    int FileNo;
    Ref* R = 0;
    int RCount = 0, RMax = 0, I, J, Cur = -1, AllIrq = 0, Irqs = 0;
    if (Loaded || N8_ProgIn == 0) {
        return;
    }
    Loaded = 1;
    for (FileNo = 0; FileNo < N8_ProgIn; ++FileNo) {
        In = fopen (N8_ProgFiles[FileNo], "r");
        if (In == 0) {
            Fatal ("Cannot open '%s'", N8_ProgFiles[FileNo]);
        }
        Cur = -1;
        while (fgets (Buf, sizeof (Buf), In)) {
            char* L = Buf;
            InfoHash = Mix (InfoHash, Buf);
            char Kind = *Word (&L);
            PFn* F;
            switch (Kind) {
                case 'F':
                    Cur = NewPFn ();
                    F = &P[Cur];
                    F->File = xstrdup (Word (&L));
                    F->Name = xstrdup (Word (&L));
                    {
                        const char* Flags = Word (&L);
                        F->Static = strchr (Flags, 's') != 0;
                        F->Variadic = strchr (Flags, 'v') != 0;
                        F->Main = strchr (Flags, 'm') != 0;
                        F->Asm |= strchr (Flags, 'a') != 0;
                    }
                    F->Ret = atoi (Word (&L));
                    F->Sizes = xstrdup (Word (&L));
                    F->ZNeed = atoi (Word (&L));
                    F->ANeed = atoi (Word (&L));
                    break;
                case 'A':
                    Cur = NewPFn ();
                    P[Cur].File = xstrdup (Word (&L));
                    break;
                case 'G':
                    Vars = xrealloc (Vars, (VarCount + 1) * sizeof (char*));
                    Vars[VarCount++] = xstrdup (Word (&L));
                    break;
                case 'D':
                    Defs = xrealloc (Defs, (DefCount + 1) * sizeof (Define));
                    Defs[DefCount].Name = xstrdup (Word (&L));
                    Defs[DefCount++].N = Cur;
                    break;
                case 'I':
                    CHECK (Cur >= 0);
                    P[Cur].Indirect = 1;
                    break;
                case 'N': case 'B':
                    for (;;) {
                        const char* W = Word (&L);
                        if (*W == 0) {
                            break;
                        }
                        AddOutside (W, Kind);
                    }
                    break;
                case 'Q':
                    {
                        const char* W = Word (&L);
                        AddOutside (W, atoi (Word (&L)));
                    }
                    break;
                case 'C': case 'P': case 'T': case 'H': case 'R': case 'V': case 'W':
                    CHECK (Cur >= 0);
                    if (RCount == RMax) {
                        RMax = RMax ? 2 * RMax : 1024;
                        R = xrealloc (R, RMax * sizeof (Ref));
                    }
                    R[RCount].Kind = Kind;
                    R[RCount].N = Cur;
                    R[RCount].File = P[Cur].File;
                    R[RCount].Name = xstrdup (Word (&L));
                    R[RCount].Sizes = xstrdup (Word (&L));
                    R[RCount++].Third = xstrdup (Word (&L));
                    break;
                default:
                    break;
            }
        }
        fclose (In);
    }

    for (I = 0; I < PCount; ++I) {
        if (P[I].Name && !P[I].Static && !P[I].Main && Listed (P[I].Name) >= 0) {
            Replaced = P[I].Taken = 1;
        }
    }
    for (I = 0; I < DefCount; ++I) {            /* .. in assembly code */
        if (Returns (Defs[I].Name) && Listed (Defs[I].Name) >= 0) {
            Replaced = P[Defs[I].N].Taken = 1;
        }
    }
    for (I = 0; I < RCount; ++I) {              /* .. or one that a function of the library calls (_sysremove) */
        int To = strcmp (R[I].File, "*") == 0 ? FindFn (R[I].Name, "") : -1;
        if (To >= 0 && !P[To].Main && Returns (R[I].Name)) {
            Replaced = P[To].Taken = 1;
        }
    }
    for (I = 0; I < RCount; ++I) {
        int To = FindFn (R[I].Name, R[I].File);
        switch (R[I].Kind) {
            case 'C':
                if (To >= 0) {
                    AddCall (&P[R[I].N], To);
                    if (P[To].Name && !SameSizes (P[To].Sizes, R[I].Sizes)) {
                        P[To].Mismatch = 1;
                    }
                } else {
                    if (CallsBack (R[I].Name)) {
                        P[R[I].N].Indirect = 1;
                    }
                    for (J = 0; R[I].Third[J]; ++J) {
                        AllIrq |= R[I].Third[J] == '?' && OutsideKind (R[I].Name) == J;
                    }
                }
                break;
            case 'P':
                if (To < 0 && ForInterrupt (R[I].Name, atoi (R[I].Sizes)) && (To = FindFn (R[I].Third, R[I].File)) >= 0) {
                    P[To].Irq = P[To].Taken = 1;
                }
                break;
            case 'T':
                if (To >= 0) { P[To].Taken = 1; } else { AddEscaped (R[I].Name); }
                break;
            case 'V': case 'W':
                if (To >= 0) {
                    int K = R[I].Kind == 'V' ? 0 : 2;
                    ++P[To].Votes[K][atoi (R[I].Sizes) & 1 ? 1 : 2];
                    ++P[To].Votes[K + 1][atoi (R[I].Third) & 1 ? 1 : 2];
                }
                break;
            case 'H':
                if (P[R[I].N].Name == 0) {      /* assembly code of the interrupt */
                    P[R[I].N].Irq = 1;
                } else if (To >= 0) {
                    for (J = 0; J < VarCount && strcmp (Vars[J], R[I].Sizes) != 0; ++J) {
                    }
                    P[To].Irq |= J == VarCount;
                    P[To].Taken = 1;
                }
                break;
            default:                            /* R */
                if (To >= 0 && To != R[I].N) {
                    AddCall (&P[R[I].N], To);
                    P[To].Asm = 1;
                    P[To].Taken |= !P[To].Main && (P[To].Name || Returns (R[I].Name));      /* (perhaps in a table) */
                }
                if (To < 0) {
                    AddEscaped (R[I].Name);
                }
                break;
        }
    }
    for (I = 0; I < PCount; ++I) {
        if (AllIrq && P[I].Taken) {
            P[I].Irq = 1;
        }
        for (J = 0; P[I].Indirect && J < PCount; ++J) {
            if (P[J].Taken) {
                AddCall (&P[I], J);
            }
        }
    }
    for (I = 0; I < DefCount; ++I) {
        AddEscaped (Defs[I].Name);
    }
    if (EscapedCount) {
        qsort (Escaped, EscapedCount, sizeof (char*), ByName);
    }
    Stack = xmalloc ((PCount + 1) * sizeof (int));
    for (I = 0; I < PCount; ++I) {
        if (P[I].Mark == 0) {
            Search (I);
        }
    }
    for (I = 0; I < PCount; ++I) {
        if (P[I].Irq) {
            Reach (I, ++Irqs);
        }
    }
    for (I = 0; I < PCount; ++I) {
        if (P[I].Main || (P[I].Taken && !P[I].Irq)) {
            Reach (I, 0);
        }
    }
    for (I = 0; I < PCount; ++I) {
        if (!P[I].InIrq) {                      /* (also what no one calls) */
            P[I].InMain = 1;
        }
        P[I].Anytime |= P[I].InMain && P[I].InIrq;
    }
    Frames (0, 0, 0, &ZTotal, &ATotal);
    for (I = 1; I <= Irqs; ++I) {               /* one interrupt can come while another one runs (NMI) */
        Frames (I, ZTotal, ATotal, &ZTotal, &ATotal);
    }
}

static PFn* Known (const char* Name)
/* The C function of this name (without its underscore) */
{
    int I;
    Load ();
    I = FindFn (Name, N8_FileName);
    return I >= 0 && P[I].Name ? &P[I] : 0;
}

int N8_ProgCall (const char* Name, Callee* C)
{
    const PFn* F = N8_ProgIn && Name[0] == '_' ? Known (Name + 1) : 0;
    if (N8_ProgIn && !N8_Byte && Name[0] == '_' && Defined (Name + 1, "_16") >= 0) {
        char* Sym = xmalloc (strlen (Name) + 4);
        sprintf (Sym, "%s_16", Name);
        C->Sym = Sym;
        C->Slots = 0;
        C->PLoc = 0;
        C->EM = C->EX = C->RM = C->RX = 2;
        return 1;
    }
    if (F == 0 || !IsFast (F)) {
        return 0;
    }
    C->Sym = Name;
    C->Slots = HasSlots (F);
    C->PLoc = F->PSize <= F->ZSize ? LOC_ZP + F->ZBase : LOC_ABS + F->ABase;
    C->EM = SizeFor (F, 0);
    C->EX = SizeFor (F, 1);
    C->RM = SizeFor (F, 2);
    C->RX = SizeFor (F, 3);
    return 1;
}

int N8_ProgArgUns (const char* Name, int Arg)
{
    const PFn* F = Known (Name + 1);
    const char* S = F->Sizes;
    for (; Arg > 0 && *S; ++S) {
        Arg -= *S == ',';
    }
    return S[0] && S[1] == 'u';
}

int N8_ProgReenters (const Fn* F, const Stmt* S)
{
    int I, J;
    const PFn* Me = N8_ProgIn ? Known (F->Name) : 0;
    if (Me == 0) {
        return 1;
    }
    if (!Me->Cyclic) {
        return 0;
    }
    if (S->Op == S_ASM || S->A) {
        return 1;
    }
    I = FindFn (S->S->Name + 1, N8_FileName);
    if (I < 0) {
        return CallsBack (S->S->Name + 1);
    }
    if (P[I].Group == Me->Group) {
        return 1;
    }
    for (J = 0; J < P[I].CallCount; ++J) {
        if (P[P[I].Calls[J]].Group == Me->Group) {
            return 1;
        }
    }
    return 0;
}

int N8_ParamSlot (const Fn* F, int Off)
/* cc65 puts the first one highest */
{
    const Sym8* S;
    int Slot = 0;
    for (S = F->Locals; S; S = S->Next) {
        if (S->Param && S->Off > Off) {
            Slot += S->Size == 4 ? 4 : 2;
        }
    }
    for (S = F->Locals; S; S = S->Next) {
        if (S->Param && S->Off <= Off && Off < S->Off + S->Size) {
            return Slot + Off - S->Off;
        }
    }
    return Slot;
}

static int ParamBytes (const Fn* F)
/* fast: bytes of the places of all parameters but the last one */
{
    const Sym8* S;
    int Sum = 0;
    for (S = F->Locals; S; S = S->Next) {
        if (S->Param && S->Off >= F->LastSize) {
            Sum += S->Size == 4 ? 4 : 2;
        }
    }
    return Sum;
}

static int IsWord (char C)
{
    return isalnum ((unsigned char) C) || C == '_' || C == '@';
}

static int HasLabel (const Fn* F, const char* Name, int Len)
/* Does inline assembly code of the function define this label? */
{
    int I;
    for (I = 0; I < F->OpCount; ++I) {
        const char* T = F->Ops[I].Op == R_ASM ? F->Ops[I].P : 0;
        while (T && *T) {
            T += strspn (T, " \t");
            if (strncmp (T, Name, Len) == 0 && T[Len + strspn (T + Len, " \t")] == ':') {
                return 1;
            }
            T = strchr (T, '\n');
            T += T != 0;
        }
    }
    return 0;
}

static int LeavesByAsm (const Fn* F)
/* Can its inline assembly code leave the function? Yes, if it does more than the instructions that are known to go on behind them, calls,
** and jumps to labels of the function.
*/
{
    static const char Stay[] = " adc and asl bit clc cld cli clv cmp cpx cpy dec dex dey eor inc inx iny lda ldx ldy lsr nop ora pha phb phd phk php phx "
        "phy pla plb pld plp plx ply rol ror sbc sec sed sei sta stp stx sty stz tax tay tcd tcs tdc trb tsb tsc tsx txa txs txy tya tyx wai xba xce "
        "rep sep mvn mvp jsr jsl ina dea ";
    static const char Jump[] = " bcc bcs beq bne bmi bpl bvc bvs bra brl jmp jml bbr bbs blt bge ";
    int I, L;
    for (I = 0; F->HasAsm && I < F->OpCount; ++I) {
        const char* T = F->Ops[I].Op == R_ASM ? F->Ops[I].P : 0;
        const char* Next;
        for (; T && *T; T = Next) {
            char Name[6];
            const char* End = T + strcspn (T, ";\n");
            Next = strchr (T, '\n');
            Next = Next ? Next + 1 : "";
            T += strspn (T, " \t");
            for (L = 0; IsWord (T[L]); ++L) {
            }
            if (T[L + strspn (T + L, " \t")] == ':' && T + L < End) {          /* a label (L == 0: without a name) */
                T += L + strspn (T + L, " \t") + 1;
                T += strspn (T, " \t");
                for (L = 0; IsWord (T[L]); ++L) {
                }
            }
            while (End > T && (End[-1] == ' ' || End[-1] == '\t' || End[-1] == '\r')) {
                --End;
            }
            if (T >= End) {
                continue;
            }
            if (L == 4 && (tolower (T[0]) == 'b' || strncmp (T, "rmb", 3) == 0 || strncmp (T, "smb", 3) == 0) && isdigit ((unsigned char) T[3])) {
                L = 3;                          /* bbr0 .. smb7 */
                if (tolower (T[0]) != 'b') {
                    continue;
                }
            }
            if (L != 3) {
                return 1;
            }
            sprintf (Name, " %c%c%c ", tolower (T[0]), tolower (T[1]), tolower (T[2]));
            if (strstr (Stay, Name)) {
                continue;
            }
            if (strstr (Jump, Name) == 0) {
                return 1;
            }
            T += 3;
            while (End > T && memchr (T, ',', End - T)) {
                T = (const char*) memchr (T, ',', End - T) + 1;
            }
            T += strspn (T, " \t");
            if ((T[0] == ':' && End - T > 1 && (T[1] == '+' || T[1] == '-')) || (T < End && HasLabel (F, T, (int) (End - T)))) {
                continue;
            }
            return 1;
        }
    }
    return 0;
}

void N8_ProgFn (Fn* F)
{
    const PFn* K = N8_ProgIn ? Known (F->Name) : 0;
    int I;
    F->ArgSize = 0;
    if (N8_ProgOut) {                           /* how much would it like to have? */
        const Sym8* S;
        F->Rec = K == 0 ? REC_NO : K->Anytime ? REC_ANYTIME : K->Cyclic ? REC_CALLS : REC_NO;
        F->ZSize = 0x4000;
        F->ASize = 0x8000;
        F->Fast = !F->Variadic && !F->IsMain && !LeavesByAsm (F);
        for (S = F->Locals; S; S = S->Next) {
            if (S->Param && S->Size != 1 && S->Size != 2 && S->Size != 4) {
                F->Fast = 0;
            }
        }
        F->Slots = F->Fast;
        if (K) {
            F->Fast = IsFast (K);
            F->Slots = HasSlots (K);
        }
        F->EM = F->EX = F->RM = F->RX = K ? 0 : 2;
        F->PLoc = LOC_ZP;
        F->PSize = F->Slots ? ParamBytes (F) : 0;
        return;
    }
    if (K == 0) {
        F->Rec = REC_ANYTIME;
        return;
    }
    F->Rec = K->Anytime ? REC_ANYTIME : K->Cyclic ? REC_CALLS : REC_NO;
    F->Fast = IsFast (K);
    F->Slots = HasSlots (K);
    F->EM = SizeFor (K, 0);
    F->EX = SizeFor (K, 1);
    F->RM = SizeFor (K, 2);
    F->RX = SizeFor (K, 3);
    F->ZBase = K->ZBase;
    F->ZSize = K->ZSize;
    F->ABase = K->ABase;
    F->ASize = K->ASize;
    for (I = 0; I < PCount; ++I) {
        if (P[I].Group == K->Group && P[I].PSize > F->ArgSize) {
            F->ArgSize = P[I].PSize;
        }
    }
    if (F->Slots) {
        F->PSize = K->PSize;
        F->PLoc = K->PSize <= K->ZSize ? LOC_ZP + K->ZBase : LOC_ABS + K->ABase;
        if (LOC_KIND (F->PLoc) == LOC_ABS) {
            F->AFirst = F->PSize;
        }
    }
}

/*****************************************************************************/
/*                          what this file's functions do                    */
/*****************************************************************************/

static FILE* Info;

static void PutSizes (const Fn* F)
{
    /* the parameters: the first one has the highest offset, and is the first in the list */
    const Sym8* S;
    const Sym8* L[64];
    int N = 0, I;
    for (S = F->Locals; S && N < 64; S = S->Next) {
        if (S->Param) {
            L[N++] = S;
        }
    }
    if (N == 0 || F->Variadic) {
        fprintf (Info, "-");
        return;
    }
    for (;;) {
        int M = -1;
        for (I = 0; I < N; ++I) {
            if (L[I] && (M < 0 || L[I]->Off > L[M]->Off)) {
                M = I;
            }
        }
        if (M < 0) {
            break;
        }
        fprintf (Info, L[M]->Size == 1 || L[M]->Size == 2 || L[M]->Size == 4 ? "%d%s" : "x%d%s", L[M]->Size,
                 L[M]->Size == 1 && L[M]->Uns ? "u" : "");
        L[M] = 0;
        for (I = 0; I < N && L[I] == 0; ++I) {
        }
        fprintf (Info, I < N ? "," : "");
    }
}

static void NoteEscape (const Node* N, int Direct)
/* Addresses of numbers and pointers that are used for more than reading and writing them */
{
    if (N == 0) {
        return;
    }
    if (N->Op == N_ADDR) {
        if ((!Direct || N->V < 0 || N->V >= N->S->Size) && !N->S->Frame) {
            N->S->Alone = 0;
        }
        return;
    }
    NoteEscape (N->A, N->Op == N_LOAD);
    NoteEscape (N->B, 0);
}

static void MayBeAlone (Sym8* S)
{
    const SymEntry* E = S->Name[0] == '_' && S->Fn == 0 ? FindGlobalSym (S->Name + 1) : 0;
    if (E == 0 || S->Func || S->Taken || (S->Size != 1 && S->Size != 2 && S->Size != 4) || IsTypeArray (E->Type) || IsClassStruct (E->Type)) {
        return;
    }
    S->Alone = 1;
}

static void NotInOthers (Sym8* S)
/* What the other files say */
{
    const char* Name = S->Name + 1;
    if (S->Alone && (FindGlobalSym (Name)->Flags & SC_STORAGEMASK) != SC_STATIC) {
        S->Alone = N8_ProgIn && (EscapedCount == 0 || bsearch (&Name, Escaped, EscapedCount, sizeof (char*), ByName) == 0);
    }
}

static void NamesInAsm (Sym8* S)
/* .. those that inline assembly code names */
{
    const Fn* F;
    int I;
    for (F = N8_Fns; S->Alone && F; F = F->Next) {
        for (I = 0; F->HasAsm && I < F->StCount; ++I) {
            if (F->St[I]->Op == S_ASM && strstr (F->St[I]->Text, S->Name)) {
                S->Alone = 0;
            }
        }
    }
}

static void PutEscape (Sym8* S)
{
    if (S->Name[0] == '_' && S->Fn == 0 && !S->Func && !S->Alone && (S->Size == 1 || S->Size == 2 || S->Size == 4)) {
        fprintf (Info, "T %s\n", S->Name + 1);
    }
}

static void Alone (void)
/* Which data can only be changed by its name? All functions of the file are built */
{
    const Fn* F;
    int I, J;
    N8_EachSym (MayBeAlone);
    for (F = N8_Fns; F; F = F->Next) {
        for (I = 0; I < F->StCount; ++I) {
            const Stmt* S = F->St[I];
            NoteEscape (S->A, S->Op == S_STORE);
            NoteEscape (S->B, 0);
            for (J = 0; S->Op == S_CALL && J < S->Count; ++J) {
                NoteEscape (S->Arg[J], 0);
            }
        }
    }
    N8_EachSym (NamesInAsm);
    if (Info) {
        N8_EachSym (PutEscape);
    }
    if (N8_ProgIn) {
        Load ();
    }
    N8_EachSym (NotInOthers);
}

static void PutTaken (const Node* N)
{
    if (N == 0) {
        return;
    }
    if (N->Op == N_ADDR && N->S->Func && N->S->Name[0] == '_') {
        fprintf (Info, "T %s\n", N->S->Name + 1);
    }
    PutTaken (N->A);
    PutTaken (N->B);
}

static void PutAsm (const char* T)
/* The names in an assembly line: called and used */
{
    const char* Begin = T;
    for (; *T; ++T) {
        if (*T == '_' && T > Begin && !IsWord (T[-1])) {        /* (at the very beginning it is a label) */
            char Name[300];
            const SymEntry* E;
            const char* W = T;                  /* the word in front of it */
            int N = 1;
            while (IsWord (T[N])) {
                ++N;
            }
            sprintf (Name, "%.*s", N <= 290 ? N - 1 : 290, T + 1);
            E = FindGlobalSym (Name);
            while (W > Begin && (W[-1] == ' ' || W[-1] == '\t')) {
                --W;
            }
            while (W > Begin && IsWord (W[-1])) {
                --W;
            }
            fprintf (Info, "T %s\n", Name);
            if (E == 0 || IsTypeFunc (E->Type)) {
                fprintf (Info, "C %s x .\n", Name);
                if (strchr ("jJbB", *W) == 0) {  /* its address, perhaps for a vector */
                    fprintf (Info, "H %s -\n", Name);
                }
            }
            T += N - 1;
        }
    }
}

static int Jumps (const char* T)
/* Assembly code that calls something, not (only) a C function by its name? */
{
    const char* From = T;
    for (; *T && *T != ';'; ++T) {              /* (also behind a label and in other lines; a comment may hide lines: then it does) */
        if ((T[0] == 'j' || T[0] == 'J') && (T == From || !IsWord (T[-1])) && IsWord (T[1]) && IsWord (T[2]) && !IsWord (T[3]) &&
            T[3 + strspn (T + 3, " \t")] != '_' && T[3 + strspn (T + 3, " \t")] != ':') {
            return 1;
        }
    }
    return *T && strchr (T, '\n') != 0;
}

static void PutGiven (const Node* N, const char* To, int Arg)
/* The functions whose addresses are in the value: argument of the function To, or (Arg -1) stored there */
{
    if (N == 0) {
        return;
    }
    if (N->Op == N_ADDR && N->S->Func && N->S->Name[0] == '_') {
        if (Arg >= 0) {
            fprintf (Info, "P %s %d %s\n", To, Arg, N->S->Name + 1);
        } else {
            fprintf (Info, "H %s %s\n", N->S->Name + 1, To);
        }
    }
    PutGiven (N->A, To, Arg);
    PutGiven (N->B, To, Arg);
}

static int IsHere (const char* Name)
/* A variable that a C file has: this one, or it is no function's place (another file's table may be in assembly code) */
{
    const SymEntry* E = FindGlobalSym (Name);
    return E && SymIsDef (E);
}

static void PutCalls (Fn* F)
{
    int I, J;
    for (I = 0; I < F->StCount; ++I) {
        const Stmt* S = F->St[I];
        PutTaken (S->A);
        PutTaken (S->B);
        for (J = 0; S->Op == S_CALL && J < S->Count; ++J) {
            PutTaken (S->Arg[J]);
        }
        if (S->Op == S_ASM) {
            if (Jumps (S->Text)) {
                fprintf (Info, "I\n");
            }
            PutAsm (S->Text);
        }
        if (S->Op == S_CALL && S->A) {
            fprintf (Info, "I\n");
        }
        if (S->Op == S_CALL && S->S && S->S->Name[0] == '_') {
            fprintf (Info, "C %s ", S->S->Name + 1);
            for (J = 0; J < S->Count; ++J) {
                fprintf (Info, "%s%d", J ? "," : "", S->Arg[J]->Size);
            }
            fprintf (Info, S->Count ? " " : "- ");
            for (J = 0; J < S->Count; ++J) {
                fputc (S->Arg[J]->Size == 2 && S->Arg[J]->Op != N_CONST && S->Arg[J]->Op != N_ADDR ? '?' : '.', Info);
            }
            fprintf (Info, "\n");
            for (J = 0; J < S->Count; ++J) {
                PutGiven (S->Arg[J], S->S->Name + 1, J);
            }
        }
        if (S->Op == S_STORE && !(S->A->Op == N_ADDR && (S->A->S->Frame || S->A->S->Name[0] != '_' || IsHere (S->A->S->Name + 1)))) {
            PutGiven (S->B, S->A->Op == N_ADDR ? S->A->S->Name + 1 : "-", -1);          /* perhaps a vector */
        }
    }
}

static char** DataRefs;                 /* names whose addresses are in initialized data */
static int DataRefCount;

void N8_DataRef (const char* Name)
/* The address of this object (a label with an offset) is in initialized data */
{
    char Buf[300];
    char* Q;
    strncpy (Buf, Name, sizeof (Buf) - 1);
    Buf[sizeof (Buf) - 1] = 0;
    if ((Q = strpbrk (Buf, "+-")) != 0) {
        *Q = 0;
    }
    if (Buf[0] == '_') {
        N8_Sym (Buf)->Taken = 2;                /* for all functions */
    } else if (Buf[0] == 'M') {
        N8_DataSym (0, (unsigned) strtoul (Buf + 1, 0, 16))->Taken = 2;
    }
    if (Buf[0] == '_') {
        DataRefs = xrealloc (DataRefs, (DataRefCount + 1) * sizeof (char*));
        DataRefs[DataRefCount++] = xstrdup (Buf + 1);
    }
}

/*****************************************************************************/
/*                                   the file                                */
/*****************************************************************************/

typedef struct { int64_t Cost; Ins* I; int Count, M, X; } Result;

static int Try (Fn* F, Result* Best, int Quick)
/* The instructions in several ways; the best result stays. 0: no result, there are too few places for temporary values */
{
    int V, Done = 0;
    int Regs = F->VCount;
    unsigned Label = F->Seg->NextLabel;
    for (V = 0; V < (N8_Byte ? 1 : 2); ++V) {
        int64_t Cost;
        F->VCount = Regs;
        F->Seg->NextLabel = Label;
        if (!(N8_Byte ? N8_Select8 (F) : N8_Select (F, V))) {
            break;
        }
        Done = 1;
        Cost = N8_Cost (F, N8_Finalize (F, Quick));
        if (Best->I == 0 || Cost < Best->Cost) {
            xfree (Best->I);
            Best->I = xmalloc (F->ICount * sizeof (Ins) + 1);
            memcpy (Best->I, F->I, F->ICount * sizeof (Ins));
            Best->Count = F->ICount;
            Best->Cost = Cost;
            Best->M = F->EntryM;
            Best->X = F->EntryX;
        }
    }
    F->VCount = Regs;
    F->Seg->NextLabel = Label;
    return Done;
}

static int64_t Work;                       /* instructions that the search may still write for this function */
#define WORK            400000

static int TryReg (Fn* F, int V, Result* Best)
/* The variable with its copy on the C stack, in memory, in A, in X, in Y: the best place stays. Returns 1 if it is another one */
{
    int P, Old = F->V[V].Stay ? -1 : F->V[V].Reg, At = Old;
    for (P = F->V[V].Twin ? -1 : 0; P <= REG_Y + 1; ++P) {
        int64_t Cost = Best->Cost;
        F->V[V].Reg = F->V[V].Stay = 0;
        if (Work <= 0 || P == Old || (P > 0 && !N8_Candidate (F, V, P - 1)) || (P == 0 && !F->V[V].Twin)) {
            continue;
        }
        F->V[V].Reg = P > 0 ? P : 0;
        F->V[V].Stay = P < 0;
        N8_Places (F);
        Try (F, Best, 1);
        Work -= 2 * F->ICount;
        if (Best->Cost < Cost) {
            At = P;
        }
    }
    F->V[V].Reg = At > 0 ? At : 0;
    F->V[V].Stay = At < 0;
    return At != Old;
}

static int Exchange (Fn* F, int V, Result* Best)
/* A variable that found its register taken: is it better if it gets X or Y, and those that are there go to the other one, or to memory? */
{
    typedef struct { unsigned char Reg, Stay; } Place;
    int P, I, Move, Regs = F->VCount, Done = 0;
    Place* Old = xmalloc (Regs * sizeof (Place));
    for (P = REG_X; P <= REG_Y && !Done; ++P) {
        if (F->V[V].Reg || N8_Candidate (F, V, P)) {
            continue;
        }
        for (I = 0; I < Regs; ++I) {
            Old[I].Reg = F->V[I].Reg;
            Old[I].Stay = F->V[I].Stay;
        }
        for (Move = 1; Move >= 0 && Work > 0 && !Done; --Move) {
            int64_t Cost = Best->Cost;
            int Moved = 0;
            for (I = 0; I < Regs; ++I) {
                if (Old[I].Reg == P + 1) {
                    F->V[I].Reg = 0;
                }
            }
            if (N8_Candidate (F, V, P)) {
                F->V[V].Reg = P + 1;
                F->V[V].Stay = 0;
                for (I = 0; I < Regs; ++I) {
                    if (Old[I].Reg == P + 1) {
                        if (N8_Candidate (F, I, P)) {
                            F->V[I].Reg = P + 1;
                        } else if (Move && N8_Candidate (F, I, REG_X + REG_Y - P)) {
                            F->V[I].Reg = REG_X + REG_Y - P + 1;
                            Moved = 1;
                        }
                    }
                }
                if (Moved || !Move) {
                    N8_Places (F);
                    Try (F, Best, 1);
                    Work -= 2 * F->ICount;
                    Done = Best->Cost < Cost;
                }
            }
            for (I = 0; I < Regs && !Done; ++I) {
                F->V[I].Reg = Old[I].Reg;
                F->V[I].Stay = Old[I].Stay;
            }
        }
    }
    xfree (Old);
    return Done;
}

static void Registers (Fn* F, Result* Best)
/* Variables that live in A, X or Y all the time: each place is tried, one variable after the other, the best one stays */
{
    int Regs = F->VCount, Any = 0, I, Round;
    Result Now;
    char* Done = xmalloc (Regs + 1);
    memset (Done, 0, Regs + 1);
    memset (&Now, 0, sizeof (Now));
    Work = WORK;
    while (Work > 0) {
        int V = -1;
        for (I = 0; I < Regs; ++I) {
            if (!Done[I] && (V < 0 || F->V[I].Weight > F->V[V].Weight) &&
                (F->V[I].Twin || N8_Candidate (F, I, REG_A) || N8_Candidate (F, I, REG_X) || N8_Candidate (F, I, REG_Y))) {
                V = I;
            }
        }
        if (V < 0) {
            break;
        }
        Done[V] = 1;
        if (Now.I == 0) {
            Try (F, &Now, 1);
        }
        Any |= TryReg (F, V, &Now);
    }
    /* another place for one of them, now that the others have theirs? */
    for (Round = 0; Any && Round < 2; ++Round) {
        int Change = 0;
        for (I = 0; I < Regs; ++I) {
            if (F->V[I].Reg || F->V[I].Twin) {
                Change |= TryReg (F, I, &Now);
            }
            if (F->V[I].Weight && !F->V[I].Reg) {
                Change |= Exchange (F, I, &Now);
            }
        }
        if (!Change) {
            break;
        }
    }
    N8_Places (F);
    if (Any) {
        int64_t Old = Best->Cost;
        Try (F, Best, 0);
        if (Best->Cost == Old) {                /* not better in the end: the places of the code that stays */
            for (I = 0; I < Regs; ++I) {
                F->V[I].Reg = 0;
                F->V[I].Stay = F->V[I].Twin != 0;
            }
            N8_Places (F);
        }
    }
    xfree (Now.I);
    xfree (Done);
}

static void Generate (Fn* F)
{
    int Limit;
    Result Best;
    memset (&Best, 0, sizeof (Best));
    for (Limit = 3;; --Limit) {
        if (N8_Byte && Limit == 3) {
            N8_AllRanges (F);
        }
        N8_Lower (F, Limit);
        N8_Places (F);
        if (N8_DumpTrees) {
            int I;
            N8_Dump (F, stderr);
            for (I = 0; I < F->VCount; ++I) {
                const VReg* V = &F->V[I];
                if (V->Loc >= 0) {
                    fprintf (stderr, " v%d: %s%X, %d of %d bytes%s, twin %d\n", I, V->OnStack ? "stack " : "", V->Loc, V->Bytes, V->Size, V->Stay ? ", stays" : "", V->Twin - 1);
                }
            }
        }
        if (Try (F, &Best, 0)) {
            break;
        }
        if (Limit == 0) {
            Error ("'%s': expression too complex for the code generator", F->Name);
            break;
        }
    }
    if (Best.I && (N8_ProgIn || !N8_ProgOut)) {         /* (the first of the three times only asks who calls whom) */
        Registers (F, &Best);
    }
    xfree (F->I);
    F->I = Best.I;
    F->ICount = F->IMax = Best.Count;
    F->EntryM = Best.M;
    F->EntryX = Best.X;
}

void N8_Finish (void)
/* Compile all functions of the file */
{
    Fn* F;
    const SymEntry* E;
    int I;
    Asking = N8_ProgIn && N8_ProgOut;
    if (N8_ProgOut) {
        Info = fopen (N8_ProgOut, "w");
        if (Info == 0) {
            Fatal ("Cannot create '%s'", N8_ProgOut);
        }
        fprintf (Info, "F %s %%data s 0 - 0 0\n", N8_FileName);
        for (I = 0; I < DataRefCount; ++I) {
            fprintf (Info, "T %s\n", DataRefs[I]);
        }
        for (E = GetGlobalSymTab ()->SymHead; E; E = E->NextSym) {
            if ((E->Flags & SC_TYPEMASK) == SC_NONE && (E->Flags & SC_STORAGEMASK) != SC_STATIC && SymIsDef (E) && !IsTypeFunc (E->Type)) {
                fprintf (Info, "G %s\n", E->Name);
            }
        }
    }
    for (F = N8_Fns; F; F = F->Next) {
        if (SymIsOutputFunc (F->Func)) {
            UseLabelPoolFromSegments (F->Seg);
            N8_ProgFn (F);
            N8_Build (F);
        }
    }
    Alone ();
    if (IS_Get (&Optimize)) {
        N8_Inline ();
    }
    for (F = N8_Fns; F; F = F->Next) {
        if (!SymIsOutputFunc (F->Func)) {
            continue;
        }
        UseLabelPoolFromSegments (F->Seg);
        if (N8_DumpTrees) {
            N8_Dump (F, stderr);
        }
        if (Info) {
            FILE* Out = Info;                   /* (its lines come after F's, which are known only at the end) */
            int64_t Size;
            char* Text;
            Info = tmpfile ();
            PutCalls (F);
            Size = ftell (Info);
            rewind (Info);
            Text = xmalloc (Size + 1);
            Size = (int64_t) fread (Text, 1, Size, Info);
            fclose (Info);
            Info = Out;
            N8_Optimize (F);
            Generate (F);
            fprintf (Info, "F %s %s %s%s%s%s%s %d ", N8_FileName, F->Name, F->IsStatic ? "s" : "", F->Variadic ? "v" : "",
                     F->IsMain ? "m" : "", LeavesByAsm (F) ? "a" : "",
                     F->IsStatic || F->Variadic || F->IsMain || LeavesByAsm (F) ? "" : "-", F->RetSize);
            PutSizes (F);
            fprintf (Info, " %d %d\n", F->ZNeed, F->ANeed);
            fwrite (Text, 1, Size, Info);
            xfree (Text);
            if (Asking && !N8_Byte) {
                N8_Votes (F, Info);
            }
            continue;
        }
        N8_Optimize (F);
        Generate (F);
    }
    if (Info) {
        fclose (Info);
    }
    N8_Outline ();
}

static const char* Marker (const char* File)
/* The symbol that a C file defines when it is compiled for this program */
{
    static char Buf[80];
    const char* Base = File;
    const char* T;
    int I;
    for (T = File; *T; ++T) {
        if (*T == '/' || *T == '\\' || *T == ':') {
            Base = T + 1;
        }
    }
    sprintf (Buf, "__N8_%.40s", Base);
    for (I = 0; Buf[I]; ++I) {
        if (strchr ("0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ_abcdefghijklmnopqrstuvwxyz", Buf[I]) == 0) {
            Buf[I] = '_';
        }
    }
    sprintf (Buf + I, "_%08" PRIX32, Mix (Mix (InfoHash, File), GetVersionAsString ()) + N8_ZPSize + 1000 * N8_Byte);
    return Buf;
}

void N8_ProgFrames (void)
/* The two areas are defined in main's file, or in the first C file if main isn't in C.
**
** All C files must be compiled with the same information about the same files, for the same areas, otherwise they do not agree about
** where the variables and arguments are. So the linker checks it: each file defines a symbol with a number made from all of that, and
** main's file needs the symbols of all of them, the others that of main's file.
*/
{
    PFn* M;
    int I, J;
    if (!N8) {
        return;
    }
    if (!N8_Byte) {
        AddTextLine ("\t.forceimport\t__N8NATIVE__");     /* (something must switch to the native mode) */
    }
    if (N8_ProgIn == 0) {
        return;
    }
    M = Known ("main");
    for (I = 0; M == 0 && I < PCount; ++I) {
        if (P[I].Name) {
            M = &P[I];
        }
    }
    AddTextLine ("\t.export\t\t%s: absolute = 1", Marker (N8_FileName));
    if (M && strcmp (M->File, N8_FileName) != 0) {
        AddTextLine ("\t.forceimport\t%s", Marker (M->File));
    }
    for (I = 0; M && strcmp (M->File, N8_FileName) == 0 && I < PCount; ++I) {
        for (J = 0; J < I && !(P[J].Name && strcmp (P[J].File, P[I].File) == 0); ++J) {
        }
        if (J == I && P[I].Name && strcmp (P[I].File, N8_FileName) != 0) {
            AddTextLine ("\t.forceimport\t%s", Marker (P[I].File));
        }
    }
    if (M && strcmp (M->File, N8_FileName) == 0) {
        AddTextLine ("\t.exportzp\tzframe");
        AddTextLine ("\t.export\t\taframe");
        AddTextLine (".segment\t\"ZEROPAGE\": zeropage");
        AddTextLine ("zframe:\t.res\t%d", ZTotal);
        AddTextLine (".segment\t\"BSS\"");
        AddTextLine ("aframe:\t.res\t%d", ATotal + (ATotal == 0));
    } else {
        AddTextLine ("\t.importzp\tzframe");
    }
}

void N8_Output (const SegContext* S)
/* Write a function's code */
{
    Fn* F;
    for (F = N8_Fns; F && F->Seg != S; F = F->Next) {
    }
    if (F == 0 || F->ICount == 0) {
        return;
    }
    if (F->OwnSize) {
        fprintf (OutputFile, ".segment\t\"BSS\"\n\n%s:\n\t.res\t%d,$00\n\n", LocalDataLabelName (F->OwnLabel), F->OwnSize);
    }
    fprintf (OutputFile, ".segment\t\"%s\"\n\n", S->Code->SegName);
    N8_Print (F, OutputFile);
}
