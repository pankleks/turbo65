/*****************************************************************************/
/*                                                                           */
/*                                 n816rec.c                                 */
/*                                                                           */
/*               65816 code generator: from the parser to trees              */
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



/* n816rec.c - 65816 code generator, part 1: records what the parser asks for and builds trees and statements from it. n816.h */

#include <stdlib.h>
#include <string.h>

/* common */
#include "check.h"
#include "coll.h"
#include "strbuf.h"
#include "xmalloc.h"

/* cc65 */
#include "asmlabel.h"
#include "casenode.h"
#include "codegen.h"
#include "datatype.h"
#include "error.h"
#include "function.h"
#include "global.h"
#include "funcdesc.h"
#include "expr.h"
#include "n816.h"
#include "segments.h"
#include "segnames.h"
#include "stackptr.h"
#include "symentry.h"
#include "symtab.h"

int N8 = 0;
int N8_Byte = 0;
int N8_CMOS = 0;
unsigned N8_RetFlags;
int      N8_RetVoid;
unsigned N8_LastFlags;
Fn* N8_Fns = 0;
static Fn* LastFn = 0;

/*****************************************************************************/
/*                                 recording                                 */
/*****************************************************************************/

typedef struct { const SegContext* S; Fn* F; } SegFn;
static SegFn Segs[4096];
static int SegCount = 0;

static Fn* FnOf (const SegContext* S)
{
    int I;
    for (I = SegCount - 1; I >= 0; --I) {
        if (Segs[I].S == S) {
            return Segs[I].F;
        }
    }
    Internal ("n816: unknown segments");
    return 0;
}

static Fn* Cur (void)
{
    static const SegContext* LastSeg = 0;
    static Fn* Last = 0;
    if (LastSeg != CS) {
        LastSeg = CS;
        Last = FnOf (CS);
    }
    return Last;
}

void N8_NewSegments (SegContext* S, SymEntry* Func)
{
    Fn* F = xmalloc (sizeof (Fn));
    memset (F, 0, sizeof (Fn));
    F->Func = Func;
    F->Seg = S;
    F->VArgBase = -1;
    CHECK (SegCount < (int) (sizeof (Segs) / sizeof (Segs[0])));
    Segs[SegCount].S = S;
    Segs[SegCount++].F = F;
    if (Func) {
        F->Name = Func->Name;
        if (LastFn) {
            LastFn->Next = F;
        } else {
            N8_Fns = F;
        }
        LastFn = F;
    }
}

static unsigned SizeOfFlags (unsigned Flags)
{
    return (Flags & CF_TYPEMASK) == CF_LONG ? 4 : (Flags & CF_TYPEMASK) == CF_CHAR ? 1 : 2;
}

void N8_CallType (const Type* T, int Fastcall)
/* The type of the function that is called next */
{
    const FuncDesc* D;
    const Type* Ret;
    if (!N8) {
        return;
    }
    D = GetFuncDesc (T);
    Ret = GetFuncReturnType (T);
    N8_RetVoid = IsTypeVoid (Ret);
    N8_RetFlags = N8_RetVoid ? CF_INT : CG_TypeOf (Ret);
    N8_LastFlags = 0;
    if (Fastcall) {
        if (D->ParamCount > 0) {
            const Type* P = D->LastParam->Type;
            N8_LastFlags = IsTypeFunc (P) ? CF_PTR | CF_UNSIGNED : CG_TypeOf (P) | CF_FORCECHAR;
        } else if (D->Flags & FD_EMPTY) {
            N8_LastFlags = CF_INT;
        }
    }
}

void N8_BeginFunc (SymEntry* Func, FuncDesc* D)
/* Note the parameters and the result of the function that begins */
{
    Fn* F = Cur ();
    SymEntry* P;
    const Type* Ret = GetFuncReturnType (Func->Type);
    int Fastcall = D->ParamCount > 0 && IsFastcallFunc (Func->Type);
    F->Variadic = (D->Flags & FD_VARIADIC) != 0;
    F->IsMain = strcmp (Func->Name, "main") == 0;
    F->IsStatic = (Func->Flags & SC_STORAGEMASK) == SC_STATIC;
    F->ParamSize = D->ParamSize;
    F->RetLab = F_GetRetLab (CurrentFunc);
    if (!IsTypeVoid (Ret)) {
        F->RetSize = SizeOfFlags (CG_TypeOf (Ret));
        F->RetUns = (CG_TypeOf (Ret) & CF_UNSIGNED) != 0;
        if (IsClassStruct (Ret)) {
            F->RetSize = SizeOf (Ret) == 4 ? 4 : SizeOf (Ret) == 1 ? 1 : 2;
        }
    }
    if (Fastcall) {
        F->LastSize = SizeOf (D->LastParam->Type);
        if (IsTypeFunc (D->LastParam->Type)) {
            F->LastSize = 2;
        }
    }
    for (P = D->SymTab->SymHead; P && (P->Flags & SC_PARAM) != 0; P = P->NextSym) {
        unsigned Size = IsTypeFunc (P->Type) ? 2 : SizeOf (P->Type);
        if (F->Variadic) {
            continue;                   /* (by N8_LeaVariadic) */
        }
        N8_Local (P->V.Offs, Size);
        F->Locals->Param = 1;
        F->Locals->Static = 0;
        F->Locals->Uns = Size == 1 && IsClassInt (P->Type) && IsSignUnsigned (P->Type);
    }
    if (F->Variadic) {
        N8_Local (0, 1);                /* __argsize__ */
        F->Locals->Param = 1;
        F->Locals->Static = 0;
    }
}

static ROp* NewOp (rop_t Op)
{
    Fn* F = Cur ();
    ROp* O;
    if (F->OpCount == F->OpMax) {
        F->OpMax = F->OpMax ? 2 * F->OpMax : 64;
        F->Ops = xrealloc (F->Ops, F->OpMax * sizeof (ROp));
    }
    O = &F->Ops[F->OpCount++];
    memset (O, 0, sizeof (*O));
    O->Op = Op;
    O->SP = StackPtr;
    return O;
}

static int Base, HasBase;

void N8_LocalOf (const ExprDesc* Expr)
/* An offset alone is not enough: &a[8] of int a[8] is behind a, and that is where another variable begins */
{
    HasBase = N8 && Expr->Sym && (Expr->Sym->Flags & SC_STORAGEMASK) == SC_AUTO && (Expr->Flags & E_MASK_LOC) == E_LOC_STACK;
    Base = HasBase ? Expr->Sym->V.Offs : 0;
}

void N8_Rec (rop_t Op, unsigned Flags, uint64_t Val, int64_t Offs, uintptr_t Label)
{
    ROp* O = NewOp (Op);
    O->Flags = Flags;
    O->Val = Val;
    O->Offs = Offs;
    O->Label = Label;
    if (Op == R_CALL || Op == R_CALLIND) {
        O->RetFlags = N8_RetFlags;
        O->RetVoid = N8_RetVoid;
        O->LastFlags = N8_LastFlags;
        N8_RetFlags = CF_INT;
        N8_RetVoid = 0;
        N8_LastFlags = 0;
    }
}

typedef struct { int Count; int64_t* V; int* L; } Cases;

static void AddCases (Cases* C, Collection* Nodes, unsigned Depth, uint64_t High)
{
    unsigned I;
    for (I = 0; I < CollCount (Nodes); ++I) {
        CaseNode* N = CollAtUnchecked (Nodes, I);
        uint64_t V = (High << 8) | CN_GetValue (N);
        if (Depth == 1) {
            C->V = xrealloc (C->V, (C->Count + 1) * sizeof (int64_t));
            C->L = xrealloc (C->L, (C->Count + 1) * sizeof (int));
            C->V[C->Count] = (int64_t) V;
            C->L[C->Count++] = (int) CN_GetLabel (N);
        } else {
            AddCases (C, N->Nodes, Depth - 1, V);
        }
    }
}

void N8_RecSwitch (Collection* Nodes, unsigned DefaultLabel, unsigned Depth)
{
    ROp* O;
    Cases* C = xmalloc (sizeof (Cases));
    memset (C, 0, sizeof (*C));
    AddCases (C, Nodes, Depth, 0);
    O = NewOp (R_SWITCH);
    O->Val = Depth;
    O->Label = DefaultLabel;
    O->P = C;
}

void N8_RecAddr (rop_t Op, int64_t Offs)
{
    N8_Rec (Op, 0, HasBase, Offs, (uintptr_t) (intptr_t) Base);
    HasBase = 0;
}

void N8_RecAsm (const char* Text)
{
    ROp* O = NewOp (R_ASM);
    O->P = xstrdup (Text);
    Cur ()->HasAsm = 1;
}

void N8_Local (int Offs, unsigned Size)
/* An automatic variable (or a parameter) begins */
{
    Fn* F = Cur ();
    Sym8* S = xmalloc (sizeof (Sym8));
    ROp* O;
    memset (S, 0, sizeof (Sym8));
    S->Name = "";
    S->Size = Size;
    S->Off = Offs;
    S->Frame = 1;
    S->Static = IS_Get (&StaticLocals);
    S->Loc = -1;
    S->Next = F->Locals;
    F->Locals = S;
    O = NewOp (R_LOCAL);
    O->P = S;
}

unsigned N8_Pos (void)
{
    return Cur ()->OpCount;
}

void N8_Truncate (unsigned Pos)
{
    Cur ()->OpCount = Pos;
}

void N8_Move (unsigned Start, unsigned Count, unsigned Target)
{
    Fn* F = Cur ();
    ROp* T;
    if (Count == 0) {
        return;
    }
    T = xmalloc (Count * sizeof (ROp));
    memcpy (T, F->Ops + Start, Count * sizeof (ROp));
    memmove (F->Ops + Start, F->Ops + Start + Count, (F->OpCount - Start - Count) * sizeof (ROp));
    if (Target > Start) {
        Target -= Count;
    }
    memmove (F->Ops + Target + Count, F->Ops + Target, (F->OpCount - Count - Target) * sizeof (ROp));
    memcpy (F->Ops + Target, T, Count * sizeof (ROp));
    xfree (T);
}

int N8_Count (const SegContext* S)
{
    return FnOf (S)->OpCount;
}

void N8_Clear (const SegContext* S)
{
    FnOf (S)->OpCount = 0;
}

/*****************************************************************************/
/*                             symbols and nodes                             */
/*****************************************************************************/

#define HASH 1024
static Sym8* Table[HASH];

int N8_IsOpen (const Type* T)
/* Is the last member an array without a size? Its elements do not count in SizeOf () */
{
    const SymEntry* Tag;
    while (IsTypeArray (T)) {
        T = GetElementType (T);
    }
    Tag = IsClassStruct (T) ? GetESUTagSym (T) : 0;
    return Tag && SymHasFlexibleArrayMember (Tag);
}

static Sym8* FindLabel (const char* Name, Fn* Of)
{
    unsigned H = 0;
    const char* C;
    Sym8* S;
    for (C = Name; *C; ++C) {
        H = H * 31 + (unsigned char) *C;
    }
    H %= HASH;
    for (S = Table[H]; S; S = S->Next) {
        if (S->Fn == Of && strcmp (S->Name, Name) == 0) {
            return S;
        }
    }
    S = xmalloc (sizeof (Sym8));
    memset (S, 0, sizeof (Sym8));
    S->Name = xstrdup (Name);
    S->Fn = Of;
    S->Loc = -1;
    S->Next = Table[H];
    Table[H] = S;
    if (Name[0] == '_') {
        SymEntry* E = FindGlobalSym (Name + 1);
        if (E) {
            if (IsTypeFunc (E->Type)) {
                S->Func = 1;
            } else {
                S->Size = SizeOf (E->Type);
                S->Open = N8_IsOpen (E->Type);
                S->Zp = (E->Flags & SC_ZEROPAGE) != 0 || ((E->Flags & SC_TU_STORAGE) && (E->Flags & SC_TYPEMASK) == SC_NONE &&
                                                          E->V.BssName && strcmp (E->V.BssName, SEGNAME_ZEROPAGE) == 0);
            }
        }
    }
    return S;
}

Sym8* N8_Sym (const char* Name)
{
    return FindLabel (Name, 0);
}

void N8_EachSym (void (*Do) (Sym8* S))
{
    int H;
    Sym8* S;
    for (H = 0; H < HASH; ++H) {
        for (S = Table[H]; S; S = S->Next) {
            Do (S);
        }
    }
}

Sym8* N8_DataSym (Fn* Of, unsigned Label)
/* Of: 0 = the function that is being parsed */
{
    return FindLabel (LocalDataLabelName (Label), Of ? Of : Cur ());
}

void N8_OwnStatic (unsigned Label, unsigned Size, int Open)
{
    Sym8* S = N8_DataSym (0, Label);
    S->Own = 1;
    S->Size = Size;
    S->Open = Open;
}

Node* N8_Node (nop_t Op, int Size, Node* A, Node* B)
{
    Node* N = xmalloc (sizeof (Node));
    memset (N, 0, sizeof (*N));
    N->Op = Op;
    N->Size = Size;
    N->A = A;
    N->B = B;
    return N;
}

Node* N8_Const (int64_t V, int Size)
{
    Node* N = N8_Node (N_CONST, Size, 0, 0);
    N->V = Size == 1 ? (V & 0xFF) : Size == 2 ? (V & 0xFFFF) : (int64_t) (V & 0xFFFFFFFFL);
    return N;
}

Node* N8_Addr (Sym8* S, int64_t V)
{
    Node* N = N8_Node (N_ADDR, 2, 0, 0);
    N->S = S;
    N->V = V;
    return N;
}

Node* N8_Reg (Fn* F, int R)
{
    Node* N = N8_Node (N_VREG, F->V[R].Size, 0, 0);
    N->R = R;
    return N;
}

Node* N8_Ext (Node* A, int Size, int Uns)
{
    Node* N;
    if (A->Size >= Size) {
        return A;
    }
    N = N8_Node (N_EXT, Size, A, 0);
    N->Uns = Uns != 0;
    return N;
}

Node* N8_Lo (Node* A, int Size)
{
    if (A->Size <= Size) {
        return A;
    }
    if (A->Op == N_EXT && A->A->Size >= Size) {
        return N8_Lo (A->A, Size);
    }
    if (A->Op == N_CONST) {
        return N8_Const (A->V, Size);
    }
    return N8_Node (N_LO, Size, A, 0);
}

int N8_NewReg (Fn* F, int Size)
{
    if (F->VCount == F->VMax) {
        F->VMax = F->VMax ? 2 * F->VMax : 32;
        F->V = xrealloc (F->V, F->VMax * sizeof (VReg));
    }
    memset (&F->V[F->VCount], 0, sizeof (VReg));
    F->V[F->VCount].Size = Size;
    F->V[F->VCount].Loc = -1;
    return F->VCount++;
}

int N8_NewLabel (void)
{
    return GetLocalLabel ();
}

Stmt* N8_NewStmt (sop_t Op)
{
    Stmt* S = xmalloc (sizeof (Stmt));
    memset (S, 0, sizeof (*S));
    S->Op = Op;
    S->R = -1;
    return S;
}

void N8_InsertStmt (Fn* F, int At, Stmt* S)
{
    if (F->StCount == F->StMax) {
        F->StMax = F->StMax ? 2 * F->StMax : 64;
        F->St = xrealloc (F->St, F->StMax * sizeof (Stmt*));
    }
    memmove (F->St + At + 1, F->St + At, (F->StCount - At) * sizeof (Stmt*));
    F->St[At] = S;
    ++F->StCount;
}

void N8_AddStmt (Fn* F, Stmt* S)
{
    N8_InsertStmt (F, F->StCount, S);
}

/*****************************************************************************/
/*                         from the record to trees                          */
/*****************************************************************************/

/* The recorded operations work on cc65's primary register and its C stack. Here the primary register (P) and each value pushed
** are trees that have not been evaluated yet; a statement that could change what they read makes them first be put into registers.
*/

static Fn* F;                           /* the function in work */
static Node* P;                         /* the primary register */
static struct { Node* N; int Size, Off; } Stk[512];
static int SN;
static Node* Saved[32];
static int SavedCount;
static unsigned char* Live;             /* bytes of the primary register used after an operation, 0: none */
static int PhiReg[0x10000];             /* register for the primary register at a label */
static int PhiFn[0x10000];
static int FnNo;

static int PrimUse (const ROp* O)
/* How many bytes of the primary register an operation reads */
{
    int W = SizeOfFlags (O->Flags);
    if (W == 1 && (O->Flags & CF_FORCECHAR) == 0) {
        W = 2;
    }
    switch (O->Op) {
        case R_TRUEJUMP: case R_FALSEJUMP:
            return 2;
        case R_GETIND: case R_ADDEQIND: case R_SUBEQIND: case R_ADDADDRLOCAL: case R_ADDADDRSTATIC: case R_REGINT: case R_REGCHAR:
            return 2;
        case R_REGLONG:
            return SizeOfFlags (O->Flags) == 4 ? 4 : 2;
        case R_ADDLOCAL: case R_ADDSTATIC:
            return SizeOfFlags (O->Flags) == 4 ? 4 : 2;
        case R_PUTSTATIC: case R_PUTIND:
            return SizeOfFlags (O->Flags) == 1 ? 1 : W;
        case R_PUTLOCAL: case R_PUSH:
            return (O->Flags & CF_CONST) ? 0 : W;
        case R_ADDEQSTATIC: case R_ADDEQLOCAL: case R_SUBEQSTATIC: case R_SUBEQLOCAL:
            return (O->Flags & CF_CONST) ? 0 : W;
        case R_SAVE: case R_TEST: case R_SWAP: case R_ADD: case R_SUB: case R_RSUB: case R_MUL: case R_DIV: case R_MOD: case R_OR:
        case R_XOR: case R_AND: case R_ASR: case R_ASL: case R_NEG: case R_BNEG: case R_COM: case R_INC: case R_DEC: case R_EQ:
        case R_NE: case R_LT: case R_LE: case R_GT: case R_GE:
            return W;
        case R_CALL:
            return O->LastFlags ? SizeOfFlags (O->LastFlags) : 0;
        case R_CALLIND:
            return (O->Flags & CF_ADDRMASK) != CF_STACK ? 2 : O->LastFlags ? SizeOfFlags (O->LastFlags) : 0;
        case R_SWITCH:
            return O->Val == 3 ? 4 : O->Val;
        case R_LEAVE:
            return 0;
        default:
            return 0;
    }
}

static int PrimDef (const ROp* O)
/* Does the operation set the primary register? */
{
    switch (O->Op) {
        case R_LABEL: case R_ENTER: case R_LEAVE: case R_PUTSTATIC: case R_PUTIND: case R_TOSLONG: case R_TOSINT: case R_SAVE:
        case R_TEST: case R_PUSH: case R_JUMP: case R_TRUEJUMP: case R_FALSEJUMP: case R_DROP: case R_INITAUTO: case R_INITSTATIC:
        case R_SWITCH: case R_LOCAL:
            return 0;
        case R_PUTLOCAL:
            return (O->Flags & CF_CONST) != 0;
        default:
            return 1;
    }
}

static void PrimLiveness (void)
{
    static int At[0x10000];
    int I, Change;
    unsigned char* Before = xmalloc (F->OpCount + 1);
    Live = xmalloc (F->OpCount + 1);
    memset (Before, 0, F->OpCount + 1);
    memset (Live, 0, F->OpCount + 1);
    for (I = 0; I < F->OpCount; ++I) {
        if (F->Ops[I].Op == R_LABEL) {
            At[F->Ops[I].Label & 0xFFFF] = I;
        }
    }
    do {
        Change = 0;
        for (I = F->OpCount - 1; I >= 0; --I) {
            const ROp* O = &F->Ops[I];
            int After, B, U;
            if (O->Op == R_JUMP) {
                if ((int) O->Label == F->RetLab) {
                    After = F->RetSize;
                } else {
                    After = Before[At[O->Label & 0xFFFF]];
                }
            } else if (O->Op == R_SWITCH || O->Op == R_LEAVE || (O->Op == R_LABEL && (int) O->Label == F->RetLab)) {
                After = 0;
            } else {
                After = Before[I + 1];
                if (O->Op == R_TRUEJUMP || O->Op == R_FALSEJUMP) {
                    B = Before[At[O->Label & 0xFFFF]];
                    After = B > After ? B : After;
                }
            }
            Live[I] = After;
            U = PrimUse (O);
            B = PrimDef (O) ? U : (U > After ? U : After);
            if (B != Before[I]) {
                Before[I] = B;
                Change = 1;
            }
        }
    } while (Change);
    xfree (Before);
}

static int IsLeaf (const Node* N)
{
    return N->Op == N_CONST || N->Op == N_ADDR || N->Op == N_VREG || (N->Op == N_EXT && IsLeaf (N->A));
}

static void Assign (int R, Node* N)
{
    Stmt* S = N8_NewStmt (S_ASSIGN);
    S->A = N;
    S->R = R;
    N8_AddStmt (F, S);
}

static Node* Leaf (Node* N)
/* Evaluate the tree now, if it is more than a register or a constant */
{
    int R;
    if (N == 0 || IsLeaf (N)) {
        return N;
    }
    if (N->Op == N_EXT) {
        return N8_Ext (Leaf (N->A), N->Size, N->Uns);
    }
    R = N8_NewReg (F, N->Size);
    F->V[R].Ptr = N8_IsCPointer (F, N);
    Assign (R, N);
    return N8_Reg (F, R);
}

static const Node* BaseOf (const Node* A)
/* The object an address belongs to: an ADDR node, a CONST node, or 0 if it is not known */
{
    if (A->Op == N_ADDR || A->Op == N_CONST) {
        return A;
    }
    if (A->Op == N_ADD) {
        const Node* X = BaseOf (A->A);
        if (X && X->Op == N_ADDR) {
            return X;
        }
        X = BaseOf (A->B);
        if (X && X->Op == N_ADDR) {
            return X;
        }
    }
    return 0;
}

static int MayAlias (const Node* L, const Node* S)
/* May a load from L read what a store to S changes? */
{
    const Node* X = BaseOf (L);
    const Node* Y = BaseOf (S);
    if (X && Y) {
        if (X->Op != Y->Op) {
            return 0;
        }
        if (X->Op == N_CONST) {
            return 1;
        }
        return X->S == Y->S;
    }
    return 1;
}

static int Reads (const Node* N, const Node* Addr)
/* Does the tree read memory that a store to Addr (0: anything) may change? */
{
    if (N == 0) {
        return 0;
    }
    if (N->Op == N_LOAD && (Addr == 0 || MayAlias (N->A, Addr))) {
        return 1;
    }
    return Reads (N->A, Addr) || Reads (N->B, Addr);
}

static void Settle (const Node* Addr, int WithP)
/* Memory at Addr (0: anywhere) is about to change: evaluate the pending trees that read it */
{
    int I;
    for (I = 0; I < SN; ++I) {
        if (Reads (Stk[I].N, Addr)) {
            Stk[I].N = Leaf (Stk[I].N);
        }
    }
    for (I = 0; I < SavedCount; ++I) {
        if (Reads (Saved[I], Addr)) {
            Saved[I] = Leaf (Saved[I]);
        }
    }
    if (WithP && P && Reads (P, Addr)) {
        P = Leaf (P);
    }
}

static void SettleAll (void)
/* A block ends */
{
    int I;
    for (I = 0; I < SN; ++I) {
        Stk[I].N = Leaf (Stk[I].N);
    }
    for (I = 0; I < SavedCount; ++I) {
        Saved[I] = Leaf (Saved[I]);
    }
}

static Node* ToSize (Node* N, int Size, int Uns)
{
    if (N == 0) {
        return N8_Const (0, Size);
    }
    return N->Size > Size ? N8_Lo (N, Size) : N8_Ext (N, Size, Uns);
}

static int OpSize (unsigned Flags)
/* The size an arithmetic operation works with */
{
    int S = SizeOfFlags (Flags);
    return S == 1 && (Flags & CF_FORCECHAR) == 0 ? 2 : S;
}

static void Push (Node* N, int Size, int Off)
{
    CHECK (SN < 512);
    Stk[SN].N = N;
    Stk[SN].Size = Size;
    Stk[SN++].Off = Off;
}

static Node* Pop (void)
{
    if (SN == 0) {
        Internal ("n816: '%s': nothing on the stack", F->Name);
    }
    return Stk[--SN].N;
}

static Node* Load (Node* Addr, unsigned Flags)
/* A load, as the primary register gets it: a char is extended */
{
    int Size = SizeOfFlags (Flags);
    Node* N = N8_Node (N_LOAD, Size, Addr, 0);
    N->Vol = (Flags & CF_VOLATILE) != 0 || (Addr->Op == N_CONST && (Addr->V & 0xFF00) == 0xD000);
    N->Uns = (Flags & CF_POINTER) != 0 && Size == 2;
    if (N->Vol) {                       /* (from here on it is read once, whatever becomes of the value: see N8_Optimize) */
        N = Leaf (N);
    }
    return Size == 1 ? N8_Ext (N, 2, (Flags & CF_UNSIGNED) != 0) : N;
}

static void StoreTo (Node* Addr, Node* Value, unsigned Flags, int PLive)
{
    int Size = SizeOfFlags (Flags);
    Stmt* S = N8_NewStmt (S_STORE);
    Settle (Addr, PLive);
    S->Op = S_STORE;
    S->Size = Size;
    S->Vol = (Flags & CF_VOLATILE) != 0 || (Addr->Op == N_CONST && (Addr->V & 0xFF00) == 0xD000);
    S->A = Addr;
    S->B = ToSize (Value, Size, 1);
    N8_AddStmt (F, S);
}

static Node* Plus (Node* A, int64_t V)
{
    if (V == 0) {
        return A;
    }
    if (A->Op == N_ADDR) {
        return N8_Addr (A->S, A->V + V);
    }
    if (A->Op == N_CONST) {
        return N8_Const (A->V + V, A->Size);
    }
    return N8_Node (N_ADD, A->Size, A, N8_Const (V, A->Size));
}

static Node* StaticAddr (unsigned Flags, uintptr_t Label, int64_t Offs)
{
    char Buf[300];
    switch (Flags & CF_ADDRMASK) {
        case CF_STATIC:
            return N8_Addr (N8_DataSym (F, (unsigned) Label), Offs);
        case CF_LITERAL:
            return N8_Addr (N8_Sym (PooledLiteralLabelName ((unsigned) Label)), Offs);
        case CF_EXTERNAL:
            sprintf (Buf, "_%.250s", (const char*) Label);
            return N8_Addr (N8_Sym (Buf), Offs);
        case CF_ABSOLUTE:
            return N8_Const ((int64_t) Label + Offs, 2);
        default:
            Internal ("n816: address type %04X", Flags);
            return 0;
    }
}

static Node* LocalAddr (int Off, const ROp* O)
/* The address of the automatic variable or parameter at the offset. O: it may say of which one */
{
    Sym8* S;
    for (S = F->Locals; O && O->Val && S; S = S->Next) {
        if (S->Active && S->Off == (int) O->Label) {
            return N8_Addr (S, Off - S->Off);
        }
    }
    for (S = F->Locals; S; S = S->Next) {
        if (S->Active && Off >= S->Off && Off < S->Off + S->Size) {
            return N8_Addr (S, Off - S->Off);
        }
    }
    for (S = F->Locals; S; S = S->Next) {               /* just behind it, or an array of no size */
        if (S->Active && Off >= S->Off && Off <= S->Off + S->Size) {
            return N8_Addr (S, Off - S->Off);
        }
    }
    Internal ("n816: '%s': no variable at %d", F->Name, Off);
    return 0;
}

static void Binary (const ROp* O, nop_t Signed, nop_t Unsigned)
/* P = pushed value OP P, or P OP constant */
{
    int Uns = (O->Flags & CF_UNSIGNED) != 0;
    int Const = (O->Flags & CF_CONST) != 0;
    int Size = OpSize (O->Flags);
    nop_t Op = Uns ? Unsigned : Signed;
    Node* A;
    Node* B;
    if (Size == 1 && (!Const || Signed == N_DIV || Signed == N_MOD)) {
        Size = 2;
    }
    if (Const) {
        A = P;
        B = N8_Const ((int64_t) O->Val, Size);
    } else {
        A = Pop ();
        B = P;
    }
    A = ToSize (A, Size, Uns);
    B = ToSize (B, Size, Uns);
    P = N8_Node (Op, IS_CMP (Op) ? 2 : Size, A, B);
}

static int Power2 (uint64_t V)
{
    int I;
    for (I = 0; I < 32; ++I) {
        if (V == UINT64_C (1) << I) {
            return I;
        }
    }
    return -1;
}

static void AddEq (const ROp* O, int Live, Node* Addr, int Minus)
/* *Addr += value */
{
    unsigned Flags = O->Flags;
    int Size = SizeOfFlags (Flags);
    int Uns = (Flags & CF_UNSIGNED) != 0;
    Node* V = (Flags & CF_CONST) || O->Op == R_ADDEQIND || O->Op == R_SUBEQIND ? N8_Const ((int64_t) O->Val, Size) : ToSize (P, Size, Uns);
    Node* Old = N8_Lo (Load (Addr, Flags), Size);
    Node* New = N8_Node (Minus ? N_SUB : N_ADD, Size, Old, V);
    if (Live) {
        New = Leaf (New);
    }
    StoreTo (Addr, New, Flags, 0);
    P = Size == 1 ? N8_Ext (New, 2, Uns) : New;
}

static void Jump (int L)
{
    Stmt* S = N8_NewStmt (S_JUMP);
    S->L = L;
    N8_AddStmt (F, S);
}

static void SetPhi (int L, int Width)
/* The primary register is used behind the label */
{
    L &= 0xFFFF;
    if (PhiFn[L] != FnNo) {
        PhiFn[L] = FnNo;
        PhiReg[L] = N8_NewReg (F, Width == 4 ? 4 : 2);
        F->V[PhiReg[L]].Phi = 1;
    }
    Assign (PhiReg[L], ToSize (P, F->V[PhiReg[L]].Size, 1));
}

static void Call (const ROp* O, int PLive)
{
    Stmt* S = N8_NewStmt (S_CALL);
    int Bytes = (int) O->Val;
    int First = SN;
    int I, N;
    Node* Fun = 0;
    if (O->Op == R_CALLIND) {
        if ((O->Flags & CF_ADDRMASK) == CF_STACK) {      /* the pointer was pushed before the arguments */
            for (I = 0; I < SN && Stk[I].Off != O->Offs; ++I) {
            }
            CHECK (I < SN);
            Fun = Stk[I].N;
        } else {
            Fun = P;
        }
        S->A = ToSize (Fun, 2, 1);
    } else {
        char Buf[300];
        sprintf (Buf, "_%.250s", (const char*) O->Label);
        S->S = N8_Sym (Buf);
        S->S->Func = 1;
    }
    while (Bytes > 0) {
        --First;
        CHECK (First >= 0);
        Bytes -= Stk[First].Size;
    }
    CHECK (Bytes == 0);
    N = SN - First;
    S->Arg = xmalloc ((N + 1) * sizeof (Node*));
    for (I = 0; I < N; ++I) {
        S->Arg[I] = ToSize (Stk[First + I].N, Stk[First + I].Size, 1);
    }
    SN = First;
    S->Variadic = (O->Flags & CF_FIXARGC) == 0 && (O->Op == R_CALL || (O->Flags & CF_ADDRMASK) != CF_STACK);
    if (O->LastFlags) {
        S->Arg[N++] = ToSize (P, SizeOfFlags (O->LastFlags), (O->LastFlags & CF_UNSIGNED) != 0);
        S->Last = 1;
    }
    S->Count = N;
    if (S->S && strcmp (S->S->Name, "_memcpy") == 0 && N == 3 && S->Arg[2]->Op == N_CONST && S->Arg[2]->V > 0) {
        /* (also what the parser makes of a struct's assignment) */
        Stmt* C = N8_NewStmt (S_COPY);
        Node* To = S->Arg[0];
        if (PLive) {
            To = Leaf (To);
        }
        Settle (0, 0);
        C->A = To;
        C->B = S->Arg[1];
        C->N = S->Arg[2]->V;
        N8_AddStmt (F, C);
        P = To;
        return;
    }
    Settle (0, 0);
    if (!O->RetVoid && PLive) {
        int Size = SizeOfFlags (O->RetFlags);
        S->Size = Size;
        S->R = N8_NewReg (F, Size == 4 ? 4 : 2);
        F->V[S->R].Narrow = Size == 1;
        F->V[S->R].Uns = (O->RetFlags & CF_UNSIGNED) != 0;
        P = N8_Reg (F, S->R);
    } else {
        P = 0;
    }
    N8_AddStmt (F, S);
}

static void Return (Node* V)
{
    Stmt* S = N8_NewStmt (S_RET);
    if (F->RetSize && V) {
        S->A = ToSize (V, F->RetSize, 1);
    }
    N8_AddStmt (F, S);
}

static int Reachable (void)
/* Can control get to the end of the statements so far? */
{
    const Stmt* S;
    if (F->StCount == 0) {
        return 1;
    }
    S = F->St[F->StCount - 1];
    return S->Op != S_JUMP && S->Op != S_RET && S->Op != S_SWITCH;
}

static void Copy (Node* To, Node* From, int64_t Count)
{
    Stmt* S = N8_NewStmt (S_COPY);
    Settle (To, 0);
    S->A = To;
    S->B = From;
    S->N = Count;
    N8_AddStmt (F, S);
}

static void Step (int At)
{
    const ROp* O = &F->Ops[At];
    int PLive = Live[At];
    int Size = OpSize (O->Flags);
    int Uns = (O->Flags & CF_UNSIGNED) != 0;
    Stmt* S;
    Node* N;
    int K;

    while (SN > 0 && Stk[SN - 1].Off < O->SP) {         /* dropped */
        --SN;
    }
    if (P == 0 && PrimUse (O)) {
        P = N8_Const (0, 2);            /* (what no code can get to, or a value never set) */
    }
    if (PLive && P && !PrimDef (O) && O->Op != R_LABEL) {
        P = Leaf (P);                   /* used here and later */
    }

    switch (O->Op) {

        case R_LOCAL: {
            Sym8* L;
            for (L = F->Locals; L; L = L->Next) {       /* the places below are free again: a block ended */
                if (L->Off < ((Sym8*) O->P)->Off + ((Sym8*) O->P)->Size) {
                    L->Active = 0;
                }
            }
            ((Sym8*) O->P)->Active = 1;
            break; }

        case R_ENTER: case R_DROP: case R_TEST:
            break;

        case R_LABEL:
            if ((int) O->Label == F->RetLab) {
                if (Reachable ()) {
                    Return (F->IsMain && P && P->Op == N_CONST ? P : 0);
                }
                P = 0;
                break;
            }
            SettleAll ();
            K = PLive;
            if (K && Reachable ()) {
                SetPhi ((int) O->Label, K);
            }
            S = N8_NewStmt (S_LABEL);
            S->L = (int) O->Label;
            N8_AddStmt (F, S);
            if (K) {
                int L = S->L & 0xFFFF;
                if (PhiFn[L] != FnNo) {                 /* only reached from below, or not at all */
                    PhiFn[L] = FnNo;
                    PhiReg[L] = N8_NewReg (F, K == 4 ? 4 : 2);
                    F->V[PhiReg[L]].Phi = 1;
                }
                P = N8_Reg (F, PhiReg[L]);
            } else {
                P = 0;
            }
            break;

        case R_LEAVE:
            break;

        case R_JUMP:
            if ((int) O->Label == F->RetLab) {
                Return (P);
            } else {
                SettleAll ();
                if (PLive) {
                    SetPhi ((int) O->Label, PLive);
                }
                Jump ((int) O->Label);
            }
            P = 0;
            break;

        case R_TRUEJUMP:
        case R_FALSEJUMP:
            SettleAll ();
            N = P;
            if (PLive) {
                SetPhi ((int) O->Label, PLive);
            }
            S = N8_NewStmt (S_BRANCH);
            S->A = N;
            S->L = (int) O->Label;
            S->Sense = O->Op == R_TRUEJUMP;
            N8_AddStmt (F, S);
            break;

        case R_GETIMMED:
            if (O->Flags & CF_CONST) {
                P = N8_Const ((int64_t) O->Val, OpSize (O->Flags));
                if (P->Size == 1) {
                    P = N8_Const (P->V, 2);             /* (the high byte is not used) */
                }
            } else {
                P = StaticAddr (O->Flags, (uintptr_t) O->Val, O->Offs);
            }
            break;

        case R_GETSTATIC:
            P = Load (StaticAddr (O->Flags, O->Label, O->Offs), O->Flags);
            break;

        case R_GETLOCAL:
            for (K = 0; K < SN; ++K) {
                if (Stk[K].Off == O->Offs) {            /* a value that was pushed: a function's address */
                    break;
                }
            }
            P = K < SN ? Stk[K].N : Load (LocalAddr (O->Offs, 0), O->Flags);
            break;

        case R_GETIND:
            P = Load (Plus (ToSize (P, 2, 1), O->Offs), O->Flags);
            break;

        case R_LEASP:
            P = LocalAddr (O->Offs, O);
            break;

        case R_LEAVARIADIC:
            if (F->VArgBase < 0) {
                F->VArgBase = N8_NewReg (F, 2);
            }
            P = Plus (N8_Reg (F, F->VArgBase), O->Offs);
            break;

        case R_PUTSTATIC:
            StoreTo (StaticAddr (O->Flags, O->Label, O->Offs), P, O->Flags, 0);
            break;

        case R_PUTLOCAL:
            if (O->Flags & CF_CONST) {
                P = N8_Const ((int64_t) O->Val, SizeOfFlags (O->Flags) == 4 ? 4 : 2);
            }
            StoreTo (LocalAddr (O->Offs, 0), P, O->Flags, 0);
            break;

        case R_PUTIND:
            N = Pop ();
            StoreTo (Plus (N, O->Offs), P, O->Flags, 0);
            break;

        case R_TOSLONG:
            CHECK (SN > 0);
            if (Stk[SN - 1].Size != 4) {
                Stk[SN - 1].N = N8_Ext (Stk[SN - 1].N, 4, Uns);
                Stk[SN - 1].Off -= 4 - Stk[SN - 1].Size;
                Stk[SN - 1].Size = 4;
            }
            break;

        case R_TOSINT:
            CHECK (SN > 0);
            if (Stk[SN - 1].Size == 4) {
                Stk[SN - 1].N = N8_Lo (Stk[SN - 1].N, 2);
                Stk[SN - 1].Off += 2;
                Stk[SN - 1].Size = 2;
            }
            break;

        case R_REGCHAR:                                 /* to a char, extended to an int again */
            P = N8_Ext (N8_Lo (P, 1), 2, Uns);
            break;

        case R_REGINT:
        case R_REGLONG:
            if (Size == 1) {
                P = N8_Ext (N8_Lo (P, 1), 2, Uns);
            }
            P = ToSize (P, O->Op == R_REGLONG ? 4 : 2, Uns);
            break;

        case R_ADDLOCAL:
        case R_ADDSTATIC:
            N = Load (O->Op == R_ADDLOCAL ? LocalAddr (O->Offs, 0) : StaticAddr (O->Flags, O->Label, O->Offs), O->Flags);
            K = SizeOfFlags (O->Flags) == 4 ? 4 : 2;
            P = N8_Node (N_ADD, K, ToSize (P, K, Uns), N);
            break;

        case R_ADDEQSTATIC: case R_SUBEQSTATIC:
            AddEq (O, PLive, StaticAddr (O->Flags, O->Label, O->Offs), O->Op == R_SUBEQSTATIC);
            break;

        case R_ADDEQLOCAL: case R_SUBEQLOCAL:
            AddEq (O, PLive, LocalAddr (O->Offs, 0), O->Op == R_SUBEQLOCAL);
            break;

        case R_ADDEQIND: case R_SUBEQIND:
            AddEq (O, PLive, Plus (Leaf (ToSize (P, 2, 1)), O->Offs), O->Op == R_SUBEQIND);
            break;

        case R_ADDADDRLOCAL:
            P = N8_Node (N_ADD, 2, LocalAddr (O->Offs, O), ToSize (P, 2, 1));
            break;

        case R_ADDADDRSTATIC:
            P = N8_Node (N_ADD, 2, StaticAddr (O->Flags, O->Label, O->Offs), ToSize (P, 2, 1));
            break;

        case R_SAVE:
            CHECK (SavedCount < 32);
            Saved[SavedCount++] = PLive ? P : Leaf (P);
            break;

        case R_RESTORE:
            CHECK (SavedCount > 0);
            P = Saved[--SavedCount];
            break;

        case R_PUSH:
            Size = OpSize (O->Flags);
            Push ((O->Flags & CF_CONST) ? N8_Const ((int64_t) O->Val, Size) : ToSize (P, Size, Uns), Size, O->SP - Size);
            break;

        case R_SWAP:
            N = Pop ();
            Push (P, OpSize (O->Flags), O->SP);
            P = N;
            break;

        case R_CALL: case R_CALLIND:
            Call (O, PLive);
            break;

        case R_ADD:  Binary (O, N_ADD, N_ADD);  break;
        case R_SUB:  Binary (O, N_SUB, N_SUB);  break;
        case R_RSUB:
            N = Pop ();
            P = N8_Node (N_SUB, Size, ToSize (P, Size, Uns), ToSize (N, Size, Uns));
            break;
        case R_MUL:
            Binary (O, N_MUL, N_MUL);
            P->Uns = O->Offs != 0;
            break;
        case R_DIV:
            K = (O->Flags & CF_CONST) && Uns ? Power2 (O->Val) : -1;
            if (K >= 0) {
                Size = Size == 1 ? 2 : Size;
                P = ToSize (P, Size, Uns);
                P = N8_Node (N_SHR, Size, P, N8_Const (K, 2));
            } else {
                Binary (O, N_DIV, N_UDIV);
            }
            break;
        case R_MOD:
            K = (O->Flags & CF_CONST) && Uns && O->Val != 0xFFFFFFFFUL ? Power2 (O->Val) : -1;
            if (K >= 0) {
                P = ToSize (P, Size, Uns);
                P = N8_Node (N_AND, Size, P, N8_Const ((int64_t) O->Val - 1, Size));
            } else {
                Binary (O, N_MOD, N_UMOD);
            }
            break;
        case R_OR:   Binary (O, N_OR, N_OR);    break;
        case R_XOR:  Binary (O, N_XOR, N_XOR);  break;
        case R_AND:  Binary (O, N_AND, N_AND);  break;

        case R_ASR:
        case R_ASL:
            Size = Size == 1 ? 2 : Size;
            if (O->Flags & CF_CONST) {
                N = N8_Const ((int64_t) (O->Val & (Size == 4 ? 0x1F : 0x0F)), 2);
                P = ToSize (P, Size, Uns);
            } else {
                N = ToSize (P, 2, 1);
                P = ToSize (Pop (), Size, Uns);
            }
            P = N8_Node (O->Op == R_ASL ? N_SHL : Uns ? N_SHR : N_ASR, Size, P, N);
            break;

        case R_NEG:  P = N8_Node (N_NEG, Size, ToSize (P, Size, Uns), 0);  break;
        case R_COM:  P = N8_Node (N_COM, Size, ToSize (P, Size, Uns), 0);  break;

        case R_BNEG:
            K = SizeOfFlags (O->Flags);
            P = N8_Node (N_EQ, 2, ToSize (P, K, Uns), N8_Const (0, K));
            break;

        case R_INC:
        case R_DEC:
            P = ToSize (P, Size, Uns);
            P = N8_Node (O->Op == R_INC ? N_ADD : N_SUB, Size, P, N8_Const ((int64_t) O->Val, Size));
            break;

        case R_EQ:   Binary (O, N_EQ, N_EQ);    break;
        case R_NE:   Binary (O, N_NE, N_NE);    break;
        case R_LT:   Binary (O, N_LT, N_ULT);   break;
        case R_LE:   Binary (O, N_LE, N_ULE);   break;
        case R_GT:   Binary (O, N_GT, N_UGT);   break;
        case R_GE:   Binary (O, N_GE, N_UGE);   break;

        case R_INITAUTO:
            Copy (LocalAddr (O->SP, 0), N8_Addr (N8_DataSym (F, (unsigned) O->Label), 0), (int64_t) O->Val);
            break;

        case R_INITSTATIC:
            Copy (N8_Addr (N8_DataSym (F, (unsigned) O->Offs), 0), N8_Addr (N8_DataSym (F, (unsigned) O->Label), 0), (int64_t) O->Val);
            break;

        case R_SWITCH: {
            const Cases* C = O->P;
            SettleAll ();
            S = N8_NewStmt (S_SWITCH);
            S->A = ToSize (P, (int) O->Val, 1);
            S->L = (int) O->Label;
            S->Count = C->Count;
            S->CaseV = C->V;
            S->CaseL = C->L;
            N8_AddStmt (F, S);
            P = 0;
            break; }

        case R_ASM:
            Settle (0, 0);
            S = N8_NewStmt (S_ASM);
            S->Text = O->P;
            S->A = P ? ToSize (P, 2, 1) : 0;
            S->Size = 2;
            P = 0;
            if (PLive) {
                S->R = N8_NewReg (F, 2);
                P = N8_Reg (F, S->R);
            }
            N8_AddStmt (F, S);
            break;

        default:
            Internal ("n816: operation %d", O->Op);
    }
    if (P && P->Size == 1) {
        P = N8_Ext (P, 2, Uns);
    }
}

void N8_Build (Fn* Func)
{
    int I;
    F = Func;
    ++FnNo;
    SN = SavedCount = 0;
    P = 0;
    PrimLiveness ();
    for (I = 0; I < F->OpCount; ++I) {
        Step (I);
    }
    if (Reachable ()) {
        Return (0);
    }
    xfree (Live);
}
