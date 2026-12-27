/*****************************************************************************/
/*                                                                           */
/*                                 n816loop.c                                */
/*                                                                           */
/*                65816 code generator: the lives of variables               */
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



/* n816loop.c - 65816 code generator, part 2b: the lives of the registers (variables) cut into pieces that can get a place each,
** above all a place of its own in a loop. See n816.h
*/

#include <stdlib.h>
#include <string.h>

/* common */
#include "xmalloc.h"

/* cc65 */
#include "n816.h"

static Fn* F;                           /* the function in work */

/*****************************************************************************/
/*                          a register for each life                         */
/*****************************************************************************/

static int* Up;                         /* sets of lives that belong together: the one above, itself at the top */

static int Top (int A)
{
    while (Up[A] != A) {
        A = Up[A] = Up[Up[A]];
    }
    return A;
}

static void Join (int A, int B)
/* (the smaller number is the name) */
{
    A = Top (A);
    B = Top (B);
    if (A < B) {
        Up[B] = A;
    } else {
        Up[A] = B;
    }
}

static Node* Rename (Node* N, const int* Life, int* To)
/* The registers of the tree are those of their lives */
{
    Node* A;
    Node* B;
    if (N == 0) {
        return N;
    }
    if (N->Op == N_VREG) {
        int R = Life[N->R] < 0 ? N->R : To[Top (Life[N->R])];
        if (R != N->R) {
            Node* M = xmalloc (sizeof (Node));
            *M = *N;
            M->R = R;
            return M;
        }
        return N;
    }
    A = Rename (N->A, Life, To);
    B = Rename (N->B, Life, To);
    if (A != N->A || B != N->B) {
        Node* M = xmalloc (sizeof (Node));
        *M = *N;
        M->A = A;
        M->B = B;
        return M;
    }
    return N;
}

static void Lives (void)
/* A register that is used for several things one after the other becomes several registers */
{
    int B, I, J, R, Pass, Count = 0;
    int Regs = F->VCount;
    int** In;                           /* the life of each register at the beginning of each block */
    int* Life = xmalloc ((Regs + 1) * sizeof (int));
    int* DefLife;                       /* .. that begins with each statement */
    int* To;
    int* Of;                            /* the register of each life */
    N8_Liveness (F);
    if (N8_BlockCount == 0 || (int64_t) N8_BlockCount * Regs > INT64_C (4000000)) {
        xfree (Life);
        return;
    }
    In = xmalloc (N8_BlockCount * sizeof (int*));
    DefLife = xmalloc ((F->StCount + 1) * sizeof (int));
    for (B = 0; B < N8_BlockCount; ++B) {
        In[B] = xmalloc ((Regs + 1) * sizeof (int));
        for (R = 0; R < Regs; ++R) {
            In[B][R] = BIT_GET (N8_Blocks[B].In, R) ? Count++ : -1;
        }
    }
    for (I = 0; I < F->StCount; ++I) {
        DefLife[I] = F->St[I]->R >= 0 ? Count++ : -1;
    }
    Up = xmalloc ((Count + 1) * sizeof (int));
    To = xmalloc ((Count + 1) * sizeof (int));
    Of = xmalloc ((Count + 1) * sizeof (int));
    for (I = 0; I < Count; ++I) {
        Up[I] = I;
        To[I] = -1;
    }
    for (B = 0; B < N8_BlockCount; ++B) {
        for (R = 0; R < Regs; ++R) {
            if (In[B][R] >= 0) {
                Of[In[B][R]] = R;
            }
        }
    }
    for (Pass = 0; Pass < 2; ++Pass) {                  /* which belong together; then the new names */
        for (B = 0; B < N8_BlockCount; ++B) {
            const Block* K = &N8_Blocks[B];
            memcpy (Life, In[B], Regs * sizeof (int));
            for (I = K->First; I < K->End; ++I) {
                Stmt* S = F->St[I];
                if (Pass) {
                    S->A = Rename (S->A, Life, To);
                    S->B = Rename (S->B, Life, To);
                    for (J = 0; S->Op == S_CALL && J < S->Count; ++J) {
                        S->Arg[J] = Rename (S->Arg[J], Life, To);
                    }
                }
                if (S->R >= 0) {
                    R = S->R;
                    Life[R] = DefLife[I];
                    if (Pass) {
                        S->R = To[Top (Life[R])];
                    } else {
                        Of[Life[R]] = R;
                    }
                }
            }
            for (J = 0; Pass == 0 && J < K->SuccCount; ++J) {
                const int* Next = In[K->Succ[J]];
                for (R = 0; R < Regs; ++R) {
                    if (Next[R] >= 0 && Life[R] >= 0) {
                        Join (Next[R], Life[R]);
                    }
                }
            }
        }
        if (Pass == 0) {
            /* the first life of a register keeps its name (that at the entry is the first one) */
            char* Taken = xmalloc (Regs + 1);
            memset (Taken, 0, Regs + 1);
            for (R = 0; R < Regs; ++R) {
                Taken[R] = F->V[R].Param != 0 && In[0][R] < 0;          /* (a parameter that is not used, only its place) */
            }
            for (I = 0; I < Count; ++I) {
                if (Top (I) == I) {
                    R = Of[I];
                    if (!Taken[R] || F->V[R].Static == 2 || F->V[R].IsTwin) {
                        Taken[R] = 1;
                        To[I] = R;
                    } else {
                        To[I] = N8_NewReg (F, F->V[R].Size);
                        F->V[To[I]] = F->V[R];
                        F->V[To[I]].Param = 0;
                        F->V[To[I]].Home = 0;
                    }
                }
            }
            xfree (Taken);
        }
    }
    for (B = 0; B < N8_BlockCount; ++B) {
        xfree (In[B]);
    }
    xfree (In);
    xfree (Up);
    xfree (To);
    xfree (Of);
    xfree (DefLife);
    xfree (Life);
}

/*****************************************************************************/
/*                       a register of its own in a loop                     */
/*****************************************************************************/

static int* LabelAt;
static int First, Last;                 /* the loop: its first statement (a label), and its last one (the jump back) */

static void FindLabels (void)
{
    int I;
    if (LabelAt == 0) {
        LabelAt = xmalloc (0x10000 * sizeof (int));
    }
    for (I = 0; I < F->StCount; ++I) {
        if (F->St[I]->Op == S_LABEL) {
            LabelAt[F->St[I]->L & 0xFFFF] = I;
        }
    }
}

static int Inside (int At)
{
    return At >= First && At <= Last;
}

static int* Goal (Stmt* S, int N)
/* The label that jump number N of the statement leads to, 0: there is none */
{
    if (S->Op == S_JUMP || S->Op == S_BRANCH || S->Op == S_SWITCH) {
        return N == 0 ? &S->L : S->Op == S_SWITCH && N <= S->Count ? &S->CaseL[N - 1] : 0;
    }
    return 0;
}

static int EndsWay (const Stmt* S)
{
    return S->Op == S_JUMP || S->Op == S_RET || S->Op == S_SWITCH;
}

int N8_WaysIn (const Fn* Func, int From, int To)
/* The ways into the statements From (a label) to To: 1: only over the beginning, 2: only one jump, 3: more, or it is not known. Whatever
** changes a loop as a whole asks here: a loop of the C program may be entered anywhere (goto), and the loop around it may jump to its
** beginning too.
*/
{
    int I, J, Falls = From == 0 || !EndsWay (Func->St[From - 1]), Jumps = 0;
    int* L;
    unsigned char* In = xmalloc (0x10000 / 8);
    memset (In, 0, 0x10000 / 8);
    for (I = From; I <= To; ++I) {
        if (Func->St[I]->Op == S_LABEL) {
            In[(Func->St[I]->L & 0xFFFF) >> 3] |= 1 << (Func->St[I]->L & 7);
        }
    }
    for (I = 0; I < Func->StCount; ++I) {
        if (Func->St[I]->Op == S_ASM) {
            Jumps += 2 * (I >= From && I <= To);
        } else if (I < From || I > To) {
            for (J = 0; (L = Goal (Func->St[I], J)) != 0; ++J) {
                if (In[(*L & 0xFFFF) >> 3] & (1 << (*L & 7))) {
                    ++Jumps;
                    break;
                }
            }
        }
    }
    xfree (In);
    return Falls + Jumps > 1 ? 3 : Falls ? 1 : Jumps ? 2 : 3;
}

static Stmt* CopyTo (int To, int From)
{
    Stmt* S = N8_NewStmt (S_ASSIGN);
    S->R = To;
    S->A = N8_Reg (F, From);
    return S;
}

static Stmt* WithLabel (sop_t Op, int L)
{
    Stmt* S = N8_NewStmt (Op);
    S->L = L;
    return S;
}

static int LiveAt (int At, int R)
/* Is the register alive before the statement, the first one of a block? */
{
    int B;
    for (B = 0; B < N8_BlockCount; ++B) {
        if (At >= N8_Blocks[B].First && At < N8_Blocks[B].End) {
            return BIT_GET (N8_Blocks[B].In, R);
        }
    }
    return 0;
}

static int NewLike (int R)
{
    int New = N8_NewReg (F, F->V[R].Size);
    F->V[New] = F->V[R];
    F->V[New].Param = 0;
    F->V[New].Home = 0;
    F->V[New].Twin = F->V[New].Stay = F->V[New].IsTwin = 0;
    return New;
}

static void Split (int R)
/* The register gets another one in the loop: copied where the loop begins, and back on the ways out if the loop changes it */
{
    int I, J, K, N = 0, Set = 0;
    int New = NewLike (R);
    int* Life = xmalloc (F->VCount * sizeof (int));
    int* Ways = xmalloc ((2 * F->StCount + 2) * sizeof (int));          /* label outside, label of its copy */
    Stmt** Out = xmalloc ((3 * F->StCount + 20) * sizeof (Stmt*));
    int* L;
    for (I = First; I <= Last; ++I) {
        Set |= F->St[I]->R == R;
    }
    for (I = 0; I < F->VCount; ++I) {
        Life[I] = -1;
    }
    for (I = 0; I < F->StCount; ++I) {
        Stmt* S = F->St[I];
        if (Inside (I)) {
            if (I == First && (I == 0 || !EndsWay (F->St[I - 1])) && LiveAt (I, R)) {
                Out[N++] = CopyTo (New, R);
            }
            S->A = N8_Replace (S->A, R, N8_Reg (F, New));
            S->B = N8_Replace (S->B, R, N8_Reg (F, New));
            if (S->R == R) {
                S->R = New;
            }
            if (Set && S->Op == S_JUMP && !Inside (LabelAt[S->L & 0xFFFF]) && LiveAt (LabelAt[S->L & 0xFFFF], R)) {
                Out[N++] = CopyTo (R, New);
            }
        } else {
            for (J = 0; (L = Goal (S, J)) != 0; ++J) {
                if (Inside (LabelAt[*L & 0xFFFF]) && LiveAt (LabelAt[*L & 0xFFFF], R)) {
                    Out[N++] = CopyTo (New, R);
                    break;
                }
            }
        }
        Out[N++] = S;
        if (I == Last && Set) {
            int Falls = !EndsWay (S);
            int Near = 0, Far = 0, Copy = Falls && I + 1 < F->StCount && LiveAt (I + 1, R);
            for (J = First; J <= Last; ++J) {
                if (F->St[J]->Op == S_JUMP) {
                    continue;
                }
                for (K = 0; (L = Goal (F->St[J], K)) != 0; ++K) {
                    int At = LabelAt[*L & 0xFFFF], M;
                    if (Inside (At) || !LiveAt (At, R)) {
                        continue;
                    }
                    for (M = Last + 1; M < F->StCount && F->St[M]->Op == S_LABEL && M != At; ++M) {
                    }
                    if (M == At) {                      /* it is just behind the loop */
                        if (Near == 0) {
                            Near = N8_NewLabel ();
                        }
                        *L = Near;
                        continue;
                    }
                    for (M = 0; M < Far && Ways[2 * M] != *L; ++M) {
                    }
                    if (M == Far) {
                        Ways[2 * M] = *L;
                        Ways[2 * M + 1] = N8_NewLabel ();
                        ++Far;
                    }
                    *L = Ways[2 * M + 1];
                }
            }
            if (Near) {
                Out[N++] = WithLabel (S_LABEL, Near);
            }
            if (Copy || Near) {
                Out[N++] = CopyTo (R, New);
            }
            if (Far) {
                int Skip = N8_NewLabel ();
                if (Falls || Near) {
                    Out[N++] = WithLabel (S_JUMP, Skip);
                }
                for (J = 0; J < Far; ++J) {
                    Out[N++] = WithLabel (S_LABEL, Ways[2 * J + 1]);
                    Out[N++] = CopyTo (R, New);
                    Out[N++] = WithLabel (S_JUMP, Ways[2 * J]);
                }
                if (Falls || Near) {
                    Out[N++] = WithLabel (S_LABEL, Skip);
                }
            }
        }
    }
    xfree (F->St);
    F->St = Out;
    F->StMax = 3 * F->StCount + 20;
    F->StCount = N;
    xfree (Life);
    xfree (Ways);
}

static int CallAt (const Stmt* S)
{
    return S->Op == S_CALL || S->Op == S_ASM || (S->Op == S_ASSIGN && S->A->Size == 4 && N8_IsRoutine (F, S->A));
}

static int WantsSplit (int R)
/* Is it used in the loop, and also outside of it, so that one place for its whole life may not be the best? */
{
    int I, In = 0, Out = 0, Calls = 0;
    for (I = 0; I < F->StCount; ++I) {
        int N = N8_StUses (F->St[I], R) + (F->St[I]->R == R);
        if (Inside (I)) {
            In += N;
        } else {
            Out += N;
            Calls |= CallAt (F->St[I]);
        }
    }
    return In > 0 && (Out > 1 || (Out > 0 && Calls)) && (LiveAt (First, R) || In > 0);
}

static void SplitLoops (void)
/* The loops without calls, the outer ones first */
{
    int I, J, R, Splits = 0;
    Stmt** Heads = xmalloc ((F->StCount + 1) * sizeof (Stmt*));
    Stmt** Tails = xmalloc ((F->StCount + 1) * sizeof (Stmt*));
    int Loops = 0;
    if (F->StCount > 3000) {
        return;
    }
    FindLabels ();
    for (I = 0; I < F->StCount; ++I) {                  /* (by their beginning: an outer one comes first) */
        int End = -1;
        if (F->St[I]->Op != S_LABEL) {
            continue;
        }
        for (J = I + 1; J < F->StCount; ++J) {
            if ((F->St[J]->Op == S_JUMP || F->St[J]->Op == S_BRANCH) && LabelAt[F->St[J]->L & 0xFFFF] == I) {
                End = J;
            }
        }
        if (End >= 0) {
            Heads[Loops] = F->St[I];
            Tails[Loops++] = F->St[End];
        }
    }
    for (I = 0; I < Loops; ++I) {
        int Regs = F->VCount;
        for (R = 0; R < Regs && Splits < 60; ++R) {
            if (F->V[R].Size != 2) {
                continue;
            }
            FindLabels ();
            for (First = 0; F->St[First] != Heads[I]; ++First) {
            }
            for (Last = First; F->St[Last] != Tails[I]; ++Last) {
            }
            for (J = First; J <= Last && !CallAt (F->St[J]); ++J) {
            }
            if (J <= Last || N8_WaysIn (F, First, Last) == 3) {
                break;
            }
            if (WantsSplit (R)) {
                N8_Liveness (F);
                Split (R);
                ++Splits;
            }
        }
    }
    xfree (Heads);
    xfree (Tails);
}

/*****************************************************************************/
/*                              copies of each other                         */
/*****************************************************************************/

static int Collide (int A, int B)
/* Do the two registers hold different values at the same time? (N8_Liveness was called) */
{
    int K, I;
    for (K = 0; K < N8_BlockCount; ++K) {
        const Block* P = &N8_Blocks[K];
        int LiveA = BIT_GET (P->Out, A), LiveB = BIT_GET (P->Out, B);
        for (I = P->End - 1; I >= P->First; --I) {
            const Stmt* S = F->St[I];
            if (S->R == A) {
                if (LiveB && !(S->Op == S_ASSIGN && S->A->Op == N_VREG && S->A->R == B)) {
                    return 1;
                }
                LiveA = 0;
            } else if (S->R == B) {
                if (LiveA && !(S->Op == S_ASSIGN && S->A->Op == N_VREG && S->A->R == A)) {
                    return 1;
                }
                LiveB = 0;
            }
            LiveA |= N8_StUses (S, A) != 0;
            LiveB |= N8_StUses (S, B) != 0;
        }
        if (K == 0 && LiveA && LiveB) {
            return 1;
        }
    }
    return 0;
}

static void Everywhere (int R, int New)
/* .. the other register instead */
{
    int I, J;
    Node* By = N8_Reg (F, New);
    for (I = 0; I < F->StCount; ++I) {
        Stmt* S = F->St[I];
        S->A = N8_Replace (S->A, R, By);
        S->B = N8_Replace (S->B, R, By);
        for (J = 0; S->Op == S_CALL && J < S->Count; ++J) {
            S->Arg[J] = N8_Replace (S->Arg[J], R, By);
        }
        if (S->R == R) {
            S->R = New;
        }
    }
}

static int FromCall (int R)
/* Is it the result of a call? Then Narrow says how it comes: in a byte */
{
    int I;
    for (I = 0; I < F->StCount && !(F->St[I]->Op == S_CALL && F->St[I]->R == R); ++I) {
    }
    return I < F->StCount;
}

static void Unite (void)
/* v = w, and never different values in both at the same time: one register is enough */
{
    int I;
    if (F->StCount > 3000) {
        return;
    }
    N8_Liveness (F);
    for (I = 0; I < F->StCount; ++I) {
        const Stmt* S = F->St[I];
        VReg* A;
        VReg* B;
        if (S->Op != S_ASSIGN || S->A->Op != N_VREG || S->A->V != 0 || S->A->R == S->R) {
            continue;
        }
        A = &F->V[S->R];
        B = &F->V[S->A->R];
        if (A->Size != B->Size || A->Param || B->Param || A->Static != B->Static ||
            ((A->Narrow != B->Narrow || A->Uns != B->Uns) && (FromCall (S->R) || FromCall (S->A->R))) || Collide (S->R, S->A->R)) {
            continue;
        }
        A->Min = A->Min < B->Min ? A->Min : B->Min;
        A->Max = A->Max > B->Max ? A->Max : B->Max;
        A->Narrow = A->Narrow && B->Narrow && A->Uns == B->Uns;
        if (A->Least < A->Most && B->Least < B->Most) {
            A->Least = A->Least < B->Least ? A->Least : B->Least;
            A->Most = A->Most > B->Most ? A->Most : B->Most;
        } else {
            A->Least = A->Most = 0;
        }
        A->Phi |= B->Phi;
        A->Ptr &= B->Ptr;
        Everywhere (S->A->R, S->R);
        F->St[I]->Op = S_NOP;
        F->St[I]->A = 0;
        F->St[I]->R = -1;
        N8_Liveness (F);
    }
}

/*****************************************************************************/
/*                                  counting                                 */
/*****************************************************************************/

static int UsesIn (int R, int From, int To)
{
    int I, N = 0;
    for (I = From; I <= To; ++I) {
        N += N8_StUses (F->St[I], R);
    }
    return N;
}

static int64_t StepBy (const Stmt* S, int R)
/* r = r + a constant? Or r = (char) (r + a constant), then S->A is the N_EXT of a byte. Returns the constant, 0: no */
{
    const Node* N = S->A;
    const Node* A;
    int Byte = N && N->Op == N_EXT && N->A->Size == 1;
    if (S->Op != S_ASSIGN || S->R != R) {
        return 0;
    }
    while (Byte && (N->Op == N_EXT || N->Op == N_LO)) {
        N = N->A;
    }
    if (N->Op != N_ADD || N->B->Op != N_CONST) {
        return 0;
    }
    for (A = N->A; Byte && (A->Op == N_LO || A->Op == N_EXT); A = A->A) {
    }
    return A->Op != N_VREG || A->R != R ? 0 : Byte ? (signed char) N->B->V : (short) N->B->V;
}

static void PostSteps (void)
/* w = v; v = v - 1; if (w): the test is as good with the new v */
{
    int I;
    N8_Liveness (F);
    for (I = 0; I + 2 < F->StCount; ++I) {
        Stmt* S = F->St[I];
        Stmt* T = F->St[I + 1];
        Stmt* B = F->St[I + 2];
        int W = S->R, V, K, Full;
        int64_t Step, C = 0;
        Node* X;
        if (S->Op != S_ASSIGN || S->A->Op != N_VREG || B->Op != S_BRANCH || F->V[W].Size != 2 || F->V[S->A->R].Size != 2) {
            continue;
        }
        V = S->A->R;
        Step = StepBy (T, V);
        if (Step == 0 || UsesIn (W, 0, F->StCount - 1) != 1) {
            continue;
        }
        Full = T->A->Op == N_ADD;                       /* not a char */
        if (!Full && !(F->V[V].Min >= 0 && F->V[V].Max <= 255 && T->A->Op == N_EXT && T->A->Uns)) {
            continue;
        }
        X = B->A;
        if ((X->Op == N_EQ || X->Op == N_NE) && X->A->Op == N_VREG && X->B->Op == N_CONST) {
            C = X->B->V;
            K = X->Op;
            X = X->A;
        } else {
            K = N_NE;
        }
        if (X->Op != N_VREG || X->R != W || (!Full && C > 255)) {
            continue;
        }
        B->A = N8_Node (K, 2, N8_Reg (F, V), N8_Const ((C + Step) & (Full ? 0xFFFF : 0xFF), 2));
        S->Op = S_NOP;
        S->A = 0;
        S->R = -1;
    }
}

static int GoesOn (void)
/* Does a statement but the last one lead to the beginning of the loop? */
{
    int I, J;
    int* L;
    for (I = First; I < Last; ++I) {
        for (J = 0; (L = Goal (F->St[I], J)) != 0; ++J) {
            if (LabelAt[*L & 0xFFFF] == First) {
                return 1;
            }
        }
    }
    return 0;
}

static int InInnerLoop (int At)
/* Is the statement in a loop inside of the loop? */
{
    int I, J;
    int* L;
    for (I = At; I <= Last; ++I) {
        for (J = 0; (L = Goal (F->St[I], J)) != 0; ++J) {
            int T = LabelAt[*L & 0xFFFF];
            if (T <= At && T > First) {
                return 1;
            }
        }
    }
    return 0;
}

static void CountDown (void)
/* for (v = 0; v < n; ++v), and v is not used in the loop: down to 0, that needs no comparison */
{
    int I, J;
    FindLabels ();
    for (Last = 0; Last < F->StCount; ++Last) {
        Stmt* B = F->St[Last];
        Stmt* Init = 0;
        Stmt* Step = 0;
        const Node* C = B->A;
        int V, Bad = 0;
        int64_t By = 0, From = 0, To = 32767;           /* v can be From to To */
        if (B->Op != S_BRANCH || !B->Sense || (C->Op != N_ULT && C->Op != N_LT && C->Op != N_NE) || C->A->Op != N_VREG || C->A->Size != 2 ||
            (C->B->Op != N_CONST && C->B->Op != N_VREG)) {
            continue;
        }
        V = C->A->R;
        First = LabelAt[B->L & 0xFFFF];
        if (First > Last || F->V[V].Size != 2 || F->V[V].Param || F->V[V].Static || UsesIn (V, 0, F->StCount - 1) != 2) {
            continue;
        }
        for (I = 0; I < F->StCount; ++I) {
            Stmt* S = F->St[I];
            if (S->R != V) {
                continue;
            }
            if (Inside (I) && Step == 0 && (By = StepBy (S, V)) > 0 && !InInnerLoop (I)) {
                Step = S;
            } else if (I < First && Init == 0 && S->Op == S_ASSIGN && S->A->Op == N_CONST) {
                Init = S;
                for (J = I + 1; J < First; ++J) {       /* (straight to the loop) */
                    Bad |= F->St[J]->Op != S_ASSIGN && F->St[J]->Op != S_NOP && !(F->St[J]->Op == S_JUMP && J == First - 1);
                    Bad |= C->B->Op == N_VREG && F->St[J]->R == C->B->R;
                }
            } else {
                Bad = 1;
            }
        }
        if (Bad || Init == 0 || Step == 0 || N8_WaysIn (F, First, Last) == 3 || GoesOn ()) {
            continue;
        }
        for (I = First; I <= Last && !Bad; ++I) {
            Bad = C->B->Op == N_VREG && F->St[I]->R == C->B->R;
        }
        if (Bad) {
            continue;
        }
        if (Step->A->Op == N_EXT) {
            From = Step->A->Uns ? 0 : -128;
            To = Step->A->Uns ? 255 : 127;
        }
        if (C->B->Op == N_CONST) {
            int64_t Count = C->B->V - Init->A->V;
            if (Count <= 0 || Init->A->V < From || C->B->V > To || Count % By) {
                continue;
            }
            Init->A = N8_Const (Count / By, 2);
            F->V[V].Max = Count / By;
        } else {
            const Stmt* J1 = F->St[First - 1];          /* the way in must lead to the test */
            const VReg* N = &F->V[C->B->R];
            if (Init->A->V != 0 || By != 1 || C->Op == N_LT || First == 0 || J1->Op != S_JUMP || F->V[C->B->R].Size != 2 ||
                (Step->A->Op == N_EXT && (N->Min < 0 || N->Max > To))) {
                continue;
            }
            for (I = LabelAt[J1->L & 0xFFFF]; I < Last && F->St[I]->Op == S_LABEL; ++I) {
            }
            if (I != Last) {
                continue;
            }
            Init->A = C->B;
            F->V[V].Max = N->Min >= 0 ? N->Max : 32767;
            if (N->Min < 0) {
                F->V[V].Min = -32768;
            }
        }
        if (F->V[V].Min > 0) {
            F->V[V].Min = 0;
        }
        F->V[V].Narrow = 0;
        F->V[V].Least = F->V[V].Most = 0;
        Step->A = N8_Node (N_ADD, 2, N8_Reg (F, V), N8_Const (0xFFFF, 2));
        B->A = N8_Node (N_NE, 2, N8_Reg (F, V), N8_Const (0, 2));
    }
}

static void CountToZero (void)
/* v = v - 1; if (v != 65535), and v is used for nothing else: with v one higher all the time the test is that of the flags */
{
    int I, J, V;
    for (I = 1; I < F->StCount; ++I) {
        Stmt* B = F->St[I];
        const Node* C = B->A;
        int64_t K;
        if (B->Op != S_BRANCH || (C->Op != N_EQ && C->Op != N_NE) || C->A->Op != N_VREG || C->A->Size != 2 || C->B->Op != N_CONST ||
            C->B->V == 0) {
            continue;
        }
        V = C->A->R;
        K = C->B->V;
        if (StepBy (F->St[I - 1], V) == 0 || F->St[I - 1]->A->Op != N_ADD || F->V[V].Static || F->V[V].Param > F->LastSize ||
            UsesIn (V, 0, F->StCount - 1) != 2) {
            continue;
        }
        for (J = 0; J < F->StCount && !(F->St[J]->R == V && F->St[J]->Op != S_ASSIGN); ++J) {
        }
        if (J < F->StCount) {
            continue;
        }
        for (J = 0; J < F->StCount; ++J) {
            if (F->St[J]->R == V && J != I - 1) {
                F->St[J]->A = N8_Simplify (N8_Node (N_ADD, 2, F->St[J]->A->Size == 2 ? F->St[J]->A : N8_Ext (F->St[J]->A, 2, 1),
                                                    N8_Const (-K & 0xFFFF, 2)));
            }
        }
        B->A = N8_Node (C->Op, 2, C->A, N8_Const (0, 2));
        F->V[V].Min = -32768;
        F->V[V].Max = 32767;
        F->V[V].Narrow = 0;
        F->V[V].Least = F->V[V].Most = 0;
        if (F->V[V].Param) {
            Stmt* S = N8_NewStmt (S_ASSIGN);
            S->R = V;
            S->A = N8_Node (N_ADD, 2, N8_Reg (F, V), N8_Const (-K & 0xFFFF, 2));
            N8_InsertStmt (F, 0, S);
            ++I;
        }
    }
}

/*****************************************************************************/
/*                          calls that may come back                         */
/*****************************************************************************/

static int Reenters (const Stmt* S)
{
    return (S->Op == S_CALL || S->Op == S_ASM) && N8_ProgReenters (F, S);
}

static int Destroys (const Stmt* S)
/* Does it leave nothing in A, X and Y? (as in n816loc.c) */
{
    return S->Op == S_CALL || S->Op == S_ASM || (S->Op == S_ASSIGN && S->A->Size == 4 && N8_IsRoutine (F, S->A));
}

static int EveryCall;                   /* what SaveAtCalls is about */
#define IS_OURS(R)      (F->V[R].Twin && (F->V[F->V[R].Twin - 1].IsTwin == TWIN_MEMORY) == EveryCall)

static int IsBarrier (const Stmt* S)
{
    return EveryCall ? Destroys (S) : Reenters (S);
}

static void LiveAfter (int B, int At, unsigned* Live, int Words)
/* The registers that are alive behind a statement of the block */
{
    int I;
    memcpy (Live, N8_Blocks[B].Out, Words * 4);
    for (I = N8_Blocks[B].End - 1; I > At; --I) {
        const Stmt* S = F->St[I];
        if (S->R >= 0) {
            BIT_CLR (Live, S->R);
        }
        N8_StNoteUses (S, Live, 0);
    }
    if (F->St[At]->R >= 0) {
        BIT_CLR (Live, F->St[At]->R);
    }
}

static void AddUses (const Node* N, int64_t W, int64_t* Uses)
{
    if (N) {
        if (N->Op == N_VREG) {
            Uses[N->R] += W;
        }
        AddUses (N->A, W, Uses);
        AddUses (N->B, W, Uses);
    }
}

static int WithCopies (int* Var)
/* The variables that may be better in a register between the calls: they are used more often than there are calls. Returns their number */
{
    int B, I, J, R, N = 0, Regs = F->VCount, Words = (Regs + 31) / 32 + 1;
    unsigned* Live = xmalloc (Words * 4);
    int64_t* Uses = xmalloc ((Regs + 1) * sizeof (int64_t));
    int64_t* Calls = xmalloc ((Regs + 1) * sizeof (int64_t));
    memset (Uses, 0, (Regs + 1) * sizeof (int64_t));
    memset (Calls, 0, (Regs + 1) * sizeof (int64_t));
    for (B = 0; B < N8_BlockCount; ++B) {
        int D = N8_Blocks[B].Depth;
        int64_t W = INT64_C (1) << (3 * (D < 4 ? D : 4));
        for (I = N8_Blocks[B].First; I < N8_Blocks[B].End; ++I) {
            const Stmt* S = F->St[I];
            AddUses (S->A, W, Uses);
            AddUses (S->B, W, Uses);
            for (J = 0; S->Op == S_CALL && J < S->Count; ++J) {
                AddUses (S->Arg[J], W, Uses);
            }
            if (S->R >= 0) {
                Uses[S->R] += W;
            }
            if (Destroys (S)) {
                LiveAfter (B, I, Live, Words);
                for (R = 0; R < Regs; ++R) {
                    if (BIT_GET (Live, R)) {
                        Calls[R] += W;
                    }
                }
            }
        }
    }
    for (R = 0; R < Regs; ++R) {
        const VReg* V = &F->V[R];
        int Slot = F->Slots && V->Param > F->LastSize;                  /* a parameter that the caller has put into memory */
        Var[R] = V->Size == 2 && (Calls[R] > 0 || Slot) && Uses[R] > Calls[R] + 2 * Slot && !V->Twin && !V->IsTwin &&
                 !(V->Static && (V->Entry || F->Rec != REC_NO)) && (V->Param || !BIT_GET (N8_Blocks[0].In, R)) && R != F->VArgBase;
        N += Var[R];
    }
    xfree (Live);
    xfree (Uses);
    xfree (Calls);
    return N;
}

static int SaveAtCalls (int Every)
/* What lives across a call that may come back to this function has a copy on the C stack: written before the call if it has changed
** since the last time, read back behind it. So the variable itself may live anywhere. Where that does not pay, N8_Places gives both
** the same place. Returns 1 if there are any. Every: the same for all calls, and the copy is in memory
*/
{
    int B, I, J, R, N = 0, Regs = F->VCount, Words = (F->VCount + 31) / 32 + 1, Change;
    unsigned* Live;
    unsigned* Now;
    unsigned* Clean;                    /* at the beginning of each block: the copy is right */
    int* Var;
    Stmt** Out;
    EveryCall = Every;
    if (Every ? F->Rec == REC_ANYTIME : F->Rec == REC_NO || F->StaticLocals) {
        return 0;
    }
    if (F->StCount > 3000) {
        return 0;
    }
    N8_Liveness (F);
    Live = xmalloc (Words * 4);
    Var = xmalloc ((Regs + 1) * sizeof (int));
    memset (Var, 0, (Regs + 1) * sizeof (int));
    if (Every) {
        N = WithCopies (Var);
    }
    for (B = 0; B < N8_BlockCount; ++B) {
        for (I = N8_Blocks[B].First; I < N8_Blocks[B].End; ++I) {
            if (!Every && Reenters (F->St[I])) {
                LiveAfter (B, I, Live, Words);
                for (R = 0; R < Regs; ++R) {
                    if (BIT_GET (Live, R) && !F->V[R].Static && R != F->VArgBase) {
                        Var[R] = 1;
                        ++N;
                    }
                }
            }
        }
    }
    xfree (Live);
    if (N == 0) {
        xfree (Var);
        return 0;
    }
    for (R = 0; R < Regs; ++R) {
        if (Var[R]) {
            int V = R, T = NewLike (R);
            if (F->V[R].Param > F->LastSize && (F->Slots ? Every : !F->V[R].Narrow)) {      /* the parameter itself is the copy */
                V = T;
                T = R;
                Everywhere (R, V);
                N8_InsertStmt (F, 0, CopyTo (V, R));
            }
            F->V[V].Twin = T + 1;
            F->V[V].Stay = 1;
            F->V[T].IsTwin = Every ? TWIN_MEMORY : TWIN_STACK;
        }
    }
    xfree (Var);
    N8_Liveness (F);
    Regs = F->VCount;
    Words = (Regs + 31) / 32 + 1;
    Live = xmalloc (Words * 4);
    Now = xmalloc (Words * 4);
    Clean = xmalloc (N8_BlockCount * Words * 4);
    memset (Clean, 0xFF, N8_BlockCount * Words * 4);
    memset (Clean, 0, Words * 4);
    Out = xmalloc (sizeof (Stmt*));
    N = 0;
    do {                                                /* in the last round, when all is known, the new statements */
        Change = 0;
        for (B = 0; B < N8_BlockCount; ++B) {
            memcpy (Now, Clean + B * Words, Words * 4);
            for (I = N8_Blocks[B].First; I < N8_Blocks[B].End; ++I) {
                const Stmt* S = F->St[I];
                if (S->R >= 0) {
                    BIT_CLR (Now, S->R);
                    if (S->Op == S_ASSIGN && S->A->Op == N_VREG && F->V[S->R].Twin == S->A->R + 1) {
                        BIT_SET (Now, S->R);
                    }
                }
                if (IsBarrier (S)) {
                    LiveAfter (B, I, Live, Words);
                    for (J = 0; J < Words; ++J) {
                        Now[J] |= Live[J];
                    }
                }
            }
            for (J = 0; J < N8_Blocks[B].SuccCount; ++J) {
                unsigned* To = Clean + N8_Blocks[B].Succ[J] * Words;
                for (I = 0; I < Words; ++I) {
                    Change |= (To[I] & ~Now[I]) != 0;
                    To[I] &= Now[I];
                }
            }
        }
    } while (Change);
    for (B = 0; B < N8_BlockCount; ++B) {
        memcpy (Now, Clean + B * Words, Words * 4);
        for (I = N8_Blocks[B].First; I < N8_Blocks[B].End; ++I) {
            Stmt* S = F->St[I];
            int Back = IsBarrier (S);
            Out = xrealloc (Out, (N + 1 + 2 * Regs) * sizeof (Stmt*));
            if (Back) {
                LiveAfter (B, I, Live, Words);
                for (R = 0; R < Regs; ++R) {
                    if (IS_OURS (R) && BIT_GET (Live, R) && !BIT_GET (Now, R)) {
                        Out[N++] = CopyTo (F->V[R].Twin - 1, R);
                    }
                }
            }
            Out[N++] = S;
            if (S->R >= 0) {
                BIT_CLR (Now, S->R);
                if (S->Op == S_ASSIGN && S->A->Op == N_VREG && F->V[S->R].Twin == S->A->R + 1) {
                    BIT_SET (Now, S->R);
                }
            }
            for (R = 0; Back && R < Regs; ++R) {
                if (IS_OURS (R) && BIT_GET (Live, R)) {
                    Out[N++] = CopyTo (R, F->V[R].Twin - 1);
                    BIT_SET (Now, R);
                }
            }
        }
    }
    xfree (F->St);
    F->St = Out;
    F->StCount = F->StMax = N;
    xfree (Live);
    xfree (Now);
    xfree (Clean);
    return 1;
}

static void DropCopies (void)
/* A copy back that no one reads */
{
    int I, J;
    for (I = J = 0; I < F->StCount; ++I) {
        const Stmt* S = F->St[I];
        if (S->Op == S_ASSIGN && F->V[S->R].Twin && S->A->Op == N_VREG && F->V[S->R].Twin == S->A->R + 1 &&
            UsesIn (S->R, 0, F->StCount - 1) == 0) {
            continue;
        }
        F->St[J++] = F->St[I];
    }
    F->StCount = J;
}

void N8_Lives (Fn* Func)
{
    F = Func;
    Lives ();
}

void N8_Loops (Fn* Func)
{
    F = Func;
    Lives ();
    Unite ();
    PostSteps ();
    CountDown ();
    CountToZero ();
    if (SaveAtCalls (0)) {
        Lives ();
        DropCopies ();
    }
    if (SaveAtCalls (1)) {
        Lives ();
        DropCopies ();
    }
    SplitLoops ();
}
