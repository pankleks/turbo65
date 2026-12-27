/*****************************************************************************/
/*                                                                           */
/*                                 n816loc.c                                 */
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



/* n816loc.c - 65816 code generator, part 3: a place for each variable. See n816.h */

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
/*               operations that are routines get a statement                 */
/*****************************************************************************/

int N8_MulDigits (uint64_t C, int Size, signed char* D)
/* C as a sum of powers of two with signs, D[i] = -1, 0, 1. Returns how many are not 0 */
{
    int I, N = 0;
    int64_t V = Size == 2 ? (int64_t) (short) C : (int64_t) (int) C;
    for (I = 0; I < 33; ++I) {
        D[I] = 0;
        if (V & 1) {
            D[I] = (V & 3) == 3 ? -1 : 1;
            V -= D[I];
            ++N;
        }
        V >>= 1;
    }
    return N;
}

int N8_DivShift (const Node* N)
/* A signed division by a power of two that is done with a shift: the number of bits, else 0 */
{
    int K;
    if (N->Op != N_DIV || N->B->Op != N_CONST) {
        return 0;
    }
    K = N8_Power2 (N->B->V);
    return K > 0 && K < (N->Size == 4 ? 16 : 15) ? K : 0;
}

int N8_ModBits (const Fn* Func, const Node* N)
/* The remainder of a signed division by a power of two without a routine: the number of bits, else 0 */
{
    int K;
    if (N->Op != N_MOD || N->Size != 2 || N->B->Op != N_CONST || IS_SMALL (Func) || N8_Byte) {
        return 0;
    }
    K = N8_Power2 (N->B->V);
    return K > 0 && K < 15 ? K : 0;
}

int N8_MulSize (uint64_t C)
/* The bytes of the shifts and additions for a multiplication of a word */
{
    signed char D[33];
    int Top = 15, N = N8_MulDigits (C, 2, D);
    while (Top > 0 && D[Top] == 0) {
        --Top;
    }
    return Top + 3 * N;
}

int N8_IsRoutine (const Fn* Func, const Node* N)
/* Is the operation done by a routine that uses the scratch bytes? */
{
    signed char D[33];
    switch (N->Op) {
        case N_DIV:
            return N8_DivShift (N) == 0;
        case N_MOD:
            return N8_ModBits (Func, N) == 0;
        case N_UDIV: case N_UMOD:
            return 1;
        case N_MUL:
            if (N8_Byte && N->Size == 2 && N->B->Op == N_CONST) {
                return N8_MulDigits (N->B->V, 2, D) > (IS_SMALL (Func) ? 3 : 4);
            }
            return N->Size == 4 || N->B->Op != N_CONST || (!IS_FAST (Func) && N8_MulSize (N->B->V) > (IS_SMALL (Func) ? 16 : 27));
        case N_SHL: case N_SHR: case N_ASR:
            return N->Size == 4 && N->B->Op != N_CONST && !N8_Byte;
        default:
            return 0;
    }
}

static int Temps (const Node* N)
/* About how many temporary values does the tree need? */
{
    int A, B;
    if (N == 0 || N->Op == N_CONST || N->Op == N_ADDR || N->Op == N_VREG) {
        return 0;
    }
    A = Temps (N->A);
    B = N->B ? Temps (N->B) : 0;
    if (N->B == 0) {
        return A;
    }
    if (N->Size == 4 || N->A->Size == 4) {
        return (A > B ? A : B) + 2;
    }
    if (N->B->Op == N_CONST || N->B->Op == N_ADDR || N->B->Op == N_VREG) {
        return A > 0 ? A : (N->Op == N_MUL || N->Op == N_MOD);
    }
    return B > A + 1 ? B : A + 1;
}

static Node* Before (int* At, Node* N)
/* The value goes to a register in a statement of its own */
{
    Stmt* S = N8_NewStmt (S_ASSIGN);
    int64_t Min, Max;
    N8_Range (N, &Min, &Max);
    S->R = N8_NewReg (F, N->Size);
    F->V[S->R].Min = Min;
    F->V[S->R].Max = Max;
    F->V[S->R].Ptr = N8_IsCPointer (F, N);
    S->A = N;
    N8_InsertStmt (F, (*At)++, S);
    return N8_Reg (F, S->R);
}

static int Limit;                       /* temporary values that a tree may need */

static int IsLeaf (const Node* N)
{
    return N->Op == N_CONST || N->Op == N_ADDR || N->Op == N_VREG ||
           (N->Op == N_LOAD && (N->A->Op == N_CONST || N->A->Op == N_ADDR || N->A->Op == N_VREG));
}

static Node* Lower (int* At, Node* N, int Root)
{
    if (N == 0 || N->Op == N_CONST || N->Op == N_ADDR || N->Op == N_VREG) {
        return N;
    }
    N->A = Lower (At, N->A, 0);
    N->B = Lower (At, N->B, 0);
    if (!Root && (N8_IsRoutine (F, N) || (Limit == 0 && !IsLeaf (N)) || (Limit < 3 && N->Op == N_LOAD && N->Vol))) {
        return Before (At, N);          /* (with limit 0 every operation gets a statement of its own) */
    }
    if (Limit < 3 && (N->Size == 4 || N->A->Size == 4)) {
        if (!IsLeaf (N->A) && !(N->Op == N_EXT && N->A->Size == 1)) {
            N->A = Before (At, N->A);
        }
        if (N->B && !IsLeaf (N->B)) {
            N->B = Before (At, N->B);
        }
    } else if (N->B && Limit < 2 && N->B->Op != N_CONST) {
        if (!IsLeaf (N->A)) {
            N->A = Before (At, N->A);
        }
        if (!IsLeaf (N->B)) {
            N->B = Before (At, N->B);
        }
    } else if (N->B && Temps (N) > 3 && N->B->Op != N_CONST) {
        if (N->A->Size > 1 && Temps (N->A) > 1) {
            N->A = Before (At, N->A);
        }
        if (N->B->Size > 1 && Temps (N->B) > 1) {
            N->B = Before (At, N->B);
        }
    }
    return N;
}

static Node* Copy (const Node* N)
/* (a tree may have become part of several statements) */
{
    Node* M;
    if (N == 0) {
        return 0;
    }
    M = xmalloc (sizeof (Node));
    *M = *N;
    M->A = Copy (N->A);
    M->B = Copy (N->B);
    return M;
}

static void LowerAll (void)
{
    int I, J;
    for (I = 0; I < F->StCount; ++I) {
        Stmt* S = F->St[I];
        S->A = Lower (&I, Copy (S->A), S->Op == S_ASSIGN);
        S->B = Lower (&I, Copy (S->B), 0);
        if (Limit < 3 && S->Op == S_STORE && S->Size == 4) {
            if (S->B->Op != N_CONST && S->B->Op != N_VREG) {
                S->B = Before (&I, S->B);
            }
            if (S->A->Op != N_ADDR && S->A->Op != N_VREG) {
                S->A = Before (&I, S->A);
            }
        }
        if (Limit < 3 && (S->Op == S_SWITCH || S->Op == S_BRANCH) && S->A->Size == 4 && S->A->Op != N_VREG) {
            S->A = Before (&I, S->A);
        }
        for (J = 0; S->Op == S_CALL && J < S->Count; ++J) {
            S->Arg[J] = Lower (&I, Copy (S->Arg[J]), 0);
        }
    }
}

/*****************************************************************************/
/*                                  places                                   */
/*****************************************************************************/

static unsigned* Inter;                 /* which registers live at the same time */
static unsigned* InterOf;               /* .. of themselves, without the places they share */
static int Words;

static void Together (int A, int B)
{
    if (A != B) {
        BIT_SET (Inter + A * Words, B);
        BIT_SET (Inter + B * Words, A);
    }
}

static int* CopyA;                      /* the copies: v = w */
static int* CopyB;
static int Copies;

static void ApartFrom (int R, const Node* N)
/* A long's low word is stored before the rest of the tree is read: not over a register that the tree uses */
{
    if (N) {
        if (N->Op == N_VREG) {
            Together (R, N->R);
        }
        ApartFrom (R, N->A);
        ApartFrom (R, N->B);
    }
}

static void AddWeights (const Node* N, int64_t W)
{
    if (N == 0) {
        return;
    }
    if (N->Op == N_VREG) {
        F->V[N->R].Weight += W;
    }
    AddWeights (N->A, W);
    AddWeights (N->B, W);
}

static void Analyze (void)
{
    int B, I, J, R;
    unsigned* Held;                     /* what is needed behind setjmp: all code may run between its two returns */
    for (I = 0; I < F->VCount; ++I) {
        F->V[I].Weight = 0;
        F->V[I].Cross = F->V[I].Entry = 0;
    }
    N8_Liveness (F);
    Words = (F->VCount + 31) / 32 + 1;
    xfree (CopyA);
    xfree (CopyB);
    CopyA = xmalloc ((F->StCount + 1) * sizeof (int));
    CopyB = xmalloc ((F->StCount + 1) * sizeof (int));
    Copies = 0;
    for (I = 0; I < F->StCount; ++I) {
        const Stmt* S = F->St[I];
        if (S->Op == S_ASSIGN && S->A->Op == N_VREG && F->V[S->R].Size == F->V[S->A->R].Size) {
            CopyA[Copies] = S->R;
            CopyB[Copies++] = S->A->R;
        }
    }
    Held = xmalloc (Words * 4);
    memset (Held, F->SetJmp && !N8_Byte ? 0xFF : 0, Words * 4);
    xfree (Inter);
    Inter = xmalloc (F->VCount * Words * 4 + 4);
    memset (Inter, 0, F->VCount * Words * 4 + 4);
    for (B = 0; B < N8_BlockCount; ++B) {
        const Block* K = &N8_Blocks[B];
        unsigned* Live = xmalloc (Words * 4);
        int64_t W = 1;
        for (I = 0; I < K->Depth && I < 5; ++I) {
            W *= 5;
        }
        memcpy (Live, K->Out, Words * 4);
        for (I = K->End - 1; I >= K->First; --I) {
            const Stmt* S = F->St[I];
            int Cross = 0;
            if (S->R >= 0) {
                F->V[S->R].Weight += W;
                for (R = 0; R < F->VCount; ++R) {
                    if (BIT_GET (Live, R) && !(S->Op == S_ASSIGN && S->A->Op == N_VREG && S->A->R == R)) {      /* (a copy is the same) */
                        Together (S->R, R);
                    }
                }
                BIT_CLR (Live, S->R);
                if (S->Op == S_ASSIGN && F->V[S->R].Size == 4) {
                    ApartFrom (S->R, S->A);
                }
            }
            if (F->SetJmp && N8_StIsSetjmp (S)) {
                for (J = 0; J < Words; ++J) {
                    Held[J] |= Live[J];
                }
            }
            if (S->Op == S_CALL || S->Op == S_ASM) {
                Cross = CROSS_CALL;
                if (F->Rec != REC_NO && N8_ProgReenters (F, S)) {
                    Cross |= CROSS_REENTER;
                }
            } else if (S->Op == S_ASSIGN && S->A->Size == 4 && N8_IsRoutine (F, S->A) && !(N8_Byte && N8_Paired (F, I))) {
                Cross = CROSS_CALL;
            }
            if (Cross) {
                for (R = 0; R < F->VCount; ++R) {
                    if (BIT_GET (Live, R)) {
                        F->V[R].Cross |= Cross;
                    }
                }
            }
            N8_StNoteUses (S, Live, 0);
            AddWeights (S->A, W);
            AddWeights (S->B, W);
            for (J = 0; S->Op == S_CALL && J < S->Count; ++J) {
                AddWeights (S->Arg[J], W);
            }
        }
        if (B == 0) {                                   /* the parameters are there at the entry */
            for (I = 0; I < F->VCount; ++I) {
                for (J = 0; J < I; ++J) {
                    if (BIT_GET (Live, I) && BIT_GET (Live, J)) {
                        Together (I, J);
                    }
                }
                if (BIT_GET (Live, I)) {
                    F->V[I].Entry = 1;
                    F->V[I].Weight += F->V[I].Param ? 1 : 0;
                }
            }
        }
        xfree (Live);
    }
    for (R = 0; R < F->VCount && F->SetJmp; ++R) {      /* nothing shares a place with it, and it lives over the calls */
        if (BIT_GET (Held, R)) {
            F->V[R].Cross = F->Rec == REC_NO ? CROSS_CALL : CROSS_CALL | CROSS_REENTER;
            for (I = 0; I < F->VCount; ++I) {
                Together (R, I);
            }
        }
    }
    xfree (Held);
}

static int PlaceFrom (int R)
/* The variable whose place it gets: its own one or that of its twin */
{
    return F->V[R].Twin && F->V[R].Stay ? F->V[R].Twin - 1 : R;
}

static int Overlap (int R, int OnStack, int Loc)
/* Does a place collide with that of a register living at the same time? 0: no, else no place in front of the result is free */
{
    int I, From = Loc;
    for (I = 0; I < F->VCount; ++I) {
        const VReg* V = &F->V[I];
        if (V->Loc >= 0 && V->Loc < LOC_REG && V->OnStack == OnStack && BIT_GET (Inter + R * Words, I) &&
            Loc < V->Loc + N8_ROOM (V) && V->Loc < Loc + N8_ROOM (&F->V[R])) {
            Loc = V->Loc + N8_ROOM (V);
        }
    }
    if (Loc != From) {
        return Loc;
    }
    for (I = 0; I < Copies; ++I) {              /* a copy may have the same place, but not a part of it */
        int A = PlaceFrom (CopyA[I]), B = PlaceFrom (CopyB[I]);
        int P = A == R ? B : B == R ? A : R;
        const VReg* V = &F->V[P];
        if (P != R && V->Loc >= 0 && V->Loc < LOC_REG && V->OnStack == OnStack && V->Loc != Loc &&
            Loc < V->Loc + N8_ROOM (V) && V->Loc < Loc + N8_ROOM (&F->V[R])) {
            return Loc + 1;
        }
    }
    return 0;
}

static int Find (int R, int Kind, int From, int To)
/* Look for a free place there */
{
    int L, Next = 0, Room = N8_ROOM (&F->V[R]);
    if (N8_Byte && Kind == LOC_SCRATCH && From < 2) {
        From = 2;                       /* (sreg is for arguments and results) */
    }
    for (L = From; L + Room <= To; L += N8_Byte ? 1 : 2) {
        if (Kind + L < Next || (Kind == LOC_SCRATCH && Room == 4 && (L & 3) != 2)) {
            continue;                   /* (not across the borders of the routines' operands) */
        }
        Next = Overlap (R, 0, Kind + L);
        if (Next == 0) {
            F->V[R].Loc = Kind + L;
            return 1;
        }
    }
    return 0;
}

static int ByWeight (const void* A, const void* B)
{
    const VReg* X = &F->V[*(const int*) A];
    const VReg* Y = &F->V[*(const int*) B];
    int64_t D = (Y->Weight + Y->Guest) * 4 / N8_ROOM (Y) - (X->Weight + X->Guest) * 4 / N8_ROOM (X);
    return D > 0 ? 1 : D < 0 ? -1 : *(const int*) A - *(const int*) B;
}

static int InSlot (const Sym8* S)
/* Does the parameter stay where the caller has put it? */
{
    return S->Param && F->Slots && S->Off >= F->LastSize && F->Rec != REC_CALLS;
}

static int OnStackOnly (const VReg* V)
{
    if (V->Static) {
        return 0;                       /* the user says it */
    }
    return V->IsTwin == TWIN_STACK || F->Rec == REC_ANYTIME || (V->Cross & CROSS_REENTER) != 0;
}

static void Bytes (void)
/* 8-bit CPUs: how many bytes does the value of each variable need? */
{
    typedef struct { int64_t Min, Max; int LowOnly; } Need;
    Need* Needs = xmalloc ((F->VCount + 1) * sizeof (Need));
    int I;
    for (I = 0; I < F->VCount; ++I) {
        Needs[I].Min = F->V[I].Min;
        Needs[I].Max = F->V[I].Max;
        Needs[I].LowOnly = F->V[I].LowOnly;
    }
    for (I = 0; I < F->VCount; ++I) {           /* a twin has the place of all the variables that it is a copy of */
        if (F->V[I].Twin) {
            Need* T = &Needs[F->V[I].Twin - 1];
            T->Min = T->Min < Needs[I].Min ? T->Min : Needs[I].Min;
            T->Max = T->Max > Needs[I].Max ? T->Max : Needs[I].Max;
            T->LowOnly = T->LowOnly && Needs[I].LowOnly;
        }
    }
    for (I = 0; I < F->VCount; ++I) {
        VReg* V = &F->V[I];
        const Need* T = &Needs[V->Twin ? V->Twin - 1 : I];
        int64_t Min = T->Min, Max = T->Max;
        V->Signed = 0;
        if (F->SetJmp) {
            V->Bytes = V->Narrow ? 1 : V->Size;
            V->Signed = V->Narrow && !V->Uns;
        } else if (T->LowOnly || (Min >= 0 && Max <= 0xFF)) {
            V->Bytes = 1;
        } else if (Min >= -0x80 && Max <= 0x7F) {
            V->Bytes = V->Signed = 1;
        } else if (Min >= 0 && Max <= 0xFFFF) {
            V->Bytes = 2;
        } else if (Min >= -0x8000 && Max <= 0x7FFF) {
            V->Bytes = 2;
            V->Signed = 1;
        } else {
            V->Bytes = V->Size;
        }
    }
    xfree (Needs);
}

void N8_Lower (Fn* Func, int MaxTemps)
{
    F = Func;
    Limit = MaxTemps;
    LowerAll ();
    Analyze ();
    if (N8_Byte) {
        Bytes ();
    }
    xfree (InterOf);
    InterOf = xmalloc (F->VCount * Words * 4 + 4);
    memcpy (InterOf, Inter, F->VCount * Words * 4);
}

int N8_Candidate (const Fn* Func, int R, int Reg)
/* May the variable live in the register, with those that do already? */
{
    int I;
    const VReg* V = &Func->V[R];
    if ((N8_Byte ? V->Bytes != 1 : V->Size != 2) || V->Cross || V->Weight == 0 || V->Reg || V->IsTwin || (V->Param > Func->LastSize && Func->Slots) ||
        (V->Param > 1 && V->Param <= Func->LastSize) || (V->Static && V->Entry) || R == Func->VArgBase) {
        return 0;
    }
    for (I = 0; I < Func->VCount; ++I) {
        if (Func->V[I].Reg == Reg + 1 && BIT_GET (Inter + R * Words, I)) {
            return 0;
        }
    }
    return 1;
}

static int LikeCopy (int R)
/* The place of a variable that it is copied from or to, if it is possible */
{
    int I;
    for (I = 0; I < Copies; ++I) {
        int P = CopyA[I] == R ? CopyB[I] : CopyB[I] == R ? CopyA[I] : R;
        const VReg* V = &F->V[P];
        if (P != R && V->Loc >= 0 && V->Loc < LOC_REG && !V->OnStack && N8_ROOM (&F->V[R]) <= N8_ROOM (V) &&
            !Overlap (R, 0, V->Loc) && !OnStackOnly (&F->V[R]) &&
            !(LOC_KIND (V->Loc) == LOC_SCRATCH && F->V[R].Cross)) {
            F->V[R].Loc = V->Loc;
            return 1;
        }
    }
    return 0;
}

static int CopyCrosses (int R)
/* Is there a copy that cannot be in the scratch bytes? Then this one has no place there either, but the same one */
{
    int I;
    for (I = 0; I < Copies; ++I) {
        int P = CopyA[I] == R ? CopyB[I] : CopyB[I] == R ? CopyA[I] : R;
        if (P != R && F->V[P].Cross == CROSS_CALL && F->V[P].Reg == 0 && !BIT_GET (Inter + R * Words, P)) {
            return 1;
        }
    }
    return 0;
}

void N8_Places (Fn* Func)
{
    int I, N = 0;
    int* List;
    Sym8* S;
    int StackVars = 0, Memory = 0, AUsed = 0, ZFirst, ZTop, ATop, OwnFirst;
    int ParamStack;                     /* the parameters' distance from the function's own part of the stack */
    int RegFirst = 0, Far = 0;

    F = Func;
    F->OwnSize = 0;
    ParamStack = F->LastSize;
    memcpy (Inter, InterOf, F->VCount * Words * 4);
    for (I = 0; I < F->VCount; ++I) {
        const VReg* V = &F->V[I];
        int J;
        for (J = 0; V->Twin && V->Stay && J < F->VCount; ++J) {     /* what lives together with it cannot be where its copy is */
            if (BIT_GET (Inter + I * Words, J) && J != V->Twin - 1) {
                Together (V->Twin - 1, J);
            }
        }
    }
    List = xmalloc ((F->VCount + 1) * sizeof (int));

    /* arrays, structs and variables whose address is used */
    for (S = F->Locals; S; S = S->Next) {
        Sym8* T;
        int Again;
        if (!S->Taken) {
            S->Loc = -1;
            continue;
        }
        if (InSlot (S)) {
            S->OnStack = 0;
            S->Loc = F->PLoc + N8_ParamSlot (F, S->Off);
            continue;
        }
        if (S->Param && S->Off >= ParamStack && !F->Slots) {
            S->OnStack = 1;
            S->Loc = -2;                /* where the caller put it: N8_Places' end */
            continue;
        }
        S->OnStack = F->Rec != REC_NO && !S->Static;
        S->Loc = 0;
        do {                            /* sharing memory with those of other blocks */
            Again = 0;
            for (T = F->Locals; T != S; T = T->Next) {
                if (T->Taken && T->Loc >= 0 && !InSlot (T) && T->OnStack == S->OnStack && S->Loc < T->Loc + T->Size && T->Loc < S->Loc + S->Size &&
                    !(S->Off < T->Off + T->Size && T->Off < S->Off + S->Size)) {
                    S->Loc = T->Loc + T->Size;
                    Again = 1;
                }
            }
        } while (Again);
        if (S->Loc + S->Size > *(S->OnStack ? &StackVars : &Memory)) {
            *(S->OnStack ? &StackVars : &Memory) = S->Loc + S->Size;
        }
    }
    F->StackFrame = StackVars = (StackVars + 1) & ~1;
    Memory = (Memory + 1) & ~1;
    if (Memory) {
        int Base = LOC_OWN;
        if (F->Rec == REC_NO && Memory <= F->ASize - F->AFirst) {
            Base = LOC_ABS + F->ABase + F->AFirst;
            AUsed = Memory;
        } else {
            F->OwnSize = Memory;
        }
        for (S = F->Locals; S; S = S->Next) {
            if (S->Taken && S->Loc >= 0 && !S->OnStack && !InSlot (S)) {
                S->Loc += Base;
            }
        }
    }

    /* registers. (With 8 bits only the first 256 bytes of the C stack are easy to reach: they come before the arrays there) */
    if (N8_Byte) {
        Far = F->StackFrame + F->ParamSize > 100;
        F->StackFrame = 0;
    } else {
        RegFirst = StackVars;
    }
    OwnFirst = F->OwnSize;
    for (I = 0; I < F->VCount; ++I) {
        F->V[I].Guest = 0;
    }
    for (I = 0; I < F->VCount; ++I) {
        if (F->V[I].Twin && F->V[I].Stay) {
            F->V[F->V[I].Twin - 1].Guest += F->V[I].Weight;
        }
    }
    for (I = 0; I < F->VCount; ++I) {
        VReg* V = &F->V[I];
        V->Loc = -1;
        V->OnStack = 0;
        if (V->Twin && V->Stay) {
            continue;                   /* below */
        } else if (V->Reg) {
            V->Loc = LOC_REG + V->Reg - 1;
        } else if (V->Param > F->LastSize && F->Slots && !(F->Rec == REC_CALLS && OnStackOnly (V))) {
            V->Loc = F->PLoc + N8_ParamSlot (F, V->Param - 1);
        } else if (V->Param && !F->Slots && OnStackOnly (V) && (V->Cross || V->Weight <= 2) && !V->Narrow && V->Param - 1 >= ParamStack && !Far) {
            V->OnStack = 1;
            V->Loc = 0x8000 + V->Param - 1 - ParamStack;
        } else if (V->Weight || V->Guest) {
            List[N++] = I;
        }
    }
    qsort (List, N, sizeof (int), ByWeight);
    ZFirst = F->ZBase;
    for (I = 0; F->Slots && F->Rec == REC_CALLS && I < F->VCount; ++I) {
        if (F->V[I].Param > F->LastSize && F->V[I].Entry && F->V[I].Loc < 0) {
            ZFirst = F->ZBase + F->PSize;       /* (the entry code copies it from there) */
        }
    }
    if (F->Slots && LOC_KIND (F->PLoc) == LOC_ZP) {
        for (S = F->Locals; S; S = S->Next) {
            if (S->Param && S->Taken) {
                ZFirst = F->ZBase + F->PSize;
            }
        }
    }
    ZTop = F->ZBase + F->ZSize;
    ATop = F->ABase + F->ASize;
    for (I = 0; I < N; ++I) {
        int R = List[I];
        VReg* V = &F->V[R];
        if (LikeCopy (R)) {
            continue;
        }
        if (!V->Cross && !(F->Rec != REC_ANYTIME && CopyCrosses (R)) && Find (R, LOC_SCRATCH, 0, SCRATCH_VARS)) {
            continue;
        }
        if (OnStackOnly (V)) {
            int L = RegFirst, Next;
            while ((Next = Overlap (R, 1, L)) != 0) {
                for (; L < Next; L += N8_Byte ? 1 : 2) {
                }
            }
            V->OnStack = 1;
            V->Loc = L;
            if (L + N8_ROOM (V) > F->StackFrame) {
                F->StackFrame = L + N8_ROOM (V);
            }
            continue;
        }
        if (F->Rec != REC_ANYTIME && (V->Cross & CROSS_REENTER) == 0) {
            if (Find (R, LOC_ZP, ZFirst, ZTop) || Find (R, LOC_ABS, F->ABase + F->AFirst + AUsed, ATop)) {
                continue;
            }
        }
        Find (R, LOC_OWN, OwnFirst, OwnFirst + 0x4000);
        if (LOC_OFFS (V->Loc) + N8_ROOM (V) > F->OwnSize) {
            F->OwnSize = LOC_OFFS (V->Loc) + N8_ROOM (V);
        }
    }

    for (I = 0; I < F->VCount; ++I) {
        VReg* V = &F->V[I];
        if (V->Twin && V->Stay && V->Weight) {
            V->OnStack = F->V[V->Twin - 1].OnStack;
            V->Loc = F->V[V->Twin - 1].Loc;
        }
    }

    if (N8_Byte) {
        for (S = F->Locals; S; S = S->Next) {
            if (S->Taken && S->OnStack && S->Loc >= 0) {
                S->Loc += F->StackFrame;
            }
        }
        F->StackFrame += StackVars;
    }

    /* the parameters' places on the stack are behind the function's own ones */
    for (I = 0; I < F->VCount; ++I) {
        VReg* V = &F->V[I];
        if (V->OnStack && V->Loc >= 0x8000) {
            V->Loc += F->StackFrame - 0x8000;
        }
    }
    for (S = F->Locals; S; S = S->Next) {
        if (S->Taken && S->Loc == -2) {
            S->Loc = F->StackFrame + S->Off - ParamStack;
        }
    }

    /* what it would like to have in the frames of the whole program */
    F->ZNeed = F->Slots && LOC_KIND (F->PLoc) == LOC_ZP ? F->PSize : 0;
    for (I = 0; I < F->VCount; ++I) {
        const VReg* V = &F->V[I];
        if (V->Loc >= 0 && !V->OnStack && LOC_KIND (V->Loc) == LOC_ZP && LOC_OFFS (V->Loc) + N8_ROOM (V) - F->ZBase > F->ZNeed) {
            F->ZNeed = LOC_OFFS (V->Loc) + N8_ROOM (V) - F->ZBase;
        }
    }
    F->ANeed = AUsed;
    if (F->OwnSize && F->OwnLabel == 0) {
        F->OwnLabel = GetLocalDataLabel ();
    }
    xfree (List);
}
