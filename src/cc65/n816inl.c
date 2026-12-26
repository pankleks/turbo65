/*****************************************************************************/
/*                                                                           */
/*                                 n816inl.c                                 */
/*                                                                           */
/*                 65816 code generator: copies of functions                 */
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



/* n816inl.c - 65816 code generator, part 1b: small functions of the file, and static ones that are called at one place only, are
** copied to where they are called. See n816.h
*/

#include <stdlib.h>
#include <string.h>

/* common */
#include "xmalloc.h"

/* cc65 */
#include "asmlabel.h"
#include "codeseg.h"
#include "global.h"
#include "n816.h"
#include "segments.h"
#include "symentry.h"

#define SMALL           7               /* operations and statements: about as long as the call */
#define SMALL_LOOP      10              /* .. in a loop */
#define FASTER          30              /* .. so many more with a large --codesize */
#define ONCE            200             /* .. called at one place only, and static: the function itself is gone then */
#define LONGEST         900             /* statements of a function that gets others */

/*****************************************************************************/
/*                            what a function is like                        */
/*****************************************************************************/

static int Weigh (const Node* N, int* Bad)
/* Operations in the tree. Bad: it names data that only this function can name */
{
    if (N == 0) {
        return 0;
    }
    if (N->Op == N_ADDR && !N->S->Frame && N->S->Fn) {
        *Bad = 1;
    }
    return (N->Op != N_CONST && N->Op != N_ADDR && N->Op != N_VREG && N->Op != N_EXT && N->Op != N_LO) +
           Weigh (N->A, Bad) + Weigh (N->B, Bad);
}

static int WeightOf (const Fn* F)
/* .. in the function, -1: it cannot be copied */
{
    int I, J, Sum = 0, Bad = 0;
    const Sym8* S;
    if (F->Variadic || F->HasAsm || F->IsMain || F->VArgBase >= 0 || N8_HasSetjmp (F)) {
        return -1;
    }
    for (S = F->Locals; S; S = S->Next) {
        if (S->Size != 1 && S->Size != 2 && S->Size != 4) {
            return -1;
        }
    }
    for (I = 0; I < F->StCount; ++I) {
        const Stmt* T = F->St[I];
        if (T->Op == S_ASM) {
            return -1;
        }
        Sum += (T->Op != S_LABEL && T->Op != S_JUMP && T->Op != S_NOP) + Weigh (T->A, &Bad) + Weigh (T->B, &Bad);
        for (J = 0; T->Op == S_CALL && J < T->Count; ++J) {
            Sum += 1 + Weigh (T->Arg[J], &Bad);
        }
        if (T->Op == S_SWITCH) {
            Sum += T->Count;
        }
    }
    return Bad ? -1 : Sum;
}

static int Names (const Node* N, const Sym8* S)
/* How often is the address of the function used? */
{
    return N == 0 ? 0 : (N->Op == N_ADDR && N->S == S) + Names (N->A, S) + Names (N->B, S);
}

static int Uses (const Sym8* S, int* Calls)
/* .. in the whole file; Calls: how often is it called? */
{
    const Fn* F;
    int I, J, N = S->Taken;             /* (in the data) */
    *Calls = 0;
    for (F = N8_Fns; F; F = F->Next) {
        for (I = 0; SymIsOutputFunc (F->Func) && I < F->StCount; ++I) {
            const Stmt* T = F->St[I];
            N += Names (T->A, S) + Names (T->B, S);
            if (T->Op == S_CALL) {
                *Calls += T->S == S;
                for (J = 0; J < T->Count; ++J) {
                    N += Names (T->Arg[J], S);
                }
            }
            if (T->Op == S_ASM && (T->Text == 0 || strstr (T->Text, S->Name))) {
                ++N;
            }
        }
    }
    return N;
}

static Fn* Find (const Sym8* S)
{
    Fn* F;
    if (S == 0 || S->Name[0] != '_') {
        return 0;
    }
    for (F = N8_Fns; F && strcmp (F->Name, S->Name + 1) != 0; F = F->Next) {
    }
    return F && SymIsOutputFunc (F->Func) ? F : 0;
}

/*****************************************************************************/
/*                                 copying                                   */
/*****************************************************************************/

static Fn* To;                          /* the caller */
static int* RegOf;                      /* the called function's registers there */
static int* LabelOf;
static int  LabelMax;
static Sym8** Old;                      /* its variables */
static Sym8** New;
static int  SymCount;

static int Label (int L)
{
    L &= 0xFFFF;
    if (L >= LabelMax) {
        int I = LabelMax;
        LabelMax = L + 100;
        LabelOf = xrealloc (LabelOf, LabelMax * sizeof (int));
        for (; I < LabelMax; ++I) {
            LabelOf[I] = -1;
        }
    }
    if (LabelOf[L] < 0) {
        LabelOf[L] = N8_NewLabel ();
    }
    return LabelOf[L];
}

static Node* CopyTree (const Node* N)
{
    Node* M;
    int I;
    if (N == 0) {
        return 0;
    }
    M = xmalloc (sizeof (Node));
    *M = *N;
    M->A = CopyTree (N->A);
    M->B = CopyTree (N->B);
    if (N->Op == N_VREG) {
        M->R = RegOf[N->R];
    } else if (N->Op == N_ADDR && N->S->Frame) {
        for (I = 0; Old[I] != N->S; ++I) {
        }
        M->S = New[I];
    }
    return M;
}

static Stmt** Out;                      /* the new statements */
static int OutCount, OutMax;

static void Put (Stmt* S)
{
    if (OutCount == OutMax) {
        OutMax = OutMax ? 2 * OutMax : 100;
        Out = xrealloc (Out, OutMax * sizeof (Stmt*));
    }
    Out[OutCount++] = S;
}

static int Fits (const Fn* F, const Stmt* Call)
/* Is it called with the arguments that it has? */
{
    int I, Off = 0;
    const Sym8* S;
    if (Call->Variadic || (Call->Size && !F->RetSize)) {
        return 0;
    }
    for (I = Call->Count - 1; I >= 0; --I) {
        for (S = F->Locals; S; S = S->Next) {
            if (S->Param && S->Off < Off + Call->Arg[I]->Size && Off < S->Off + S->Size && (S->Off != Off || S->Size != Call->Arg[I]->Size)) {
                return 0;
            }
        }
        Off += Call->Arg[I]->Size;
    }
    return Off == F->ParamSize;
}

static void Copy (const Fn* F, const Stmt* Call)
/* The function's statements instead of the call */
{
    int I, J, Off, Low = 0, End = -1;
    Sym8* S;

    /* its variables */
    for (S = To->Locals; S; S = S->Next) {
        if (S->Off < Low) { Low = S->Off; }
    }
    SymCount = 0;
    for (S = F->Locals; S; S = S->Next) {
        ++SymCount;
    }
    Old = xmalloc ((SymCount + 1) * sizeof (Sym8*));
    New = xmalloc ((SymCount + 1) * sizeof (Sym8*));
    for (I = 0, S = F->Locals; S; S = S->Next, ++I) {
        Old[I] = S;
        New[I] = xmalloc (sizeof (Sym8));
        *New[I] = *S;
        New[I]->Param = 0;
        New[I]->Off = Low -= S->Size;
        New[I]->Next = To->Locals;
        To->Locals = New[I];
    }
    RegOf = xmalloc ((F->VCount + 1) * sizeof (int));
    for (I = 0; I < F->VCount; ++I) {
        RegOf[I] = N8_NewReg (To, F->V[I].Size);
        To->V[RegOf[I]] = F->V[I];
    }
    LabelMax = 0;
    LabelOf = 0;

    /* the arguments */
    for (Off = F->ParamSize, I = 0; I < Call->Count; ++I) {
        Stmt* T;
        Off -= Call->Arg[I]->Size;
        for (J = 0; J < SymCount && !(Old[J]->Param && Old[J]->Off == Off); ++J) {
        }
        if (J < SymCount) {
            T = N8_NewStmt (S_STORE);
            T->Size = Call->Arg[I]->Size;
            T->A = N8_Addr (New[J], 0);
            T->B = Call->Arg[I];
            Put (T);
        } else if (N8_HasLoad (Call->Arg[I], 1)) {
            T = N8_NewStmt (S_ASSIGN);
            T->R = N8_NewReg (To, Call->Arg[I]->Size == 4 ? 4 : 2);
            T->A = Call->Arg[I];
            Put (T);
        }
    }

    for (I = 0; I < F->StCount; ++I) {
        const Stmt* X = F->St[I];
        Stmt* T;
        if (X->Op == S_RET) {
            if (X->A && (Call->R >= 0 || N8_HasLoad (X->A, 1))) {
                T = N8_NewStmt (S_ASSIGN);
                T->R = Call->R >= 0 ? Call->R : N8_NewReg (To, F->RetSize == 4 ? 4 : 2);
                T->A = CopyTree (X->A);
                if (F->RetSize == 1) {
                    T->A = N8_Ext (N8_Lo (T->A, 1), 2, F->RetUns);
                }
                Put (T);
            }
            if (I + 1 < F->StCount) {
                if (End < 0) {
                    End = N8_NewLabel ();
                }
                T = N8_NewStmt (S_JUMP);
                T->L = End;
                Put (T);
            }
            continue;
        }
        T = N8_NewStmt (X->Op);
        *T = *X;
        T->A = CopyTree (X->A);
        T->B = CopyTree (X->B);
        if (X->R >= 0) {
            T->R = RegOf[X->R];
        }
        if (X->Op == S_CALL) {
            T->Arg = xmalloc ((X->Count + 1) * sizeof (Node*));
            for (J = 0; J < X->Count; ++J) {
                T->Arg[J] = CopyTree (X->Arg[J]);
            }
        }
        if (X->Op == S_SWITCH) {
            T->CaseL = xmalloc ((X->Count + 1) * sizeof (int));
            for (J = 0; J < X->Count; ++J) {
                T->CaseL[J] = Label (X->CaseL[J]);
            }
        }
        if (X->Op == S_LABEL || X->Op == S_JUMP || X->Op == S_BRANCH || X->Op == S_SWITCH) {
            T->L = Label (X->L);
        }
        Put (T);
    }
    if (End >= 0) {
        Stmt* T = N8_NewStmt (S_LABEL);
        T->L = End;
        Put (T);
    }
    if (Call->R >= 0) {
        To->V[Call->R].Phi |= End >= 0;
    }
    xfree (Old);
    xfree (New);
    xfree (RegOf);
    xfree (LabelOf);
}

/*****************************************************************************/
/*                              where it pays                                */
/*****************************************************************************/

static int InLoop (const Fn* F, int At)
/* Does a jump lead back over the statement? */
{
    int I, J;
    for (I = 0; I <= At; ++I) {
        if (F->St[I]->Op == S_LABEL) {
            for (J = At; J < F->StCount; ++J) {
                if ((F->St[J]->Op == S_JUMP || F->St[J]->Op == S_BRANCH) && F->St[J]->L == F->St[I]->L) {
                    return 1;
                }
            }
        }
    }
    return 0;
}

static void Into (Fn* F, char* State, int N)
/* The functions that F calls; first what those call. State: 1 = in work, 2 = done */
{
    int I, K, Any = 0;
    int Faster = IS_FAST (F) && !N8_Byte ? FASTER : 0;          /* (8 bits: twice the code for a hundredth of the time) */
    State[N] = 1;
    for (I = 0; I < F->StCount; ++I) {
        Fn* C = F->St[I]->Op == S_CALL ? Find (F->St[I]->S) : 0;
        if (C) {
            const Fn* X;
            for (K = 0, X = N8_Fns; X != C; X = X->Next, ++K) {
            }
            if (State[K] == 0) {
                Into (C, State, K);
            }
        }
    }
    UseLabelPoolFromSegments (F->Seg);
    for (OutCount = I = 0; I < F->StCount; ++I) {
        Stmt* S = F->St[I];
        const Fn* C = S->Op == S_CALL ? Find (S->S) : 0;
        if (C && C != F && OutCount < LONGEST && strcmp (C->Seg->Code->SegName, F->Seg->Code->SegName) == 0 && Fits (C, S)) {
            const Fn* X;
            int Weight, Calls;
            for (K = 0, X = N8_Fns; X != C; X = X->Next, ++K) {
            }
            Weight = State[K] == 2 ? WeightOf (C) : -1;
            if (Weight >= 0 && (Weight <= SMALL + S->Count || (Weight <= SMALL_LOOP + Faster && InLoop (F, I)) ||
                                (Weight <= ONCE && C->IsStatic && Uses (S->S, &Calls) == 0 && Calls == 1))) {
                To = F;
                Copy (C, S);
                S->S = 0;                               /* (it is no call any more: Uses) */
                Any = 1;
                continue;
            }
        }
        Put (S);
    }
    if (Any) {
        xfree (F->St);
        F->St = xmalloc ((OutCount + 1) * sizeof (Stmt*));
        memcpy (F->St, Out, OutCount * sizeof (Stmt*));
        F->StCount = F->StMax = OutCount;
    }
    State[N] = 2;
}

void N8_Inline (void)
/* All functions of the file are built */
{
    Fn* F;
    int N = 0, Calls, Change;
    char* State;
    for (F = N8_Fns; F; F = F->Next) {
        ++N;
    }
    State = xmalloc (N + 1);
    memset (State, 0, N + 1);
    for (N = 0, F = N8_Fns; F; F = F->Next, ++N) {
        if (State[N] == 0 && SymIsOutputFunc (F->Func)) {
            Into (F, State, N);
        }
    }
    xfree (State);
    do {                                                /* static functions that no one calls any more */
        Change = 0;
        for (F = N8_Fns; F; F = F->Next) {
            char Name[300];
            if (F->IsStatic && SymIsOutputFunc (F->Func) && strlen (F->Name) < 290) {
                Name[0] = '_';
                strcpy (Name + 1, F->Name);
                if (Uses (N8_Sym (Name), &Calls) == 0 && Calls == 0) {
                    DeclAttr* A = xmalloc (sizeof (*A));        /* (no warning: the program does use it) */
                    memset (A, 0, sizeof (*A));
                    A->AttrType = atUnused;
                    if (F->Func->Attr == 0) {
                        F->Func->Attr = NewCollection ();
                    }
                    CollAppend (F->Func->Attr, A);
                    F->Func->Flags &= ~SC_REF;
                    Change = 1;
                }
            }
        }
    } while (Change);
}
