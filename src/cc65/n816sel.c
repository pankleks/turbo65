/*****************************************************************************/
/*                                                                           */
/*                                 n816sel.c                                 */
/*                                                                           */
/*                     65816 code generator: instructions                    */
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



/* n816sel.c - 65816 code generator, part 4: instructions for the statements. See n816.h
**
** Values are computed in A (16 bits), X and Y (always 16 bits here) are pointers and indices. What the three registers hold is
** known as trees (Regs), so a value that is there already is not loaded again. A longer value has its low word at the place, the
** high word two bytes behind it.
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
/*                         what is in the registers                          */
/*****************************************************************************/

#define ALTS 5
typedef struct {
    Node* T[ALTS];
    unsigned char W[ALTS];              /* 1 = only the low byte, 2 = all */
    int N;
    int Var;                            /* 1 + the variable that lives in the register, if its value is there now */
} Reg;
typedef struct { Reg A, X, Y; } State;
static State Now;
static int Flags;                       /* N and Z are those of A: 0 = no, 1 = of its low byte (or all), 2 = of all */
static int FlagsVar, FlagsAt;           /* Z is that of a variable (1 + its number), if no instruction came since */
static int LoopDepth;                   /* of the statement in work */
static int Failed;                      /* too few places for temporary values */
static int XBusy, YBusy;                /* X, Y holds an address that is needed */
static int Keep[3];                     /* A, X, Y: 1 + the variable living there that this statement or a later one reads */
static int* LiveVar[3];                 /* .. alive before each statement */
static int* OutVar[3];                  /* .. behind it */
static int AnyVar;                      /* is there one? */
static int LastIdx;                     /* the index register used last */
static int Pushed;                      /* bytes on the C stack for a call in work */
static int TempUsed;                    /* bits: words of the scratch bytes for temporary values */

typedef struct { State S; int Seen, Valid; } LState;
static LState* LStates;                 /* at labels */
static int* LCount;                     /* jumps to each label */

static Node* Narrowed (Node* N)
/* The part of the tree that gives the low byte */
{
    while (N->Op == N_EXT || N->Op == N_LO) {
        N = N->A;
    }
    return N;
}

static int Holds (const Reg* R, Node* N, int W)
{
    int I;
    if (W == 1) {
        N = Narrowed (N);
    }
    if (R->Var && N->Op == N_VREG && N->R == R->Var - 1 && N->V == 0) {
        return 1;
    }
    for (I = 0; I < R->N; ++I) {
        if (W == 1) {
            if (N8_SameTree (Narrowed (R->T[I]), N)) {
                return 1;
            }
            /* (the low byte of a word in memory) */
            if (N->Op == N_LOAD && !N->Vol && Narrowed (R->T[I])->Op == N_LOAD && !Narrowed (R->T[I])->Vol &&
                N8_SameTree (N->A, Narrowed (R->T[I])->A)) {
                return 1;
            }
        } else if (R->W[I] == 2 && N8_SameTree (R->T[I], N)) {
            return 1;
        }
    }
    return 0;
}

static int IsRegVar (const Node* N)
/* A variable that lives in A, X or Y */
{
    return N->Op == N_VREG && F->V[N->R].Loc >= LOC_REG;
}

static int NumberOf (const Reg* R)
{
    return R == &Now.A ? REG_A : R == &Now.X ? REG_X : REG_Y;
}

static int Reserved (const Reg* R)
/* Does the value of a variable live there that is still needed? */
{
    return R->Var && Keep[NumberOf (R)] == R->Var;
}

static void Lose (Reg* R)
/* No one knows what is there */
{
    R->N = R->Var = 0;
}

static void AddTree (Reg* R, Node* N, int W)
{
    if (IsRegVar (N) && F->V[N->R].Loc == LOC_REG + NumberOf (R)) {
        R->Var = N->R + 1;
        return;
    }
    if (N8_HasLoad (N, 1) || Holds (R, N, W)) {
        return;
    }
    if (R->N == ALTS) {
        memmove (R->T, R->T + 1, (ALTS - 1) * sizeof (Node*));
        memmove (R->W, R->W + 1, ALTS - 1);
        --R->N;
    }
    R->T[R->N] = N;
    R->W[R->N++] = W;
}

static void SetTree (Reg* R, Node* N, int W)
{
    Lose (R);
    if (N) {
        AddTree (R, N, W);
    }
}

static void Drop (Reg* R, int VReg, const Node* Addr, int Size, int All)
/* Forget what depends on a register, or on memory */
{
    int I, N = 0;
    if (VReg >= 0 && R->Var == VReg + 1) {
        R->Var = 0;
    }
    for (I = 0; I < R->N; ++I) {
        if (VReg >= 0 ? !N8_Uses (R->T[I], VReg) : !N8_Reads (R->T[I], All ? 0 : Addr, Size)) {
            R->T[N] = R->T[I];
            R->W[N++] = R->W[I];
        }
    }
    R->N = N;
}

static void KillReg (int R)
{
    Drop (&Now.A, R, 0, 0, 0);
    Drop (&Now.X, R, 0, 0, 0);
    Drop (&Now.Y, R, 0, 0, 0);
}

static void KillMem (const Node* Addr, int Size)
/* Addr = 0: all memory */
{
    Drop (&Now.A, -1, Addr, Size, Addr == 0);
    Drop (&Now.X, -1, Addr, Size, Addr == 0);
    Drop (&Now.Y, -1, Addr, Size, Addr == 0);
}

static void ForgetAll (void)
{
    memset (&Now, 0, sizeof (Now));
    Flags = 0;
}

static void Meet (Reg* A, const Reg* B)
/* What is known on both ways */
{
    int I, J, N = 0;
    if (A->Var != B->Var) {
        A->Var = 0;
    }
    for (I = 0; I < A->N; ++I) {
        for (J = 0; J < B->N; ++J) {
            if (N8_SameTree (A->T[I], B->T[J])) {
                A->T[N] = A->T[I];
                A->W[N++] = A->W[I] < B->W[J] ? A->W[I] : B->W[J];
                break;
            }
        }
    }
    A->N = N;
}

static void ToLabel (int L)
/* A jump to a label: note what is known */
{
    LState* S = &LStates[L & 0xFFFF];
    if (S->Seen++ == 0) {
        S->S = Now;
        S->Valid = 1;
    } else if (S->Valid) {
        Meet (&S->S.A, &Now.A);
        Meet (&S->S.X, &Now.X);
        Meet (&S->S.Y, &Now.Y);
    }
}

/*****************************************************************************/
/*                                instructions                               */
/*****************************************************************************/

typedef struct { iam_t Mode; const char* Sym; int64_t V; int Zp, Vol; } Opnd;

static int ByteIndex;                   /* chars go to X and Y with LDX of 8 bits, not through A */

static int IsByteValue (const Node* N)
/* 0 to 255? */
{
    int64_t Min, Max;
    N8_Range (N, &Min, &Max);
    return Min >= 0 && Max <= 255;
}

static int WidthOf (const Reg* R)
/* The size that an index register must have, for what it holds: 0 = any */
{
    int I;
    if (R->Var && F->V[R->Var - 1].Min >= 0 && F->V[R->Var - 1].Max <= 255) {
        return 0;
    }
    for (I = 0; I < R->N; ++I) {
        if (R->W[I] == 2 && IsByteValue (R->T[I])) {
            return 0;
        }
    }
    return 2;
}

static void DropWide (Reg* R)
/* X and Y get 8 bits: a longer value is lost */
{
    if (WidthOf (R) == 2) {
        Lose (R);
    }
}

static Ins* Emit0 (iop_t Op, iam_t Mode, int M, int X)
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
    I->M = M;
    I->X = X;
    return I;
}

static void Op0 (iop_t Op, int M, int X)
{
    Emit0 (Op, AM_NONE, M, X);
}

static void Acc (iop_t Op, int M)
{
    Emit0 (Op, AM_ACC, M, 0);
}

static void Imm (iop_t Op, int64_t V, int M)
{
    int Index = Op == I_LDX || Op == I_LDY || Op == I_CPX || Op == I_CPY;
    Ins* I = Emit0 (Op, AM_IMM, Index ? 0 : M, Index && (V & 0xFF00) ? 2 : 0);
    I->V = V & 0xFFFF;
}

static void ImmIndex (iop_t Op, int64_t V, const Reg* R)
/* CPX, CPY: X and Y as wide as what they hold */
{
    Imm (Op, V, 0);
    if (WidthOf (R)) {
        F->I[F->ICount - 1].X = 2;
    }
}

static void OpO (iop_t Op, const Opnd* O, int M)
{
    int Index = Op == I_LDX || Op == I_LDY || Op == I_CPX || Op == I_CPY || Op == I_STX || Op == I_STY;
    Ins* I = Emit0 (Op, O->Mode, Index ? 0 : M, Index ? 2 : O->Mode == AM_X ? WidthOf (&Now.X) :
                    O->Mode == AM_Y || O->Mode == AM_INDY ? WidthOf (&Now.Y) : 0);
    I->Sym = O->Sym;
    I->V = O->V;
    I->Zp = O->Zp;
    I->Vol = O->Vol;
}

static void Label (int L)
{
    Emit0 (I_LABEL, AM_NONE, 0, 0)->L = L;
}

static void Branch (iop_t Op, int L)
{
    Emit0 (Op, AM_NONE, 0, 0)->L = L;
}

static void Call (const char* Name)
/* One of our routines: 16 bits before and after */
{
    Ins* I = Emit0 (I_JSR, AM_MEM, 2, 2);
    I->Sym = Name;
    I->MOut = I->XOut = 2;
    Flags = 0;
}

/*****************************************************************************/
/*                                  operands                                 */
/*****************************************************************************/

static const char* const ScratchName[SCRATCH_SIZE / 2] = {
    "sreg", "regsave", "regsave+2", "ptr1", "ptr2", "ptr3", "ptr4", "tmp1", "tmp3"
};

static Opnd StaticPlace (int Loc, int Off)
{
    Opnd O;
    int L = LOC_OFFS (Loc) + Off;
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
        default:
            O.Sym = xstrdup (LocalDataLabelName (F->OwnLabel));
            O.V = L;
            break;
    }
    return O;
}

static int IsStackSym (const Node* N)
{
    return N->Op == N_ADDR && N->S->Frame && N->S->OnStack;
}

static Opnd AddrOpnd (const Node* N)
/* Memory at an ADDR node that is not on the C stack */
{
    Opnd O;
    if (N->S->Frame) {
        O = StaticPlace (N->S->Loc, 0);
        O.V += N->V;
    } else {
        memset (&O, 0, sizeof (O));
        O.Mode = AM_MEM;
        O.Sym = N->S->Name;
        O.V = N->V;
        O.Zp = N->S->Zp;
    }
    return O;
}

static Node* Temp (int Size)
/* A new register in the scratch bytes for temporary values. (Free them with TempUsed = the old one.) */
{
    int I, R = N8_NewReg (F, Size);
    int Bits = Size == 4 ? 3 : 1;
    for (I = 0; I < (SCRATCH_SIZE - SCRATCH_VARS) / 2; I += Size / 2) {
        if ((TempUsed & (Bits << I)) == 0) {
            TempUsed |= Bits << I;
            F->V[R].Loc = LOC_SCRATCH + SCRATCH_VARS + 2 * I;
            F->V[R].Min = Size == 4 ? -INT64_C (2147483648) : -INT64_C (32768);
            F->V[R].Max = Size == 4 ? INT64_C (2147483647) : INT64_C (32767);
            /* (what was known of this place is gone) */
            for (I = 0; I < F->VCount - 1; ++I) {
                if (!F->V[I].OnStack && F->V[I].Loc >= 0 && F->V[I].Loc < F->V[R].Loc + Size && F->V[R].Loc < F->V[I].Loc + F->V[I].Size) {
                    KillReg (I);
                    F->V[I].Loc = -1;
                }
            }
            return N8_Reg (F, R);
        }
    }
    Failed = 1;
    TempUsed = 0;
    F->V[R].Loc = LOC_SCRATCH + SCRATCH_VARS;
    return N8_Reg (F, R);
}

static int Kind (Node* N, int Need);
static Opnd Get (Node* N, int Need);
static void EvalA (Node* N, int Need);
static void EvalLong (Node* N, Node* To);

static Node* RegPart (Node* N, int Off)
/* Two bytes of a long register */
{
    Node* M = N8_Reg (F, N->R);
    M->Size = 2;
    M->V = N->V + Off;
    return M;
}

static int IsStackReg (const Node* N)
{
    return N->Op == N_VREG && F->V[N->R].OnStack;
}

static int XLoadable (Node* N)
/* Can the value go to X or Y without using A? (also later, whatever X and Y hold now) */
{
    if (N->Size != 2) {
        return 0;
    }
    switch (N->Op) {
        case N_CONST:   return 1;
        case N_ADDR:    return !IsStackSym (N);
        case N_VREG:    return !IsStackReg (N);
        case N_LOAD:    return !N->Vol && (N->A->Op == N_CONST || (N->A->Op == N_ADDR && !IsStackSym (N->A)));
        case N_ADD:     return N->B->Op == N_CONST && (N->B->V <= 2 || N->B->V >= 0xFFFE) && N->A->Op != N_ADD && XLoadable (N->A);
        default:        return 0;
    }
}

static int IsSmallStep (int64_t V)
{
    V = (short) V;
    return V >= -2 && V <= 2;
}

static void Steps (iop_t Inc, iop_t Dec, int64_t V, int X)
{
    for (V = (short) V; V > 0; --V) {
        Op0 (Inc, 0, X);
    }
    for (; V < 0; ++V) {
        Op0 (Dec, 0, X);
    }
}

static int StepFrom (const Reg* R, const Node* N, int64_t* Step)
/* Is the value only 1 or 2 away from what the register holds? */
{
    int I;
    const Node* Base = N->Op == N_ADD && N->B->Op == N_CONST ? N->A : N;
    int64_t Off = Base == N ? 0 : N->B->V;
    for (I = 0; I < R->N; ++I) {
        const Node* T = R->T[I];
        const Node* TB = T->Op == N_ADD && T->B->Op == N_CONST ? T->A : T;
        int64_t TO = TB == T ? 0 : T->B->V;
        if (R->W[I] != 2) {
            continue;
        }
        if (N->Op == N_CONST && T->Op == N_CONST) {
            *Step = N->V - T->V;
            return IsSmallStep (*Step);
        }
        if (N8_SameTree (Base, TB)) {
            *Step = Off - TO;
            return IsSmallStep (*Step);
        }
    }
    return 0;
}

static Opnd NumOpnd (int64_t V, iam_t Mode)
{
    Opnd O;
    memset (&O, 0, sizeof (O));
    O.Mode = Mode;
    O.V = V & 0xFFFF;
    O.Zp = O.V < 0x100 && Mode != AM_Y;
    return O;
}

static void LoadIndexTo (Node* N, int Y, int Final);

static void LoadIndex (Node* N, int Y)
{
    LoadIndexTo (N, Y, 0);
}

static void LoadIndexTo (Node* N, int Y, int Final)
/* The value to X or Y; through A if there is no other way. Final: 1 + the variable living there, this is its new value */
{
    Reg* R = Y ? &Now.Y : &Now.X;
    Reg* Other = Y ? &Now.X : &Now.Y;
    int64_t Step;
    Opnd O;
    int Wide = IsByteValue (N) || (Final && IsByteValue (N8_Reg (F, Final - 1))) ? 0 : 2;
    if (Holds (R, N, 2)) {
        return;
    }
    if ((Y ? YBusy : XBusy) || (!Final && Reserved (R))) {
        Failed = 1;                     /* (only with variables in X and Y: another place for them, then) */
        return;
    }
    Flags = 0;
    if (Holds (Other, N, 2)) {
        Op0 (Y ? I_TXY : I_TYX, 0, Wide);
    } else if (StepFrom (R, N, &Step)) {
        Steps (Y ? I_INY : I_INX, Y ? I_DEY : I_DEX, Step, Wide || WidthOf (R) ? 2 : 0);
    } else if (ByteIndex && !Wide && N->Op == N_EXT && N->A->Size == 1 && !(XBusy && WidthOf (&Now.X)) && !(YBusy && WidthOf (&Now.Y)) &&
               !(Reserved (Other) && WidthOf (Other))) {
        /* a char: with 8 bits. The high byte is 0 then */
        if (Holds (&Now.A, N->A, 1) || Kind (N->A, 1) != 1 || Get (N->A, 1).Mode != AM_MEM) {
            EvalA (N->A, 1);
            DropWide (Other);
            Op0 (Y ? I_TAY : I_TAX, 0, 1);
            Flags = 0;
        } else {
            O = Get (N->A, 1);
            DropWide (Other);
            OpO (Y ? I_LDY : I_LDX, &O, 0);
            F->I[F->ICount - 1].X = 1;
        }
    } else if (Holds (&Now.A, N, 2)) {
        Op0 (Y ? I_TAY : I_TAX, 2, Wide);
    } else if (!XLoadable (N)) {
        EvalA (N, 2);
        Op0 (Y ? I_TAY : I_TAX, 2, Wide);
        Flags = Wide ? 2 : 0;
    } else {
        switch (N->Op) {
            case N_CONST:
                Imm (Y ? I_LDY : I_LDX, N->V, 0);
                break;
            case N_ADDR:
                O = AddrOpnd (N);
                O.Mode = AM_IMM;
                OpO (Y ? I_LDY : I_LDX, &O, 0);
                break;
            case N_VREG:
                if (IsRegVar (N)) {
                    Failed = 1;         /* (its value is lost) */
                    return;
                }
                O = StaticPlace (F->V[N->R].Loc, (int) N->V);
                OpO (Y ? I_LDY : I_LDX, &O, 0);
                if (!Wide) {
                    F->I[F->ICount - 1].X = 0;                          /* (the high byte is 0, also with 8 bits) */
                }
                break;
            case N_LOAD:
                O = N->A->Op == N_CONST ? NumOpnd (N->A->V, AM_MEM) : AddrOpnd (N->A);
                OpO (Y ? I_LDY : I_LDX, &O, 0);
                break;
            default:                    /* + 1, 2 */
                LoadIndex (N->A, Y);
                Steps (Y ? I_INY : I_INX, Y ? I_DEY : I_DEX, N->B->V, Wide || !IsByteValue (N->A) ? 2 : 0);
                break;
        }
    }
    SetTree (R, N, 2);
}

static int Index (Node* N, int OnlyX)
/* The value to an index register, returns AM_X or AM_Y. OnlyX: 1 = X, 2 = X if it is free */
{
    int Y;
    int NoX = XBusy || Reserved (&Now.X);
    int NoY = YBusy || Reserved (&Now.Y);
    if (Holds (&Now.X, N, 2)) {
        Y = 0;
    } else if (OnlyX != 1 && Holds (&Now.Y, N, 2)) {
        Y = 1;
    } else if (OnlyX == 1) {
        Y = 0;
    } else if (NoX || NoY) {
        Y = NoX;
    } else if (OnlyX) {
        Y = 0;
    } else {
        Y = (LastIdx == AM_X && Now.X.N > 0);
    }
    LoadIndex (N, Y);
    return LastIdx = Y ? AM_Y : AM_X;
}

static int IsStaticAddr (const Node* N)
{
    return N->Op == N_ADDR && !IsStackSym (N);
}

/* The CPU adds an index of 16 bits to an address of 16 bits, and what goes beyond $FFFF is in the next bank, where the C program
** has nothing. So the sum must not wrap around: neither of the two may be a negative number on its way to an address, unless it is
** certain that the other one is not large enough to bring it back over 0. (With an operand in the zero page and X the sum stays in
** bank 0.) The addresses that a program computes lie above the zero page and the CPU's stack.
*/
#define LOWEST          0x200

static int IndexedOK (const Node* N)
/* Address index + variable: may the CPU add them? The object begins at the variable, the memory that is meant is T bytes behind that,
** T >= 0. The index is T - V, V the offset at the variable: it is a negative number only if T < V. T is V + some multiple of
** N8_StepOf, so if V is less than that, T cannot be less than V.
*/
{
    int64_t Min, Max, Step;
    if (!IsStaticAddr (N->B)) {
        return 0;
    }
    if (N->B->V <= 0) {                 /* the index is T - V, not negative, and the address with V not below 0 */
        return N->B->V == 0 || (N->B->V >= -LOWEST && !AddrOpnd (N->B).Zp);
    }
    Step = N8_StepOf (N->A);
    if (Step == 0 || N->B->V < Step) {
        return 1;
    }
    N8_Range (N->A, &Min, &Max);
    return Min >= 0;
}

static int IsZpReg (const Node* N)
{
    return N->Op == N_VREG && !F->V[N->R].OnStack && (LOC_KIND (F->V[N->R].Loc) == LOC_SCRATCH || LOC_KIND (F->V[N->R].Loc) == LOC_ZP);
}

static int SmallOffset (const Node* N)
/* value + constant that the CPU may add: the value is the address - the constant */
{
    int64_t Min, Max;
    if (N->Op != N_ADD || N->B->Op != N_CONST) {
        return 0;
    }
    if (N->B->V <= LOWEST || (N->B->V < 0x8000 && N8_IsCPointer (F, N->A))) {
        return 1;
    }
    N8_Range (N->A, &Min, &Max);
    return Min >= 0 && Max + N->B->V <= 0xFFFF;
}

static int IndirectOK (const Node* P, const Node* I)
/* (P),y with I in Y: P is the address - I */
{
    int64_t Min, Max;
    if (!IsZpReg (P)) {
        return 0;
    }
    N8_Range (I, &Min, &Max);
    return Min >= 0 && (Max <= LOWEST || N8_IsCPointer (F, P));
}

static int StackIndex (const Node* N, int64_t* Off)
/* Address index + array on the C stack: Y gets the distance from c_sp, that is a small number whatever the index is */
{
    if (N->Op == N_ADD && IsStackSym (N->B)) {
        *Off = N->B->S->Loc + N->B->V + Pushed;
        return 1;
    }
    return 0;
}

static int AddrKind (Node* A)
/* Can memory at this address be an operand, without A? 0: no, 1: directly, 2: with X or Y */
{
    if (A->Op == N_CONST || IsStaticAddr (A)) {
        return 1;
    }
    if (IsStackSym (A)) {
        return 2;
    }
    if (IsZpReg (A)) {
        return 1;
    }
    if (A->Op == N_ADD && IndexedOK (A) && XLoadable (A->A)) {
        return 2;
    }
    if (SmallOffset (A) && XLoadable (A->A)) {
        return 2;
    }
    if (A->Op == N_ADD && ((IndirectOK (A->A, A->B) && XLoadable (A->B)) || (IndirectOK (A->B, A->A) && XLoadable (A->A)))) {
        return 2;
    }
    return XLoadable (A) ? 2 : 0;
}

static Opnd StackOpnd (int64_t Off)
/* Memory on the C stack */
{
    Opnd O;
    LoadIndex (N8_Const (Off, 2), 1);
    memset (&O, 0, sizeof (O));
    O.Mode = AM_INDY;
    O.Sym = "c_sp";
    O.Zp = 1;
    return O;
}

static Opnd Addr (Node* A, int OnlyX)
/* The operand for memory at the address; may use A if AddrKind is 0. OnlyX: 1 = no Y, 2 = no (zp) */
{
    Opnd O;
    int64_t Off;
    if (A->Op == N_CONST) {
        return NumOpnd (A->V, AM_MEM);
    }
    if (IsStaticAddr (A)) {
        return AddrOpnd (A);
    }
    if (!OnlyX && IsStackSym (A)) {
        return StackOpnd (A->S->Loc + A->V + Pushed);
    }
    if (!OnlyX && IsZpReg (A) && !Holds (&Now.X, A, 2)) {
        O = StaticPlace (F->V[A->R].Loc, (int) A->V);
        O.Mode = AM_IND;
        return O;
    }
    if (A->Op == N_ADD && IndexedOK (A)) {
        O = AddrOpnd (A->B);
        O.Mode = Index (A->A, OnlyX);
        if (O.Mode == AM_Y) {
            O.Zp = 0;
        }
        return O;
    }
    if (!OnlyX && StackIndex (A, &Off)) {
        LoadIndex (N8_Simplify (N8_Node (N_ADD, 2, A->A, N8_Const (Off, 2))), 1);
        memset (&O, 0, sizeof (O));
        O.Mode = AM_INDY;
        O.Sym = "c_sp";
        O.Zp = 1;
        return O;
    }
    if (SmallOffset (A)) {
        /* (with X it is shorter: "lda 4,x") */
        int Mode = Index (A->A, OnlyX == 1 ? 1 : 2);
        return NumOpnd (A->B->V, Mode);
    }
    if (!OnlyX && A->Op == N_ADD && !Holds (&Now.X, A, 2)) {
        Node* P = IndirectOK (A->A, A->B) ? A->A : IndirectOK (A->B, A->A) ? A->B : 0;
        if (P) {
            LoadIndex (P == A->A ? A->B : A->A, 1);
            O = StaticPlace (F->V[P->R].Loc, (int) P->V);
            O.Mode = AM_INDY;
            return O;
        }
    }
    return NumOpnd (0, Index (A, OnlyX == 1 ? 1 : 2));
}

static Node* Fit (Node* N, int Need)
/* The tree that an operand is made of, for a value of which only the low byte is needed */
{
    if (Need == 1) {
        N = Narrowed (N);
        if (N->Op == N_SHR && N->B->Op == N_CONST && (N->B->V & 7) == 0 && N->B->V < 8 * N->A->Size) {         /* another byte */
            int K = (int) N->B->V / 8;
            if (N->A->Op == N_VREG && !IsRegVar (N->A)) {
                return RegPart (N->A, K);
            }
            if (N->A->Op == N_LOAD && !N->A->Vol) {
                return N8_Node (N_LOAD, 1, N8_Simplify (N8_Node (N_ADD, 2, N->A->A, N8_Const (K, 2))), 0);
            }
        }
    }
    if (N->Op == N_LO && N->Size == 2 && N->A->Size == 4) {             /* the low word of a long */
        if (N->A->Op == N_VREG) {
            return RegPart (N->A, 0);
        }
        if (N->A->Op == N_LOAD && !N->A->Vol) {
            return N8_Node (N_LOAD, 2, N->A->A, 0);
        }
    }
    if (N->Size == 4) {
        if (N->Op == N_VREG) {
            return RegPart (N, 0);
        }
        if (N->Op == N_LOAD && !N->Vol) {
            return N8_Node (N_LOAD, 2, N->A, 0);
        }
        if (N->Op == N_CONST) {
            return N8_Const (N->V, 2);
        }
    }
    return N;
}

static int Kind (Node* N, int Need)
/* Can the value be the operand of an instruction, without using A? 0: no, 1: directly, 2: with X or Y */
{
    N = Fit (N, Need);
    switch (N->Op) {
        case N_CONST:   return 1;
        case N_ADDR:    return !IsStackSym (N);
        case N_VREG:    return IsRegVar (N) ? 0 : IsStackReg (N) ? 2 : 1;
        case N_LOAD:    return (N->Size >= Need && !(N->Vol && N->Size != Need)) ? AddrKind (N->A) : 0;
        default:        return 0;
    }
}

static Opnd Get (Node* N, int Need)
/* The value as an operand */
{
    Opnd O;
    N = Fit (N, Need);
    memset (&O, 0, sizeof (O));
    switch (N->Op) {
        case N_CONST:
            O.Mode = AM_IMM;
            O.V = N->V & 0xFFFF;
            return O;
        case N_ADDR:
            O = AddrOpnd (N);
            O.Mode = AM_IMM;
            return O;
        case N_VREG:
            if (IsRegVar (N)) {
                Failed = 1;
                return O;
            }
            if (IsStackReg (N)) {
                return StackOpnd (F->V[N->R].Loc + N->V + Pushed);
            }
            return StaticPlace (F->V[N->R].Loc, (int) N->V);
        case N_LOAD:
            O = Addr (N->A, 0);
            O.Vol = N->Vol;
            return O;
        default:
            if (!Failed) {
                Internal ("n816: '%s': no operand", F->Name);
            }
            return O;
    }
}

static int MOf (const Node* N, int Need)
/* The size an access must have: a volatile object exactly its own, and a byte at a fixed address: it may be a register of the
** hardware, and the one behind it too
*/
{
    return N->Op == N_LOAD && (N->Vol || (N->Size == 1 && N->A->Op == N_CONST)) ? N->Size : Need == 1 ? 0 : 2;
}

/*****************************************************************************/
/*                                values in A                                */
/*****************************************************************************/

static void SetA (Node* N, int W)
{
    SetTree (&Now.A, N, W);
    Flags = W;
}

static void StoreReg (int R, int Off)
/* A, all 16 bits, to a register */
{
    Opnd O;
    if (F->V[R].Loc >= LOC_REG) {
        Reg* To = F->V[R].Loc == LOC_REG + REG_X ? &Now.X : &Now.Y;
        int Wide = F->V[R].Min >= 0 && F->V[R].Max <= 255 ? 0 : 2;
        if (F->V[R].Loc != LOC_REG + REG_A) {
            Op0 (To == &Now.X ? I_TAX : I_TAY, 2, Wide);
            Lose (To);
            To->Var = R + 1;
        } else {
            Now.A.Var = R + 1;
        }
        return;
    }
    if (F->V[R].OnStack) {
        int Fl = Flags;
        O = StackOpnd (F->V[R].Loc + Off + Pushed);
        Flags = 0 & Fl;
    } else {
        O = StaticPlace (F->V[R].Loc, Off);
    }
    OpO (I_STA, &O, F->V[R].Size == 1 ? 1 : 2);
}

static Node* ToTemp (Node* N, int Need)
/* Evaluate now, to a temporary place */
{
    Node* T;
    EvalA (N, Need);
    T = Temp (2);
    StoreReg (T->R, 0);
    AddTree (&Now.A, T, N->Size == 1 ? 1 : Need);
    return T;
}

static void CondBranch (Node* C, int Sense, int L);

static void Bool (Node* N)
/* A comparison as a number */
{
    int L = N8_NewLabel ();
    Node* A = N->A;
    Node* B = N->B;
    if (N->Op == N_LT && N->B->Op == N_CONST && N->B->V == 0 && A->Size == 2) {         /* the sign bit */
        EvalA (A, 2);
        Acc (I_ASL, 2);
        Op0 (I_TDC, 0, 0);
        Acc (I_ROL, 2);
        return;
    }
    if (A->Size == 2 && (N->Op == N_UGE || N->Op == N_ULT) && (Kind (B, 2))) {
        Opnd O;
        EvalA (A, 2);
        O = Get (B, 2);
        OpO (I_CMP, &O, 2);
        Op0 (I_TDC, 0, 0);
        Acc (I_ROL, 2);
        if (N->Op == N_ULT) {
            Imm (I_EOR, 1, 2);
        }
        return;
    }
    if (N->Op == N_NE && B->Op == N_CONST && B->V == 0) {
        int64_t Min, Max;
        N8_Range (A, &Min, &Max);
        if (A->Size == 2 && Min >= 0 && Max <= 1) {
            EvalA (A, 2);
            return;
        }
    }
    {
        int End = N8_NewLabel ();
        int VX, VY;
        Reg X = Now.X, Y = Now.Y;
        CondBranch (N, 1, L);
        Op0 (I_TDC, 0, 0);
        Branch (I_BRA, End);
        Label (L);
        Imm (I_LDA, 1, 2);
        Label (End);
        VX = Now.X.Var;                 /* (they are still there, on all ways) */
        VY = Now.Y.Var;
        ForgetAll ();
        if (XBusy) {                    /* (an address is waiting in X: nothing has changed it) */
            Now.X = X;
        }
        if (YBusy) {
            Now.Y = Y;
        }
        Now.X.Var = VX;
        Now.Y.Var = VY;
    }
}

static void ShiftWord (nop_t Shift, int K, int Need, int64_t Min, int64_t Max)
/* Shift of A by a constant; Min: the smallest result of a shift to the left; Max: the largest value that goes to the right, -1 = not known */
{
    int I;
    if (Shift == N_SHL) {
        if (K == 15) {
            Acc (I_LSR, 2);
            Op0 (I_TDC, 0, 0);
            Acc (I_ROR, 2);
            return;
        }
        if (K >= 8) {
            Op0 (I_XBA, 0, 0);
            Imm (I_AND, 0xFF00, 2);
            K -= 8;
        }
        for (I = 0; I < K; ++I) {
            Acc (I_ASL, Need == 1 ? 0 : 2);
            F->I[F->ICount - 1].C0 = Need == 2 && Min >= 0;             /* (no bit went out: the value is right as a number) */
        }
        return;
    }
    if (Shift == N_SHR) {
        if (K == 15) {
            Acc (I_ASL, 2);
            Op0 (I_TDC, 0, 0);
            Acc (I_ROL, 2);
            return;
        }
        if (K == 13 || K == 14) {       /* the long way round */
            for (I = K; I <= 16; ++I) {
                Acc (I_ROL, 2);
            }
            Imm (I_AND, 0xFFFF >> K, 2);
            return;
        }
        if ((K == 6 || K == 7) && Max >= 0 && Max < INT64_C (1) << (8 + K)) {
            for (I = K; I < 8; ++I) {
                Acc (I_ASL, 2);
            }
            Op0 (I_XBA, 0, 0);
            Imm (I_AND, 0xFF, 2);
            return;
        }
        if (K >= 8) {
            Op0 (I_XBA, 0, 0);
            Imm (I_AND, 0xFF, 2);
            K -= 8;
        }
        for (I = 0; I < K; ++I) {
            Acc (I_LSR, 2);
        }
        return;
    }
    /* with the sign */
    if (K == 15) {
        Acc (I_ASL, 2);
        Op0 (I_TDC, 0, 0);
        Imm (I_SBC, 0, 2);
        Imm (I_EOR, 0xFFFF, 2);
        return;
    }
    if (K == 8) {
        Op0 (I_XBA, 0, 0);
        Call ("n8sext");
        return;
    }
    if (K <= 2) {
        for (I = 0; I < K; ++I) {
            Imm (I_CMP, 0x8000, 2);
            Acc (I_ROR, 2);
        }
        return;
    }
    if (K > 8) {
        Op0 (I_XBA, 0, 0);
        Imm (I_AND, 0xFF, 2);
        for (I = 8; I < K; ++I) {
            Acc (I_LSR, 2);
        }
    } else {
        for (I = 0; I < K; ++I) {
            Acc (I_LSR, 2);
        }
    }
    Imm (I_EOR, 0x8000 >> K, 2);
    Op0 (I_SEC, 0, 0);
    Imm (I_SBC, 0x8000 >> K, 2);
}

static void ShiftA (Node* N, int Need)
/* Shift of a word by a constant */
{
    int64_t Min = 0, Max = -1;
    EvalA (N->A, N->Op == N_SHL ? Need : 2);
    N8_Range (N->Op == N_SHL ? N : N->A, &Min, &Max);
    ShiftWord (N->Op, (int) N->B->V, Need, Min, Min >= 0 ? Max : -1);
}

static void MulConst (Node* N, int Need)
/* A word times a constant, with shifts and additions */
{
    signed char D[33];
    int Top = 32, I, K = 0;
    Node* V = N->A;
    int Old = TempUsed;
    int M = Need == 1 ? 0 : 2;
    int Low = 0;
    if ((N->B->V & 0xFFFF) == 0) {      /* (a volatile factor is still read) */
        EvalA (V, Need);
        Op0 (I_TDC, 0, 0);
        SetA (0, 0);
        return;
    }
    N8_MulDigits (N->B->V, 2, D);
    while (Top > 0 && (D[Top] == 0 || Top > 16)) {
        --Top;
    }
    if (Top == 16) {                    /* a 1 beyond the word does nothing */
        D[Top] = 0;
        while (Top > 0 && D[Top] == 0) {
            --Top;
        }
    }
    while (D[Low] == 0) {
        ++Low;
    }
    if (Kind (V, Need) == 1 && Top != Low) {
        EvalA (V, Need);
        V = Fit (V, Need);
    } else {
        V = ToTemp (V, Need);
    }
    if (D[Top] < 0) {
        Imm (I_EOR, 0xFFFF, M);
        Acc (I_INC, M);
    }
    for (I = Top - 1; I >= 0; --I) {
        Acc (I_ASL, M);
        ++K;
        if (D[I]) {
            Opnd O = Get (V, Need);
            Op0 (D[I] > 0 ? I_CLC : I_SEC, 0, 0);
            OpO (D[I] > 0 ? I_ADC : I_SBC, &O, M);
        }
    }
    TempUsed = Old;
}

static void ModBits (Node* N)
/* x - x / 2^k * 2^k: a negative number rounds towards zero */
{
    int K = N8_ModBits (F, N);
    int L = N8_NewLabel ();
    int Old = TempUsed;
    Node* V = N->A;
    Opnd O;
    if (Kind (V, 2) == 1) {
        EvalA (V, 2);
        V = Fit (V, 2);
    } else {
        V = ToTemp (V, 2);
    }
    Imm (I_CMP, 0x8000, 2);
    if (K == 1) {
        Imm (I_ADC, 0, 2);
    } else {
        Branch (I_BCC, L);
        Imm (I_ADC, (1 << K) - 2, 2);                   /* (the carry is set) */
        Label (L);
    }
    Imm (I_AND, 0xFFFF ^ ((1 << K) - 1), 2);
    Imm (I_EOR, 0xFFFF, 2);
    O = Get (V, 2);
    Op0 (I_SEC, 0, 0);
    OpO (I_ADC, &O, 2);
    SetA (0, 0);
    TempUsed = Old;
}

static void ShiftVar (Node* N, int Need)
/* Shift of a word by a value: routines with the count in Y, that is 65535 afterwards */
{
    if (YBusy) {                        /* an address that is needed is there */
        Failed = 1;
    }
    if (XLoadable (N->B)) {
        EvalA (N->A, N->Op == N_SHL ? Need : 2);
        LoadIndex (N->B, 1);
    } else if (Kind (N->A, 2) == 1) {
        LoadIndex (N->B, 1);
        EvalA (N->A, 2);
    } else {
        int Old = TempUsed;
        Node* T = ToTemp (N->A, N->Op == N_SHL ? Need : 2);
        LoadIndex (N->B, 1);
        EvalA (T, 2);
        TempUsed = Old;
    }
    Call (N->Op == N_SHL ? "n8shl" : N->Op == N_SHR ? "n8shr" : "n8asr");
    Lose (&Now.Y);
}

static int FreeIndex (void)
/* Can an address wait in X or Y while A is worked out? */
{
    return AnyVar ? !XBusy && !YBusy && !(Reserved (&Now.X) && Reserved (&Now.Y)) : !XBusy;
}

static void Busy (const Opnd* O, int On)
{
    if (O->Mode == AM_X) {
        XBusy = On;
    }
    if (O->Mode == AM_Y) {
        YBusy = On;
    }
}

static void Binary (Node* N, int Need)
{
    Node* A = N->A;
    Node* B = N->B;
    int M = Need == 1 ? 0 : 2;
    int Old = TempUsed;
    int K;
    Opnd O;
    iop_t Op;

    if (Need == 1) {
        A = Narrowed (A);
        B = Narrowed (B);
    }
    if (N->Op != N_SUB) {
        /* the simpler one is the operand; what is in A already stays */
        if (B->Op != N_CONST && !Holds (&Now.A, A, Need) &&
            (Holds (&Now.A, B, Need) || (Kind (A, Need) && !Kind (B, Need)))) {
            Node* T = A;
            A = B;
            B = T;
        }
    }
    if (N->Op == N_ADD && B->Op == N_CONST) {
        int64_t V = Need == 1 ? (signed char) B->V : (short) B->V;
        if (V >= -3 && V <= 3) {
            EvalA (A, Need);
            for (; V > 0; --V) {
                Acc (I_INC, M);
            }
            for (; V < 0; ++V) {
                Acc (I_DEC, M);
            }
            return;
        }
    }
    if (N->Op == N_SUB && A->Op == N_CONST) {           /* c - b = ~b + (c + 1) */
        EvalA (B, Need);
        Imm (I_EOR, 0xFFFF, M);
        if (A->V == 0) {
            Acc (I_INC, M);
        } else if (A->V != 0xFFFF) {
            Op0 (I_CLC, 0, 0);
            Imm (I_ADC, A->V + 1, M);
        }
        return;
    }
    if (N->Op == N_ADD && IsStackSym (B)) {             /* the address of something on the C stack */
        O = StaticPlace (LOC_SCRATCH, 0);
        O.Sym = "c_sp";
        EvalA (A, 2);
        Op0 (I_CLC, 0, 0);
        OpO (I_ADC, &O, 2);
        K = (int) (B->S->Loc + B->V + Pushed);
        if (K) {
            Op0 (I_CLC, 0, 0);
            Imm (I_ADC, K, 2);
        }
        return;
    }
    switch (N->Op) {
        case N_ADD: Op = I_ADC; break;
        case N_SUB: Op = I_SBC; break;
        case N_AND: Op = I_AND; break;
        case N_OR:  Op = I_ORA; break;
        default:    Op = I_EOR; break;
    }
    K = Kind (B, Need);
    if (K) {
        EvalA (A, Need);
        O = Get (B, Need);
    } else if (N->Op == N_SUB && Kind (A, Need)) {      /* a - b = ~b + a + 1 */
        EvalA (B, Need);
        O = Get (A, Need);
        Imm (I_EOR, 0xFFFF, M);
        Op0 (I_SEC, 0, 0);
        OpO (I_ADC, &O, M);
        return;
    } else if (Fit (B, Need)->Op == N_LOAD && Fit (B, Need)->Size >= Need && !Fit (B, Need)->Vol && FreeIndex ()) {
        O = Addr (Fit (B, Need)->A, 2);
        Busy (&O, 1);
        EvalA (A, Need);
        Busy (&O, 0);
    } else {
        Node* T = ToTemp (B, Need);
        EvalA (A, Need);
        O = Get (T, Need);
    }
    if (Op == I_ADC) {
        Op0 (I_CLC, 0, 0);
    } else if (Op == I_SBC) {
        Op0 (I_SEC, 0, 0);
    }
    OpO (Op, &O, M);
    if (Op == I_ADC && Need == 2 && A->Size == 2 && B->Size == 2) {
        int64_t Min, Max, Min2, Max2;
        N8_Range (A, &Min, &Max);
        N8_Range (B, &Min2, &Max2);
        F->I[F->ICount - 1].C0 = Min >= 0 && Min2 >= 0;                 /* (two times 32767 at most) */
    }
    TempUsed = Old;
}

static Node* LongLow (Node* N);
static Node* LongHigh (Node* N);

static int TwoBytes (const Node* N)
/* high << 8 | low */
{
    Node* H = N->A;
    Node* L = N->B;
    Opnd O;
    if (N->Op == N_AND || N->Op == N_SUB) {
        return 0;
    }
    if (H->Op != N_SHL) {
        H = N->B;
        L = N->A;
    }
    if (H->Op != N_SHL || H->B->Op != N_CONST || H->B->V != 8 || !(L->Op == N_EXT && L->Uns && L->A->Size == 1)) {
        return 0;
    }
    H = H->A;
    if (Kind (H, 1) != 1 || Kind (L, 1) != 1 || (N8_HasLoad (H, 1) && N8_HasLoad (L, 1))) {
        return 0;
    }
    O = Get (H, 1);
    OpO (I_LDA, &O, 1);
    Op0 (I_XBA, 0, 0);
    O = Get (L, 1);
    OpO (I_LDA, &O, 1);
    return 1;
}

static void EvalA (Node* N, int Need)
/* The value to A. Need = 1: only the low byte must be right */
{
    int M;
    Node* Asked = N;
    Opnd O;

    if (N->Size == 1) {
        Need = 1;
    }
    M = Need == 1 ? 0 : 2;
    if (Need == 1) {
        N = Narrowed (N);
    }
    if (Holds (&Now.A, N, Need)) {
        return;
    }
    N = Fit (N, Need);
    if (N->Size == 2 && Holds (&Now.A, N, Need)) {
        return;
    }
    if (N->Size == 2 && N->Op != N_CONST) {
        if (Holds (&Now.X, N, 2)) {
            Op0 (I_TXA, 2, WidthOf (&Now.X));
            SetA (N, 2);
            return;
        }
        if (Holds (&Now.Y, N, 2)) {
            Op0 (I_TYA, 2, WidthOf (&Now.Y));
            SetA (N, 2);
            return;
        }
    }
    if (N->Size == 4) {                 /* the low part of a long operation */
        Node* L = LongLow (N);
        if (L) {
            EvalA (L, Need);
        } else {
            int Old = TempUsed;
            Node* T = Temp (4);
            EvalLong (N, T);
            EvalA (RegPart (T, 0), 2);
            TempUsed = Old;
        }
        AddTree (&Now.A, Asked, Need);
        return;
    }

    switch (N->Op) {

        case N_CONST:
            if ((Need == 1 ? N->V & 0xFF : N->V) == 0) {
                Op0 (I_TDC, 0, 0);                      /* (the direct page is 0) */
            } else {
                Imm (I_LDA, N->V, M);
            }
            break;

        case N_ADDR:
            if (IsStackSym (N)) {
                int64_t Off = N->S->Loc + N->V + Pushed;
                O = StaticPlace (LOC_SCRATCH, 0);
                O.Sym = "c_sp";
                OpO (I_LDA, &O, 2);
                if (Off > 0 && Off <= 3) {
                    for (; Off; --Off) {
                        Acc (I_INC, 2);
                    }
                } else if (Off) {
                    Op0 (I_CLC, 0, 0);
                    Imm (I_ADC, Off, 2);
                }
                break;
            }
            O = AddrOpnd (N);
            O.Mode = AM_IMM;
            OpO (I_LDA, &O, 2);
            break;

        case N_VREG:
        case N_LOAD:
            O = Get (N, Need == 1 && !N->Vol ? 1 : N->Size);
            OpO (I_LDA, &O, MOf (N, Need));
            break;

        case N_EXT:
            if (N->Uns) {
                if (N->A->Op == N_CONST) {
                    Imm (I_LDA, N->A->V & 0xFF, 2);
                } else {
                    Node* V = Narrowed (N->A);
                    EvalA (N->A, 1);
                    if (V->Op == N_AND && V->Size == 1 && V->B->Op == N_CONST && Holds (&Now.A, V, 1) && F->I[F->ICount - 1].Op == I_AND &&
                        F->I[F->ICount - 1].Mode == AM_IMM) {
                        F->I[F->ICount - 1].M = 2;      /* the mask clears the high byte as well */
                        F->I[F->ICount - 1].V &= 0xFF;
                    } else {
                        Imm (I_AND, 0xFF, 2);
                    }
                }
            } else {
                EvalA (N->A, 1);
                Call ("n8sext");
            }
            break;

        case N_LO: {                    /* the low word of a long */
            Node* L = LongLow (N->A);
            if (L) {
                EvalA (L, Need);
            } else {
                int Old = TempUsed;
                Node* T = Temp (4);
                EvalLong (N->A, T);
                EvalA (RegPart (T, 0), 2);
                TempUsed = Old;
            }
            AddTree (&Now.A, N, Need);
            return; }

        case N_ADD: case N_SUB: case N_AND: case N_OR: case N_XOR:
            if (Need == 1 || !TwoBytes (N)) {
                Binary (N, Need);
            }
            break;

        case N_NEG:
            EvalA (N->A, Need);
            Imm (I_EOR, 0xFFFF, M);
            Acc (I_INC, M);
            break;

        case N_COM:
            EvalA (N->A, Need);
            Imm (I_EOR, 0xFFFF, M);
            break;

        case N_SHL: case N_SHR: case N_ASR: {
            Node* V = N;
            if (N->Size == 1) {         /* (only the low byte of the operand is right) */
                V = N8_Node (N->Op, 2, N->Op == N_SHL ? N->A : N8_Ext (N->A, 2, N->Op == N_SHR), N->B);
            }
            if (N->B->Op == N_CONST) {
                ShiftA (V, Need);
            } else {
                ShiftVar (V, Need);
            }
            break; }

        case N_ROR: {                   /* (a word or a byte) */
            int K = (int) N->B->V, Bits = 8 * N->Size;
            M = N->Size;
            EvalA (N->A, M);
            if (M == 2 && K >= 4 && K <= 12) {
                Op0 (I_XBA, 0, 0);
                K = K >= 8 ? K - 8 : K + 8;
            }
            if (K > Bits / 2 - 1 || K == 0) {
                for (; K > 0 && K < Bits; ++K) {
                    Acc (I_ASL, M);
                    Imm (I_ADC, 0, M);
                }
            } else {
                for (; K > 0; --K) {
                    int L = N8_NewLabel ();
                    Acc (I_LSR, M);
                    Branch (I_BCC, L);
                    Imm (I_ORA, M == 1 ? 0x80 : 0x8000, M);
                    Label (L);
                }
            }
            break; }

        case N_MUL:
            MulConst (N, Need);
            break;

        case N_DIV: {                   /* by a power of two: a negative number rounds towards zero */
            int L = N8_NewLabel ();
            int K = N8_DivShift (N);
            EvalA (N->A, 2);
            Imm (I_CMP, 0x8000, 2);
            if (K == 1) {
                Imm (I_ADC, 0, 2);
            } else {
                Branch (I_BCC, L);
                Imm (I_ADC, (1 << K) - 2, 2);           /* (the carry is set) */
                Label (L);
            }
            SetA (0, 0);
            ShiftWord (N_ASR, K, 2, 0, -1);
            break; }

        case N_MOD:
            ModBits (N);
            break;

        default:
            if (IS_CMP (N->Op)) {
                Bool (N);
                break;
            }
            Internal ("n816: '%s': operation %d in an expression", F->Name, N->Op);
    }
    SetA (N, Need);
    if (Asked != N && Need == 2) {
        AddTree (&Now.A, Asked, 2);
    }
    if (N->Op >= N_ADD && F->ICount > 1 && F->I[F->ICount - 1].Op == I_LDA && F->I[F->ICount - 2].Op == I_XBA) {
        Flags = 0;
    }
    if (F->ICount && (F->I[F->ICount - 1].Op == I_LABEL || F->I[F->ICount - 1].Op == I_XBA ||      /* (XBA: the flags of the low byte) */
                      (F->I[F->ICount - 1].Op == I_JSR && strcmp (F->I[F->ICount - 1].Sym, "n8sext") != 0))) {
        Flags = 0;
    }
}

static void CutA (void)
/* The high byte of A was made 0: of the words that A held only the low byte is left */
{
    int I;
    for (I = 0; I < Now.A.N; ++I) {
        if (Now.A.W[I] == 2 && !IsByteValue (Now.A.T[I])) {
            Now.A.W[I] = 1;
        }
    }
    if (WidthOf (&Now.A)) {
        Now.A.Var = 0;
    }
}

static void EvalByte (Node* N)
/* A value from 0 to 255 to A, so that instructions of both sizes see it. N and Z are from it if Flags is not 0 */
{
    Node* P;
    if (Holds (&Now.A, N, 2)) {
        return;
    }
    P = Fit (N, 2);
    if (N->Size == 2 && (P->Op == N_VREG || P->Op == N_LOAD) && P->Size == 2 && Kind (P, 2) && !Holds (&Now.X, P, 2) && !Holds (&Now.Y, P, 2)) {
        Opnd O = Get (P, 2);
        OpO (I_LDA, &O, 0);
        SetA (N, 1);
        return;
    }
    if (N->Op == N_AND && N->B->Op == N_CONST && N->B->V <= 0xFF && !Holds (&Now.A, N, 1)) {
        EvalA (N->A, 1);
        Imm (I_AND, N->B->V, 0);
        SetA (N, 1);
        return;
    }
    EvalA (N, 1);
    Op0 (I_ZX, 0, 0);
    CutA ();
}

static void TestA (Node* N, int Need)
/* The value to A, and N and Z from it. Need = 1: Z of the low byte */
{
    if (Need == 1 && (N->Size == 1 || IsByteValue (N))) {
        EvalByte (N);
        if (Flags == 0) {
            Imm (I_CMP, 0, 0);
        }
        return;
    }
    EvalA (N, Need);
    if (Need == 1) {
        if (Flags == 0) {
            Op0 (I_ZX, 0, 0);
            CutA ();
            Imm (I_CMP, 0, 0);
        } else {
            Node* V = Narrowed (N);
            const Ins* L = &F->I[F->ICount - 1];
            if (L->Op == I_AND && L->Mode == AM_IMM && L->Sym == 0 && L->V <= 0xFF && V->Op == N_AND) {
                return;                 /* (right in both sizes) */
            }
            if (L->M == 2) {
                Imm (I_AND, 0xFF, 2);
            } else {
                Op0 (I_ZX, 0, 0);
            }
            CutA ();
        }
    } else if (Flags != 2) {
        Imm (I_CMP, 0, 2);
        Flags = 2;
    }
}

/*****************************************************************************/
/*                                   longs                                   */
/*****************************************************************************/

static Node* LongLow (Node* N)
/* The low word of a long value as a tree of its own, 0 if it cannot be had alone */
{
    Node* A;
    Node* B;
    switch (N->Op) {
        case N_CONST:   return N8_Const (N->V, 2);
        case N_VREG:    return RegPart (N, 0);
        case N_LOAD:    return N->Vol ? 0 : N8_Node (N_LOAD, 2, N->A, 0);
        case N_EXT:     return N->A->Size == 1 ? N8_Ext (N->A, 2, N->Uns) : N->A;
        case N_AND: case N_OR: case N_XOR: case N_ADD: case N_SUB:
            A = LongLow (N->A);
            B = LongLow (N->B);
            return A && B ? N8_Simplify (N8_Node (N->Op, 2, A, B)) : 0;
        case N_COM: case N_NEG:
            A = LongLow (N->A);
            return A ? N8_Node (N->Op, 2, A, 0) : 0;
        case N_SHL:
            if (N->B->Op != N_CONST) {
                return 0;
            }
            if (N->B->V >= 16) {
                return N8_Const (0, 2);
            }
            A = LongLow (N->A);
            return A ? N8_Simplify (N8_Node (N_SHL, 2, A, N->B)) : 0;
        case N_SHR: case N_ASR:
            if (N->B->Op != N_CONST) {
                return 0;
            }
            if (N->B->V >= 16) {
                A = LongHigh (N->A);
                return A ? N8_Simplify (N8_Node (N->Op, 2, A, N8_Const (N->B->V - 16, 2))) : 0;
            }
            if (N->B->V == 8) {         /* the two bytes in the middle */
                if (N->A->Op == N_VREG) {
                    return RegPart (N->A, 1);
                }
                if (N->A->Op == N_LOAD && !N->A->Vol) {
                    return N8_Node (N_LOAD, 2, N8_Simplify (N8_Node (N_ADD, 2, N->A->A, N8_Const (1, 2))), 0);
                }
            }
            return 0;
        default:
            return 0;
    }
}

static Node* LongHigh (Node* N)
{
    Node* A;
    Node* B;
    switch (N->Op) {
        case N_CONST:   return N8_Const (N->V >> 16, 2);
        case N_VREG:    return RegPart (N, 2);
        case N_LOAD:    return N->Vol ? 0 : N8_Node (N_LOAD, 2, N8_Simplify (N8_Node (N_ADD, 2, N->A, N8_Const (2, 2))), 0);
        case N_EXT:
            if (N->Uns) {
                return N8_Const (0, 2);
            }
            A = N->A->Size == 1 ? N8_Ext (N->A, 2, 0) : N->A;
            return N8_Simplify (N8_Node (N_ASR, 2, A, N8_Const (15, 2)));
        case N_AND: case N_OR: case N_XOR:
            A = LongHigh (N->A);
            B = LongHigh (N->B);
            return A && B ? N8_Simplify (N8_Node (N->Op, 2, A, B)) : 0;
        case N_COM:
            A = LongHigh (N->A);
            return A ? N8_Node (N_COM, 2, A, 0) : 0;
        case N_SHL:
            if (N->B->Op == N_CONST && N->B->V >= 16) {
                A = LongLow (N->A);
                return A ? N8_Simplify (N8_Node (N_SHL, 2, A, N8_Const (N->B->V - 16, 2))) : 0;
            }
            return 0;
        case N_SHR: case N_ASR:
            if (N->B->Op != N_CONST) {
                return 0;
            }
            A = LongHigh (N->A);
            if (A == 0) {
                return 0;
            }
            if (N->B->V >= 16) {
                return N->Op == N_SHR ? N8_Const (0, 2) : N8_Simplify (N8_Node (N_ASR, 2, A, N8_Const (15, 2)));
            }
            return N8_Simplify (N8_Node (N->Op, 2, A, N->B));
        default:
            return 0;
    }
}

static void StorePart (Node* To, int Off)
/* A to one half of the target: a long register, or memory (LOAD) whose address is simple */
{
    if (To->Op == N_VREG) {
        Node* P = RegPart (To, Off);
        StoreReg (To->R, (int) P->V);
        KillReg (To->R);
        AddTree (&Now.A, P, 2);
    } else {
        Node* A = N8_Simplify (N8_Node (N_ADD, 2, To->A, N8_Const (Off, 2)));
        Opnd O = Addr (A, 0);
        O.Vol = To->Vol;
        OpO (I_STA, &O, 2);
        KillMem (A, 2);
        if (!To->Vol) {
            AddTree (&Now.A, N8_Node (N_LOAD, 2, A, 0), 2);
        }
    }
}

static int PartReads (const Node* N, const Node* To, int Off)
/* Does the tree read that half of the target? */
{
    if (N == 0) {
        return 0;
    }
    if (To->Op == N_VREG) {
        if (N->Op == N_VREG && N->R == To->R) {
            return N->V < Off + 2 && Off < N->V + N->Size;
        }
        if (N->Op == N_VREG && !F->V[N->R].OnStack == !F->V[To->R].OnStack &&
            F->V[N->R].Loc >= 0 && F->V[To->R].Loc >= 0) {
            /* (the operand of a routine may take the place of a variable that ends there) */
            int64_t A = F->V[N->R].Loc + N->V;
            int64_t B = F->V[To->R].Loc + To->V + Off;
            return A < B + 2 && B < A + N->Size;
        }
        return PartReads (N->A, To, Off) || PartReads (N->B, To, Off);
    }
    return N8_Reads (N, N8_Simplify (N8_Node (N_ADD, 2, To->A, N8_Const (Off, 2))), 2);
}

static void Parts (Node* Lo, Node* Hi, Node* To)
/* Both halves, in an order in which the first does not destroy what the second needs */
{
    if (!PartReads (Hi, To, 0)) {
        EvalA (Lo, 2);
        StorePart (To, 0);
        EvalA (Hi, 2);
        StorePart (To, 2);
    } else if (!PartReads (Lo, To, 2)) {
        EvalA (Hi, 2);
        StorePart (To, 2);
        EvalA (Lo, 2);
        StorePart (To, 0);
    } else {
        int Old = TempUsed;
        Node* T = ToTemp (Lo, 2);
        EvalA (Hi, 2);
        StorePart (To, 2);
        EvalA (T, 2);
        StorePart (To, 0);
        TempUsed = Old;
    }
}

static Node* LongOperand (Node* N)
/* The value as something whose halves are operands: itself or a temporary place */
{
    Node* Lo = LongLow (N);
    Node* Hi = LongHigh (N);
    if (N->Op != N_ADD && N->Op != N_SUB && Lo && Hi && Kind (Lo, 2) && Kind (Hi, 2)) {
        return N;
    }
    {
        Node* T = Temp (4);
        EvalLong (N, T);
        return T;
    }
}

static void LoadBoth (Node* A, Node* B, int Commutes)
/* A and B to A and X */
{
    if (Commutes && (Holds (&Now.A, B, 2) || (XLoadable (A) && !XLoadable (B)))) {
        Node* T = A;
        A = B;
        B = T;
    }
    if (XLoadable (B)) {
        EvalA (A, 2);
        LoadIndex (B, 0);
    } else if (XLoadable (A) || Kind (A, 2) == 1) {
        LoadIndex (B, 0);
        XBusy = 1;
        EvalA (A, 2);
        XBusy = 0;
    } else {
        Node* T = ToTemp (B, 2);
        EvalA (A, 2);
        LoadIndex (T, 0);
    }
}

static int Current;                     /* the statement in work */
static int Finished;                    /* this one is done already */

static Node* OtherResult (const Node* N)
/* Is the next statement the remainder of this division (see n816div.c)? Then its register, else 0. Not for signed long numbers: there
** is no routine for both
*/
{
    const Stmt* S = F->St[Current];
    const Node* M;
    if (S->Op != S_ASSIGN || S->A != N || Current + 1 == F->StCount || (N->Op != N_UDIV && (N->Op != N_DIV || N->Size != 2))) {
        return 0;
    }
    S = F->St[Current + 1];
    M = S->A;
    if (S->Op != S_ASSIGN || M->Op != (N->Op == N_UDIV ? N_UMOD : N_MOD) || M->Size != N->Size || !N8_SameTree (N->A, M->A) ||
        !N8_SameTree (N->B, M->B) || F->V[S->R].Loc < 0) {
        return 0;
    }
    return N8_Reg (F, S->R);
}

static void LoadScratch (int Off)
/* What a routine left there to A */
{
    Opnd O = StaticPlace (LOC_SCRATCH + Off, 0);
    OpO (I_LDA, &O, 2);
    Lose (&Now.A);
    Flags = 0;
}

static void LongRoutine (Node* N, Node* To)
/* ptr1, ptr2 = ptr1, ptr2 OP ptr3, ptr4 */
{
    static const char* Name;
    Node* Rest;
    int Old = TempUsed;
    int R1, R2;
    if (N->Op == N_MUL) {               /* of two numbers of 16 bits? */
        int64_t AMin, AMax, BMin, BMax;
        N8_Range (N->A, &AMin, &AMax);
        N8_Range (N->B, &BMin, &BMax);
        Name = AMin >= -32768 && AMax <= 32767 && BMin >= -32768 && BMax <= 32767 ? "n8smull" :
               AMin >= 0 && AMax <= 65535 && BMin >= 0 && BMax <= 65535 ? "n8umull" : 0;
        if (Name) {
            LoadBoth (N8_Simplify (N8_Lo (N->A, 2)), N8_Simplify (N8_Lo (N->B, 2)), 1);
            Call (Name);
            TempUsed = Old;
            ForgetAll ();
            StorePart (To, 0);
            Op0 (I_TXA, 2, 2);
            Lose (&Now.A);
            StorePart (To, 2);
            return;
        }
    }
    R1 = N8_NewReg (F, 4);
    R2 = N8_NewReg (F, 4);
    F->V[R1].Loc = LOC_SCRATCH + 6;
    F->V[R2].Loc = LOC_SCRATCH + SCRATCH_VARS;
    CHECK (TempUsed == 0);
    Rest = OtherResult (N);
    switch (N->Op) {
        case N_MUL:  Name = "n8lmul"; break;
        case N_DIV:  Name = "n8ldiv"; break;
        case N_UDIV: Name = Rest ? "n8ldivide" : "n8ludiv"; break;
        case N_MOD:  Name = "n8lmod"; break;
        case N_UMOD: Name = "n8lumod"; break;
        case N_SHL:  Name = "n8lshl"; break;
        case N_SHR:  Name = "n8lshr"; break;
        default:     Name = "n8lasr"; break;
    }
    if (N->B->Size == 4) {
        TempUsed = 3;
        EvalLong (N->B, N8_Reg (F, R2));
        TempUsed = 3;
        EvalLong (N->A, N8_Reg (F, R1));
    } else {                            /* a shift: the count in Y */
        Node* C = ToTemp (N->B, 2);
        EvalLong (N->A, N8_Reg (F, R1));
        LoadIndex (C, 1);
    }
    Call (Name);
    F->V[R1].Loc = F->V[R2].Loc = -1;
    TempUsed = Old;
    ForgetAll ();
    if (Rest) {
        /* the quotient is in ptr1, ptr2, and its variable is not in the scratch bytes, since it lives across the next statement.
        ** The remainder is in regsave, that may be its place
        */
        LoadScratch (6);
        StorePart (To, 0);
        LoadScratch (8);
        StorePart (To, 2);
        if (F->V[Rest->R].OnStack || F->V[Rest->R].Loc != LOC_SCRATCH + 2) {
            LoadScratch (2);
            StorePart (Rest, 0);
            LoadScratch (4);
            StorePart (Rest, 2);
        }
        Finished = Current + 1;
        return;
    }
    /* the result: A and X */
    StorePart (To, 0);
    Op0 (I_TXA, 2, 2);
    Lose (&Now.A);
    StorePart (To, 2);
}

/* ---- shifts of longs by constants: whole bytes are moved, the rest goes bit by bit ---- */

static Opnd PartOf (const Node* N, int Off)
/* Two bytes of a long in memory with a fixed address */
{
    Opnd O;
    if (N->Op == N_VREG) {
        return StaticPlace (F->V[N->R].Loc, (int) N->V + Off);
    }
    O = AddrOpnd (N->A);
    O.V += Off;
    return O;
}

static int IsFixed (const Node* N)
{
    return N->Op == N_VREG ? !IsStackReg (N) : N->Op == N_LOAD && !N->Vol && IsStaticAddr (N->A);
}

static void Mem (iop_t Op, const Node* N, int Off, int M)
{
    Opnd O = PartOf (N, Off);
    OpO (Op, &O, M);
}

static void Bits (nop_t Op, const Node* T, int K)
/* K single steps in memory */
{
    for (; K > 0; --K) {
        if (Op == N_SHL) {
            Mem (I_ASL, T, 0, 2);
            Mem (I_ROL, T, 2, 2);
        } else {
            if (Op == N_ASR) {
                Mem (I_LDA, T, 2, 2);
                Acc (I_ASL, 2);
                Mem (I_ROR, T, 2, 2);
            } else {
                Mem (I_LSR, T, 2, 2);
            }
            Mem (I_ROR, T, 0, 2);
        }
    }
}

static void BitsFrom (int Left, const Node* T, int K)
/* .. where the bits that come in are at the end of A */
{
    for (; K > 0; --K) {
        Acc (Left ? I_ASL : I_LSR, 2);
        Mem (Left ? I_ROL : I_ROR, T, Left ? 0 : 2, 2);
        Mem (Left ? I_ROL : I_ROR, T, Left ? 2 : 0, 2);
    }
}

static void SignOfHigh (const Node* S)
/* A = 0 or -1 */
{
    Mem (I_LDA, S, 2, 2);
    Acc (I_ASL, 2);
    Op0 (I_TDC, 0, 0);
    Imm (I_SBC, 0, 2);
    Imm (I_EOR, 0xFFFF, 2);
}

static void ShiftLong (Node* N, Node* To)
{
    int K = (int) N->B->V;
    nop_t Op = N->Op;
    Node* T = To;
    Node* S;                            /* where the value comes from */
    int Same;                           /* .. it is where the result goes: X and Y are used */
    if (Op != N_ROR && K >= 16) {
        Node* A = LongOperand (N->A);
        EvalLong (N8_Node (Op, 4, A, N->B), To);
        return;
    }
    if (To->Op != N_VREG || IsStackReg (To)) {
        T = Temp (4);
    }
    S = N->A;
    if (!IsFixed (S) || (Op == N_ROR ? K < 5 || K > 28 : K < 6)) {
        EvalLong (S, T);
        S = T;
    }
    Same = S->Op == N_VREG && (S->R == T->R || llabs ((int64_t) F->V[S->R].Loc + S->V - F->V[T->R].Loc) < 4);
    if (Same && ((S->R != T->R && F->V[S->R].Loc + S->V != F->V[T->R].Loc) || XBusy || YBusy || Reserved (&Now.X) || Reserved (&Now.Y))) {
        Node* C = Temp (4);
        EvalLong (S, C);
        S = C;
        Same = 0;
    }
    Flags = 0;
    if (Op == N_ROR) {
        int Way = K & 7, Bytes = K >> 3;                                /* the bits that are left: to the right .. */
        if (Way > 4) {
            Way -= 8;                                                   /* .. or to the left */
            Bytes = (Bytes + 1) & 3;
        }
        if (Bytes == 2) {
            Mem (I_LDA, S, 2, 2);
            if (Same) {
                Op0 (I_TAX, 2, 2);
                Mem (I_LDA, S, 0, 2);
                Mem (I_STA, T, 2, 2);
                Mem (I_STX, T, 0, 0);
            } else {
                Mem (I_STA, T, 0, 2);
                Mem (I_LDA, S, 0, 2);
                Mem (I_STA, T, 2, 2);
            }
        } else if (Bytes) {
            /* the two bytes in the middle stay together, the other two change their places */
            if (Same) {
                Mem (I_LDX, S, 1, 0);
            } else {
                Mem (I_LDA, S, 1, 2);
                Mem (I_STA, T, Bytes == 1 ? 0 : 2, 2);
            }
            Mem (I_LDA, S, Bytes == 1 ? 0 : 3, 1);
            Op0 (I_XBA, 1, 0);
            Mem (I_LDA, S, Bytes == 1 ? 3 : 0, 1);
            if (Bytes == 3) {
                Op0 (I_XBA, 1, 0);                                      /* x << 8: the byte on top goes to the bottom */
            }
            Mem (I_STA, T, Bytes == 1 ? 2 : 0, 2);
            if (Same) {
                Mem (I_STX, T, Bytes == 1 ? 0 : 2, 0);
            }
        }
        if (Way) {
            Mem (I_LDA, T, Way > 0 ? 0 : 2, 2);
            BitsFrom (Way < 0, T, Way < 0 ? -Way : Way);
        }
        if (Same) {
            Lose (&Now.X);
        }
    } else if (K < 6) {
        Bits (Op, T, K);
    } else {
        int Left = Op == N_SHL;                                         /* the word that the bits leave: 2 or 0 */
        if (K >= 13) {
            /* by 16, and back */
            Mem (I_LDA, S, Left ? 0 : 2, 2);
            if (Same) {
                Op0 (I_TAX, 2, 2);
            } else {
                Mem (I_STA, T, Left ? 2 : 0, 2);
            }
            if (Op == N_ASR) {
                SignOfHigh (S);
            } else {
                Op0 (I_TDC, 0, 0);
            }
            if (Same) {
                Op0 (I_TAY, 2, 2);
                Mem (I_LDA, S, Left ? 2 : 0, 2);
                Mem (I_STX, T, Left ? 2 : 0, 0);
                Mem (I_STY, T, Left ? 0 : 2, 0);
                Lose (&Now.X);
                Lose (&Now.Y);
            } else {
                Mem (I_STA, T, Left ? 0 : 2, 2);
                Mem (I_LDA, S, Left ? 2 : 0, 2);
            }
            BitsFrom (!Left, T, 16 - K);
        } else {
            if (K < 8 && Same) {
                Mem (I_LDA, S, Left ? 2 : 0, 2);                        /* the bits that come back */
                Op0 (I_TAY, 2, 2);
                Lose (&Now.Y);
            }
            Mem (I_LDA, S, 1, 2);
            Mem (I_STA, T, Left ? 2 : 0, 2);
            Mem (I_LDA, S, Left ? 0 : 2, 2);
            Op0 (I_XBA, 0, 0);
            Imm (I_AND, Left ? 0xFF00 : 0xFF, 2);
            if (Op == N_ASR) {
                Imm (I_EOR, 0x80, 2);
                Op0 (I_SEC, 0, 0);
                Imm (I_SBC, 0x80, 2);
            }
            Mem (I_STA, T, Left ? 0 : 2, 2);
            if (K < 8) {
                if (Same) {
                    Op0 (I_TYA, 2, 2);
                } else {
                    Mem (I_LDA, S, Left ? 2 : 0, 2);
                }
                Op0 (I_XBA, 0, 0);                                      /* (the byte that went out, at the end where the bits leave) */
                BitsFrom (!Left, T, 8 - K);
            } else {
                Bits (Op, T, K - 8);
            }
        }
    }
    KillReg (T->R);
    SetA (0, 0);
    if (T != To) {
        EvalLong (T, To);
    }
}

static void EvalLong (Node* N, Node* To)
/* A long value to a long register, or to memory (LOAD) whose halves are operands without A */
{
    Node* Lo;
    Node* Hi;
    int Old = TempUsed;
    Opnd O;

    if (N8_SameTree (N, To)) {
        return;
    }
    if (N8_IsRoutine (F, N)) {
        LongRoutine (N, To);
        return;
    }
    if (N->Op == N_LOAD && N->Vol) {
        O = Addr (N->A, 0);
        O.Vol = 1;
        OpO (I_LDA, &O, 2);
        Lose (&Now.A);
        StorePart (To, 0);
        O = Addr (N8_Simplify (N8_Node (N_ADD, 2, N->A, N8_Const (2, 2))), 0);
        O.Vol = 1;
        OpO (I_LDA, &O, 2);
        Lose (&Now.A);
        StorePart (To, 2);
        return;
    }
    if (N->Op != N_ADD && N->Op != N_SUB) {
        Lo = LongLow (N);
        Hi = LongHigh (N);
        if (Lo && Hi) {
            Parts (Lo, Hi, To);
            TempUsed = Old;
            return;
        }
    }
    switch (N->Op) {

        case N_ADD:
        case N_SUB: {
            Node* A = N->A;
            Node* B = N->B;
            Node* T = To;
            iop_t Op = N->Op == N_ADD ? I_ADC : I_SBC;
            A = LongOperand (A);
            B = LongOperand (B);
            /* (the low word of the target is stored before the high words are read) */
            if (PartReads (LongHigh (A), To, 0) || PartReads (LongHigh (B), To, 0)) {
                T = Temp (4);
            }
            EvalA (LongLow (A), 2);
            O = Get (LongLow (B), 2);
            Op0 (Op == I_ADC ? I_CLC : I_SEC, 0, 0);
            OpO (Op, &O, 2);
            SetA (0, 0);
            StorePart (T, 0);
            if (N8_SameTree (A, T) && LongHigh (B)->Op == N_CONST && LongHigh (B)->V == 0 && T->Op == N_VREG && !IsStackReg (T)) {
                int L = N8_NewLabel ();
                Reg X = Now.X, Y = Now.Y;
                O = Get (RegPart (T, 2), 2);
                Branch (Op == I_ADC ? I_BCC : I_BCS, L);
                if (Op == I_ADC) {
                    OpO (I_INC, &O, 2);
                } else {
                    OpO (I_DEC, &O, 2);
                }
                Label (L);
                ForgetAll ();
                Now.X = X;
                Now.Y = Y;
                break;
            }
            EvalA (LongHigh (A), 2);                    /* (these instructions do not change the carry) */
            O = Get (LongHigh (B), 2);
            OpO (Op, &O, 2);
            SetA (0, 0);
            StorePart (T, 2);
            if (T != To) {
                EvalLong (T, To);
            }
            break; }

        case N_NEG: {
            Node* A = LongOperand (N->A);
            Node* T = PartReads (LongHigh (A), To, 0) ? Temp (4) : To;
            O = Get (LongLow (A), 2);
            Op0 (I_SEC, 0, 0);
            Op0 (I_TDC, 0, 0);
            OpO (I_SBC, &O, 2);
            SetA (0, 0);
            StorePart (T, 0);
            O = Get (LongHigh (A), 2);
            Op0 (I_TDC, 0, 0);
            OpO (I_SBC, &O, 2);
            SetA (0, 0);
            StorePart (T, 2);
            if (T != To) {
                EvalLong (T, To);
            }
            break; }

        case N_AND: case N_OR: case N_XOR: {
            Node* A = LongOperand (N->A);
            Node* B = LongOperand (N->B);
            Parts (N8_Simplify (N8_Node (N->Op, 2, LongLow (A), LongLow (B))),
                   N8_Simplify (N8_Node (N->Op, 2, LongHigh (A), LongHigh (B))), To);
            break; }

        case N_COM: {
            Node* A = LongOperand (N->A);
            Parts (N8_Node (N_COM, 2, LongLow (A), 0), N8_Node (N_COM, 2, LongHigh (A), 0), To);
            break; }

        case N_EXT: {
            /* (the sign of a value) */
            Node* T = ToTemp (N->A->Size == 1 ? N8_Ext (N->A, 2, N->Uns) : N->A, 2);
            Parts (T, N->Uns ? N8_Const (0, 2) : N8_Node (N_ASR, 2, T, N8_Const (15, 2)), To);
            break; }

        case N_DIV: {                   /* by a power of two: a negative number rounds towards zero */
            int K = N8_DivShift (N);
            int L = N8_NewLabel ();
            Node* T = To->Op != N_VREG || IsStackReg (To) ? Temp (4) : To;
            Reg X, Y;
            EvalLong (N->A, T);
            EvalA (RegPart (T, 2), 2);
            Imm (I_CMP, 0x8000, 2);
            Branch (I_BCC, L);
            EvalA (RegPart (T, 0), 2);
            Imm (I_ADC, (INT64_C (1) << K) - 2, 2);              /* (the carry is set) */
            SetA (0, 0);
            StorePart (T, 0);
            Branch (I_BCC, L);
            O = Get (RegPart (T, 2), 2);
            OpO (I_INC, &O, 2);
            Label (L);
            X = Now.X;
            Y = Now.Y;
            ForgetAll ();
            Now.X = X;
            Now.Y = Y;
            KillReg (T->R);
            EvalLong (N8_Node (N_ASR, 4, T, N8_Const (K, 2)), To);
            break; }

        case N_SHL: case N_SHR: case N_ASR: case N_ROR:
            ShiftLong (N, To);
            break;

        default:
            Internal ("n816: '%s': long operation %d", F->Name, N->Op);
    }
    TempUsed = Old;
}

/*****************************************************************************/
/*                                 conditions                                */
/*****************************************************************************/

static nop_t SwappedCmp (nop_t Op)
{
    switch (Op) {
        case N_LT:  return N_GT;
        case N_GT:  return N_LT;
        case N_LE:  return N_GE;
        case N_GE:  return N_LE;
        case N_ULT: return N_UGT;
        case N_UGT: return N_ULT;
        case N_ULE: return N_UGE;
        case N_UGE: return N_ULE;
        default:    return Op;
    }
}

static void UnsignedBranch (nop_t Op, int L)
/* After a comparison of A with the operand */
{
    int Skip;
    switch (Op) {
        case N_EQ:  Branch (I_BEQ, L); break;
        case N_NE:  Branch (I_BNE, L); break;
        case N_ULT: Branch (I_BCC, L); break;
        case N_UGE: Branch (I_BCS, L); break;
        case N_ULE: Branch (I_BCC, L); Branch (I_BEQ, L); break;
        case N_UGT:
            Skip = N8_NewLabel ();
            Branch (I_BEQ, Skip);
            Branch (I_BCS, L);
            Label (Skip);
            break;
        default:
            Internal ("n816: '%s': comparison %d", F->Name, Op);
    }
}

static int Byte (const Node* N)
/* An unsigned byte of memory, extended or not */
{
    return N->Size == 1 || (N->Op == N_EXT && N->Uns && N->A->Size == 1);
}

static Opnd Both (Node* A, Node* B, int Need)
/* A to A, and B as the operand */
{
    Opnd O;
    const Node* P = Fit (B, Need);
    if (Kind (B, Need)) {
        EvalA (A, Need);
        O = Get (B, Need);
    } else if (P->Op == N_LOAD && P->Size >= Need && !P->Vol && FreeIndex ()) {
        O = Addr (P->A, 2);
        Busy (&O, 1);
        EvalA (A, Need);
        Busy (&O, 0);
    } else {
        Node* T = ToTemp (B, Need);
        EvalA (A, Need);
        O = Get (T, Need);
    }
    return O;
}

static void AnySize (const Reg* R, const Node* B)
/* The comparison just written, of X or Y with a variable: both are from 0 to 255? */
{
    if (WidthOf (R) == 0 && B->Op == N_VREG && IsByteValue (B)) {
        F->I[F->ICount - 1].X = 0;
    }
}

static int ForIndex (Node* N)
/* Can CPX and CPY read it? */
{
    return Kind (N, 2) == 1 && N->Op != N_ADD && XLoadable (N);
}

static void CondCompare (nop_t Op, Node* A, Node* B, int L)
{
    int Old = TempUsed;
    Opnd O;
    int64_t AMin, AMax, BMin, BMax;

    if (A->Size == 4) {
        if (B->Op == N_CONST && B->V == 0) {
            if (Op == N_EQ || Op == N_NE) {
                A = LongOperand (A);
                EvalA (LongLow (A), 2);
                O = Get (LongHigh (A), 2);
                OpO (I_ORA, &O, 2);
                SetA (0, 0);
                Branch (Op == N_EQ ? I_BEQ : I_BNE, L);
                TempUsed = Old;
                return;
            }
            if (Op == N_LT || Op == N_GE) {
                Node* H = LongHigh (A);
                if (H == 0) {
                    A = LongOperand (A);
                    H = LongHigh (A);
                }
                TestA (H, 2);
                Branch (Op == N_LT ? I_BMI : I_BPL, L);
                TempUsed = Old;
                return;
            }
        }
        if (Op == N_GT || Op == N_LE || Op == N_UGT || Op == N_ULE) {
            Node* T = A;
            A = B;
            B = T;
            Op = SwappedCmp (Op);
        }
        A = LongOperand (A);
        B = LongOperand (B);
        EvalA (LongLow (A), 2);
        O = Get (LongLow (B), 2);
        OpO (I_CMP, &O, 2);
        if (Op == N_EQ || Op == N_NE) {
            int Skip = N8_NewLabel ();
            Reg X, Y;
            Branch (I_BNE, Op == N_NE ? L : Skip);
            X = Now.X;                  /* (the way over the label: what is known here, less what the rest loads) */
            Y = Now.Y;
            EvalA (LongHigh (A), 2);
            O = Get (LongHigh (B), 2);
            OpO (I_CMP, &O, 2);
            Branch (Op == N_NE ? I_BNE : I_BEQ, L);
            if (Op == N_EQ) {
                Label (Skip);
            }
            Lose (&Now.A);
            Flags = 0;
            Meet (&Now.X, &X);
            Meet (&Now.Y, &Y);
        } else {
            EvalA (LongHigh (A), 2);
            O = Get (LongHigh (B), 2);
            OpO (I_SBC, &O, 2);
            SetA (0, 0);
            if (Op == N_ULT || Op == N_UGE) {
                Branch (Op == N_ULT ? I_BCC : I_BCS, L);
            } else {
                int Skip = N8_NewLabel ();
                Branch (I_BVC, Skip);
                Imm (I_EOR, 0x8000, 2);
                Label (Skip);
                Branch (Op == N_LT ? I_BMI : I_BPL, L);
            }
        }
        TempUsed = Old;
        return;
    }

    if (B->Op == N_CONST && B->V == 0) {
        if (Op == N_EQ || Op == N_NE) {
            if (A->Op == N_VREG && A->V == 0 && A->Size == 2 && FlagsVar == A->R + 1 && FlagsAt == F->ICount) {
                Branch (Op == N_EQ ? I_BEQ : I_BNE, L);                 /* (from the INX, DEC just before) */
                return;
            }
            if (A->Size == 2 && !Holds (&Now.A, A, 2) && (!Byte (A) || IsRegVar (A))) {
                /* a value that is in X or Y, or that LDX can load */
                if (Holds (&Now.X, A, 2)) {
                    ImmIndex (I_CPX, 0, &Now.X);
                    Flags = 0;
                    Branch (Op == N_EQ ? I_BEQ : I_BNE, L);
                    return;
                }
                if (Holds (&Now.Y, A, 2)) {
                    ImmIndex (I_CPY, 0, &Now.Y);
                    Flags = 0;
                    Branch (Op == N_EQ ? I_BEQ : I_BNE, L);
                    return;
                }
            }
            if (Reserved (&Now.A) && A->Op == N_AND && A->Size == 2 && A->B->Op == N_CONST && Holds (&Now.A, A->A, 2)) {
                Ins* K = Emit0 (I_BIT, AM_IMM, A->B->V & 0xFF00 ? 2 : 0, 0);                    /* (the value stays) */
                K->V = A->B->V;
                Flags = 0;
                Branch (Op == N_EQ ? I_BEQ : I_BNE, L);
                return;
            }
            TestA (A, Byte (A) || IsByteValue (A) ? 1 : 2);
            Branch (Op == N_EQ ? I_BEQ : I_BNE, L);
            return;
        }
        if (Op == N_LT || Op == N_GE) {
            if (A->Size == 1) {
                EvalA (A, 1);
                Emit0 (I_BIT, AM_IMM, 0, 0)->V = 0x80;                  /* (the sign bit of the byte) */
                Flags = 0;
                Branch (Op == N_LT ? I_BNE : I_BEQ, L);
            } else {
                TestA (A, 2);
                Branch (Op == N_LT ? I_BMI : I_BPL, L);
            }
            return;
        }
    }

    /* bytes, not signed */
    if (Op == N_EQ || Op == N_NE || Op >= N_ULT) {
        if (B->Op == N_CONST && B->V <= 0xFF && (Byte (A) || IsByteValue (A))) {
            if ((Now.A.N == 0 || IsRegVar (A)) && WidthOf (&Now.X) == 0 && Holds (&Now.X, A, 2)) {
                ImmIndex (I_CPX, B->V, &Now.X);
                UnsignedBranch (Op, L);
                Flags = 0;
                return;
            }
            if (IsRegVar (A) && WidthOf (&Now.Y) == 0 && Holds (&Now.Y, A, 2)) {
                ImmIndex (I_CPY, B->V, &Now.Y);
                UnsignedBranch (Op, L);
                Flags = 0;
                return;
            }
            EvalByte (A);
            Imm (I_CMP, B->V, 0);
            UnsignedBranch (Op, L);
            Flags = 0;
            return;
        }
        if ((Byte (A) && Byte (B)) || (Byte (A) && IsByteValue (B)) || (Byte (B) && IsByteValue (A))) {
            A = N8_Simplify (N8_Lo (A, 1));
            B = N8_Simplify (N8_Lo (B, 1));
            if (!Kind (B, 1) && Kind (A, 1)) {
                Node* T = A;
                A = B;
                B = T;
                Op = SwappedCmp (Op);
            }
            O = Both (A, B, 1);
            OpO (I_CMP, &O, 1);
            Flags = 0;
            UnsignedBranch (Op, L);
            TempUsed = Old;
            return;
        }
    }
    if (A->Size == 1) {
        A = N8_Ext (A, 2, Op >= N_ULT);
        B = N8_Simplify (N8_Ext (B, 2, Op >= N_ULT));
    }

    /* words; X and Y can be compared as well */
    if ((Op == N_EQ || Op == N_NE || Op == N_ULT || Op == N_UGE) && !Holds (&Now.A, A, 2) && ForIndex (B)) {
        if (Holds (&Now.X, A, 2)) {
            O = Get (B, 2);
            OpO (I_CPX, &O, 0);
            AnySize (&Now.X, B);
            UnsignedBranch (Op, L);
            Flags = 0;
            return;
        }
        if (Holds (&Now.Y, A, 2)) {
            O = Get (B, 2);
            OpO (I_CPY, &O, 0);
            AnySize (&Now.Y, B);
            UnsignedBranch (Op, L);
            Flags = 0;
            return;
        }
    }
    if (Op == N_EQ || Op == N_NE || Op >= N_ULT) {
        if (B->Op != N_CONST && (Holds (&Now.A, B, 2) || !Kind (B, 2)) && Kind (A, 2)) {
            Node* T = A;
            A = B;
            B = T;
            Op = SwappedCmp (Op);
        }
        O = Both (A, B, 2);
        OpO (I_CMP, &O, 2);
        Flags = 0;
        UnsignedBranch (Op, L);
        TempUsed = Old;
        return;
    }

    /* signed */
    N8_Range (A, &AMin, &AMax);
    N8_Range (B, &BMin, &BMax);
    if (AMax - BMin <= 32767 && AMin - BMax >= (Op == N_GT || Op == N_LE ? -32767 : -32768)) {
        /* the difference has the right sign (B - A with N_GT and N_LE) */
        if (Op == N_GT || Op == N_LE) {
            Node* T = A;
            A = B;
            B = T;
            Op = SwappedCmp (Op);
        }
        if (IsRegVar (A) && ForIndex (B) && !Holds (&Now.A, A, 2) && (Holds (&Now.X, A, 2) || Holds (&Now.Y, A, 2))) {
            O = Get (B, 2);
            OpO (Holds (&Now.X, A, 2) ? I_CPX : I_CPY, &O, 0);
        } else {
            O = Both (A, B, 2);
            OpO (I_CMP, &O, 2);
        }
        Flags = 0;
        Branch (Op == N_LT ? I_BMI : I_BPL, L);
        TempUsed = Old;
        return;
    }
    if (B->Op == N_CONST) {
        EvalA (A, 2);
        Imm (I_EOR, 0x8000, 2);
        Imm (I_CMP, B->V ^ 0x8000, 2);
        SetA (0, 0);
        UnsignedBranch (Op == N_LT ? N_ULT : Op == N_GE ? N_UGE : Op == N_GT ? N_UGT : N_ULE, L);
        return;
    }
    if (Op == N_GT || Op == N_LE) {
        Node* T = A;
        A = B;
        B = T;
        Op = SwappedCmp (Op);
    }
    O = Both (A, B, 2);
    {
        int Skip = N8_NewLabel ();
        Op0 (I_SEC, 0, 0);
        OpO (I_SBC, &O, 2);
        Branch (I_BVC, Skip);
        Imm (I_EOR, 0x8000, 2);
        Label (Skip);
        SetA (0, 0);
        Branch (Op == N_LT ? I_BMI : I_BPL, L);
    }
    TempUsed = Old;
}

static void CondBranch (Node* C, int Sense, int L)
/* Jump to the label if the value is not 0 (Sense = 1), if it is 0 (Sense = 0) */
{
    if (IS_CMP (C->Op)) {
        CondCompare (Sense ? C->Op : N8_Inverse (C->Op), C->A, C->B, L);
    } else {
        CondCompare (Sense ? N_NE : N_EQ, C, N8_Const (0, C->Size), L);
    }
}

/*****************************************************************************/
/*                                 statements                                */
/*****************************************************************************/

static int IsStep (const Node* N, const Node* Of, int64_t* Step)
/* N = Of + a small number? (also of a char) */
{
    if (N->Op == N_ADD && N->B->Op == N_CONST && N8_SameTree (N->A, Of)) {
        *Step = N->Size == 1 ? (int64_t) (signed char) N->B->V : (int64_t) (short) N->B->V;
        return *Step == 1 || *Step == -1;
    }
    return 0;
}

static int IsByteStep (const Node* N, Node* Of, int64_t* Step)
/* .. of which only the low byte is needed */
{
    if (N->Op == N_ADD && N->B->Op == N_CONST && N8_SameTree (Narrowed (N->A), Of)) {
        *Step = (int64_t) (signed char) N->B->V;
        return *Step >= -2 && *Step <= 2;
    }
    return 0;
}

static iop_t ShiftOp (const Node* N, const Node* Of)
/* N = Of << 1 or Of >> 1: the instruction, else I_LABEL */
{
    if (N->B && N->B->Op == N_CONST && N->B->V == 1 && N8_SameTree (N->A, Of)) {
        if (N->Op == N_SHL) {
            return I_ASL;
        }
        if (N->Op == N_SHR) {
            return I_LSR;
        }
    }
    return I_LABEL;
}

static void Result (int R, const Node* N)
/* A, all 16 bits, to the variable */
{
    KillReg (R);
    StoreReg (R, 0);
    SetA (N8_Reg (F, R), N->Size == 1 ? 1 : 2);     /* (of a char only the low byte is right) */
    Flags = 0;
}

static void Part16 (const Node* N, int Rest)
/* The quotient or the remainder to A */
{
    Lose (&Now.A);
    if (N->Short) {                                 /* both are in A */
        if (Rest) {
            Op0 (I_XBA, 0, 0);
        }
        Imm (I_AND, 0xFF, 2);
    } else if (!Rest) {
        LoadScratch (SCRATCH_VARS);                 /* (ptr3) */
    }
}

static void Routine16 (int R, Node* N)
/* Multiplication, division: A OP X */
{
    static const char* Name;
    Node* Rest = OtherResult (N);
    switch (N->Op) {
        case N_MUL:  Name = N->Short ? "n8mul8" : "n8mul"; break;
        case N_DIV:  Name = Rest ? "n8sdivide" : "n8div"; break;
        case N_UDIV: Name = N->Short ? "n8udiv8" : Rest ? "n8divide" : "n8udiv"; break;
        case N_MOD:  Name = "n8mod"; break;
        default:     Name = N->Short ? "n8udiv8" : "n8umod"; break;
    }
    LoadBoth (N->A, N->B, N->Op == N_MUL);
    TempUsed = 0;
    Call (Name);
    ForgetAll ();
    if (Rest) {                                     /* one after the other, that for A last */
        int RestLast = F->V[Rest->R].Loc == LOC_REG + REG_A;
        int First = RestLast ? R : Rest->R;
        int ByX = F->V[First].Loc == LOC_REG + REG_Y;
        if (N->Short || RestLast) {
            Op0 (ByX ? I_TAX : I_TAY, 2, 2);
        }
        Part16 (N, !RestLast);
        Result (First, N);
        if (N->Short || RestLast) {
            Op0 (ByX ? I_TXA : I_TYA, 2, 2);
        }
        Part16 (N, RestLast);
        Result (RestLast ? Rest->R : R, N);
        Finished = Current + 1;
        return;
    }
    if (N->Short && N->Op != N_MUL) {
        Part16 (N, N->Op == N_UMOD);
    }
    Result (R, N);
}

static void NoteFlags (int R)
{
    FlagsVar = R + 1;
    FlagsAt = F->ICount;
}

static void AssignReg (int R, Node* N)
/* .. to a variable that lives in A, X or Y */
{
    const VReg* V = &F->V[R];
    int Which = V->Loc - LOC_REG;
    Node* Self = N8_Reg (F, R);
    Reg* To = Which == REG_X ? &Now.X : &Now.Y;
    Reg* Other = Which == REG_X ? &Now.Y : &Now.X;
    int64_t Step;
    if (Which == REG_A) {
        EvalA (N, N->Size == 1 || V->LowOnly ? 1 : 2);
        KillReg (R);
        Now.A.Var = R + 1;
        return;
    }
    if (N->Op == N_EXT && N->Uns && N->A->Size == 1 && IsByteValue (Self) && Holds (To, Self, 2) && IsByteStep (Narrowed (N), Self, &Step) &&
        !(Reserved (Other) && WidthOf (Other))) {                       /* (with 8 bits it wraps around as it should) */
        DropWide (Other);
        Steps (Which == REG_X ? I_INX : I_INY, Which == REG_X ? I_DEX : I_DEY, Step, 1);
        Lose (To);                      /* (copies of the old value too) */
        Flags = 0;
    } else {
        LoadIndexTo (N->Size == 2 ? N : N8_Simplify (N8_Ext (N, 2, 1)), Which == REG_Y, R + 1);
    }
    KillReg (R);
    To->Var = R + 1;
    if (F->ICount && (F->I[F->ICount - 1].Op == I_INX || F->I[F->ICount - 1].Op == I_DEX || F->I[F->ICount - 1].Op == I_INY ||
                      F->I[F->ICount - 1].Op == I_DEY)) {
        NoteFlags (R);
    }
}

static void SamePlace (Reg* To, int R, Node* From)
{
    int Has = Holds (To, From, 2);
    Drop (To, R, 0, 0, 0);
    if (Has || (F->V[R].Loc >= LOC_REG && F->V[R].Loc == LOC_REG + NumberOf (To))) {
        AddTree (To, N8_Reg (F, R), 2);
    }
}

static void Assign (int R, Node* N)
{
    const VReg* V = &F->V[R];
    Node* Self = N8_Reg (F, R);
    int64_t Step;
    iop_t Op;
    Opnd O;

    if (V->Loc < 0) {                   /* never read */
        if (N8_HasLoad (N, 1)) {
            EvalA (N, N->Size == 1 ? 1 : 2);
        }
        return;
    }
    if (N->Op == N_VREG && N->V == 0 && F->V[N->R].Size == V->Size && F->V[N->R].Loc == V->Loc && F->V[N->R].OnStack == V->OnStack) {
        SamePlace (&Now.A, R, N);       /* a copy to the place where it is */
        SamePlace (&Now.X, R, N);
        SamePlace (&Now.Y, R, N);
        return;
    }
    if (V->Size == 4) {
        EvalLong (N->Size == 4 ? N : N8_Ext (N, 4, 1), Self);
        return;
    }
    if (N8_IsRoutine (F, N)) {
        Routine16 (R, N);
        return;
    }
    if (V->Loc >= LOC_REG) {
        AssignReg (R, N);
        return;
    }
    if (!V->OnStack) {
        O = StaticPlace (V->Loc, 0);
        if (N->Op == N_CONST && N->V == 0 && (!V->Phi || Reserved (&Now.A)) && !Holds (&Now.A, N, 2)) {
            OpO (I_STZ, &O, 2);
            KillReg (R);
            return;
        }
        if (IsStep (N, Self, &Step)) {
            OpO (Step > 0 ? I_INC : I_DEC, &O, 2);
            KillReg (R);
            Flags = 0;
            NoteFlags (R);
            return;
        }
        if (N->Op == N_EXT && N->Uns && IsByteValue (Self) && IsStep (Narrowed (N), Self, &Step)) {
            OpO (Step > 0 ? I_INC : I_DEC, &O, 1);      /* only the low byte: the high one stays 0 */
            KillReg (R);
            Flags = 0;
            return;
        }
        Op = ShiftOp (N, Self);
        if (Op != I_LABEL && !Holds (&Now.A, Self, 2)) {
            OpO (Op, &O, 2);
            KillReg (R);
            Flags = 0;
            return;
        }
        /* a pointer that is in X or Y */
        if (!Holds (&Now.A, N, 2) && (Holds (&Now.X, N, 2) || Holds (&Now.Y, N, 2))) {
            Reg* From = Holds (&Now.X, N, 2) ? &Now.X : &Now.Y;
            OpO (From == &Now.X ? I_STX : I_STY, &O, 0);
            KillReg (R);
            AddTree (From, Self, 2);
            return;
        }
        if (Reserved (&Now.A) && !Holds (&Now.A, N, 2) && XLoadable (N) && FreeIndex ()) {
            int Y = Index (N, 2) == AM_Y;                               /* (A is taken) */
            OpO (Y ? I_STY : I_STX, &O, 0);
            KillReg (R);
            AddTree (Y ? &Now.Y : &Now.X, Self, 2);
            return;
        }
    }
    if (V->LowOnly) {
        EvalA (N, 1);
        StoreReg (R, 0);
        KillReg (R);
        AddTree (&Now.A, Self, 1);
        return;
    }
    EvalA (N, 2);
    StoreReg (R, 0);
    KillReg (R);
    AddTree (&Now.A, Self, N->Size == 1 && !Holds (&Now.A, N, 2) ? 1 : 2);      /* (of a char only the low byte is right) */
}

static int CanX (const Node* A)
/* Can memory at the address have its index in X? (Instructions that know no other way) */
{
    Node* N = (Node*) A;
    if (!Reserved (&Now.X) || A->Op == N_CONST || IsStaticAddr (A)) {
        return 1;
    }
    if (A->Op == N_ADD && (IndexedOK (A) || SmallOffset (A))) {
        N = A->A;
    }
    return Holds (&Now.X, N, 2);
}

static void StoreMem (Stmt* S)
{
    Node* A = S->A;
    Node* V = S->B;
    int Size = S->Size;
    Node* Here = N8_Node (N_LOAD, Size, A, 0);
    int M = Size;
    int64_t Step;
    iop_t Op = I_LABEL;
    Opnd O;

    if (Size == 4) {
        Here->Vol = S->Vol;
        if (AddrKind (A) && AddrKind (N8_Simplify (N8_Node (N_ADD, 2, A, N8_Const (2, 2))))) {
            EvalLong (V, Here);
        } else {
            /* the address to a register that stays */
            int Old = TempUsed;
            Node* T = ToTemp (A, 2);
            Here->A = T;
            EvalLong (V, Here);
            KillMem (A, 4);
            TempUsed = Old;
        }
        KillMem (A, 4);
        return;
    }
    if (Size == 1) {
        V = N8_Simplify (N8_Lo (V, 1));
    }
    if (!S->Vol) {
        if (IsStep (V, Here, &Step)) {
            Op = Step > 0 ? I_INC : I_DEC;
        } else {
            Op = ShiftOp (V, Here);
            if (Op == I_LSR && Size == 1 && V->Size != 1) {
                Op = I_LABEL;
            }
        }
        if (Op != I_LABEL && !Holds (&Now.A, Here, Size) && !IsStackSym (A) &&
            !(A->Op == N_ADD && IsStackSym (A->B)) && CanX (A)) {                    /* read, change, write in one instruction */
            O = Addr (A, 1);
            OpO (Op, &O, M);
            KillMem (A, Size);
            Flags = 0;
            return;
        }
        if ((V->Op == N_OR || (V->Op == N_AND && V->B->Op == N_CONST)) && N8_SameTree (V->A, Here) && IsStaticAddr (A) &&
            Kind (V->B, Size) && !Holds (&Now.A, V, Size)) {
            /* set bits, clear bits */
            O = AddrOpnd (A);
            if (V->Op == N_OR) {
                EvalA (V->B, Size);
                OpO (I_TSB, &O, M);
            } else {
                EvalA (N8_Const (~V->B->V, Size), Size);
                OpO (I_TRB, &O, M);
            }
            KillMem (A, Size);
            Flags = 0;
            return;
        }
        if (V->Op == N_CONST && V->V == 0 && !IsStackSym (A) && !(A->Op == N_ADD && IsStackSym (A->B)) &&
            !(Holds (&Now.A, V, Size) && AddrKind (A) == 1) && CanX (A)) {
            O = Addr (A, 1);
            OpO (I_STZ, &O, M);
            KillMem (A, Size);
            return;
        }
    }
    if (Size == 2 && !S->Vol && AddrKind (A) == 1 && !IsZpReg (A) && !Holds (&Now.A, V, 2)) {
        Reg* From = Holds (&Now.X, V, 2) ? &Now.X : Holds (&Now.Y, V, 2) ? &Now.Y : 0;
        if (From == 0 && Reserved (&Now.A) && XLoadable (V) && FreeIndex ()) {
            From = Index (V, 2) == AM_X ? &Now.X : &Now.Y;
        }
        if (From) {
            O = Addr (A, 0);
            OpO (From == &Now.X ? I_STX : I_STY, &O, 0);
            KillMem (A, 2);
            AddTree (From, Here, 2);
            return;
        }
    }
    if (AddrKind (A)) {
        EvalA (V, Size);
        O = Addr (A, 0);
    } else {
        O = Addr (A, 2);
        Busy (&O, 1);
        EvalA (V, Size);
        Busy (&O, 0);
    }
    O.Vol = S->Vol;
    OpO (I_STA, &O, M);
    KillMem (A, Size);
    if (!S->Vol && !N8_Reads (A, A, Size)) {
        AddTree (&Now.A, Here, Size);
        if (Size == 1) {
            /* A's low byte is that byte; its high byte is what it was */
            int I;
            for (I = 0; I < Now.A.N; ++I) {
                if (Now.A.W[I] == 2 && Now.A.T[I]->Op == N_EXT && Now.A.T[I]->Uns && Now.A.T[I]->A->Size == 1) {
                    AddTree (&Now.A, N8_Ext (Here, 2, 1), 2);
                    break;
                }
            }
        }
    }
}

static void CopyMem (Stmt* S)
{
    Node* To = S->A;
    Node* From = S->B;
    int Old = TempUsed;
    if (S->N <= 4 && S->N != 3) {
        Stmt T;
        memset (&T, 0, sizeof (T));
        T.Op = S_STORE;
        T.Size = (unsigned char) S->N;
        T.R = -1;
        T.A = To;
        T.B = N8_Node (N_LOAD, T.Size, From, 0);
        StoreMem (&T);
        return;
    }
    /* MVN: X to Y, A = bytes - 1 */
    if (XLoadable (To)) {
        LoadIndex (From, 0);
        XBusy = 1;
        LoadIndex (To, 1);
        XBusy = 0;
    } else if (XLoadable (From)) {
        LoadIndex (To, 1);
        LoadIndex (From, 0);
    } else {
        Node* T = ToTemp (To, 2);
        LoadIndex (From, 0);
        LoadIndex (T, 1);
    }
    EvalA (N8_Const (S->N - 1, 2), 2);
    Op0 (I_MVN, 2, 2);
    ForgetAll ();
    TempUsed = Old;
}

static int UsesSreg (const Node* N)
/* Is a variable of the tree in sreg? */
{
    if (N == 0) {
        return 0;
    }
    if (N->Op == N_VREG) {
        const VReg* V = &F->V[N->R];
        return !V->OnStack && V->Loc >= LOC_SCRATCH && V->Loc < LOC_SCRATCH + 2;
    }
    return UsesSreg (N->A) || UsesSreg (N->B);
}

static int StackInline (void)
/* c_sp is moved here and not by a routine: for speed, and in a function that calls itself, where every call pays for it */
{
    int I;
    if (IS_FAST (F)) {
        return 1;
    }
    for (I = 0; I < F->StCount && !IS_SMALL (F); ++I) {
        if (F->St[I]->Op == S_CALL && F->St[I]->S && strcmp (F->St[I]->S->Name + 1, F->Name) == 0) {
            return 1;
        }
    }
    return 0;
}

static void MoveStack (int64_t By)
/* c_sp moves, A stays and X does not */
{
    Node* SP = N8_Addr (N8_Sym ("c_sp"), 0);
    Opnd O;
    SP->S->Alone = SP->S->Zp = 1;
    O = AddrOpnd (SP);
    Op0 (I_TAX, 2, 2);
    OpO (I_LDA, &O, 2);
    Op0 (I_CLC, 0, 0);
    Imm (I_ADC, By & 0xFFFF, 2);
    OpO (I_STA, &O, 2);
    Op0 (I_TXA, 2, 2);
}

static void Return (Node* V)
{
    int N = F->Slots ? 0 : F->ParamSize - F->LastSize;
    int Size = V ? (F->RetSize ? F->RetSize : 0) : 0;
    Ins* I;
    if (F->Variadic) {
        N = 0;
    }
    N += F->StackFrame;
    if (V && Size == 4) {
        int Old = TempUsed;
        Node* A = V->Size == 4 ? V : N8_Ext (V, 4, 1);
        if (A->Op == N_ADD || A->Op == N_SUB || LongLow (A) == 0 || LongHigh (A) == 0) {
            A = LongOperand (A);
        }
        if (F->Fast) {
            Node* H = LongHigh (A);
            if (XLoadable (H)) {
                EvalA (LongLow (A), 2);
                LoadIndex (H, 0);
            } else {
                Node* T = LongLow (A);
                LoadIndex (H, 0);
                XBusy = 1;
                EvalA (T, 2);
                XBusy = 0;
            }
        } else {
            Opnd O;
            EvalA (LongHigh (A), 2);
            /* (sreg may hold the low word) */
            {
                Node* T = LongLow (A);
                O = StaticPlace (LOC_SCRATCH, 0);
                if (UsesSreg (T)) {
                    Op0 (I_TAX, 2, 2);
                    Lose (&Now.A);
                    Lose (&Now.X);
                    XBusy = 1;
                    EvalA (T, 2);
                    XBusy = 0;
                    OpO (I_STX, &O, 0);
                } else {
                    OpO (I_STA, &O, 2);
                    EvalA (T, 2);
                }
            }
        }
        TempUsed = Old;
    } else if (V) {
        if (Size == 1 && F->Fast) {
            EvalA (V, 1);
        } else {
            EvalA (Size == 1 ? N8_Simplify (N8_Ext (N8_Lo (V, 1), 2, F->RetUns)) : V, 2);
        }
    }
    if (F->Variadic) {
        LoadIndex (N8_Const (N, 2), 1);
        I = Emit0 (I_JMP, AM_MEM, 2, 2);
        I->Sym = "n8leavev";
        return;
    }
    if (F->Fast) {
        if (N && Size < 4 && StackInline ()) {
            MoveStack (N);
        } else if (N) {
            LoadIndex (N8_Const (N, 2), 1);
            if (F->RM == 1 || F->RX == 1) {
                Call ("n8addsp");
            } else {
                I = Emit0 (I_JMP, AM_MEM, 2, 2);
                I->Sym = "n8addsp";
                return;
            }
        }
        Op0 (I_RTS, F->RM, F->RX);
        return;
    }
    if (N) {
        Lose (&Now.Y);
        LoadIndex (N8_Const (N, 2), 1);
        I = Emit0 (I_JMP, AM_MEM, 2, 2);
        I->Sym = Size ? "n8leave" : "n8leave0";
    } else if (Size) {
        I = Emit0 (I_JMP, AM_MEM, 2, 0);
        I->Sym = "n8ret";
    } else {
        Op0 (I_RTS, 1, 1);
    }
}

typedef struct { Node* N; int Size, Off; } Piece;

static int PushAtOnce (Stmt* S, int N, int* Bytes)
/* Two or more arguments for the C stack: room for all of them, and each is written to its place with X = c_sp. 0: not here */
{
    Piece P[16];
    int I, Count = 0, Volatile = 0;
    Node* SP;
    if (N > 8 || Reserved (&Now.A) || (Reserved (&Now.X) && Reserved (&Now.Y))) {
        return 0;
    }
    for (I = 0; I < N; ++I) {
        Node* A = S->Arg[I];
        Node* B = I + 1 < N ? S->Arg[I + 1] : 0;
        Volatile += N8_HasLoad (A, 1);
        if (A->Size == 1 && B && B->Size == 1 && A->Op == N_CONST && (B->Op == N_CONST || A->V == 0)) {
            A = B->Op == N_CONST ? N8_Const (A->V << 8 | (B->V & 0xFF), 2) : N8_Simplify (N8_Ext (B, 2, 1));      /* two chars are one int */
            ++I;
        }
        P[Count].N = A;
        P[Count++].Size = A->Size;
        *Bytes += A->Size;
    }
    if (Count + (P[0].Size == 4) < 2 || Volatile > 1) {
        *Bytes = 0;
        return 0;
    }
    SP = N8_Node (N_LOAD, 2, N8_Addr (N8_Sym ("c_sp"), 0), 0);
    SP->A->S->Alone = SP->A->S->Zp = 1;
    if (((LoopDepth == 0 && !StackInline ()) || IS_SMALL (F)) && *Bytes <= 8) {
        static const char* const Room[] = { "n8room2", "n8room3", "n8room4", "n8room5", "n8room6", "n8room7", "n8room8" };
        if (Reserved (&Now.X)) {
            Failed = 1;
        }
        Call (Room[*Bytes - 2]);
        Lose (&Now.X);
        AddTree (&Now.X, SP, 2);
    } else {
        Opnd O = AddrOpnd (SP->A);
        EvalA (SP, 2);
        Op0 (I_SEC, 0, 0);
        Imm (I_SBC, *Bytes, 2);
        OpO (I_STA, &O, 2);
        Drop (&Now.X, -1, SP->A, 2, 0);
    }
    Drop (&Now.Y, -1, SP->A, 2, 0);
    SetA (SP, 2);
    Pushed = *Bytes;
    /* the lowest address first: a char is written with 16 bits, what lies above it comes later */
    for (I = Count - 1, N = 0; I >= 0; --I) {
        int K, Old = TempUsed;
        Node* A = P[I].Size == 4 ? LongOperand (P[I].N) : P[I].N;
        if (I == Count - 1) {
            Index (SP, 2);
        }
        for (K = 0; K < P[I].Size; K += 2) {
            Opnd O;
            int M = P[I].Size == 1 && I == 0 ? 1 : 2;
            memset (&O, 0, sizeof (O));
            EvalA (P[I].Size != 4 ? A : K ? LongHigh (A) : LongLow (A), P[I].Size == 1 ? 1 : 2);
            O.Mode = Index (SP, 2);
            O.V = N + K;
            OpO (I_STA, &O, M);
        }
        TempUsed = Old;
        N += P[I].Size;
    }
    return 1;
}

static void CallFn (Stmt* S)
{
    int I;
    Callee K;
    int Fast = S->S && N8_ProgCall (S->S->Name, &K);
    int Bytes = 0;
    int N = S->Count - (S->Last ? 1 : 0);
    Node* Last = S->Last ? S->Arg[N] : 0;
    Ins* J;

    if (Fast && K.Slots) {
        int Slot = 0;
        for (I = 0; I < N; ++I) {
            Node* N = S->Arg[I];
            int Size = N->Size == 4 ? 4 : 2;
            int R;
            if (Size == 2 && N->Size == 1) {
                N = N8_Simplify (N8_Ext (N, 2, N8_ProgArgUns (S->S->Name, I)));
            }
            R = N8_NewReg (F, Size);
            F->V[R].Loc = K.PLoc + Slot;
            if (Size == 4) {
                EvalLong (N, N8_Reg (F, R));
            } else {
                Assign (R, N);
            }
            Slot += Size;
        }
    } else {
        Opnd Vec = StaticPlace (LOC_ABS, 0);
        if (S->A) {
            Vec.Sym = "jmpvec";
            Vec.V = 1;
            EvalA (S->A, 2);
            OpO (I_STA, &Vec, 2);
        }
        for (I = PushAtOnce (S, N, &Bytes) ? N : 0; I < N; ++I) {
            Node* A = S->Arg[I];
            Node* B = I + 1 < N ? S->Arg[I + 1] : 0;
            if (A->Size == 1 && B && B->Size == 1 && A->Op == N_CONST && (B->Op == N_CONST || A->V == 0)) {
                /* two chars are one int */
                A = B->Op == N_CONST ? N8_Const (A->V << 8 | (B->V & 0xFF), 2) : N8_Simplify (N8_Ext (B, 2, 1));
                ++I;
                B = I + 1 < N ? S->Arg[I + 1] : 0;
            }
            if (A->Size == 4) {
                int Old = TempUsed;
                A = LongOperand (A);
                EvalA (LongHigh (A), 2);
                Call ("n8push");
                Pushed += 2;
                EvalA (LongLow (A), 2);
                Call ("n8push");
                Pushed += 2;
                TempUsed = Old;
                Bytes += 4;
            } else if (A->Size == 2 && B && B->Size == 2 && XLoadable (Fit (B, 2))) {
                EvalA (A, 2);
                LoadIndex (Fit (B, 2), 0);
                Call ("n8push2");
                Pushed += 4;
                Bytes += 4;
                ++I;
            } else if (A->Size == 2) {
                EvalA (A, 2);
                Call ("n8push");
                Pushed += 2;
                Bytes += 2;
            } else {
                EvalA (A, 1);
                Call ("n8push1");
                Pushed += 1;
                Bytes += 1;
            }
        }
    }
    if (Fast) {
        if (Last && Last->Size == 4) {
            Last = LongOperand (Last);
            LoadIndex (LongHigh (Last), 0);
            XBusy = 1;
            EvalA (LongLow (Last), 2);
            XBusy = 0;
        } else if (Last) {
            EvalA (Last, Last->Size);
        }
        J = Emit0 (I_JSR, AM_MEM, K.EM, K.EX);
        J->Sym = K.Sym;
        J->WideArg = Last && Last->Size != 1;           /* (an argument of 16 bits, even if the function begins with 8) */
        J->MOut = K.RM;
        J->XOut = K.RX;
        TempUsed = Pushed = 0;
    } else {
        if (S->Last) {
            Node* A = Last;
            if (A->Size == 4) {
                int Old = TempUsed;
                Opnd O = StaticPlace (LOC_SCRATCH, 0);
                Node* L;
                A = LongOperand (A);
                L = LongLow (A);
                LoadIndex (LongHigh (A), 0);
                XBusy = 1;
                EvalA (L, 2);
                XBusy = 0;
                OpO (I_STX, &O, 0);
                Lose (&Now.X);
                TempUsed = Old;
                Op0 (I_XBA, 0, 0);
                Op0 (I_TAX, 1, 1);
                Op0 (I_XBA, 0, 0);
            } else if (A->Size == 1) {
                EvalA (A, 1);
            } else {
                A = Fit (A, 2);
                if (A->Op == N_CONST) {
                    Emit0 (I_LDX, AM_IMM, 0, 1)->V = (A->V >> 8) & 0xFF;
                    Emit0 (I_LDA, AM_IMM, 1, 0)->V = A->V & 0xFF;
                } else if (A->Op == N_ADDR && !IsStackSym (A)) {
                    Opnd O = AddrOpnd (A);
                    Ins* K = Emit0 (I_LDX, AM_IMM, 0, 1);
                    K->Sym = O.Sym;
                    K->V = O.V;
                    K->L = 2;           /* > */
                    K = Emit0 (I_LDA, AM_IMM, 1, 0);
                    K->Sym = O.Sym;
                    K->V = O.V;
                    K->L = 1;           /* < */
                } else if ((A->Op == N_VREG && !IsStackReg (A)) ||
                           (A->Op == N_LOAD && !A->Vol && (A->A->Op == N_CONST || IsStaticAddr (A->A)))) {
                    Opnd O = Get (A, 2);
                    if (Holds (&Now.A, A, 2)) {
                        goto InA;
                    }
                    OpO (I_LDA, &O, 1);
                    ++O.V;
                    OpO (I_LDX, &O, 1);
                    F->I[F->ICount - 1].X = 1;
                } else {
                    EvalA (A, 2);
                  InA:
                    Op0 (I_XBA, 0, 0);
                    Op0 (I_TAX, 1, 1);
                    Op0 (I_XBA, 0, 0);
                }
            }
        }
        if (S->Variadic) {
            Emit0 (I_LDY, AM_IMM, 0, 1)->V = Bytes;
        }
        J = Emit0 (I_JSR, AM_MEM, 1, 1);
        J->Sym = S->A ? "jmpvec" : S->S->Name;
        J->C0 = S->Last && S->Arg[S->Count - 1]->Size == 4;             /* (sreg is an argument) */
        J->MOut = J->XOut = 1;
        Pushed = 0;
    }
    ForgetAll ();
    KillMem (0, 0);
    if (S->R >= 0) {
        const VReg* V = &F->V[S->R];
        if (V->Loc < 0) {
            return;
        }
        if (S->Size == 4) {
            if (Fast) {
                StoreReg (S->R, 0);
                Op0 (I_TXA, 2, 2);
                StoreReg (S->R, 2);
                SetA (0, 0);
                AddTree (&Now.A, RegPart (N8_Reg (F, S->R), 2), 2);
            } else {
                Opnd O = StaticPlace (LOC_SCRATCH, 0);
                Op0 (I_XBA, 1, 0);
                Op0 (I_TXA, 1, 1);
                Op0 (I_XBA, 0, 0);
                if (V->Loc == LOC_SCRATCH && !V->OnStack) {
                    Internal ("n816: '%s': a long in sreg", F->Name);
                }
                StoreReg (S->R, 0);
                if (!(!V->OnStack && V->Loc + 2 == LOC_SCRATCH)) {
                    OpO (I_LDA, &O, 2);
                    StoreReg (S->R, 2);
                }
                SetA (0, 0);
            }
            return;
        }
        if (!Fast || S->Size == 1) {
            if (S->Size == 1) {
                if (V->Uns) {
                    Imm (I_AND, 0xFF, 2);
                    if (!V->OnStack) {
                        StoreReg (S->R, 0);
                        SetA (N8_Reg (F, S->R), 2);
                        return;
                    }
                } else {
                    Call ("n8sext");
                }
            } else {
                Op0 (I_XBA, 1, 0);
                Op0 (I_TXA, 1, 1);
                Op0 (I_XBA, 0, 0);
            }
        }
        StoreReg (S->R, 0);
        SetA (N8_Reg (F, S->R), 2);
        Flags = 0;
    }
}

/* ---- switch ---- */

typedef struct { int64_t V; int L; } Case;

static int ByValue (const void* A, const void* B)
{
    int64_t D = ((const Case*) A)->V - ((const Case*) B)->V;
    return D < 0 ? -1 : D > 0;
}

static void Cases (const Case* C, int N, int Default, int Tested, int IsByte)
/* The value is in A, the cases are sorted. Tested: Z tells if it is 0. IsByte: only the low byte of A is sure */
{
    int M = IsByte ? 0 : 2;
    int64_t Sub = 0;
    int64_t Span = N ? C[N - 1].V - C[0].V + 1 : 0;
    int I;
    if (N >= 4 && Span <= 3 * N + 2 && Span < 250) {    /* a table */
        int T = N8_NewLabel ();
        int64_t Low = C[0].V;
        if (Low > 0 && Low <= 2 && Span + Low <= 3 * N + 4) {
            Span += Low;
            Low = 0;
        }
        if (IsByte) {
            Imm (I_AND, 0xFF, 2);
        }
        if (Low) {
            Op0 (I_SEC, 0, 0);
            Imm (I_SBC, Low, 2);
        }
        Imm (I_CMP, Span, 2);
        Branch (I_BCS, Default);
        Acc (I_ASL, 2);
        Op0 (I_TAX, 2, 2);
        Lose (&Now.X);
        Emit0 (I_JMPX, AM_NONE, 0, 2)->L = T;
        Label (T);
        for (I = 0; Span > 0; ++Low, --Span) {
            int L = Default;
            if (I < N && C[I].V == Low) {
                L = C[I++].L;
            }
            Emit0 (I_ADDR, AM_NONE, 0, 0)->L = L;
        }
        return;
    }
    if (N > 8) {                                        /* two halves */
        int H = N8_NewLabel ();
        Imm (I_CMP, C[N / 2].V, M);
        F->I[F->ICount - 1].Chain = IsByte;
        Branch (I_BCS, H);
        Cases (C, N / 2, Default, 0, IsByte);
        Label (H);
        Cases (C + N / 2, N - N / 2, Default, 0, IsByte);
        return;
    }
    for (I = 0; I < N; ++I) {
        if (C[I].L == Default) {
            continue;
        }
        if (C[I].V == Sub + 1) {
            Acc (I_DEC, M);
            ++Sub;
        } else if (C[I].V != 0 || !Tested) {
            Imm (I_CMP, C[I].V - Sub, M);
        }
        if (F->ICount) {                /* (0: the first instruction of all, A has the value already) */
            F->I[F->ICount - 1].Chain = IsByte && F->I[F->ICount - 1].Op != I_BRA && (F->I[F->ICount - 1].Op == I_CMP || F->I[F->ICount - 1].Op == I_DEC);
        }
        Branch (I_BEQ, C[I].L);
    }
    Branch (I_BRA, Default);
}

static void Switch (Stmt* S)
{
    Case* C = xmalloc ((S->Count + 1) * sizeof (Case));
    int I;
    if (S->A->Size == 4) {
        int Old = TempUsed;
        Node* A = LongOperand (S->A);
        for (I = 0; I < S->Count; ++I) {
            CondCompare (N_EQ, A, N8_Const (S->CaseV[I], 4), S->CaseL[I]);
        }
        Branch (I_BRA, S->L);
        TempUsed = Old;
        return;
    }
    for (I = 0; I < S->Count; ++I) {
        C[I].V = S->CaseV[I] & (S->A->Size == 1 ? 0xFF : 0xFFFF);
        C[I].L = S->CaseL[I];
    }
    qsort (C, S->Count, sizeof (Case), ByValue);
    {
        Node* A = N8_Simplify (N8_Ext (S->A, 2, 1));
        int IsByte = IsByteValue (A) && (S->Count == 0 || C[S->Count - 1].V <= 0xFF);
        if (S->Count && C[0].V == 0) {
            TestA (A, IsByte ? 1 : 2);
        } else if (IsByte) {
            EvalByte (A);
        } else {
            EvalA (A, 2);
        }
        Cases (C, S->Count, S->L, S->Count && C[0].V == 0, IsByte);
        Lose (&Now.A);
    }
    xfree (C);
}

static void Entry (void)
/* The parameters to their places */
{
    int I;
    int Frame = F->StackFrame;
    int Stacked = F->Variadic ? 0 : F->LastSize;
    Sym8* S;
    Node* Last = 0;
    Sym8* LastSym = 0;
    Opnd O;

    ForgetAll ();
    if (F->Variadic) {
        Emit0 (I_JSR, AM_MEM, 1, 1)->Sym = "n8enterv";                  /* (pushes the count of the bytes: Y) */
        F->I[F->ICount - 1].MOut = F->I[F->ICount - 1].XOut = 2;
    }
    /* the last parameter is in the registers */
    if (F->LastSize) {
        for (I = 0; I < F->VCount; ++I) {
            const VReg* V = &F->V[I];
            if (V->Param == 1 && V->Entry && V->Loc >= 0) {
                Last = N8_Reg (F, I);
            }
        }
        for (S = F->Locals; S; S = S->Next) {
            if (S->Param && S->Taken && S->Off == 0) {
                LastSym = S;
            }
        }
        if (Last || LastSym) {
            if (F->LastSize > 1 && F->Fast) {
                /* (it is in A as it should be) */
            } else if (F->LastSize > 1) {
                Op0 (I_XBA, 1, 0);
                Op0 (I_TXA, 1, 1);
                Op0 (I_XBA, 0, 0);
            } else if (Last) {
                if (F->V[Last->R].Uns) {
                    Imm (I_AND, 0xFF, 2);
                } else {
                    Call ("n8sext");
                }
            }
        }
    }
    if (Frame && F->LastSize < 4 && StackInline ()) {
        MoveStack (-Frame);
    } else if (Frame) {
        LoadIndex (N8_Const (Frame, 2), 1);
        Call ("n8subsp");
    }
    if (LastSym) {
        Node* A = N8_Addr (LastSym, 0);
        O = Addr (A, 0);
        OpO (I_STA, &O, F->LastSize == 1 ? 1 : 2);
        if (F->LastSize == 4) {
            if (F->Fast) {
                Op0 (I_TXA, 2, 2);
            } else {
                O = StaticPlace (LOC_SCRATCH, 0);
                OpO (I_LDA, &O, 2);
            }
            O = Addr (N8_Addr (LastSym, 2), 0);
            OpO (I_STA, &O, 2);
        }
    } else if (Last) {
        StoreReg (Last->R, 0);
        if (F->LastSize == 4 && F->V[Last->R].Size == 4) {
            if (F->Fast) {
                Op0 (I_TXA, 2, 2);
                StoreReg (Last->R, 2);
            } else if (F->V[Last->R].OnStack || F->V[Last->R].Loc + 2 != LOC_SCRATCH) {
                O = StaticPlace (LOC_SCRATCH, 0);
                OpO (I_LDA, &O, 2);
                StoreReg (Last->R, 2);
            }
        } else {
            int Op = F->ICount ? F->I[F->ICount - 1].Op : I_LABEL;
            SetA (Last, 2);
            if (F->LastSize > 1 && Op != I_TAX && Op != I_TAY) {
                Flags = 0;              /* (those of the caller, who may have compared A with something, or those of XBA) */
            }
        }
    }
    /* a struct in the registers whose second member is used */
    if (F->LastSize > 1) {
        for (I = 0; I < F->VCount; ++I) {
            const VReg* V = &F->V[I];
            if (V->Param > 1 && V->Param - 1 < F->LastSize && V->Entry && V->Loc >= 0) {
                Error ("'%s': a struct parameter in the registers is not supported for the 65816", F->Name);
            }
        }
    }
    if (F->Slots) {
        return;
    }
    for (I = 0; I < F->VCount; ++I) {
        const VReg* V = &F->V[I];
        int Off = Frame + V->Param - 1 - Stacked;
        if (!V->Param || !V->Entry || V->Loc < 0 || V->Param - 1 < Stacked || (V->OnStack && V->Loc == Off)) {
            continue;
        }
        O = StackOpnd (Off);
        OpO (I_LDA, &O, V->Narrow ? 0 : 2);
        if (V->Narrow) {
            if (V->Uns) {
                Imm (I_AND, 0xFF, 2);
            } else {
                Call ("n8sext");
            }
        }
        StoreReg (I, 0);
        SetA (N8_Reg (F, I), 2);
        if (V->Size == 4) {
            O = StackOpnd (Off + 2);
            OpO (I_LDA, &O, 2);
            StoreReg (I, 2);
            SetA (0, 0);
        }
    }
    if (F->VArgBase >= 0 && F->V[F->VArgBase].Loc >= 0) {
        O = StackOpnd (Frame);                          /* the byte with the size of the parameters */
        OpO (I_LDA, &O, 0);
        Imm (I_AND, 0xFF, 2);
        Op0 (I_CLC, 0, 0);
        O = StaticPlace (LOC_SCRATCH, 0);
        O.Sym = "c_sp";
        OpO (I_ADC, &O, 2);
        if (Frame) {
            Op0 (I_CLC, 0, 0);
            Imm (I_ADC, Frame, 2);
        }
        StoreReg (F->VArgBase, 0);
        SetA (N8_Reg (F, F->VArgBase), 2);
    }
    Flags = 0;
}

static void RegVars (void)
/* Which variables living in A, X, Y are alive where? */
{
    int B, I, J, R;
    int Count = F->StCount + 2;
    unsigned* Live;
    AnyVar = 0;
    for (R = 0; R < 3; ++R) {
        LiveVar[R] = xrealloc (LiveVar[R], Count * sizeof (int));
        OutVar[R] = xrealloc (OutVar[R], Count * sizeof (int));
        memset (LiveVar[R], 0, Count * sizeof (int));
        memset (OutVar[R], 0, Count * sizeof (int));
        Keep[R] = 0;
    }
    for (I = 0; I < F->VCount; ++I) {
        AnyVar |= F->V[I].Loc >= LOC_REG;
    }
    if (!AnyVar) {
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
    Reg* R[3];
    int K;
    R[0] = &Now.A;
    R[1] = &Now.X;
    R[2] = &Now.Y;
    for (K = 0; K < 3; ++K) {
        if (LiveVar[K][I]) {
            R[K]->Var = LiveVar[K][I];
        }
    }
}

static void KeepVars (int I)
/* Which ones must the statement not touch? */
{
    int K;
    for (K = 0; K < 3; ++K) {
        Keep[K] = OutVar[K][I];
        if (LiveVar[K][I] && N8_StUses (F->St[I], LiveVar[K][I] - 1)) {
            Keep[K] = LiveVar[K][I];
        }
    }
}

static void CheckVars (int I)
/* Are those there that are needed behind the statement? */
{
    if ((OutVar[0][I] && Now.A.Var != OutVar[0][I]) || (OutVar[1][I] && Now.X.Var != OutVar[1][I]) ||
        (OutVar[2][I] && Now.Y.Var != OutVar[2][I])) {
        Failed = 1;
    }
}

static int VolatileBytes (const Node* N)
/* The bytes of volatile objects that the tree reads */
{
    return N == 0 ? 0 : (N->Op == N_LOAD && N->Vol ? N->Size : 0) + VolatileBytes (N->A) + VolatileBytes (N->B);
}

static void CheckVolatile (const Stmt* S, int From)
/* Do the statement's instructions, from that one on, access the volatile objects as the C program does: each once, with its own size? */
{
    int I, N = VolatileBytes (S->A) + VolatileBytes (S->B) + (S->Op == S_STORE && S->Vol ? S->Size : 0);
    for (I = 0; S->Op == S_CALL && I < S->Count; ++I) {
        N += VolatileBytes (S->Arg[I]);
    }
    for (; From < F->ICount; ++From) {
        const Ins* P = &F->I[From];
        if (P->Vol) {
            int Size = P->Op == I_LDX || P->Op == I_LDY ? P->X : P->M;
            N -= Size ? Size : 100;
        }
    }
    if (N) {
        Failed = 1;                     /* (then with a statement of its own for each access) */
        if (N8_DumpTrees) {
            fprintf (stderr, "volatile: %d bytes too few\n", N);
        }
    }
}

int N8_Select (Fn* Func, int Bytes)
{
    int I, J;
    F = Func;
    ByteIndex = Bytes;
    F->ICount = 0;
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
    TempUsed = XBusy = YBusy = Pushed = Failed = FlagsVar = Current = 0;
    Finished = -1;
    LastIdx = 0;
    RegVars ();
    for (I = 0; I < 3; ++I) {
        Keep[I] = LiveVar[I][0];
    }
    Entry ();
    for (I = 0; I < 3; ++I) {
        int V = F->StCount ? LiveVar[I][0] : 0;
        const Reg* R = I == REG_A ? &Now.A : I == REG_X ? &Now.X : &Now.Y;
        if (V && F->V[V - 1].Param && R->Var != V) {
            return 0;
        }
    }
    SetVars (0);
    for (I = J = 0; I < F->StCount && !Failed; ++I) {
        Stmt* S = F->St[I];
        int From = F->ICount;
        if (I == Finished) {
            CheckVars (I);
            continue;
        }
        Current = I;
        TempUsed = 0;
        while (J + 1 < N8_BlockCount && I >= N8_Blocks[J].End) {
            ++J;
        }
        LoopDepth = J < N8_BlockCount ? N8_Blocks[J].Depth : 0;
        KeepVars (I);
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
                    Flags = 0;
                } else {
                    ForgetAll ();
                }
                SetVars (I);
                break; }
            case S_ASSIGN:  Assign (S->R, S->A); break;
            case S_STORE:   StoreMem (S); break;
            case S_CALL:    CallFn (S); break;
            case S_JUMP:
                ToLabel (S->L);
                Branch (I_BRA, S->L);
                break;
            case S_BRANCH:
                CondBranch (S->A, S->Sense, S->L);
                ToLabel (S->L);
                break;
            case S_SWITCH:  Switch (S); break;
            case S_RET:     Return (S->A); break;
            case S_COPY:    CopyMem (S); break;
            case S_ASM: {
                Ins* J;
                if (S->A) {
                    EvalA (S->A, 2);
                    Op0 (I_XBA, 0, 0);
                    Op0 (I_TAX, 1, 1);
                    Op0 (I_XBA, 0, 0);
                }
                J = Emit0 (I_ASM, AM_NONE, 1, 1);
                J->Sym = S->Text;
                ForgetAll ();
                if (S->R >= 0 && F->V[S->R].Loc >= 0) {
                    Op0 (I_XBA, 1, 0);
                    Op0 (I_TXA, 1, 1);
                    Op0 (I_XBA, 0, 0);
                    StoreReg (S->R, 0);
                }
                break; }
            default:
                break;
        }
        CheckVars (I);
        CheckVolatile (S, From);
    }
    return !Failed;
}
