/*****************************************************************************/
/*                                                                           */
/*                                 n816div.c                                 */
/*                                                                           */
/*            65816 code generator: multiplications and divisions            */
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



/* n816div.c - 65816 code generator, part 2e: multiplications and divisions, when nothing else changes the trees any more: a / b and
** a % b of the same numbers become one division, the division of a small number by a constant a multiplication, and what has only
** 8 bits is marked for the short routines. See n816.h
*/

#include <stdlib.h>
#include <string.h>

/* common */
#include "xmalloc.h"

/* cc65 */
#include "codeseg.h"
#include "n816.h"
#include "segments.h"

static Fn* F;                           /* the function in work */

/*****************************************************************************/
/*                             a / b and a % b                               */
/*****************************************************************************/

static int HowOften (const Node* N, const Node* What)
{
    return N == 0 ? 0 : N8_SameTree (N, What) ? 1 : HowOften (N->A, What) + HowOften (N->B, What);
}

static int StHowOften (const Stmt* S, const Node* What)
{
    int J, Count = HowOften (S->A, What) + HowOften (S->B, What);
    for (J = 0; S->Op == S_CALL && J < S->Count; ++J) {
        Count += HowOften (S->Arg[J], What);
    }
    return Count;
}

static Node* Instead (Node* N, const Node* What, Node* By)
/* The tree with another value in the places of that one */
{
    Node* M;
    if (HowOften (N, What) == 0) {
        return N;
    }
    if (N8_SameTree (N, What)) {
        return By;
    }
    M = xmalloc (sizeof (Node));
    *M = *N;
    M->A = Instead (N->A, What, By);
    M->B = Instead (N->B, What, By);
    return M;
}

static void StInstead (Stmt* S, const Node* What, Node* By)
{
    int J;
    S->A = Instead (S->A, What, By);
    S->B = Instead (S->B, What, By);
    for (J = 0; S->Op == S_CALL && J < S->Count; ++J) {
        S->Arg[J] = Instead (S->Arg[J], What, By);
    }
}

static int Ends (const Stmt* S)
{
    return S->Op == S_LABEL || S->Op == S_JUMP || S->Op == S_BRANCH || S->Op == S_SWITCH || S->Op == S_RET || S->Op == S_ASM;
}

static Node* Assigned (int At, Node* N)
/* The value to a new register, in front of the statement */
{
    Stmt* S = N8_NewStmt (S_ASSIGN);
    VReg* V;
    S->R = N8_NewReg (F, N->Size);
    S->A = N;
    V = &F->V[S->R];
    N8_Range (N, &V->Min, &V->Max);
    V->Least = V->Min;
    V->Most = V->Max;
    N8_InsertStmt (F, At, S);
    return N8_Reg (F, S->R);
}

static int Join (int I, const Node* N)
/* Look for divisions in the tree, a part of statement I, whose other result, or the same one, is needed too while the two numbers are
** still the same. Returns the number of the new statements in front of I */
{
    Node* D;
    Node* M;
    Node* A;
    Node* B;
    int J, End, Divs = 0, Mods = 0, New = 0;
    if (N == 0) {
        return 0;
    }
    if ((J = Join (I, N->A)) != 0 || (J = Join (I, N->B)) != 0) {
        return J;
    }
    if (N->Op < N_DIV || N->Op > N_UMOD || N->Size < 2 || N8_HasLoad (N, 1) || (N->Size == 4 && (N->Op == N_DIV || N->Op == N_MOD))) {
        return 0;
    }
    D = N8_Node (N->Op == N_DIV || N->Op == N_MOD ? N_DIV : N_UDIV, N->Size, N->A, N->B);
    M = N8_Node (D->Op == N_DIV ? N_MOD : N_UMOD, N->Size, N->A, N->B);
    if (!N8_IsRoutine (F, D) || !N8_IsRoutine (F, M)) {
        return 0;
    }
    for (End = I; End < F->StCount; ++End) {
        const Stmt* S = F->St[End];
        if (S->Op == S_LABEL && End > I) {
            break;
        }
        Divs += StHowOften (S, D);
        Mods += StHowOften (S, M);
        if (Ends (S) || N8_Changes (S, N)) {
            ++End;
            break;
        }
    }
    if (Divs + Mods < 2) {
        return 0;
    }
    A = N->A;
    B = N->B;
    if (A->Op != N_VREG && A->Op != N_CONST) {          /* (both statements shall have the same simple operands) */
        A = Assigned (I + New++, A);
    }
    if (B->Op != N_VREG && B->Op != N_CONST) {
        B = Assigned (I + New++, B);
    }
    if (Divs) {
        Node* Q = Assigned (I + New++, N8_Node (D->Op, D->Size, A, B));
        for (J = I + New; J < End + New; ++J) {
            StInstead (F->St[J], D, Q);
        }
    }
    if (Mods) {
        Node* R = Assigned (I + New++, N8_Node (M->Op, M->Size, A, B));
        for (J = I + New; J < End + New; ++J) {
            StInstead (F->St[J], M, R);
        }
    }
    return New;
}

/*****************************************************************************/
/*                               small numbers                               */
/*****************************************************************************/

static Node* Reciprocal (Node* N, int64_t Max)
/* A number from 0 to Max / C is the same as number * M >> S. 0: there is no short way */
{
    int64_t C = N->B->V, M, X;
    int S, Best = IS_FAST (F) ? 32 : 22, BestS = 0;
    int64_t BestM = 0;
    for (S = 1; S < 16; ++S) {
        M = ((INT64_C (1) << S) + C - 1) / C;
        if (M * Max > 65535) {
            break;
        }
        for (X = 0; X <= Max && X * M >> S == X / C; ++X) {
        }
        if (X > Max) {
            int Size = N8_MulSize (M) + (S >= 8 ? S - 4 : S);
            if (Size < Best) {
                Best = Size;
                BestM = M;
                BestS = S;
            }
        }
    }
    return BestM ? N8_Simplify (N8_Node (N_SHR, 2, N8_Node (N_MUL, 2, N->A, N8_Const (BestM, 2)), N8_Const (BestS, 2))) : 0;
}

int N8_Paired (const Fn* F, int I)
/* Is the statement a / b, and the next one a % b? One routine does both */
{
    const Node* N = F->St[I]->A;
    const Node* M;
    if (F->St[I]->Op != S_ASSIGN || (N->Op != N_UDIV && !(N8_Byte && N->Op == N_DIV && N->Size == 2)) || I + 1 == F->StCount || F->St[I + 1]->Op != S_ASSIGN) {
        return 0;
    }
    M = F->St[I + 1]->A;
    return M->Op == (N->Op == N_DIV ? N_MOD : N_UMOD) && M->Size == N->Size && N8_SameTree (N->A, M->A) && N8_SameTree (N->B, M->B);
}

static Node* Shorter (const Node* Tree, int Pair)
/* A new tree: several statements may have the same one (n816unr.c), and the ranges are those of this place */
{
    int64_t AMin, AMax, BMin, BMax;
    Node* N;
    if (Tree == 0) {
        return 0;
    }
    N = xmalloc (sizeof (Node));
    *N = *Tree;
    N->A = Shorter (N->A, 0);
    N->B = Shorter (N->B, 0);
    if (N->Size != 2 || (N->Op != N_MUL && N->Op != N_UDIV && N->Op != N_UMOD) || !N8_IsRoutine (F, N) || IS_SMALL (F)) {
        return N;
    }
    N8_Range (N->A, &AMin, &AMax);
    N8_Range (N->B, &BMin, &BMax);
    if (AMin < 0 || BMin < 0 || BMax > 255) {
        return N;
    }
    if (N->Op == N_MUL) {
        N->Short = AMax <= 255;
        return N;
    }
    N->Short = AMax <= 255 || (N->B->Op == N_CONST && AMax < 256 * BMin);       /* (the quotient has only 8 bits) */
    if (!Pair && AMax <= 1023 && N->B->Op == N_CONST && BMin > 0 && N->Op == N_UDIV) {
        Node* M = Reciprocal (N, AMax);
        if (M) {
            return M;
        }
    }
    return N;
}

void N8_Divisions (Fn* Func)
{
    int B, I, J, New, Count;
    int64_t* All;
    F = Func;
    for (I = 0; I < F->StCount; ++I) {
        Stmt* S = F->St[I];
        do {
            New = Join (I, S->A);
            if (New == 0) {
                New = Join (I, S->B);
            }
            for (J = 0; S->Op == S_CALL && J < S->Count && New == 0; ++J) {
                New = Join (I, S->Arg[J]);
            }
            I += New;
        } while (New);
    }
    if (N8_Byte) {                      /* (the choice of the routine comes with the code) */
        return;
    }
    N8_Liveness (F);
    N8_FlowRanges (F);
    Count = F->VCount;
    All = xmalloc ((2 * Count + 1) * sizeof (int64_t));
    for (I = 0; I < Count; ++I) {
        All[2 * I] = F->V[I].Min;
        All[2 * I + 1] = F->V[I].Max;
    }
    for (B = 0; B < N8_BlockCount; ++B) {
        N8_RangesAt (B);
        for (I = N8_Blocks[B].First; I < N8_Blocks[B].End; ++I) {
            Stmt* S = F->St[I];
            S->A = Shorter (S->A, N8_Paired (F, I));
            S->B = Shorter (S->B, 0);
            for (J = 0; S->Op == S_CALL && J < S->Count; ++J) {
                S->Arg[J] = Shorter (S->Arg[J], 0);
            }
            N8_RangesAfter (S);
        }
    }
    for (I = 0; I < Count; ++I) {
        F->V[I].Min = All[2 * I];
        F->V[I].Max = All[2 * I + 1];
    }
    xfree (All);
}
