/*****************************************************************************/
/*                                                                           */
/*                                 n816opt.c                                 */
/*                                                                           */
/*             65816 code generator: simpler trees and statements            */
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



/* n816opt.c - 65816 code generator, part 2: makes a function's trees and statements simpler. See n816.h */

#include <stdlib.h>
#include <string.h>

/* common */
#include "check.h"
#include "xmalloc.h"

/* cc65 */
#include "error.h"
#include "codeseg.h"
#include "n816.h"
#include "segments.h"

#define MIN16   (-INT64_C (32768))
#define MAX16   INT64_C (32767)
#define MIN32   (-INT64_C (2147483648))
#define MAX32   INT64_C (2147483647)

static Fn* F;                           /* the function in work */

static int64_t Mask (int Size)
{
    return Size == 1 ? 0xFFL : Size == 2 ? 0xFFFFL : 0xFFFFFFFFL;
}

static int64_t Signed (int64_t V, int Size)
{
    return Size == 1 ? (int64_t) (signed char) V : Size == 2 ? (int64_t) (short) V : (int64_t) (int) V;
}

int N8_Power2 (uint64_t V)
{
    int I;
    for (I = 0; I < 32; ++I) {
        if (V == UINT64_C (1) << I) {
            return I;
        }
    }
    return -1;
}

/*****************************************************************************/
/*                              questions on trees                           */
/*****************************************************************************/

int N8_SameTree (const Node* A, const Node* B)
{
    if (A == B) {
        return 1;
    }
    if (A == 0 || B == 0 || A->Op != B->Op || A->Size != B->Size || A->Vol || B->Vol) {
        return 0;
    }
    switch (A->Op) {
        case N_CONST:   return A->V == B->V;
        case N_ADDR:    return A->V == B->V && A->S == B->S && A->R == B->R;
        case N_VREG:    return A->R == B->R && A->V == B->V;
        case N_EXT:     return A->Uns == B->Uns && N8_SameTree (A->A, B->A);
        default:        return N8_SameTree (A->A, B->A) && N8_SameTree (A->B, B->B);
    }
}

int N8_HasLoad (const Node* N, int VolatileOnly)
{
    if (N == 0) {
        return 0;
    }
    if (N->Op == N_LOAD && (!VolatileOnly || N->Vol)) {
        return 1;
    }
    return N8_HasLoad (N->A, VolatileOnly) || N8_HasLoad (N->B, VolatileOnly);
}

int N8_IsCPointer (const Fn* F, const Node* N)
/* Is the value one that the C program has as a pointer? The address of an object, then. (Sums on the way to an address may be anything:
** in p[i + j] p + i can be below p's object, even below 0.)
*/
{
    return N->Op == N_ADDR || (N->Op == N_LOAD && N->Uns && N->Size == 2) || (N->Op == N_VREG && F->V[N->R].Ptr && N->V == 0);
}

int N8_CountIn (const Node* N, const Node* What)
{
    return N == 0 ? 0 : N8_SameTree (N, What) ? 1 : N8_CountIn (N->A, What) + N8_CountIn (N->B, What);
}

Node* N8_Instead (Node* N, const Node* What, Node* By)
{
    Node* A;
    Node* B;
    if (N == 0) {
        return N;
    }
    if (N8_SameTree (N, What)) {
        return By;
    }
    A = N8_Instead (N->A, What, By);
    B = N8_Instead (N->B, What, By);
    if (A != N->A || B != N->B) {
        Node* M = xmalloc (sizeof (Node));
        *M = *N;
        M->A = A;
        M->B = B;
        return M;
    }
    return N;
}

void N8_StInstead (Stmt* S, const Node* What, Node* By)
{
    int J;
    S->A = N8_Instead (S->A, What, By);
    S->B = N8_Instead (S->B, What, By);
    for (J = 0; S->Op == S_CALL && J < S->Count; ++J) {
        S->Arg[J] = N8_Instead (S->Arg[J], What, By);
    }
}

static int VolatileBytes (const Node* N)
/* The bytes of volatile objects that the tree reads */
{
    return N == 0 ? 0 : (N->Op == N_LOAD && N->Vol ? N->Size : 0) + VolatileBytes (N->A) + VolatileBytes (N->B);
}

int N8_StVolatile (const Stmt* S)
/* The bytes of volatile objects that the statement reads or writes */
{
    int I, N = VolatileBytes (S->A) + VolatileBytes (S->B) + (S->Op == S_STORE && S->Vol ? S->Size : 0);
    for (I = 0; S->Op == S_CALL && I < S->Count; ++I) {
        N += VolatileBytes (S->Arg[I]);
    }
    return N;
}

int N8_Uses (const Node* N, int R)
/* How often does the tree read a register? */
{
    if (N == 0) {
        return 0;
    }
    if (N->Op == N_VREG) {
        return N->R == R;
    }
    return N8_Uses (N->A, R) + N8_Uses (N->B, R);
}

int N8_StUses (const Stmt* S, int R)
{
    int I, N = N8_Uses (S->A, R) + N8_Uses (S->B, R);
    for (I = 0; S->Op == S_CALL && I < S->Count; ++I) {
        N += N8_Uses (S->Arg[I], R);
    }
    return N;
}

/* ---- aliases ---- */

typedef struct { const Node* Base; int64_t Off; int64_t Step; } Place;       /* Base + Off + (some multiple of Step), Step 0: exactly */

static int64_t Gcd (int64_t A, int64_t B)
{
    while (B) {
        int64_t T = A % B;
        A = B;
        B = T;
    }
    return A < 0 ? -A : A;
}

static int64_t LowBit (int64_t V)
{
    V &= 0xFFFF;
    return V & -V;
}

int64_t N8_StepOf (const Node* N)
/* The distance from the beginning of an object to the memory that the program names with this value in the address is a constant + a
** multiple of the result (0: it is the constant alone).
**
** Values wrap around at 16 bits. A multiple of a power of two is one behind that as well: this needs no more proof. i * 3 is not, 65538
** is 2. But where the parser multiplied an index by the size of an element (Uns), the C program names an element of an object, and
** that one is a true multiple away, whatever the sum does on its way. A sum has the greatest common divisor of its parts, not the
** smallest of them: 3 and 4 make -1.
*/
{
    switch (N->Op) {
        case N_CONST: {
            int64_t V = Signed (N->V, N->Size);
            return V >= -PULLED_MAX && V <= PULLED_MAX ? llabs (V) : LowBit (V); }
        case N_SHL:     return N->B->Op == N_CONST && N->B->V < 16 ? INT64_C (1) << N->B->V : 1;
        case N_MUL:     return N->B->Op != N_CONST || N->B->V <= 0 ? 1 : N->Uns && N->B->V <= 0x4000 ? N->B->V : LowBit (N->B->V);
        case N_AND:     return N->B->Op == N_CONST && LowBit (N->B->V) ? LowBit (N->B->V) : 1;
        case N_NEG:     return N8_StepOf (N->A);
        case N_ADD: case N_SUB: return Gcd (N8_StepOf (N->A), N8_StepOf (N->B));
        default:        return 1;
    }
}

static int IsPointer (const Node* N)
{
    return N->Op == N_ADDR || (N->Op == N_ADD && (IsPointer (N->A) || IsPointer (N->B)));
}

static Place PlaceOf (const Node* A)
{
    Place P;
    P.Base = 0;
    P.Off = 0;
    P.Step = 0;
    if (A->Op == N_ADDR || A->Op == N_VREG || A->Op == N_LOAD) {
        P.Base = A;
        P.Off = A->Op == N_ADDR ? A->V : 0;
    } else if (A->Op == N_CONST) {
        P.Off = A->V;
    } else if (A->Op == N_ADD) {
        Place X = PlaceOf (A->A);
        Place Y = PlaceOf (A->B);
        const Node* Rest = 0;
        if (Y.Base == 0 && Y.Step == 0) {               /* + a constant */
            X.Off += Signed (Y.Off, 2);
            return X;
        }
        if (IsPointer (A->B)) {
            P = Y;
            Rest = A->A;
        } else if (IsPointer (A->A)) {
            P = X;
            Rest = A->B;
        } else {
            P.Base = A;
            P.Step = 0;
            return P;
        }
        P.Step = Gcd (P.Step, N8_StepOf (Rest));
    } else {
        P.Base = A;
    }
    return P;
}

int N8_MayAlias (const Node* L, int LSize, const Node* S, int SSize)
/* May memory at L be changed by a store to S? (both addresses at the same moment) */
{
    Place X = PlaceOf (L);
    Place Y = PlaceOf (S);
    int XSym = X.Base && X.Base->Op == N_ADDR;
    int YSym = Y.Base && Y.Base->Op == N_ADDR;
    if (LSize <= 0 || SSize <= 0) {
        LSize = SSize = 0x10000;
    }
    if (XSym && YSym && X.Base->S != Y.Base->S) {
        return 0;
    }
    if (XSym != YSym && (XSym ? X.Base->S : Y.Base->S)->Alone) {
        return 0;
    }
    if ((XSym && X.Base->S->Frame && !X.Base->S->Taken && !YSym) || (YSym && Y.Base->S->Frame && !Y.Base->S->Taken && !XSym)) {
        return 0;
    }
    if ((XSym && YSym) || (X.Base == 0 && Y.Base == 0) || (X.Base && Y.Base && !XSym && !YSym && N8_SameTree (X.Base, Y.Base))) {
        /* The distance modulo 65536: in a large array -25536 is 40000. What is next to the base is so for sure, no object is that large */
        int64_t G = Gcd (X.Step, Y.Step);
        int64_t Wrap = llabs (X.Off) > 500 || llabs (Y.Off) > 500 ? 0x10000 : 0;
        int64_t D = Y.Off - X.Off - Wrap;
        for (; D <= Y.Off - X.Off + Wrap; D += 0x10000) {
            int64_t E = G ? ((D % G) + G) % G : D;
            if (G ? E < LSize || E + SSize > G : E < LSize && -E < SSize) {
                return 1;
            }
        }
        return 0;
    }
    if ((X.Base == 0 && X.Step == 0 && YSym) || (Y.Base == 0 && Y.Step == 0 && XSym)) {
        return 0;                       /* a number as the address, and a variable */
    }
    return 1;
}

int N8_Reads (const Node* N, const Node* Addr, int Size)
/* Does the tree read memory that a store of Size bytes to Addr (0: a call, any memory) may change? */
{
    if (N == 0) {
        return 0;
    }
    if (N->Op == N_LOAD) {
        if (Addr) {
            if (N8_MayAlias (N->A, N->Size, Addr, Size)) {
                return 1;
            }
        } else {
            Place X = PlaceOf (N->A);
            if (!(X.Base && X.Base->Op == N_ADDR && X.Base->S->Frame && !X.Base->S->Taken)) {
                return 1;
            }
        }
    }
    return N8_Reads (N->A, Addr, Size) || N8_Reads (N->B, Addr, Size);
}

int N8_Changes (const Stmt* S, const Node* N)
/* May the statement change the value of the tree? */
{
    if (S->R >= 0 && N8_Uses (N, S->R)) {
        return 1;
    }
    switch (S->Op) {
        case S_STORE:   return N8_Reads (N, S->A, S->Size);
        case S_COPY:    return N8_Reads (N, S->A, (int) S->N);
        case S_CALL:
        case S_ASM:     return N8_Reads (N, 0, 0);
        default:        return 0;
    }
}

/*****************************************************************************/
/*                                   ranges                                  */
/*****************************************************************************/

static void Full (int Size, int64_t* Min, int64_t* Max)
{
    *Min = Size == 4 ? MIN32 : MIN16;
    *Max = Size == 4 ? MAX32 : MAX16;
}

static void Fit (int Size, int64_t* Min, int64_t* Max)
{
    if (*Min < (Size == 4 ? MIN32 : MIN16) || *Max > (Size == 4 ? MAX32 : MAX16)) {
        Full (Size, Min, Max);
    }
}

void N8_Range (const Node* N, int64_t* Min, int64_t* Max)
/* The range of the value as a signed number (a value of one byte: 0 to 255) */
{
    int64_t A, B, C, D, K;
    int Const;
    if (N->Size == 1) {
        *Min = N->Op == N_CONST ? N->V : 0;
        *Max = N->Op == N_CONST ? N->V : 255;
        return;
    }
    Full (N->Size, Min, Max);
    switch (N->Op) {
        case N_CONST:
            *Min = *Max = Signed (N->V, N->Size);
            return;
        case N_ADDR: case N_LOAD:
            return;
        case N_VREG:
            if (N->Size != F->V[N->R].Size) {
                return;                 /* half of a long */
            }
            *Min = F->V[N->R].Min;
            *Max = F->V[N->R].Max;
            return;
        case N_LO:
            N8_Range (N->A, &A, &B);
            if (A >= MIN16 && B <= MAX16) {
                *Min = A;
                *Max = B;
            }
            return;
        case N_EXT:
            if (N->A->Size == 1) {
                *Min = N->Uns ? 0 : -128;
                *Max = N->Uns ? 255 : 127;
                if (N->A->Op == N_LO) {
                    N8_Range (N->A->A, &A, &B);
                    if (A >= *Min && B <= *Max) {
                        *Min = A;
                        *Max = B;
                    }
                }
                return;
            }
            N8_Range (N->A, &A, &B);
            if (N->Uns && A < 0) {
                *Min = 0;
                *Max = 65535;
            } else {
                *Min = A;
                *Max = B;
            }
            return;
        default:
            break;
    }
    if (IS_CMP (N->Op)) {
        *Min = 0;
        *Max = 1;
        return;
    }
    N8_Range (N->A, &A, &B);
    if (N->B) {
        N8_Range (N->B, &C, &D);
    } else {
        C = D = 0;
    }
    Const = N->B && N->B->Op == N_CONST;
    K = C;
    switch (N->Op) {
        case N_ADD:     *Min = A + C; *Max = B + D; Fit (N->Size, Min, Max); break;
        case N_SUB:     *Min = A - D; *Max = B - C; Fit (N->Size, Min, Max); break;
        case N_NEG:     *Min = -B; *Max = -A; Fit (N->Size, Min, Max); break;
        case N_COM:     *Min = ~B; *Max = ~A; break;
        case N_MUL: {
            int64_t P = A * C, Q = A * D, R = B * C, S = B * D, T;
            if (N->Size == 4 && (B - A > 0xFFFFFF || D - C > 0xFFFFFF)) {
                break;
            }
            if (P > Q) { T = P; P = Q; Q = T; }
            if (R > S) { T = R; R = S; S = T; }
            *Min = P < R ? P : R;
            *Max = Q > S ? Q : S;
            Fit (N->Size, Min, Max);
            break; }
        case N_AND:
            if (A >= 0 && C >= 0) { *Min = 0; *Max = B < D ? B : D; }
            else if (A >= 0)      { *Min = 0; *Max = B; }
            else if (C >= 0)      { *Min = 0; *Max = D; }
            break;
        case N_OR: case N_XOR:
            if (A >= 0 && C >= 0) {
                int64_t M = B | D;
                M |= M >> 1; M |= M >> 2; M |= M >> 4; M |= M >> 8; M |= M >> 16;
                *Min = 0;
                *Max = M;
            }
            break;
        case N_SHL:
            if (Const && K >= 0 && K < 16 && B - A < 0x10000) { *Min = A * (INT64_C (1) << K); *Max = B * (INT64_C (1) << K); Fit (N->Size, Min, Max); }
            break;
        case N_SHR:
            if (A >= 0)          { *Min = Const ? A >> K : 0; *Max = Const ? B >> K : B; }
            else if (Const && K) { *Min = 0; *Max = Mask (N->Size) >> K; }
            break;
        case N_ASR:
            if (Const) { *Min = A >> K; *Max = B >> K; }
            else       { *Min = A < 0 ? A : 0; *Max = B < 0 ? -1 : B; }
            break;
        case N_DIV:
            if (Const && K > 0) { *Min = A / K; *Max = B / K; }
            break;
        case N_UDIV:
            if (Const && K > 0) {
                if (A >= 0)     { *Min = A / K; *Max = B / K; }
                else if (K > 1) { *Min = 0; *Max = Mask (N->Size) / K; }
            }
            break;
        case N_MOD:
            if (Const && K > 0) { *Min = A >= 0 ? 0 : -(K - 1); *Max = B <= 0 ? 0 : K - 1; }
            break;
        case N_UMOD:
            if (Const && K > 0) { *Min = 0; *Max = A >= 0 && B < K ? B : K - 1; }
            break;
        default:
            break;
    }
}

static int NonNeg (const Node* N)
{
    int64_t A, B;
    N8_Range (N, &A, &B);
    return A >= 0;
}

/*****************************************************************************/
/*                               simpler trees                               */
/*****************************************************************************/

static nop_t Swapped (nop_t Op)
/* a OP b = b Swapped(OP) a */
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

nop_t N8_Inverse (nop_t Op)
{
    switch (Op) {
        case N_EQ:  return N_NE;
        case N_NE:  return N_EQ;
        case N_LT:  return N_GE;
        case N_GE:  return N_LT;
        case N_GT:  return N_LE;
        case N_LE:  return N_GT;
        case N_ULT: return N_UGE;
        case N_UGE: return N_ULT;
        case N_UGT: return N_ULE;
        case N_ULE: return N_UGT;
        default:    return Op;
    }
}

static int IsConst (const Node* N, int64_t V)
{
    return N && N->Op == N_CONST && N->V == V;
}

static int Compare (nop_t Op, int64_t A, int64_t B, int Size)
{
    uint64_t U = (uint64_t) (A & Mask (Size)), W = (uint64_t) (B & Mask (Size));
    A = Signed (A, Size);
    B = Signed (B, Size);
    switch (Op) {
        case N_EQ:  return A == B;
        case N_NE:  return A != B;
        case N_LT:  return A < B;
        case N_GE:  return A >= B;
        case N_GT:  return A > B;
        case N_LE:  return A <= B;
        case N_ULT: return U < W;
        case N_UGE: return U >= W;
        case N_UGT: return U > W;
        case N_ULE: return U <= W;
        default:    return 0;
    }
}

static Node* Fold (const Node* N)
/* The value of an operation with constant operands, 0: none */
{
    int Size = N->A->Size;
    int64_t A = N->A->V, B = N->B ? N->B->V : 0;
    int64_t SA = Signed (A, Size), SB = Signed (B, N->B ? N->B->Size : 2);
    if (IS_CMP (N->Op)) {
        return N8_Const (Compare (N->Op, A, B, Size), N->Size);
    }
    switch (N->Op) {
        case N_ADD:     A = A + B; break;
        case N_SUB:     A = A - B; break;
        case N_AND:     A = A & B; break;
        case N_OR:      A = A | B; break;
        case N_XOR:     A = A ^ B; break;
        case N_SHL:     A = (int64_t) ((uint64_t) A << (B & 31)); break;
        case N_SHR:     A = A >> (B & 31); break;
        case N_ASR:     A = SA >> (B & 31); break;
        case N_ROR:     A = A >> B | A << (Size * 8 - B); break;
        case N_MUL:     A = (int64_t) ((uint64_t) A * (uint64_t) B); break;
        case N_NEG:     A = -A; break;
        case N_COM:     A = ~A; break;
        case N_DIV:     if (SB == 0) return 0; A = SA / SB; break;
        case N_MOD:     if (SB == 0) return 0; A = SA % SB; break;
        case N_UDIV:    if (B == 0) return 0; A = A / B; break;
        case N_UMOD:    if (B == 0) return 0; A = A % B; break;
        default:        return 0;
    }
    return N8_Const (A, N->Size);
}

static Node* Simp (Node* N);

static Node* Widen (const Node* N)
/* An operation on bytes of registers as one of 16 bits with the same value, 0: the value might not be the same */
{
    Node* A;
    Node* B;
    Node* W;
    int64_t Min, Max, V;
    if (N->Op == N_CONST) {
        return N8_Const (N->V, 2);
    }
    if (N->Op == N_LO) {
        N8_Range (N->A, &Min, &Max);
        if (N->A->Op != N_VREG || Min < 0 || Max > 255) {
            return 0;
        }
        return N->A->Size == 2 ? N->A : N8_Lo (N->A, 2);
    }
    switch (N->Op) {
        case N_ADD: case N_SUB: case N_AND: case N_OR: case N_XOR: case N_SHL: case N_SHR: case N_MUL:
            break;
        default:
            return 0;
    }
    A = Widen (N->A);
    if (A == 0) {
        return 0;
    }
    if (N->B->Op == N_CONST) {
        B = N->B;
        V = B->V;
        if (N->Op == N_ADD && V >= 0x80) {
            N8_Range (A, &Min, &Max);
            if (Min + V - 256 >= 0) {
                return Simp (N8_Node (N_ADD, 2, A, N8_Const (V - 256, 2)));
            }
        }
        B = N8_Const (V, 2);
    } else {
        B = Widen (N->B);
        if (B == 0) {
            return 0;
        }
    }
    W = Simp (N8_Node (N->Op, 2, A, B));
    N8_Range (W, &Min, &Max);
    return Min >= 0 && Max <= 255 ? W : 0;
}

static Node* SimpCompare (Node* N)
{
    Node* A = N->A;
    Node* B = N->B;
    int64_t AMin, AMax, BMin, BMax;
    nop_t Op = N->Op;

    if (A->Op == N_CONST) {
        N = N8_Node (Swapped (Op), 2, B, A);
        return SimpCompare (N);
    }
    if (A->Size == 1 && (Op == N_EQ || Op == N_NE || Op >= N_ULT)) {
        Node* X = Widen (A);
        Node* Y = X ? Widen (B) : 0;
        if (Y) {
            return Simp (N8_Node (Op, 2, X, Y));
        }
    }
    if (A->Size > 1) {
        N8_Range (A, &AMin, &AMax);
        N8_Range (B, &BMin, &BMax);
        if (AMin >= 0 && BMin >= 0) {                   /* no signs: the unsigned comparison is cheaper */
            switch (Op) {
                case N_LT: Op = N_ULT; break;
                case N_LE: Op = N_ULE; break;
                case N_GT: Op = N_UGT; break;
                case N_GE: Op = N_UGE; break;
                default: break;
            }
        }
        if ((AMin >= 0 && BMin >= 0) || (Op >= N_EQ && Op < N_ULT)) {
            /* known from the ranges? */
            switch (Op) {
                case N_EQ: if (AMax < BMin || BMax < AMin) return N8_Const (0, 2); break;
                case N_NE: if (AMax < BMin || BMax < AMin) return N8_Const (1, 2); break;
                case N_LT: case N_ULT: if (AMax < BMin) return N8_Const (1, 2); if (AMin >= BMax) return N8_Const (0, 2); break;
                case N_GE: case N_UGE: if (AMax < BMin) return N8_Const (0, 2); if (AMin >= BMax) return N8_Const (1, 2); break;
                case N_GT: case N_UGT: if (AMin > BMax) return N8_Const (1, 2); if (AMax <= BMin) return N8_Const (0, 2); break;
                case N_LE: case N_ULE: if (AMin > BMax) return N8_Const (0, 2); if (AMax <= BMin) return N8_Const (1, 2); break;
                default: break;
            }
        }
        if (A->Size == 4 && AMin >= MIN16 && AMax <= MAX16 && BMin >= MIN16 && BMax <= MAX16) {
            return Simp (N8_Node (Op, 2, N8_Lo (A, 2), N8_Lo (B, 2)));
        }
        if (A->Size == 4 && AMin >= 0 && AMax <= 65535 && BMin >= 0 && BMax <= 65535) {
            return Simp (N8_Node (Op, 2, N8_Lo (A, 2), N8_Lo (B, 2)));          /* (Op is an unsigned one here) */
        }
    }
    if (B->Op == N_CONST) {
        int64_t V = B->V, M = Mask (A->Size), Top = (M >> 1) + 1;
        /* (< and >= are the comparisons the CPU has) */
        if (Op == N_ULE) {
            if (V == M) return N8_Const (1, 2);
            Op = N_ULT; B = N8_Const (V + 1, B->Size);
        } else if (Op == N_UGT) {
            if (V == M) return N8_Const (0, 2);
            Op = N_UGE; B = N8_Const (V + 1, B->Size);
        } else if (Op == N_LE) {
            if (V == Top - 1) return N8_Const (1, 2);
            Op = N_LT; B = N8_Const (V + 1, B->Size);
        } else if (Op == N_GT) {
            if (V == Top - 1) return N8_Const (0, 2);
            Op = N_GE; B = N8_Const (V + 1, B->Size);
        }
        V = B->V;
        if (Op == N_ULT && V == 0) return N8_Const (0, 2);
        if (Op == N_UGE && V == 0) return N8_Const (1, 2);
        if (Op == N_ULT && V == 1) { Op = N_EQ; B = N8_Const (0, B->Size); V = 0; }
        if (Op == N_UGE && V == 1) { Op = N_NE; B = N8_Const (0, B->Size); V = 0; }
        if (Op == N_UGE && V == Top) { Op = N_LT; B = N8_Const (0, B->Size); V = 0; }           /* only the sign counts */
        else if (Op == N_ULT && V == Top) { Op = N_GE; B = N8_Const (0, B->Size); V = 0; }
        if (Op == N_EQ || Op == N_NE) {
            if (V == 0 && IS_CMP (A->Op)) {
                return Op == N_NE ? A : Simp (N8_Node (N8_Inverse (A->Op), 2, A->A, A->B));
            }
            if (V == 0 && A->Op == N_SUB) {
                return Simp (N8_Node (Op, 2, A->A, A->B));
            }
            if (V == 0 && A->Op == N_NEG) {
                return Simp (N8_Node (Op, 2, A->A, B));
            }
            if (A->Op == N_ADD && A->B->Op == N_CONST) {
                return Simp (N8_Node (Op, 2, A->A, N8_Const (V - A->B->V, A->Size)));
            }
            if (A->Op == N_XOR && A->B->Op == N_CONST) {
                return Simp (N8_Node (Op, 2, A->A, N8_Const (V ^ A->B->V, A->Size)));
            }
            if (V == 0 && A->Op == N_AND && A->Size == 2 && A->B->Op == N_CONST && A->B->V == 0x8000) {
                return Simp (N8_Node (Op == N_EQ ? N_GE : N_LT, 2, A->A, B));
            }
            if (A->Op == N_EXT && A->A->Size == 1) {    /* a byte against a constant */
                int64_t S = A->Uns ? (V & 0xFF) : (Signed (V, 1) & Mask (A->Size));
                if (S != V) return N8_Const (Op == N_NE, 2);
                if (!A->Uns) {
                    return Simp (N8_Node (Op, 2, A->A, N8_Const (V, 1)));
                }
            }
        }
        if ((Op == N_LT || Op == N_GE) && V == 0 && A->Op == N_EXT && !A->Uns) {        /* the sign of what is extended */
            return Simp (N8_Node (Op, 2, A->A, N8_Const (0, A->A->Size)));
        }
    } else {
        if (A->Op == N_EXT && B->Op == N_EXT && A->Uns == B->Uns && A->A->Size == B->A->Size && A->A->Size == 2) {
            if (A->Uns) {
                Op = Op == N_LT ? N_ULT : Op == N_GE ? N_UGE : Op == N_LE ? N_ULE : Op == N_GT ? N_UGT : Op;
            }
            return Simp (N8_Node (Op, 2, A->A, B->A));
        }
        if (N8_SameTree (A, B) && !N8_HasLoad (A, 1)) {
            return N8_Const (Op == N_EQ || Op == N_LE || Op == N_GE || Op == N_ULE || Op == N_UGE, 2);
        }
    }
    if (Op == N->Op && A == N->A && B == N->B) {
        return N;
    }
    return N8_Node (Op, 2, A, B);
}

static int Commutes (nop_t Op)
{
    return Op == N_ADD || Op == N_AND || Op == N_OR || Op == N_XOR || Op == N_MUL || Op == N_EQ || Op == N_NE;
}

static Node* SimpAdd (Node* N)
{
    Node* A = N->A;
    Node* B = N->B;
    if (A->Op == N_CONST || (A->Op == N_ADDR && B->Op != N_CONST)) {
        N = N8_Node (N_ADD, N->Size, B, A);
        A = N->A;
        B = N->B;
    }
    if (IsConst (B, 0)) {
        return A;
    }
    if (A->Op == N_ADDR && B->Op == N_CONST) {
        return N8_Addr (A->S, A->V + Signed (B->V, 2));
    }
    if (B->Op == N_CONST) {
        if (A->Op == N_ADD && A->B->Op == N_CONST) {
            return SimpAdd (N8_Node (N_ADD, N->Size, A->A, N8_Const (A->B->V + B->V, N->Size)));
        }
        if (A->Op == N_ADD && A->B->Op == N_ADDR) {
            return N8_Node (N_ADD, N->Size, A->A, N8_Addr (A->B->S, A->B->V + Signed (B->V, 2)));
        }
        if (A->Op == N_SUB && A->A->Op == N_CONST) {
            return N8_Node (N_SUB, N->Size, N8_Const (A->A->V + B->V, N->Size), A->B);
        }
        return N;
    }
    if (B->Op == N_ADDR) {
        if (A->Op == N_ADD && A->B->Op == N_CONST) {
            /* A constant in the index goes to the address if the rest of the index cannot be negative then: the CPU does not
            ** wrap around at 64 KB, it reads from the next bank
            */
            if (Signed (A->B->V, 2) < 0 || NonNeg (A->A)) {
                return SimpAdd (N8_Node (N_ADD, 2, A->A, N8_Addr (B->S, B->V + Signed (A->B->V, 2))));
            }
        }
        return N;
    }
    if (B->Op == N_ADD && B->B->Op == N_CONST) {        /* a + (b + c) = (a + b) + c, also with an address */
        return SimpAdd (N8_Node (N_ADD, N->Size, SimpAdd (N8_Node (N_ADD, N->Size, A, B->A)), B->B));
    }
    if (B->Op == N_ADD && B->B->Op == N_ADDR && !IsPointer (A)) {
        return SimpAdd (N8_Node (N_ADD, 2, SimpAdd (N8_Node (N_ADD, 2, B->A, A)), B->B));
    }
    if (A->Op == N_ADD && (A->B->Op == N_CONST || (A->B->Op == N_ADDR && !IsPointer (B)))) {
        return SimpAdd (N8_Node (N_ADD, N->Size, SimpAdd (N8_Node (N_ADD, N->Size, A->A, B)), A->B));
    }
    if (B->Op == N_NEG) {
        return N8_Node (N_SUB, N->Size, A, B->A);
    }
    if (A->Op == N_NEG) {
        return N8_Node (N_SUB, N->Size, B, A->A);
    }
    return N;
}

static Node* Simp (Node* N)
/* N's operands are simple already */
{
    Node* A = N->A;
    Node* B = N->B;
    int Size = N->Size;
    int64_t Min, Max;

    if (N->Op == N_CONST || N->Op == N_ADDR || N->Op == N_VREG || N->Op == N_LOAD) {
        return N;
    }
    if (N->Op == N_EXT) {
        if (A->Op == N_CONST) {
            return N8_Const (N->Uns ? A->V : Signed (A->V, A->Size), Size);
        }
        if (A->Op == N_EXT && (A->Uns || !N->Uns)) {    /* (sign, then zeros: not one extension) */
            N = N8_Ext (A->A, Size, A->Uns);
            return N;
        }
        if (A->Op == N_LO && A->A->Size <= Size) {
            N8_Range (A->A, &Min, &Max);
            if (N->Uns ? Min >= 0 && Max <= Mask (A->Size) : Min >= -(Mask (A->Size) >> 1) - 1 && Max <= Mask (A->Size) >> 1) {
                return N8_Ext (A->A, Size, N->Uns);     /* the value fits, nothing was cut off */
            }
        }
        if (N->Uns && A->Size == 1 && A->Op >= N_ADD) {
            Node* W = Widen (A);
            if (W) {
                return Size == 2 ? W : N8_Ext (W, Size, 1);
            }
        }
        if (A->Op == N_AND && A->Size == 1 && N->Uns && A->A->Op == N_LO && A->A->A->Size == Size && A->B->Op == N_CONST) {
            return Simp (N8_Node (N_AND, Size, A->A->A, N8_Const (A->B->V, Size)));
        }
        return N;
    }
    if (N->Op == N_LO) {
        if (A->Op == N_CONST || A->Op == N_EXT) {
            Node* L = N8_Lo (A, Size);
            if (L->Op != N_LO || L->A != A) {
                return L->Op == N_EXT || L->Op == N_LO ? Simp (L) : L;
            }
        }
        if (A->Op == N_LO) {
            return N8_Lo (A->A, Size);
        }
        if (A->Op == N_LOAD && !A->Vol) {               /* the low bytes come first in memory */
            return N8_Node (N_LOAD, Size, A->A, 0);
        }
        if (A->Size == 4) {
            switch (A->Op) {
                case N_ADD: case N_SUB: case N_AND: case N_OR: case N_XOR: case N_MUL:
                    return Simp (N8_Node (A->Op, Size, Simp (N8_Lo (A->A, Size)), Simp (N8_Lo (A->B, Size))));
                case N_NEG: case N_COM:
                    return Simp (N8_Node (A->Op, Size, Simp (N8_Lo (A->A, Size)), 0));
                case N_SHL:
                    if (A->B->Op == N_CONST) {
                        if (A->B->V >= Size * 8) {
                            return N8_Const (0, Size);
                        }
                        return Simp (N8_Node (N_SHL, Size, Simp (N8_Lo (A->A, Size)), A->B));
                    }
                    break;
                case N_SHR: case N_ASR:
                    if (A->A->Op == N_EXT && A->A->A->Size == 2 && Size == 2 && A->B->Op == N_CONST && A->B->V < 16) {
                        return Simp (N8_Node (A->A->Uns ? N_SHR : N_ASR, 2, A->A->A, A->B));
                    }
                    break;
                default:
                    break;
            }
        }
        /* one byte of an and, or with a constant that does nothing to it */
        if (Size == 1 && A->Op == N_AND && A->B->Op == N_CONST && (A->B->V & 0xFF) == 0xFF) {
            return Simp (N8_Lo (A->A, 1));
        }
        /* bits 8 to 15 or lower ones: none of them is a copy of the sign */
        if (Size == 1 && A->Op == N_ASR && A->Size == 2 && A->B->Op == N_CONST && A->B->V <= 8) {
            return Simp (N8_Node (N_LO, 1, Simp (N8_Node (N_SHR, 2, A->A, A->B)), 0));
        }
        return N;
    }
    if (A->Op == N_CONST && (B == 0 || B->Op == N_CONST)) {
        Node* C = Fold (N);
        if (C) {
            return C;
        }
    }
    if (IS_CMP (N->Op)) {
        return SimpCompare (N);
    }
    if (B && Commutes (N->Op) && A->Op == N_CONST) {
        N = N8_Node (N->Op, Size, B, A);
        A = N->A;
        B = N->B;
    }
    switch (N->Op) {

        case N_ADD:
            return SimpAdd (N);

        case N_SUB:
            if (B->Op == N_CONST) {
                return SimpAdd (N8_Node (N_ADD, Size, A, N8_Const (-B->V, Size)));
            }
            if (IsConst (A, 0)) {
                return Simp (N8_Node (N_NEG, Size, B, 0));
            }
            if (A->Op == N_ADDR && B->Op == N_ADDR && A->S == B->S) {
                return N8_Const (A->V - B->V, 2);
            }
            if (B->Op == N_NEG) {
                return SimpAdd (N8_Node (N_ADD, Size, A, B->A));
            }
            if (A->Op == N_ADD && A->B->Op == N_CONST) {
                return SimpAdd (N8_Node (N_ADD, Size, Simp (N8_Node (N_SUB, Size, A->A, B)), A->B));
            }
            if (B->Op == N_ADD && B->B->Op == N_CONST) {
                return SimpAdd (N8_Node (N_ADD, Size, Simp (N8_Node (N_SUB, Size, A, B->A)), N8_Const (-B->B->V, Size)));
            }
            if (N8_SameTree (A, B) && !N8_HasLoad (A, 1)) {
                return N8_Const (0, Size);
            }
            break;

        case N_NEG:
            if (A->Op == N_NEG) {
                return A->A;
            }
            if (A->Op == N_SUB) {
                return Simp (N8_Node (N_SUB, Size, A->B, A->A));
            }
            break;

        case N_AND:
            if (B->Op == N_CONST) {
                if (B->V == 0 && !N8_HasLoad (A, 1)) {
                    return B;
                }
                if (B->V == Mask (Size)) {
                    return A;
                }
                if (A->Op == N_AND && A->B->Op == N_CONST) {
                    return Simp (N8_Node (N_AND, Size, A->A, N8_Const (A->B->V & B->V, Size)));
                }
                if (Size > 1) {
                    N8_Range (A, &Min, &Max);
                    if (Min >= 0) {             /* the bits that are 0 already need no mask */
                        int64_t M = Max;
                        M |= M >> 1; M |= M >> 2; M |= M >> 4; M |= M >> 8; M |= M >> 16;
                        if ((B->V & M) == M) {
                            return A;
                        }
                        if ((B->V & M) != B->V) {
                            return Simp (N8_Node (N_AND, Size, A, N8_Const (B->V & M, Size)));
                        }
                    }
                    if (B->V == 0xFF) {
                        return Simp (N8_Ext (Simp (N8_Lo (A, 1)), Size, 1));
                    }
                    if (B->V < 0xFF && A->Op == N_EXT && A->A->Size == 1 && !A->Uns) {
                        return Simp (N8_Node (N_AND, Size, N8_Ext (A->A, Size, 1), B));
                    }
                    if (Size == 4 && B->V <= 0xFFFF) {
                        return Simp (N8_Ext (Simp (N8_Node (N_AND, 2, Simp (N8_Lo (A, 2)), N8_Const (B->V, 2))), 4, 1));
                    }
                }
            }
            break;

        case N_OR:
        case N_XOR:
            if (IsConst (B, 0)) {
                return A;
            }
            /* x >> n | x << (all bits - n): a rotation */
            if (((A->Op == N_SHR && B->Op == N_SHL) || (A->Op == N_SHL && B->Op == N_SHR)) && A->B->Op == N_CONST && B->B->Op == N_CONST &&
                A->B->V > 0 && B->B->V > 0 && A->B->V + B->B->V == Size * 8 && N8_SameTree (A->A, B->A) && !N8_HasLoad (A, 1)) {
                return N8_Node (N_ROR, Size, A->A, N8_Const (A->Op == N_SHR ? A->B->V : B->B->V, 2));
            }
            if (B->Op == N_CONST && B->V == Mask (Size)) {
                return N->Op == N_OR ? B : Simp (N8_Node (N_COM, Size, A, 0));
            }
            if (B->Op == N_CONST && A->Op == N->Op && A->B->Op == N_CONST) {
                return Simp (N8_Node (N->Op, Size, A->A, Fold (N8_Node (N->Op, Size, A->B, B))));
            }
            break;

        case N_MUL:
            if (B->Op == N_CONST) {
                int P = N8_Power2 (B->V);
                if (B->V == 0 && !N8_HasLoad (A, 1)) {
                    return B;
                }
                if (P == 0) {
                    return A;
                }
                if (P > 0) {
                    return Simp (N8_Node (N_SHL, Size, A, N8_Const (P, 2)));
                }
                if (B->V == Mask (Size)) {
                    return Simp (N8_Node (N_NEG, Size, A, 0));
                }
                if (A->Op == N_ADD && A->B->Op == N_CONST) {
                    Node* M = N8_Node (N_MUL, Size, A->A, B);
                    /* (still the multiple of an element's size, see N8_StepOf: no object is so long that a number up to this one
                    ** could lead around the whole memory)
                    */
                    M->Uns = N->Uns && llabs (Signed (A->B->V, Size)) <= PULLED_MAX / B->V;
                    return SimpAdd (N8_Node (N_ADD, Size, Simp (M), N8_Const ((int64_t)((uint64_t) A->B->V * (uint64_t) B->V), Size)));
                }
                if (A->Op == N_MUL && A->B->Op == N_CONST) {
                    return Simp (N8_Node (N_MUL, Size, A->A, N8_Const ((int64_t)((uint64_t) A->B->V * (uint64_t) B->V), Size)));
                }
                if (A->Op == N_SHL && A->B->Op == N_CONST) {
                    return Simp (N8_Node (N_MUL, Size, A->A, N8_Const ((int64_t)((uint64_t) B->V << A->B->V), Size)));
                }
            }
            if (Size == 4) {                    /* the product has only 16 bits? */
                N8_Range (N, &Min, &Max);
                if (Min >= MIN16 && Max <= (Min >= 0 ? 65535 : MAX16)) {
                    return N8_Ext (Simp (N8_Node (N_MUL, 2, Simp (N8_Lo (A, 2)), Simp (N8_Lo (B, 2)))), 4, Min >= 0);
                }
            }
            break;

        case N_SHL:
            if (B->Op == N_CONST) {
                if (B->V == 0) {
                    return A;
                }
                if (B->V >= Size * 8) {
                    return N8_HasLoad (A, 1) ? N : N8_Const (0, Size);
                }
                if (A->Op == N_ADD && A->B->Op == N_CONST) {
                    return SimpAdd (N8_Node (N_ADD, Size, Simp (N8_Node (N_SHL, Size, A->A, B)), N8_Const ((int64_t)((uint64_t) A->B->V << B->V), Size)));
                }
                if (A->Op == N_SHL && A->B->Op == N_CONST) {
                    return Simp (N8_Node (N_SHL, Size, A->A, N8_Const (A->B->V + B->V, 2)));
                }
                if (A->Op == N_MUL && A->B->Op == N_CONST) {
                    return Simp (N8_Node (N_MUL, Size, A->A, N8_Const ((int64_t)((uint64_t) A->B->V << B->V), Size)));
                }
            }
            break;

        case N_SHR:
        case N_ASR:
            if (B->Op == N_CONST) {
                if (B->V == 0) {
                    return A;
                }
                if (N->Op == N_ASR && Size > 1 && NonNeg (A)) {
                    return Simp (N8_Node (N_SHR, Size, A, B));
                }
                if (A->Op == N->Op && A->B->Op == N_CONST) {
                    int64_t K = A->B->V + B->V;
                    if (K >= Size * 8) {
                        if (N->Op == N_SHR) {
                            return N8_HasLoad (A, 1) ? N : N8_Const (0, Size);
                        }
                        K = Size * 8 - 1;
                    }
                    return Simp (N8_Node (N->Op, Size, A->A, N8_Const (K, 2)));
                }
                if (Size > 1 && N->Op == N_SHR) {
                    N8_Range (A, &Min, &Max);
                    if (Min >= 0 && (Max >> B->V) == 0 && !N8_HasLoad (A, 1)) {
                        return N8_Const (0, Size);
                    }
                }
                if (Size == 4 && A->Op == N_EXT && A->A->Size == 2 && A->Uns && B->V < 16) {
                    return N8_Ext (Simp (N8_Node (N_SHR, 2, A->A, B)), 4, 1);
                }
            }
            break;

        case N_DIV:
        case N_MOD:
            if (Size > 1 && NonNeg (A) && NonNeg (B)) {
                return Simp (N8_Node (N->Op == N_DIV ? N_UDIV : N_UMOD, Size, A, B));
            }
            if (Size == 4) {                    /* 16 bits are enough? (not for -32768 / -1) */
                int64_t C, D;
                N8_Range (A, &Min, &Max);
                N8_Range (B, &C, &D);
                if (Min > MIN16 && Max <= MAX16 && C >= MIN16 && D <= MAX16) {
                    return N8_Ext (Simp (N8_Node (N->Op, 2, Simp (N8_Lo (A, 2)), Simp (N8_Lo (B, 2)))), 4, 0);
                }
            }
            if (Size > 1 && B->Op == N_CONST) {
                int64_t V = Signed (B->V, Size);
                if (V == 1 && N->Op == N_DIV) {
                    return A;
                }
                if (V < 0 && N8_Power2 (-V) >= 0 && N8_Power2 (-V) < Size * 8 - 1) {
                    int Div = N->Op == N_DIV;
                    N = Simp (N8_Node (N->Op, Size, A, N8_Const (-V, Size)));
                    return Div ? Simp (N8_Node (N_NEG, Size, N, 0)) : N;
                }
            }
            break;

        case N_UDIV:
        case N_UMOD:
            if (B->Op == N_CONST) {
                int P = N8_Power2 (B->V);
                if (P >= 0) {
                    return N->Op == N_UDIV ? Simp (N8_Node (N_SHR, Size, A, N8_Const (P, 2)))
                                           : Simp (N8_Node (N_AND, Size, A, N8_Const (B->V - 1, Size)));
                }
            }
            if (Size == 4) {                    /* 16 bits are enough? */
                int64_t C, D;
                N8_Range (A, &Min, &Max);
                N8_Range (B, &C, &D);
                if (Min >= 0 && Max <= 65535 && C >= 0 && D <= 65535) {
                    return N8_Ext (Simp (N8_Node (N->Op, 2, Simp (N8_Lo (A, 2)), Simp (N8_Lo (B, 2)))), 4, 1);
                }
            }
            break;

        default:
            break;
    }
    return N;
}

Node* N8_Simplify (Node* N)
{
    Node* A;
    Node* B;
    if (N == 0 || N->Op == N_CONST || N->Op == N_ADDR || N->Op == N_VREG) {
        return N;
    }
    A = N8_Simplify (N->A);
    B = N8_Simplify (N->B);
    if (A != N->A || B != N->B) {
        Node* M = xmalloc (sizeof (Node));
        *M = *N;
        M->A = A;
        M->B = B;
        N = M;
    }
    return Simp (N);
}

static void SimplifyStmt (Stmt* S)
{
    int J;
    {
        S->A = N8_Simplify (S->A);
        S->B = N8_Simplify (S->B);
        for (J = 0; S->Op == S_CALL && J < S->Count; ++J) {
            S->Arg[J] = N8_Simplify (S->Arg[J]);
        }
        if (S->Op == S_STORE && S->Size == 1) {
            S->B = Simp (N8_Lo (S->B, 1));
        }
        if (S->Op == S_BRANCH) {
            Node* C = S->A;
            if (C->Op == N_NE && IsConst (C->B, 0)) {
                C = C->A;
            }
            while (C->Op == N_EQ && IsConst (C->B, 0)) {
                C = C->A;
                S->Sense = !S->Sense;
                if (C->Op == N_NE && IsConst (C->B, 0)) {
                    C = C->A;
                }
            }
            if (C->Op == N_EXT) {
                C = C->A;
            }
            S->A = C;
            if (C->Op == N_CONST || C->Op == N_ADDR) {
                int Jump = (C->Op == N_ADDR || C->V != 0) == S->Sense;
                S->Op = Jump ? S_JUMP : S_NOP;
                S->A = 0;
            }
        }
        if (S->Op == S_SWITCH && S->A->Op == N_CONST) {
            for (J = 0; J < S->Count; ++J) {
                if ((S->CaseV[J] & Mask (S->A->Size)) == S->A->V) {
                    S->L = S->CaseL[J];
                    break;
                }
            }
            S->Op = S_JUMP;
            S->A = 0;
        }
    }
}

/*****************************************************************************/
/*                              flow of control                              */
/*****************************************************************************/

Block* N8_Blocks = 0;
int    N8_BlockCount = 0;
int*   N8_LabelAt = 0;                  /* statement of each label */

static int IsEnd (const Stmt* S)
{
    return S->Op == S_JUMP || S->Op == S_RET || S->Op == S_SWITCH;
}

void N8_FindLabels (const Fn* F)
{
    int I;
    if (N8_LabelAt == 0) {
        N8_LabelAt = xmalloc (0x10000 * sizeof (int));
    }
    for (I = 0; I < F->StCount; ++I) {
        if (F->St[I]->Op == S_LABEL) {
            N8_LabelAt[F->St[I]->L & 0xFFFF] = I;
        }
    }
}

static void Compact (void)
{
    int I, N = 0;
    for (I = 0; I < F->StCount; ++I) {
        if (F->St[I]->Op != S_NOP) {
            F->St[N++] = F->St[I];
        }
    }
    F->StCount = N;
}

static int Final (int L)
/* Where a jump to the label really ends */
{
    int N;
    for (N = 0; N < 20; ++N) {
        int I = N8_LabelAt[L & 0xFFFF];
        while (I < F->StCount && (F->St[I]->Op == S_LABEL || F->St[I]->Op == S_NOP)) {
            ++I;
        }
        if (I < F->StCount && F->St[I]->Op == S_JUMP && F->St[I]->L != L) {
            L = F->St[I]->L;
        } else {
            break;
        }
    }
    /* one label is enough for a place */
    {
        int I = N8_LabelAt[L & 0xFFFF];
        while (I > 0 && F->St[I - 1]->Op == S_LABEL) {
            --I;
        }
        return F->St[I]->L;
    }
}

static int CleanJumps (void)
/* Jumps to jumps, code no one reaches, labels no one uses */
{
    int I, J, Change = 0, Dead = 0;
    static unsigned char Used[0x10000];
    Compact ();
    N8_FindLabels (F);
    memset (Used, 0, sizeof (Used));
    for (I = 0; I < F->StCount; ++I) {
        Stmt* S = F->St[I];
        if (S->Op == S_LABEL) {
            Dead = 0;
        } else if (Dead) {
            S->Op = S_NOP;
            Change = 1;
            continue;
        }
        if (S->Op == S_JUMP || S->Op == S_BRANCH || S->Op == S_SWITCH) {
            int L = Final (S->L);
            if (L != S->L) {
                S->L = L;
                Change = 1;
            }
            for (J = 0; S->Op == S_SWITCH && J < S->Count; ++J) {
                S->CaseL[J] = Final (S->CaseL[J]);
            }
        }
        if (IsEnd (S)) {
            Dead = 1;
        }
    }
    Compact ();
    N8_FindLabels (F);
    for (I = 0; I < F->StCount; ++I) {
        Stmt* S = F->St[I];
        if (S->Op == S_JUMP || S->Op == S_BRANCH) {
            /* a jump to the next statement; a branch around a jump */
            for (J = I + 1; J < F->StCount && F->St[J]->Op == S_LABEL && F->St[J]->L != S->L; ++J) {
            }
            if (J < F->StCount && F->St[J]->Op == S_LABEL && (S->Op == S_JUMP || !N8_HasLoad (S->A, 1))) {
                S->Op = S_NOP;
                Change = 1;
                continue;
            }
            if (S->Op == S_BRANCH && I + 1 < F->StCount && F->St[I + 1]->Op == S_JUMP) {
                for (J = I + 2; J < F->StCount && F->St[J]->Op == S_LABEL && F->St[J]->L != S->L; ++J) {
                }
                if (J < F->StCount && F->St[J]->Op == S_LABEL) {
                    S->L = F->St[I + 1]->L;
                    S->Sense = !S->Sense;
                    F->St[I + 1]->Op = S_NOP;
                    Change = 1;
                }
            }
            Used[S->L & 0xFFFF] = 1;
        }
        if (S->Op == S_SWITCH) {
            Used[S->L & 0xFFFF] = 1;
            for (J = 0; J < S->Count; ++J) {
                Used[S->CaseL[J] & 0xFFFF] = 1;
            }
        }
    }
    for (I = 0; I < F->StCount; ++I) {
        if (F->St[I]->Op == S_LABEL && !Used[F->St[I]->L & 0xFFFF]) {
            F->St[I]->Op = S_NOP;
            Change = 1;
        }
    }
    Compact ();
    return Change;
}

static void MakeBlocks (void)
{
    int I, J, B;
    static int* BlockOf = 0;
    static int BlockOfSize = 0;
    for (I = 0; I < N8_BlockCount; ++I) {
        xfree (N8_Blocks[I].Succ);
        xfree (N8_Blocks[I].In);
        xfree (N8_Blocks[I].Out);
        xfree (N8_Blocks[I].Use);
        xfree (N8_Blocks[I].Def);
    }
    xfree (N8_Blocks);
    N8_Blocks = xmalloc ((F->StCount + 1) * sizeof (Block));
    memset (N8_Blocks, 0, (F->StCount + 1) * sizeof (Block));
    N8_BlockCount = 0;
    if (BlockOfSize < F->StCount) {
        BlockOfSize = F->StCount + 100;
        BlockOf = xrealloc (BlockOf, BlockOfSize * sizeof (int));
    }
    N8_FindLabels (F);
    for (I = 0; I < F->StCount; ++I) {
        if (I == 0 || F->St[I]->Op == S_LABEL || F->St[I - 1]->Op == S_BRANCH || IsEnd (F->St[I - 1])) {
            if (I) {
                N8_Blocks[N8_BlockCount - 1].End = I;
            }
            N8_Blocks[N8_BlockCount++].First = I;
        }
        BlockOf[I] = N8_BlockCount - 1;
    }
    if (N8_BlockCount) {
        N8_Blocks[N8_BlockCount - 1].End = F->StCount;
    }
    for (B = 0; B < N8_BlockCount; ++B) {
        Block* K = &N8_Blocks[B];
        const Stmt* S = F->St[K->End - 1];
        K->Succ = xmalloc (((S->Op == S_SWITCH ? S->Count : 0) + 2) * sizeof (int));
        if (S->Op == S_JUMP || S->Op == S_BRANCH || S->Op == S_SWITCH) {
            K->Succ[K->SuccCount++] = BlockOf[N8_LabelAt[S->L & 0xFFFF]];
        }
        for (J = 0; S->Op == S_SWITCH && J < S->Count; ++J) {
            K->Succ[K->SuccCount++] = BlockOf[N8_LabelAt[S->CaseL[J] & 0xFFFF]];
        }
        if (!IsEnd (S) && B + 1 < N8_BlockCount) {
            K->Succ[K->SuccCount++] = B + 1;
        }
    }
    /* loops: a jump back to a block, from there to the jump everything is in the loop (nearly true, it is only for weights) */
    for (B = 0; B < N8_BlockCount; ++B) {
        for (J = 0; J < N8_Blocks[B].SuccCount; ++J) {
            int T = N8_Blocks[B].Succ[J];
            for (I = T; I <= B; ++I) {
                ++N8_Blocks[I].Depth;
            }
        }
    }
}

static void NoteUses (const Node* N, unsigned* Use, const unsigned* Def)
{
    if (N == 0) {
        return;
    }
    if (N->Op == N_VREG && (Def == 0 || !BIT_GET (Def, N->R))) {
        BIT_SET (Use, N->R);
    }
    NoteUses (N->A, Use, Def);
    NoteUses (N->B, Use, Def);
}

void N8_StNoteUses (const Stmt* S, unsigned* Use, const unsigned* Def)
{
    int J;
    NoteUses (S->A, Use, Def);
    NoteUses (S->B, Use, Def);
    for (J = 0; S->Op == S_CALL && J < S->Count; ++J) {
        NoteUses (S->Arg[J], Use, Def);
    }
}

void N8_Liveness (Fn* Func)
{
    int B, I, J, Change;
    int W;
    F = Func;
    W = (F->VCount + 31) / 32 + 1;
    MakeBlocks ();
    for (B = 0; B < N8_BlockCount; ++B) {
        Block* K = &N8_Blocks[B];
        K->In = xmalloc (W * 4);
        K->Out = xmalloc (W * 4);
        K->Use = xmalloc (W * 4);
        K->Def = xmalloc (W * 4);
        memset (K->In, 0, W * 4);
        memset (K->Out, 0, W * 4);
        memset (K->Use, 0, W * 4);
        memset (K->Def, 0, W * 4);
        for (I = K->First; I < K->End; ++I) {
            const Stmt* S = F->St[I];
            N8_StNoteUses (S, K->Use, K->Def);
            if (S->R >= 0) {
                BIT_SET (K->Def, S->R);
            }
        }
    }
    do {
        Change = 0;
        for (B = N8_BlockCount - 1; B >= 0; --B) {
            Block* K = &N8_Blocks[B];
            for (I = 0; I < W; ++I) {
                unsigned Out = 0, In;
                for (J = 0; J < K->SuccCount; ++J) {
                    Out |= N8_Blocks[K->Succ[J]].In[I];
                }
                In = K->Use[I] | (Out & ~K->Def[I]);
                if (Out != K->Out[I] || In != K->In[I]) {
                    K->Out[I] = Out;
                    K->In[I] = In;
                    Change = 1;
                }
            }
        }
    } while (Change);
}

int N8_RegVars (Fn* F, int** LiveVar, int** OutVar)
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
    }
    for (I = 0; I < F->VCount; ++I) {
        Any |= F->V[I].Loc >= LOC_REG;
    }
    if (!Any) {
        return 0;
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
    return 1;
}

static void SimplifyAll (void)
{
    int I;
    for (I = 0; I < F->StCount; ++I) {
        SimplifyStmt (F->St[I]);
    }
}

static int Thread (void)
/* A jump to a branch whose condition is known there: "r = 1; jump l ... l: if (r)" of && and || goes straight on. Also a
** statement that only returns what was just computed.
*/
{
    int B, I, Change = 0;
    MakeBlocks ();
    for (B = 0; B < N8_BlockCount; ++B) {
        const Block* K = &N8_Blocks[B];
        Stmt* End = F->St[K->End - 1];
        const Stmt* Set = End;
        Stmt* Test;
        Node* C;
        Node* V;
        int T, At;
        if (End->Op == S_JUMP) {
            At = N8_LabelAt[End->L & 0xFFFF];
            Set = K->End - 2 >= K->First ? F->St[K->End - 2] : 0;
        } else if (End->Op == S_ASSIGN && K->End < F->StCount && F->St[K->End]->Op == S_LABEL) {
            At = K->End;
        } else {
            continue;
        }
        if (Set == 0 || Set->Op != S_ASSIGN || (Set->A->Op != N_CONST && Set->A->Op != N_ADDR)) {
            continue;
        }
        while (At < F->StCount && F->St[At]->Op == S_LABEL) {
            ++At;
        }
        if (At >= F->StCount) {
            continue;
        }
        Test = F->St[At];
        if (Test->Op != S_BRANCH || N8_HasLoad (Test->A, 0)) {
            continue;
        }
        /* only of this register? */
        {
            Node Tmp = *Test->A;
            Node* X = &Tmp;
            int Other = 0;
            for (I = 0; I < F->VCount && !Other; ++I) {
                Other = I != Set->R && N8_Uses (X, I);
            }
            if (Other || !N8_Uses (X, Set->R)) {
                continue;
            }
        }
        C = N8_Replace (Test->A, Set->R, Set->A);
        V = N8_Simplify (C);
        if (V->Op != N_CONST && V->Op != N_ADDR) {
            continue;
        }
        if ((V->Op == N_ADDR || V->V != 0) == Test->Sense) {
            T = Test->L;
        } else {
            /* behind the branch: it needs a label there */
            if (At + 1 < F->StCount && F->St[At + 1]->Op == S_LABEL) {
                T = F->St[At + 1]->L;
            } else {
                Stmt* L = N8_NewStmt (S_LABEL);
                L->L = T = N8_NewLabel ();
                N8_InsertStmt (F, At + 1, L);
                if (End->Op != S_JUMP) {
                    End = F->St[K->End - 1];
                }
                {
                    Stmt* J = N8_NewStmt (S_JUMP);
                    J->L = T;
                    if (End->Op == S_JUMP) {
                        End->L = T;
                    } else {
                        N8_InsertStmt (F, K->End + (At + 1 <= K->End - 1), J);
                    }
                }
                return 1;               /* (the blocks have moved) */
            }
        }
        if (End->Op == S_JUMP) {
            if (End->L == T) {
                continue;
            }
            End->L = T;
            Change = 1;
        } else {
            Stmt* J = N8_NewStmt (S_JUMP);
            J->L = T;
            N8_InsertStmt (F, K->End, J);
            return 1;
        }
    }
    return Change;
}

/*****************************************************************************/
/*                      ranges on the way through the function               */
/*****************************************************************************/

/* The range of each register at the beginning of each block. While the statements of a block are looked at, the ranges in F->V are
** those of that place; else they are those of all assignments together.
*/

typedef struct { int64_t Min, Max; } Range;
static Range* BIn = 0;                  /* for each block RCount ranges */
static int* BVisits;                    /* 0: no way leads there */
static char* BNew;                      /* its ranges have changed since it was looked at */
static int RCount, RBlocks;
static int64_t* Steps = 0;                 /* the numbers in the function: a range that grows goes on to the next one */
static int StepCount, StepMax;

static void Bounds (int R, int64_t* Min, int64_t* Max)
/* What the register can hold at most */
{
    const VReg* V = &F->V[R];
    Full (V->Size, Min, Max);
    if (V->Narrow) {
        *Min = V->Uns ? 0 : -128;
        *Max = V->Uns ? 255 : 127;
    }
    if (V->Least < V->Most) {
        *Min = V->Least;
        *Max = V->Most;
    }
}

static void NoteSteps (const Node* N)
{
    int I;
    if (N == 0) {
        return;
    }
    if (IS_CMP (N->Op) && N->B->Op == N_CONST) {
        for (I = -1; I < 2; ++I) {
            if (StepCount == StepMax) {
                StepMax = StepMax ? 2 * StepMax : 100;
                Steps = xrealloc (Steps, StepMax * sizeof (int64_t));
            }
            Steps[StepCount++] = (N->B->Size == 1 ? N->B->V : Signed (N->B->V, N->B->Size)) + I;
        }
    }
    NoteSteps (N->A);
    NoteSteps (N->B);
}

static int ValueReg (const Node* N)
/* Is the value that of a register, perhaps cut and extended again? */
{
    if (N->Op == N_VREG) {
        return N->Size == F->V[N->R].Size || (N->V == 0 && F->V[N->R].Min >= MIN16 && F->V[N->R].Max <= MAX16) ? N->R : -1;
    }
    if (N->Op == N_EXT || N->Op == N_LO) {
        int R = ValueReg (N->A);
        if (R >= 0) {
            int64_t Min = F->V[R].Min, Max = F->V[R].Max;
            const Node* Cut = N->Op == N_LO ? N : N->A;
            if (N->Op == N_EXT && N->A->Size == 1 && !N->Uns) {
                return Min >= -128 && Max <= 127 ? R : -1;
            }
            if (Cut->Size == 1 || (N->Op == N_EXT && N->Uns)) {
                return Min >= 0 && Max <= (Cut->Size == 1 ? 255 : MAX16) ? R : -1;
            }
            return Min >= MIN16 && Max <= MAX16 ? R : -1;
        }
    }
    return -1;
}

static int Limit (Range* X, nop_t Op, int64_t Min, int64_t Max, int Bytes)
/* x OP y is true, y is from Min to Max. Returns 0 if that cannot be */
{
    switch (Op) {
        case N_EQ:
            if (Min > X->Min) { X->Min = Min; }
            if (Max < X->Max) { X->Max = Max; }
            break;
        case N_NE:
            if (Min == Max && X->Min == Min) { ++X->Min; }
            if (Min == Max && X->Max == Min) { --X->Max; }
            break;
        case N_LT: case N_LE:
            if (Bytes) { break; }
            Max -= Op == N_LT;
            if (Max < X->Max) { X->Max = Max; }
            break;
        case N_GT: case N_GE:
            if (Bytes) { break; }
            Min += Op == N_GT;
            if (Min > X->Min) { X->Min = Min; }
            break;
        case N_ULT: case N_ULE:
            if (Min < 0) { break; }
            Max -= Op == N_ULT;
            if (X->Min < 0) { X->Min = 0; }
            if (Max < X->Max) { X->Max = Max; }
            break;
        case N_UGT: case N_UGE:
            if (Min < 0 || X->Min < 0) { break; }
            Min += Op == N_UGT;
            if (Min > X->Min) { X->Min = Min; }
            break;
        default:
            break;
    }
    return X->Min <= X->Max;
}

static int Learn (const Node* C, int True, Range* X)
/* What the condition tells about the registers. 0: it cannot be */
{
    int R;
    int64_t Min, Max;
    if (IS_CMP (C->Op)) {
        nop_t Op = True ? C->Op : N8_Inverse (C->Op);
        int Bytes = C->A->Size == 1;
        R = ValueReg (C->A);
        if (R >= 0 && R < RCount && (!Bytes || F->V[R].Min >= 0)) {
            N8_Range (C->B, &Min, &Max);
            if (!Limit (&X[R], Op, Min, Max, Bytes)) {
                return 0;
            }
        }
        R = ValueReg (C->B);
        if (R >= 0 && R < RCount && (!Bytes || F->V[R].Min >= 0)) {
            N8_Range (C->A, &Min, &Max);
            return Limit (&X[R], Swapped (Op), Min, Max, Bytes);
        }
        return 1;
    }
    R = ValueReg (C);
    return R < 0 || R >= RCount || Limit (&X[R], True ? N_NE : N_EQ, 0, 0, 0);
}

static int Join (int B, int Back, const Range* X)
/* One more way into the block. Did it change something? Back: from a later block. Each loop has such a way, only there a range must
** not grow in small steps; what a condition says at the beginning of the loop stays as it is
*/
{
    Range* In = BIn + (size_t) B * RCount;
    int I, J, Change = 0;
    int Far;
    if (BVisits[B] == 0) {
        BVisits[B] = 1;
        memcpy (In, X, RCount * sizeof (Range));
        BNew[B] = 1;
        return 1;
    }
    BVisits[B] += Back;
    Far = Back && BVisits[B] > 4;
    for (I = 0; I < RCount; ++I) {
        int64_t Min, Max;
        if (X[I].Min >= In[I].Min && X[I].Max <= In[I].Max) {
            continue;
        }
        Bounds (I, &Min, &Max);
        if (X[I].Min < In[I].Min) {
            int64_t To = X[I].Min;
            if (Far) {
                To = Min;
                for (J = 0; J < StepCount && BVisits[B] < 200; ++J) {
                    if (Steps[J] <= X[I].Min && Steps[J] > To) { To = Steps[J]; }
                }
            }
            In[I].Min = To;
        }
        if (X[I].Max > In[I].Max) {
            int64_t To = X[I].Max;
            if (Far) {
                To = Max;
                for (J = 0; J < StepCount && BVisits[B] < 200; ++J) {
                    if (Steps[J] >= X[I].Max && Steps[J] < To) { To = Steps[J]; }
                }
            }
            In[I].Max = To;
        }
        Change = BNew[B] = 1;
    }
    return Change;
}

void N8_RangesAt (int B)
/* F->V gets the ranges at the beginning of the block */
{
    int I;
    for (I = 0; I < RCount; ++I) {
        if (BVisits[B]) {
            F->V[I].Min = BIn[(size_t) B * RCount + I].Min;
            F->V[I].Max = BIn[(size_t) B * RCount + I].Max;
        } else {
            Bounds (I, &F->V[I].Min, &F->V[I].Max);
        }
    }
}

void N8_RangesAfter (const Stmt* S)
/* .. behind the statement */
{
    int64_t A, B, Min, Max;
    if (S->R < 0) {
        return;
    }
    Bounds (S->R, &Min, &Max);
    if (S->Op == S_ASSIGN) {
        N8_Range (S->A, &A, &B);
        if (A >= Min && B <= Max) {
            Min = A;
            Max = B;
        }
    }
    F->V[S->R].Min = Min;
    F->V[S->R].Max = Max;
}

void N8_FlowRanges (Fn* Func)
/* (the blocks have just been made) */
{
    int I, B, Change;
    Range* X;
    F = Func;
    RCount = F->VCount;
    RBlocks = N8_BlockCount;
    if ((size_t) RBlocks * RCount > 4000000) {  /* (64 MB) nothing is known */
        RBlocks = 0;
    }
    BIn = xrealloc (BIn, ((size_t) RBlocks * RCount + 1) * sizeof (Range));
    BVisits = xrealloc (BVisits, (N8_BlockCount + 1) * sizeof (int));
    memset (BVisits, 0, (N8_BlockCount + 1) * sizeof (int));
    BNew = xrealloc (BNew, RBlocks + 1);
    memset (BNew, 0, RBlocks + 1);
    StepCount = 0;
    for (I = 0; I < F->StCount; ++I) {
        NoteSteps (F->St[I]->A);
    }
    X = xmalloc ((RCount + 1) * sizeof (Range));
    for (I = 0; I < RCount; ++I) {
        Bounds (I, &X[I].Min, &X[I].Max);
    }
    if (RBlocks) {
        Join (0, 0, X);
    }
    do {
        Change = 0;
        for (B = 0; B < RBlocks; ++B) {
            const Block* K = &N8_Blocks[B];
            const Stmt* Last = F->St[K->End - 1];
            if (!BNew[B]) {
                continue;
            }
            BNew[B] = 0;
            N8_RangesAt (B);
            for (I = K->First; I < K->End; ++I) {
                N8_RangesAfter (F->St[I]);
            }
            for (I = 0; I < K->SuccCount; ++I) {
                int J, Can = 1;
                for (J = 0; J < RCount; ++J) {
                    X[J].Min = F->V[J].Min;
                    X[J].Max = F->V[J].Max;
                }
                if (Last->Op == S_BRANCH && K->SuccCount == 2 && K->Succ[0] != K->Succ[1]) {
                    Can = Learn (Last->A, I == 0 ? Last->Sense : !Last->Sense, X);
                }
                if (Can) {
                    Change |= Join (K->Succ[I], K->Succ[I] <= B, X);
                }
            }
        }
    } while (Change);
    /* all assignments together */
    for (I = 0; I < RCount; ++I) {
        X[I].Min = 1;
        X[I].Max = 0;
        if (F->V[I].Param || I == F->VArgBase) {
            Bounds (I, &X[I].Min, &X[I].Max);
        }
    }
    for (B = 0; B < N8_BlockCount; ++B) {
        const Block* K = &N8_Blocks[B];
        N8_RangesAt (B);
        for (I = K->First; I < K->End; ++I) {
            int R = F->St[I]->R;
            N8_RangesAfter (F->St[I]);
            if (R >= 0) {
                if (X[R].Min > X[R].Max) {
                    X[R].Min = F->V[R].Min;
                    X[R].Max = F->V[R].Max;
                } else {
                    if (F->V[R].Min < X[R].Min) { X[R].Min = F->V[R].Min; }
                    if (F->V[R].Max > X[R].Max) { X[R].Max = F->V[R].Max; }
                }
            }
        }
    }
    for (I = 0; I < RCount; ++I) {
        if (X[I].Min > X[I].Max) {
            Bounds (I, &X[I].Min, &X[I].Max);
        }
        F->V[I].Min = X[I].Min;
        F->V[I].Max = X[I].Max;
    }
    xfree (X);
}

void N8_AllRanges (Fn* Func)
{
    int I;
    F = Func;
    if (F->SetJmp) {                    /* (any value of a variable may be there behind setjmp) */
        for (I = 0; I < F->VCount; ++I) {
            Full (F->V[I].Size, &F->V[I].Min, &F->V[I].Max);
        }
        return;
    }
    MakeBlocks ();
    N8_FlowRanges (F);
}

static void KeepRanges (Range** Old)
/* Those of all assignments together: put aside, and back */
{
    int I;
    if (*Old == 0) {
        *Old = xmalloc ((RCount + 1) * sizeof (Range));
        for (I = 0; I < RCount; ++I) {
            (*Old)[I].Min = F->V[I].Min;
            (*Old)[I].Max = F->V[I].Max;
        }
    } else {
        for (I = 0; I < RCount; ++I) {
            F->V[I].Min = (*Old)[I].Min;
            F->V[I].Max = (*Old)[I].Max;
        }
        xfree (*Old);
        *Old = 0;
    }
}

static void SimplifyWithRanges (void)
{
    int B, I;
    Range* All = 0;
    MakeBlocks ();
    N8_FlowRanges (F);
    KeepRanges (&All);
    for (B = 0; B < N8_BlockCount; ++B) {
        N8_RangesAt (B);
        for (I = N8_Blocks[B].First; I < N8_Blocks[B].End; ++I) {
            SimplifyStmt (F->St[I]);
            N8_RangesAfter (F->St[I]);
        }
    }
    KeepRanges (&All);
}

/*****************************************************************************/
/*                           registers for variables                         */
/*****************************************************************************/

typedef struct { Sym8* S; int V, Size, Votes, R, Stored, Part, Ptr, Other; } Access;
static Access* Acc;
static int AccCount, AccMax;

static Access* FindAccess (Sym8* S, int64_t V, int Size)
{
    int I;
    for (I = 0; I < AccCount; ++I) {
        if (Acc[I].S == S && Acc[I].V == V && Acc[I].Size == Size) {
            return &Acc[I];
        }
    }
    if (AccCount == AccMax) {
        AccMax = AccMax ? 2 * AccMax : 64;
        Acc = xrealloc (Acc, AccMax * sizeof (Access));
    }
    memset (&Acc[AccCount], 0, sizeof (Access));
    Acc[AccCount].S = S;
    Acc[AccCount].V = (int) V;
    Acc[AccCount].Size = Size;
    return &Acc[AccCount++];
}

static int IsVariable (const Sym8* S)
/* May it become registers? */
{
    return S->Frame || S->Own == 2;
}

static void NoteAccess (const Node* N, int Parent)
/* Parent: 1 = extended with zeros, 2 = with the sign, 0 = else */
{
    if (N == 0) {
        return;
    }
    if (N->Op == N_ADDR && IsVariable (N->S)) {
        N->S->Taken = 1;
        return;
    }
    if (N->Op == N_LOAD && N->A->Op == N_ADDR && IsVariable (N->A->S)) {
        if (N->Vol) {
            N->A->S->Taken = 1;
        } else {
            Access* A = FindAccess (N->A->S, N->A->V, N->Size);
            A->Votes += Parent == 1 ? 1 : Parent == 2 ? -1 : 0;
            if (N->Uns) {
                A->Ptr = 1;
            } else {
                A->Other = 1;
            }
        }
        return;
    }
    NoteAccess (N->A, N->Op == N_EXT ? (N->Uns ? 1 : 2) : 0);
    NoteAccess (N->B, 0);
}

static const Access* Whole (const Access* A)
/* The access that A is a part of */
{
    int I;
    for (I = 0; A->Part && I < AccCount; ++I) {
        if (Acc[I].S == A->S && !Acc[I].Part && Acc[I].V <= A->V && A->V + A->Size <= Acc[I].V + Acc[I].Size) {
            return &Acc[I];
        }
    }
    return A;
}

static Node* UseRegs (Node* N)
{
    if (N == 0) {
        return N;
    }
    if (N->Op == N_LOAD && N->A->Op == N_ADDR && IsVariable (N->A->S) && !N->A->S->Taken) {
        const Access* A = Whole (FindAccess (N->A->S, N->A->V, N->Size));
        Node* R = N8_Reg (F, A->R);
        if (A->V != N->A->V) {
            R = N8_Node (N_SHR, R->Size, R, N8_Const (8 * (N->A->V - A->V), 2));
        }
        return N8_Lo (R, N->Size);
    }
    N->A = UseRegs (N->A);
    N->B = UseRegs (N->B);
    return N;
}

static Node* UseMemory (Node* N, int Set)
/* The registers of static variables that cannot be registers become memory again */
{
    if (N == 0) {
        return N;
    }
    if (N->Op == N_ADDR && N->S->Own) {
        N->S->Own = Set;
        return N;
    }
    if (N->Op == N_VREG && F->V[N->R].Static == 2) {
        const Access* A = &Acc[F->V[N->R].TMin];
        return N8_Ext (N8_Node (N_LOAD, A->Size, N8_Addr (A->S, A->V), 0), F->V[N->R].Size, F->V[N->R].Uns);
    }
    N->A = UseMemory (N->A, Set);
    N->B = UseMemory (N->B, Set);
    return N;
}

static void AllUseMemory (int Set)
{
    int I, J;
    for (I = 0; I < F->StCount; ++I) {
        Stmt* S = F->St[I];
        S->A = UseMemory (S->A, Set);
        S->B = UseMemory (S->B, Set);
        for (J = 0; S->Op == S_CALL && J < S->Count; ++J) {
            S->Arg[J] = UseMemory (S->Arg[J], Set);
        }
        if (S->Op == S_ASSIGN && F->V[S->R].Static == 2) {
            const Access* A = &Acc[F->V[S->R].TMin];
            S->Op = S_STORE;
            S->Size = A->Size;
            S->B = N8_Lo (S->A, A->Size);
            S->A = N8_Addr (A->S, A->V);
            S->R = -1;
        }
    }
}

int N8_IsSetjmp (const char* Name)
{
    return Name && strcmp (Name, "___setjmp") == 0;
}

int N8_StIsSetjmp (const Stmt* S)
{
    return (S->Op == S_CALL && S->S && N8_IsSetjmp (S->S->Name)) || (S->Op == S_ASM && strstr (S->Text, "___setjmp"));
}

int N8_HasSetjmp (const Fn* F)
/* Does it call setjmp? Such a function goes on behind that call once more, after any later call in it, and no way that the statements show
** leads there. So its variables all stay in memory as if their address were used, none shares its place with another one, nothing is
** kept from one statement to a later one, and it is not copied into its callers.
*/
{
    int I;
    for (I = 0; I < F->StCount; ++I) {
        const Stmt* S = F->St[I];
        if (N8_StIsSetjmp (S)) {
            return 1;
        }
    }
    return 0;
}

static void Promote (void)
/* Automatic variables that are only read and written directly become registers, also single members of a struct. Static variables
** of the function too, if it always writes them before it reads them.
*/
{
    int I, J;
    int Statics = 0;
    AccCount = 0;
    if (F->Rec == REC_NO && !F->HasAsm) {               /* (__asm__ may name them) */
        AllUseMemory (2);
    }
    for (I = 0; I < F->StCount; ++I) {
        Stmt* S = F->St[I];
        if (S->Op == S_STORE && S->A->Op == N_ADDR && IsVariable (S->A->S)) {
            if (S->Vol) {
                S->A->S->Taken = 1;
            } else {
                FindAccess (S->A->S, S->A->V, S->Size)->Stored = 1;
            }
        } else {
            NoteAccess (S->A, 0);
        }
        NoteAccess (S->B, 0);
        for (J = 0; S->Op == S_CALL && J < S->Count; ++J) {
            NoteAccess (S->Arg[J], 0);
        }
    }
    J = AccCount;
    for (I = 0; I < J; ++I) {
        if (Acc[I].S->Param && (Acc[I].S->Size == 2 || Acc[I].S->Size == 4)) {
            FindAccess (Acc[I].S, 0, Acc[I].S->Size);   /* (all of it comes from the caller) */
        }
    }
    for (I = 0; I < AccCount; ++I) {
        Access* A = &Acc[I];
        for (J = 0; J < AccCount; ++J) {                /* parts of each other */
            const Access* B = &Acc[J];
            if (I != J && A->S == B->S && A->V < B->V + B->Size && B->V < A->V + A->Size) {
                if (B->V <= A->V && A->V + A->Size <= B->V + B->Size && !A->Stored) {
                    A->Part = 1;                        /* (reads a part of a longer one) */
                } else if (!(A->V <= B->V && B->V + B->Size <= A->V + A->Size && !B->Stored)) {
                    A->S->Taken = 1;
                }
            }
        }
        if (F->SetJmp || (F->Variadic && A->S->Param)) {
            A->S->Taken = 1;
        }
    }
    for (I = 0; I < AccCount; ++I) {
        Access* A = &Acc[I];
        if (!A->S->Taken && !A->Part) {
            A->R = N8_NewReg (F, A->Size == 4 ? 4 : 2);
            if (A->Size == 1) {
                F->V[A->R].Narrow = 1;
                F->V[A->R].Uns = A->S->Param ? A->S->Uns : A->Votes >= 0;
            }
            F->V[A->R].Ptr = A->Ptr && !A->Other;       /* (always read as a pointer) */
            if (A->S->Param) {
                F->V[A->R].Param = 1 + A->S->Off + A->V;
                F->V[A->R].Home = A->S;
            }
            F->V[A->R].Static = A->S->Static && F->Rec != REC_NO;
            if (A->S->Own) {
                F->V[A->R].Static = 1;
                F->V[A->R].TMin = I;
                Statics = 1;
            }
        }
    }
    for (I = 0; I < F->StCount; ++I) {
        Stmt* S = F->St[I];
        if (S->Op == S_STORE && S->A->Op == N_ADDR && IsVariable (S->A->S) && !S->A->S->Taken) {
            const Access* A = FindAccess (S->A->S, S->A->V, S->Size);
            S->Op = S_ASSIGN;
            S->R = A->R;
            S->A = UseRegs (S->B);
            S->B = 0;
            if (A->Size == 1) {
                S->A = N8_Ext (S->A, 2, F->V[A->R].Uns);
            }
            continue;
        }
        S->A = UseRegs (S->A);
        S->B = UseRegs (S->B);
        for (J = 0; S->Op == S_CALL && J < S->Count; ++J) {
            S->Arg[J] = UseRegs (S->Arg[J]);
        }
    }
    if (Statics) {
        /* those whose value may come from the call before */
        N8_Liveness (F);
        for (I = 0; I < AccCount; ++I) {
            if (!Acc[I].S->Taken && !Acc[I].Part && Acc[I].S->Own && BIT_GET (N8_Blocks[0].In, Acc[I].R)) {
                F->V[Acc[I].R].Static = 2;
            }
        }
    }
    AllUseMemory (1);
}

/*****************************************************************************/
/*                                 values                                    */
/*****************************************************************************/

Node* N8_Replace (Node* N, int R, Node* By)
{
    Node* A;
    Node* B;
    if (N == 0) {
        return N;
    }
    if (N->Op == N_VREG) {
        return N->R == R ? By : N;
    }
    A = N8_Replace (N->A, R, By);
    B = N8_Replace (N->B, R, By);
    if (A != N->A || B != N->B) {
        Node* M = xmalloc (sizeof (Node));
        *M = *N;
        M->A = A;
        M->B = B;
        return M;
    }
    return N;
}

static void StReplace (Stmt* S, int R, Node* By)
{
    int J;
    S->A = N8_Replace (S->A, R, By);
    S->B = N8_Replace (S->B, R, By);
    for (J = 0; S->Op == S_CALL && J < S->Count; ++J) {
        S->Arg[J] = N8_Replace (S->Arg[J], R, By);
    }
}

static int DeadAfter (const Block* K, int At, int R)
/* Is the value of the register not used after the statement? */
{
    int I;
    if (F->St[At]->R == R) {
        return 1;
    }
    for (I = At + 1; I < K->End; ++I) {
        if (N8_StUses (F->St[I], R)) {
            return 0;
        }
        if (F->St[I]->R == R) {
            return 1;
        }
    }
    return !BIT_GET (K->Out, R);
}

static int StVolatileLoads (const Stmt* S)
{
    int J, N = N8_HasLoad (S->A, 1) + N8_HasLoad (S->B, 1);
    for (J = 0; S->Op == S_CALL && J < S->Count; ++J) {
        N += N8_HasLoad (S->Arg[J], 1);
    }
    return N;
}

static int Depth (const Node* N)
{
    int A, B;
    if (N == 0) {
        return 0;
    }
    A = Depth (N->A);
    B = Depth (N->B);
    return 1 + (A > B ? A : B);
}

static int IsCheapLoad (const Node* N)
/* A static variable (also a char, extended): a second LDX of it costs no more than a register */
{
    if (N->Op == N_EXT && N->Uns && N->Size == 2) {
        N = N->A;
    }
    return N->Op == N_LOAD && !N->Vol && N->Size <= 2 && N->A->Op == N_ADDR && !N->A->S->Frame;
}

static int AllUsesReachable (const Block* K, int At)
/* Can the value of the assignment replace the register everywhere? How many uses, 0: no */
{
    const Stmt* S = F->St[At];
    int J, N = 0;
    for (J = At + 1; J < K->End; ++J) {
        const Stmt* U = F->St[J];
        N += N8_StUses (U, S->R);
        if (U->R == S->R) {
            return N;
        }
        if (N8_Changes (U, S->A)) {
            for (++J; J < K->End; ++J) {
                if (N8_StUses (F->St[J], S->R)) {
                    return 0;
                }
                if (F->St[J]->R == S->R) {
                    return N;
                }
            }
            break;
        }
    }
    return BIT_GET (K->Out, S->R) ? 0 : N;
}

static int64_t Most (const Node* N);

static int AddsMore (const Node* N, int R)
/* Is the register, or the register + a constant, added to something else? Then it is better a pointer: (r),y */
{
    if (N == 0) {
        return 0;
    }
    if (N->Op == N_ADD && N->B->Op != N_CONST && N->B->Op != N_ADDR &&
        (N8_SameTree (N->A, N8_Reg (F, R)) || N8_SameTree (N->B, N8_Reg (F, R)))) {
        return 1;
    }
    return AddsMore (N->A, R) || AddsMore (N->B, R);
}

static int StAddsMore (const Stmt* S, int R)
{
    int J, N = AddsMore (S->A, R) || AddsMore (S->B, R);
    for (J = 0; S->Op == S_CALL && J < S->Count; ++J) {
        N |= AddsMore (S->Arg[J], R);
    }
    return N;
}

static int Addresses (void)
/* r = index + variable; *(r + 2) ... : the index is enough in the register, the CPU adds the variable's address. For all uses */
{
    int I, J, Change = 0;
    int* Defs = xmalloc ((F->VCount + 1) * sizeof (int));
    memset (Defs, 0, (F->VCount + 1) * sizeof (int));
    for (I = 0; I < F->StCount; ++I) {
        if (F->St[I]->R >= 0) {
            ++Defs[F->St[I]->R];
        }
    }
    for (I = 0; I < F->StCount; ++I) {
        Stmt* S = F->St[I];
        if (S->Op == S_ASSIGN && Defs[S->R] == 1 && !F->V[S->R].Param && !F->V[S->R].Phi && S->A->Op == N_ADD && S->A->B->Op == N_ADDR &&
            !S->A->B->S->Frame && NonNeg (S->A->A) && (!N8_Byte || Most (S->A->A) < 256)) {
            int R;
            for (J = 0; J < F->StCount && !StAddsMore (F->St[J], S->R); ++J) {
            }
            if (J < F->StCount) {
                continue;
            }
            R = N8_NewReg (F, 2);
            Node* By = N8_Node (N_ADD, 2, N8_Reg (F, R), S->A->B);
            N8_Range (S->A->A, &F->V[R].Min, &F->V[R].Max);
            for (J = 0; J < F->StCount; ++J) {
                if (N8_StUses (F->St[J], S->R)) {
                    StReplace (F->St[J], S->R, By);
                }
            }
            S->R = R;
            S->A = S->A->A;
            Change = 1;
            break;                      /* (Defs) */
        }
    }
    xfree (Defs);
    return Change;
}

static int Copies (void)
/* A register that is only a copy of another one: the other one instead, if it does not change as long as the copy is needed. (Often
** the parameters of functions that have been put into this one.) The liveness is up to date
*/
{
    int I, B, R, Change = 0, Words = (F->VCount + 31) / 32 + 1;
    int* Defs = xmalloc ((F->VCount + 1) * sizeof (int));
    int* Of = xmalloc ((F->VCount + 1) * sizeof (int));         /* the original of each copy, -1: it is none */
    char* HasCopy = xmalloc (F->VCount + 1);
    unsigned* Live = xmalloc (Words * 4);
    memset (Defs, 0, (F->VCount + 1) * sizeof (int));
    memset (HasCopy, 0, F->VCount + 1);
    for (I = 0; I < F->StCount; ++I) {
        if (F->St[I]->R >= 0) {
            ++Defs[F->St[I]->R];
        }
    }
    for (R = 0; R < F->VCount; ++R) {
        Of[R] = -1;
    }
    for (I = 0; I < F->StCount; ++I) {
        const Stmt* S = F->St[I];
        if (S->Op == S_ASSIGN && S->A->Op == N_VREG && S->A->R != S->R && Defs[S->R] == 1 && !F->V[S->R].Param &&
            F->V[S->R].Size == F->V[S->A->R].Size && !BIT_GET (N8_Blocks[0].In, S->R)) {
            Of[S->R] = S->A->R;
            HasCopy[S->A->R] = 1;
        }
    }
    for (B = 0; B < N8_BlockCount; ++B) {
        memcpy (Live, N8_Blocks[B].Out, Words * 4);
        for (I = N8_Blocks[B].End - 1; I >= N8_Blocks[B].First; --I) {
            const Stmt* S = F->St[I];
            if (S->R >= 0) {
                if (HasCopy[S->R]) {
                    for (R = 0; R < F->VCount; ++R) {
                        if (Of[R] == S->R && BIT_GET (Live, R)) {
                            Of[R] = -1;
                        }
                    }
                }
                BIT_CLR (Live, S->R);
            }
            N8_StNoteUses (S, Live, 0);
        }
    }
    for (R = 0; R < F->VCount; ++R) {
        if (Of[R] >= 0 && Of[Of[R]] < 0) {              /* (a copy of a copy: the next time) */
            for (I = 0; I < F->StCount; ++I) {
                if (N8_StUses (F->St[I], R)) {
                    StReplace (F->St[I], R, N8_Reg (F, Of[R]));
                    Change = 1;
                }
            }
        }
    }
    xfree (Defs);
    xfree (Of);
    xfree (HasCopy);
    xfree (Live);
    return Change;
}

static int Forward (void)
/* A value used once goes to its place of use; copies and constants replace the register that holds them */
{
    int B, I, J, Change = 0;
    int* Defs = xmalloc ((F->VCount + 1) * sizeof (int));
    int* DefAt = xmalloc ((F->VCount + 1) * sizeof (int));
    memset (Defs, 0, (F->VCount + 1) * sizeof (int));
    for (I = 0; I < F->StCount; ++I) {
        if (F->St[I]->R >= 0) {
            ++Defs[F->St[I]->R];
            DefAt[F->St[I]->R] = I;
        }
    }
    for (I = 0; I < F->VCount; ++I) {
        const Stmt* S;
        if (Defs[I] != 1 || F->V[I].Param) {
            continue;
        }
        S = F->St[DefAt[I]];
        if (S->Op == S_ASSIGN && (S->A->Op == N_CONST || S->A->Op == N_ADDR)) {
            for (J = 0; J < F->StCount; ++J) {
                if (N8_StUses (F->St[J], I)) {
                    StReplace (F->St[J], I, S->A);
                    Change = 1;
                }
            }
        }
    }
    N8_Liveness (F);
    if (Copies ()) {
        Change = 1;
        N8_Liveness (F);
    }
    for (B = 0; B < N8_BlockCount; ++B) {
        const Block* K = &N8_Blocks[B];
        for (I = K->First; I < K->End; ++I) {
            Stmt* S = F->St[I];
            int R = S->R;
            int Leaf;
            if (S->Op != S_ASSIGN) {
                continue;
            }
            if (S->A->Op == N_VREG && S->A->R == R) {
                S->Op = S_NOP;
                S->R = -1;
                S->A = 0;
                Change = 1;
                continue;
            }
            Leaf = S->A->Op == N_CONST || S->A->Op == N_ADDR || S->A->Op == N_VREG;
            if (!Leaf && IsCheapLoad (S->A)) {
                int Uses = AllUsesReachable (K, I);
                Leaf = Uses > 0 && Uses <= 3;
            }
            for (J = I + 1; J < K->End; ++J) {
                Stmt* U = F->St[J];
                int N = N8_StUses (U, R);
                if (N) {
                    if (Leaf) {
                        StReplace (U, R, S->A);
                        Change = 1;
                    } else {
                        if (N == 1 && DeadAfter (K, J, R) && Depth (S->A) < 40 && !N8_HasLoad (S->A, 1)) {
                            StReplace (U, R, S->A);
                            S->Op = S_NOP;
                            S->R = -1;
                            S->A = 0;
                            Change = 1;
                        }
                        break;
                    }
                }
                if (U->R == R || N8_Changes (U, S->A)) {
                    break;
                }
            }
        }
    }
    xfree (Defs);
    xfree (DefAt);
    return Change;
}

static int RemoveDead (void)
/* Assignments to registers that are not used any more */
{
    int B, I, Change = 0;
    N8_Liveness (F);
    for (B = 0; B < N8_BlockCount; ++B) {
        const Block* K = &N8_Blocks[B];
        int W = (F->VCount + 31) / 32 + 1;
        unsigned* Live = xmalloc (W * 4);
        memcpy (Live, K->Out, W * 4);
        for (I = K->End - 1; I >= K->First; --I) {
            Stmt* S = F->St[I];
            if (S->R >= 0 && !BIT_GET (Live, S->R)) {
                if (S->Op == S_ASSIGN && !N8_HasLoad (S->A, 1)) {
                    S->Op = S_NOP;
                    S->R = -1;
                    S->A = 0;
                    Change = 1;
                    continue;
                }
                if (S->Op == S_CALL) {
                    S->R = -1;
                    S->Size = 0;
                    Change = 1;
                }
            }
            if (S->R >= 0) {
                BIT_CLR (Live, S->R);
            }
            N8_StNoteUses (S, Live, 0);
        }
        xfree (Live);
    }
    Compact ();
    return Change;
}

static int Rotate (void)
/* A loop whose condition is at its beginning: move the condition to its end, one jump less on each way through it */
{
    int I, J, H, B, E;
    N8_FindLabels (F);
    for (J = 0; J < F->StCount; ++J) {
        Stmt** New;
        Stmt* S = F->St[J];
        Stmt* X;
        int N = 0, Body;
        if (S->Op != S_JUMP) {
            continue;
        }
        H = N8_LabelAt[S->L & 0xFFFF];
        if (H > J) {
            continue;
        }
        for (B = H + 1; B < J && F->St[B]->Op != S_BRANCH && F->St[B]->Op != S_LABEL && !IsEnd (F->St[B]); ++B) {
        }
        if (B >= J || F->St[B]->Op != S_BRANCH || B - H > 8) {
            continue;
        }
        New = xmalloc ((F->StCount + 4) * sizeof (Stmt*));
        Body = N8_NewLabel ();
        E = F->St[B]->L;
        for (I = 0; I < H; ++I) {
            New[N++] = F->St[I];
        }
        X = N8_NewStmt (S_JUMP);
        X->L = S->L;
        New[N++] = X;                                   /* (CleanJumps deletes it if nothing comes here) */
        X = N8_NewStmt (S_LABEL);
        X->L = Body;
        New[N++] = X;
        for (I = B + 1; I < J; ++I) {
            New[N++] = F->St[I];
        }
        for (I = H; I <= B; ++I) {
            New[N++] = F->St[I];
        }
        F->St[B]->L = Body;
        F->St[B]->Sense = !F->St[B]->Sense;
        S->L = E;
        for (I = J; I < F->StCount; ++I) {
            New[N++] = F->St[I];
        }
        xfree (F->St);
        F->St = New;
        F->StMax = F->StCount + 4;
        F->StCount = N;
        return 1;
    }
    return 0;
}

/* -- values of registers that are worked out again and again: i * 12 of things[i].x -- */

static int RegsOf (const Node* N, int* R, int Count)
/* The registers (at most two) whose values alone the tree is made of; returns their number, -1: more, or loads */
{
    int I;
    switch (N->Op) {
        case N_CONST:
            return Count;
        case N_VREG:
            for (I = 0; I < Count && R[I] != N->R; ++I) {
            }
            if (I == 2) {
                return -1;
            }
            R[I] = N->R;
            return I == Count ? Count + 1 : Count;
        case N_EXT: case N_LO:
            return RegsOf (N->A, R, Count);
        case N_ADD: case N_SUB: case N_SHL: case N_MUL: case N_AND:
            Count = RegsOf (N->A, R, Count);
            return Count < 0 ? -1 : RegsOf (N->B, R, Count);
        case N_ADDR:                    /* (known when the program is linked, but not on the C stack) */
            return N8_Byte && !(N->S->Frame && F->Rec != REC_NO) ? Count : -1;
        default:
            return -1;
    }
}

static int Contains (const Node* N, int R)
{
    return N && ((N->Op == N_VREG && N->R == R) || Contains (N->A, R) || Contains (N->B, R));
}

static int Linear (const Node* N, int V, int64_t* By)
/* Does the value change by BY when the register changes by 1? */
{
    int64_t A, B;
    switch (N->Op) {
        case N_CONST:
            *By = 0;
            return 1;
        case N_VREG:
            *By = N->R == V;
            return N->R != V || (N->Size == 2 && N->V == 0);
        case N_ADD: case N_SUB:
            if (N->Size != 2 || !Linear (N->A, V, &A) || !Linear (N->B, V, &B)) {
                return 0;
            }
            *By = N->Op == N_ADD ? A + B : A - B;
            return 1;
        case N_SHL: case N_MUL:
            if (N->Size != 2 || N->B->Op != N_CONST || !Linear (N->A, V, &A)) {
                return 0;
            }
            *By = N->Op == N_SHL ? A * (INT64_C (1) << N->B->V) : A * N->B->V;
            return 1;
        default:
            *By = 0;
            return !Contains (N, V);
    }
}

static int MovesBy (const Stmt* S, const Node* N, int V, int64_t* By)
/* The statement gives the register a new value: does the value of the tree only change by a number? */
{
    if (S->Op != S_ASSIGN || S->A->Op != N_ADD || S->A->Size != 2 || S->A->A->Op != N_VREG || S->A->A->R != V || S->A->B->Op != N_CONST ||
        !Linear (N, V, By)) {
        return 0;
    }
    *By = (short) (*By * S->A->B->V);
    return 1;
}

static int Costs (const Node* N)
/* About how many cycles to work it out in A, more than the register takes? */
{
    switch (N->Op) {
        case N_EXT:
            return Costs (N->A) + 3;
        case N_ADD: case N_SUB:
            return Costs (N->A) + Costs (N->B) + (N->Op == N_SUB && N->B->Op == N_VREG ? 9 : 5);
        case N_AND:
            return Costs (N->A) + 3;
        case N_SHL:
            return Costs (N->A) + (N->B->V < 5 ? 2 * (int) N->B->V : 10);
        case N_MUL:
            return Costs (N->A) + (N->Size == 2 ? 20 : 40);
        case N_LO:
            return Costs (N->A);
        default:
            return 0;
    }
}

static Node* Often[200];                /* the values, */
static int64_t OftenUses[200];             /* how often each is used, 8 times more in a loop */
static int OftenBlock[200];
static const Node* OftenIn[200];        /* the value that it was a part of */
static int OftenCount;
static int OftenPart;                    /* 8-bit CPUs: what is in X or Y is lost at a call */

static int64_t LoopWeight (int Block)
{
    int D = N8_Blocks[Block].Depth;
    return INT64_C (1) << (3 * (D < 4 ? D : 4));
}

static void NoteTerms (Node* A, int Block);

static void NoteOften (Node* N, const Node* In, int Block)
/* (the same index twice in a block is there in X or Y, but not a part of two of them) */
{
    int I, R[2];
    if (N == 0) {
        return;
    }
    if (N->Size == 2 && (((N->Op == N_SHL || N->Op == N_MUL) && N->B->Op == N_CONST) || ((N->Op == N_ADD || N->Op == N_SUB) && N->B->Op != N_CONST)) &&
        Costs (N) > 1 && RegsOf (N, R, 0) > 0) {
        for (I = 0; I < OftenCount && !N8_SameTree (Often[I], N); ++I) {
        }
        if (I < 200) {
            if (I == OftenCount) {
                Often[I] = N;
                OftenUses[I] = 0;
                OftenBlock[I] = -1;
                ++OftenCount;
            }
            if (In && In->Op == N_ADD && In->B->Op != N_VREG && In->A->Op != N_VREG && In->B->Op != N_LOAD) {
                In = N;
            }
            if (OftenBlock[I] != Block + OftenPart || (OftenIn[I] != In && !(OftenIn[I] && In && N8_SameTree (OftenIn[I], In)))) {
                OftenBlock[I] = Block + OftenPart;
                OftenIn[I] = In;
                OftenUses[I] += LoopWeight (Block);
            }
        }
        if (N->Op == N_SHL || N->Op == N_MUL) {
            return;
        }
    }
    if (N8_Byte && N->Op == N_LOAD) {
        NoteTerms (N->A, Block);
        return;
    }
    NoteOften (N->A, N, Block);
    NoteOften (N->B, N, Block);
}

static void NoteTerms (Node* A, int Block)
/* 8-bit CPUs: the parts of an address. KeepAddress () has looked at their sum */
{
    if (A->Op == N_ADD) {
        NoteTerms (A->A, Block);
        NoteTerms (A->B, Block);
    } else {
        NoteOften (A, 0, Block);
    }
}

#define MAX_KEPT 30
static Node* Kept[MAX_KEPT];            /* the values that have a register of their own already, */
static int KeptReg[MAX_KEPT];
static int KeptCount;

static Node* NewValue (Node* N, const Stmt* S)
/* The value after the assignment: made of what is assigned, if that is not more work. (y - 1) * 32 is y * 32 - 32, and y * 32 may be there */
{
    int I;
    Node* M;
    if (S->Op != S_ASSIGN || S->A->Size != 2 || N8_HasLoad (S->A, 0) || Contains (S->A, S->R)) {
        return N;
    }
    M = Simp (N8_Instead (N, N8_Reg (F, S->R), S->A));
    for (I = 0; I < KeptCount; ++I) {
        if (!Contains (Kept[I], S->R)) {                                /* (that one follows a moment later) */
            M = N8_Instead (M, Kept[I], N8_Reg (F, KeptReg[I]));
        }
    }
    if (N8_Byte) {
        int A[2], B[2];
        if (RegsOf (M, A, 0) > RegsOf (N, B, 0)) {                      /* (a second number of 16 bits to add) */
            return N;
        }
    }
    return Costs (M) <= Costs (N) + 5 ? M : N;
}

static Node* Point (Node* N, int Size, Node* By);
static Node* UsePointer (Node* N, Node* By);

static int GivesAddress (const Stmt* S);

static Node* UseOften (Node* N, Node* By)
{
    return N8_Instead (N, Often[0], By);
}

static void Follow (Node* (*Use) (Node*, Node*))
/* Often[0] gets a register that has the value whenever it is used; Use () puts it into a tree */
{
    Node* Value = Often[0];
    int I, J, V[2], Count = RegsOf (Value, V, 0), R = N8_NewReg (F, 2);
    Stmt** New = xmalloc ((2 * F->StCount + 2) * sizeof (Stmt*));
    Node* By = N8_Reg (F, R);
    int N = 0;
    N8_Range (Value, &F->V[R].Min, &F->V[R].Max);
    F->V[R].Least = F->V[R].Min;
    F->V[R].Most = F->V[R].Max;
    if (F->V[V[0]].Param || (Count == 2 && F->V[V[1]].Param)) {
        Stmt* T = N8_NewStmt (S_ASSIGN);
        T->R = R;
        T->A = Value;
        New[N++] = T;
    }
    for (I = 0; I < F->StCount; ++I) {
        Stmt* S = F->St[I];
        if (Use == UsePointer && (S->Op == S_STORE || GivesAddress (S))) {
            S->A = Point (S->A, S->Op == S_STORE ? S->Size : 0, By);
        }
        S->A = Use (S->A, By);
        S->B = Use (S->B, By);
        for (J = 0; S->Op == S_CALL && J < S->Count; ++J) {
            S->Arg[J] = Use (S->Arg[J], By);
        }
        New[N++] = S;
        if (S->R >= 0 && (S->R == V[0] || (Count == 2 && S->R == V[1]))) {
            Stmt* T = N8_NewStmt (S_ASSIGN);
            int64_t Step;
            T->R = R;
            T->A = MovesBy (S, Value, S->R, &Step) ? Simp (N8_Node (N_ADD, 2, N8_Reg (F, R), N8_Const (Step, 2))) : NewValue (Value, S);
            New[N++] = T;
        }
    }
    F->StMax = 2 * F->StCount + 2;
    F->StCount = N;
    xfree (F->St);
    F->St = New;
    Kept[KeptCount] = Value;
    KeptReg[KeptCount++] = R;
}

static int KeepOften (void)
/* The best of them gets a register that always follows the one it is made of. (N8_Liveness was just called) */
{
    int B, I, J, K, Best = -1, V[2], Count;
    int64_t Gain = 5;
    OftenCount = OftenPart = 0;
    for (B = 0; B < N8_BlockCount; ++B) {
        for (I = N8_Blocks[B].First; I < N8_Blocks[B].End; ++I) {
            const Stmt* S = F->St[I];
            if (N8_Byte && S->Op == S_STORE) {
                NoteTerms (S->A, B);
            } else {
                NoteOften (S->A, 0, B);
            }
            NoteOften (S->B, 0, B);
            for (J = 0; S->Op == S_CALL && J < S->Count; ++J) {
                NoteOften (S->Arg[J], 0, B);
            }
            if (N8_Byte && S->Op == S_CALL) {
                OftenPart += N8_BlockCount;
            }
        }
    }
    for (I = 0; I < OftenCount; ++I) {
        int C = Costs (Often[I]);
        int64_t G, Defs = 0;
        Count = RegsOf (Often[I], V, 0);
        for (K = 0; K < Count; ++K) {
            const VReg* P = &F->V[V[K]];
            if ((P->Static && !N8_Byte) || (!P->Param && (P->Entry || BIT_GET (N8_Blocks[0].In, V[K])))) {
                break;
            }
            if (P->Param) {
                Defs = C + 4;
            }
        }
        if (K < Count) {
            continue;
        }
        for (B = 0; B < N8_BlockCount; ++B) {
            for (J = N8_Blocks[B].First; J < N8_Blocks[B].End; ++J) {
                const Stmt* S = F->St[J];
                int64_t By;
                if (S->R >= 0 && (S->R == V[0] || (Count == 2 && S->R == V[1]))) {
                    int Step = MovesBy (S, Often[I], S->R, &By);
                    Defs += LoopWeight (B) * (!Step ? C + 4 : By == 0 ? 0 : By >= -2 && By <= 2 ? 5 : 13);
                }
                if (F->Rec != REC_NO && S->Op == S_CALL && BIT_GET (N8_Blocks[B].Out, V[0]) && BIT_GET (N8_Blocks[B].Out, V[Count - 1]) &&
                    N8_ProgReenters (F, S)) {
                    Defs += LoopWeight (B) * 25;                        /* one more value to save and to get back */
                }
            }
        }
        G = OftenUses[I] * C - Defs;
        if (G > Gain) {
            Gain = G;
            Best = I;
        }
    }
    if (Best < 0) {
        return 0;
    }
    Often[0] = Often[Best];
    Follow (UseOften);
    return 1;
}

/* 8-bit CPUs: an address is quick as a pointer in the zero page and a byte in Y, so the rest of it is worth a register. *(v + x + array) with
** a byte x: v + array. Several arrays, or distances, may share the pointer
*/
typedef struct {
    Node* T[4];                         /* what is added, besides a number and an object */
    int N, Bytes;                       /* the first ones are bytes */
    Sym8* S;
    int64_t V;
    int Size, Block;                    /* (Size 0: it is only worked out here, not used) */
} Address;
static Address Addr[300];
static int AddrCount;
static const Address* Pointer;          /* the part that gets the register */

static int64_t Most (const Node* N)
/* The highest value of a byte, 256: it is none */
{
    int64_t Min, Max;
    N8_Range (N, &Min, &Max);
    return Min >= 0 && Max <= 255 ? Max : 256;
}

static int SumOf (Node* N, Address* A)
{
    switch (N->Op) {
        case N_ADD:
            return N->Size == 2 && SumOf (N->A, A) && SumOf (N->B, A);
        case N_CONST:
            A->V += Signed (N->V, 2);
            return 1;
        case N_ADDR:
            if (A->S) {
                return 0;
            }
            A->S = N->S;
            A->V += N->V;
            return 1;
        default:
            if (A->N == 4) {
                return 0;
            }
            A->T[A->N++] = N;
            if (Most (N) < 256) {
                Node* T = A->T[A->Bytes];
                A->T[A->Bytes++] = N;
                A->T[A->N - 1] = T;
            }
            return 1;
    }
}

static int Splits (Node* N, int Size, Address* A)
{
    memset (A, 0, sizeof (*A));
    A->Size = Size;
    return N->Size == 2 && SumOf (N, A) && A->N > 0;
}

static int Rest (const Address* A, const Address* P, int* Index)
/* Is A this pointer and a byte? */
{
    int I, J, Used = 0;
    *Index = -1;
    if (A->S != P->S || A->N < P->N || A->N > P->N + 1 || A->V < P->V) {
        return 0;
    }
    for (I = 0; I < A->N; ++I) {
        for (J = 0; J < P->N && (Used >> J & 1 || !N8_SameTree (A->T[I], P->T[J])); ++J) {
        }
        if (J < P->N) {
            Used |= 1 << J;
        } else if (*Index >= 0 || I >= A->Bytes) {
            return 0;
        } else {
            *Index = I;
        }
    }
    return A->N == P->N + (*Index >= 0) && A->V - P->V + (*Index >= 0 ? Most (A->T[*Index]) : 0) + A->Size <= 256;
}

static void NoteAddress (Node* N, int Size, int Block)
{
    if (AddrCount < 300 && Splits (N, Size, &Addr[AddrCount])) {
        Addr[AddrCount++].Block = Block;
    }
}

static void NoteAddresses (const Node* N, int Block)
{
    if (N) {
        if (N->Op == N_LOAD) {
            NoteAddress (N->A, N->Size, Block);
        }
        NoteAddresses (N->A, Block);
        NoteAddresses (N->B, Block);
    }
}

static int IsKept (int R)
{
    int I;
    for (I = 0; I < KeptCount && KeptReg[I] != R; ++I) {
    }
    return I < KeptCount;
}

static int GivesAddress (const Stmt* S)
/* r = v + x + array, and r is not one of our pointers */
{
    Address A;
    return S->Op == S_ASSIGN && S->A->Op == N_ADD && S->A->Size == 2 && !IsKept (S->R) && Splits (S->A, 0, &A) && A.S;
}

static Node* Point (Node* N, int Size, Node* By)
/* The address, made of the register if it can be */
{
    Address A;
    int I;
    if (!Splits (N, Size, &A) || !Rest (&A, Pointer, &I)) {
        return N;
    }
    if (I >= 0) {
        By = N8_Node (N_ADD, 2, By, A.T[I]);
    }
    return A.V == Pointer->V ? By : N8_Node (N_ADD, 2, By, N8_Const (A.V - Pointer->V, 2));
}

static Node* UsePointer (Node* N, Node* By)
{
    Node *A, *B;
    if (N == 0) {
        return 0;
    }
    A = N->Op == N_LOAD ? Point (N->A, N->Size, By) : N->A;
    A = UsePointer (A, By);
    B = UsePointer (N->B, By);
    if (A != N->A || B != N->B) {
        Node* M = xmalloc (sizeof (Node));
        *M = *N;
        M->A = A;
        M->B = B;
        return M;
    }
    return N;
}

static Node* InBounds (Node* N, int Size)
/* The address of an access to an object is in that object: what is added to its beginning is not more than that. So it is often a
** byte: with short a[100], i * 2 is one. (Size: of the access)
*/
{
    Address A;
    int I, Last, Sure = 1;
    Node* Sum = 0;
    if (!Splits (N, Size, &A) || A.Bytes == A.N || A.S == 0 || A.S->Func || A.S->Open || A.S->Size < 4) {
        return N;
    }
    Last = A.S->Size - Size - (int) A.V;                        /* (the highest sum) */
    for (I = 0; I < A.N; ++I) {
        int64_t Min, Max;
        N8_Range (A.T[I], &Min, &Max);
        Sure &= Min >= 0;
    }
    if (Last < 0 || Last > 255 || !(Sure || (A.N == 1 && A.V <= 0))) {
        return N;
    }
    for (I = 0; I < A.N; ++I) {
        Node* T = N8_Lo (A.T[I], 1);
        Sum = Sum ? N8_Node (N_ADD, 1, Sum, T) : T;
    }
    return N8_Node (N_ADD, 2, N8_Ext (Sum, 2, 1), N8_Addr (A.S, A.V));
}

static int Access8 (const Node* A, int Size, int R, Node* Value, int* Good)
{
    int64_t Off = 0;
    if (A->Op == N_ADD && A->B->Op == N_CONST) {
        Off = Signed (A->B->V, 2);
        A = A->A;
    }
    if (A->Op != N_VREG || A->R != R) {
        return 0;
    }
    if (InBounds (Value, Size + (int) Off) == Value || Off < 0) {
        *Good = 0;
    }
    return 1;
}

static int Accesses (const Node* N, int R, Node* Value, int* Good)
/* How often is there an access to what the register, or it + a number, points to? Good is 0 if one does not tell that Value, the
** address in the register, has a byte as the index
*/
{
    int Count = 0;
    if (N == 0) {
        return 0;
    }
    if (N->Op == N_LOAD) {
        Count = Access8 (N->A, N->Size, R, Value, Good);
    }
    return Count + Accesses (N->A, R, Value, Good) + Accesses (N->B, R, Value, Good);
}

static Node* OnlyAccesses (Node* Value, int R)
/* r = &a[n].x: the same as in InBounds () if the register is only used for accesses, as in a[n].x += 5 */
{
    int I, J, Good = 1;
    for (I = 0; I < F->StCount && Good; ++I) {
        const Stmt* S = F->St[I];
        int Uses = N8_StUses (S, R);
        if (Uses) {
            Uses -= Accesses (S->A, R, Value, &Good) + Accesses (S->B, R, Value, &Good);
            for (J = 0; S->Op == S_CALL && J < S->Count; ++J) {
                Uses -= Accesses (S->Arg[J], R, Value, &Good);
            }
            if (S->Op == S_STORE) {
                Uses -= Access8 (S->A, S->Size, R, Value, &Good);
            }
            Good &= Uses == 0;
        }
    }
    return Good ? InBounds (Value, 1) : Value;
}

static Node* AllInBounds (Node* N)
{
    Node *A, *B;
    if (N == 0) {
        return 0;
    }
    A = AllInBounds (N->A);
    B = AllInBounds (N->B);
    if (N->Op == N_LOAD) {
        A = InBounds (A, N->Size);
    }
    if (A != N->A || B != N->B) {
        Node* M = xmalloc (sizeof (Node));
        *M = *N;
        M->A = A;
        M->B = B;
        return M;
    }
    return N;
}

static void Bounds8 (void)
{
    int I, J;
    for (I = 0; I < F->StCount; ++I) {
        Stmt* S = F->St[I];
        S->A = AllInBounds (S->A);
        S->B = AllInBounds (S->B);
        for (J = 0; S->Op == S_CALL && J < S->Count; ++J) {
            S->Arg[J] = AllInBounds (S->Arg[J]);
        }
        if (S->Op == S_STORE) {
            S->A = InBounds (S->A, S->Size);
        } else if (S->Op == S_ASSIGN && S->A->Op == N_ADD && S->A->Size == 2) {
            S->A = OnlyAccesses (S->A, S->R);
        }
    }
}

static int InAddresses (const Node* N, const Node* L)
/* How often is this load a part of an address in the tree? */
{
    return N == 0 ? 0 : N->Op == N_LOAD ? N8_CountIn (N->A, L) : InAddresses (N->A, L) + InAddresses (N->B, L);
}

static int StInAddresses (const Stmt* S, const Node* L)
{
    int J, N = (S->Op == S_STORE || GivesAddress (S) ? N8_CountIn (S->A, L) : InAddresses (S->A, L)) + InAddresses (S->B, L);
    for (J = 0; S->Op == S_CALL && J < S->Count; ++J) {
        N += InAddresses (S->Arg[J], L);
    }
    return N;
}

static int KeepLoad (Node* N, int At, int In)
/* A variable in memory that several addresses are made of, one behind the other (a[n].x, a[n].y; p->x, p->y), is read once. In: the
** tree is a part of an address; At: its statement
*/
{
    if (N == 0) {
        return 0;
    }
    if (In && N->Op == N_LOAD && !N->Vol && N->Size <= 2 && !N8_HasLoad (N, 1)) {
        int I, J, Count = 0;
        for (I = At; I < F->StCount && (I == At || F->St[I]->Op != S_LABEL); ++I) {
            Count += StInAddresses (F->St[I], N);
            if (IsEnd (F->St[I]) || N8_Changes (F->St[I], N)) {
                ++I;
                break;
            }
        }
        if (Count > 1) {
            int R = N8_NewReg (F, 2);
            Node* By = N8_Lo (N8_Reg (F, R), N->Size);
            Stmt* S = N8_NewStmt (S_ASSIGN);
            F->V[R].Narrow = F->V[R].Uns = N->Size == 1;
            for (J = At; J < I; ++J) {
                N8_StInstead (F->St[J], N, By);
            }
            S->R = R;
            S->A = N8_Ext (N, 2, 1);
            N8_InsertStmt (F, At, S);
            return 1;
        }
    }
    In |= N->Op == N_LOAD;
    return KeepLoad (N->A, At, In) || KeepLoad (N->B, At, In);
}

static int KeepLoads (void)
{
    int I, J, Any = 0;
    for (I = 0; I < F->StCount; ++I) {
        const Stmt* S = F->St[I];
        int Done = KeepLoad (S->A, I, S->Op == S_STORE || GivesAddress (S)) || KeepLoad (S->B, I, 0);
        for (J = 0; !Done && S->Op == S_CALL && J < S->Count; ++J) {
            Done = KeepLoad (S->Arg[J], I, 0);
        }
        Any |= Done;                    /* (the new one is looked at next: its address may be made of others) */
    }
    return Any;
}

static int WideOps (const Node* N)
/* Operations with 16 bits in a part of the address */
{
    switch (N->Op) {
        case N_ADD: case N_SUB: return WideOps (N->A) + WideOps (N->B) + 1;
        case N_SHL: case N_MUL: return 1;
        case N_EXT: case N_LO:  return N->A->Size == 1 ? 0 : WideOps (N->A);
        default:                return 0;
    }
}

static int Adds (const Address* A)
/* How many of them does the address need? */
{
    int I, N = A->N - (A->Bytes > 0) + (A->S != 0) - 1;
    for (I = A->Bytes; I < A->N; ++I) {
        N += WideOps (A->T[I]);
    }
    return N;
}

static Node* Whole8 (const Address* A)
{
    int I;
    Node* N = A->T[0];
    for (I = 1; I < A->N; ++I) {
        N = N8_Node (N_ADD, 2, N, A->T[I]);
    }
    return A->S ? N8_Node (N_ADD, 2, N, N8_Addr (A->S, A->V)) : A->V ? N8_Node (N_ADD, 2, N, N8_Const (A->V, 2)) : N;
}

static int KeepAddress (void)
/* (N8_Liveness was just called) */
{
    static const int PerByte[3] = { 40, 4, 1 };
    int Price = PerByte[IS_SMALL (F) ? 0 : IS_FAST (F) ? 2 : 1];
    int B, I, J, K, Without;
    int64_t Gain = 5;
    Address Best;
    Best.N = 0;
    AddrCount = 0;
    for (B = 0; B < N8_BlockCount; ++B) {
        for (I = N8_Blocks[B].First; I < N8_Blocks[B].End; ++I) {
            const Stmt* S = F->St[I];
            NoteAddresses (S->A, B);
            NoteAddresses (S->B, B);
            for (J = 0; S->Op == S_CALL && J < S->Count; ++J) {
                NoteAddresses (S->Arg[J], B);
            }
            if (S->Op == S_STORE) {
                NoteAddress (S->A, S->Size, B);
            } else if (GivesAddress (S)) {
                NoteAddress (S->A, 0, B);
            }
        }
    }
    for (I = 0; I < AddrCount; ++I) {
        for (Without = -1; Without < Addr[I].Bytes; ++Without) {        /* (which byte is the index?) */
            Address P = Addr[I];
            Node* Value;
            int64_t G = 0;
            int V[2], Count, Cost, Bytes;
            if (Without >= 0) {
                P.T[Without] = P.T[--P.N];
                P.Bytes = 0;
            }
            if (P.N == 0) {
                continue;
            }
            Value = Whole8 (&P);
            Count = RegsOf (Value, V, 0);
            if (Count <= 0 || Value->Op == N_VREG) {
                continue;
            }
            for (K = 0; K < Count; ++K) {
                const VReg* R = &F->V[V[K]];
                if (!R->Param && (R->Entry || BIT_GET (N8_Blocks[0].In, V[K]))) {
                    break;
                }
            }
            if (K < Count) {
                continue;
            }
            for (J = 0; J < AddrCount; ++J) {
                if (Adds (&Addr[J]) > 0 && Rest (&Addr[J], &P, &K)) {
                    G += (Adds (&Addr[J]) - (Addr[J].Size == 0 && (K >= 0 || Addr[J].V != P.V))) * (19 * LoopWeight (Addr[J].Block) + 13 * Price);
                }
            }
            K = Adds (&P) + (P.Bytes > 0);              /* (as much as it saves at each use) */
            Cost = K * 19 + 4;
            if (Costs (Value) + 14 > Cost) {
                Cost = Costs (Value) + 14;
            }
            Bytes = K * 13 + 2;
            if (F->V[V[0]].Param || (Count == 2 && F->V[V[1]].Param)) {
                G -= Cost + Bytes * Price;
            }
            for (B = 0; B < N8_BlockCount && G > Gain; ++B) {
                for (J = N8_Blocks[B].First; J < N8_Blocks[B].End; ++J) {
                    const Stmt* S = F->St[J];
                    int64_t By;
                    if (S->R >= 0 && (S->R == V[0] || (Count == 2 && S->R == V[1]))) {
                        int Step = MovesBy (S, Value, S->R, &By);
                        int Number = Count == 1 && S->Op == S_ASSIGN && S->A->Op == N_CONST;
                        G -= LoopWeight (B) * (Number ? 10 : !Step ? Cost : By == 0 ? 0 : By >= -2 && By <= 2 ? 8 : 14);
                        G -= Price * (Number ? 8 : !Step ? Bytes : By == 0 ? 0 : By >= -2 && By <= 2 ? 6 : 11);
                    }
                    if (F->Rec != REC_NO && S->Op == S_CALL && BIT_GET (N8_Blocks[B].Out, V[0]) && BIT_GET (N8_Blocks[B].Out, V[Count - 1]) &&
                        N8_ProgReenters (F, S)) {
                        G -= LoopWeight (B) * 40 + 20 * Price;
                    }
                }
            }
            if (G > Gain) {
                Gain = G;
                Best = P;
            }
        }
    }
    if (Best.N == 0) {
        return 0;
    }
    Pointer = &Best;
    Often[0] = Whole8 (&Best);
    Follow (UsePointer);
    return 1;
}

static void Clean (void)
/* Again and again, until nothing changes */
{
    int I, Change;
    for (I = 0; I < 12; ++I) {
        SimplifyWithRanges ();
        Change = CleanJumps ();
        while (Addresses ()) {
            Change = 1;
        }
        Change |= Forward ();
        Change |= RemoveDead ();
        Change |= Thread ();
        Change |= CleanJumps ();
        if (!Change) {
            break;
        }
    }
}

static const Node* BaseOf (const Node* A, int64_t* Off, const Sym8** S)
/* An address as something and a number: what it is without the number and the object in it */
{
    *Off = 0;
    *S = 0;
    if (A->Op == N_ADD && (A->B->Op == N_CONST || A->B->Op == N_ADDR)) {
        *Off = (short) A->B->V;
        *S = A->B->S;
        return A->A;
    }
    if (A->Op == N_ADDR) {
        *Off = (short) A->V;
        *S = A->S;
        return 0;
    }
    return A;
}

static int Fixed (const Node* N)
/* Is the value the same after a store through a pointer or into an array? */
{
    if (N == 0) {
        return 1;
    }
    if (N->Op == N_LOAD) {
        return !N->Vol && N->A->Op == N_ADDR && N->A->S->Alone;
    }
    return Fixed (N->A) && Fixed (N->B);
}

static void JoinStores (void)
/* Two numbers for bytes side by side are one of 16 bits. Between the two may be stores to other places at the same base, of values that no
** store changes
*/
{
    int I, J;
    for (I = 0; I < F->StCount; ++I) {
        Stmt* S = F->St[I];
        int64_t Off, Off2;
        const Sym8* Sym;
        const Sym8* Sym2;
        const Node* Base;
        if (S->Op != S_STORE || S->Size != 1 || S->Vol || S->A->Op == N_CONST || !Fixed (S->A) || !Fixed (S->B)) {
            continue;
        }
        Base = BaseOf (S->A, &Off, &Sym);
        if (Sym && Sym->Alone) {
            continue;
        }
        for (J = I + 1; J < F->StCount; ++J) {
            Stmt* T = F->St[J];
            const Node* Base2;
            const Node* Low;
            const Node* High;
            Node* New = 0;
            if (T->Op != S_STORE || T->Vol || !Fixed (T->A) || !Fixed (T->B)) {
                break;
            }
            Base2 = BaseOf (T->A, &Off2, &Sym2);
            if (Sym != Sym2 || (Base == 0) != (Base2 == 0) || (Base && !N8_SameTree (Base, Base2))) {
                break;
            }
            if (T->Size == 1 && (Off2 == Off + 1 || Off2 == Off - 1)) {
                Low = Off2 > Off ? S->B : T->B;
                High = Off2 > Off ? T->B : S->B;
                if (High->Op == N_CONST) {
                    if (Low->Op == N_CONST) {
                        New = N8_Const ((Low->V & 0xFF) | (High->V & 0xFF) << 8, 2);
                    } else if ((High->V & 0xFF) == 0 && Low->Op == N_LO && Low->A->Op == N_VREG && Low->A->Size == 2) {
                        int64_t Min, Max;
                        N8_Range (Low->A, &Min, &Max);
                        if (Min >= 0 && Max <= 255) {
                            New = Low->A;
                        }
                    }
                }
            }
            if (New) {
                if (Off2 < Off) {
                    S->A = T->A;
                }
                S->B = New;
                S->Size = 2;
                T->Op = S_NOP;
                T->A = T->B = 0;
                break;
            }
            if (Off2 + T->Size > Off - 1 && Off2 < Off + 2) {           /* (too near to change the order) */
                break;
            }
        }
    }
}

static int Demand (const Node* N, int Low)
/* The variables in the tree of which more than the low byte is read; Low: of the tree's value only the low byte is. 1: one more was found */
{
    int LowA = Low || N->Size == 1, LowB, Found;
    switch (N->Op) {
        case N_VREG:
            Found = !LowA && F->V[N->R].LowOnly;
            if (!LowA) {
                F->V[N->R].LowOnly = 0;
            }
            return Found;
        case N_CONST: case N_ADDR:
            return 0;
        case N_MUL:
            LowB = LowA = LowA && !N->Short;            /* (the short routine needs clean high bytes) */
            break;
        case N_LO: case N_EXT: case N_ADD: case N_SUB: case N_OR: case N_XOR: case N_NEG: case N_COM:
            LowB = LowA;
            break;
        case N_AND:
            LowB = LowA;
            LowA = LowA || (N->B->Op == N_CONST && N->B->V >= 0 && N->B->V <= 0xFF);
            break;
        case N_SHL:
            LowB = 0;
            break;
        default:
            LowA = LowB = 0;
            break;
    }
    Found = Demand (N->A, LowA);
    if (IS_BIN (N->Op)) {
        Found |= Demand (N->B, LowB);
    }
    return Found;
}

static int IsByte (const Node* N)
/* A byte of memory or the low byte of a variable, with a clean high byte */
{
    return N->Op == N_EXT && N->A->Size == 1 && (N->A->Op == N_LOAD || (N->A->Op == N_LO && N->A->A->Op == N_VREG));
}

static int HasLowOnly (const Node* N)
/* Is there a variable in the tree that is known to have any high byte? */
{
    return N && (N->Op == N_VREG ? F->V[N->R].LowOnly == 2 : HasLowOnly (N->A) || HasLowOnly (N->B));
}

static int ByteOperand (const Node* N)
/* Is there an operation with a byte that could be done with 8 bits? */
{
    if (N->Op == N_ADD || N->Op == N_SUB || N->Op == N_AND || N->Op == N_OR || N->Op == N_XOR) {
        return IsByte (N->B) || (N->B->Op != N_CONST && IsByte (N->A)) || ByteOperand (N->A) || ByteOperand (N->B);
    }
    return 0;
}

static void LowVars (void)
/* Find the variables whose high byte no one reads, if that helps. Their range is no longer known then */
{
    int I, J, Found;
    for (I = 0; I < F->VCount; ++I) {
        F->V[I].LowOnly = F->V[I].Size == 2 && !F->V[I].Param && !F->V[I].Static;
    }
    for (I = 0; N8_Byte && I < F->StCount; ++I) {
        if (F->St[I]->Op == S_ASSIGN && N8_HasLoad (F->St[I]->A, 1)) {
            F->V[F->St[I]->R].LowOnly = 0;              /* (all its bytes have to be read) */
        }
    }
    do {
        Found = 0;
        for (I = 0; I < F->StCount; ++I) {
            const Stmt* S = F->St[I];
            if (S->A) {
                Found |= Demand (S->A, S->Op == S_ASSIGN && F->V[S->R].LowOnly);
            }
            if (S->B) {
                Found |= Demand (S->B, S->Op == S_STORE && S->Size == 1);
            }
            for (J = 0; S->Op == S_CALL && J < S->Count; ++J) {
                Found |= Demand (S->Arg[J], 0);
            }
        }
    } while (Found);
    for (I = 0; I < F->StCount; ++I) {
        if (F->St[I]->Op == S_ASSIGN && F->V[F->St[I]->R].LowOnly && ByteOperand (F->St[I]->A)) {
            F->V[F->St[I]->R].LowOnly = 2;
        }
    }
    do {                                                /* what is made of such a variable is one too */
        Found = 0;
        for (I = 0; I < F->StCount; ++I) {
            const Stmt* S = F->St[I];
            if (S->Op == S_ASSIGN && F->V[S->R].LowOnly == 1 && HasLowOnly (S->A)) {
                F->V[S->R].LowOnly = 2;
                Found = 1;
            }
        }
    } while (Found);
    for (I = 0; I < F->VCount; ++I) {
        F->V[I].LowOnly = F->V[I].LowOnly == 2;
        if (F->V[I].LowOnly) {
            Full (2, &F->V[I].Min, &F->V[I].Max);
        }
    }
}

/* -- volatile objects: each access of the C program is one of the CPU, with the size of the object --
**
** The recorder reads such an object in a statement of its own (r = object), and nothing in this file takes the read apart, moves it into
** a tree or deletes it. So whatever is done to trees that use r, simplified, duplicated or dropped, there is one read. Only here, when
** the trees do not change any more, the read goes to its place of use, if the instructions for that use it exactly once. (N8_Select
** counts the accesses once more.)
*/

static int UsedOnce (const Node* N, int R)
/* Do the instructions for the tree read the register, that is in it once, exactly once, and all of it? */
{
    switch (N->Op) {
        case N_VREG:
            return N->R == R && N->V == 0 && N->Size == F->V[R].Size;
        case N_ADD: case N_SUB: case N_AND: case N_OR: case N_XOR: case N_SHL: case N_SHR: case N_ASR:
        case N_EQ: case N_NE: case N_LT: case N_GE: case N_GT: case N_LE: case N_ULT: case N_UGE: case N_UGT: case N_ULE:
            return N->Size <= 2 && N->A->Size <= 2 && UsedOnce (N8_Uses (N->A, R) ? N->A : N->B, R);
        case N_EXT: case N_LO: case N_LOAD: case N_NEG: case N_COM:
            return N->Size <= 2 && N->A->Size <= 2 && UsedOnce (N->A, R);
        default:
            return 0;
    }
}

static int StUsedOnce (const Stmt* S, int R)
{
    int J;
    switch (S->Op) {
        case S_ASSIGN:
            return F->V[S->R].Size <= 2 && UsedOnce (S->A, R);
        case S_STORE:
            return S->Size <= 2 && UsedOnce (N8_Uses (S->A, R) ? S->A : S->B, R);
        case S_BRANCH: case S_SWITCH: case S_RET:
            return (S->Op != S_RET || F->RetSize <= 2) && S->A->Size <= 2 && UsedOnce (S->A, R);
        case S_CALL:
            for (J = 0; J < S->Count && !N8_Uses (S->Arg[J], R); ++J) {
            }
            return J < S->Count && S->Arg[J]->Size <= 2 && UsedOnce (S->Arg[J], R);
        default:
            return 0;
    }
}

static const Range* Always;             /* the ranges for the whole function */

static Node* Bytes8 (Node* N)
{
    Node *A, *B, *M;
    if (N == 0) {
        return 0;
    }
    if (N->Op == N_VREG) {
        const VReg* V = &F->V[N->R];
        if (N->Size == 2 && N->V == 0 && V->Size == 2 && V->Min >= 0 && V->Max <= 255 && (Always[N->R].Min < 0 || Always[N->R].Max > 255)) {
            M = xmalloc (sizeof (Node));
            *M = *N;
            M->Size = 1;
            M = N8_Node (N_EXT, 2, M, 0);
            M->Uns = 1;
            return M;
        }
        return N;
    }
    A = Bytes8 (N->A);
    B = Bytes8 (N->B);
    if (A != N->A || B != N->B) {               /* (trees may share their parts) */
        M = xmalloc (sizeof (Node));
        *M = *N;
        M->A = A;
        M->B = B;
        return M;
    }
    return N;
}

static void ByteReads (void)
/* 8-bit CPUs: where a variable with 16 bits is known to be a byte, only that is read. (No Simp () after this) */
{
    int B, I, J;
    Range* All = 0;
    MakeBlocks ();
    N8_FlowRanges (F);
    KeepRanges (&All);
    Always = All;
    for (B = 0; B < N8_BlockCount; ++B) {
        N8_RangesAt (B);
        for (I = N8_Blocks[B].First; I < N8_Blocks[B].End; ++I) {
            Stmt* S = F->St[I];
            S->A = Bytes8 (S->A);
            S->B = Bytes8 (S->B);
            for (J = 0; S->Op == S_CALL && J < S->Count; ++J) {
                S->Arg[J] = Bytes8 (S->Arg[J]);
            }
            N8_RangesAfter (S);
        }
    }
    KeepRanges (&All);
}

static void VolatileReads (void)
{
    int I, J, K;
    int* Uses = xmalloc ((F->VCount + 1) * sizeof (int));
    int* Defs = xmalloc ((F->VCount + 1) * sizeof (int));
    for (K = 0; K < F->VCount; ++K) {
        Uses[K] = Defs[K] = 0;
    }
    for (I = 0; I < F->StCount; ++I) {
        if (F->St[I]->R >= 0) {
            ++Defs[F->St[I]->R];
        }
    }
    for (I = 0; I < F->StCount; ++I) {
        Stmt* S = F->St[I];
        int R = S->R;
        if (S->Op != S_ASSIGN || S->A->Op != N_LOAD || !S->A->Vol || S->A->Size > 2 || Defs[R] != 1 || F->V[R].Param || F->V[R].Static) {
            continue;
        }
        for (J = 0; J < F->StCount; ++J) {
            Uses[R] += N8_StUses (F->St[J], R);
        }
        if (Uses[R] != 1) {
            continue;
        }
        for (J = I + 1; J < F->StCount; ++J) {
            Stmt* U = F->St[J];
            if (N8_StUses (U, R)) {
                if (!StVolatileLoads (U) && StUsedOnce (U, R)) {
                    StReplace (U, R, S->A);
                    S->Op = S_NOP;
                    S->R = -1;
                    S->A = 0;
                }
                break;
            }
            if (U->Op != S_NOP && (U->Op != S_ASSIGN || StVolatileLoads (U) || N8_Uses (S->A, U->R))) {
                break;                  /* (it stays where it is among the other accesses) */
            }
        }
    }
    xfree (Uses);
    xfree (Defs);
    Compact ();
}

void N8_Optimize (Fn* Func)
{
    int I, J;
    F = Func;
    F->SetJmp = N8_HasSetjmp (F);
    for (I = 0; I < F->VCount; ++I) {
        Full (F->V[I].Size, &F->V[I].Min, &F->V[I].Max);
    }
    SimplifyAll ();
    CleanJumps ();
    Promote ();
    Clean ();
    if (F->SetJmp) {
        VolatileReads ();
        return;
    }
    for (J = 0; J < 50 && IS_FAST (F); ++J) {
        for (I = 0; I < 200 && Rotate (); ++I) {
        }
        SimplifyWithRanges ();
        CleanJumps ();
        if (N8_Unroll (F) == 0) {
            break;
        }
        for (I = 0; I < F->VCount; ++I) {
            Full (F->V[I].Size, &F->V[I].Min, &F->V[I].Max);
        }
        Clean ();
    }
    N8_Lives (F);
    SimplifyWithRanges ();
    if (N8_Byte) {
        Bounds8 ();
        SimplifyWithRanges ();
        for (I = 0; I < 200 && Addresses (); ++I) {
        }
        KeepLoads ();
        SimplifyWithRanges ();
    }
    N8_Liveness (F);
    KeptCount = 0;
    for (I = 0; N8_Byte && I < 20 && KeepAddress (); ++I) {
        N8_Liveness (F);
    }
    for (I = 0; I < 10 && KeptCount < MAX_KEPT && KeepOften (); ++I) {
        N8_Liveness (F);
    }
    for (I = 0; I < 200 && Rotate (); ++I) {
    }
    SimplifyWithRanges ();
    CleanJumps ();
    Forward ();
    RemoveDead ();
    CleanJumps ();
    SimplifyWithRanges ();
    CleanJumps ();
    N8_Loops (F);
    JoinStores ();
    N8_Divisions (F);
    if (N8_Byte) {
        ByteReads ();
    }
    LowVars ();
    VolatileReads ();
}

/*****************************************************************************/
/*                                debug output                               */
/*****************************************************************************/

static void DumpNode (const Node* N, FILE* Out)
{
    static const char* const Names[] = {
        "const", "addr", "v", "load", "ext", "lo", "+", "-", "&", "|", "^", "<<", ">>", ">>s", "ror", "*", "/", "/u", "%", "%u", "neg", "~",
        "==", "!=", "<", ">=", ">", "<=", "<u", ">=u", ">u", "<=u"
    };
    switch (N->Op) {
        case N_CONST:   fprintf (Out, "%" PRId64, N->V); break;
        case N_ADDR:    fprintf (Out, "&%s%d+%" PRId64, N->S->Name, N->S->Off, N->V); break;
        case N_VREG:    fprintf (Out, "v%d", N->R); break;
        default:
            fprintf (Out, "(%s%s%d ", Names[N->Op], N->Op == N_EXT ? (N->Uns ? "u" : "s") : N->Vol ? "!" : "", N->Size);
            DumpNode (N->A, Out);
            if (N->B) {
                fprintf (Out, " ");
                DumpNode (N->B, Out);
            }
            fprintf (Out, ")");
    }
}

void N8_Dump (const Fn* Fu, FILE* Out)
{
    static const char* const Names[] = {
        "nop", "label", "assign", "store", "call", "jump", "branch", "switch", "ret", "copy", "asm"
    };
    int I, J;
    fprintf (Out, "=== %s\n", Fu->Name);
    for (I = 0; I < Fu->StCount; ++I) {
        const Stmt* S = Fu->St[I];
        fprintf (Out, "%4d %s", I, Names[S->Op]);
        if (S->Op == S_STORE)  fprintf (Out, "%d%s", S->Size, S->Vol ? "!" : "");
        if (S->Op == S_BRANCH) fprintf (Out, " %s", S->Sense ? "if" : "ifnot");
        if (S->S)              fprintf (Out, " %s", S->S->Name);
        if (S->R >= 0)         fprintf (Out, " v%d =", S->R);
        if (S->A) { fprintf (Out, " "); DumpNode (S->A, Out); }
        if (S->B) { fprintf (Out, " , "); DumpNode (S->B, Out); }
        for (J = 0; S->Op == S_CALL && J < S->Count; ++J) { fprintf (Out, " , "); DumpNode (S->Arg[J], Out); }
        if (S->Op == S_LABEL || S->Op == S_JUMP || S->Op == S_BRANCH || S->Op == S_SWITCH) fprintf (Out, " L%04X", S->L);
        for (J = 0; S->Op == S_SWITCH && J < S->Count; ++J) fprintf (Out, " %" PRId64 ":L%04X", S->CaseV[J], S->CaseL[J]);
        fprintf (Out, "\n");
    }
}
