/*****************************************************************************/
/*                                                                           */
/*                                 n816out.c                                 */
/*                                                                           */
/*                 65816, 65C02, 6502: equal code only once                */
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



/* n816out.c - 65816 code generator, part 5b: the same instructions at several places of the file become a routine that is called.
** Only for functions with a --codesize (or #pragma codesize) below 100, for the 8-bit CPUs below 250, and only among those in the same
** segment. See n816.h
*/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* common */
#include "xmalloc.h"

/* cc65 */
#include "codeseg.h"
#include "error.h"
#include "n816.h"
#include "output.h"
#include "segments.h"

#define LONGEST         60              /* instructions of a routine */
#define SHORT           12              /* .. of a loop that stays as it is */
#define LEAST           7               /* 8-bit CPUs: bytes of a routine (shorter ones are only in the way of the longer ones) */
#define LEAST_LOOP      14              /* .. of one called in a loop, with the normal --codesize: the call and the return take 12 cycles */
#define WALL            -1              /* an instruction that is not moved */

typedef struct {
    Fn*             F;
    int             At;                 /* number of the instruction in F */
    int             Id;                 /* the same for the same instructions */
    int             Bytes;
    int             End;                /* RTS or JMP: only as the last one */
    int             Least;              /* a routine that begins here has at least so many bytes */
} Item;

static Item*    It;
static int      Count, Max;
static int*     Order;                  /* the items, sorted by what follows them */
static int*     Class;                  /* the same number for places with the same next N instructions */
static int*     NewClass;
static int      Number = 0;             /* of the routines */
static FILE*    Text = 0;               /* .. what is written of them */

static unsigned Hash (const Ins* P)
{
    unsigned H = P->Op * 31 + P->Mode * 7 + P->M * 3 + P->X * 5 + (unsigned) P->V * 131 + (unsigned) P->L * 17;
    const char* S;
    for (S = P->Sym; S && *S; ++S) {
        H = H * 33 + (unsigned char) *S;
    }
    return H & 0xFFFF;
}

static int Moves (const Ins* P)
/* May it be in a routine? */
{
    if (P->Op == I_LABEL || P->Op == I_ASM || P->Op == I_ADDR || P->Op == I_JMPX || P->Op == I_PHA || P->Op == I_PLA || (P->Op >= I_BRA && P->Op <= I_BVS)) {
        return 0;
    }
    if (P->Op == I_JSR && N8_IsSetjmp (P->Sym)) {
        return 0;                       /* (longjmp would lead into a routine that is over) */
    }
    return P->Sym == 0 || (P->Sym[0] != 'M' && P->Sym[0] != 'L');       /* (names that only the function knows) */
}

static int Wanted (const Fn* F)
{
    return F->ICount && (IS_SMALL (F) || (N8_Byte && !IS_FAST (F)));
}

static char* InLoops (const Fn* F)
/* For each instruction: 1: it is in a loop, 2: in a very short one: the calls would take longer than all the rest there */
{
    int I, J;
    char* Short = xmalloc (F->ICount + 1);
    memset (Short, 0, F->ICount + 1);
    for (I = 0; I < F->ICount; ++I) {
        if (F->I[I].Op >= I_BRA && F->I[I].Op <= I_BVS) {
            for (J = I; J >= 0 && !(F->I[J].Op == I_LABEL && F->I[J].L == F->I[I].L); --J) {
            }
            if (J >= 0) {
                int K, Kind = I - J <= SHORT ? 2 : 1;
                for (K = J; K <= I; ++K) {
                    if (Short[K] < Kind) {
                        Short[K] = Kind;
                    }
                }
            }
        }
    }
    return Short;
}

static void Collect (const char* Segment)
{
    static int Table[0x10000];
    int* Next;
    char* Short;
    Fn* F;
    int I;
    Count = 0;
    memset (Table, 0xFF, sizeof (Table));
    for (F = N8_Fns; F; F = F->Next) {
        if (!Wanted (F) || strcmp (F->Seg->Code->SegName, Segment) != 0) {
            continue;
        }
        if (Count + F->ICount + 1 > Max) {
            Max = 2 * Max + F->ICount + 1;
            It = xrealloc (It, Max * sizeof (Item));
        }
        Short = InLoops (F);
        for (I = 0; I <= F->ICount; ++I) {
            Item* T = &It[Count++];
            T->F = F;
            T->At = I;
            T->Id = I < F->ICount && Short[I] < 2 && Moves (&F->I[I]) ? 0 : WALL;
            T->Bytes = I < F->ICount ? N8_Length (&F->I[I]) : 0;
            T->Least = !N8_Byte ? 0 : Short[I] && !IS_SMALL (F) ? LEAST_LOOP : LEAST;
            T->End = I < F->ICount && (F->I[I].Op == I_RTS || F->I[I].Op == I_JMP);
        }
        xfree (Short);
    }
    Next = xmalloc ((Count + 1) * sizeof (int));
    for (I = 0; I < Count; ++I) {
        if (It[I].Id != WALL) {
            const Ins* P = &It[I].F->I[It[I].At];
            unsigned H = Hash (P);
            int J;
            for (J = Table[H]; J >= 0 && !N8_SameIns (P, &It[J].F->I[It[J].At]); J = Next[J]) {
            }
            It[I].Id = J >= 0 ? It[J].Id : I;
            if (J < 0) {
                Next[I] = Table[H];
                Table[H] = I;
            }
        }
    }
    xfree (Next);
}

typedef struct {
    int             N;                  /* instructions */
    int*            At;                 /* where they are */
    int             AtCount;
    int             Gain;
} Same;

static Same*    Sames;
static int      SameCount, SameMax;

static int GainOf (int First, int N, int Times)
/* Bytes that a routine saves */
{
    int I, Bytes = 0;
    const Item* Last = &It[First + N - 1];
    for (I = 0; I < N; ++I) {
        Bytes += It[First + I].Bytes;
    }
    return Times * (Bytes - 3) - Bytes - (!Last->End && Last->F->I[Last->At].Op != I_JSR);
}

static int Apart (int* At, int AtCount, int N, const char* Taken)
/* Those of the places that are still there and do not overlap. (They are sorted) */
{
    int I, J, K = 0, End = -1, Bytes = 0;
    for (I = 0; I < N; ++I) {
        Bytes += It[At[0] + I].Bytes;
    }
    for (I = 0; I < AtCount; ++I) {
        if (At[I] < End || Bytes < It[At[I]].Least) {
            continue;
        }
        for (J = 0; J < N && !(Taken && Taken[At[I] + J]); ++J) {
        }
        if (J == N) {
            At[K++] = At[I];
            End = At[I] + N;
        }
    }
    return K;
}

static int ByClass (const void* A, const void* B)
{
    int X = *(const int*) A, Y = *(const int*) B;
    return Class[X] != Class[Y] ? (Class[X] < Class[Y] ? -1 : 1) : X - Y;
}

static int ByGain (const void* A, const void* B)
{
    const Same* X = A;
    const Same* Y = B;
    /* (never 0: the order must not depend on the qsort of the C library) */
    return X->Gain != Y->Gain ? Y->Gain - X->Gain : X->At[0] != Y->At[0] ? X->At[0] - Y->At[0] : X->N - Y->N;
}

static void Search (void)
/* All sequences that are there more than once */
{
    int N, I, J, OrderCount = 0;
    SameCount = 0;
    Order = xmalloc ((Count + 1) * sizeof (int));
    Class = xmalloc ((Count + 1) * sizeof (int));
    NewClass = xmalloc ((Count + 1) * sizeof (int));
    for (I = 0; I < Count; ++I) {
        Class[I] = It[I].Id;
        if (It[I].Id != WALL) {
            Order[OrderCount++] = I;
        }
    }
    for (N = 1; N <= LONGEST && OrderCount > 0; ++N) {
        int Kept = 0, Classes = 0;
        qsort (Order, OrderCount, sizeof (int), ByClass);
        for (I = 0; I < OrderCount; I = J) {
            for (J = I + 1; J < OrderCount && Class[Order[J]] == Class[Order[I]]; ++J) {
            }
            if (J - I > 1) {
                if (N > 1) {
                    int* At = xmalloc ((J - I) * sizeof (int));
                    int K, Gain;
                    memcpy (At, Order + I, (J - I) * sizeof (int));
                    K = Apart (At, J - I, N, 0);
                    Gain = K > 1 ? GainOf (At[0], N, K) : 0;
                    if (Gain > 1) {
                        if (SameCount == SameMax) {
                            SameMax = SameMax ? 2 * SameMax : 256;
                            Sames = xrealloc (Sames, SameMax * sizeof (Same));
                        }
                        Sames[SameCount].N = N;
                        Sames[SameCount].At = At;
                        Sames[SameCount].AtCount = K;
                        Sames[SameCount++].Gain = Gain;
                    } else {
                        xfree (At);
                    }
                }
                memmove (Order + Kept, Order + I, (J - I) * sizeof (int));
                for (; I < J; ++I) {
                    NewClass[Order[Kept++]] = Classes;
                }
                ++Classes;
            }
        }
        /* one instruction more: a pair (what they have in common, the next one) */
        OrderCount = 0;
        for (I = 0; I < Kept; ++I) {
            int At = Order[I];
            if (!It[At + N - 1].End && It[At + N].Id != WALL) {
                Order[OrderCount++] = At;
            }
        }
        {
            /* (the numbers: sorted by the class so far, then by the next instruction) */
            for (I = 0; I < OrderCount; ++I) {
                Class[Order[I]] = It[Order[I] + N].Id;
            }
            for (I = 0; I < OrderCount; I = J) {
                int K, C = NewClass[Order[I]];
                for (J = I + 1; J < OrderCount && NewClass[Order[J]] == C; ++J) {
                }
                qsort (Order + I, J - I, sizeof (int), ByClass);
                (void) K;
            }
            for (N = N, I = 0, J = -1; I < OrderCount; ++I) {
                if (I == 0 || NewClass[Order[I]] != NewClass[Order[I - 1]] || It[Order[I] + N].Id != It[Order[I - 1] + N].Id) {
                    ++J;
                }
                Class[Order[I]] = J;
            }
        }
    }
    xfree (Order);
    xfree (Class);
    xfree (NewClass);
}

static void Write (const char* Segment, const char* Name, const Ins* First, int N, int Return)
{
    Fn R;
    if (Text == 0 && (Text = tmpfile ()) == 0) {
        Fatal ("Cannot create a temporary file");
    }
    memset (&R, 0, sizeof (R));
    R.I = xmalloc ((N + 1) * sizeof (Ins));
    memcpy (R.I, First, N * sizeof (Ins));
    R.ICount = N;
    R.EntryM = First->M == 2 ? 2 : 1;
    R.EntryX = First->X == 2 ? 2 : 1;
    if (Return && First[N - 1].Op == I_JSR) {
        R.I[N - 1].Op = I_JMP;
    } else if (Return) {
        R.I[N] = First[N - 1];
        R.I[N].Op = I_RTS;
        R.I[N].Mode = AM_NONE;
        R.I[N].Sym = 0;
        R.I[N].V = 0;
        ++R.ICount;
        if (First[N - 1].Op == I_REP || First[N - 1].Op == I_SEP) {     /* (the sizes behind it) */
            int Size = First[N - 1].Op == I_REP ? 2 : 1;
            if (First[N - 1].V & 0x20) { R.I[N].M = Size; }
            if (First[N - 1].V & 0x10) { R.I[N].X = Size; }
        }
    }
    fprintf (Text, ".segment\t\"%s\"\n%s:\n", Segment, Name);
    N8_Print (&R, Text);
    xfree (R.I);
}

void N8_OutputRoutines (void)
/* Behind the data of the file: the assembler must know by then what is in the zero page */
{
    int C;
    if (Text) {
        rewind (Text);
        while ((C = getc (Text)) != EOF) {
            WriteOutput ("%c", C);
        }
        fclose (Text);
        Text = 0;
    }
}

static int Replace (const char* Segment)
/* Returns 1 if there is something new */
{
    int I, J, K, Any = 0;
    char* Taken = xmalloc (Count + 1);
    memset (Taken, 0, Count + 1);
    if (SameCount) {
        qsort (Sames, SameCount, sizeof (Same), ByGain);
    }
    for (I = 0; I < SameCount; ++I) {
        Same* S = &Sames[I];
        const Ins* First;
        char Name[20];
        int End;
        K = Apart (S->At, S->AtCount, S->N, Taken);
        if (K < 2 || GainOf (S->At[0], S->N, K) < 2) {
            continue;
        }
        First = &It[S->At[0]].F->I[It[S->At[0]].At];
        End = It[S->At[0] + S->N - 1].End;
        sprintf (Name, "N8S%04X", ++Number);
        Write (Segment, Name, First, S->N, !End);
        for (J = 0; J < K; ++J) {
            Item* T = &It[S->At[J]];
            Ins* P = &T->F->I[T->At];
            Ins New = *P;
            int M;
            New.Op = End ? I_JMP : I_JSR;
            New.Mode = AM_MEM;
            New.Sym = xstrdup (Name);
            New.V = 0;
            New.L = 0;
            New.Zp = 0;
            for (M = 0; M < S->N; ++M) {
                Taken[S->At[J] + M] = 1;
                P[M].Op = I_LABEL;
                P[M].L = -1;                            /* (gone) */
            }
            *P = New;
        }
        Any = 1;
    }
    xfree (Taken);
    return Any;
}

void N8_Outline (void)
/* The instructions of all functions are there */
{
    static char Done[64][64];
    int DoneCount = 0, I, J;
    Fn* F;
    for (F = N8_Fns; F; F = F->Next) {
        const char* Segment;
        if (!Wanted (F)) {
            continue;
        }
        Segment = F->Seg->Code->SegName;
        for (I = 0; I < DoneCount && strcmp (Done[I], Segment) != 0; ++I) {
        }
        if (I < DoneCount || DoneCount == 64 || strlen (Segment) > 63) {
            continue;
        }
        strcpy (Done[DoneCount++], Segment);
        Collect (Segment);
        Search ();
        Replace (Segment);
        for (I = 0; I < SameCount; ++I) {
            xfree (Sames[I].At);
        }
    }
    for (F = N8_Fns; F; F = F->Next) {
        if (Wanted (F)) {
            for (I = J = 0; I < F->ICount; ++I) {
                if (F->I[I].Op != I_LABEL || F->I[I].L != -1) {
                    F->I[J++] = F->I[I];
                }
            }
            F->ICount = J;
            N8_Reach (F);
        }
    }
}
