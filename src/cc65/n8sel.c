/*****************************************************************************/
/*                                                                           */
/*                                 n8sel.c                                  */
/*                                                                           */
/*              65816 code generator: a place for each variable              */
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



/* n8sel.c - code generator for the 8-bit CPUs (6502, 65C02), part 4: instructions for the statements. See n816.h
**
** Every value is a row of bytes ("lanes", 0 is the lowest). Lane () gives one of them as a tree of its own whose nodes have Size 1:
** a number, half of an address, a byte of a variable or of memory, or an operation on such bytes. Where the bytes depend on each
** other through the carry (sums, shifts), Wide () works them out in a row. What A, X, Y and the flags hold is known as such trees,
** so nothing is loaded twice.
**
** Nodes made here live until the next N8_Select8 (); the trees of the statements are only read.
*/

#include <stdlib.h>
#include <string.h>

/* common */
#include "check.h"
#include "xmalloc.h"

/* cc65 */
#include "asmlabel.h"
#include "error.h"
#include "segments.h"
#include "codeseg.h"
#include "n816.h"

static Fn* F;                           /* the function in work */

/*****************************************************************************/
/*                                   nodes                                   */
/*****************************************************************************/

#define POOL 4096
typedef struct Pool Pool;
struct Pool { Pool* Next; Node N[POOL]; };
static Pool* Pools;
static Pool* PoolNow;
static int PoolUsed;

static Node* Mk (nop_t Op, int Size, Node* A, Node* B)
{
    Node* N;
    if (PoolNow == 0 || PoolUsed == POOL) {
        Pool* P = PoolNow ? PoolNow->Next : Pools;
        if (P == 0) {
            P = xmalloc (sizeof (Pool));
            P->Next = 0;
            if (PoolNow) { PoolNow->Next = P; } else { Pools = P; }
        }
        PoolNow = P;
        PoolUsed = 0;
    }
    N = &PoolNow->N[PoolUsed++];
    memset (N, 0, sizeof (*N));
    N->Op = Op;
    N->Size = Size;
    N->A = A;
    N->B = B;
    return N;
}

static Node* Num (int64_t V, int Size)
{
    Node* N = Mk (N_CONST, Size, 0, 0);
    N->V = Size == 1 ? V & 0xFF : V;
    return N;
}

static Node* RegNode (int R)
{
    Node* N = Mk (N_VREG, F->V[R].Size, 0, 0);
    N->R = R;
    return N;
}

static Node* RegLane (int R, int K)
{
    Node* N = Mk (N_VREG, 1, 0, 0);
    N->R = R;
    N->V = K;
    return N;
}

static Node* AddrNode (Sym8* S, int64_t V)
{
    Node* N = Mk (N_ADDR, 2, 0, 0);
    N->S = S;
    N->V = V;
    return N;
}

static int IsNum (const Node* N, int64_t V)
{
    return N && N->Op == N_CONST && N->V == V;
}

static Node* Plus (Node* A, int64_t K)
/* An address some bytes further */
{
    Node* N;
    if (K == 0) {
        return A;
    }
    switch (A->Op) {
        case N_CONST:
            return Num (A->V + K, 2);
        case N_ADDR:
            N = Mk (N_ADDR, 2, 0, 0);
            *N = *A;
            N->V += K;
            return N;
        case N_ADD:
            if (A->B->Op == N_CONST || A->B->Op == N_ADDR) {
                return Mk (N_ADD, 2, A->A, Plus (A->B, K));
            }
            break;
        default:
            break;
    }
    return Mk (N_ADD, 2, A, Num (K, 2));
}

static Node* Bin (nop_t Op, Node* A, Node* B)
/* An operation on two bytes */
{
    if (A == 0 || B == 0) {
        /* 0 AND something that has no simple lane */
        return Op == N_AND && (IsNum (A, 0) || IsNum (B, 0)) ? Num (0, 1) : 0;
    }
    if (A->Op == N_CONST && B->Op == N_CONST) {
        switch (Op) {
            case N_ADD: return Num (A->V + B->V, 1);
            case N_SUB: return Num (A->V - B->V, 1);
            case N_AND: return Num (A->V & B->V, 1);
            case N_OR:  return Num (A->V | B->V, 1);
            case N_XOR: return Num (A->V ^ B->V, 1);
            case N_SHL: return Num (B->V > 7 ? 0 : A->V << B->V, 1);
            case N_SHR: return Num (B->V > 7 ? 0 : A->V >> B->V, 1);
            case N_ASR: return Num ((int64_t) (signed char) A->V >> (B->V > 7 ? 7 : B->V), 1);
            default:    break;
        }
    }
    if (A->Op == N_CONST && Op != N_SUB && Op != N_SHL && Op != N_SHR && Op != N_ASR) {
        Node* T = A;
        A = B;
        B = T;
    }
    if (Op == N_SUB && B->Op == N_CONST) {
        Op = N_ADD;
        B = Num (-B->V, 1);
    }
    if (B->Op == N_CONST) {
        if (B->V == 0) {
            return Op == N_AND ? B : A;
        }
        if (Op == N_AND && B->V == 0xFF) {
            return A;
        }
        if (Op == N_OR && B->V == 0xFF) {
            return B;
        }
        if ((Op == N_AND || Op == N_ADD || Op == N_XOR || Op == N_OR) && A->Op == Op && A->B->Op == N_CONST) {
            return Bin (Op, A->A, Bin (Op, A->B, B));
        }
        if (Op == N_AND && A->Op == N_SHR && A->B->Op == N_CONST && (B->V | (0xFF >> A->B->V)) == B->V) {
            return A;
        }
        if (Op == N_AND && A->Op == N_SHL && A->B->Op == N_CONST && (B->V | (0xFF << A->B->V & 0xFF)) == B->V) {
            return A;
        }
    }
    if ((Op == N_AND || Op == N_OR) && N8_SameTree (A, B)) {
        return A;
    }
    return Mk (Op, 1, A, B);
}

/*****************************************************************************/
/*                         what is in the registers                          */
/*****************************************************************************/

#define ALTS 6
typedef struct {
    Node* T[ALTS];                      /* bytes that it is equal to */
    int N;
    int Var;                            /* 1 + the variable whose lowest byte lives in the register, if its value is there now */
} Reg;
#define MEMOS           3
typedef struct {
    Reg R[3];                           /* REG_A, REG_X, REG_Y */
    int Flag;                           /* N and Z are those of: 1 + register, 0 = not known */
    Node* FlagT;                        /* .. or of this byte */
    struct { Node* From; int R; } Memo[MEMOS];          /* pointers in temporary bytes: worth to be used again */
    int             MemoN;
} State;
static State Now;
static int Failed;                      /* too few places for temporary values: the line where it was found */
static int Pin[3];                      /* the register holds an index that is needed */
static int Keep[3];                     /* 1 + the variable living there that this statement or a later one reads */
static int* LiveVar[3];                 /* .. alive before each statement */
static int* OutVar[3];                  /* .. behind it */
static int LoopDepth;                   /* of the statement in work */
static int Pushed;                      /* bytes on the C stack for a call in work */
static int TempUsed;                    /* bits: bytes of the scratch bytes for temporary values */

typedef struct { State S; int Seen; } LState;
static LState* LStates;                 /* at labels */
static int* LCount;                     /* jumps to each label */

static int LaneReg (int R, int64_t K)
/* The register in which this byte of the variable lives, -1: none */
{
    const VReg* V = &F->V[R];
    return K == 0 && V->Loc >= LOC_REG ? V->Loc - LOC_REG : -1;
}

static int Holds (int R, const Node* N)
{
    const Reg* G = &Now.R[R];
    int I;
    if (N->Op == N_VREG && G->Var == N->R + 1 && N->V == 0) {
        return 1;
    }
    for (I = 0; I < G->N; ++I) {
        if (N8_SameTree (G->T[I], N)) {
            return 1;
        }
    }
    return 0;
}

static int Reserved (int R)
/* Does the value of a variable live there that is still needed? */
{
    return Now.R[R].Var && Keep[R] == Now.R[R].Var;
}

static void Lose (int R)
{
    Now.R[R].N = Now.R[R].Var = 0;
    if (Now.Flag == R + 1) {
        Now.Flag = 0;
    }
}

static void AddTree (int R, Node* N)
{
    Reg* G = &Now.R[R];
    if (N->Op == N_VREG && LaneReg (N->R, N->V) == R) {
        G->Var = N->R + 1;
        return;
    }
    if (N8_HasLoad (N, 1) || Holds (R, N)) {
        return;
    }
    if (G->N == ALTS) {
        memmove (G->T, G->T + 1, (ALTS - 1) * sizeof (Node*));
        --G->N;
    }
    G->T[G->N++] = N;
}

static void SetTree (int R, Node* N)
{
    Now.R[R].N = Now.R[R].Var = 0;
    if (N) {
        AddTree (R, N);
    }
}

static int UsesLane (const Node* N, int R, int64_t K)
/* Does the tree use this byte of the variable? */
{
    if (N == 0) {
        return 0;
    }
    if (N->Op == N_VREG) {
        return N->R == R && (N->Size > 1 || N->V == K);
    }
    return UsesLane (N->A, R, K) || UsesLane (N->B, R, K);
}

static void DropMemo (int I)
{
    for (--Now.MemoN; I < Now.MemoN; ++I) {
        Now.Memo[I] = Now.Memo[I + 1];
    }
}

static void KillLane (int R, int64_t K)
{
    int I, J;
    for (I = Now.MemoN - 1; I >= 0; --I) {
        if (Now.Memo[I].R == R || UsesLane (Now.Memo[I].From, R, K)) {
            DropMemo (I);
        }
    }
    for (J = 0; J < 3; ++J) {
        Reg* G = &Now.R[J];
        int N = 0;
        if (G->Var == R + 1 && K == 0) {
            G->Var = 0;
        }
        for (I = 0; I < G->N; ++I) {
            if (!UsesLane (G->T[I], R, K)) {
                G->T[N++] = G->T[I];
            }
        }
        G->N = N;
    }
    if (Now.FlagT && UsesLane (Now.FlagT, R, K)) {
        Now.FlagT = 0;
    }
}

static void KillMem (const Node* Addr, int Size)
/* Addr = 0: all memory */
{
    int I, J;
    for (I = Now.MemoN - 1; I >= 0; --I) {
        if (N8_Reads (Now.Memo[I].From, Addr, Size)) {
            DropMemo (I);
        }
    }
    for (J = 0; J < 3; ++J) {
        Reg* G = &Now.R[J];
        int N = 0;
        for (I = 0; I < G->N; ++I) {
            if (!N8_Reads (G->T[I], Addr, Size)) {
                G->T[N++] = G->T[I];
            }
        }
        G->N = N;
    }
    if (Now.FlagT && N8_Reads (Now.FlagT, Addr, Size)) {
        Now.FlagT = 0;
    }
}

static void ForgetAll (void)
{
    memset (&Now, 0, sizeof (Now));
}

static void Meet (State* A, const State* B)
/* What is known on both ways */
{
    int I, J, K;
    for (K = 0; K < 3; ++K) {
        Reg* X = &A->R[K];
        const Reg* Y = &B->R[K];
        int N = 0;
        if (X->Var != Y->Var) {
            X->Var = 0;
        }
        for (I = 0; I < X->N; ++I) {
            for (J = 0; J < Y->N; ++J) {
                if (N8_SameTree (X->T[I], Y->T[J])) {
                    X->T[N++] = X->T[I];
                    break;
                }
            }
        }
        X->N = N;
    }
    for (I = K = 0; I < A->MemoN; ++I) {
        for (J = 0; J < B->MemoN && (A->Memo[I].R != B->Memo[J].R || !N8_SameTree (A->Memo[I].From, B->Memo[J].From)); ++J) {
        }
        if (J < B->MemoN) {
            A->Memo[K++] = A->Memo[I];
        }
    }
    A->MemoN = K;
    A->Flag = 0;
    A->FlagT = 0;
}

/* A statement may jump to its target from several places, and to a label of its own */
typedef struct { State S; int Seen; } Ways;
static Ways ToTarget;                   /* of the branch in work */

static void AddWay (Ways* W)
{
    if (W->Seen++ == 0) {
        W->S = Now;
    } else {
        Meet (&W->S, &Now);
    }
}

static void JoinWays (const Ways* W)
/* The label, reached from above as well */
{
    if (W->Seen) {
        Meet (&Now, &W->S);
    }
}

static void ToLabel (int L)
/* A jump to a label: note what is known */
{
    LState* S = &LStates[L & 0xFFFF];
    if (S->Seen++ == 0) {
        S->S = Now;
        S->S.Flag = 0;
        S->S.FlagT = 0;
    } else {
        Meet (&S->S, &Now);
    }
}

/*****************************************************************************/
/*                                instructions                               */
/*****************************************************************************/

typedef struct {
    iam_t           Mode;
    const char*     Sym;
    int64_t         V;
    int             L;                  /* AM_IMM: 1 = the low byte of the address, 2 = the high one */
    int             Zp, Vol;
    int             Need;               /* 1: an index in X or Y, 2: a pointer in the zero page with an index in Y */
    Node*           Idx;                /* a byte */
} Opnd;

static Ins* Emit (iop_t Op, iam_t Mode)
{
    Ins* I;
    if (F->ICount == F->IMax) {
        F->IMax = F->IMax ? 2 * F->IMax : 256;
        F->I = xrealloc (F->I, F->IMax * sizeof (Ins));
    }
    I = &F->I[F->ICount++];
    memset (I, 0, sizeof (Ins));
    I->Op = Op;
    I->Mode = Mode;
    I->M = I->X = I->MOut = I->XOut = Op != I_LABEL && Op != I_ADDR;
    switch (Op) {
        case I_LDA: case I_ADC: case I_SBC: case I_AND: case I_ORA: case I_EOR: case I_TXA: case I_TYA:
            Now.Flag = 1 + REG_A;
            Now.FlagT = 0;
            break;
        case I_LDX: case I_INX: case I_DEX: case I_TAX:
            Now.Flag = 1 + REG_X;
            Now.FlagT = 0;
            break;
        case I_LDY: case I_INY: case I_DEY: case I_TAY:
            Now.Flag = 1 + REG_Y;
            Now.FlagT = 0;
            break;
        case I_INC: case I_DEC: case I_ASL: case I_LSR: case I_ROL: case I_ROR:
            Now.Flag = Mode == AM_ACC ? 1 + REG_A : 0;
            Now.FlagT = 0;
            break;
        case I_STA: case I_STX: case I_STY: case I_STZ: case I_CLC: case I_SEC: case I_BRA: case I_BEQ: case I_BNE: case I_BCC: case I_BCS:
        case I_BMI: case I_BPL: case I_BVC: case I_BVS:
            break;
        default:
            Now.Flag = 0;
            Now.FlagT = 0;
            break;
    }
    return I;
}

static void Op0 (iop_t Op)
{
    Emit (Op, AM_NONE);
}

static void Acc (iop_t Op)
/* on A. The 6502 has no INC A, DEC A */
{
    if ((Op == I_INC || Op == I_DEC) && !N8_CMOS) {
        Op0 (I_CLC);
        Emit (I_ADC, AM_IMM)->V = Op == I_INC ? 1 : 0xFF;
    } else {
        Emit (Op, AM_ACC);
    }
    Now.R[REG_A].N = Now.R[REG_A].Var = 0;
}

static void Imm (iop_t Op, int64_t V)
{
    Emit (Op, AM_IMM)->V = V & 0xFF;
}

static void Label (int L)
{
    Emit (I_LABEL, AM_NONE)->L = L;
}

static void Branch (iop_t Op, int L)
{
    Emit (Op, AM_NONE)->L = L;
}

static void BranchTo (iop_t Op, int L)
/* .. to the target of the condition */
{
    Branch (Op, L);
    AddWay (&ToTarget);
}

static void Call (const char* Name)
/* A routine of the library */
{
    Emit (I_JSR, AM_MEM)->Sym = Name;
    Now.MemoN = 0;
}

/*****************************************************************************/
/*                                  operands                                 */
/*****************************************************************************/

static const char* const ScratchName[SCRATCH_SIZE / 2] = {
    "sreg", "regsave", "regsave+2", "ptr1", "ptr2", "ptr3", "ptr4", "tmp1", "tmp3"
};

static Opnd StaticPlace (int Loc)
{
    Opnd O;
    int L = LOC_OFFS (Loc);
    memset (&O, 0, sizeof (O));
    O.Mode = AM_MEM;
    switch (LOC_KIND (Loc)) {
        case LOC_SCRATCH:
            O.Sym = ScratchName[L / 2];
            O.V = L & 1;
            O.Zp = 1;
            break;
        case LOC_ZP:
            O.Sym = "zframe";
            O.V = L;
            O.Zp = 1;
            break;
        case LOC_ABS:
            O.Sym = "aframe";
            O.V = L;
            break;
        default: {
            static char Own[40];
            static int Label = -1;
            if (Label != F->OwnLabel) {
                sprintf (Own, "%.30s", LocalDataLabelName (F->OwnLabel));
                Label = F->OwnLabel;
            }
            O.Sym = 0;
            O.V = L;
            {
                static struct { int Label; char* Name; } Names[64];
                int I = F->OwnLabel & 63;
                if (Names[I].Name == 0 || Names[I].Label != F->OwnLabel) {
                    Names[I].Label = F->OwnLabel;
                    Names[I].Name = xstrdup (Own);
                }
                O.Sym = Names[I].Name;
            }
            break; }
    }
    return O;
}

static Opnd StackPlace (int64_t Off)
{
    Opnd O;
    memset (&O, 0, sizeof (O));
    O.Mode = AM_INDY;
    O.Sym = "c_sp";
    O.Zp = 1;
    O.Need = 2;
    O.Idx = Num (Off, 1);
    if (Off > 255) {
        Failed = __LINE__;
    }
    return O;
}

static Opnd VarPlace (int R, int64_t K)
/* Memory of a variable's byte */
{
    const VReg* V = &F->V[R];
    return V->OnStack ? StackPlace (V->Loc + K + Pushed) : StaticPlace (V->Loc + (int) K);
}

static int IsStackSym (const Node* N)
{
    return N->Op == N_ADDR && N->Size == 2 && N->S->Frame && N->S->OnStack;
}

static Node* StackPointer (void)
{
    Sym8* S = N8_Sym ("c_sp");
    S->Alone = S->Zp = 1;
    return Mk (N_LOAD, 2, AddrNode (S, 0), 0);
}

static int Remember;                    /* pointers in temporary bytes may be used again */

static int MemoBits (int I)
/* The bytes of the pointer, as in TempUsed */
{
    int L = F->V[Now.Memo[I].R].Loc - LOC_SCRATCH - SCRATCH_VARS;
    return L >= 0 && L < SCRATCH_SIZE - SCRATCH_VARS ? 3 << L : 0;
}

static void NewOwner (int R)
/* What was known of its place is gone */
{
    int I, J;
    for (J = 0; J < F->VCount; ++J) {
        if (J != R && F->V[J].Temp && F->V[J].Loc >= 0 && F->V[J].Loc < F->V[R].Loc + F->V[R].Size && F->V[R].Loc < F->V[J].Loc + F->V[J].Size) {
            for (I = 0; I < F->V[J].Size; ++I) {
                KillLane (J, I);
            }
            F->V[J].Loc = -1;
        }
    }
}

static Node* Temp (int Size)
/* New bytes of the scratch bytes for temporary values. (Free them with TempUsed = the old one.) */
{
    int I, J, R = N8_NewReg (F, Size);
    int Bits = (1 << Size) - 1, Old = 0;
    for (J = 0; J < Now.MemoN; ++J) {
        Old |= MemoBits (J);
    }
    for (J = 0; J < 2; ++J, Old = 0) {                  /* (pointers that may be of use once more go last) */
        for (I = SCRATCH_SIZE - SCRATCH_VARS - Size; I >= 0 && ((TempUsed | Old) & (Bits << I)) != 0; --I) {
        }
        if (I >= 0) {
            break;
        }
    }
    if (I < 0) {
        Failed = __LINE__;
        I = 0;
    }
    TempUsed |= Bits << I;
    F->V[R].Loc = LOC_SCRATCH + SCRATCH_VARS + I;
    F->V[R].Bytes = Size;
    F->V[R].Min = Size == 4 ? -INT64_C (2147483647) - 1 : -INT64_C (32768);
    F->V[R].Max = Size == 4 ? INT64_C (2147483647) : INT64_C (32767);
    NewOwner (R);
    F->V[R].Temp = 1;
    return RegNode (R);
}

static Node* Lane (Node* N, int K);

static int SignedByte (const VReg* V)
/* Has it only one byte, and the others are its sign? */
{
    return V->Bytes < V->Size && V->Signed;
}

static Node* Sign (Node* T)
/* $00 or $FF: the sign of the byte */
{
    if (T == 0) {
        return 0;
    }
    if (T->Op == N_ASR && T->B->Op == N_CONST) {
        T = T->A;
    }
    return Bin (N_ASR, T, Num (7, 1));
}

static int AllZero (Node* N, int From, int To)
{
    for (; From < To; ++From) {
        Node* L = Lane (N, From);
        if (!IsNum (L, 0)) {
            return 0;
        }
    }
    return 1;
}

static Node* Lane (Node* N, int K)
/* One byte of the value as a tree of its own. 0: it depends on the lower (or higher) ones through the carry, or a routine makes it */
{
    int S = N->Size, Q, R;
    Node* L;
    if (S == 1) {
        if (K) {
            return Num (0, 1);
        }
        switch (N->Op) {
            case N_CONST: return Num (N->V, 1);
            case N_VREG: case N_ADDR: case N_LOAD:
                return N;
            case N_LO: case N_EXT:
                return Lane (N->A, 0);
            case N_ADD: case N_SUB: case N_AND: case N_OR: case N_XOR:
                return Bin (N->Op, Lane (N->A, 0), Lane (N->B, 0));
            case N_SHL: case N_SHR: case N_ASR:
                return Bin (N->Op, Lane (N->A, 0), Lane (N->B, 0));
            case N_COM: return Bin (N_XOR, Lane (N->A, 0), Num (0xFF, 1));
            case N_NEG: return Bin (N_SUB, Num (0, 1), Lane (N->A, 0));
            case N_ROR:
                if (N->B->Op == N_CONST) {
                    Node* A = Lane (N->A, 0);
                    return A && (N->B->V & 7) == 0 ? A : A ? Mk (N_ROR, 1, A, Num (N->B->V & 7, 1)) : 0;
                }
                return 0;
            default:
                return IS_CMP (N->Op) ? N : 0;
        }
    }
    if (N->Op != N_CONST && N->Op != N_ADDR && N->Op != N_VREG && N->Op != N_LOAD && K > 0) {
        int64_t Min, Max;
        N8_Range (N, &Min, &Max);
        if (Min >= 0 && K < 4 && Max < INT64_C (1) << (8 * K)) {
            return Num (0, 1);
        }
    }
    switch (N->Op) {
        case N_CONST:
            return Num ((K < 4 ? N->V >> (8 * K) : 0) & 0xFF, 1);
        case N_ADDR:
            if (IsStackSym (N)) {
                return Lane (Mk (N_ADD, 2, StackPointer (), Num (N->S->Loc + N->V + Pushed, 2)), K);
            }
            L = Mk (N_ADDR, 1, 0, 0);
            L->S = N->S;
            L->V = N->V;
            L->R = K;
            return L;
        case N_VREG: {
            const VReg* V = &F->V[N->R];
            K += (int) N->V;
            if (K >= V->Bytes) {
                return SignedByte (V) ? Sign (RegLane (N->R, V->Bytes - 1)) : Num (0, 1);
            }
            return RegLane (N->R, K); }
        case N_LOAD:
            L = Mk (N_LOAD, 1, Plus (N->A, K), 0);
            L->Vol = N->Vol;
            L->R = S * 8 + K;
            return L;
        case N_EXT:
            if (K < N->A->Size) {
                return Lane (N->A, K);
            }
            return N->Uns ? Num (0, 1) : Sign (Lane (N->A, N->A->Size - 1));
        case N_LO:
            return Lane (N->A, K);
        case N_AND: case N_OR: case N_XOR:
            return Bin (N->Op, Lane (N->A, K), Lane (N->B, K));
        case N_COM:
            return Bin (N_XOR, Lane (N->A, K), Num (0xFF, 1));
        case N_ADD: case N_SUB:
            if (K == 0 || AllZero (N->B, 0, K)) {
                return Bin (N->Op, Lane (N->A, K), Lane (N->B, K));
            }
            if (N->Op == N_ADD && AllZero (N->A, 0, K)) {
                return Bin (N_ADD, Lane (N->A, K), Lane (N->B, K));
            }
            return 0;
        case N_NEG:
            return K == 0 ? Bin (N_SUB, Num (0, 1), Lane (N->A, 0)) : 0;
        case N_SHL:
            if (N->B->Op != N_CONST) {
                return 0;
            }
            Q = (int) N->B->V / 8;
            R = (int) N->B->V % 8;
            if (K < Q) {
                return Num (0, 1);
            }
            if (R == 0) {
                return Lane (N->A, K - Q);
            }
            if (K == Q) {
                return Bin (N_SHL, Lane (N->A, 0), Num (R, 1));
            }
            L = Lane (N->A, K - Q);
            if (IsNum (L, 0)) {
                return Bin (N_SHR, Lane (N->A, K - Q - 1), Num (8 - R, 1));
            }
            return 0;
        case N_SHR: case N_ASR:
            if (N->B->Op != N_CONST) {
                return 0;
            }
            Q = (int) N->B->V / 8;
            R = (int) N->B->V % 8;
            if (K + Q >= S) {
                return N->Op == N_SHR ? Num (0, 1) : Sign (Lane (N->A, S - 1));
            }
            if (R == 0) {
                return Lane (N->A, K + Q);
            }
            if (K + Q == S - 1) {
                return Bin (N->Op, Lane (N->A, S - 1), Num (R, 1));
            }
            L = Lane (N->A, K + Q + 1);
            if (IsNum (L, 0)) {
                return Bin (N_SHR, Lane (N->A, K + Q), Num (R, 1));
            }
            return 0;
        case N_ROR:
            if (N->B->Op == N_CONST && N->B->V % 8 == 0) {
                return Lane (N->A, (K + (int) N->B->V / 8) % S);
            }
            return 0;
        default:
            if (IS_CMP (N->Op)) {
                if (K) {
                    return Num (0, 1);
                }
                L = Mk (N->Op, 1, N->A, N->B);
                return L;
            }
            return 0;
    }
}

/* ---- addresses ---- */

typedef struct { Node* T[8]; int N; Sym8* S; int64_t V; int TooMany; } Sum;

static void Terms (Node* N, Sum* U)
/* An address as a sum */
{
    switch (N->Op) {
        case N_ADD:
            Terms (N->A, U);
            Terms (N->B, U);
            return;
        case N_SUB:
            if (N->B->Op == N_CONST) {
                Terms (N->A, U);
                U->V -= N->B->V;
                return;
            }
            break;
        case N_CONST:
            U->V += N->V;
            return;
        case N_ADDR:
            if (IsStackSym (N)) {
                U->V += N->S->Loc + N->V + Pushed;
                N = StackPointer ();
            } else if (U->S == 0) {
                U->S = N->S;
                U->V += N->V;
                return;
            }
            break;
        default:
            break;
    }
    if (U->N == 8) {
        U->TooMany = 1;
        return;
    }
    U->T[U->N++] = N;
}

static int CanLoad (const Node* T, int R)
/* Can X or Y get the byte without A? */
{
    if (Holds (R, T)) {
        return 1;
    }
    switch (T->Op) {
        case N_CONST: case N_ADDR:
            return 1;
        case N_VREG:
            return LaneReg (T->R, T->V) < 0 && !F->V[T->R].OnStack && F->V[T->R].Loc >= 0;
        case N_LOAD:
            return (T->A->Op == N_ADDR && !IsStackSym (T->A)) || T->A->Op == N_CONST;
        default:
            return 0;
    }
}

static Node* IndexByte (Node* T, int64_t* Max)
/* The byte, if the value is never more than one */
{
    int64_t Min;
    N8_Range (T, &Min, Max);
    return Min >= 0 && *Max <= 255 ? Lane (T, 0) : 0;
}

static Node* SmallIndex (Node* T, int64_t* Off)
/* .. or if it can be made one by a number that the address takes back: -3 to 5, a signed char */
{
    int64_t Min, Max;
    Node* L = IndexByte (T, &Max);
    if (L) {
        return L;
    }
    N8_Range (T, &Min, &Max);
    if (Min >= 0 || Max - Min > 255 || Max < 0 || (L = Lane (T, 0)) == 0) {
        return 0;
    }
    *Off += Min;
    return Min == -128 ? Bin (N_XOR, L, Num (0x80, 1)) : Bin (N_ADD, L, Num (-Min, 1));
}

static int ZpPointer (const Node* T, Opnd* O)
/* A pointer that is in the zero page */
{
    if (T->Op == N_VREG && T->Size == 2 && T->V == 0) {
        const VReg* V = &F->V[T->R];
        if (V->OnStack || V->Loc < 0 || V->Loc >= LOC_ABS || V->Bytes != 2) {
            return 0;
        }
        *O = StaticPlace (V->Loc);
        return 1;
    }
    if (T->Op == N_LOAD && !T->Vol && T->A->Op == N_ADDR && !T->A->S->Frame && T->A->S->Zp) {
        memset (O, 0, sizeof (*O));
        O->Sym = T->A->S->Name;
        O->V = T->A->V;
        O->Zp = 1;
        return 1;
    }
    return 0;
}

static int IndexReady (const Node* T, int Need)
{
    return CanLoad (T, REG_Y) || (Need == 1 && CanLoad (T, REG_X));
}

static int Decode (Node* A, int Size, Opnd* O)
/* The memory at the address, if no code is necessary for it but a load of X or Y */
{
    Sum U;
    Opnd P;
    int64_t Max;
    int I;
    memset (&P, 0, sizeof (P));
    memset (&U, 0, sizeof (U));
    memset (O, 0, sizeof (*O));
    if (A->Size != 2) {
        return 0;
    }
    Terms (A, &U);
    if (U.TooMany || U.N > 2) {
        return 0;
    }
    if (U.S && U.V < 0 && U.V + 0x10000 < U.S->Size) {
        U.V += 0x10000;                                         /* (an object of more than 32 KB) */
    }
    if (U.N == 0) {
        O->Mode = AM_MEM;
        if (U.S && U.S->Frame) {
            *O = StaticPlace (U.S->Loc);
            O->V += U.V;
        } else if (U.S) {
            O->Sym = U.S->Name;
            O->V = U.V;
            O->Zp = U.S->Zp;
        } else {
            O->V = U.V & 0xFFFF;
            O->Zp = O->V + Size <= 256;
        }
        return 1;
    }
    if (U.N == 1 && (U.S || (U.V & 0xFFFF) >= 0x200)) {         /* static, with an index */
        Node* T = U.S ? SmallIndex (U.T[0], &U.V) : IndexByte (U.T[0], &Max);
        if (T == 0 || !IndexReady (T, 1)) {
            return 0;
        }
        if (U.S && U.S->Frame) {
            *O = StaticPlace (U.S->Loc);
            O->V += U.V;
        } else {
            O->Sym = U.S ? U.S->Name : 0;
            O->V = U.S ? U.V : U.V & 0xFFFF;
            O->Zp = U.S && U.S->Zp;
        }
        O->Mode = AM_X;
        O->Need = 1;
        O->Idx = T;
        return 1;
    }
    if (U.S) {
        return 0;
    }
    for (I = 0; I < U.N; ++I) {
        if (ZpPointer (U.T[I], &P)) {
            break;
        }
    }
    if (I == U.N) {
        return 0;
    }
    *O = P;
    O->Mode = AM_INDY;
    O->Need = 2;
    if (U.N == 1) {
        if (U.V < 0 || U.V + Size > 256) {
            return 0;
        }
        O->Idx = Num (U.V, 1);
        return 1;
    }
    O->Idx = IndexByte (U.T[1 - I], &Max);
    if (O->Idx == 0 || U.V < 0 || Max + U.V + Size > 256) {
        return 0;
    }
    O->Idx = Bin (N_ADD, O->Idx, Num (U.V, 1));
    return IndexReady (O->Idx, 2);
}

static void EvalA (Node* N);
typedef struct { int R; Node* Addr; Opnd O; int Size, Vol; } Dest;
static void Wide (Node* N, Dest* D);
static Dest ToVar (int R);

typedef struct { int Temps, Cached, PinX, PinY; } Mark;
static int CacheCount;                  /* pointers that this statement has worked out */

static Mark Begin (void)
{
    Mark M;
    M.Temps = TempUsed;
    M.Cached = CacheCount;
    M.PinX = Pin[REG_X];
    M.PinY = Pin[REG_Y];
    return M;
}

static void End (Mark M, int Keeps)
/* What was necessary to work out a value is free again, but not these bytes */
{
    TempUsed = M.Temps | Keeps;
    CacheCount = M.Cached;
    Pin[REG_X] = M.PinX;
    Pin[REG_Y] = M.PinY;
}

static Node* ReadyIndex (Node* T, int Need)
/* Make the index one that a register can get without A: it goes there now, or to a temporary byte */
{
    int R;
    if (IndexReady (T, Need)) {
        for (R = REG_Y; R >= (Need == 1 ? REG_X : REG_Y); --R) {        /* (only because it is there: it must stay) */
            if (Holds (R, T) && T->Op != N_CONST && !Pin[R]) {
                Pin[R] = 1;
                break;
            }
        }
        return T;
    }
    R = Need == 1 && !Pin[REG_X] && !Reserved (REG_X) && (Pin[REG_Y] || Reserved (REG_Y) || !Holds (REG_Y, T)) ? REG_X : REG_Y;
    {
        Mark M = Begin ();
        EvalA (T);
        End (M, 0);
    }
    if (Pin[R] || Reserved (R)) {
        Node* M = Temp (1);
        Emit (I_STA, AM_MEM);
        {
            Opnd O = VarPlace (M->R, 0);
            Ins* I = &F->I[F->ICount - 1];
            I->Sym = O.Sym;
            I->V = O.V;
            I->Zp = 1;
        }
        AddTree (REG_A, M);
        return M;
    }
    Op0 (R == REG_X ? I_TAX : I_TAY);
    Now.R[R] = Now.R[REG_A];
    Now.R[R].Var = 0;
    AddTree (R, T);
    Pin[R] = 1;
    return T;
}

typedef struct { Node* From; Node* To; } Cached;
static Cached Cache[4];
static Node* WideTemp (Node* N, int Size);

static Node* PointerTo (Node* T)
{
    int I;
    Node* P;
    for (I = 0; I < CacheCount; ++I) {
        if (N8_SameTree (Cache[I].From, T)) {
            return Cache[I].To;
        }
    }
    for (I = 0, P = 0; I < Now.MemoN; ++I) {
        int Bits = MemoBits (I);
        if (Bits && (TempUsed & Bits) == 0 && N8_SameTree (Now.Memo[I].From, T)) {
            TempUsed |= Bits;
            P = RegNode (Now.Memo[I].R);
            break;
        }
    }
    if (P == 0) {
        P = WideTemp (T, 2);
        if (!Failed && Remember && !N8_HasLoad (T, 1)) {
            if (Now.MemoN == MEMOS) {
                DropMemo (0);
            }
            Now.Memo[Now.MemoN].From = T;
            Now.Memo[Now.MemoN++].R = P->R;
        }
    }
    if (CacheCount < 4) {
        Cache[CacheCount].From = T;
        Cache[CacheCount++].To = P;
    }
    return P;
}

static Node* AsWord (Node* T)
{
    Node* N;
    if (T->Size == 2) {
        return T;
    }
    N = Mk (N_EXT, 2, T, 0);
    N->Uns = 1;
    return N;
}

static Node* ReadyAddr (Node* A, int Size)
/* An address that Decode () takes; what is necessary for it is done now. A may be lost */
{
    Opnd O;
    Sum U;
    int64_t Max, M;
    int I, Index = -1;
    Node* P = 0;
    Node* T;
    if (Decode (A, Size, &O) || Failed) {
        return A;
    }
    if (A->Size != 2) {
        A = Mk (N_LO, 2, A, 0);
    }
    memset (&U, 0, sizeof (U));
    Terms (A, &U);
    if (U.TooMany) {
        return PointerTo (A);
    }
    if (U.N == 1 && (U.S || (U.V & 0xFFFF) >= 0x200) &&
        (T = U.S ? SmallIndex (U.T[0], &U.V) : IndexByte (U.T[0], &Max)) != 0) {
        T = ReadyIndex (T, 1);
        return Mk (N_ADD, 2, AsWord (T), U.S ? AddrNode (U.S, U.V) : Num (U.V, 2));
    }
    /* which part is the index? One that needs no A, if there is one */
    for (I = 0; I < U.N && U.N > (U.S == 0); ++I) {
        T = IndexByte (U.T[I], &M);
        if (T && M + Size <= 256 && (Index < 0 || (IndexReady (T, 2) && !IndexReady (Lane (U.T[Index], 0), 2)))) {
            Index = I;
            Max = M;
        }
    }
    for (I = 0; I < U.N; ++I) {
        if (I != Index) {
            P = P ? Mk (N_ADD, 2, P, U.T[I]) : U.T[I];
        }
    }
    M = 0;                              /* what is left for Y */
    if (U.S) {
        T = AddrNode (U.S, U.V);
        P = P ? Mk (N_ADD, 2, P, T) : T;
    } else if (U.V >= 0 && U.V + Size + (Index >= 0 ? Max : 0) <= 256 && (Index < 0 || IsNum (Num (U.V, 2), 0) || !ZpPointer (P, &O))) {
        M = U.V;
    } else if (U.V >= 0 && Index >= 0 && U.V + Size + Max <= 256) {
        M = U.V;
    } else {
        /* a part of the distance that is a multiple of 256 only changes the high byte */
        int64_t High = U.V & ~INT64_C (0xFF);
        if (U.V >= 0 && (U.V & 0xFF) + Size + (Index >= 0 ? Max : 0) <= 256) {
            M = U.V & 0xFF;
        } else {
            High = U.V;
        }
        P = Mk (N_ADD, 2, P, Num (High & 0xFFFF, 2));
    }
    if (!ZpPointer (P, &O)) {
        P = PointerTo (P);
    }
    if (Index >= 0) {
        T = Lane (U.T[Index], 0);
        if (M) {
            T = Bin (N_ADD, T, Num (M, 1));
        }
        T = ReadyIndex (T, 2);
        return Mk (N_ADD, 2, P, AsWord (T));
    }
    return Plus (P, M);
}

static Node* LowFirst (Node* A, int Size);

static Node* Ready (Node* N)
/* All addresses in the tree are ready for Decode () */
{
    Node* M;
    Node* A;
    Node* B;
    if (N == 0 || Failed || N->Op == N_CONST || N->Op == N_ADDR || N->Op == N_VREG) {
        return N;
    }
    if (N->Op == N_LOAD) {
        A = ReadyAddr (N->A, N->Size);
    } else {
        A = Ready (N->A);
    }
    B = Ready (N->B);
    if (N->Op == N_LOAD && N->Vol && N->Size > 1) {
        return LowFirst (A, N->Size);
    }
    if (A == N->A && B == N->B) {
        return N;
    }
    M = Mk (N->Op, N->Size, A, B);
    M->Uns = N->Uns;
    M->Vol = N->Vol;
    M->R = N->R;
    M->V = N->V;
    M->S = N->S;
    return M;
}

/* ---- X and Y ---- */

static void Index (iop_t Op, const Opnd* O)
{
    Ins* I = Emit (Op, O->Mode);
    I->Sym = O->Sym;
    I->V = O->V;
    I->L = O->L;
    I->Zp = O->Zp;
    I->Vol = O->Vol;
}

static int Get (Node* T, Opnd* O);

static void LoadIndex (int R, Node* T)
/* X or Y gets the byte; A stays */
{
    Opnd O;
    int I;
    Reg* G = &Now.R[R];
    if (Holds (R, T)) {
        return;
    }
    if (Reserved (R)) {
        Failed = __LINE__;
        return;
    }
    if (Holds (REG_A, T) && !Pin[R]) {
        Op0 (R == REG_X ? I_TAX : I_TAY);
        *G = Now.R[REG_A];
        G->Var = 0;
        AddTree (R, T);
        return;
    }
    if (T->Op == N_CONST) {                                     /* one more or less than what is there */
        for (I = 0; I < G->N && !Pin[R]; ++I) {
            if (G->T[I]->Op == N_CONST && ((G->T[I]->V + 1) & 0xFF) == T->V) {
                Op0 (R == REG_X ? I_INX : I_INY);
                SetTree (R, T);
                return;
            }
            if (G->T[I]->Op == N_CONST && ((G->T[I]->V - 1) & 0xFF) == T->V) {
                Op0 (R == REG_X ? I_DEX : I_DEY);
                SetTree (R, T);
                return;
            }
        }
    } else {
        Node* Base = T->Op == N_ADD && T->B->Op == N_CONST ? T->A : T;
        int64_t Off = Base == T ? 0 : (signed char) T->B->V;
        for (I = 0; I < G->N + 1; ++I) {
            Node* H = I < G->N ? G->T[I] : G->Var ? RegLane (G->Var - 1, 0) : 0;
            if (H) {
                Node* HB = H->Op == N_ADD && H->B->Op == N_CONST ? H->A : H;
                int64_t HO = HB == H ? 0 : (signed char) H->B->V;
                if (N8_SameTree (HB, Base) && Off - HO <= 3 && HO - Off <= 3) {
                    for (; HO < Off; ++HO) { Op0 (R == REG_X ? I_INX : I_INY); }
                    for (; HO > Off; --HO) { Op0 (R == REG_X ? I_DEX : I_DEY); }
                    SetTree (R, T);
                    return;
                }
            }
        }
        if (Base != T && Off > 0 && Off <= 3 && CanLoad (Base, R) && !Pin[R]) {
            LoadIndex (R, Base);
            for (; Off > 0; --Off) { Op0 (R == REG_X ? I_INX : I_INY); }
            SetTree (R, T);
            return;
        }
    }
    if (Pin[R] || !CanLoad (T, R) || !Get (T, &O)) {
        Failed = __LINE__;
        return;
    }
    Index (R == REG_X ? I_LDX : I_LDY, &O);
    SetTree (R, T);
}

static int OnlyX (iop_t Op)
{
    return Op == I_STZ || Op == I_INC || Op == I_DEC || (Op >= I_ASL && Op <= I_ROR) || Op == I_BIT || Op == I_LDY || Op == I_STY;
}

static void OpM (iop_t Op, const Opnd* P, int K)
/* An instruction with that operand; K: the byte behind it */
{
    Opnd O = *P;
    if (O.Need == 1) {
        int R = OnlyX (Op) ? REG_X : Op == I_LDX ? REG_Y : -1;
        if (R < 0) {
            R = Holds (REG_X, O.Idx) ? REG_X : Holds (REG_Y, O.Idx) ? REG_Y :
                Reserved (REG_X) || Pin[REG_X] || !CanLoad (O.Idx, REG_X) ? REG_Y :
                Reserved (REG_Y) || Pin[REG_Y] || !CanLoad (O.Idx, REG_Y) ? REG_X :
                Now.R[REG_X].N == 0 || Now.R[REG_Y].N ? REG_X : REG_Y;
        }
        LoadIndex (R, O.Idx);
        O.Mode = R == REG_X ? AM_X : AM_Y;
        O.V += K;
    } else if (O.Need == 2) {
        Node* T = Bin (N_ADD, O.Idx, Num (K, 1));
        if (N8_CMOS && IsNum (T, 0) && !Holds (REG_Y, T) && Op != I_LDX && Op != I_LDY && Op != I_STX && Op != I_STY) {
            O.Mode = AM_IND;
        } else {
            LoadIndex (REG_Y, T);
        }
    } else if (O.Mode == AM_MEM) {
        O.V += K;
    }
    Index (Op, &O);
}

static int Get (Node* T, Opnd* O)
/* The byte as an operand of LDA, ADC and so on. 0: it has to be worked out in A */
{
    memset (O, 0, sizeof (*O));
    switch (T->Op) {
        case N_CONST:
            O->Mode = AM_IMM;
            O->V = T->V & 0xFF;
            return 1;
        case N_ADDR:
            O->Mode = AM_IMM;
            if (T->S->Frame) {
                *O = StaticPlace (T->S->Loc);
                O->Mode = AM_IMM;
                O->Zp = 0;
                O->V += T->V;
            } else {
                O->Sym = T->S->Name;
                O->V = T->V;
            }
            O->L = 1 + T->R;
            return 1;
        case N_VREG: {
            int R = LaneReg (T->R, T->V);
            if (R == REG_A || F->V[T->R].Loc < 0) {
                return 0;
            }
            if (R >= 0) {               /* X or Y goes to a temporary byte: A and the carry stay */
                Node* M = Temp (1);
                *O = VarPlace (M->R, 0);
                if (Now.R[R].Var != T->R + 1) {
                    Failed = __LINE__;
                }
                Index (R == REG_X ? I_STX : I_STY, O);
                AddTree (R, M);
                return 1;
            }
            *O = VarPlace (T->R, T->V);
            return 1; }
        case N_LOAD:
            if (!Decode (T->A, 1, O)) {
                return 0;
            }
            O->Vol = T->Vol;
            return 1;
        default:
            return 0;
    }
}

static int IsEasy (const Node* T)
/* Would Get () take it? (without code) */
{
    Opnd O;
    switch (T->Op) {
        case N_CONST: case N_ADDR:
            return 1;
        case N_VREG:
            return LaneReg (T->R, T->V) != REG_A && F->V[T->R].Loc >= 0;
        case N_LOAD:
            return Decode (T->A, 1, &O);
        default:
            return 0;
    }
}

static int IsSafe (const Node* T)
/* Can it come to A while the carry stays? (What a register holds now may be gone when it is this byte's turn) */
{
    if (IsEasy (T)) {
        return 1;
    }
    switch (T->Op) {
        case N_VREG:
            return 1;
        case N_AND: case N_OR: case N_XOR:
            return IsSafe (T->A) && IsEasy (T->B);
        case N_ASR:
            return IsNum (T->B, 7) && IsSafe (T->A);
        default:
            return 0;
    }
}

/*****************************************************************************/
/*                                 bytes to A                                */
/*****************************************************************************/

static int TempByte (void)
/* A to a temporary byte */
{
    Node* M = Temp (1);
    Opnd O = VarPlace (M->R, 0);
    Index (I_STA, &O);
    AddTree (REG_A, M);
    return M->R;
}

static Node* ByteTemp (Node* T)
/* The byte to a temporary one */
{
    Mark M = Begin ();
    EvalA (T);
    End (M, 0);
    return RegLane (TempByte (), 0);
}

static void Bool (Node* N);

static void ShiftByte (nop_t Op, int K)
/* A by a number of bits */
{
    int I;
    if (Op == N_ASR) {
        if (K >= 7) {
            int L = N8_NewLabel ();
            Imm (I_ORA, 0x7F);
            Branch (I_BMI, L);
            Imm (I_LDA, 0);
            Label (L);
            return;
        }
        for (I = 0; I < K; ++I) {
            Imm (I_CMP, 0x80);
            Acc (I_ROR);
        }
        return;
    }
    if (Op == N_ROR) {
        if (K > 4) {
            for (I = K; I < 8; ++I) {
                Imm (I_CMP, 0x80);
                Acc (I_ROL);
            }
        } else {
            for (I = 0; I < K; ++I) {
                if (N8_CMOS || 1) {
                    Node* M = Temp (1);
                    Opnd O = VarPlace (M->R, 0);
                    Index (I_STA, &O);
                    Index (I_LSR, &O);
                    Acc (I_ROR);
                    KillLane (M->R, 0);
                }
            }
        }
        return;
    }
    if (K == 7) {
        Acc (Op == N_SHL ? I_LSR : I_ASL);
        Imm (I_LDA, 0);
        Acc (Op == N_SHL ? I_ROR : I_ROL);
    } else if (K == 6 && !IS_SMALL (F)) {
        Acc (Op == N_SHL ? I_LSR : I_ASL);
        Acc (Op == N_SHL ? I_ROR : I_ROL);
        if (Op == N_SHL) {
            Acc (I_ROR);
            Imm (I_AND, 0xC0);
        } else {
            Acc (I_ROL);
            Imm (I_AND, 3);
        }
    } else {
        for (I = 0; I < K; ++I) {
            Acc (Op == N_SHL ? I_ASL : I_LSR);
        }
    }
}

static int FreeIndex (Node* T)
/* X or Y for a loop's counter, better the one that has it */
{
    int X = !Reserved (REG_X) && !Pin[REG_X], Y = !Reserved (REG_Y) && !Pin[REG_Y];
    if (T && X && Holds (REG_X, T)) { return REG_X; }
    if (T && Y && Holds (REG_Y, T)) { return REG_Y; }
    if (X) { return REG_X; }
    if (!Y) { Failed = __LINE__; }
    return REG_Y;
}

static void EvalA (Node* N)
/* The byte to A. (Its addresses are ready.) */
{
    Opnd O;
    int R;
    CHECK (N->Size == 1);
    if (Holds (REG_A, N)) {
        return;
    }
    if (Reserved (REG_A)) {
        Failed = __LINE__;
        return;
    }
    for (R = REG_X; R <= REG_Y; ++R) {
        if (Holds (R, N) && !(N->Op == N_CONST && N->V == 0)) {
            Op0 (R == REG_X ? I_TXA : I_TYA);
            Now.R[REG_A] = Now.R[R];
            Now.R[REG_A].Var = 0;
            AddTree (REG_A, N);
            return;
        }
    }
    switch (N->Op) {
        case N_CONST: case N_ADDR: case N_LOAD: case N_VREG:
            if (N->Op == N_LOAD && !Decode (N->A, 1, &O)) {
                Node* M = Ready (N);
                if (!Decode (M->A, 1, &O)) {
                    Failed = __LINE__;
                    return;
                }
                EvalA (M);
                break;
            }
            if (!Get (N, &O)) {
                Failed = __LINE__;
                return;
            }
            OpM (I_LDA, &O, 0);
            break;
        case N_AND: case N_OR: case N_XOR: case N_ADD: {
            iop_t Op = N->Op == N_AND ? I_AND : N->Op == N_OR ? I_ORA : N->Op == N_XOR ? I_EOR : I_ADC;
            Node* A = N->A;
            Node* B = N->B;
            if (!IsEasy (B) || Holds (REG_A, B)) {
                if (IsEasy (A)) {
                    Node* T = A;
                    A = B;
                    B = T;
                } else if (!IsEasy (B)) {
                    A = Ready (A);
                    if (IsEasy (A)) {
                        Node* T = A;
                        A = B;
                        B = T;
                    } else {
                        B = ByteTemp (B);
                    }
                }
            }
            EvalA (A);
            if (Op == I_ADC) {
                if (B->Op == N_CONST && (B->V == 1 || B->V == 0xFF) && N8_CMOS) {
                    Acc (B->V == 1 ? I_INC : I_DEC);
                    break;
                }
                Op0 (I_CLC);
            }
            if (!Get (B, &O)) {
                Failed = __LINE__;
                return;
            }
            OpM (Op, &O, 0);
            break; }
        case N_SUB:
            if (!IsEasy (N->B)) {
                if (N->A->Op == N_CONST) {              /* c - x = c + ~x + 1 */
                    EvalA (N->B);
                    Imm (I_EOR, 0xFF);
                    Op0 (I_SEC);
                    Imm (I_ADC, N->A->V);
                    break;
                }
                R = ByteTemp (N->B)->R;
                EvalA (N->A);
                Op0 (I_SEC);
                O = VarPlace (R, 0);
                OpM (I_SBC, &O, 0);
                break;
            }
            EvalA (N->A);
            Op0 (I_SEC);
            if (!Get (N->B, &O)) {
                Failed = __LINE__;
                return;
            }
            OpM (I_SBC, &O, 0);
            break;
        case N_SHL: case N_SHR: case N_ASR: case N_ROR:
            if (N->B->Op == N_CONST) {
                EvalA (N->A);
                ShiftByte (N->Op, (int) N->B->V);
            } else {
                int L = N8_NewLabel (), E = N8_NewLabel ();
                Node* C = ReadyIndex (N->B, 1);
                R = FreeIndex (0);
                if (Pin[REG_X] && Holds (REG_X, C)) { Pin[REG_X] = 0; R = REG_X; }
                if (Pin[REG_Y] && Holds (REG_Y, C)) { Pin[REG_Y] = 0; R = REG_Y; }
                if (!CanLoad (C, R)) { R = REG_X + REG_Y - R; }
                EvalA (N->A);
                LoadIndex (R, C);
                if (Now.Flag != R + 1) {
                    Imm (R == REG_X ? I_CPX : I_CPY, 0);
                }
                Branch (I_BEQ, E);
                Label (L);
                ShiftByte (N->Op, 1);
                Op0 (R == REG_X ? I_DEX : I_DEY);
                Branch (I_BNE, L);
                Label (E);
                SetTree (R, Num (0, 1));
            }
            break;
        default:
            if (IS_CMP (N->Op)) {
                Bool (N);
                break;
            }
            Internal ("n8: '%s': byte operation %d", F->Name, N->Op);
    }
    SetTree (REG_A, N);
}

static void Test (Node* T)
/* N and Z tell about the byte. It is in A then, or in another register */
{
    int R;
    if (Now.FlagT && N8_SameTree (Now.FlagT, T)) {
        return;
    }
    for (R = 0; R < 3; ++R) {
        if (Holds (R, T)) {
            if (Now.Flag != R + 1) {
                Imm (R == REG_A ? I_CMP : R == REG_X ? I_CPX : I_CPY, 0);
                Now.Flag = R + 1;
            }
            return;
        }
    }
    if (Reserved (REG_A)) {
        R = FreeIndex (0);
        if (!CanLoad (T, R)) { R = REG_X + REG_Y - R; }
        LoadIndex (R, T);
        return;
    }
    EvalA (T);
    if (Now.Flag != 1 + REG_A) {
        Imm (I_CMP, 0);
        Now.Flag = 1 + REG_A;
    }
}

/*****************************************************************************/
/*                              places for results                           */
/*****************************************************************************/

static Dest ToVar (int R)
{
    Dest D;
    memset (&D, 0, sizeof (D));
    D.R = R;
    D.Size = F->V[R].Bytes;
    return D;
}

static Dest ToMem (Node* A, int Size, int Vol)
/* (the address is ready) */
{
    Dest D;
    memset (&D, 0, sizeof (D));
    D.R = -1;
    D.Addr = A;
    D.Size = Size;
    D.Vol = Vol;
    if (!Decode (A, Size, &D.O)) {
        Failed = __LINE__;
    }
    D.O.Vol = Vol;
    return D;
}

static Node* Self (const Dest* D, int K)
/* The byte that is there */
{
    Node* L;
    if (D->R >= 0) {
        return RegLane (D->R, K);
    }
    L = Mk (N_LOAD, 1, Plus (D->Addr, K), 0);
    L->Vol = D->Vol;
    L->R = D->Size * 8 + K;
    return L;
}

static Opnd PlaceOf (const Dest* D, int K)
{
    Opnd O;
    if (D->R >= 0) {
        return VarPlace (D->R, K);
    }
    O = D->O;
    if (O.Need == 2) {
        O.Idx = Bin (N_ADD, O.Idx, Num (K, 1));
    } else {
        O.V += K;
    }
    return O;
}

static void Written (const Dest* D, int K)
/* That byte has got another value: what was known of it is wrong */
{
    if (D->R >= 0) {
        KillLane (D->R, K);
    } else {
        KillMem (Plus (D->Addr, K), 1);
    }
}

static void NoteByte (const Dest* D, int K, int R)
/* .. and it is what the register holds */
{
    if (D->Vol || (D->R < 0 && N8_Reads (D->Addr, Plus (D->Addr, K), 1))) {
        return;
    }
    AddTree (R, Self (D, K));
}

static void PutA (const Dest* D, int K)
/* A goes there */
{
    int R = D->R >= 0 ? LaneReg (D->R, K) : -1;
    if (R >= 0) {
        if (R != REG_A) {
            if (Pin[R]) {
                Failed = __LINE__;
            }
            Op0 (R == REG_X ? I_TAX : I_TAY);
            Written (D, K);
            Now.R[R] = Now.R[REG_A];
        } else {
            Written (D, K);
        }
        Now.R[R].Var = D->R + 1;
        return;
    }
    if (D->R >= 0 && F->V[D->R].Loc < 0) {
        return;
    }
    {
        Opnd O = PlaceOf (D, K);
        OpM (I_STA, &O, 0);
    }
    Written (D, K);
    NoteByte (D, K, REG_A);
}

static int CanRmw (const Dest* D, int K)
/* Can INC, ASL and so on work on it there? */
{
    if (D->Vol) {
        return 0;
    }
    if (D->R >= 0) {
        return !F->V[D->R].OnStack && LaneReg (D->R, K) < 0 && F->V[D->R].Loc >= 0;
    }
    return D->O.Need == 0 || (D->O.Need == 1 && CanLoad (D->O.Idx, REG_X) && (Holds (REG_X, D->O.Idx) || (!Reserved (REG_X) && !Pin[REG_X])));
}

static void Rmw (iop_t Op, const Dest* D, int K)
{
    Opnd O = PlaceOf (D, K);
    OpM (Op, &O, 0);
    Written (D, K);
    Now.Flag = 0;
    Now.FlagT = D->Vol || N8_HasLoad (Self (D, K), 1) ? 0 : Self (D, K);
}

static void Put (const Dest* D, int K, Node* T)
/* The byte goes there */
{
    Node* S = Self (D, K);
    Opnd O;
    int R, To = D->R >= 0 ? LaneReg (D->R, K) : -1;
    if (!D->Vol && N8_SameTree (S, T)) {
        return;
    }
    if (D->R >= 0 && F->V[D->R].Loc < 0) {
        return;
    }
    if (To < 0 && D->R >= 0 && T->Op == N_VREG && LaneReg (T->R, T->V) < 0 && F->V[T->R].Loc >= 0 && F->V[T->R].OnStack == F->V[D->R].OnStack &&
        F->V[T->R].Loc + T->V == F->V[D->R].Loc + K && T->V < F->V[T->R].Bytes) {
        int H[3];                       /* it is at that place already, with another name */
        for (R = 0; R < 3; ++R) { H[R] = Holds (R, T); }
        KillLane (D->R, K);
        for (R = 0; R < 3; ++R) {
            if (H[R]) { AddTree (R, S); }
        }
        return;
    }
    if (To > REG_A) {                   /* X or Y */
        int64_t Step = T->Op == N_ADD && T->B->Op == N_CONST && N8_SameTree (T->A, S) ? (signed char) T->B->V : 0;
        if (Step && Step >= -3 && Step <= 3 && Now.R[To].Var == D->R + 1 && !Holds (REG_A, T)) {
            for (; Step > 0; --Step) { Op0 (To == REG_X ? I_INX : I_INY); }
            for (; Step < 0; ++Step) { Op0 (To == REG_X ? I_DEX : I_DEY); }
            Written (D, K);
            SetTree (To, S);
            return;
        }
        if (!Holds (REG_A, T) && CanLoad (T, To) && !Pin[To]) {
            int Old = Keep[To];
            if (Keep[To] == D->R + 1) { Keep[To] = 0; }         /* (its old value goes) */
            LoadIndex (To, T);
            Keep[To] = Old;
            KillLane (D->R, K);
            Now.R[To].Var = D->R + 1;
            return;
        }
        if (T->Op == N_LOAD && !Holds (REG_A, T) && Decode (T->A, 1, &O) && O.Need == 1 && !Pin[To] &&
            (Holds (REG_X + REG_Y - To, O.Idx) || (CanLoad (O.Idx, REG_X + REG_Y - To) && !Reserved (REG_X + REG_Y - To) && !Pin[REG_X + REG_Y - To]))) {
            LoadIndex (REG_X + REG_Y - To, O.Idx);
            O.Mode = To == REG_X ? AM_Y : AM_X;
            O.Vol = T->Vol;
            Index (To == REG_X ? I_LDX : I_LDY, &O);
            Written (D, K);
            SetTree (To, S);
            return;
        }
        EvalA (T);
        PutA (D, K);
        return;
    }
    if (To == REG_A) {
        int Old = Keep[REG_A];
        if (Keep[REG_A] == D->R + 1) { Keep[REG_A] = 0; }
        EvalA (T);
        Keep[REG_A] = Old;
        PutA (D, K);
        return;
    }
    if (!Holds (REG_A, T)) {
        if (CanRmw (D, K)) {
            if (T->Op == N_ADD && T->B->Op == N_CONST && (T->B->V == 1 || T->B->V == 0xFF) && N8_SameTree (T->A, S)) {
                Rmw (T->B->V == 1 ? I_INC : I_DEC, D, K);
                return;
            }
            if ((T->Op == N_SHL || T->Op == N_SHR) && IsNum (T->B, 1) && N8_SameTree (T->A, S)) {
                Rmw (T->Op == N_SHL ? I_ASL : I_LSR, D, K);
                return;
            }
        }
        O = PlaceOf (D, K);
        for (R = REG_X; R <= REG_Y; ++R) {
            if (Holds (R, T) && O.Mode == AM_MEM) {
                Index (R == REG_X ? I_STX : I_STY, &O);
                Written (D, K);
                NoteByte (D, K, R);
                return;
            }
        }
        if (IsNum (T, 0) && N8_CMOS && !D->Vol &&
            (O.Need == 0 || (O.Need == 1 && CanLoad (O.Idx, REG_X) && (Holds (REG_X, O.Idx) || (!Reserved (REG_X) && !Pin[REG_X]))))) {
            OpM (I_STZ, &O, 0);
            Written (D, K);
            return;
        }
        if (Reserved (REG_A) && O.Mode == AM_MEM) {             /* (A is taken) */
            R = FreeIndex (0);
            if (!CanLoad (T, R)) { R = REG_X + REG_Y - R; }
            LoadIndex (R, T);
            Index (R == REG_X ? I_STX : I_STY, &O);
            Written (D, K);
            NoteByte (D, K, R);
            return;
        }
    }
    EvalA (T);
    PutA (D, K);
}

/*****************************************************************************/
/*                          values of several bytes                          */
/*****************************************************************************/

static int UsesPlace (const Node* N, int Loc, int OnStack)
/* Does the tree read a variable's byte at this place? */
{
    if (N == 0) {
        return 0;
    }
    if (N->Op == N_VREG) {
        const VReg* V = &F->V[N->R];
        int K = (int) N->V;
        return V->Loc >= 0 && V->OnStack == OnStack && Loc >= V->Loc + K && Loc < V->Loc + K + N->Size;
    }
    return UsesPlace (N->A, Loc, OnStack) || UsesPlace (N->B, Loc, OnStack);
}

static int ReadsLane (const Node* T, const Dest* D, int K, int J)
/* Does the tree of lane J read the byte that lane K of the result writes? */
{
    if (T == 0) {
        return 0;
    }
    if (T->Op == N_LOAD && !ReadsLane (T->A, D, K, -1)) {
        if (T->R == D->Size * 8 + J && D->Size > 1) {
            return 0;                   /* an object of the same size: the same one or another one, not half of it */
        }
        return N8_Reads (T, Plus (D->Addr, K), 1);
    }
    return ReadsLane (T->A, D, K, J) || ReadsLane (T->B, D, K, J);
}

static int Clobbers (const Dest* D, int K, const Node* T, int J)
/* Would the tree of lane J be wrong after lane K has been written? */
{
    if (D->R >= 0) {
        const VReg* V = &F->V[D->R];
        int R = LaneReg (D->R, K);
        if (R >= 0) {
            return UsesPlace (T, V->Loc, 0);
        }
        return V->Loc >= 0 && UsesPlace (T, V->Loc + K, V->OnStack);
    }
    return ReadsLane (T, D, K, J);
}

static void PutAll (const Dest* D, Node** L, int N)
/* Bytes that do not depend on each other, in an order that is right and good */
{
    int Done = 0, All = (1 << N) - 1, I, J;
    while (Done != All && !Failed) {
        int Best = -1, Value = -1;
        for (I = 0; I < N; ++I) {
            int V = 1, Bad = 0;
            if (Done >> I & 1) {
                continue;
            }
            for (J = 0; J < N; ++J) {
                if (J != I && !(Done >> J & 1) && Clobbers (D, I, L[J], J)) {
                    Bad = 1;
                }
            }
            if (Bad) {
                continue;
            }
            if (Holds (REG_A, L[I])) { V = 4; }
            else if (Holds (REG_X, L[I]) || Holds (REG_Y, L[I])) { V = 2; }
            if (L[I]->Op != N_CONST && V < 4) { V += 1; }       /* (numbers last: they may be in A then) */
            if (V > Value) {
                Value = V;
                Best = I;
            }
        }
        if (Best < 0) {                 /* a circle: one of them has to wait elsewhere */
            for (I = 0; Done >> I & 1; ++I) {
            }
            L[I] = ByteTemp (L[I]);
            continue;
        }
        Put (D, Best, L[Best]);
        Done |= 1 << Best;
    }
}

#define POSTS 4
typedef struct { nop_t Op; Node* N; } Post;     /* what else happens to every byte: AND, OR, XOR with this value */
static Post Posts[POSTS];
static int PostCount;

static Node* AfterPosts (Node* T, int K)
{
    int I;
    for (I = PostCount - 1; I >= 0 && T; --I) {
        T = Bin (Posts[I].Op, T, Lane (Posts[I].N, K));
    }
    return T;
}

static void DoPosts (int K)
/* .. to A */
{
    int I;
    for (I = PostCount - 1; I >= 0; --I) {
        Node* T = Lane (Posts[I].N, K);
        Opnd O;
        if (T->Op == N_CONST && T->V == (Posts[I].Op == N_AND ? 0xFF : 0)) {
            continue;
        }
        if (!Get (T, &O)) {
            Failed = __LINE__;
            return;
        }
        OpM (Posts[I].Op == N_AND ? I_AND : Posts[I].Op == N_OR ? I_ORA : I_EOR, &O, 0);
        Lose (REG_A);
        Now.Flag = 1 + REG_A;
    }
}

static int AllLanes (Node* N, int Size)
{
    int K;
    for (K = 0; K < Size; ++K) {
        if (Lane (N, K) == 0) {
            return 0;
        }
    }
    return 1;
}

static int AllEasy (Node* N, int Size, int Safe)
{
    int K;
    for (K = 0; K < Size; ++K) {
        Node* L = Lane (N, K);
        if (L == 0 || !(Safe ? IsSafe (L) : IsEasy (L))) {
            return 0;
        }
    }
    return 1;
}

static void NewA (void)
/* A holds something that has no name */
{
    Now.R[REG_A].N = Now.R[REG_A].Var = 0;
}

static void WideTo (Node* N, Dest* D)
/* .. with no other operations behind it. The temporary bytes for it are free again */
{
    Post Old[POSTS];
    int Count = PostCount;
    Mark M = Begin ();
    memcpy (Old, Posts, sizeof (Old));
    PostCount = 0;
    Wide (N, D);
    memcpy (Posts, Old, sizeof (Old));
    PostCount = Count;
    End (M, 0);
}

static void InOrder (Node* A, int Size, Dest* D)
/* The bytes of a volatile object at that address (it is ready), the low one first */
{
    int K;
    Node* L = Mk (N_LOAD, Size, A, 0);
    L->Vol = 1;
    for (K = 0; K < Size; ++K) {
        Put (D, K, Lane (L, K));
    }
}

static Node* LowFirst (Node* A, int Size)
/* .. to temporary bytes */
{
    Node* T = Temp (Size);
    Dest D = ToVar (T->R);
    InOrder (A, Size, &D);
    return T;
}

static int IsVolatile (const Node* N)
/* Does it only read one, at a fixed place, of several bytes? */
{
    return N->Op == N_LOAD && N->Vol && N->Size > 1 && (N->A->Op == N_ADDR || N->A->Op == N_CONST) && !IsStackSym (N->A);
}

static Node* WideTemp (Node* N, int Size)
/* The value to temporary bytes. (Its addresses need not be ready) */
{
    Mark M = Begin ();
    Node* T = Temp (Size);
    int Bits = TempUsed & ~M.Temps;
    Dest D = ToVar (T->R);
    WideTo (Ready (N), &D);
    End (M, Bits);
    return T;
}

static void SkipCarry (iop_t Op, iop_t Step, const Dest* D, int K, int N)
/* The carry goes on into bytes that are in their place already */
{
    int L = N8_NewLabel ();
    int First = K;
    Ways W;
    if (K >= N) {
        return;
    }
    W.Seen = 0;
    Branch (Op, L);
    AddWay (&W);
    if (Step == I_INC) {
        for (; K < N; ++K) {
            Rmw (I_INC, D, K);
            if (K + 1 < N) {
                Branch (I_BNE, L);
                AddWay (&W);
            }
        }
    } else {
        /* a byte lower: it borrows from the next one if it is 0 */
        if (K + 1 == N) {
            Rmw (I_DEC, D, K);
        }
    }
    Label (L);
    JoinWays (&W);
    for (K = First; K < N; ++K) {
        Written (D, K);
    }
    Now.Flag = 0;
    Now.FlagT = 0;
}

static int SamePlace (const Dest* D, int K, const Node* T)
/* Is the tree the byte that is there now? */
{
    return !D->Vol && T && N8_SameTree (Self (D, K), T);
}

static int Anywhere (const Dest* D, int Size);

static void AddSub (Node* N, Dest* D)
{
    int Size = D->Size, K, First = 0, Top;
    int Sub = N->Op != N_ADD;
    Node* A = N->Op == N_NEG ? Num (0, N->Size) : N->A;
    Node* B = N->Op == N_NEG ? N->A : N->B;
    Node* LA[4];
    Node* LB[4];
    int One = 0;                        /* a + b + 1, a - b - 1: the carry does it */
    if (B->Op == N_CONST && Sub) {
        B = Num (-B->V, B->Size);
        Sub = 0;
    }
    if (!Sub && B->Op == N_CONST && (A->Op == N_ADD || A->Op == N_SUB) && A->Size >= Size && A->B->Op != N_CONST && A->A->Op != N_CONST) {
        if (IsNum (B, A->Op == N_ADD ? 1 : Num (-1, B->Size)->V) && !IsNum (Lane (A->A, 0), 0) && !IsNum (Lane (A->B, 0), 0)) {
            One = 1;
            Sub = A->Op == N_SUB;
            B = A->B;
            A = A->A;
        } else if (PostCount == 0 && !D->Vol && Anywhere (D, Size) && CanRmw (D, 0) && (IsNum (Lane (B, 1), 0) || IsNum (Lane (B, 1), 0xFF))) {
            Wide (A, D);
            A = D->R >= 0 ? RegNode (D->R) : Mk (N_LOAD, Size, D->Addr, 0);
        }
    }
    if (!Sub && !AllEasy (B, Size, 0) && AllEasy (A, Size, 0)) {
        Node* T = A;
        A = B;
        B = T;
    }
    if (!AllEasy (B, Size, 0)) {
        /* (the other one may be worked out in A after it) */
        if (!Sub && AllLanes (B, Size) && !AllLanes (A, Size)) {
            A = WideTemp (A, Size);
            if (AllEasy (B, Size, 1)) {
                Node* T = A;
                A = B;
                B = T;
            }
        }
        if (!AllEasy (B, Size, 0)) {
            B = WideTemp (B, Size);
        }
    }
    if (!AllLanes (A, Size) || !AllEasy (A, Size, 1)) {
        /* lane 0 may use the carry, it comes first */
        int Ok = AllLanes (A, Size);
        for (K = 1; Ok && K < Size; ++K) {
            Ok = IsSafe (Lane (A, K));
        }
        if (!Ok) {
            A = WideTemp (A, Size);
        }
    }
    for (K = 0; K < Size; ++K) {
        LA[K] = Lane (A, K);
        LB[K] = Lane (B, K);
    }
    while (First < Size && IsNum (LB[First], 0)) {
        ++First;
    }
    if (First == Size) {
        for (K = 0; K < Size; ++K) {
            LA[K] = AfterPosts (LA[K], K);
        }
        PutAll (D, LA, Size);
        return;
    }
    if (First && !Sub) {
        /* bytes below that do not change */
        for (K = 0; K < First; ++K) {
            int J;
            for (J = K + 1; J < Size; ++J) {
                if (Clobbers (D, K, LA[J], J) || Clobbers (D, K, LB[J], J)) {
                    Node* T = WideTemp (A, Size);
                    for (J = 0; J < Size; ++J) {
                        LA[J] = Lane (T, J);
                    }
                    J = Size;
                }
            }
        }
    }
    /* does a later byte read what an earlier one writes? */
    for (K = 0; K < Size; ++K) {
        int J;
        for (J = K + 1; J < Size; ++J) {
            if (Clobbers (D, K, LA[J], J) || Clobbers (D, K, LB[J], J)) {
                Node* T = Temp (Size);
                Dest E = ToVar (T->R);
                Post Old[POSTS];
                int Count = PostCount;
                Node* L[4];
                if (Failed) {                   /* (no room: T is not a place of its own) */
                    return;
                }
                memcpy (Old, Posts, sizeof (Old));
                PostCount = 0;
                T = Mk (Sub ? N_SUB : N_ADD, N->Size, A, B);
                AddSub (One ? Mk (N_ADD, N->Size, T, Num (Sub ? -1 : 1, N->Size)) : T, &E);
                T = RegNode (E.R);
                memcpy (Posts, Old, sizeof (Old));
                PostCount = Count;
                for (J = 0; J < Size; ++J) {
                    L[J] = AfterPosts (Lane (T, J), J);
                }
                PutAll (D, L, Size);
                return;
            }
        }
    }
    for (K = 0; K < First; ++K) {
        Put (D, K, AfterPosts (LA[K], K));
    }
    /* the highest bytes: only the carry changes them, and they are where they belong */
    Top = Size;
    if (PostCount == 0) {
        while (Top > First + 1 && IsNum (LB[Top - 1], 0) && SamePlace (D, Top - 1, LA[Top - 1]) && CanRmw (D, Top - 1)) {
            --Top;
        }
        if (Top == Size && !Sub && B->Op == N_CONST) {          /* minus a small number */
            while (Top > First + 1 && IsNum (LB[Top - 1], 0xFF) && SamePlace (D, Top - 1, LA[Top - 1]) && CanRmw (D, Top - 1)) {
                --Top;
            }
            if (Size - Top > 1) {
                Top = Size - 1;
            }
            if (Top < Size && Top == First + 1 && LB[First]->V == 0xFF && SamePlace (D, First, LA[First]) && CanRmw (D, First) &&
                !Holds (REG_A, LA[First])) {                    /* minus 1 */
                int L = N8_NewLabel ();
                Ways W;
                W.Seen = 0;
                Test (LA[First]);
                Branch (I_BNE, L);
                AddWay (&W);
                Rmw (I_DEC, D, Top);
                Label (L);
                JoinWays (&W);
                Rmw (I_DEC, D, First);
                Written (D, Top);
                Now.FlagT = 0;
                return;
            }
        }
        if (Sub && Size - Top > 1) {
            Top = Size - 1;
        }
        if (Top < Size && Top == First + 1 && !Sub && IsNum (LB[First], 1) && IsNum (LB[Top], 0) && SamePlace (D, First, LA[First]) && CanRmw (D, First)) {
            Rmw (I_INC, D, First);                              /* plus 1 */
            SkipCarry (I_BNE, I_INC, D, Top, Size);
            return;
        }
        if (Top < Size && !Sub && B->Op == N_CONST && IsNum (LB[Size - 1], 0xFF)) {
            int Low = First;
            EvalA (LA[Low]);
            Op0 (I_CLC);
            for (K = Low; K < Top; ++K) {
                Opnd O;
                if (K > Low) { EvalA (LA[K]); }
                Get (LB[K], &O);
                OpM (I_ADC, &O, 0);
                NewA ();
                PutA (D, K);
            }
            SkipCarry (I_BCS, I_DEC, D, Top, Size);
            return;
        }
    }
    for (K = First; K < Top; ++K) {
        Opnd O;
        EvalA (LA[K]);
        if (K == First) {
            Op0 (Sub != One ? I_SEC : I_CLC);
        }
        if (!Get (LB[K], &O)) {
            Failed = __LINE__;
            return;
        }
        OpM (Sub ? I_SBC : I_ADC, &O, 0);
        NewA ();
        DoPosts (K);
        PutA (D, K);
    }
    SkipCarry (Sub ? I_BCS : I_BCC, Sub ? I_DEC : I_INC, D, Top, Size);
}

static void Finish (const Dest* D, Node* T)
/* The value in temporary bytes, with the operations that are left, to its place */
{
    Node* L[4];
    int K;
    for (K = 0; K < D->Size; ++K) {
        L[K] = AfterPosts (Lane (T, K), K);
    }
    PutAll (D, L, D->Size);
}

static int Anywhere (const Dest* D, int Size)
/* Can shifts work on the result where it belongs? */
{
    int K;
    if (PostCount || D->Size < Size) {
        return 0;
    }
    for (K = 0; K < Size; ++K) {
        if (!CanRmw (D, K)) {
            return 0;
        }
    }
    return D->R >= 0 || D->O.Need == 0;
}

static void ShiftNum (Node* N, Dest* D)
/* by a number of bits */
{
    int Size = D->Size, From = N->Size, K, I;
    int Left = N->Op == N_SHL;
    int Q = (int) N->B->V / 8, R = (int) N->B->V % 8;
    Node* A = N->A;
    Node* L[5];
    Dest E = *D;
    Node* T = 0;

    if (!AllLanes (A, Left ? Size : From)) {
        A = WideTemp (A, Left ? Size : From);
    }
    /* the bytes before the bits move: L[0] ... */
    for (K = 0; K < 4; ++K) {
        L[K] = 0;
    }
    if (Left) {
        for (K = 0; K < Size; ++K) {
            L[K] = K < Q ? Num (0, 1) : Lane (A, K - Q);
        }
        if (R == 1 && PostCount <= POSTS) {
            int Ok = 1, J;
            for (K = Q; K < Size; ++K) {
                Ok &= IsSafe (L[K]) || K == Q;
                for (J = K + 1; J < Size; ++J) {
                    Ok &= !Clobbers (D, K, L[J], J);
                }
            }
            if (Ok) {
                for (K = Q; K < Size; ++K) {
                    if (PostCount == 0 && SamePlace (D, K, L[K]) && CanRmw (D, K) && !Holds (REG_A, L[K])) {
                        Rmw (K == Q ? I_ASL : I_ROL, D, K);
                        continue;
                    }
                    EvalA (L[K]);
                    Acc (K == Q ? I_ASL : I_ROL);
                    NewA ();
                    DoPosts (K);
                    PutA (D, K);
                }
                for (K = 0; K < Q; ++K) {
                    Put (D, K, AfterPosts (L[K], K));
                }
                return;
            }
        }
        if (R == 7 && Size - Q >= 2) {                  /* a byte further, and one bit back */
            int J;
            for (J = Size - Q - 2; J >= 0 && IsSafe (Lane (A, J)); --J) {
            }
            if (J >= 0) {                               /* (it would change the carry) */
                A = WideTemp (A, Size - Q);
            }
            T = Temp (Size - Q);
            E = ToVar (T->R);
            EvalA (Lane (A, Size - Q - 1));
            Acc (I_LSR);
            for (J = Size - Q - 2; J >= 0; --J) {
                EvalA (Lane (A, J));
                Acc (I_ROR);
                NewA ();
                PutA (&E, J + 1);
            }
            Imm (I_LDA, 0);
            Acc (I_ROR);
            NewA ();
            PutA (&E, 0);
            for (K = 0; K < Size; ++K) {
                L[K] = AfterPosts (K < Q ? Num (0, 1) : RegLane (T->R, K - Q), K);
            }
            PutAll (D, L, Size);
            return;
        }
        if (Q || !Anywhere (D, Size)) {
            if (!(Q && Anywhere (D, Size))) {
                T = Temp (Size - Q);
                E = ToVar (T->R);
                E.Size = Size - Q;
                PutAll (&E, L + Q, Size - Q);
            } else {
                PutAll (&E, L, Size);
            }
        } else {
            PutAll (&E, L, Size);
        }
        {
            int Lo = T ? 0 : Q, Hi = T ? Size - Q : Size;
            EvalA (Self (&E, Hi - 1));
            for (I = 0; I < R; ++I) {
                for (K = Lo; K < Hi - 1; ++K) {
                    Rmw (K == Lo ? I_ASL : I_ROL, &E, K);
                }
                Acc (Hi - 1 == Lo ? I_ASL : I_ROL);
                NewA ();
            }
            PutA (&E, Hi - 1);
        }
        if (T) {
            for (K = 0; K < Size; ++K) {
                L[K] = AfterPosts (K < Q ? Num (0, 1) : RegLane (T->R, K - Q), K);
            }
            PutAll (D, L, Size);
        }
        return;
    }

    /* to the right: from the highest byte down */
    {
        int Top = From - Q;                             /* bytes that are left */
        int Signed = N->Op == N_ASR;
        Node* Fill;
        if (N->Op == N_ROR) {
            Top = From;
        }
        for (K = 0; K < Top; ++K) {
            L[K] = Lane (A, (K + Q) % From);
        }
        while (!Signed && N->Op != N_ROR && Top > 1 && IsNum (L[Top - 1], 0)) {
            --Top;
        }
        if (N->Op == N_ROR && R > 4) {                  /* a byte further, and some bits back */
            int J, Ok = PostCount == 0 && Anywhere (D, Top) && Size == Top;
            for (K = 0; K < Top; ++K) {
                L[K] = Lane (A, (K + Q + 1) % From);
            }
            for (K = 0; K < Top; ++K) {
                if (!IsSafe (L[K])) {
                    R = 1;
                    break;
                }
                for (J = K + 1; J < Top; ++J) {
                    Ok &= !Clobbers (D, K, L[J], J);
                }
            }
            if (!Ok) {
                T = Temp (Top);
                E = ToVar (T->R);
                E.Size = Top;
            }
            if (Failed) {
                return;
            }
            if (K < Top) {
                Failed = __LINE__;
                return;
            }
            for (I = R; I < 8; ++I) {
                EvalA (L[Top - 1]);
                Acc (I_ASL);
                Lose (REG_A);
                for (K = 0; K < Top; ++K) {
                    if (I > R) {
                        Rmw (I_ROL, &E, K);
                    } else {
                        EvalA (L[K]);
                        Acc (I_ROL);
                        NewA ();
                        PutA (&E, K);
                    }
                }
                L[Top - 1] = Self (&E, Top - 1);
            }
            if (T) {
                for (K = 0; K < Size; ++K) {
                    L[K] = AfterPosts (K < Top ? Self (&E, K) : Num (0, 1), K);
                }
                PutAll (D, L, Size);
            }
            return;
        }
        if (R == 1 && Top <= Size && N->Op != N_ROR) {
            int Ok = 1, J;
            for (K = Top - 1; K >= 0; --K) {
                Ok &= IsSafe (L[K]) || K == Top - 1;
                for (J = K - 1; J >= 0; --J) {
                    Ok &= !Clobbers (D, K, L[J], J);
                }
            }
            for (K = Top; K < Size; ++K) {              /* (they are written first, or need the sign) */
                for (J = 0; J < Top; ++J) {
                    Ok &= !Clobbers (D, K, L[J], J);
                }
            }
            if (Ok && !(Signed && Size > Top)) {
                for (K = Top - 1; K >= 0; --K) {
                    if (PostCount == 0 && SamePlace (D, K, L[K]) && CanRmw (D, K) && !Holds (REG_A, L[K]) && !(Signed && K == Top - 1)) {
                        Rmw (K == Top - 1 ? I_LSR : I_ROR, D, K);
                        continue;
                    }
                    EvalA (L[K]);
                    if (Signed && K == Top - 1) {
                        Imm (I_CMP, 0x80);
                        Acc (I_ROR);
                    } else {
                        Acc (K == Top - 1 ? I_LSR : I_ROR);
                    }
                    NewA ();
                    DoPosts (K);
                    PutA (D, K);
                }
                for (K = Top; K < Size; ++K) {
                    Put (D, K, AfterPosts (Num (0, 1), K));
                }
                return;
            }
        }
        if (Anywhere (D, Top) && Size >= Top) {
            E = *D;
            E.Size = Top;
        } else {
            T = Temp (Top);
            E = ToVar (T->R);
            E.Size = Top;
        }
        PutAll (&E, L, Top);
        /* A has the highest byte if that is rotated in most often: the lowest one, as it is needed next */
        for (I = 0; I < R; ++I) {
            if (N->Op == N_ROR) {
                EvalA (Self (&E, 0));
                Acc (I_LSR);
                Lose (REG_A);
                for (K = Top - 1; K >= 0; --K) {
                    Rmw (I_ROR, &E, K);
                }
                continue;
            }
            if (Signed) {
                EvalA (Self (&E, Top - 1));
                Acc (I_ASL);
                Lose (REG_A);
                Rmw (I_ROR, &E, Top - 1);
            } else {
                Rmw (I_LSR, &E, Top - 1);
            }
            for (K = Top - 2; K >= 0; --K) {
                Rmw (I_ROR, &E, K);
            }
        }
        if (T == 0 && Size == Top) {
            return;
        }
        Fill = Signed ? Sign (Self (&E, Top - 1)) : Num (0, 1);
        for (K = 0; K < Size; ++K) {
            L[K] = AfterPosts (K < Top ? Self (&E, K) : Fill, K);
        }
        PutAll (D, L, Size);
    }
}

static void ShiftVar (Node* N, Dest* D)
/* by as many bits as a variable says */
{
    int From = N->Op == N_SHL ? D->Size : N->Size;
    int L = N8_NewLabel (), E = N8_NewLabel (), K, R, Ok;
    Node* C = Lane (N->B, 0);
    Node* T;
    Dest G;
    if (C == 0) {
        C = Lane (WideTemp (N->B, 2), 0);
    }
    if (!CanLoad (C, REG_X) && !CanLoad (C, REG_Y)) {
        C = ByteTemp (C);
    }
    Ok = Anywhere (D, From);
    for (K = 0; K < From; ++K) {
        Ok = Ok && !Clobbers (D, K, C, -2);             /* (the count is read behind all of them) */
    }
    if (Ok) {
        T = 0;
        G = *D;
    } else {
        T = Temp (From);
        G = ToVar (T->R);
    }
    WideTo (N->A, &G);
    R = FreeIndex (C);
    if (!CanLoad (C, R)) { R = REG_X + REG_Y - R; }
    LoadIndex (R, C);
    if (Now.Flag != R + 1) {
        Imm (R == REG_X ? I_CPX : I_CPY, 0);
    }
    Branch (I_BEQ, E);
    Label (L);
    if (N->Op == N_SHL) {
        for (K = 0; K < From; ++K) {
            Rmw (K ? I_ROL : I_ASL, &G, K);
        }
    } else {
        for (K = From - 1; K >= 0; --K) {
            if (K == From - 1 && N->Op == N_ASR) {
                Opnd O = PlaceOf (&G, K);
                OpM (I_LDA, &O, 0);
                Acc (I_ASL);
                Lose (REG_A);
                Rmw (I_ROR, &G, K);
            } else {
                Rmw (K == From - 1 ? I_LSR : I_ROR, &G, K);
            }
        }
    }
    Op0 (R == REG_X ? I_DEX : I_DEY);
    Branch (I_BNE, L);
    Label (E);
    Lose (REG_A);
    SetTree (R, Num (0, 1));
    for (K = 0; K < From; ++K) {
        Written (&G, K);
    }
    if (T) {
        Finish (D, T);
    }
}

static int ByteShift (Node* N, Dest* D)
/* A byte, 1 to 3 bits to the left, makes two bytes: both together are shorter than one after the other */
{
    Node* A = N->A;
    int64_t R = N->B->Op == N_CONST ? N->B->V : 0;
    if (R < 1 || R > 3 || D->Size != 2 || PostCount || !IsNum (Lane (A, 1), 0)) {
        return 0;
    }
    A = Lane (A, 0);
    if (R == 1) {
        if (Clobbers (D, 0, A, 0) && !SamePlace (D, 0, A)) {
            return 0;
        }
        EvalA (A);
        Acc (I_ASL);
        NewA ();
        PutA (D, 0);
        EvalA (Num (0, 1));
        Acc (I_ROL);
        NewA ();
        PutA (D, 1);
        return 1;
    }
    if (!Anywhere (D, 2) || Clobbers (D, 1, A, 0)) {
        return 0;
    }
    Put (D, 1, Num (0, 1));
    EvalA (A);
    for (; R > 0; --R) {
        Acc (I_ASL);
        NewA ();
        Rmw (I_ROL, D, 1);
    }
    PutA (D, 0);
    return 1;
}

static void Wide (Node* N, Dest* D)
/* All bytes of the value to their places. (Its addresses are ready.) */
{
    Node* L[4];
    int K, Size = D->Size;
    if (Failed) {
        return;
    }
    for (K = 0; K < Size; ++K) {
        L[K] = AfterPosts (Lane (N, K), K);
        if (L[K] == 0) {
            break;
        }
    }
    if (K == Size) {
        if (N->Op == N_SHL && ByteShift (N, D)) {
            return;
        }
        PutAll (D, L, Size);
        return;
    }
    switch (N->Op) {
        case N_LO:
            Wide (N->A, D);
            return;
        case N_EXT:
            if (N->A->Size >= Size) {
                Wide (N->A, D);
            } else if (N->Uns && PostCount == 0) {
                Dest E = *D;
                E.Size = N->A->Size;
                Wide (N->A, &E);
                for (K = E.Size; K < Size; ++K) {
                    Put (D, K, Num (0, 1));
                }
            } else {
                Node* M = Mk (N_EXT, N->Size, WideTemp (N->A, N->A->Size), 0);
                M->Uns = N->Uns;
                Wide (M, D);
            }
            return;
        case N_AND: case N_OR: case N_XOR: {
            Node* A = N->A;
            Node* B = N->B;
            if (AllLanes (A, Size)) {
                Node* T = A;
                A = B;
                B = T;
            }
            if (!AllLanes (B, Size)) {
                B = WideTemp (B, Size);
            }
            if (!AllEasy (B, Size, 0) || PostCount == POSTS) {
                A = WideTemp (A, Size);
                Wide (Mk (N->Op, N->Size, B, A), D);
                return;
            }
            /* (B must still be there when the lower bytes of the result are written) */
            for (K = 0; K < Size; ++K) {
                int J;
                for (J = 0; J < Size; ++J) {
                    if (J != K && Clobbers (D, K, Lane (B, J), J)) {
                        A = WideTemp (A, Size);
                        Wide (Mk (N->Op, N->Size, B, A), D);
                        return;
                    }
                }
            }
            Posts[PostCount].Op = N->Op;
            Posts[PostCount++].N = B;
            Wide (A, D);
            --PostCount;
            return; }
        case N_COM:
            if (PostCount == POSTS) {
                Finish (D, WideTemp (N, Size));
                return;
            }
            Posts[PostCount].Op = N_XOR;
            Posts[PostCount++].N = Num (-1, 4);
            Wide (N->A, D);
            --PostCount;
            return;
        case N_ADD: case N_SUB: case N_NEG:
            AddSub (N, D);
            return;
        case N_SHL: case N_SHR: case N_ASR: case N_ROR:
            if (N->B->Op == N_CONST) {
                ShiftNum (N, D);
            } else {
                ShiftVar (N, D);
            }
            return;
        case N_MUL: {                   /* a sum of a few powers of two */
            signed char Digit[33];
            Node* X = N->A;
            Node* Sum = 0;
            Node* T = 0;
            Dest E;
            int Shift = 0;
            N8_MulDigits (N->B->V, N->Size, Digit);
            if (!AllEasy (X, Size, 0)) {
                X = WideTemp (X, Size);
            }
            for (K = 0; K < Size; ++K) {
                int J;
                for (J = 0; J < Size; ++J) {
                    if (Clobbers (D, K, Lane (X, J), J)) {
                        X = WideTemp (X, Size);
                        K = J = Size;
                    }
                }
            }
            for (K = 8 * N->Size - 1; K >= 0; --K) {
                if (Sum) {
                    ++Shift;
                }
                if (Digit[K] == 0) {
                    continue;
                }
                if (Sum == 0) {
                    Sum = Digit[K] < 0 ? Mk (N_NEG, N->Size, X, 0) : X;
                } else {
                    /* the sum so far stays in the same bytes */
                    if (T == 0) {
                        T = Temp (Size);
                        E = ToVar (T->R);
                        E.Size = Size;
                    }
                    WideTo (Mk (N_SHL, N->Size, Sum, Num (Shift, 2)), &E);
                    Sum = Mk (Digit[K] < 0 ? N_SUB : N_ADD, N->Size, T, X);
                    if (K > 0) {
                        WideTo (Sum, &E);
                        Sum = T;
                    }
                }
                Shift = 0;
            }
            if (Sum == 0) {
                Sum = Num (0, N->Size);
            }
            if (Shift) {
                Sum = Mk (N_SHL, N->Size, Sum, Num (Shift, 2));
            }
            Wide (Sum, D);
            return; }
        case N_DIV: {                   /* by a power of two: below 0 something is added first */
            int B = N8_DivShift (N);
            Node* X = N->A;
            if (B) {
                Dest E;
                X = WideTemp (X, N->Size);
                E = ToVar (X->R);
                E.Size = N->Size;
                WideTo (Mk (N_ADD, N->Size, X, Mk (N_AND, N->Size, Mk (N_ASR, N->Size, X, Num (8 * N->Size - 1, 2)),
                                                                 Num ((INT64_C (1) << B) - 1, N->Size))), &E);
                if (!Anywhere (D, D->Size)) {           /* the shift would need further temporary bytes: these are free now */
                    WideTo (Mk (N_ASR, N->Size, X, Num (B, 2)), &E);
                    Wide (X, D);
                    return;
                }
                Wide (Mk (N_ASR, N->Size, X, Num (B, 2)), D);
                return;
            }
            break; }
        case N_CONST: case N_ADDR:
            if (N->Op == N_ADDR && IsStackSym (N)) {
                Wide (Mk (N_ADD, 2, StackPointer (), Num (N->S->Loc + N->V + Pushed, 2)), D);
                return;
            }
            break;
        default:
            break;
    }
    Internal ("n8: '%s': operation %d of %d bytes", F->Name, N->Op, N->Size);
}

/*****************************************************************************/
/*                                comparisons                                */
/*****************************************************************************/

static nop_t Swapped (nop_t Op)
{
    switch (Op) {
        case N_LT:  return N_GT;
        case N_GE:  return N_LE;
        case N_GT:  return N_LT;
        case N_LE:  return N_GE;
        case N_ULT: return N_UGT;
        case N_UGE: return N_ULE;
        case N_UGT: return N_ULT;
        case N_ULE: return N_UGE;
        default:    return Op;
    }
}

typedef struct { iop_t True; int Always; } Cond;        /* the branch that is taken if it is true; Always: 1 yes, 2 no */

static int InBytes (Node* A, int64_t* Min, int64_t* Max)
/* How many bytes does the value need as an unsigned number? */
{
    N8_Range (A, Min, Max);
    if (A->Size == 1) {
        return 1;
    }
    return *Min < 0 ? A->Size : *Max <= 0xFF ? 1 : *Max <= 0xFFFF ? 2 : A->Size;
}

static void CmpByte (Node* A, Node* B)
/* Compare two bytes: C and Z as after CMP. B is easy or in memory */
{
    Opnd O;
    int R;
    for (R = REG_X; R <= REG_Y; ++R) {
        if (Holds (R, A) && !Holds (REG_A, A) && IsEasy (B) && !(B->Op == N_VREG && LaneReg (B->R, B->V) >= 0)) {
            if (Get (B, &O) && O.Need == 0) {
                Index (R == REG_X ? I_CPX : I_CPY, &O);
                return;
            }
        }
    }
    if (Reserved (REG_A) && !Holds (REG_A, A) && CanLoad (A, REG_X) && IsEasy (B)) {
        R = FreeIndex (0);
        if (Get (B, &O) && O.Need == 0 && CanLoad (A, R)) {
            LoadIndex (R, A);
            Index (R == REG_X ? I_CPX : I_CPY, &O);
            return;
        }
    }
    EvalA (A);
    if (!Get (B, &O)) {
        Failed = __LINE__;
        return;
    }
    OpM (I_CMP, &O, 0);
}

static Node* Easy (Node* T)
/* The byte as an operand; it goes to a temporary one if necessary */
{
    if (IsEasy (T)) {
        return T;
    }
    return ByteTemp (T);
}

static void Equality (Node* A, Node* B, int Size, int Equal, int L)
/* Jump to L if they are equal (or not) */
{
    int K, Skip = 0, N = 0;
    Ways W;
    Node* LA[4];
    Node* LB[4];
    if (!AllLanes (A, Size)) { A = WideTemp (A, Size); }
    if (!AllLanes (B, Size)) { B = WideTemp (B, Size); }
    for (K = 0; K < Size; ++K) {
        Node* X = Lane (A, K);
        Node* Y = Lane (B, K);
        if (X->Op == N_CONST && Y->Op == N_CONST && X->V == Y->V) {
            continue;
        }
        if (X->Op == N_CONST || (!IsEasy (Y) && IsEasy (X)) || (Y->Op != N_CONST && Holds (REG_A, Y))) {
            Node* T = X;
            X = Y;
            Y = T;
        }
        LA[N] = X;
        LB[N++] = Y;
    }
    if (N == 0) {
        if (Equal) {
            BranchTo (I_BRA, L);
        }
        return;
    }
    /* all zeros: one OR of all bytes */
    for (K = 0; K < N && IsNum (LB[K], 0); ++K) {
    }
    if (K == N && N > 1) {
        Node* T = LA[0];
        for (K = 1; K < N; ++K) {
            if (Holds (REG_A, LA[K])) {
                LA[0] = LA[K];
                LA[K] = T;
                T = LA[0];
            }
        }
        for (K = 1; K < N; ++K) {
            T = Mk (N_OR, 1, T, LA[K]);
        }
        Test (T);
        BranchTo (Equal ? I_BEQ : I_BNE, L);
        return;
    }
    if (N > 1 && (N8_HasLoad (A, 1) || N8_HasLoad (B, 1))) {        /* (all of its bytes must be read) */
        A = N8_HasLoad (A, 1) ? WideTemp (A, Size) : A;
        B = N8_HasLoad (B, 1) ? WideTemp (B, Size) : B;
        Equality (A, B, Size, Equal, L);
        return;
    }
    if (N > 1 && Equal) {
        Skip = N8_NewLabel ();
        W.Seen = 0;
    }
    /* first what is in a register */
    for (K = 1; K < N; ++K) {
        if (Holds (REG_A, LA[K])) {
            Node* T = LA[0]; LA[0] = LA[K]; LA[K] = T;
            T = LB[0]; LB[0] = LB[K]; LB[K] = T;
        }
    }
    for (K = 0; K < N; ++K) {
        if (IsNum (LB[K], 0)) {
            Test (LA[K]);
        } else {
            Node* Y = Easy (LB[K]);
            CmpByte (LA[K], Y);
        }
        if (K + 1 < N) {
            if (Equal) {
                Branch (I_BNE, Skip);
                AddWay (&W);
            } else {
                BranchTo (I_BNE, L);
            }
        } else {
            BranchTo (Equal ? I_BEQ : I_BNE, L);
        }
    }
    if (Skip) {
        Label (Skip);
        JoinWays (&W);
    }
}

static void Compare (Node* A, Node* B, int Size, int First, int Bias, int Signed)
/* C as after an unsigned A - B, of all bytes. Bias: the highest ones with their sign bit turned (numbers with a sign). Signed: N and V too */
{
    int K, N = 0;
    Node* LA[4];
    Node* LB[4];
    if (!AllLanes (B, Size) || !AllEasy (B, Size, 0)) { B = WideTemp (B, Size); }
    if (!AllLanes (A, Size)) { A = WideTemp (A, Size); }
    for (K = First + 1; K < Size; ++K) {
        if (!IsSafe (Lane (A, K))) {
            A = WideTemp (A, Size);
            break;
        }
    }
    for (K = First; K < Size; ++K) {
        LA[N] = Lane (A, K);
        LB[N++] = Lane (B, K);
    }
    if (N == 1 && !Bias && !Signed) {
        CmpByte (LA[0], LB[0]);
        return;
    }
    for (K = 0; K < N && !Failed; ++K) {
        Opnd O;
        EvalA (LA[K]);
        if (Bias && K == N - 1) {
            Imm (I_EOR, 0x80);
            NewA ();
            LB[K] = Num (LB[K]->V ^ 0x80, 1);
        }
        if (!Get (LB[K], &O)) {
            Failed = __LINE__;
            return;
        }
        if (K == 0 && !(Signed && N == 1)) {
            OpM (I_CMP, &O, 0);
        } else {
            if (K == 0) {               /* (CMP does not change V) */
                Op0 (I_SEC);
            }
            OpM (I_SBC, &O, 0);
            NewA ();
        }
    }
}

static Node* HighBit (Node* N)
/* x & $80, x & $8000: the byte whose sign tells it */
{
    int64_t V;
    while (N->Op == N_EXT && N->Uns) {
        N = N->A;
    }
    if (N->Op != N_AND || N->Size > 2 || N->B->Op != N_CONST) {
        return 0;
    }
    V = N->B->V & (N->Size == 1 ? 0xFF : 0xFFFF);
    return V == 0x80 || V == 0x8000 ? Lane (N->A, V == 0x8000) : 0;
}

static void Condition (Node* C, int Sense, int L)
/* Jump to L if the condition is true (Sense = 1) or false */
{
    nop_t Op;
    Node* A;
    Node* B;
    Node* T;
    int64_t MinA, MaxA, MinB, MaxB;
    int Size, SA, SB, First = 0;
    while (C->Op == N_EXT || (C->Op == N_LO && C->A->Size == 1) || (IS_CMP (C->Op) && (C->Op == N_EQ || C->Op == N_NE) && IsNum (C->B, 0) &&
           IS_CMP (C->A->Op))) {
        if (C->Op == N_EQ) {
            Sense = !Sense;
        }
        C = C->A;
    }
    if (!IS_CMP (C->Op)) {
        if ((T = HighBit (C)) != 0) {
            Test (T);
            BranchTo (Sense ? I_BMI : I_BPL, L);
            return;
        }
        Equality (C, Num (0, C->Size), C->Size, !Sense, L);
        return;
    }
    Op = Sense ? C->Op : N8_Inverse (C->Op);
    A = C->A;
    B = C->B;
    if ((Op == N_EQ || Op == N_NE) && IsNum (B, 0) && (T = HighBit (A)) != 0) {
        Test (T);
        BranchTo (Op == N_EQ ? I_BPL : I_BMI, L);
        return;
    }
    if (A->Op == N_CONST && B->Op != N_CONST) {
        Node* T = A;
        A = B;
        B = T;
        Op = Swapped (Op);
    }
    SA = InBytes (A, &MinA, &MaxA);
    SB = InBytes (B, &MinB, &MaxB);
    Size = SA > SB ? SA : SB;
    if (Op == N_EQ || Op == N_NE) {
        /* (both of them small numbers with a sign: their low bytes tell it) */
        if (Size > 1 && A->Size > 1 && MinA >= -128 && MaxA <= 127 && MinB >= -128 && MaxB <= 127) {
            Size = 1;
        }
        Equality (A, B, Size, Op == N_EQ, L);
        return;
    }
    if (A->Size > 1 && MinA >= 0 && MinB >= 0) {                /* no sign is there */
        Op = Op == N_LT ? N_ULT : Op == N_GE ? N_UGE : Op == N_GT ? N_UGT : Op == N_LE ? N_ULE : Op;
    }
    if (Op == N_UGT || Op == N_ULE || Op == N_GT || Op == N_LE) {
        int Uns = Op == N_UGT || Op == N_ULE;
        int64_t Top = Uns ? (Size == 1 ? 0xFF : Size == 2 ? 0xFFFF : INT64_C (0xFFFFFFFF)) : A->Size == 1 ? 127 : A->Size == 2 ? 32767 : INT64_C (2147483647);
        int64_t V = B->V;
        if (B->Op == N_CONST) {
            V = Uns ? V & (A->Size == 1 ? 0xFF : A->Size == 2 ? 0xFFFF : INT64_C (0xFFFFFFFF))
                    : A->Size == 1 ? (int64_t) (signed char) V : A->Size == 2 ? (int64_t) (short) V : (int64_t) (int) V;
        }
        if (B->Op == N_CONST && V < Top) {                      /* x > 5 is x >= 6 */
            B = Num (V + 1, B->Size);
            if (B->Size == 1) { B->V = (V + 1) & 0xFF; }
            Op = Op == N_UGT ? N_UGE : Op == N_ULE ? N_ULT : Op == N_GT ? N_GE : N_LT;
            SB = InBytes (B, &MinB, &MaxB);
            if (SB > Size && Uns) { Size = SB; }
        } else if (B->Op == N_CONST) {                          /* never, or always */
            if (Op == N_ULE || Op == N_LE) {
                BranchTo (I_BRA, L);
            }
            return;
        } else {
            Node* T = A;
            A = B;
            B = T;
            Op = Swapped (Op);
        }
    }
    if (Op == N_ULT || Op == N_UGE) {
        if (B->Op == N_CONST) {
            while (First < Size - 1 && IsNum (Lane (B, First), 0)) {
                ++First;                                        /* x < $1200: only the high byte matters */
            }
            if (Size > 1 && IsNum (Lane (B, First), 0)) {       /* x < 0 */
                if (Op == N_UGE) {
                    BranchTo (I_BRA, L);
                }
                return;
            }
            if (Size > 1 && IsNum (Lane (B, First), 1) && (B->V & (Size == 2 ? INT64_C (0xFFFF) : INT64_C (0xFFFFFFFF))) == INT64_C (1) << (8 * First)) {
                Node* H;                                        /* x < $0100: is the rest 0? */
                H = Mk (N_SHR, A->Size, A, Num (8 * First, 2));
                Equality (H, Num (0, A->Size), Size - First, Op == N_ULT, L);
                return;
            }
        }
        if (Size == 1 && IsNum (Lane (B, 0), 0x80) && Lane (A, 0)) {
            Test (Lane (A, 0));
            BranchTo (Op == N_ULT ? I_BPL : I_BMI, L);
            return;
        }
        if (Size == 1 && IsNum (Lane (B, 0), 1) && Lane (A, 0)) {
            Test (Lane (A, 0));
            BranchTo (Op == N_ULT ? I_BEQ : I_BNE, L);
            return;
        }
        Compare (A, B, Size, First, 0, 0);
        BranchTo (Op == N_ULT ? I_BCC : I_BCS, L);
        return;
    }
    /* with a sign */
    Size = A->Size;
    if (Size > 1 && MinA >= -128 && MaxA <= 127 && MinB >= -128 && MaxB <= 127 && Lane (A, 0) && Lane (B, 0)) {
        Size = 1;
    }
    if (B->Op == N_CONST && B->V == 0) {                        /* the sign alone */
        Node* H;
        if (!AllLanes (A, A->Size)) {
            A = WideTemp (A, A->Size);
        }
        H = Lane (A, Size - 1);
        if (Size > 1 && H->Op == N_ASR && IsNum (H->B, 7)) {
            H = H->A;
        }
        Test (H);
        BranchTo (Op == N_LT ? I_BMI : I_BPL, L);
        return;
    }
    if (B->Op == N_CONST) {
        while (First < Size - 1 && IsNum (Lane (B, First), 0)) {
            ++First;
        }
        Compare (A, B, Size, First, 1, 0);
        BranchTo (Op == N_LT ? I_BCC : I_BCS, L);
        return;
    }
    {
        int V = N8_NewLabel ();
        Compare (A, B, Size, 0, 0, 1);
        Branch (I_BVC, V);
        Imm (I_EOR, 0x80);
        Label (V);
        NewA ();
        BranchTo (Op == N_LT ? I_BMI : I_BPL, L);
    }
}

static void CondBranch (Node* C, int Sense, int L)
/* .. and ToTarget is what is known there. Not known: nothing jumps to it */
{
    ToTarget.Seen = 0;
    Condition (C, Sense, L);
}

static void Bool (Node* N)
/* 0 or 1 to A */
{
    int L, E;
    Node* A = N->A;
    Node* B = N->B;
    int64_t MinA, MaxA, MinB, MaxB;
    int Size = InBytes (A, &MinA, &MaxA), SB = InBytes (B, &MinB, &MaxB);
    if (SB > Size) { Size = SB; }
    if ((N->Op == N_EQ || N->Op == N_NE) && Size == 1 && Lane (A, 0) && Lane (B, 0)) {
        Node* T = Lane (B, 0);
        if (IsNum (T, 0)) {
            if (IS_CMP (Lane (A, 0)->Op)) {
                EvalA (Lane (A, 0));
                if (N->Op == N_EQ) { Imm (I_EOR, 1); }
                return;
            }
            EvalA (Lane (A, 0));
        } else {
            EvalA (Bin (N_XOR, Lane (A, 0), T));
        }
        Imm (I_CMP, 1);                 /* C = it is not 0 */
        Imm (I_LDA, 0);
        Acc (I_ROL);
        if (N->Op == N_EQ) {
            Imm (I_EOR, 1);
        }
        return;
    }
    if ((N->Op == N_LT || N->Op == N_GE) && IsNum (B, 0) && MinA < 0 && AllLanes (A, A->Size)) {
        EvalA (Lane (A, A->Size - 1));
        Acc (I_ASL);
        Imm (I_LDA, 0);
        Acc (I_ROL);
        if (N->Op == N_GE) {
            Imm (I_EOR, 1);
        }
        return;
    }
    L = N8_NewLabel ();
    E = N8_NewLabel ();
    {
        Ways Outer = ToTarget;          /* (it may be a part of another condition) */
        Ways W;
        CondBranch (N, 1, L);
        W = ToTarget;
        ToTarget = Outer;
        Imm (I_LDA, 0);
        Branch (I_BRA, E);
        Label (L);
        Imm (I_LDA, 1);
        Label (E);
        JoinWays (&W);
        NewA ();
        Now.Flag = 1 + REG_A;
        Now.FlagT = 0;
    }
}

/*****************************************************************************/
/*                                 statements                                */
/*****************************************************************************/

static void LoadAX (Node* N, int Size)
/* A value to where cc65 has them: A, X, sreg, sreg + 1. (Its addresses are ready.) */
{
    Node* L[4];
    int K;
    if (Size == 1) {
        Node* T = Lane (N, 0);
        EvalA (T ? T : Lane (WideTemp (N, 1), 0));
        return;
    }
    if (!AllLanes (N, Size)) {
        N = WideTemp (N, Size);
    }
    for (K = 0; K < Size; ++K) {
        L[K] = Lane (N, K);
    }
    if (Size == 4) {
        /* sreg may be where one of the others is now */
        Opnd O = StaticPlace (LOC_SCRATCH);
        Node* T = 0;
        for (K = 0; K < 2; ++K) {
            if (UsesPlace (L[K], LOC_SCRATCH, 0) || UsesPlace (L[K], LOC_SCRATCH + 1, 0)) {
                T = L[K];
            }
        }
        if (T || UsesPlace (L[3], LOC_SCRATCH, 0)) {
            N = WideTemp (N, 4);
            for (K = 0; K < Size; ++K) {
                L[K] = Lane (N, K);
            }
        }
        for (K = 2; K < 4; ++K) {
            if (IsNum (L[K], 0) && N8_CMOS && !Holds (REG_A, L[K])) {
                Index (I_STZ, &O);
            } else {
                EvalA (L[K]);
                Index (I_STA, &O);
            }
            ++O.V;
        }
    }
    if (N8_SameTree (L[0], L[1])) {
        EvalA (L[0]);
        LoadIndex (REG_X, L[1]);
        return;
    }
    if ((CanLoad (L[1], REG_X) && !Holds (REG_A, L[1])) || Holds (REG_X, L[1])) {
        int Old = Pin[REG_X];
        if (Holds (REG_X, L[1]) && !Holds (REG_A, L[0])) {
            Pin[REG_X] = 1;
        }
        EvalA (L[0]);
        Pin[REG_X] = 0;                                         /* (an index of the low byte has done its work) */
        LoadIndex (REG_X, L[1]);
        Pin[REG_X] = Old;
        return;
    }
    EvalA (L[1]);
    if (Holds (REG_X, L[0]) || !(IsSafe (L[0]) || Holds (REG_Y, L[0]))) {
        /* X is needed for the low byte */
        int T = TempByte ();
        EvalA (L[0]);
        LoadIndex (REG_X, RegLane (T, 0));
        return;
    }
    LoadIndex (REG_X, L[1]);
    Pin[REG_X] = 1;
    EvalA (L[0]);
    Pin[REG_X] = 0;
}

static void FromAX (Dest* D, int Size)
/* A result in A, X, sreg goes to its place */
{
    int K;
    Opnd O;
    Lose (REG_A);
    Lose (REG_X);
    Lose (REG_Y);
    if (D->R >= 0 && F->V[D->R].Loc < 0) {
        return;
    }
    /* (X first, if the low byte goes there) */
    if (D->R >= 0 && LaneReg (D->R, 0) == REG_X) {
        if (D->Size > 1) {
            Failed = __LINE__;
        }
        PutA (D, 0);
        return;
    }
    PutA (D, 0);
    if (D->Size > 1 && Size > 1) {
        O = PlaceOf (D, 1);
        if (O.Mode == AM_MEM) {
            Index (I_STX, &O);
            Written (D, 1);
            NoteByte (D, 1, REG_X);
        } else {
            Op0 (I_TXA);
            NewA ();
            PutA (D, 1);
        }
    }
    for (K = 2; K < D->Size && K < Size; ++K) {
        O = StaticPlace (LOC_SCRATCH + K - 2);
        if (D->R >= 0 && !F->V[D->R].OnStack && F->V[D->R].Loc + K == LOC_SCRATCH + K - 2) {
            continue;
        }
        if (D->R >= 0 && !F->V[D->R].OnStack && F->V[D->R].Loc == LOC_SCRATCH) {
            Internal ("n8: '%s': a long in sreg", F->Name);
        }
        Index (I_LDA, &O);
        NewA ();
        PutA (D, K);
    }
}

static Node* Fixed (int Loc, int Size)
/* A register that is at a certain place: for operands of routines, arguments */
{
    int R = N8_NewReg (F, Size);
    F->V[R].Loc = Loc;
    F->V[R].Bytes = Size;
    F->V[R].Temp = 1;
    NewOwner (R);
    return RegNode (R);
}

static void Routine (Dest* D, Node* N, Dest* Quot)
/* Multiply and divide: the operands to ptr3 and ptr4 (4 bytes: ptr1, ptr2 and ptr3, ptr4), the result is in A, X, sreg. With Quot it is a % b,
** and a / b goes there: it is in ptr3, or ptr1 and ptr2 */
{
    int Size = N->Size;
    Node* A = Ready (N->A);
    Node* B;
    Node* P;
    int64_t MinA, MaxA, MinB, MaxB;
    int SA = InBytes (A, &MinA, &MaxA), SB = InBytes (N->B, &MinB, &MaxB);
    nop_t Op = N->Op;
    const char* Name;
    const char* Words = 0;              /* the product of two words is a long */
    Dest E;
    if (MinA >= 0 && MinB >= 0) {
        Op = Op == N_DIV ? N_UDIV : Op == N_MOD ? N_UMOD : Op;
    }
    if (Size == 4 && Op == N_MUL && !IS_SMALL (F)) {
        if (MinA >= 0 && MaxA <= 0xFFFF && MinB >= 0 && MaxB <= 0xFFFF) {
            Words = "n8bumull";
        } else if (MinA >= -0x8000 && MaxA <= 0x7FFF && MinB >= -0x8000 && MaxB <= 0x7FFF) {
            Words = "n8bsmull";
        }
    }
    if (Size == 4 && !Words) {
        B = Ready (N->B);
        if (TempUsed & 0x0F) { Failed = __LINE__; }
        TempUsed |= 0x0F;
        P = Fixed (LOC_SCRATCH + SCRATCH_VARS, 4);
        E = ToVar (P->R);
        WideTo (B, &E);
        P = Fixed (LOC_SCRATCH + SCRATCH_VARS - 4, 4);
        E = ToVar (P->R);
        WideTo (A, &E);
        Name = Op == N_MUL ? "n8blmul" : Op == N_DIV ? "n8bldiv" : Op == N_MOD ? "n8blmod" : Op == N_UDIV ? "n8bludiv" : "n8blumod";
    } else {
        int Small = SA == 1 && SB == 1 && Op != N_DIV && Op != N_MOD && !Words;
        B = Ready (N->B);
        if (TempUsed & 0x0C) { Failed = __LINE__; }
        TempUsed |= 0x0C;
        P = Fixed (LOC_SCRATCH + SCRATCH_VARS + 2, 2);
        E = ToVar (P->R);
        E.Size = Small ? 1 : 2;
        WideTo (B, &E);
        if (TempUsed & 0x03) { Failed = __LINE__; }
        TempUsed |= 0x03;
        P = Fixed (LOC_SCRATCH + SCRATCH_VARS, 2);
        E = ToVar (P->R);
        E.Size = Small ? 1 : 2;
        WideTo (A, &E);
        Name = Words ? Words : Quot && Op == N_MOD ? "n8bdivmod" : Small ? (Op == N_MUL ? "n8bmulb" : Op == N_UDIV ? "n8budivb" : "n8bumodb")
                     : Op == N_MUL ? "n8bmul" : Op == N_DIV ? "n8bdiv" : Op == N_MOD ? "n8bmod" : Op == N_UDIV ? "n8budiv" : "n8bumod";
    }
    Call (Name);
    FromAX (D, Size);
    if (Quot && (Quot->R < 0 || F->V[Quot->R].Loc >= 0)) {
        P = Fixed (LOC_SCRATCH + SCRATCH_VARS - (Size == 4 ? 4 : 0), Size);
        if (strcmp (Name, "n8bumodb") == 0) {
            P = N8_Ext (Lane (P, 0), 2, 1);
        }
        WideTo (P, Quot);
    }
}

static int IsPair (int I)
/* Are the two statements done with one call? (The rest of a long must not go where the quotient is) */
{
    const VReg* V;
    if (I + 1 >= F->StCount || !N8_Paired (F, I) || !N8_IsRoutine (F, F->St[I]->A)) {
        return 0;
    }
    V = &F->V[F->St[I + 1]->R];
    return F->St[I]->A->Size == 2 || V->Loc < 0 || V->OnStack || LOC_KIND (V->Loc) != LOC_SCRATCH || LOC_OFFS (V->Loc) + V->Size <= SCRATCH_VARS - 4;
}

static void Assign (int R, Node* N)
{
    Dest D = ToVar (R);
    if (F->V[R].Loc < 0) {              /* never read */
        if (N8_HasLoad (N, 1)) {
            D.Size = N->Size;
            WideTemp (Ready (N), N->Size);
        }
        return;
    }
    if (N->Op == N_VREG && N->V == 0 && F->V[N->R].Size == F->V[R].Size && F->V[N->R].Loc == F->V[R].Loc &&
        F->V[N->R].OnStack == F->V[R].OnStack && F->V[N->R].Bytes == F->V[R].Bytes && F->V[N->R].Signed == F->V[R].Signed) {
        int I, K;                       /* a copy to the place where it is */
        for (K = 0; K < D.Size; ++K) {
            Node* T = Lane (N, K);
            int H[3];
            for (I = 0; I < 3; ++I) { H[I] = Holds (I, T); }
            KillLane (R, K);
            for (I = 0; I < 3; ++I) {
                if (H[I]) { AddTree (I, RegLane (R, K)); }
            }
            if (LaneReg (R, K) >= 0) { Now.R[LaneReg (R, K)].Var = R + 1; }
        }
        return;
    }
    if (N->Op != N_VREG && N8_IsRoutine (F, N)) {
        Routine (&D, N, 0);
        return;
    }
    if (IsVolatile (N) && D.Size == N->Size && F->V[R].Loc >= 0) {
        InOrder (N->A, N->Size, &D);
        return;
    }
    if (N->Size < F->V[R].Size) {
        Node* M = Mk (N_EXT, F->V[R].Size, N, 0);
        M->Uns = 1;
        N = M;
    }
    Wide (Ready (N), &D);
}

static void Store (Node* A, Node* B, int Size, int Vol)
{
    Dest D;
    if (IsVolatile (B) && B->Size == Size) {
        A = ReadyAddr (A, Size);
        D = ToMem (A, Size, Vol);
        InOrder (B->A, Size, &D);
        return;
    }
    B = Ready (B);
    A = ReadyAddr (A, Size);
    D = ToMem (A, Size, Vol);
    if (B->Size < Size) {
        Node* M = Mk (N_EXT, Size, B, 0);
        M->Uns = 1;
        B = M;
    }
    if (Vol && Size > 1) {              /* every byte once, the low one first */
        int K;
        if (!AllLanes (B, Size)) {
            B = WideTemp (B, Size);
        }
        for (K = 0; K < Size; ++K) {
            Put (&D, K, Lane (B, K));
        }
        return;
    }
    Wide (B, &D);
}

static void CopyMem (Stmt* S)
{
    Node* To = S->A;
    Node* From = S->B;
    int N = (int) S->N, L, Pages = N >> 8;
    Opnd O, P;
    if (N <= 4 && N != 3) {
        Store (To, Mk (N_LOAD, N, From, 0), N, 0);
        return;
    }
    if (Pages == 0) {
        int Up = N > 128 && N < 256;
        From = ReadyAddr (From, 1);
        To = ReadyAddr (To, 1);
        /* the index is Y alone: a base that has one already becomes a pointer */
        if (!Decode (From, 1, &O) || (O.Need == 1) || (O.Need == 2 && !IsNum (O.Idx, 0))) {
            From = PointerTo (From);
            Decode (From, 1, &O);
        }
        if (!Decode (To, 1, &P) || (P.Need == 1) || (P.Need == 2 && !IsNum (P.Idx, 0))) {
            To = PointerTo (To);
            Decode (To, 1, &P);
        }
        if (Reserved (REG_Y) || Pin[REG_Y]) {
            Failed = __LINE__;
            return;
        }
        if (O.Need == 0) { O.Mode = AM_Y; }
        if (P.Need == 0) { P.Mode = AM_Y; }
        if (O.Mode == AM_Y && P.Mode == AM_Y && N <= (IS_FAST (F) ? 12 : 3)) {
            O.Mode = P.Mode = AM_MEM;
            for (; N > 0; --N) {
                Index (I_LDA, &O);
                Index (I_STA, &P);
                ++O.V;
                ++P.V;
            }
        } else {
            L = N8_NewLabel ();
            Imm (I_LDY, Up ? 0 : N - 1);
            Label (L);
            Index (I_LDA, &O);
            Index (I_STA, &P);
            if (Up) {
                Op0 (I_INY);
                Imm (I_CPY, N);
                Branch (I_BNE, L);
            } else {
                Op0 (I_DEY);
                Branch (I_BPL, L);
            }
        }
        Lose (REG_A);
        Lose (REG_Y);
        Now.Flag = 0;
        KillMem (To, (int) S->N);
        return;
    }
    {
        /* whole pages, then the rest. The pointers move: they are copies */
        Node* A = WideTemp (Ready (From), 2);
        Node* B = WideTemp (Ready (To), 2);
        Dest DA = ToVar (A->R), DB = ToVar (B->R);
        Opnd OA = StaticPlace (F->V[A->R].Loc), OB = StaticPlace (F->V[B->R].Loc);
        if (Reserved (REG_Y) || Reserved (REG_X)) {
            Failed = __LINE__;
            return;
        }
        OA.Mode = OB.Mode = AM_INDY;
        L = N8_NewLabel ();
        Imm (I_LDX, Pages);
        Imm (I_LDY, 0);
        Label (L);
        Index (I_LDA, &OA);
        Index (I_STA, &OB);
        Op0 (I_INY);
        Branch (I_BNE, L);
        Rmw (I_INC, &DA, 1);
        Rmw (I_INC, &DB, 1);
        Op0 (I_DEX);
        Branch (I_BNE, L);
        N &= 0xFF;
        if (N) {
            L = N8_NewLabel ();
            Label (L);
            Index (I_LDA, &OA);
            Index (I_STA, &OB);
            Op0 (I_INY);
            Imm (I_CPY, N);
            Branch (I_BNE, L);
        }
        ForgetAll ();
    }
}

static void DropStack (int N)
/* c_sp goes up; A and X stay */
{
    if (N == 1) {
        Call ("incsp1");
    } else if (N == 2) {
        Call ("incsp2");
    } else {
        for (; N > 255; N -= 255) {
            Imm (I_LDY, 255);
            Call ("addysp");
        }
        if (N) {
            Imm (I_LDY, N);
            Call ("addysp");
        }
    }
}

static void Return (Node* V)
{
    int N = F->Slots || F->Variadic ? 0 : F->ParamSize - F->LastSize;
    int Size = V ? F->RetSize : 0;
    N += F->StackFrame;
    if (V && Size) {
        V = Ready (V);
        if (V->Size < Size) {
            Node* M = Mk (N_EXT, Size, V, 0);
            M->Uns = 1;
            V = M;
        }
        if (Size == 1 && !F->Fast) {                            /* (cc65's rules: a char comes as an int) */
            Node* M = Mk (N_EXT, 2, Mk (N_LO, 1, V, 0), 0);
            M->Uns = F->RetUns;
            V = V->Size == 1 ? (M->A = V, M) : M;
            LoadAX (V, 2);
        } else {
            LoadAX (V, Size);
        }
    }
    if (F->Variadic) {
        for (; N > 255; N -= 255) {
            Imm (I_LDY, 255);
            Call ("addysp");
        }
        if (N) {
            Imm (I_LDY, N);
            Emit (I_JMP, AM_MEM)->Sym = "leavey";
        } else {
            Emit (I_JMP, AM_MEM)->Sym = "leave";
        }
        return;
    }
    DropStack (N);
    Op0 (I_RTS);
}

static int ReadsPlaces (const Node* T, int Loc, int Size)
{
    for (; T && Size > 0; ++Loc, --Size) {
        if (UsesPlace (T, Loc, 0)) {
            return 1;
        }
    }
    return 0;
}

static void PushArg (Node* A)
/* The value to the CPU's stack */
{
    int K;
    LoadAX (Ready (A), A->Size);
    for (K = 0; K < A->Size; ++K) {
        if (K == 1) {
            Op0 (I_TXA);
        } else if (K > 1) {
            Opnd O = StaticPlace (LOC_SCRATCH + K - 2);
            OpM (I_LDA, &O, 0);
        }
        Op0 (I_PHA);
        NewA ();
    }
    TempUsed = CacheCount = 0;
    Pin[REG_X] = Pin[REG_Y] = 0;
}

static int SlotArgs (Stmt* S, int N, int Loc)
/* The first N arguments to their fixed places. With recursion these may be places that other arguments are read from: they come first, or
** wait on the CPU's stack. Is the last argument there?
*/
{
    signed char State[64];              /* 0: to do, 1: on the stack, 2: done */
    int Place[64], Order[64];
    int I, J, Pushed = 0, Left = N;
    if (S->Count > 64) {
        Failed = __LINE__;
        return 0;
    }
    memset (State, 0, sizeof (State));
    for (I = 0; I < N; ++I) {
        Place[I] = Loc;
        Loc += S->Arg[I]->Size == 4 ? 4 : 2;
    }
    while (Left && !Failed) {
        int Reader = -1;
        for (I = 0; I < N; ++I) {
            if (State[I]) {
                continue;
            }
            for (J = S->Count - 1; J >= 0; --J) {
                if (J != I && State[J] == 0 && ReadsPlaces (S->Arg[J], Place[I], S->Arg[I]->Size)) {
                    break;
                }
            }
            if (J < 0) {
                break;
            }
            Reader = J > Reader ? J : Reader;           /* (the last one first: it has to be the lowest one there) */
        }
        if (I < N) {
            Node* A = S->Arg[I];
            Dest D = ToVar (Fixed (Place[I], A->Size)->R);
            F->V[D.R].Temp = 0;
            Wide (Ready (A), &D);
            TempUsed = CacheCount = 0;
            Pin[REG_X] = Pin[REG_Y] = 0;
            State[I] = 2;
            --Left;
        } else {
            PushArg (S->Arg[Reader]);
            State[Reader] = 1;
            Order[Pushed++] = Reader;
            Left -= Reader < N;
        }
    }
    while (Pushed > 0 && Order[Pushed - 1] < N) {
        Node* A = S->Arg[Order[--Pushed]];
        Dest D = ToVar (Fixed (Place[Order[Pushed]], A->Size)->R);
        F->V[D.R].Temp = 0;
        for (J = A->Size - 1; J >= 0; --J) {
            Op0 (I_PLA);
            NewA ();
            PutA (&D, J);
        }
    }
    return Pushed;
}

static void PopLast (int Size)
/* .. the last argument from there to the registers */
{
    for (; Size > 2; --Size) {
        Opnd O = StaticPlace (LOC_SCRATCH + Size - 3);
        Op0 (I_PLA);
        NewA ();
        OpM (I_STA, &O, 0);
    }
    if (Size == 2) {
        Op0 (I_PLA);
        Op0 (I_TAX);
        Lose (REG_X);
    }
    Op0 (I_PLA);
    NewA ();
}

static void CallFn (Stmt* S)
{
    int I;
    Callee K;
    int Fast = S->S && N8_ProgCall (S->S->Name, &K);
    int Bytes = 0;
    int N = S->Count - (S->Last ? 1 : 0), Popped = 0;
    Node* Last = S->Last ? S->Arg[N] : 0;
    Ins* J;
    if (Fast && K.Slots) {
        Popped = SlotArgs (S, N, K.PLoc);
    } else {
        if (S->A) {
            Opnd O;
            memset (&O, 0, sizeof (O));
            O.Mode = AM_MEM;
            O.Sym = "jmpvec";
            O.V = 1;
            LoadAX (Ready (S->A), 2);
            Index (I_STA, &O);
            O.V = 2;
            Index (I_STX, &O);
            TempUsed = CacheCount = 0;
            Pin[REG_X] = Pin[REG_Y] = 0;
        }
        for (I = 0; I < N; ++I) {
            Node* A = Ready (S->Arg[I]);
            int Size = S->Arg[I]->Size;
            if (Size == 2 && IsNum (Lane (A, 1), 0) && Lane (A, 0) && !Holds (REG_X, Num (0, 1))) {
                EvalA (Lane (A, 0));
                Call ("pusha0");
                Lose (REG_X);
                AddTree (REG_X, Num (0, 1));
            } else {
                LoadAX (A, Size);
                Call (Size == 1 ? "pusha" : Size == 2 ? "pushax" : "pusheax");
            }
            Lose (REG_Y);
            if (Size > 1) {
                AddTree (REG_Y, Num (0, 1));
            }
            KillMem (AddrNode (N8_Sym ("c_sp"), 0), 2);
            Pushed += Size;
            Bytes += Size;
            TempUsed = CacheCount = 0;
            Pin[REG_X] = Pin[REG_Y] = 0;
            /* (what lies on the C stack has another distance now) */
            Lose (REG_Y);
        }
    }
    if (Popped) {
        PopLast (Last->Size);
    } else if (Last) {
        LoadAX (Ready (Last), Last->Size);
    }
    if (S->Variadic) {
        Imm (I_LDY, Bytes);
    }
    J = Emit (I_JSR, AM_MEM);
    J->Sym = Fast ? K.Sym : S->A ? "jmpvec" : S->S->Name;
    J->Args = (Last ? Last->Size : 0) | (S->Variadic ? 8 : 0);
    Pushed = 0;
    TempUsed = CacheCount = 0;
    Pin[REG_X] = Pin[REG_Y] = 0;
    ForgetAll ();
    if (S->R >= 0 && F->V[S->R].Loc >= 0) {
        Dest D = ToVar (S->R);
        const VReg V = F->V[S->R];
        if (S->Size == 1 && D.Size > 1) {                       /* a char of which someone wants an int */
            Node* T = RegLane (S->R, 0);
            D.Size = 1;
            FromAX (&D, 1);
            D.Size = V.Bytes;
            Put (&D, 1, V.Uns ? Num (0, 1) : Sign (T));
        } else {
            FromAX (&D, S->Size);
        }
    }
}

/* ---- switch ---- */

typedef struct { int64_t V; int L; } Case;

static int ByValue (const void* A, const void* B)
{
    int64_t D = ((const Case*) A)->V - ((const Case*) B)->V;
    return D < 0 ? -1 : D > 0;
}

static void Cases (const Case* C, int N, int Default, int Tested, int64_t Sub)
/* The value is in A (less Sub), the cases are sorted. Tested: Z tells if it is 0 */
{
    int64_t Span = N ? C[N - 1].V - C[0].V + 1 : 0;
    int I;
    if (N >= 5 && Span <= 3 * N + 2 && Span <= 127) {           /* a table */
        int T = N8_NewLabel ();
        int64_t Low = C[0].V;
        if (Low > 0 && Low <= 2 && Span + Low <= 3 * N + 4 && Sub == 0) {
            Span += Low;
            Low = 0;
        }
        if (Low - Sub) {
            Op0 (I_SEC);
            Imm (I_SBC, Low - Sub);
        }
        if (Low + Span <= 255) {
            Imm (I_CMP, Span);
            Branch (I_BCS, Default);
        } else if (Low) {
            Imm (I_CMP, Span);
            Branch (I_BCS, Default);
        }
        Acc (I_ASL);
        Op0 (I_TAX);
        Emit (I_JMPX, AM_NONE)->L = T;
        Label (T);
        for (I = 0; Span > 0; ++Low, --Span) {
            int L = Default;
            if (I < N && C[I].V == Low) {
                L = C[I++].L;
            }
            Emit (I_ADDR, AM_NONE)->L = L;
        }
        return;
    }
    if (N > 6) {                                                /* two halves */
        int H = N8_NewLabel ();
        Imm (I_CMP, C[N / 2].V - Sub);
        Branch (I_BCS, H);
        Cases (C, N / 2, Default, 0, Sub);
        Label (H);
        Cases (C + N / 2, N - N / 2, Default, 0, Sub);
        return;
    }
    for (I = 0; I < N; ++I) {
        if (C[I].L == Default) {
            continue;
        }
        if (C[I].V == Sub + 1 && N8_CMOS) {
            Acc (I_DEC);
            ++Sub;
        } else if (C[I].V != Sub || !Tested) {
            Imm (I_CMP, C[I].V - Sub);
        }
        Tested = 0;
        Branch (I_BEQ, C[I].L);
    }
    Branch (I_BRA, Default);
}

static void Groups (Case* C, int N, int Default, Node* A)
/* The same with two bytes: the high one is in A. All cases with the same one are compared together. (Their values are changed) */
{
    State Old = Now;
    int I, First, Count = 1;
    for (I = 1; I < N; ++I) {
        Count += C[I].V >> 8 != C[I - 1].V >> 8;
    }
    if (Count > 6) {                                            /* two halves */
        int H = N8_NewLabel ();
        for (First = N / 2; First < N - 1 && C[First].V >> 8 == C[First - 1].V >> 8; ++First) {
        }
        if (C[First].V >> 8 != C[First - 1].V >> 8) {
            Imm (I_CMP, C[First].V >> 8);
            Branch (I_BCS, H);
            Groups (C, First, Default, A);
            Now = Old;
            Label (H);
            Groups (C + First, N - First, Default, A);
            return;
        }
    }
    for (First = 0; First < N; First = I) {
        int64_t High = C[First].V >> 8;
        int Next = 0;
        for (I = First; I < N && C[I].V >> 8 == High; ++I) {
            C[I].V &= 0xFF;
        }
        if (I < N) {
            Next = N8_NewLabel ();
        }
        Imm (I_CMP, High);
        Branch (I_BNE, Next ? Next : Default);
        EvalA (Lane (A, 0));
        Cases (C + First, I - First, Default, C[First].V == 0 && Now.Flag == 1, 0);
        Now = Old;
        if (Next) {
            Label (Next);
        }
    }
}

static void Switch (Stmt* S)
{
    Case* C = xmalloc ((S->Count + 1) * sizeof (Case));
    int I, N = 0, Size;
    int64_t Min, Max;
    Node* A = Ready (S->A);
    Size = InBytes (A, &Min, &Max);
    if (!AllLanes (A, Size)) {
        A = WideTemp (A, Size);
    }
    for (I = 0; I < S->Count; ++I) {
        int64_t V = S->CaseV[I] & (Size == 1 ? INT64_C (0xFFFFFFFF) : Size == 2 ? 0xFFFF : INT64_C (0xFFFFFFFF));
        if (Size == 1 && S->A->Size == 1) {
            V &= 0xFF;
        }
        if (Size == 1 && V > 0xFF) {
            continue;                                           /* never */
        }
        C[N].V = V;
        C[N++].L = S->CaseL[I];
    }
    qsort (C, N, sizeof (Case), ByValue);
    if (Size > 1 && N && C[N - 1].V <= 0xFF) {                  /* small ones only: is the rest 0? */
        Node* H = Mk (N_SHR, A->Size, A, Num (8, 2));
        Equality (H, Num (0, A->Size), Size - 1, 0, S->L);
        Size = 1;
    } else if (Size == 2 && N && !Reserved (REG_X)) {
        EvalA (Lane (A, 1));
        Groups (C, N, S->L, A);
        Lose (REG_A);
        Lose (REG_X);
        xfree (C);
        return;
    } else if (Size > 1) {
        for (I = 0; I < N; ++I) {
            Equality (A, Num (C[I].V, A->Size), Size, 1, C[I].L);
        }
        Branch (I_BRA, S->L);
        xfree (C);
        return;
    }
    if (N && C[0].V == 0) {
        EvalA (Lane (A, 0));
        Test (Lane (A, 0));
    } else {
        EvalA (Lane (A, 0));
    }
    if (Reserved (REG_X)) {
        Failed = __LINE__;
    }
    Cases (C, N, S->L, N && C[0].V == 0 && Now.Flag == 1, 0);
    Lose (REG_A);
    Lose (REG_X);
    xfree (C);
}

static void SlotCopy (int Slot, int From, Dest D, int Size, int Uns)
/* A parameter from the place where the caller has put it */
{
    Node* T = Fixed (Slot, From);
    F->V[T->R].Temp = 0;
    if (From < Size) {
        T = Mk (N_EXT, Size, T, 0);
        T->Uns = Uns;
    }
    Wide (T, &D);
    TempUsed = CacheCount = 0;
    Pin[REG_X] = Pin[REG_Y] = 0;
}

static void Entry (void)
/* The parameters to their places */
{
    int I, K;
    int Frame = F->StackFrame;
    int Stacked = F->Variadic ? 0 : F->LastSize;
    Sym8* S;
    int Last = -1, Late = 0;
    Sym8* LastSym = 0;
    Dest D;

    ForgetAll ();
    if (F->Variadic) {
        Call ("enter");
    }
    /* the last parameter is in the registers */
    for (I = 0; F->LastSize && I < F->VCount; ++I) {
        const VReg* V = &F->V[I];
        if (V->Param == 1 && V->Entry && V->Loc >= 0) {
            Last = I;
        }
        if (V->Param > 1 && V->Param - 1 < F->LastSize && V->Entry && V->Loc >= 0) {
            Error ("'%s': a struct parameter in the registers is not supported by this code generator", F->Name);
        }
    }
    for (S = F->Locals; F->LastSize && S; S = S->Next) {
        if (S->Param && S->Taken && S->Off == 0) {
            LastSym = S;
        }
    }
    memset (&D, 0, sizeof (D));
    if (LastSym) {
        Late = LastSym->OnStack && Frame;
        if (!Late) {
            D = ToMem (AddrNode (LastSym, 0), F->LastSize, 0);
        }
    } else if (Last >= 0) {
        D = ToVar (Last);
        Late = Frame != 0 && (F->V[Last].OnStack || F->V[Last].Loc >= LOC_REG);
    }
    if ((LastSym || Last >= 0) && !Late) {
        if (Last >= 0 && !LastSym && F->LastSize == 1 && D.Size > 1) {
            D.Size = 1;
            FromAX (&D, 1);
            D.Size = F->V[Last].Bytes;
            Put (&D, 1, F->V[Last].Uns ? Num (0, 1) : Sign (RegLane (Last, 0)));
        } else {
            FromAX (&D, F->LastSize);
        }
    }
    if (Late) {                                                 /* the way there needs A: over temporary bytes */
        Opnd O = StaticPlace (LOC_SCRATCH + SCRATCH_SIZE - 2);
        Index (I_STA, &O);
        ++O.V;
        if (F->LastSize > 1) {
            Index (I_STX, &O);
        }
    }
    if (Frame) {
        for (I = Frame; I > 255; I -= 255) {
            Imm (I_LDY, 255);
            Call ("subysp");
        }
        if (I == 1) {
            Call ("decsp1");
        } else if (I == 2) {
            Call ("decsp2");
        } else {
            Imm (I_LDY, I);
            Call ("subysp");
        }
        Lose (REG_A);
        Lose (REG_Y);
        KillMem (AddrNode (N8_Sym ("c_sp"), 0), 2);
    }
    if (Late) {
        if (LastSym) {
            TempUsed = 3 << (SCRATCH_SIZE - SCRATCH_VARS - 2);  /* (A and X are there) */
            D = ToMem (ReadyAddr (AddrNode (LastSym, 0), F->LastSize), F->LastSize, 0);
        }
        for (K = 0; K < D.Size && K < F->LastSize && !Failed; ++K) {
            Opnd O = StaticPlace (K < 2 ? LOC_SCRATCH + SCRATCH_SIZE - 2 + K : LOC_SCRATCH + K - 2);
            Index (I_LDA, &O);
            NewA ();
            PutA (&D, K);
        }
        if (F->LastSize == 1 && D.Size > 1 && Last >= 0 && !LastSym) {
            Put (&D, 1, F->V[Last].Uns ? Num (0, 1) : Sign (RegLane (Last, 0)));
        }
        TempUsed = CacheCount = 0;
        Pin[REG_X] = Pin[REG_Y] = 0;
    }
    if (F->Slots) {
        for (I = 0; F->Rec == REC_CALLS && I < F->VCount; ++I) {
            const VReg V = F->V[I];
            int Slot = F->PLoc + N8_ParamSlot (F, V.Param - 1);
            if (V.Param > F->LastSize && V.Entry && V.Loc >= 0 && (V.OnStack || V.Loc != Slot)) {
                SlotCopy (Slot, V.Narrow ? 1 : V.Size, ToVar (I), V.Size, V.Uns);
            }
        }
        for (S = F->Locals; F->Rec == REC_CALLS && S; S = S->Next) {
            if (S->Param && S->Taken && S->Off >= F->LastSize) {
                SlotCopy (F->PLoc + N8_ParamSlot (F, S->Off), S->Size, ToMem (ReadyAddr (AddrNode (S, 0), S->Size), S->Size, 0), S->Size, 1);
            }
        }
        return;
    }
    for (I = 0; I < F->VCount; ++I) {
        const VReg* V = &F->V[I];
        int64_t Off = Frame + V->Param - 1 - Stacked;
        Node* T;
        if (!V->Param || !V->Entry || V->Loc < 0 || V->Param - 1 < Stacked || (V->OnStack && V->Loc == Off)) {
            continue;
        }
        T = Mk (N_LOAD, V->Narrow ? 1 : V->Size, Off + V->Size <= 256 ? Mk (N_ADD, 2, StackPointer (), Num (Off, 2))
                                                                      : Mk (N_ADD, 2, StackPointer (), Num (Off, 2)), 0);
        D = ToVar (I);
        if (V->Narrow) {
            T = Mk (N_EXT, V->Size, T, 0);
            T->Uns = V->Uns;
        }
        Wide (Ready (T), &D);
        TempUsed = CacheCount = 0;
        Pin[REG_X] = Pin[REG_Y] = 0;
    }
    if (F->VArgBase >= 0 && F->V[F->VArgBase].Loc >= 0) {       /* above the byte with the size of the parameters */
        Node* P = Mk (N_LOAD, 1, Mk (N_ADD, 2, StackPointer (), Num (Frame, 2)), 0);
        D = ToVar (F->VArgBase);
        Wide (Ready (Mk (N_ADD, 2, Mk (N_ADD, 2, StackPointer (), AsWord (P)), Num (Frame, 2))), &D);
    }
}

static void RegVars (void)
/* Which variables living in A, X, Y are alive where? */
{
    int B, I, J, R, Any = 0;
    int Count = F->StCount + 2;
    unsigned* Live;
    for (R = 0; R < 3; ++R) {
        LiveVar[R] = xrealloc (LiveVar[R], Count * sizeof (int));
        OutVar[R] = xrealloc (OutVar[R], Count * sizeof (int));
        memset (LiveVar[R], 0, Count * sizeof (int));
        memset (OutVar[R], 0, Count * sizeof (int));
        Keep[R] = 0;
    }
    for (I = 0; I < F->VCount; ++I) {
        Any |= F->V[I].Loc >= LOC_REG;
    }
    if (!Any) {
        return;
    }
    N8_Liveness (F);
    Live = xmalloc (((F->VCount + 31) / 32 + 1) * 4);
    for (B = 0; B < N8_BlockCount; ++B) {
        const Block* K = &N8_Blocks[B];
        memcpy (Live, K->Out, ((F->VCount + 31) / 32 + 1) * 4);
        for (I = K->End - 1; I >= K->First; --I) {
            const Stmt* S = F->St[I];
            for (J = 0; J < F->VCount; ++J) {
                if (F->V[J].Loc >= LOC_REG && BIT_GET (Live, J)) {
                    OutVar[F->V[J].Loc - LOC_REG][I] = J + 1;
                }
            }
            if (S->R >= 0) {
                BIT_CLR (Live, S->R);
            }
            N8_StNoteUses (S, Live, 0);
            for (J = 0; J < F->VCount; ++J) {
                if (F->V[J].Loc >= LOC_REG && BIT_GET (Live, J)) {
                    LiveVar[F->V[J].Loc - LOC_REG][I] = J + 1;
                }
            }
        }
    }
    xfree (Live);
}

static void SetVars (int I)
/* The variables living in the registers are there before the statement, whatever way led to it */
{
    int K;
    for (K = 0; K < 3; ++K) {
        if (LiveVar[K][I]) {
            Now.R[K].Var = LiveVar[K][I];
        }
    }
}

static int VolatileBytes (const Node* N)
/* The bytes of volatile objects that the tree reads */
{
    return N == 0 ? 0 : (N->Op == N_LOAD && N->Vol ? N->Size : 0) + VolatileBytes (N->A) + VolatileBytes (N->B);
}

static void CheckVolatile (const Stmt* S, int From)
/* Do the statement's instructions, from that one on, access each byte of the volatile objects once? If not: with a statement of its own
** for each access
*/
{
    int I, N = VolatileBytes (S->A) + VolatileBytes (S->B) + (S->Op == S_STORE && S->Vol ? S->Size : 0);
    for (I = 0; S->Op == S_CALL && I < S->Count; ++I) {
        N += VolatileBytes (S->Arg[I]);
    }
    for (; From < F->ICount; ++From) {
        N -= F->I[From].Vol;
    }
    if (N) {
        Failed = __LINE__;
    }
}

static int Select (Fn* Func)
{
    int I, J, K;
    F = Func;
    F->ICount = 0;
    PoolNow = 0;
    PoolUsed = 0;
    if (LStates == 0) {
        LStates = xmalloc (0x10000 * sizeof (LState));
        LCount = xmalloc (0x10000 * sizeof (int));
    }
    memset (LCount, 0, 0x10000 * sizeof (int));
    for (I = 0; I < F->StCount; ++I) {
        const Stmt* S = F->St[I];
        if (S->Op == S_JUMP || S->Op == S_BRANCH) {
            ++LCount[S->L & 0xFFFF];
        }
        if (S->Op == S_SWITCH) {
            LCount[S->L & 0xFFFF] = 1000000;
            for (J = 0; J < S->Count; ++J) {
                LCount[S->CaseL[J] & 0xFFFF] = 1000000;
            }
        }
        if (S->Op == S_LABEL) {
            LStates[S->L & 0xFFFF].Seen = 0;
        }
    }
    TempUsed = Pushed = Failed = PostCount = CacheCount = 0;
    memset (Pin, 0, sizeof (Pin));
    RegVars ();
    for (I = 0; I < 3; ++I) {
        Keep[I] = LiveVar[I][0];
    }
    Entry ();
    for (I = 0; I < 3; ++I) {
        int V = F->StCount ? LiveVar[I][0] : 0;
        if (V && F->V[V - 1].Param && Now.R[I].Var != V) {
            return 0;
        }
    }
    SetVars (0);
    for (I = J = 0; I < F->StCount && !Failed; ++I) {
        Stmt* S = F->St[I];
        int From = F->ICount;
        int Next = I + IsPair (I);
        TempUsed = CacheCount = 0;
        Pin[REG_X] = Pin[REG_Y] = 0;
        while (J + 1 < N8_BlockCount && I >= N8_Blocks[J].End) {
            ++J;
        }
        LoopDepth = J < N8_BlockCount ? N8_Blocks[J].Depth : 0;
        for (K = 0; K < 3; ++K) {
            Keep[K] = OutVar[K][Next];
            if (LiveVar[K][I] && N8_StUses (S, LiveVar[K][I] - 1)) {
                Keep[K] = LiveVar[K][I];
            }
        }
        switch (S->Op) {
            case S_LABEL: {
                LState* L = &LStates[S->L & 0xFFFF];
                int Falls = I == 0 || (F->St[I - 1]->Op != S_JUMP && F->St[I - 1]->Op != S_RET && F->St[I - 1]->Op != S_SWITCH);
                Label (S->L);
                if (L->Seen == LCount[S->L & 0xFFFF] && L->Seen) {      /* all jumps to it come from above */
                    if (Falls) {
                        ToLabel (S->L);
                    }
                    Now = L->S;
                } else {
                    ForgetAll ();
                }
                SetVars (I);
                break; }
            case S_ASSIGN:
                if (Next > I) {
                    Dest D = ToVar (F->St[Next]->R);
                    Dest Quot = ToVar (S->R);
                    Routine (&D, F->St[Next]->A, &Quot);
                    I = Next;
                } else {
                    Assign (S->R, S->A);
                }
                break;
            case S_STORE:   Store (S->A, S->B, S->Size, S->Vol); break;
            case S_CALL:    CallFn (S); break;
            case S_JUMP:
                ToLabel (S->L);
                Branch (I_BRA, S->L);
                break;
            case S_BRANCH:
                CondBranch (Ready (S->A), S->Sense, S->L);
                {
                    State Old = Now;
                    if (ToTarget.Seen) {
                        Now = ToTarget.S;
                        ToLabel (S->L);
                    } else {
                        --LCount[S->L & 0xFFFF];
                    }
                    Now = Old;
                }
                break;
            case S_SWITCH:  Switch (S); break;
            case S_RET:     Return (S->A); break;
            case S_COPY:    CopyMem (S); break;
            case S_ASM:
                if (S->A) {
                    LoadAX (Ready (S->A), S->A->Size);
                }
                Emit (I_ASM, AM_NONE)->Sym = S->Text;
                ForgetAll ();
                if (S->R >= 0 && F->V[S->R].Loc >= 0) {
                    Dest D = ToVar (S->R);
                    FromAX (&D, 2);
                }
                break;
            default:
                break;
        }
        CheckVolatile (S, From);
        /* are the variables living in registers there that are needed behind the statement? */
        for (K = 0; K < 3; ++K) {
            if (OutVar[K][I] && Now.R[K].Var != OutVar[K][I]) {
                Failed = __LINE__;
            }
        }
    }
    if (Failed && N8_DumpTrees) {
        fprintf (stderr, "statement %d: failed in line %d\n", I - 1, Failed);
    }
    return !Failed;
}

int N8_Select8 (Fn* Func)
/* 0: too few places for temporary values */
{
    int Regs = Func->VCount;
    unsigned Label = Func->Seg->NextLabel;
    for (Remember = 1; !Select (Func); --Remember) {    /* (remembered pointers can be in the way of a value of four bytes) */
        if (!Remember) {
            return 0;
        }
        Func->VCount = Regs;
        Func->Seg->NextLabel = Label;
    }
    return 1;
}
