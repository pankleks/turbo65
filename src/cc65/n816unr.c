/*****************************************************************************/
/*                                                                           */
/*                                 n816unr.c                                 */
/*                                                                           */
/*                  65816 code generator: loops written out                  */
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



/* n816unr.c - 65816 code generator, part 2c: loops with a known number of rounds, written out: all rounds, or some of them so that
** the loop runs less often. Only with a --codesize (or #pragma codesize) that allows more code for more speed. See n816.h
*/

#include <stdlib.h>
#include <string.h>

/* common */
#include "xmalloc.h"

/* cc65 */
#include "codeseg.h"
#include "n816.h"
#include "segments.h"

#define ROUNDS_MAX      256             /* a loop with more is left as it is */
#define COUNTERS        4               /* of one loop */

static Fn* F;                           /* the function in work */

typedef struct {
    int             R;                  /* the register */
    int64_t            At[ROUNDS_MAX + 1]; /* its value at the beginning of each round */
    int64_t            Step;               /* .. if it always changes by the same */
    int             Even;
} Counter;

static Counter  C[COUNTERS];
static int      CCount;
static int      First, Last;            /* the loop: statements First (its label) to Last (the branch back) */
static int      Tail;                   /* from here on straight to Last, in every round */
static int      Rounds;

/*****************************************************************************/
/*                          what the loop is like                            */
/*****************************************************************************/

static int Weigh (const Node* N)
{
    if (N == 0) {
        return 0;
    }
    return (N->Op != N_CONST && N->Op != N_ADDR && N->Op != N_VREG && N->Op != N_EXT && N->Op != N_LO) + Weigh (N->A) + Weigh (N->B);
}

#define SHORT_BODY      12              /* 8-bit CPUs: a longer loop gains nearly nothing, its counter costs only some cycles */

static int WeightOf (const Stmt* S)
/* About how much code it is */
{
    int I, Sum = Weigh (S->A) + Weigh (S->B);
    for (I = 0; S->Op == S_CALL && I < S->Count; ++I) {
        Sum += 1 + Weigh (S->Arg[I]);
    }
    return Sum + (S->Op == S_SWITCH ? S->Count + 4 : S->Op != S_LABEL && S->Op != S_NOP);
}

static int RefersTo (const Stmt* S, int L)
{
    int I;
    if ((S->Op == S_JUMP || S->Op == S_BRANCH || S->Op == S_SWITCH) && S->L == L) {
        return 1;
    }
    for (I = 0; S->Op == S_SWITCH && I < S->Count; ++I) {
        if (S->CaseL[I] == L) {
            return 1;
        }
    }
    return 0;
}

static int LabelIn (int L)
/* Is the label in the loop? */
{
    int I;
    for (I = First; I <= Last; ++I) {
        if (F->St[I]->Op == S_LABEL && F->St[I]->L == L) {
            return 1;
        }
    }
    return 0;
}

static int OneWayIn (void)
/* Only over its beginning, and only the branch at its end goes back; no loop in it */
{
    int I, J;
    if (N8_WaysIn (F, First, Last) != 1) {
        return 0;
    }
    for (I = First; I < Last; ++I) {
        for (J = First; J < I; ++J) {
            if (F->St[J]->Op == S_LABEL && RefersTo (F->St[I], F->St[J]->L)) {
                return 0;
            }
        }
    }
    return 1;
}

static int Leaves (void)
/* Can it end by a jump from its middle? */
{
    int I, J;
    for (I = First; I < Last; ++I) {
        const Stmt* S = F->St[I];
        if ((S->Op == S_JUMP || S->Op == S_BRANCH) && !LabelIn (S->L)) {
            return 1;
        }
        if (S->Op == S_SWITCH) {
            for (J = 0; J < S->Count; ++J) {
                if (!LabelIn (S->CaseL[J])) {
                    return 1;
                }
            }
            if (!LabelIn (S->L)) {
                return 1;
            }
        }
    }
    return 0;
}

static int StartValue (int R, int64_t* V)
/* The number that the register holds when the loop begins */
{
    int I;
    for (I = First - 1; I >= 0; --I) {
        const Stmt* S = F->St[I];
        if (S->R == R) {
            *V = S->A ? S->A->V : 0;
            return S->Op == S_ASSIGN && S->A->Op == N_CONST;
        }
        if (S->Op == S_LABEL || S->Op == S_JUMP || S->Op == S_RET || S->Op == S_SWITCH || S->Op == S_ASM) {
            return 0;
        }
    }
    return 0;
}

static void FindCounters (void)
/* The registers that begin with a number and change only in the tail */
{
    int I, J, K;
    CCount = 0;
    for (Tail = Last; Tail - 1 > First && F->St[Tail - 1]->Op != S_LABEL && F->St[Tail - 1]->Op != S_BRANCH && F->St[Tail - 1]->Op != S_JUMP &&
         F->St[Tail - 1]->Op != S_SWITCH && F->St[Tail - 1]->Op != S_RET; --Tail) {
    }
    for (I = Tail; I < Last && CCount < COUNTERS; ++I) {
        int R = F->St[I]->R;
        int64_t V;
        if (F->St[I]->Op != S_ASSIGN || R < 0 || F->V[R].Size != 2 || !StartValue (R, &V)) {
            continue;
        }
        for (J = First; J < Tail && F->St[J]->R != R; ++J) {
        }
        for (K = 0; K < CCount && C[K].R != R; ++K) {
        }
        if (J == Tail && K == CCount) {
            C[CCount].R = R;
            C[CCount++].At[0] = V;
        }
    }
}

static Node* With (Node* N, const int64_t* V, const int* Known)
/* The tree with numbers instead of the counters */
{
    int K;
    for (K = 0; K < CCount; ++K) {
        if (Known[K] && N && N8_Uses (N, C[K].R)) {
            N = N8_Simplify (N8_Replace (N, C[K].R, N8_Const (V[K], 2)));
        }
    }
    return N;
}

static int Simulate (void)
/* Do the counters' statements round by round, until the branch does not go back. 0: that cannot be told */
{
    int64_t V[COUNTERS];
    int Known[COUNTERS];
    int I, K, N;
    for (N = 0; N < ROUNDS_MAX; ++N) {
        /* values of other registers that the tail computes from the counters, for the condition */
        int Temp[8], Temps = 0;
        Node* Value[8];
        Node* Cond;
        for (K = 0; K < CCount; ++K) {
            V[K] = C[K].At[N];
            Known[K] = 1;
        }
        for (I = Tail; I < Last; ++I) {
            const Stmt* S = F->St[I];
            Node* X;
            if (S->R < 0) {
                continue;
            }
            X = S->Op == S_ASSIGN ? With (S->A, V, Known) : 0;
            for (K = 0; K < Temps; ++K) {
                if (X && N8_Uses (X, Temp[K])) {
                    X = Value[K] ? N8_Simplify (N8_Replace (X, Temp[K], Value[K])) : 0;
                }
            }
            if (X && X->Op != N_CONST) {
                X = 0;
            }
            for (K = 0; K < CCount && C[K].R != S->R; ++K) {
            }
            if (K < CCount) {
                if (X == 0) {
                    return 0;
                }
                V[K] = X->V;
                continue;
            }
            for (K = 0; K < Temps && Temp[K] != S->R; ++K) {
            }
            if (K == Temps) {
                if (Temps == 8) {
                    return 0;
                }
                Temp[Temps++] = S->R;
            }
            Value[K] = X;
        }
        Cond = With (F->St[Last]->A, V, Known);
        for (K = 0; K < Temps; ++K) {
            if (N8_Uses (Cond, Temp[K])) {
                if (Value[K] == 0) {
                    return 0;
                }
                Cond = N8_Simplify (N8_Replace (Cond, Temp[K], Value[K]));
            }
        }
        if (Cond->Op != N_CONST) {
            return 0;
        }
        for (K = 0; K < CCount; ++K) {
            C[K].At[N + 1] = V[K];
        }
        if ((Cond->V != 0) != (F->St[Last]->Sense != 0)) {
            Rounds = N + 1;
            for (K = 0; K < CCount; ++K) {
                C[K].Step = C[K].At[1] - C[K].At[0];
                C[K].Even = 1;
                for (I = 0; I < Rounds; ++I) {
                    C[K].Even &= ((C[K].At[I + 1] - C[K].At[I] - C[K].Step) & 0xFFFF) == 0;
                }
            }
            return 1;
        }
    }
    return 0;
}

/*****************************************************************************/
/*                                writing it out                             */
/*****************************************************************************/

static Stmt**   New;
static int      NewCount;

static Stmt* CopyOf (const Stmt* S, const int* From, const int* To, int Labels)
{
    int I, J;
    Stmt* T = N8_NewStmt (S->Op);
    *T = *S;
    if (S->Op == S_CALL && S->Count > 0) {
        T->Arg = xmalloc (S->Count * sizeof (Node*));
        memcpy (T->Arg, S->Arg, S->Count * sizeof (Node*));
    }
    if (S->Op == S_SWITCH) {
        T->CaseL = xmalloc ((S->Count + 1) * sizeof (int));
        memcpy (T->CaseL, S->CaseL, S->Count * sizeof (int));
    }
    if (S->Op == S_LABEL || S->Op == S_JUMP || S->Op == S_BRANCH || S->Op == S_SWITCH) {
        for (I = 0; I < Labels && From[I] != S->L; ++I) {
        }
        if (I < Labels) {
            T->L = To[I];
        }
        for (J = 0; S->Op == S_SWITCH && J < S->Count; ++J) {
            for (I = 0; I < Labels && From[I] != S->CaseL[J]; ++I) {
            }
            if (I < Labels) {
                T->CaseL[J] = To[I];
            }
        }
    }
    return T;
}

static void Instead (Stmt* S, int R, Node* By)
{
    int J;
    if (S->A && N8_Uses (S->A, R)) { S->A = N8_Simplify (N8_Replace (S->A, R, By)); }
    if (S->B && N8_Uses (S->B, R)) { S->B = N8_Simplify (N8_Replace (S->B, R, By)); }
    for (J = 0; S->Op == S_CALL && J < S->Count; ++J) {
        if (N8_Uses (S->Arg[J], R)) {
            S->Arg[J] = N8_Simplify (N8_Replace (S->Arg[J], R, By));
        }
    }
}

static void WriteOut (int Times)
/* The rounds one behind the other: Times = Rounds: that is all; less: and the branch back */
{
    int I, J, K, Labels = 0;
    int All = Times == Rounds;
    int* From = xmalloc ((Last - First + 1) * sizeof (int));
    int* To = xmalloc ((Last - First + 1) * sizeof (int));
    New = xmalloc ((F->StCount + (Last - First + 1) * Times + 1) * sizeof (Stmt*));
    NewCount = 0;
    for (I = First; I <= Last; ++I) {
        if (F->St[I]->Op == S_LABEL) {
            From[Labels++] = F->St[I]->L;
        }
    }
    for (I = 0; I < First; ++I) {
        New[NewCount++] = F->St[I];
    }
    if (!All) {
        New[NewCount++] = F->St[First];                 /* (its label: the branch at the end goes there) */
    }
    for (J = 0; J < Times; ++J) {
        int Changed[COUNTERS];
        memset (Changed, 0, sizeof (Changed));
        for (I = 0; I < Labels; ++I) {
            To[I] = N8_NewLabel ();
        }
        for (I = First; I <= Last; ++I) {
            Stmt* S;
            if (I == Last) {
                if (!All && J == Times - 1) {
                    S = CopyOf (F->St[I], 0, 0, 0);
                    New[NewCount++] = S;
                }
                break;
            }
            S = CopyOf (F->St[I], From, To, Labels);
            for (K = 0; K < CCount && C[K].R != S->R; ++K) {
            }
            if (K < CCount) {
                Changed[K] = 1;
                if (All) {
                    S->A = N8_Const (C[K].At[J + 1], 2);
                } else if (J == Times - 1) {
                    S->A = N8_Simplify (N8_Node (N_ADD, 2, N8_Reg (F, S->R), N8_Const (C[K].Step * Times, 2)));
                } else {
                    continue;
                }
                New[NewCount++] = S;
                continue;
            }
            for (K = 0; K < CCount; ++K) {
                if (All) {
                    Instead (S, C[K].R, N8_Const (C[K].At[J + Changed[K]], 2));
                } else if (J + Changed[K] > 0 && !(J == Times - 1 && Changed[K])) {
                    Instead (S, C[K].R, N8_Simplify (N8_Node (N_ADD, 2, N8_Reg (F, C[K].R), N8_Const (C[K].Step * (J + Changed[K]), 2))));
                }
            }
            New[NewCount++] = S;
        }
    }
    for (I = Last + 1; I < F->StCount; ++I) {
        New[NewCount++] = F->St[I];
    }
    xfree (From);
    xfree (To);
    xfree (F->St);
    F->St = New;
    F->StMax = NewCount + 1;
    F->StCount = NewCount;
}

static int OnlyOnce (void)
/* Has every counter only one statement that changes it? */
{
    int I, K;
    for (K = 0; K < CCount; ++K) {
        int N = 0;
        for (I = Tail; I < Last; ++I) {
            N += F->St[I]->R == C[K].R;
        }
        if (N != 1) {
            return 0;
        }
    }
    return 1;
}

static int AllEven (void)
{
    int K;
    for (K = 0; K < CCount; ++K) {
        if (!C[K].Even) {
            return 0;
        }
    }
    return 1;
}

int N8_Unroll (Fn* Func)
/* One loop, 0: there is none (left) */
{
    int I, J, Factor = (int) Func->Seg->Code->CodeSizeFactor, Most = N8_Byte ? Factor / 3 : Factor;
    F = Func;
    if (!IS_FAST (F) || F->StCount > 1500) {
        return 0;
    }
    for (Last = 0; Last < F->StCount; ++Last) {
        int Weight = 0, Times;
        if (F->St[Last]->Op != S_BRANCH) {
            continue;
        }
        for (First = Last - 1; First >= 0 && !(F->St[First]->Op == S_LABEL && F->St[First]->L == F->St[Last]->L); --First) {
        }
        if (First < 0 || !OneWayIn ()) {
            continue;
        }
        FindCounters ();
        if (CCount == 0 || !OnlyOnce () || !Simulate ()) {
            continue;
        }
        for (I = First; I < Tail; ++I) {
            Weight += WeightOf (F->St[I]);
        }
        for (; I < Last; ++I) {
            for (J = 0; J < CCount && C[J].R != F->St[I]->R; ++J) {
            }
            Weight += J < CCount ? 0 : WeightOf (F->St[I]);
        }
        if (N8_Byte && Rounds > 1 && Weight > SHORT_BODY) {
            continue;
        }
        if (Rounds == 1 || Weight * Rounds <= (Leaves () ? Most / 3 : Most)) {        /* (if it can leave, all rounds are seldom needed) */
            WriteOut (Rounds);
            return 1;
        }
        if (!AllEven () || Leaves ()) {
            continue;
        }
        for (Times = 8; Times > 1; Times /= 2) {
            if (Rounds % Times == 0 && Rounds > Times && Weight * Times <= Most / 3) {
                WriteOut (Times);
                return 1;
            }
        }
    }
    return 0;
}
