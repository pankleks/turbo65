/*****************************************************************************/
/*                                                                           */
/*                                   n816.h                                  */
/*                                                                           */
/*                Code generator for the 65816 in native mode                */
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



/* n816.h - code generator for the 65816 in native mode (--cpu 65816).
**
** The parser calls the g_xxx functions of codegen.c as always; with --cpu 65816 they only record what they were asked for
** (n816rec.c). At the end of the file each function is built from that record: expression trees and basic blocks (n816rec.c),
** simplified (n816opt.c), turned into instructions (n816sel.c), which get their registers, modes and final form (n816lir.c).
** n816prog.c knows the whole program: who calls whom, so which functions need no C stack.
**
** The rules at a function's border: native mode, A, X, Y with 8 bits, D = 0, the stack in page 1. Arguments and results are where
** cc65's 6502 code has them (C stack, A/X/sreg), so all assembly code for cc65 works; only between C functions that the program
** information (--program-info) knows to be safe they are passed in fixed places.
*/

#ifndef N816_H
#define N816_H

#include <stdio.h>
#include <inttypes.h>
#include <stdint.h>

struct SymEntry;
struct FuncDesc;
struct Type;
struct SegContext;
struct StrBuf;
struct Collection;

/* true: the code comes from here: for the 65816, or with --turbo for the 6502 and 65C02 */
extern int N8;
extern int N8_Byte;                     /* .. for an 8-bit CPU: n8sel.c chooses the instructions */
extern int N8_CMOS;                     /* .. that has those of the 65C02 */

/* ---- what codegen.c records ------------------------------------------------------------------------------------------------ */

typedef enum {
    R_LABEL, R_ENTER, R_LEAVE, R_GETIMMED, R_GETSTATIC, R_GETLOCAL, R_GETIND, R_LEASP, R_LEAVARIADIC, R_PUTSTATIC, R_PUTLOCAL,
    R_PUTIND, R_TOSLONG, R_TOSINT, R_REGINT, R_REGLONG, R_REGCHAR, R_ADDLOCAL, R_ADDSTATIC, R_ADDEQSTATIC, R_ADDEQLOCAL,
    R_ADDEQIND, R_SUBEQSTATIC, R_SUBEQLOCAL, R_SUBEQIND, R_ADDADDRLOCAL, R_ADDADDRSTATIC, R_SAVE, R_RESTORE, R_TEST, R_PUSH,
    R_SWAP, R_CALL, R_CALLIND, R_JUMP, R_TRUEJUMP, R_FALSEJUMP, R_DROP, R_ADD, R_SUB, R_RSUB, R_MUL, R_DIV, R_MOD, R_OR, R_XOR,
    R_AND, R_ASR, R_ASL, R_NEG, R_BNEG, R_COM, R_INC, R_DEC, R_EQ, R_NE, R_LT, R_LE, R_GT, R_GE, R_INITAUTO, R_INITSTATIC,
    R_SWITCH, R_ASM, R_LOCAL
} rop_t;

/* a call's type, set by the parser just before g_call and g_callind */
extern unsigned N8_RetFlags;            /* CF_ type of the result */
extern int      N8_RetVoid;
extern unsigned N8_LastFlags;           /* CF_ type of the argument in the registers, 0 = none */

void N8_Rec (rop_t Op, unsigned Flags, uint64_t Val, int64_t Offs, uintptr_t Label);
void N8_RecSwitch (struct Collection* Nodes, unsigned DefaultLabel, unsigned Depth);
void N8_RecAsm (const char* Text);
void N8_OwnStatic (unsigned Label, unsigned Size, int Open);    /* a static variable inside of a function */
int  N8_IsOpen (const struct Type* T);
struct ExprDesc;
void N8_LocalOf (const struct ExprDesc* Expr);          /* the next address on the C stack is that of this expression */
void N8_RecAddr (rop_t Op, int64_t Offs);
void N8_Local (int Offs, unsigned Size);                /* an automatic variable begins */
unsigned N8_Pos (void);                                 /* the number of operations so far */
void N8_Truncate (unsigned Pos);
void N8_Move (unsigned Start, unsigned Count, unsigned Target);
void N8_NewSegments (struct SegContext* S, struct SymEntry* Func);
void N8_CallType (const struct Type* T, int Fastcall);
void N8_BeginFunc (struct SymEntry* Func, struct FuncDesc* D);      /* after its parameters are known */
void N8_DataRef (const char* Name);                     /* a function's address in initialized data */
int  N8_Count (const struct SegContext* S);
void N8_Clear (const struct SegContext* S);

void N8_Finish (void);                                  /* compile all functions */
void N8_Output (const struct SegContext* S);              /* write a function's code */
void N8_OutputRoutines (void);                          /* .. and what several functions share */

/* ---- expression trees ------------------------------------------------------------------------------------------------------ */

typedef enum {
    N_CONST, N_ADDR, N_VREG, N_LOAD, N_EXT, N_LO,
    N_ADD, N_SUB, N_AND, N_OR, N_XOR, N_SHL, N_SHR, N_ASR, N_ROR, N_MUL, N_DIV, N_UDIV, N_MOD, N_UMOD, N_NEG, N_COM,
    N_EQ, N_NE, N_LT, N_GE, N_GT, N_LE, N_ULT, N_UGE, N_UGT, N_ULE
} nop_t;
#define IS_CMP(op)  ((op) >= N_EQ)
#define IS_BIN(op)  ((op) >= N_ADD && (op) != N_NEG && (op) != N_COM)

/* a variable or function: static (Name), or in a function's frame (automatic variables and parameters) */
typedef struct Sym8 Sym8;
struct Sym8 {
    char*           Name;
    struct Fn*      Fn;                 /* data in a function: whose. Every function numbers its labels from 1 */
    Sym8*           Next;               /* in the table; in Fn.Locals */
    int             Size;               /* 0: not known */
    int             Off;                /* frame: the offset cc65 gave it. Parameters are at 0 and above */
    unsigned char   Frame;              /* in the frame */
    unsigned char   Param;
    unsigned char   Uns;                /* a parameter: unsigned char */
    unsigned char   Zp;                 /* in the zero page (#pragma zpsym) */
    unsigned char   Func;               /* a function */
    unsigned char   Own;                /* a static variable that only one function can name. 2: Promote () looks at it */
    unsigned char   Alone;              /* a static number or pointer whose address no one uses: no store through a pointer changes it */
    unsigned char   Taken;              /* its address is used for more than a direct access */
    unsigned char   Open;               /* it may be longer than Size: a struct whose last member is an array [] */
    unsigned char   Static;             /* frame: with #pragma static-locals: never on the C stack */
    unsigned char   Active;             /* n816rec.c: its block has begun and not ended */
    unsigned char   OnStack;            /* frame: on the C stack, else in memory of its own (Loc) */
    int             Loc;                /* frame: its place, -1: not needed */
};

typedef struct Node Node;
struct Node {
    unsigned char   Op, Size;           /* Size of the value: 1, 2, 4 bytes */
    unsigned char   Uns;                /* EXT: with zeros; MUL: an index times the size of an element; LOAD: of a C pointer */
    unsigned char   Vol;                /* LOAD: a volatile object */
    unsigned char   Short;              /* MUL: two numbers below 256; UDIV, UMOD: one below 256 is the divisor, and the quotient is too */
    Node*           A;
    Node*           B;
    int64_t            V;                  /* CONST: value; ADDR: offset */
    Sym8*           S;                  /* ADDR */
    int             R;                  /* VREG */
};

/* a statement */
typedef enum {
    S_NOP, S_LABEL, S_ASSIGN, S_STORE, S_CALL, S_JUMP, S_BRANCH, S_SWITCH, S_RET, S_COPY, S_ASM
} sop_t;

typedef struct Stmt Stmt;
struct Stmt {
    unsigned char   Op;
    unsigned char   Size;               /* STORE; CALL: size of the result, 0 = none */
    unsigned char   Vol;
    unsigned char   Last;               /* CALL: the last argument is in the registers */
    unsigned char   Variadic;
    unsigned char   Sense;              /* BRANCH: jump if A is true (1) or false (0) */
    Node*           A;                  /* ASSIGN, RET: value; STORE, COPY: address; BRANCH: condition; CALL: pointer; SWITCH */
    Node*           B;                  /* STORE: value; COPY: source address */
    int             R;                  /* ASSIGN, CALL: register, -1 = none */
    int             L;                  /* LABEL, JUMP, BRANCH, SWITCH (default) */
    int64_t            N;                  /* COPY: bytes */
    Sym8*           S;                  /* CALL: the function */
    Node**          Arg;
    int             Count;              /* CALL: arguments, SWITCH: cases */
    int64_t*           CaseV;
    int*            CaseL;
    char*           Text;
};

/* a virtual register */
typedef struct {
    unsigned char   Size;               /* 2 or 4 */
    unsigned char   Phi;                /* assigned at the ends of several blocks */
    unsigned char   Narrow, Uns;        /* stands for a char: always holds a value of its range */
    unsigned char   OnStack;            /* its place is on the C stack, else in memory */
    unsigned char   Cross;              /* lives across: CROSS_xxx */
    unsigned char   Entry;              /* its value at the entry is used */
    unsigned char   LowOnly;            /* no one reads its high byte, it may hold anything */
    unsigned char   Ptr;                /* a pointer of the C program: it points into an object or just behind it */
    unsigned char   Static;             /* a static variable in the source: never on the C stack */
    int64_t            Min, Max;           /* its values are in this range */
    int64_t            Least, Most;        /* .. never outside this one, if Least < Most */
    int64_t            TMin, TMax;
    int64_t            Weight;
    int             Loc;                /* place: LOC_xxx + offset; OnStack: offset in the stack frame; -1: none */
    int             Reg;                /* 1 + REG_xxx: it shall live there, 0: in memory */
    int             Twin;               /* 1 + the register on the C stack that keeps the value while a call may come back to the function */
    int             Stay;               /* .. and it lives there too, all the time */
    int             IsTwin;             /* this is such a register: on the C stack, or in memory for calls that do not come back */
#define TWIN_STACK      1
#define TWIN_MEMORY     2
    int64_t            Guest;              /* the weight of those that live in its place */
    int             Param;              /* 1 + its offset among the parameters, 0: no parameter */
    Sym8*           Home;               /* the parameter */
    /* 8-bit CPUs */
    unsigned char   Bytes;              /* its place has so many, the others are 0, or the sign (Signed) */
    unsigned char   Signed;
    unsigned char   Temp;               /* a temporary value of a statement */
} VReg;
#define N8_ROOM(V)      (N8_Byte ? (V)->Bytes : (V)->Size)
#define CROSS_CALL      1               /* a call or a routine that uses all of the scratch bytes */
#define CROSS_REENTER   2               /* a call that may come back to this function */

/* places of variables */
#define LOC_SCRATCH     0x00000         /* the runtime's zero page (sreg to tmp4), lost at every call */
#define LOC_ZP          0x10000         /* zframe */
#define LOC_ABS         0x20000         /* aframe */
#define LOC_OWN         0x30000         /* static memory of the function */
#define LOC_REG         0x40000         /* a register as long as it lives: + REG_A, REG_X, REG_Y */
#define REG_A           0
#define REG_X           1
#define REG_Y           2
#define LOC_KIND(L)     ((L) & 0x70000)
#define LOC_OFFS(L)     ((L) & 0xFFFF)
#define SCRATCH_VARS    10              /* sreg, regsave, ptr1, ptr2: variables */
#define SCRATCH_SIZE    18              /* ptr3, ptr4, tmp1 to tmp4: temporary values, operands of routines */

/* a recorded operation */
typedef struct {
    unsigned char   Op;
    unsigned char   RetVoid;
    unsigned        Flags, RetFlags, LastFlags;
    uint64_t   Val;
    int64_t            Offs;
    uintptr_t       Label;
    int             SP;
    void*           P;
    int             Count;
} ROp;

/* instructions */
typedef enum {
    I_LABEL, I_ZX, I_ASM, I_ADDR,
    I_LDA, I_STA, I_LDX, I_STX, I_LDY, I_STY, I_STZ, I_ADC, I_SBC, I_AND, I_ORA, I_EOR, I_CMP, I_CPX, I_CPY, I_INC, I_DEC, I_ASL,
    I_LSR, I_ROL, I_ROR, I_TSB, I_TRB, I_BIT, I_INX, I_INY, I_DEX, I_DEY, I_TAX, I_TAY, I_TXA, I_TYA, I_TXY, I_TYX, I_TDC, I_XBA,
    I_CLC, I_SEC, I_MVN, I_JSR, I_JMP, I_JMPX, I_RTS, I_BRA, I_BEQ, I_BNE, I_BCC, I_BCS, I_BMI, I_BPL, I_BVC, I_BVS, I_REP, I_SEP,
    I_PHA, I_PLA                        /* (8-bit CPUs) */
} iop_t;
typedef enum { AM_NONE, AM_ACC, AM_IMM, AM_MEM, AM_X, AM_Y, AM_IND, AM_INDY } iam_t;
typedef struct {
    unsigned char   Op, Mode;
    unsigned char   M, X;               /* bits of A, of X and Y: 0 = any, 1 = 8, 2 = 16. I_JSR: what the routine expects */
    unsigned char   MOut, XOut;         /* I_JSR: how it returns */
    unsigned char   Zp;                 /* the operand is in the zero page */
    unsigned char   Vol;
    unsigned char   C0;                 /* leaves the carry clear for sure */
    unsigned char   Chain;              /* one of several comparisons of a byte in A, in any size (M is 0) */
    unsigned char   Far;                /* a branch that needs a JMP */
    unsigned char   LowOnly;            /* no one needs the high byte of the result in A */
    unsigned char   HighAny;            /* M is 0, and the high byte of A is not known to be 0 behind it: no one relies on it */
    unsigned char   WideArg;            /* I_JSR of a C function: its last argument has 16 bits (all of A), whatever M is */
    unsigned char   Args;               /* I_JSR of a C function, 8-bit CPUs: bytes of the last argument, + 8: variadic */
    const char*     Sym;                /* operand Sym + V, or the number V */
    int64_t            V;
    int             L;                  /* I_LABEL, branches */
} Ins;

#define REC_NO          0               /* never runs twice at a time */
#define REC_CALLS       1               /* some calls may come back to it: what lives across them is on the C stack */
#define REC_ANYTIME     2               /* it may be interrupted by itself, or nothing is known: only scratch and the C stack */

typedef struct Fn Fn;
struct Fn {
    Fn*             Next;
    struct SymEntry* Func;
    struct SegContext* Seg;
    const char*     Name;               /* without the underscore */
    ROp*            Ops;
    int             OpCount, OpMax;
    int             ParamSize;          /* bytes of all parameters, as cc65 pushes them */
    int             LastSize;           /* bytes of the parameter in the registers */
    int             RetSize, RetUns;
    int             RetLab;
    int             Variadic, HasAsm, IsMain, IsStatic;
    int             SetJmp;             /* it calls setjmp: see N8_HasSetjmp */
    Sym8*           Locals;             /* automatic variables, the newest first */
    Stmt**          St;
    int             StCount, StMax;
    VReg*           V;
    int             VCount, VMax;
    int             VArgBase;           /* variadic: register with the address of the parameters */
    int             LabelMax;
    /* from the program information */
    int             Fast;               /* all its callers are known: the last argument and the result in A (and X) with 16 bits */
    int             Slots;              /* .. and the other arguments in fixed places, not on the C stack */
    int             EM, EX, RM, RX;     /* fast: sizes of A and of X, Y at the entry and at the return (1 = 8 bits, 2 = 16, 0 = free) */
    int             Rec;                /* REC_xxx */
    int             ZBase, ZSize;       /* its bytes in zframe */
    int             ABase;              /* and in aframe */
    int             ASize, AFirst;      /* the bytes there, of these parameters */
    int             PLoc, PSize;        /* fast: where its parameters are (LOC_xxx), and their bytes */
    int         ArgSize;                /* with recursion: bytes of the arguments of the functions that call each other */
    /* results */
    int             ZNeed, ANeed;
    int             StackFrame;         /* bytes of its variables on the C stack */
    int             OwnLabel, OwnSize;  /* static memory of the function */
    int             EntryM, EntryX;     /* EM, EX as they are */
    Ins*            I;
    int             ICount, IMax;
};

extern Fn* N8_Fns;

/* --codesize, #pragma codesize: less than 100: as small as possible; from 250 on: fast, the code may grow */
#define IS_SMALL(F)     ((F)->Seg->Code->CodeSizeFactor < 100)
#define IS_FAST(F)      ((F)->Seg->Code->CodeSizeFactor >= 250)

/* n816rec.c */
Sym8* N8_Sym (const char* Name);
void  N8_EachSym (void (*Do) (Sym8* S));
Sym8* N8_DataSym (struct Fn* F, unsigned Label);        /* a label in a function's data */
Node* N8_Node (nop_t Op, int Size, Node* A, Node* B);
Node* N8_Const (int64_t V, int Size);
Node* N8_Addr (Sym8* S, int64_t V);
Node* N8_Reg (Fn* F, int R);
Node* N8_Ext (Node* A, int Size, int Uns);
Node* N8_Lo (Node* A, int Size);
int   N8_NewReg (Fn* F, int Size);
int   N8_NewLabel (void);
Stmt* N8_NewStmt (sop_t Op);
void  N8_AddStmt (Fn* F, Stmt* S);
void  N8_InsertStmt (Fn* F, int At, Stmt* S);
void  N8_Build (Fn* F);

/* n816inl.c */
void  N8_Inline (void);

/* n816opt.c */
void  N8_Optimize (Fn* F);
Node* N8_Simplify (Node* N);
void  N8_Range (const Node* N, int64_t* Min, int64_t* Max);   /* of the value, seen as a signed number */
int   N8_SameTree (const Node* A, const Node* B);
int   N8_HasLoad (const Node* N, int VolatileOnly);
int   N8_HasSetjmp (const Fn* F);
int  N8_StIsSetjmp (const struct Stmt* S);
int   N8_IsSetjmp (const char* Name);
int   N8_WaysIn (const Fn* F, int From, int To);
int   N8_IsCPointer (const Fn* F, const Node* N);
int64_t  N8_StepOf (const Node* N);
#define PULLED_MAX      4096            /* a number from an index that is taken to the address */
int   N8_CountIn (const Node* N, const Node* What);     /* how often is it there? */
Node* N8_Instead (Node* N, const Node* What, Node* By); /* the tree with another value in the places of that one */
void  N8_StInstead (Stmt* S, const Node* What, Node* By);
int   N8_StVolatile (const Stmt* S);
int   N8_Uses (const Node* N, int R);
int   N8_StUses (const Stmt* S, int R);
void  N8_StNoteUses (const Stmt* S, unsigned* Use, const unsigned* Def);
int   N8_Reads (const Node* N, const Node* Addr, int Size);
int   N8_Changes (const Stmt* S, const Node* N);
Node* N8_Replace (Node* N, int R, Node* By);
nop_t N8_Inverse (nop_t Op);
int   N8_Power2 (uint64_t V);
void  N8_Dump (const Fn* F, FILE* Out);

/* basic blocks of the statements */
typedef struct {
    int             First, End;         /* statements First to End - 1 */
    int*            Succ;
    int             SuccCount;
    unsigned*       In;                 /* live registers */
    unsigned*       Out;
    unsigned*       Use;
    unsigned*       Def;
    int             Depth;              /* of loops */
} Block;
extern Block* N8_Blocks;
extern int    N8_BlockCount;
extern int*   N8_LabelAt;               /* the statement of each label, after .. */
void  N8_FindLabels (const Fn* F);
void  N8_Liveness (Fn* F);
int   N8_RegVars (Fn* F, int** Live, int** Out);        /* which variables living in A, X, Y are alive before and behind each statement? 0: there is none */
void  N8_FlowRanges (Fn* F);                            /* ranges of the registers at all places */
void  N8_AllRanges (Fn* F);                             /* .. once more, for what is there now: those of all assignments together */
void  N8_RangesAt (int B);                              /* F->V[].Min, Max are those at the beginning of the block */
void  N8_RangesAfter (const Stmt* S);                   /* .. behind the statement */
#define BIT_GET(b, n)   ((b)[(n) / 32] >> ((n) % 32) & 1u)
#define BIT_SET(b, n)   ((b)[(n) / 32] |= 1u << ((n) % 32))
#define BIT_CLR(b, n)   ((b)[(n) / 32] &= ~(1u << ((n) % 32)))

/* n816unr.c */
int   N8_Unroll (Fn* F);

/* n816div.c */
void  N8_Divisions (Fn* F);
int   N8_Paired (const Fn* F, int I);

/* n816loop.c */
void  N8_Lives (Fn* F);
void  N8_Loops (Fn* F);

/* n816loc.c */
void  N8_Lower (Fn* F, int MaxTemps);                  /* MaxTemps: 3, or less if N8_Select did not get through */
void  N8_Places (Fn* F);
int   N8_Candidate (const Fn* F, int R, int Reg);       /* may the variable live in the register, with those that do already? */
int   N8_DivShift (const Node* N);
int   N8_ModBits (const Fn* F, const Node* N);
int   N8_IsRoutine (const Fn* F, const Node* N);
int   N8_MulDigits (uint64_t C, int Size, signed char* D);
int   N8_MulSize (uint64_t C);

/* n816sel.c */
int   N8_Select (Fn* F, int ByteIndex);                 /* 0: too few places for temporary values */

/* n8sel.c */
int   N8_Select8 (Fn* F);                               /* the same for the 8-bit CPUs */

/* n816lir.c */
int   N8_Finalize (Fn* F, int Quick);                   /* returns its size. Quick: only to compare several ways */
int64_t  N8_Cost (const Fn* F, int Size);                  /* of size and speed */
void  N8_Print (const Fn* F, FILE* Out);
void  N8_Votes (const Fn* F, FILE* Out);                /* which sizes of the registers would be good at the calls? */

int   N8_Length (const Ins* P);                         /* bytes, in the finished code */
int   N8_SameIns (const Ins* A, const Ins* B);
void  N8_Reach (Fn* F);                                 /* branches that need a JMP, once more */

/* n816out.c */
void  N8_Outline (void);

/* n816prog.c */
extern const char** N8_ProgFiles;                       /* --program-info */
extern int         N8_ProgIn;                           /* .. how many */
extern const char* N8_ProgOut;                          /* --program-info-out */
extern const char* N8_FileName;
void N8_SetFile (const char* Name);
extern int         N8_ZPSize;                           /* --zp-frame */
extern int         N8_DumpTrees;
void  N8_ProgFn (Fn* F);                                /* set Fast ... ABase */
typedef struct { const char* Sym; int Slots, PLoc, EM, EX, RM, RX; } Callee;
int   N8_ProgCall (const char* Name, Callee* C);        /* is it a fast function, how is it called? */
int   N8_ProgArgUns (const char* Name, int Arg);       /* fast: is this char argument unsigned? */
int   N8_ProgReenters (const Fn* F, const Stmt* S);     /* may the call come back to the function? */
int   N8_ParamSlot (const Fn* F, int Off);              /* fast: from cc65's offset of a parameter to its place */
void  N8_ProgFrames (void);                             /* the declaration of zframe and aframe */

#endif
