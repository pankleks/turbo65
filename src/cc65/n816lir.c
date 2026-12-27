/*****************************************************************************/
/*                                                                           */
/*                                 n816lir.c                                 */
/*                                                                           */
/*              65816 code generator: the finished instructions              */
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



/* n816lir.c - 65816 code generator, part 5: the finished instructions: shorter, with the sizes of the registers, as text. n816.h */

#include <stdlib.h>
#include <string.h>

/* common */
#include "check.h"
#include "cpu.h"
#include "xmalloc.h"

/* cc65 */
#include "asmlabel.h"
#include "error.h"
#include "segments.h"
#include "codeseg.h"
#include "n816.h"

static Fn* F;                           /* the function in work */

/*****************************************************************************/
/*                                  helpers                                  */
/*****************************************************************************/

static int IsBranch (const Ins* I)
{
    return I->Op >= I_BRA && I->Op <= I_BVS;
}

static int IsEnd (const Ins* I)
/* Does the code not go on behind it? */
{
    return I->Op == I_BRA || I->Op == I_RTS || I->Op == I_JMP || I->Op == I_JMPX;
}

static iop_t InverseBranch (iop_t Op)
{
    switch (Op) {
        case I_BEQ: return I_BNE;
        case I_BNE: return I_BEQ;
        case I_BCC: return I_BCS;
        case I_BCS: return I_BCC;
        case I_BMI: return I_BPL;
        case I_BPL: return I_BMI;
        case I_BVC: return I_BVS;
        default:    return I_BVC;
    }
}

static void Insert (int At, Ins New)
{
    if (F->ICount == F->IMax) {
        F->IMax = 2 * F->IMax + 16;
        F->I = xrealloc (F->I, F->IMax * sizeof (Ins));
    }
    memmove (F->I + At + 1, F->I + At, (F->ICount - At) * sizeof (Ins));
    F->I[At] = New;
    ++F->ICount;
}

#define DELETED 255

static void Compact (void)
{
    int I, N = 0;
    for (I = 0; I < F->ICount; ++I) {
        if (F->I[I].Op != DELETED) {
            F->I[N++] = F->I[I];
        }
    }
    F->ICount = N;
}

static int* LabelPos;                   /* instruction of each label */

static void FindLabels (void)
{
    int I;
    if (LabelPos == 0) {
        LabelPos = xmalloc (0x10000 * sizeof (int));
    }
    for (I = 0; I < F->ICount; ++I) {
        if (F->I[I].Op == I_LABEL) {
            LabelPos[F->I[I].L & 0xFFFF] = I;
        }
    }
}

static int Target (int L)
/* Where a jump to the label really ends */
{
    int N, I;
    for (N = 0; N < 20; ++N) {
        I = LabelPos[L & 0xFFFF];
        while (I < F->ICount && F->I[I].Op == I_LABEL) {
            ++I;
        }
        if (I < F->ICount && F->I[I].Op == I_BRA && F->I[I].L != L) {
            L = F->I[I].L;
        } else {
            break;
        }
    }
    /* of several labels at one place the first one */
    I = LabelPos[L & 0xFFFF];
    while (I > 0 && F->I[I - 1].Op == I_LABEL) {
        --I;
    }
    return F->I[I].L;
}

static int UsesLabel (const Ins* I)
{
    return IsBranch (I) || I->Op == I_ADDR || I->Op == I_JMPX;
}

static int Jumps (void)
/* Jumps to jumps, to the next instruction, code that is never reached, labels no one uses */
{
    static unsigned char Used[0x10000];
    int I, J, Change = 0, Dead = 0;
    FindLabels ();
    memset (Used, 0, sizeof (Used));
    for (I = 0; I < F->ICount; ++I) {
        Ins* P = &F->I[I];
        if (P->Op == I_LABEL) {
            Dead = 0;
            continue;
        }
        if (Dead && P->Op != I_ADDR) {
            P->Op = DELETED;
            Change = 1;
            continue;
        }
        if (IsBranch (P) || P->Op == I_ADDR) {
            int L = Target (P->L);
            if (L != P->L) {
                P->L = L;
                Change = 1;
            }
        }
        if (IsEnd (P)) {
            Dead = 1;
        }
    }
    Compact ();
    FindLabels ();
    for (I = 0; I < F->ICount; ++I) {
        Ins* P = &F->I[I];
        if (IsBranch (P)) {
            for (J = I + 1; J < F->ICount && F->I[J].Op == I_LABEL; ++J) {
                if (F->I[J].L == P->L) {
                    P->Op = DELETED;
                    Change = 1;
                    break;
                }
            }
            if (P->Op == DELETED) {
                continue;
            }
            /* a branch around a jump */
            if (P->Op != I_BRA && I + 1 < F->ICount && F->I[I + 1].Op == I_BRA) {
                for (J = I + 2; J < F->ICount && F->I[J].Op == I_LABEL; ++J) {
                    if (F->I[J].L == P->L) {
                        P->Op = InverseBranch (P->Op);
                        P->L = F->I[I + 1].L;
                        F->I[I + 1].Op = DELETED;
                        Change = 1;
                        break;
                    }
                }
            }
            /* a jump to a return */
            if (P->Op == I_BRA) {
                J = LabelPos[P->L & 0xFFFF];
                while (J < F->ICount && F->I[J].Op == I_LABEL) {
                    ++J;
                }
                if (J < F->ICount && F->I[J].Op == I_RTS) {
                    int L = P->L;
                    *P = F->I[J];
                    (void) L;
                    Change = 1;
                    continue;
                }
            }
        }
        if (UsesLabel (P)) {
            Used[P->L & 0xFFFF] = 1;
        }
    }
    for (I = 0; I < F->ICount; ++I) {
        if (F->I[I].Op == I_LABEL && !Used[F->I[I].L & 0xFFFF]) {
            F->I[I].Op = DELETED;
            Change = 1;
        }
    }
    Compact ();
    return Change;
}

static int Same (const Ins* A, const Ins* B)
{
    return A->Op == B->Op && A->Mode == B->Mode && A->M == B->M && A->X == B->X && A->MOut == B->MOut && A->XOut == B->XOut &&
           A->V == B->V && A->L == B->L && A->Vol == B->Vol && A->Args == B->Args &&
           (A->Sym == B->Sym || (A->Sym && B->Sym && strcmp (A->Sym, B->Sym) == 0));
}

static int Length (const Ins* I, int M16)
/* Bytes of the instruction, without the size of far branches */
{
    switch (I->Op) {
        case I_LABEL:   return 0;
        case I_ZX:      return 2 + M16;
        case I_ASM:     return 3;
        case I_ADDR:    return 2;
        case I_JMPX:    return N8_Byte && !N8_CMOS ? 9 : 3;
        case I_BRA:     return N8_Byte && !N8_CMOS ? 3 : 2;
        case I_JSR: case I_JMP: case I_MVN: return 3;
        case I_REP: case I_SEP: return 2;
        default:        break;
    }
    if (IsBranch (I)) {
        return 2;
    }
    switch (I->Mode) {
        case AM_NONE: case AM_ACC:
            return 1;
        case AM_IMM:
            if (I->Op == I_LDX || I->Op == I_LDY || I->Op == I_CPX || I->Op == I_CPY) {
                return I->X == 1 ? 2 : 3;
            }
            return I->M == 1 ? 2 : I->M == 2 ? 3 : 2 + M16;
        case AM_IND: case AM_INDY:
            return 2;
        case AM_Y:
            return I->Zp && (!N8_Byte || I->Op == I_LDX) ? 2 : 3;
        case AM_X:
            return I->Zp && I->V >= 0 ? 2 : 3;
        default:
            return I->Zp ? 2 : 3;
    }
}

static int CommonTail (int A, int B, int* Bytes)
/* How many instructions before A and before B are the same? */
{
    int N = 0;
    *Bytes = 0;
    while (A - N - 1 >= 0 && B - N - 1 >= 0) {
        const Ins* X = &F->I[A - N - 1];
        const Ins* Y = &F->I[B - N - 1];
        if (A - N - 1 == B || B - N - 1 == A || !Same (X, Y) || X->Op == I_LABEL || X->Op == I_ADDR || X->Op == I_JMPX || IsEnd (X) ||
            X->Op == I_ZX || IsBranch (X) || X->Op == I_ASM) {
            break;
        }
        *Bytes += Length (X, 1);
        ++N;
    }
    /* what follows uses the flags or the carry of the first one? then it must be complete: it is, only whole ends are shared */
    return N;
}

static int CrossJump (void)
/* The same instructions at the ends of two ways: only once */
{
    int I, J, Best = 0, BI = 0, BJ = 0, BN = 0;
    if (F->ICount > 6000) {
        return 0;
    }
    FindLabels ();
    for (I = 0; I < F->ICount; ++I) {
        const Ins* P = &F->I[I];
        if (P->Op == I_BRA) {
            int Bytes, N, L = LabelPos[P->L & 0xFFFF];
            /* the way that falls into the label */
            J = L;
            while (J > 0 && F->I[J - 1].Op == I_LABEL) {
                --J;
            }
            if (J > 0 && !IsEnd (&F->I[J - 1]) && F->I[J - 1].Op != I_ADDR) {
                N = CommonTail (I, J, &Bytes);
                if (N && Bytes >= 2 && Bytes > Best) {
                    Best = Bytes; BI = I; BJ = J; BN = N;
                }
            }
            for (J = 0; J < I; ++J) {
                if (F->I[J].Op == I_BRA && F->I[J].L == P->L) {
                    N = CommonTail (I, J, &Bytes);
                    if (N && Bytes >= 2 && Bytes > Best) {
                        Best = Bytes; BI = I; BJ = J; BN = N;
                    }
                }
            }
        } else if (P->Op == I_RTS || P->Op == I_JMP) {
            for (J = 0; J < I; ++J) {
                int Bytes, N;
                if (Same (&F->I[J], P)) {
                    N = CommonTail (I, J, &Bytes);
                    Bytes += P->Op == I_JMP ? 1 : -1;
                    if (Bytes > 0 && Bytes > Best) {
                        Best = Bytes; BI = I; BJ = J; BN = N;
                    }
                }
            }
        }
    }
    if (Best == 0) {
        return 0;
    }
    {
        Ins L;
        int K;
        memset (&L, 0, sizeof (L));
        L.Op = I_LABEL;
        L.L = N8_NewLabel ();
        for (K = 1; K <= BN; ++K) {                     /* (what is left must be right for both ways) */
            Ins* Left = &F->I[BJ - K];
            int C0 = F->I[BI - K].C0;
            Left->C0 = Left->Op == I_JSR ? Left->C0 || C0 : Left->C0 && C0;
        }
        for (K = BI - BN; K <= BI; ++K) {
            F->I[K].Op = DELETED;
        }
        memset (&F->I[BI], 0, sizeof (Ins));
        F->I[BI].Op = I_BRA;
        F->I[BI].L = L.L;
        Insert (BJ - BN, L);
        Compact ();
    }
    return 1;
}

static void TailCalls (void)
{
    int I, J;
    for (I = 0; I + 1 < F->ICount; ++I) {
        Ins* P = &F->I[I];
        if (P->Op != I_JSR) {
            continue;
        }
        for (J = I + 1; J < F->ICount && F->I[J].Op == I_LABEL; ++J) {
        }
        if (J < F->ICount && F->I[J].Op == I_RTS && (F->I[J].M == 0 || F->I[J].M == P->MOut) && (F->I[J].X == 0 || F->I[J].X == P->XOut)) {
            P->Op = I_JMP;
            if (J == I + 1) {
                F->I[J].Op = DELETED;
                ++I;
            }
        }
    }
    Compact ();
}

/*****************************************************************************/
/*                      stores and loads that no one needs                   */
/*****************************************************************************/

/* What is alive is a set of bits: these, then a bit for each byte of the scratch bytes and of the function's own variables */
#define L_AL    0
#define L_AH    1
#define L_X     2
#define L_Y     3
#define L_NZ    4
#define L_C     5                       /* (and V) */
#define L_XW    6                       /* X with 16 bits */
#define L_YW    7
#define L_SCR   8
#define L_VAR   (L_SCR + SCRATCH_SIZE)
#define L_WORDS 16
#define L_BITS  (32 * L_WORDS)

typedef struct { unsigned B[L_WORDS]; } Bits;

static struct { int Loc, First; unsigned char Known[1024]; } Area[3];   /* zframe, aframe, own memory: which bytes are registers */
static char OwnName[40];

static void Areas (void)
{
    static const int Kind[3] = { LOC_ZP, LOC_ABS, LOC_OWN };
    int K, I, J, Next = L_VAR;
    const Sym8* S;
    sprintf (OwnName, "%.30s", LocalDataLabelName (F->OwnLabel));
    for (K = 0; K < 3; ++K) {
        int Base = K == 0 ? F->ZBase : K == 1 ? F->ABase : 0;
        int Size = K == 0 ? F->ZSize : K == 1 ? F->ASize : F->OwnSize;
        int Top = 0;
        Area[K].Loc = Base;
        Area[K].First = Next;
        memset (Area[K].Known, 0, sizeof (Area[K].Known));
        for (I = 0; I < F->VCount; ++I) {
            const VReg* V = &F->V[I];
            if (V->Loc < 0 || V->OnStack || LOC_KIND (V->Loc) != Kind[K]) {
                continue;
            }
            for (J = LOC_OFFS (V->Loc) - Base; J < LOC_OFFS (V->Loc) - Base + N8_ROOM (V); ++J) {
                if (J >= 0 && J < Size && J < 1024 && Next + J < L_BITS) {
                    Area[K].Known[J] = 1;
                    Top = J + 1 > Top ? J + 1 : Top;
                }
            }
        }
        for (S = F->Locals; S; S = S->Next) {
            if (S->Taken && !S->OnStack && S->Loc >= 0 && LOC_KIND (S->Loc) == Kind[K]) {
                for (J = LOC_OFFS (S->Loc) - Base; J < LOC_OFFS (S->Loc) - Base + S->Size; ++J) {
                    if (J >= 0 && J < 1024) {
                        Area[K].Known[J] = 0;
                    }
                }
            }
        }
        for (J = 0; F->Rec == REC_CALLS && J < F->ArgSize && J < 1024; ++J) {
            Area[K].Known[J] = 0;       /* the arguments of functions that may come back here: they read them */
        }
        Next += Top;
    }
}

static int BitOf (const Ins* P, int Off)
/* The bit of the byte that the operand names, -1: not one of these */
{
    static const struct { const char* Name; int At; } Names[] = {
        { "sreg", 0 }, { "regsave+2", 4 }, { "regsave", 2 }, { "ptr1", 6 }, { "ptr2", 8 }, { "ptr3", 10 }, { "ptr4", 12 }, { "tmp1", 14 },
        { "tmp3", 16 }
    };
    int I, K;
    int64_t V;
    if (P->Sym == 0 || P->Mode == AM_IMM) {
        return -1;
    }
    if (P->Sym[0] == '_') {             /* (a name of the program: most of them) */
        return -1;
    }
    for (I = 0; I < 9; ++I) {
        if (P->Sym[0] == Names[I].Name[0] && strcmp (P->Sym, Names[I].Name) == 0) {
            V = Names[I].At + P->V + Off;
            return V >= 0 && V < SCRATCH_SIZE ? L_SCR + (int) V : -1;
        }
    }
    K = strcmp (P->Sym, "zframe") == 0 ? 0 : strcmp (P->Sym, "aframe") == 0 ? 1 : F->OwnSize && strcmp (P->Sym, OwnName) == 0 ? 2 : -1;
    if (K < 0) {
        return -1;
    }
    V = P->V + Off - Area[K].Loc;
    return V >= 0 && V < 1024 && Area[K].Known[V] ? Area[K].First + (int) V : -1;
}

#define ON(S, n)        ((S)->B[(n) / 32] |= 1u << ((n) % 32))
#define OFF(S, n)       ((S)->B[(n) / 32] &= ~(1u << ((n) % 32)))
#define HAS(S, n)       ((S)->B[(n) / 32] >> ((n) % 32) & 1u)

static void UseMem (Bits* L, const Ins* P, int Bytes)
{
    int I;
    for (I = 0; I < Bytes; ++I) {
        int N = BitOf (P, I);
        if (N >= 0) {
            ON (L, N);
        }
    }
}

static void AllScratch (Bits* L, int Set)
{
    int I;
    for (I = L_SCR; I < L_VAR; ++I) {
        if (Set) { ON (L, I); } else { OFF (L, I); }
    }
}

/* what a routine of the library reads (8-bit CPUs). It leaves all variables of the program as they are, but those in ptr3 to tmp4 */
#define R_A     1
#define R_X     2
#define R_Y     4
#define R_SREG  8
#define R_P34   16                      /* ptr3, ptr4 */
#define R_P12   32                      /* ptr1, ptr2 */

static int RoutineReads (const char* Name)
/* -1: it is a function of the program */
{
    static const struct { const char* Name; int Reads; } R[] = {
        { "pusha", R_A }, { "pusha0", R_A }, { "pushax", R_A | R_X }, { "pusheax", R_A | R_X | R_SREG }, { "incsp1", 0 }, { "incsp2", 0 },
        { "decsp1", 0 }, { "decsp2", 0 }, { "addysp", R_Y }, { "subysp", R_Y }, { "enter", R_Y }, { "leave", 0 }, { "leavey", R_Y }
    };
    unsigned I;
    if (Name[0] == '_') {
        return -1;
    }
    if (strncmp (Name, "n8b", 3) == 0) {
        return Name[3] == 'l' ? R_P34 | R_P12 : R_P34;
    }
    for (I = 0; I < sizeof (R) / sizeof (R[0]); ++I) {
        if (strcmp (Name, R[I].Name) == 0) {
            return R[I].Reads;
        }
    }
    return -1;
}

static void AtReturn (Bits* L)
/* The result is alive */
{
    memset (L, 0, sizeof (Bits));
    if (F->RetSize) { ON (L, L_AL); }
    if (F->RetSize > 1 || (F->RetSize == 1 && !F->Fast)) { ON (L, L_X); }       /* (a char comes as an int) */
    if (F->RetSize == 4) { ON (L, L_SCR); ON (L, L_SCR + 1); }
}

static void TransferCall (const Ins* P, Bits* L)
/* 8-bit CPUs: JSR and JMP */
{
    int I, Reads = RoutineReads (P->Sym);
    if (Reads < 0) {
        int Last = P->Args & 7;
        if (P->Op == I_JMP) {
            memset (L, 0, sizeof (Bits));
        }
        AllScratch (L, 0);
        L->B[0] &= ~255u;
        Reads = (Last ? R_A : 0) | (Last > 1 ? R_X : 0) | (Last > 2 ? R_SREG : 0) | (P->Args & 8 ? R_Y : 0);
    } else if (P->Op == I_JMP) {
        AtReturn (L);
    }
    if (Reads & R_A) { ON (L, L_AL); }
    if (Reads & R_X) { ON (L, L_X); }
    if (Reads & R_Y) { ON (L, L_Y); }
    for (I = 0; I < 4; ++I) {
        if (Reads & R_SREG && I < 2) { ON (L, L_SCR + I); }
        if (Reads & R_P12) { ON (L, L_SCR + 6 + I); }
        if (Reads & R_P34) { ON (L, L_SCR + 10 + I); }
    }
}

static int Transfer (const Ins* P, Bits* L)
/* From what is alive behind the instruction to what is alive before it. Returns 1 if the instruction does nothing that is needed */
{
    int Mem = P->Mode != AM_NONE && P->Mode != AM_ACC && P->Mode != AM_IMM;
    int Def = 0, Use = 0;               /* bits L_AL ... L_C */
    int I;
#define A_   (1 << L_AL | (P->M == 1 || P->LowOnly ? 0 : 1 << L_AH))
/* with 8 bits (perhaps, if M is 0) the high byte stays */
#define DA_  (1 << L_AL | ((P->M == 2 && !P->LowOnly) || (P->M == 0 && P->HighAny) ? 1 << L_AH : 0))
#define X_   (1 << L_X | 1 << L_XW)
#define Y_   (1 << L_Y | 1 << L_YW)
#define NZ_  (1 << L_NZ)
#define C_   (1 << L_C)
    switch (P->Op) {
        case I_LABEL: case I_ADDR: case I_BRA:
            return 0;
        case I_ZX:
            if (P->M == 2) { OFF (L, L_AH); }           /* (with 8 bits it leaves the high byte as it is) */
            ON (L, L_AL); ON (L, L_NZ);
            return 0;
        case I_ASM:
            for (I = 0; I < L_VAR; ++I) {
                ON (L, I);
            }
            return 0;
        case I_BEQ: case I_BNE: case I_BMI: case I_BPL:
            ON (L, L_NZ);
            return 0;
        case I_BCC: case I_BCS: case I_BVC: case I_BVS:
            ON (L, L_C);
            return 0;
        case I_JMPX:
            ON (L, L_X);
            return 0;
        case I_RTS:
        case I_JMP:
        case I_JSR:
            if (N8_Byte) {
                if (P->Op == I_RTS) { AtReturn (L); } else { TransferCall (P, L); }
                return 0;
            }
            if (P->Op == I_RTS || (P->Op == I_JMP && P->Sym[0] == 'n')) {
                memset (L, 0, sizeof (Bits));
                if (!F->Fast && F->RetSize == 4) {
                    ON (L, L_SCR); ON (L, L_SCR + 1);
                }
                if (P->Op == I_RTS) {
                    if (F->RetSize) { ON (L, L_AL); }
                    if (F->RetSize > 1) { ON (L, L_AH); ON (L, L_X); }
                    if (F->Fast && F->RetSize == 4) { ON (L, L_XW); }
                    return 0;
                }
            } else if (P->Sym[0] == 'n' && P->Sym[1] == '8') {          /* a routine: what it changes is not noted */
                if (P->Sym[2] == 'l') {
                    AllScratch (L, 1);
                }
            } else {
                if (P->Op == I_JMP) {
                    memset (L, 0, sizeof (Bits));
                }
                AllScratch (L, 0);
                OFF (L, L_NZ); OFF (L, L_C); OFF (L, L_XW); OFF (L, L_YW);
                if (P->C0) {
                    ON (L, L_SCR); ON (L, L_SCR + 1);
                }
            }
            ON (L, L_AL); ON (L, L_X); ON (L, L_Y);
            if (P->M == 1 && !P->WideArg && !(P->Sym[0] == 'n' && P->Sym[1] == '8')) {
                OFF (L, L_AH);                                          /* a C function that takes A with 8 bits */
            } else {
                ON (L, L_AH);
            }
            if (P->X == 2) {
                ON (L, L_XW); ON (L, L_YW);
            }
            return 0;
        case I_LDA:             Def = DA_ | NZ_; break;
        case I_LDX:             Def = X_ | NZ_; break;
        case I_LDY:             Def = Y_ | NZ_; break;
        case I_STA:             Use = A_; break;
        case I_STX:             Use = X_; break;
        case I_STY:             Use = Y_; break;
        case I_STZ:             break;
        case I_ADC: case I_SBC: Use = A_ | C_; Def = DA_ | NZ_ | C_; break;
        case I_AND:
            Use = P->Mode == AM_IMM && P->Sym == 0 && P->V >= 0 && P->V <= 0xFF ? 1 << L_AL : A_;
            Def = DA_ | NZ_;
            break;
        case I_ORA: case I_EOR: Use = A_; Def = DA_ | NZ_; break;
        case I_CMP:             Use = A_; Def = NZ_ | C_; break;
        case I_CPX:             Use = X_; Def = NZ_ | C_; break;
        case I_CPY:             Use = Y_; Def = NZ_ | C_; break;
        case I_BIT:             Use = P->Mode == AM_IMM && P->V >= 0 && P->V <= 0xFF ? 1 << L_AL : A_; Def = NZ_; break;
        case I_INC: case I_DEC: Def = Mem ? NZ_ : DA_ | NZ_; Use = Mem ? 0 : A_; break;
        case I_ASL: case I_LSR: Def = Mem ? NZ_ | C_ : DA_ | NZ_ | C_; Use = Mem ? 0 : A_; break;
        case I_ROL: case I_ROR: Def = Mem ? NZ_ | C_ : DA_ | NZ_ | C_; Use = C_ | (Mem ? 0 : A_); break;
        case I_TSB: case I_TRB: Use = A_; Def = NZ_; break;
        case I_INX: case I_DEX: Use = X_; Def = X_ | NZ_; break;
        case I_INY: case I_DEY: Use = Y_; Def = Y_ | NZ_; break;
        case I_TAX:             Use = 1 << L_AL | (P->X != 1 ? 1 << L_AH : 0); Def = X_ | NZ_; break;
        case I_TAY:             Use = 1 << L_AL | (P->X != 1 ? 1 << L_AH : 0); Def = Y_ | NZ_; break;
        case I_TXA:             Use = X_; Def = DA_ | NZ_; break;
        case I_TYA:             Use = Y_; Def = DA_ | NZ_; break;
        case I_TXY:             Use = X_; Def = Y_ | NZ_; break;
        case I_TYX:             Use = Y_; Def = X_ | NZ_; break;
        case I_TDC:             Def = 1 << L_AL | 1 << L_AH | NZ_; break;
        case I_XBA:             Use = 1 << L_AL | 1 << L_AH; Def = Use | NZ_; break;
        case I_CLC: case I_SEC: Def = C_; break;
        case I_PHA:
            ON (L, L_AL);
            return 0;
        case I_PLA:                     /* (never without the other one) */
            L->B[0] &= ~(unsigned) (DA_ | NZ_);
            return 0;
        case I_MVN:
            ON (L, L_AL); ON (L, L_AH); ON (L, L_X); ON (L, L_Y); ON (L, L_XW); ON (L, L_YW);
            return 0;
        default:
            for (I = 0; I < L_VAR; ++I) {
                ON (L, I);
            }
            return 0;
    }
    /* is anything of it needed? */
    if (!P->Vol && P->Op != I_TSB && P->Op != I_TRB) {
        int Needed = (L->B[0] & Def & 255 & ~(P->Op == I_AND && P->Mode == AM_IMM && P->Sym == 0 && (P->V & 0xFF) == 0xFF ? 1 << L_AL : 0)) != 0;
        int Writes = P->Op == I_STA || P->Op == I_STX || P->Op == I_STY || P->Op == I_STZ ||
                     (Mem && (P->Op == I_INC || P->Op == I_DEC || (P->Op >= I_ASL && P->Op <= I_ROR)));
        if (Writes && !Needed) {
            int W = P->Op == I_STX || P->Op == I_STY ? P->X : P->LowOnly ? 1 : P->M;
            int N0 = P->Mode == AM_MEM ? BitOf (P, 0) : -1;
            int N1 = P->Mode == AM_MEM ? BitOf (P, 1) : -1;
            Needed = N0 < 0 || HAS (L, N0) || (W == 2 && (N1 < 0 || HAS (L, N1)));
        }
        /* (a read from the hardware is marked volatile, or it is at a fixed address) */
        if (!Needed && !(Mem && !Writes && P->Sym == 0 && P->Mode == AM_MEM)) {
            return 1;
        }
    }
    if (P->X != 2) {
        Use &= ~(1 << L_XW | 1 << L_YW);
    }
    L->B[0] = (L->B[0] & ~(unsigned) Def) | (unsigned) Use;
    if (P->Mode == AM_X) {
        ON (L, L_X);
        if (P->X == 2) { ON (L, L_XW); }
    }
    if (P->Mode == AM_Y || P->Mode == AM_INDY) {
        ON (L, L_Y);
        if (P->X == 2) { ON (L, L_YW); }
    }
    if (Mem) {
        int Index = P->Op == I_LDX || P->Op == I_LDY || P->Op == I_STX || P->Op == I_STY || P->Op == I_CPX || P->Op == I_CPY;
        int W = Index ? P->X : P->LowOnly ? 1 : P->M;
        if (P->Mode == AM_IND || P->Mode == AM_INDY) {
            UseMem (L, P, 2);
        } else if (P->Mode == AM_MEM) {
            if (P->Op == I_STA || P->Op == I_STX || P->Op == I_STY || P->Op == I_STZ) {
                int N = BitOf (P, 0);
                if (N >= 0) { OFF (L, N); }
                N = BitOf (P, 1);
                if (N >= 0 && W == 2) { OFF (L, N); }
            } else {
                UseMem (L, P, W == 1 ? 1 : 2);
            }
        }
    }
    return 0;
}

static Bits* Alive (void)
/* What is alive before each instruction */
{
    int I, K, Change, Count = F->ICount;
    Bits* In = xmalloc ((Count + 1) * sizeof (Bits));
    char* Back = xmalloc (Count + 1);   /* labels that something behind them jumps to: only those make another round necessary */
    memset (In, 0, (Count + 1) * sizeof (Bits));
    memset (Back, 0, Count + 1);
    Areas ();
    FindLabels ();
    for (I = 0; I < Count; ++I) {
        if ((IsBranch (&F->I[I]) || F->I[I].Op == I_ADDR) && LabelPos[F->I[I].L & 0xFFFF] <= I) {
            Back[LabelPos[F->I[I].L & 0xFFFF]] = 1;
        }
    }
    do {
        Change = 0;
        for (I = Count - 1; I >= 0; --I) {
            const Ins* P = &F->I[I];
            Bits L;
            if (IsEnd (P) && P->Op != I_JMPX && P->Op != I_BRA) {
                memset (&L, 0, sizeof (L));
            } else if (P->Op == I_BRA || (P->Op == I_ADDR && (I + 1 == Count || F->I[I + 1].Op != I_ADDR))) {
                L = In[LabelPos[P->L & 0xFFFF]];
            } else {
                L = In[I + 1];
                if (IsBranch (P) || P->Op == I_ADDR) {
                    const Bits* T = &In[LabelPos[P->L & 0xFFFF]];
                    for (K = 0; K < L_WORDS; ++K) {
                        L.B[K] |= T->B[K];
                    }
                }
            }
            Transfer (P, &L);                                           /* (L stays as it is if the instruction is not needed) */
            Change |= Back[I] && memcmp (&L, &In[I], sizeof (L)) != 0;
            In[I] = L;
        }
    } while (Change);
    xfree (Back);
    return In;
}

static void Dead (void)
{
    int I, Count = F->ICount;
    Bits* In = Alive ();
    for (I = 0; I < Count; ++I) {
        Ins* P = &F->I[I];
        Bits L;
        if (P->Op == I_ADDR || P->Op == I_LABEL || IsEnd (P)) {
            continue;
        }
        L = In[I + 1];
        if (!IsBranch (P) && Transfer (P, &L)) {
            P->Op = DELETED;
        }
    }
    Compact ();
    xfree (In);
}

static void Carry (void)
/* CLC and SEC that do nothing */
{
    int I, C = -1;
    Bits* In = Alive ();
    for (I = 0; I < F->ICount; ++I) {
        Ins* P = &F->I[I];
        switch (P->Op) {
            case I_CLC:
                if (C == 0) { P->Op = DELETED; }
                C = 0;
                break;
            case I_SEC:
                if (C == 1) { P->Op = DELETED; }
                C = 1;
                break;
            case I_ADC: case I_ASL: case I_ROL:
                /* (if no one needs the high byte of the result, that of the operands may be anything) */
                C = P->C0 && P->M == 2 && HAS (&In[I + 1], L_AH) ? 0 : -1;
                break;
            case I_SBC: case I_CMP: case I_CPX: case I_CPY: case I_LSR: case I_ROR: case I_JSR: case I_ASM: case I_LABEL:
                C = -1;
                break;
            case I_BCC:
                C = 1;
                break;
            case I_BCS:
                C = 0;
                break;
            default:
                break;
        }
    }
    xfree (In);
    Compact ();
}

/*****************************************************************************/
/*                       what is known about the registers                   */
/*****************************************************************************/

typedef struct {
    unsigned char   Seen;
    unsigned char   AH0, XH0, YH0;      /* the high byte is 0 */
    unsigned char   Flags;              /* Z tells if A (1: its low byte, 2: all 16 bits, N too) is C */
    int64_t            A, X, Y;            /* the value, -1: not known */
    int64_t            C;
} Known;

static void ToA (Known* K, int64_t V, int High0, int W)
/* A gets a new value; W = 1: only its low byte, 0: no one knows how much. Flags are those of the value */
{
    if (W == 2) {
        K->A = V;
        K->AH0 = High0 || (V >= 0 && V <= 0xFF);
    } else if (W == 1) {
        K->A = V >= 0 && K->A >= 0 ? (K->A & 0xFF00) | (V & 0xFF) : V >= 0 && K->AH0 ? V & 0xFF : -1;
    } else {
        K->AH0 = K->AH0 && High0;
        K->A = K->AH0 && V >= 0 && V <= 0xFF ? V : -1;
    }
    K->Flags = W ? W : K->AH0;
    K->C = 0;
}

static void ToIndex (int64_t* R, unsigned char* High0, int64_t V, int H0, int W)
{
    *R = W == 1 && V >= 0 ? V & 0xFF : W == 0 && V > 0xFF ? -1 : V;
    *High0 = W == 1 || H0 || (V >= 0 && V <= 0xFF);
}

static int64_t Step (int64_t V, int64_t By)
/* The value after INX and so on, where the size of the register does not matter */
{
    return V >= 0 && V + By >= 0 && V + By <= 0xFF && V <= 0xFF ? V + By : -1;
}

static void Learn (const Ins* P, Known* K)
/* From what is known before the instruction to what is known behind it */
{
    int Imm = P->Mode == AM_IMM && P->Sym == 0;
    int64_t V = P->V & (P->M == 1 ? 0xFF : 0xFFFF);
    switch (P->Op) {
        case I_LABEL: case I_ADDR: case I_STA: case I_STX: case I_STY: case I_STZ: case I_CLC: case I_SEC: case I_REP: case I_JMP:
        case I_BRA: case I_BEQ: case I_BNE: case I_BCC: case I_BCS: case I_BMI: case I_BPL: case I_BVC: case I_BVS: case I_RTS: case I_JMPX:
            break;
        case I_SEP:
            if (P->V & 0x10) {
                K->XH0 = K->YH0 = 1;
                K->X = K->X >= 0 ? K->X & 0xFF : -1;
                K->Y = K->Y >= 0 ? K->Y & 0xFF : -1;
            }
            break;
        case I_ZX:
            ToA (K, K->A >= 0 ? K->A & 0xFF : -1, 1, P->M);
            break;
        case I_LDA:
            ToA (K, Imm ? V : -1, Imm && V <= 0xFF, P->M);
            break;
        case I_AND:
            ToA (K, Imm && K->A >= 0 ? K->A & V : -1, K->AH0 || (Imm && V <= 0xFF), P->M);
            break;
        case I_ORA: case I_EOR:
            ToA (K, -1, K->AH0 && Imm && V <= 0xFF, P->M);
            break;
        case I_ADC: case I_SBC: case I_ROL: case I_ROR:
            if (P->Mode == AM_MEM && (P->Op == I_ROL || P->Op == I_ROR)) {
                K->Flags = 0;
            } else {
                ToA (K, -1, 0, P->M);
            }
            break;
        case I_INC: case I_DEC: case I_ASL: case I_LSR:
            if (P->Mode == AM_ACC) {
                ToA (K, -1, P->Op == I_LSR && K->AH0, P->M);
            } else {
                K->Flags = 0;
            }
            break;
        case I_TDC:
            ToA (K, 0, 1, 2);
            break;
        case I_XBA:
            K->A = K->A >= 0 ? (K->A << 8 | K->A >> 8) & 0xFFFF : -1;
            K->AH0 = K->A >= 0 && K->A <= 0xFF;
            K->Flags = 1;
            K->C = 0;
            break;
        case I_TXA:
            ToA (K, K->X, K->XH0 || P->X == 1, P->M);
            break;
        case I_TYA:
            ToA (K, K->Y, K->YH0 || P->X == 1, P->M);
            break;
        case I_TAX:
            ToIndex (&K->X, &K->XH0, K->A, K->AH0, P->X);
            K->Flags = P->X ? P->X : K->AH0;
            K->C = 0;
            break;
        case I_TAY:
            ToIndex (&K->Y, &K->YH0, K->A, K->AH0, P->X);
            K->Flags = P->X ? P->X : K->AH0;
            K->C = 0;
            break;
        case I_TXY:
            ToIndex (&K->Y, &K->YH0, K->X, K->XH0, P->X);
            K->Flags = 0;
            break;
        case I_TYX:
            ToIndex (&K->X, &K->XH0, K->Y, K->YH0, P->X);
            K->Flags = 0;
            break;
        case I_LDX:
            ToIndex (&K->X, &K->XH0, Imm ? P->V & 0xFFFF : -1, 0, P->X);
            K->Flags = 0;
            break;
        case I_LDY:
            ToIndex (&K->Y, &K->YH0, Imm ? P->V & 0xFFFF : -1, 0, P->X);
            K->Flags = 0;
            break;
        case I_INX: case I_DEX:
            ToIndex (&K->X, &K->XH0, Step (K->X, P->Op == I_INX ? 1 : -1), 0, P->X);
            K->Flags = 0;
            break;
        case I_INY: case I_DEY:
            ToIndex (&K->Y, &K->YH0, Step (K->Y, P->Op == I_INY ? 1 : -1), 0, P->X);
            K->Flags = 0;
            break;
        case I_CMP:
            K->Flags = Imm ? P->M ? P->M : K->AH0 && V <= 0xFF : 0;
            K->C = V;
            break;
        case I_CPX: case I_CPY: case I_BIT: case I_TSB: case I_TRB:
            K->Flags = 0;
            break;
        case I_PHA:
            break;
        case I_PLA:
            ToA (K, -1, 1, P->M);
            break;
        default:
            memset (K, 0, sizeof (Known));
            K->Seen = 1;
            K->A = K->X = K->Y = -1;
            break;
    }
    if (P->X == 1) {                    /* 8 bits: the high byte of the other register is gone as well */
        K->XH0 = K->YH0 = 1;
        K->X = K->X >= 0 ? K->X & 0xFF : -1;
        K->Y = K->Y >= 0 ? K->Y & 0xFF : -1;
    }
    if (N8_Byte) {                      /* there are no high bytes */
        K->AH0 = 1;
    }
}

static void Equal (Known* K)
/* .. where a comparison has said that A is C */
{
    if (K->Flags == 2 || (K->Flags == 1 && K->AH0)) {
        K->A = K->C;
        K->AH0 = K->C <= 0xFF;
    }
}

static int Meet (Known* To, const Known* From)
/* One more way to a label. Has something changed? */
{
    Known Old = *To;
    if (!To->Seen) {
        *To = *From;
        To->Seen = 1;
        return 1;
    }
    To->AH0 &= From->AH0;
    To->XH0 &= From->XH0;
    To->YH0 &= From->YH0;
    if (To->Flags != From->Flags || To->C != From->C) { To->Flags = 0; To->C = 0; }
    if (To->A != From->A) { To->A = -1; }
    if (To->X != From->X) { To->X = -1; }
    if (To->Y != From->Y) { To->Y = -1; }
    return memcmp (&Old, To, sizeof (Old)) != 0;
}

static int SignUsed (int I, int Depth);

static int Relax (void)
/* Operations with 16 bits of which only the low byte is needed: with 8 or 16 bits, as it fits to the instructions around them */
{
    int I, Count = F->ICount, Change = 0;
    Bits* In = Alive ();
    for (I = 0; I < Count; ++I) {
        Ins* P = &F->I[I];
        Bits L;
        int Mem = P->Mode != AM_ACC && P->Mode != AM_IMM;
        if (P->LowOnly || P->Vol || P->M == 1 || I + 1 == Count) {
            continue;
        }
        L = In[I + 1];
        if (P->Op == I_STA) {
            int N = P->Mode == AM_MEM ? BitOf (P, 1) : -1;
            if (N >= 0 && !HAS (&L, N)) {
                P->M = 0;
                P->LowOnly = 1;
                Change = 1;
            }
            continue;
        }
        if (HAS (&L, L_AH)) {
            continue;
        }
        switch (P->Op) {
            case I_TXA: case I_TYA:
                if (HAS (&L, L_NZ)) {
                    continue;
                }
                break;
            case I_AND:
                if (HAS (&L, L_NZ) && (Mem || P->Sym || P->V < 0 || P->V > 0xFF || SignUsed (I + 1, 0))) {
                    continue;
                }
                break;
            case I_LDA:
                if (HAS (&L, L_NZ) || (Mem && P->Sym == 0 && P->Mode == AM_MEM) || (P->Mode == AM_IMM && P->Sym)) {
                    continue;
                }
                break;
            case I_ORA: case I_EOR:
                if (HAS (&L, L_NZ) || (P->Mode == AM_IMM && P->Sym)) {
                    continue;
                }
                break;
            case I_ADC: case I_SBC:
                if (HAS (&L, L_NZ) || HAS (&L, L_C) || (P->Mode == AM_IMM && P->Sym)) {
                    continue;
                }
                break;
            case I_ASL: case I_ROL:
                if (HAS (&L, L_NZ) || HAS (&L, L_C) || Mem || P->Sym) {
                    continue;
                }
                break;
            case I_INC: case I_DEC:
                if (HAS (&L, L_NZ) || Mem) {
                    continue;
                }
                break;
            default:
                continue;
        }
        P->M = 0;
        P->LowOnly = 1;
        Change = 1;
    }
    xfree (In);
    return Change;
}

static int SignUsed (int I, int Depth)
/* Does a BMI or BPL come before N is changed? */
{
    for (; I < F->ICount; ++I) {
        const Ins* P = &F->I[I];
        switch (P->Op) {
            case I_BMI: case I_BPL:
                return 1;
            case I_BRA: case I_BEQ: case I_BNE: case I_BCC: case I_BCS: case I_BVC: case I_BVS:
                if (Depth > 3 || SignUsed (LabelPos[P->L & 0xFFFF], Depth + 1)) {
                    return 1;
                }
                if (P->Op == I_BRA) {
                    return 0;
                }
                break;
            case I_LABEL: case I_STA: case I_STX: case I_STY: case I_STZ: case I_CLC: case I_SEC: case I_REP: case I_SEP:
                break;
            default:
                return 0;
        }
    }
    return 0;
}

static int FactsOf (int Loads)
/* Instructions that change nothing, as the registers already hold it. Loads = 0: those behind which the flags are the same
** too, among them comparisons with 0. Loads = 1: those whose flags no one needs. Not both at once: with a comparison gone, the
** flags of a load before it are needed. */
{
    int I, Round, Change, Any = 0;
    int Count = F->ICount;
    Bits* In = Alive ();
    Known* At = xmalloc ((Count + 1) * sizeof (Known));
    memset (At, 0, (Count + 1) * sizeof (Known));
    At[0].Seen = 1;
    At[0].A = At[0].X = At[0].Y = -1;
    At[0].AH0 = N8_Byte;
    for (Round = 0; Round < 2; ++Round) {                               /* find out, then use it */
        do {
            Known K;
            Change = 0;
            memset (&K, 0, sizeof (K));
            if (F->I[0].Op != I_LABEL) {
                K = At[0];
            }
            for (I = 0; I < Count; ++I) {
                Ins* P = &F->I[I];
                if (P->Op == I_LABEL) {
                    if (I == 0) {
                        K = At[0];
                        memset (&K.AH0, 0, 4);
                        K.A = K.X = K.Y = -1;
                        K.AH0 = N8_Byte;
                    }
                    if (Round == 0 && K.Seen) {
                        Change |= Meet (&At[I], &K);
                    }
                    K = At[I];
                    continue;
                }
                if (P->Op == I_ADDR) {                                  /* X was the offset in the table */
                    if (Round == 0) {
                        Known T;
                        memset (&T, 0, sizeof (T));
                        T.Seen = 1;
                        T.A = T.X = T.Y = -1;
                        T.AH0 = N8_Byte;
                        Change |= Meet (&At[LabelPos[P->L & 0xFFFF]], &T);
                    }
                    continue;
                }
                if (!K.Seen) {
                    continue;
                }
                if (Round == 1) {
                    int Imm = P->Mode == AM_IMM && P->Sym == 0;
                    int NeedNZ = HAS (&In[I + 1], L_NZ), Same = 0;
                    int64_t V = P->V & (P->M == 1 ? 0xFF : 0xFFFF);
                    /* The flags are there: from as many bits, or Z is the same as the high byte is 0, and no one asks for N */
                    int Good = K.C == 0 && K.Flags && (K.Flags == P->M ||
                               ((P->M == 0 || K.AH0) && (!NeedNZ || (P->M == 0 && K.Flags == 2) || !SignUsed (I + 1, 0))));
                    switch (P->Op) {
                        case I_ZX:
                            Same = K.AH0 && (Good || !NeedNZ);
                            break;
                        case I_AND:
                            Same = Imm && (P->M == 1 ? V == 0xFF : V == 0xFFFF || (V == 0xFF && K.AH0)) && (Good || !NeedNZ);
                            break;
                        case I_LDA:
                            Same = Imm && K.A >= 0 && (P->M == 1 ? (K.A & 0xFF) == V : K.A == V) && (Good || !NeedNZ);
                            break;
                        case I_TDC:
                            Same = K.A == 0 && (Good || !NeedNZ);
                            break;
                        case I_CMP:
                            Same = Imm && V == 0 && Good && !HAS (&In[I + 1], L_C) && (P->M != 1 || K.Flags == 1 || K.AH0) &&
                                   (P->M != 2 || K.Flags == 2 || K.AH0);
                            break;
                        case I_LDX:
                            Same = Imm && K.X >= 0 && K.X == (P->V & (P->X == 1 ? 0xFF : 0xFFFF)) && !NeedNZ;
                            break;
                        case I_LDY:
                            Same = Imm && K.Y >= 0 && K.Y == (P->V & (P->X == 1 ? 0xFF : 0xFFFF)) && !NeedNZ;
                            break;
                        default:
                            break;
                    }
                    if (Loads ? P->Op == I_CMP || NeedNZ
                              : P->Op != I_CMP && !(Good && (NeedNZ || (K.Flags == 2 && P->M != 1) || (K.Flags == 1 && P->M == 1)))) {
                        Same = 0;
                    }
                    if (Same) {
                        P->Op = DELETED;
                        Any = 1;
                        continue;
                    }
                }
                if (Round == 1 && P->Mode == AM_INDY && K.Y == 0 && (!N8_Byte || N8_CMOS)) {
                    P->Mode = AM_IND;
                    Any = 1;
                }
                if (IsBranch (P) && Round == 0) {
                    Known T = K;
                    if (P->Op == I_BEQ) {
                        Equal (&T);
                    }
                    Change |= Meet (&At[LabelPos[P->L & 0xFFFF]], &T);
                }
                if (P->Op == I_BNE) {
                    Equal (&K);
                }
                Learn (P, &K);
                P->HighAny = P->M == 0 && !K.AH0;
                if (IsEnd (P)) {
                    memset (&K, 0, sizeof (K));
                }
            }
        } while (Change);
    }
    xfree (At);
    xfree (In);
    Compact ();
    return Any;
}

static int Facts (void)
{
    int Any = FactsOf (0);
    return FactsOf (1) | Any;
}

/*****************************************************************************/
/*                    values that a register has had in memory                */
/*****************************************************************************/

#define IN_A            1
#define IN_X            2
#define IN_Y            4

static int Touches (const Ins* P, int Write)
/* The registers that the instruction changes (or reads or changes) */
{
    int R = 0;
    int InMem = P->Mode != AM_NONE && P->Mode != AM_ACC && P->Mode != AM_IMM;
    switch (P->Op) {
        case I_LDA: case I_TDC:         R = IN_A; break;
        case I_ZX: case I_ADC: case I_SBC: case I_AND: case I_ORA: case I_EOR: case I_XBA: R = IN_A; break;
        case I_INC: case I_DEC: case I_ASL: case I_LSR: case I_ROL: case I_ROR: R = InMem ? 0 : IN_A; break;
        case I_STA: case I_CMP: case I_BIT: case I_TSB: case I_TRB: R = Write ? 0 : IN_A; break;
        case I_LDX: case I_INX: case I_DEX: R = IN_X; break;
        case I_LDY: case I_INY: case I_DEY: R = IN_Y; break;
        case I_STX: case I_CPX:         R = Write ? 0 : IN_X; break;
        case I_STY: case I_CPY:         R = Write ? 0 : IN_Y; break;
        case I_TAX:                     R = IN_X | (Write ? 0 : IN_A); break;
        case I_TAY:                     R = IN_Y | (Write ? 0 : IN_A); break;
        case I_TXA:                     R = IN_A | (Write ? 0 : IN_X); break;
        case I_TYA:                     R = IN_A | (Write ? 0 : IN_Y); break;
        case I_TXY:                     R = IN_Y | (Write ? 0 : IN_X); break;
        case I_TYX:                     R = IN_X | (Write ? 0 : IN_Y); break;
        case I_STZ: case I_CLC: case I_SEC: case I_REP: case I_SEP: break;
        default:
            if (!IsBranch (P)) {
                return IN_A | IN_X | IN_Y;
            }
    }
    if (!Write) {
        R |= P->Mode == AM_X ? IN_X : P->Mode == AM_Y || P->Mode == AM_INDY ? IN_Y : 0;
    }
    return R;
}

static int SamePlace (const Ins* A, const Ins* B, int Near)
/* Do they name the same byte (Near: or could one of them touch the other's)? Both are AM_MEM */
{
    int NA = BitOf (A, 0), NB = BitOf (B, 0);
    if (NA >= 0 && NB >= 0) {
        return Near ? NA - NB < 2 && NB - NA < 2 : NA == NB;
    }
    if (A->Sym == 0 || B->Sym == 0) {
        return Near && NA < 0 && NB < 0;
    }
    return strcmp (A->Sym, B->Sym) == 0 && (Near ? A->V - B->V < 2 && B->V - A->V < 2 : A->V == B->V);
}

static int ByteCount (const Ins* P)
/* that the load or store moves, 0: any */
{
    int S = P->Op == I_LDX || P->Op == I_LDY || P->Op == I_STX || P->Op == I_STY ? P->X : P->LowOnly ? 1 : P->M;
    return S;
}

static int Reuse (void)
/* A load of what a register still holds, or has held while the other register was free: from register to register */
{
    static const iop_t Move[3][3] = {           /* from, to */
        { I_LABEL, I_TAX, I_TAY }, { I_TXA, I_LABEL, I_TXY }, { I_TYA, I_TYX, I_LABEL }
    };
    int I, J, Any = 0;
    Bits* In = Alive ();
    for (I = 1; I < F->ICount; ++I) {
        Ins* P = &F->I[I];
        int To = P->Op == I_LDA ? 0 : P->Op == I_LDX ? 1 : P->Op == I_LDY ? 2 : -1;
        int Written = 0, Free = To > 0;
        int Bytes, Reg;
        if (To < 0 || P->Mode != AM_MEM || P->Vol || P->Sym == 0 || HAS (&In[I + 1], L_NZ)) {
            continue;
        }
        Bytes = ByteCount (P);
        Reg = To == 1 ? L_X : L_Y;
        for (J = I - 1; Bytes && J >= 0 && I - J < 40; --J) {
            const Ins* Q = &F->I[J];
            int InMem = Q->Mode != AM_NONE && Q->Mode != AM_ACC && Q->Mode != AM_IMM;
            int From = Q->Op == I_LDA || Q->Op == I_STA ? 0 : Q->Op == I_LDX || Q->Op == I_STX ? 1 : Q->Op == I_LDY || Q->Op == I_STY ? 2 : -1;
            if (Q->Op == I_LABEL || IsEnd (Q) || Q->Op == I_JSR || Q->Op == I_ASM || Q->Op == I_ADDR || Q->Op == I_MVN) {
                break;
            }
            if (HAS (&In[J + 1], Reg)) {
                Free = 0;
            }
            if (From >= 0 && Q->Mode == AM_MEM && !Q->Vol && ByteCount (Q) >= Bytes && SamePlace (P, Q, 0)) {
                Ins New;
                if (N8_Byte && From != To && From > 0 && To > 0) {
                    break;                              /* (there is no TXY) */
                }
                if (From == To && To > 0 && P->X == 1 && Q->X != 1) {
                    break;                              /* (a load with 8 bits makes the high byte 0, and what comes next may need that) */
                }
                if (!(Written & (1 << From))) {
                    if (From == To) {
                        P->Op = DELETED;
                    } else {
                        P->Op = Move[From][To];
                        P->Mode = AM_NONE;
                        P->Sym = 0;
                        P->V = 0;
                    }
                } else if (Free && From != To && !HAS (&In[J + 1], L_NZ) &&
                           !(P->X == 1 && (HAS (&In[J + 1], L_XW) || HAS (&In[J + 1], L_YW)))) {     /* (the other one keeps 16 bits there) */
                    New = *P;
                    New.Op = Move[From][To];
                    New.Mode = AM_NONE;
                    New.Sym = 0;
                    New.V = 0;
                    P->Op = DELETED;
                    Insert (J + 1, New);
                    Compact ();
                } else {
                    break;
                }
                Any = 1;
                xfree (In);
                In = Alive ();
                break;
            }
            if (InMem && (Q->Op == I_STA || Q->Op == I_STX || Q->Op == I_STY || Q->Op == I_STZ || Q->Op == I_INC || Q->Op == I_DEC ||
                          Q->Op == I_TSB || Q->Op == I_TRB || (Q->Op >= I_ASL && Q->Op <= I_ROR)) &&
                (Q->Mode == AM_MEM ? SamePlace (P, Q, 1) : BitOf (P, 0) < 0)) {
                break;
            }
            Written |= Touches (Q, 1);
            if (Q->X == 1 && Bytes == 2) {              /* X and Y have 8 bits here: a high byte does not survive it */
                Written |= IN_X | IN_Y;
                Free = 0;
            }
            if (Touches (Q, 0) & (1 << To)) {
                Free = 0;
            }
            if (!Free && Written == (IN_A | IN_X | IN_Y)) {
                break;
            }
        }
    }
    xfree (In);
    Compact ();
    return Any;
}

/*****************************************************************************/
/*                            sizes of the registers                         */
/*****************************************************************************/

static unsigned char* LM;               /* the sizes at each label: 1 = 8 bits, 2 = 16 */
static unsigned char* LX;
static unsigned char* Fixed;            /* the target of a table: 16 bits. 2: only X and Y, they hold a value of 16 bits */
static unsigned char* Depth;            /* of loops, for each instruction */
static unsigned char* LHigh;            /* at each label: the high byte of A may be anything */

static int NextNeed (int I)
/* The size of A that the instructions from here on want, before the way can change */
{
    for (; I < F->ICount; ++I) {
        const Ins* P = &F->I[I];
        if (P->M) {
            return P->M;
        }
        if (P->Op == I_LABEL || IsBranch (P)) {
            return 0;
        }
    }
    return 0;
}

static Ins* Out;
static int OutCount, OutMax;

static void Put (Ins P)
{
    if (OutCount == OutMax) {
        OutMax = OutMax ? 2 * OutMax : 1024;
        Out = xrealloc (Out, OutMax * sizeof (Ins));
    }
    Out[OutCount++] = P;
}

static int EntryM, EntryX;              /* the sizes at the entry */

static Bits* ModeIn;                    /* what is needed before each instruction, for Sizes */

static int64_t Sizes (int Emit)
/* Go through the code and switch the sizes where it is necessary. Returns the costs. */
{
    int M = EntryM, X = EntryX;
    int I, Dead = 0;
    int FlagM = 2;                      /* the size of A when N and Z were set, 0: they are not A's */
    int High = 0;                       /* A was loaded with 8 bits: its high byte may be anything */
    int64_t Cost = 0;
    for (I = 0; I < F->ICount; ++I) {
        if (F->I[I].Op == I_LABEL) {
            LHigh[F->I[I].L & 0xFFFF] = 0;
        }
    }
    for (I = 0; I < F->ICount; ++I) {
        const Ins* P = &F->I[I];
        int WM = P->M, WX = P->X, Rep = 0, Sep = 0;
        int64_t Fast = INT64_C (1) << (3 * (Depth[I] < 4 ? Depth[I] : 4));          /* (the units of N8_Cost: twice the cycles, 32 for a byte) */
        int64_t Switch = 6 * Fast + 64, Longer = 2 * Fast + 32;
        if (P->Op == I_LABEL) {
            if (Dead) {
                M = LM[P->L & 0xFFFF];
                X = LX[P->L & 0xFFFF];
            }
            WM = LM[P->L & 0xFFFF];
            WX = LX[P->L & 0xFFFF];
            High = (Dead ? 0 : High) | LHigh[P->L & 0xFFFF];
            Dead = 0;
            FlagM = 0;
        } else if (IsBranch (P)) {
            LHigh[P->L & 0xFFFF] |= High;
            WM = LM[P->L & 0xFFFF];
            WX = LX[P->L & 0xFFFF];
        } else if (P->Op == I_ADDR) {
            WM = WX = 0;
        } else if (WM == 0 && M == 2 && P->Op != I_ZX && P->Op != I_JMP && (P->Mode == AM_IMM || P->Op == I_LDA) && NextNeed (I) == 1) {
            WM = 1;                     /* 8 bits come anyway, and constants are shorter then */
        }
        if (Dead) {
            WM = WX = 0;
        }
        if (WM == 1 && M != 1) { Sep |= 0x20; }
        if (WM == 2 && M != 2) { Rep |= 0x20; }
        if (WX == 1 && X != 1) { Sep |= 0x10; }
        if (WX == 2 && X != 2) { Rep |= 0x10; }
        if (Rep || Sep) {
            Ins S;
            memset (&S, 0, sizeof (S));
            if (Rep) {
                S.Op = I_REP;
                S.V = Rep;
                Cost += Switch;
                if (Emit) { Put (S); }
            }
            if (Sep) {
                S.Op = I_SEP;
                S.V = Sep;
                Cost += Switch;
                if (Emit) { Put (S); }
            }
            M = WM ? WM : M;
            X = WX ? WX : X;
        }
        if (P->Op == I_ZX) {
            if (M == 1 && (FlagM == 1 || !HAS (&ModeIn[I + 1], L_NZ))) {
                continue;
            }
            Cost += (M + 1) * Longer;
        } else if (P->Mode == AM_IMM && P->M == 0 && M == 2) {
            Cost += Longer;
        }
        if (P->Chain && M == 2 && High) {
            Cost += 3 * Longer;
            High = 0;
            if (Emit) {
                Ins Z;
                memset (&Z, 0, sizeof (Z));
                Z.Op = I_ZX;
                Z.M = M;
                Z.X = X;
                Put (Z);
            }
        }
        if (Emit) {
            Ins C = *P;
            C.M = M;
            C.X = X;
            Put (C);
        }
        switch (P->Op) {
            case I_STA: case I_STX: case I_STY: case I_STZ: case I_CLC: case I_SEC: case I_BRA: case I_BEQ: case I_BNE: case I_BCC:
            case I_BCS: case I_BMI: case I_BPL: case I_BVC: case I_BVS: case I_LABEL:
                break;
            case I_LDX: case I_LDY: case I_CPX: case I_CPY: case I_CMP: case I_BIT: case I_TSB: case I_TRB: case I_INX: case I_INY:
            case I_DEX: case I_DEY: case I_TAX: case I_TAY: case I_TXY: case I_TYX: case I_ASM: case I_JSR: case I_MVN: case I_XBA:
                FlagM = 0;
                break;
            case I_INC: case I_DEC: case I_ASL: case I_LSR: case I_ROL: case I_ROR:
                FlagM = P->Mode == AM_ACC ? M : 0;
                break;
            default:
                FlagM = M;
                break;
        }
        switch (P->Op) {
            case I_LDA: case I_TXA: case I_TYA: case I_TDC: case I_ZX: case I_JSR:
                High = M == 1;
                break;
            case I_AND:
                High = M == 1 || (High && !(P->Mode == AM_IMM && P->Sym == 0 && (P->V & 0xFF00) == 0));
                break;
            case I_ADC: case I_SBC: case I_ORA: case I_EOR: case I_XBA: case I_ASM:
                High |= M == 1;
                break;
            case I_INC: case I_DEC: case I_ASL: case I_LSR: case I_ROL: case I_ROR:
                High |= M == 1 && P->Mode != AM_MEM && P->Mode != AM_X;
                break;
            default:
                break;
        }
        if (P->Op == I_JSR) {           /* (0: no one has said how it returns) */
            M = P->MOut ? P->MOut : M;
            X = P->XOut ? P->XOut : X;
        }
        if (P->Op == I_ASM) {
            M = X = 1;
        }
        if (IsEnd (P)) {
            Dead = 1;
        }
    }
    return Cost;
}

static int MaxRounds;

static void Modes (void)
{
    int I, J, Round;
    Bits* In = ModeIn = Alive ();
    if (LM == 0) {
        LM = xmalloc (0x10000);
        LX = xmalloc (0x10000);
        LHigh = xmalloc (0x10000);
        Fixed = xmalloc (0x10000);
    }
    memset (Fixed, 0, 0x10000);
    EntryM = F->Fast ? F->EM : 1;
    EntryX = F->Fast ? F->EX : 1;
    if (EntryM == 0) { EntryM = 2; }
    if (EntryX == 0) { EntryX = 2; }
    FindLabels ();
    Depth = xmalloc (F->ICount + 1);
    memset (Depth, 0, F->ICount + 1);
    for (I = 0; I < F->ICount; ++I) {
        if (IsBranch (&F->I[I])) {
            for (J = LabelPos[F->I[I].L & 0xFFFF]; J <= I; ++J) {
                if (Depth[J] < 6) {
                    ++Depth[J];
                }
            }
        }
        if (F->I[I].Op == I_ADDR) {
            Fixed[F->I[I].L & 0xFFFF] = 1;
        }
    }
    for (I = F->ICount - 1; I >= 0; --I) {
        if (F->I[I].Op == I_LABEL) {
            int L = F->I[I].L & 0xFFFF;
            LM[L] = LX[L] = 0;
            for (J = I + 1; J < F->ICount && (LM[L] == 0 || LX[L] == 0); ++J) {
                const Ins* P = &F->I[J];
                if (LM[L] == 0) { LM[L] = P->M; }
                if (LX[L] == 0) { LX[L] = P->X; }
                if (P->Op == I_LABEL) {
                    if (LM[L] == 0) { LM[L] = LM[P->L & 0xFFFF]; }
                    if (LX[L] == 0) { LX[L] = LX[P->L & 0xFFFF]; }
                    break;
                }
                if (IsEnd (P) || P->Op == I_JSR) {
                    break;
                }
            }
            if (Fixed[L] == 0 && (HAS (&In[I], L_XW) || HAS (&In[I], L_YW))) {
                Fixed[L] = 2;
            }
            if (LM[L] == 0 || Fixed[L] == 1) { LM[L] = 2; }
            if (LX[L] == 0 || Fixed[L]) { LX[L] = 2; }
        }
    }
    /* a branch gives X and Y the size of its target, on both ways: 8 bits would cut what is still needed on the other one */
    for (I = 0; I + 1 < F->ICount; ++I) {
        if (IsBranch (&F->I[I]) && !IsEnd (&F->I[I]) && (HAS (&In[I + 1], L_XW) || HAS (&In[I + 1], L_YW))) {
            int L = F->I[I].L & 0xFFFF;
            if (Fixed[L] == 0) {
                Fixed[L] = 2;
            }
            LX[L] = 2;
        }
    }
    for (Round = 0; Round < MaxRounds && F->ICount < (MaxRounds == 1 ? 500 : 8000); ++Round) {
        int64_t Best = Sizes (0);
        int Change = 0;
        for (I = 0; I < F->ICount; ++I) {
            int L = F->I[I].L & 0xFFFF, K;
            if (F->I[I].Op != I_LABEL || Fixed[L] == 1) {
                continue;
            }
            for (K = 1; K < (Fixed[L] ? 2 : 4); ++K) {
                int M = LM[L], X = LX[L];
                int64_t C;
                if (K & 1) { LM[L] = 3 - M; }
                if (K & 2) { LX[L] = 3 - X; }
                C = Sizes (0);
                if (C < Best) {
                    Best = C;
                    Change = 1;
                } else {
                    LM[L] = M;
                    LX[L] = X;
                }
            }
        }
        if (F->Fast && F->EM == 0) {
            int64_t C;
            EntryM = 3 - EntryM;
            C = Sizes (0);
            if (C < Best) { Best = C; Change = 1; } else { EntryM = 3 - EntryM; }
        }
        if (F->Fast && F->EX == 0) {
            int64_t C;
            EntryX = 3 - EntryX;
            C = Sizes (0);
            if (C < Best) { Best = C; Change = 1; } else { EntryX = 3 - EntryX; }
        }
        if (!Change) {
            break;
        }
    }
    OutCount = 0;
    Sizes (1);
    xfree (In);
    if (OutCount > F->IMax) {
        F->IMax = OutCount;
        F->I = xrealloc (F->I, F->IMax * sizeof (Ins));
    }
    memcpy (F->I, Out, OutCount * sizeof (Ins));
    F->ICount = OutCount;
    xfree (Depth);
}

static int Positions (const Fn* F, int* Pos)
/* Of all instructions; returns the size of the function */
{
    int I, P = 0;
    for (I = 0; I < F->ICount; ++I) {
        Pos[I] = P;
        P += Length (&F->I[I], F->I[I].M == 2);
        if (F->I[I].Op == I_ASM) {
            P += (int) strlen (F->I[I].Sym);
        }
        if (F->I[I].Far) {
            P += F->I[I].Op == I_BRA ? 1 : 3;
        }
    }
    return P;
}

static int FarBranches (void)
/* Branches that do not reach their target. Returns the size of the function */
{
    int I, Change, Size;
    int* Pos;
    for (I = 0; I < F->ICount; ++I) {
        F->I[I].Far = 0;
    }
    FindLabels ();
    Pos = xmalloc ((F->ICount + 1) * sizeof (int));
    do {
        Change = 0;
        Size = Positions (F, Pos);
        for (I = 0; I < F->ICount; ++I) {
            Ins* K = &F->I[I];
            if (IsBranch (K) && !K->Far && !(N8_Byte && !N8_CMOS && K->Op == I_BRA)) {
                int D = Pos[LabelPos[K->L & 0xFFFF]] - (Pos[I] + 2);
                if (D < -124 || D > 123) {
                    K->Far = 1;
                    Change = 1;
                }
            }
        }
    } while (Change);
    xfree (Pos);
    return Size;
}

static void ShareJumps (const Fn* F)
/* 8-bit CPUs: a branch that does not reach its target goes to a JMP nearby that leads there. (V: the label of that JMP) */
{
    int I, J;
    int* Pos = xmalloc ((F->ICount + 1) * sizeof (int));
    int New = 0;                        /* (labels belong to the function, and it is complete) */
    Positions (F, Pos);
    for (I = 0; I < F->ICount; ++I) {
        if (F->I[I].Op == I_LABEL && F->I[I].L > New) {
            New = F->I[I].L;
        }
    }
    for (I = 0; I < F->ICount; ++I) {
        Ins* P = &F->I[I];
        int Best = 116;
        Ins* To = 0;
        if (!IsBranch (P) || P->Op == I_BRA || !P->Far || P->V) {
            continue;
        }
        for (J = 0; J < F->ICount; ++J) {
            Ins* K = &F->I[J];
            int D = Pos[J] > Pos[I] ? Pos[J] - Pos[I] : Pos[I] - Pos[J];
            if (J != I && IsBranch (K) && K->L == P->L && (K->Far || (K->Op == I_BRA && !N8_CMOS)) && D < Best) {
                Best = D;
                To = K;
            }
        }
        if (To) {
            if (To->V == 0) {
                To->V = ++New;
            }
            P->L = (int) To->V;
            P->Far = 0;
        }
    }
    xfree (Pos);
}

static void Tests (void)
/* TAX, TXA: TAX sets the flags too. LDA byte, AND #$FF only to see if it is 0: LDA of the byte before it and this one, and XBA has the flags
** of this one
*/
{
    int I;
    Bits* In = Alive ();
    for (I = 0; I + 2 < F->ICount; ++I) {
        Ins* P = &F->I[I];
        Ins* A = P + 1;
        if (((P->Op == I_TAX && A->Op == I_TXA) || (P->Op == I_TAY && A->Op == I_TYA)) && P->X == 2 && A->M == 2) {
            *A = *P;
            P->Op = DELETED;
            continue;
        }
        if (P->Op != I_LDA || P->M != 2 || P->Vol || (P->Mode != AM_MEM && P->Mode != AM_X && P->Mode != AM_Y) ||
            (P->V == 0 && (P->Zp || P->Sym == 0)) || (P->Sym == 0 && P->Mode == AM_MEM) || A->M != 2 ||
            !(A->Op == I_ZX || (A->Op == I_AND && A->Mode == AM_IMM && A->Sym == 0 && A->V == 0xFF)) ||
            HAS (&In[I + 2], L_AL) || HAS (&In[I + 2], L_AH) || !HAS (&In[I + 2], L_NZ) || SignUsed (I + 2, 0)) {
            continue;
        }
        --P->V;
        A->Op = I_XBA;
        A->Mode = AM_NONE;
        A->Sym = 0;
        A->V = 0;
    }
    xfree (In);
    Compact ();
}

int N8_Finalize (Fn* Func, int Quick)
{
    int N;
    F = Func;
    for (N = 0; N < 50 && Jumps (); ++N) {
    }
    Dead ();
    TailCalls ();
    MaxRounds = Quick ? 1 : 3;
    for (N = 0; N < 300 && !Quick && CrossJump (); ++N) {
        Jumps ();
    }
    Jumps ();
    Dead ();
    if (!Quick && Reuse ()) {
        Dead ();
    }
    if (Facts ()) {
        Jumps ();
        Dead ();
    }
    for (N = 0; N < 10 && !N8_Byte && Relax (); ++N) {
        Dead ();
    }
    Carry ();
    if (N8_Byte) {
        F->EntryM = F->EntryX = 1;
        return FarBranches ();
    }
    Modes ();
    Facts ();
    Tests ();
    Jumps ();
    F->EntryM = EntryM;
    F->EntryX = EntryX;
    return FarBranches ();
}

static int RoutineCycles (const char* Name)
/* Twice the cycles of a routine of the library, with the call */
{
    static const struct { const char* Name; int Cycles; } R[] = {
        { "n8push2", 170 }, { "n8push", 76 }, { "n8room", 60 }, { "n8subsp", 78 }, { "n8addsp", 72 }, { "n8sh", 100 }, { "n8asr", 100 },
        { "n8mul8", 150 }, { "n8mul", 360 }, { "n8umull", 480 }, { "n8smull", 560 }, { "n8udiv8", 260 }, { "n8u", 400 }, { "n8div", 400 },
        { "n8mod", 400 }, { "n8sdiv", 500 }, { "n8lmul", 900 }, { "n8ldiv", 1200 }, { "n8lu", 1200 }, { "n8lmod", 1200 }, { "n8l", 600 }
    };
    unsigned I;
    for (I = 0; I < sizeof (R) / sizeof (R[0]); ++I) {
        if (strncmp (Name, R[I].Name, strlen (R[I].Name)) == 0) {
            return R[I].Cycles;
        }
    }
    return 60;
}

static int Cycles (const Ins* I)
/* Twice the cycles of the instruction */
{
    int M16 = I->M == 2, X16 = I->X == 2, N;
    int Index = I->Op == I_LDX || I->Op == I_LDY || I->Op == I_STX || I->Op == I_STY || I->Op == I_CPX || I->Op == I_CPY;
    int Write = I->Op == I_STA || I->Op == I_STZ;
    int Modify = (I->Op >= I_INC && I->Op <= I_TRB);
    switch (I->Op) {
        case I_LABEL: case I_ADDR: return 0;
        case I_ZX:      return 4 + 2 * M16;
        case I_ASM:     return 8;
        case I_REP: case I_SEP: case I_XBA: case I_PHA: return 6;
        case I_PLA:     return 8;
        case I_JSR:     return I->Sym[0] == 'n' ? RoutineCycles (I->Sym) : 24;          /* (with the RTS) */
        case I_RTS:     return 0;
        case I_JMP: case I_BRA: return 6;
        case I_JMPX:    return 12;
        case I_MVN:     return 100;
        default:        break;
    }
    if (IsBranch (I)) {
        return I->Far ? 7 : 5;
    }
    if (Index) {
        M16 = X16;
    }
    switch (I->Mode) {
        case AM_NONE: case AM_ACC: return 4;
        case AM_IMM:    return 4 + 2 * M16;
        case AM_MEM:    N = I->Zp ? 6 : 8; break;
        case AM_X:      N = I->Zp ? 8 : 8 + (X16 || Write); break;
        case AM_Y:      N = 8 + (X16 || Write); break;
        case AM_IND:    N = 10; break;
        default:        N = 10 + (X16 || Write); break;
    }
    return N + 2 * M16 + (Modify ? 4 + 2 * M16 : 0);
}

#define ALWAYS          64

static void HowOften (const unsigned char* D, unsigned char* P)
/* How often is each instruction reached when its loop (D: the depth) goes round once? In 1/64. An IF goes both ways alike, and
** one that leaves the loop is seldom true. */
{
    int I, Cur = ALWAYS, Last = ALWAYS, Entry[6];
    int* In = xmalloc ((F->ICount + 1) * sizeof (int));
    memset (In, 0, (F->ICount + 1) * sizeof (int));
    for (I = 0; I < 6; ++I) {
        Entry[I] = ALWAYS;
    }
    for (I = 0; I < F->ICount; ++I) {
        const Ins* K = &F->I[I];
        int Before = I ? D[I - 1] : 0, J;
        if (D[I] < Before) {
            Cur = Cur ? Entry[Before] : 0;                              /* the end of a loop */
        }
        if (K->Op == I_LABEL) {
            Cur += In[I];
            if (Cur > ALWAYS) { Cur = ALWAYS; }
            if (Cur == 0) { Cur = Last; }                               /* only reached from below: a loop with its test at the end */
        }
        for (J = Before + 1; J <= D[I]; ++J) {
            Entry[J] = Cur;
        }
        P[I] = Cur > 2 ? Cur : 2;
        if (Cur) { Last = Cur; }
        if (IsBranch (K) || K->Op == I_ADDR) {
            J = LabelPos[K->L & 0xFFFF];
            if (J > I && D[J] < D[I]) {
                if (In[J] < Entry[D[I]]) { In[J] = Entry[D[I]]; }
            } else if (J > I) {
                int Part = K->Op == I_BRA ? Cur : K->Op == I_ADDR ? Last / 4 : Cur / 2;
                In[J] += Part;
                Cur -= K->Op == I_ADDR ? 0 : Part;
            }
        }
        if (IsEnd (K)) {
            Cur = 0;
        }
    }
    xfree (In);
}

int64_t N8_Cost (const Fn* Fu, int Size)
/* Size and speed as one number: a loop runs eight times, a byte costs as much as two cycles in a loop */
{
    int I, J;
    int64_t Sum = 0;
    unsigned char* P = xmalloc (Fu->ICount + 1);
    unsigned char* D = xmalloc (Fu->ICount + 1);
    F = (Fn*) Fu;
    memset (D, 0, Fu->ICount + 1);
    FindLabels ();
    for (I = 0; I < F->ICount; ++I) {
        if (IsBranch (&F->I[I])) {
            for (J = LabelPos[F->I[I].L & 0xFFFF]; J <= I; ++J) {
                if (D[J] < 4) {
                    ++D[J];
                }
            }
        }
    }
    HowOften (D, P);
    for (I = 0; I < F->ICount; ++I) {
        Sum += (int64_t) Cycles (&F->I[I]) * P[I] << (3 * D[I]);
    }
    xfree (D);
    xfree (P);
    return Sum / ALWAYS + (IS_SMALL (F) ? INT64_C (60) : INT64_C (3)) * Size;
}

/*****************************************************************************/
/*                                   output                                  */
/*****************************************************************************/

void N8_Print (const Fn* Fu, FILE* Out)
{
    static const char* const Names[] = {
        "", "and", "", "", "lda", "sta", "ldx", "stx", "ldy", "sty", "stz", "adc", "sbc", "and", "ora", "eor", "cmp", "cpx", "cpy",
        "inc", "dec", "asl", "lsr", "rol", "ror", "tsb", "trb", "bit", "inx", "iny", "dex", "dey", "tax", "tay", "txa", "tya", "txy",
        "tyx", "tdc", "xba", "clc", "sec", "mvn", "jsr", "jmp", "jmp", "rts", "bra", "beq", "bne", "bcc", "bcs", "bmi", "bpl", "bvc",
        "bvs", "rep", "sep", "pha", "pla"
    };
    int I, M = Fu->EntryM, X = Fu->EntryX;
    if (N8_Byte) {
        M = X = 0;
        ShareJumps (Fu);
    } else {
        fprintf (Out, "\t.a%d\n\t.i%d\n", 8 * M, 8 * X);
    }
    for (I = 0; I < Fu->ICount; ++I) {
        const Ins* P = &Fu->I[I];
        char Opnd[600];
        int W = P->Op == I_LDX || P->Op == I_LDY || P->Op == I_CPX || P->Op == I_CPY ? P->X : P->M;
        int Half;
        if (P->Op != I_REP && P->Op != I_SEP && !N8_Byte) {
            if (P->M != M) {
                M = P->M;
                fprintf (Out, M == 2 ? "\t.a16\n" : "\t.a8\n");
            }
            if (P->X != X) {
                X = P->X;
                fprintf (Out, X == 2 ? "\t.i16\n" : "\t.i8\n");
            }
        }
        if (P->Op == I_LABEL) {
            fprintf (Out, "%s:\n", LocalLabelName (P->L));
            continue;
        }
        if (P->Op == I_ASM) {
            fprintf (Out, "\t%s\n", P->Sym);
            continue;
        }
        if (P->Op == I_ADDR) {
            fprintf (Out, N8_Byte && !N8_CMOS ? "\t.addr\t%s-1\n" : "\t.addr\t%s\n", LocalLabelName (P->L));
            continue;
        }
        if (P->Op == I_ZX) {
            fprintf (Out, M == 2 ? "\tand\t#$00FF\n" : "\tand\t#$FF\n");
            continue;
        }
        if (P->Op == I_MVN) {
            fprintf (Out, "\tmvn\t#0,#0\n");
            continue;
        }
        if (P->Op == I_REP || P->Op == I_SEP) {
            fprintf (Out, "\t%s\t#$%02lX\n", Names[P->Op], (unsigned long) P->V);
            if (P->V & 0x20) { M = P->Op == I_REP ? 2 : 1; }
            if (P->V & 0x10) { X = P->Op == I_REP ? 2 : 1; }
            if (P->V & 0x20) { fprintf (Out, M == 2 ? "\t.a16\n" : "\t.a8\n"); }
            if (P->V & 0x10) { fprintf (Out, X == 2 ? "\t.i16\n" : "\t.i8\n"); }
            continue;
        }
        if (P->Op == I_JMPX && N8_Byte && !N8_CMOS) {            /* (the table holds the addresses less one) */
            const char* T = LocalLabelName (P->L);
            fprintf (Out, "\tlda\t%s+1,x\n\tpha\n\tlda\t%s,x\n\tpha\n\trts\n", T, T);
            continue;
        }
        if (P->Op == I_JMPX) {
            fprintf (Out, "\tjmp\t(%s,x)\n", LocalLabelName (P->L));
            continue;
        }
        if (IsBranch (P)) {
            if (P->Op == I_BRA && (P->Far || (N8_Byte && !N8_CMOS))) {
                if (P->V) {
                    fprintf (Out, "%s:\n", LocalLabelName ((unsigned) P->V));
                }
                fprintf (Out, "\tjmp\t%s\n", LocalLabelName (P->L));
            } else if (P->Far) {
                fprintf (Out, "\t%s\t*+5\n", Names[InverseBranch (P->Op)]);
                if (P->V) {
                    fprintf (Out, "%s:\n", LocalLabelName ((unsigned) P->V));
                }
                fprintf (Out, "\tjmp\t%s\n", LocalLabelName (P->L));
            } else {
                fprintf (Out, "\t%s\t%s\n", Names[P->Op], LocalLabelName (P->L));
            }
            continue;
        }
        if (P->Sym) {
            /* (the zero page of the HuC6280 is at $2000 for a pointer) */
            long V = (long) P->V + (CPU == CPU_HUC6280 && (P->Mode == AM_IMM || P->Mode == AM_Y) && strcmp (P->Sym, "zframe") == 0 ? 0x2000 : 0);
            if (V && ((P->Mode == AM_IMM && P->L == 0) || (V < 0 && P->Mode != AM_MEM && P->Mode != AM_INDY && P->Mode != AM_IND))) {
                sprintf (Opnd, ".loword(%.500s%+ld)", P->Sym, V);       /* (it may be below 0) */
            } else if (V) {
                sprintf (Opnd, "%.500s%+ld", P->Sym, V);
            } else {
                sprintf (Opnd, "%.500s", P->Sym);
            }
        } else if (P->Mode == AM_IMM) {
            sprintf (Opnd, W == 2 ? "$%04lX" : "$%02lX", (unsigned long) P->V & (W == 2 ? 0xFFFF : 0xFF));
        } else {
            sprintf (Opnd, P->Zp ? "$%02lX" : "$%04lX", (unsigned long) P->V);
        }
        switch (P->Mode) {
            case AM_NONE: fprintf (Out, "\t%s\n", Names[P->Op]); break;
            case AM_ACC:  fprintf (Out, "\t%s\ta\n", Names[P->Op]); break;
            case AM_IMM:
                Half = P->L ? P->L : P->Sym && W == 1;
                fprintf (Out, "\t%s\t#%s%s%s\n", Names[P->Op], Half == 1 ? "<(" : Half ? ">(" : "", Opnd, Half ? ")" : "");
                break;
            case AM_MEM:  fprintf (Out, "\t%s\t%s\n", Names[P->Op], Opnd); break;
            case AM_X:    fprintf (Out, "\t%s\t%s,x\n", Names[P->Op], Opnd); break;
            case AM_Y:    fprintf (Out, "\t%s\t%s%s,y\n", Names[P->Op], P->Sym ? "" : "a:", Opnd); break;
            case AM_IND:  fprintf (Out, "\t%s\t(%s)\n", Names[P->Op], Opnd); break;
            default:      fprintf (Out, "\t%s\t(%s),y\n", Names[P->Op], Opnd); break;
        }
    }
    if (!N8_Byte) {
        fprintf (Out, "\t.a8\n\t.i8\n");
    }
}

void N8_Votes (const Fn* Fu, FILE* Out)
{
    int I, J;
    fprintf (Out, "V %s %d %d\n", Fu->Name, Fu->EntryM, Fu->EntryX);
    for (I = 0; I < Fu->ICount; ++I) {
        const Ins* P = &Fu->I[I];
        if (P->Op == I_RTS) {
            fprintf (Out, "W %s %d %d\n", Fu->Name, P->M, P->X);
        } else if (P->Op == I_JMP && strcmp (P->Sym, "n8addsp") == 0) {
            fprintf (Out, "W %s 2 2\n", Fu->Name);
        } else if ((P->Op == I_JSR || P->Op == I_JMP) && P->Sym[0] == '_') {
            int M = P->MOut ? 0 : P->M, X = P->XOut ? 0 : P->X;
            if (M == 0) {
                if (P->Op == I_JMP) {
                    fprintf (Out, "W %s 1 1\n", Fu->Name);
                }
                continue;
            }
            fprintf (Out, "V %s %d %d\n", P->Sym + 1, M, X);
            if (P->Op == I_JMP) {
                continue;
            }
            for (J = I + 1; J < Fu->ICount && J < I + 5; ++J) {         /* what is wanted soon after it? */
                const Ins* K = &Fu->I[J];
                if (K->Op == I_REP || K->Op == I_SEP) {
                    if (K->V & 0x20) { M = K->Op == I_REP ? 2 : 1; }
                    if (K->V & 0x10) { X = K->Op == I_REP ? 2 : 1; }
                    break;
                }
                if (IsBranch (K) || K->Op == I_JSR || IsEnd (K)) {
                    break;
                }
            }
            fprintf (Out, "W %s %d %d\n", P->Sym + 1, M, X);
        }
    }
}

int N8_Length (const Ins* P)
{
    return Length (P, P->M == 2) + (P->Far ? P->Op == I_BRA ? 1 : 3 : 0);
}

int N8_SameIns (const Ins* A, const Ins* B)
{
    return Same (A, B);
}

void N8_Reach (Fn* Fu)
{
    F = Fu;
    FarBranches ();
}
