/*****************************************************************************/
/*                                                                           */
/*                                 coptcmp.c                                 */
/*                                                                           */
/*                             Optimize compares                             */
/*                                                                           */
/*                                                                           */
/*                                                                           */
/* (C) 2001-2012, Ullrich von Bassewitz                                      */
/*                Roemerstrasse 52                                           */
/*                D-70794 Filderstadt                                        */
/* EMail:         uz@cc65.org                                                */
/*                                                                           */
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



#include <string.h>

/* cc65 */
#include "codeent.h"
#include "codeinfo.h"
#include "error.h"
#include "coptcmp.h"



/*****************************************************************************/
/*                             Helper functions                              */
/*****************************************************************************/



static int IsImmCmp16 (CodeEntry** L)
/* Check if the instructions at L are an immediate compare of a/x:
**
**
*/
{
    return (L[0]->OPC == OP65_CPX                              &&
            L[0]->AM == AM65_IMM                               &&
            CE_HasNumArg (L[0])                                &&
            !CE_HasLabel (L[0])                                &&
            (L[1]->OPC == OP65_JNE || L[1]->OPC == OP65_BNE)   &&
            L[1]->JumpTo != 0                                  &&
            !CE_HasLabel (L[1])                                &&
            L[2]->OPC == OP65_CMP                              &&
            L[2]->AM == AM65_IMM                               &&
            CE_HasNumArg (L[2])                                &&
            (L[3]->Info & OF_CBRA) != 0                        &&
            L[3]->JumpTo != 0                                  &&
            (L[1]->JumpTo->Owner == L[3] || L[1]->JumpTo == L[3]->JumpTo));
}



static int IsZeroCmp16 (CodeEntry** L)
/* Check if the instructions at L (IsImmCmp16 is true for them) tell a zero from
** all other values: with "bne L2, cmp, beq L2" both ways have such values.
*/
{
    return (L[3]->Info & OF_FBRA) != 0 && L[0]->Num == 0 && L[2]->Num == 0 &&
           (L[1]->JumpTo->Owner == L[3] || L[3]->OPC == OP65_BNE || L[3]->OPC == OP65_JNE);
}



static int GetCmpRegVal (const CodeEntry* E)
/* Return the register value for an immediate compare */
{
    switch (E->OPC) {
        case OP65_CMP: return E->RI->In.RegA;
        case OP65_CPX: return E->RI->In.RegX;
        case OP65_CPY: return E->RI->In.RegY;
        default:       Internal ("Invalid opcode in GetCmpRegVal");
                       return 0;  /* Not reached */
    }
}



/*****************************************************************************/
/*                        Optimizations for compares                         */
/*****************************************************************************/



unsigned OptCmp1 (CodeSeg* S)
/* Search for the sequence
**
**      ldx     xx
**      stx     tmp1
**      ora     tmp1
**
** and replace it by
**
**      ora     xx
*/
{
    unsigned Changes = 0;

    /* Walk over the entries */
    unsigned I = 0;
    while (I < CS_GetEntryCount (S)) {

        CodeEntry* L[3];

        /* Get next entry */
        L[0] = CS_GetEntry (S, I);

        /* Check for the sequence */
        if (L[0]->OPC == OP65_LDX               &&
            !CS_RangeHasLabel (S, I+1, 2)       &&
            CS_GetEntries (S, L+1, I+1, 2)      &&
            L[1]->OPC == OP65_STX               &&
            strcmp (L[1]->Arg, "tmp1") == 0     &&
            L[2]->OPC == OP65_ORA               &&
            strcmp (L[2]->Arg, "tmp1") == 0     &&
            !RegXUsed (S, I+3)) {

            CodeEntry* X;

            /* Insert the ora instead */
            X = NewCodeEntry (OP65_ORA, L[0]->AM, L[0]->Arg, 0, L[0]->LI);
            CS_InsertEntry (S, X, I+3);

            /* Remove all other instructions */
            CS_DelEntries (S, I, 3);

            /* Remember, we had changes */
            ++Changes;

        }

        /* Next entry */
        ++I;

    }

    /* Return the number of changes made */
    return Changes;
}



unsigned OptCmp2 (CodeSeg* S)
/* Search for the sequence
**
**      stx     xx
**      stx     tmp1
**      ora     tmp1
**
** and replace it by
**
**      stx     xx
**      ora     xx
*/
{
    unsigned Changes = 0;

    /* Walk over the entries */
    unsigned I = 0;
    while (I < CS_GetEntryCount (S)) {

        CodeEntry* L[2];

        /* Get next entry */
        CodeEntry* E = CS_GetEntry (S, I);

        /* Check for the sequence */
        if (E->OPC == OP65_STX                  &&
            !CS_RangeHasLabel (S, I+1, 2)       &&
            CS_GetEntries (S, L, I+1, 2)        &&
            L[0]->OPC == OP65_STX               &&
            strcmp (L[0]->Arg, "tmp1") == 0     &&
            L[1]->OPC == OP65_ORA               &&
            strcmp (L[1]->Arg, "tmp1") == 0) {

            /* Remove the remaining instructions */
            CS_DelEntries (S, I+1, 2);

            /* Insert the ora instead */
            CS_InsertEntry (S, NewCodeEntry (OP65_ORA, E->AM, E->Arg, 0, E->LI), I+1);

            /* Remember, we had changes */
            ++Changes;

        }

        /* Next entry */
        ++I;

    }

    /* Return the number of changes made */
    return Changes;
}



unsigned OptCmp3 (CodeSeg* S)
/* Search for
**
**      lda/and/ora/eor ...
**      cmp #$00
**      jeq/jne
** or
**      lda/and/ora/eor ...
**      cmp #$00
**      jsr boolxx
**
** and remove the cmp.
*/
{
    unsigned Changes = 0;

    /* Walk over the entries */
    unsigned I = 0;
    while (I < CS_GetEntryCount (S)) {

        CodeEntry* L[3];

        /* Get next entry */
        L[0] = CS_GetEntry (S, I);

        /* Check for the sequence */
        if ((L[0]->OPC == OP65_ADC ||
             L[0]->OPC == OP65_AND ||
             L[0]->OPC == OP65_ASL ||
             L[0]->OPC == OP65_DEA ||
             L[0]->OPC == OP65_EOR ||
             L[0]->OPC == OP65_INA ||
             L[0]->OPC == OP65_LDA ||
             L[0]->OPC == OP65_LSR ||
             L[0]->OPC == OP65_ORA ||
             L[0]->OPC == OP65_PLA ||
             L[0]->OPC == OP65_SBC ||
             L[0]->OPC == OP65_TXA ||
             L[0]->OPC == OP65_TYA)         &&
            !CS_RangeHasLabel (S, I+1, 2)   &&
            CS_GetEntries (S, L+1, I+1, 2)  &&
            L[1]->OPC == OP65_CMP           &&
            CE_IsKnownImm (L[1], 0)) {

            int Delete = 0;

            /* Check for the call to boolxx. We only remove the compare if
            ** the carry flag is not evaluated later, because the load will
            ** not set the carry flag.
            */
            if (L[2]->OPC == OP65_JSR) {
                switch (FindBoolCmpCond (L[2]->Arg)) {

                    case CMP_EQ:
                    case CMP_NE:
                    case CMP_GT:
                    case CMP_GE:
                    case CMP_LT:
                    case CMP_LE:
                        /* Remove the compare */
                        Delete = 1;
                        break;

                    default:
                        /* Leave it alone */
                        break;
                }

            } else if ((L[2]->Info & OF_FBRA) != 0) {
                /* The following insn branches on the condition of the load,
                ** so the compare instruction might be removed. For safety,
                ** do some more checks if the carry isn't used later, since
                ** the compare does set the carry, but the load does not.
                */
                if ((GetRegInfo (S, I+2, PSTATE_C) & PSTATE_C) == 0) {

                    /* The following insn branches on the condition of a load,
                    ** and there's no use of the carry flag on both ways, so
                    ** the compare instruction can be removed.
                    */
                    Delete = 1;
                }
            }

            /* Delete the compare if we can */
            if (Delete) {
                CS_DelEntry (S, I+1);
                ++Changes;
            }
        }

        /* Next entry */
        ++I;

    }

    /* Return the number of changes made */
    return Changes;
}



unsigned OptCmp4 (CodeSeg* S)
/* Search for
**
**      lda     x
**      ldx     y
**      cpx     #a
**      bne     L1
**      cmp     #b
** L1:  jne/jeq L2
**
** If a is zero, we may remove the compare. If a and b are both zero, we may
** replace it by the sequence
**
**      lda     x
**      ora     x+1
**      jne/jeq ...
**
** L1 may be either the label at the branch instruction, or the target label
** of this instruction.
*/
{
    unsigned Changes = 0;

    /* Walk over the entries */
    unsigned I = 0;
    while (I < CS_GetEntryCount (S)) {

        CodeEntry* L[5];

        /* Get next entry */
        CodeEntry* E = CS_GetEntry (S, I);

        /* Check for the sequence */
        if (E->OPC == OP65_LDA               &&
            CS_GetEntries (S, L, I+1, 5)     &&
            L[0]->OPC == OP65_LDX            &&
            !CE_HasLabel (L[0])              &&
            IsImmCmp16 (L+1)                 &&
            !RegAXUsed (S, I+6)) {

            if (IsZeroCmp16 (L+1)) {
                /* The value is zero, we may use the simple code version. */
                CE_ReplaceOPC (L[0], OP65_ORA);
                CS_DelEntries (S, I+2, 3);
            } else {
                /* Move the lda instruction after the first branch. This will
                ** improve speed, since the load is delayed after the first
                ** test.
                */
                CS_MoveEntry (S, I, I+4);

                /* We will replace the ldx/cpx by lda/cmp */
                CE_ReplaceOPC (L[0], OP65_LDA);
                CE_ReplaceOPC (L[1], OP65_CMP);

                /* Beware: If the first LDA instruction had a label, we have
                ** to move this label to the top of the sequence again.
                */
                if (CE_HasLabel (E)) {
                    CS_MoveLabels (S, E, L[0]);
                }

            }

            ++Changes;
        }

        /* Next entry */
        ++I;

    }

    /* Return the number of changes made */
    return Changes;
}



unsigned OptCmp5 (CodeSeg* S)
/* Optimize compares of local variables:
**
**      ldy     #o
**      jsr     ldaxysp
**      cpx     #a
**      bne     L1
**      cmp     #b
**      jne/jeq L2
*/
{
    unsigned Changes = 0;

    /* Walk over the entries */
    unsigned I = 0;
    while (I < CS_GetEntryCount (S)) {

        CodeEntry* L[6];

        /* Get the next entry */
        L[0] = CS_GetEntry (S, I);

        /* Check for the sequence */
        if (L[0]->OPC == OP65_LDY           &&
            CE_IsConstImm (L[0])            &&
            CS_GetEntries (S, L+1, I+1, 5)  &&
            !CE_HasLabel (L[1])             &&
            CE_IsCallTo (L[1], "ldaxysp")   &&
            IsImmCmp16 (L+2)) {

            if (IsZeroCmp16 (L+2) && !RegAXUsed (S, I+5)) {

                CodeEntry* X;
                char Buf[20];

                /* The value is zero, we may use the simple code version:
                **      ldy     #o-1
                **      lda     (c_sp),y
                **      ldy     #o
                **      ora     (c_sp),y
                **      jne/jeq ...
                */
                sprintf (Buf, "$%02X", (int)(L[0]->Num-1));
                X = NewCodeEntry (OP65_LDY, AM65_IMM, Buf, 0, L[0]->LI);
                CS_InsertEntry (S, X, I+1);

                X = NewCodeEntry (OP65_LDA, AM65_ZP_INDY, "c_sp", 0, L[1]->LI);
                CS_InsertEntry (S, X, I+2);

                X = NewCodeEntry (OP65_LDY, AM65_IMM, L[0]->Arg, 0, L[0]->LI);
                CS_InsertEntry (S, X, I+3);

                X = NewCodeEntry (OP65_ORA, AM65_ZP_INDY, "c_sp", 0, L[1]->LI);
                CS_InsertEntry (S, X, I+4);

                CS_DelEntries (S, I+5, 3);   /* cpx/bne/cmp */
                CS_DelEntry (S, I);          /* ldy */

            } else if (RegXUsed (S, I+5) ||
                       (L[3]->JumpTo->Owner != L[5] &&
                        RegAXUsed (S, CS_GetEntryIndex (S, L[3]->JumpTo->Owner)))) {

                /* The value is still needed in A and X */
                ++I;
                continue;

            } else {

                CodeEntry* X;
                char Buf[20];

                /* Change the code to just use the A register. Move the load
                ** of the low byte after the first branch if possible:
                **
                **      ldy     #o
                **      lda     (c_sp),y
                **      cmp     #a
                **      bne     L1
                **      ldy     #o-1
                **      lda     (c_sp),y
                **      cmp     #b
                **      jne/jeq ...
                */
                X = NewCodeEntry (OP65_LDY, AM65_IMM, L[0]->Arg, 0, L[0]->LI);
                CS_InsertEntry (S, X, I+3);

                X = NewCodeEntry (OP65_LDA, AM65_ZP_INDY, "c_sp", 0, L[1]->LI);
                CS_InsertEntry (S, X, I+4);

                X = NewCodeEntry (OP65_CMP, L[2]->AM, L[2]->Arg, 0, L[2]->LI);
                CS_InsertEntry (S, X, I+5);

                sprintf (Buf, "$%02X", (int)(L[0]->Num-1));
                X = NewCodeEntry (OP65_LDY, AM65_IMM, Buf, 0, L[0]->LI);
                CS_InsertEntry (S, X, I+7);

                X = NewCodeEntry (OP65_LDA, AM65_ZP_INDY, "c_sp", 0, L[1]->LI);
                CS_InsertEntry (S, X, I+8);

                CS_DelEntries (S, I, 3);          /* ldy/jsr/cpx */

            }

            ++Changes;
        }

        /* Next entry */
        ++I;

    }

    /* Return the number of changes made */
    return Changes;
}



unsigned OptCmp6 (CodeSeg* S)
/* Remove compare instructions before an RTS or an subroutine call that doesn't
** use the flags.
*/
{
    unsigned Changes = 0;
    unsigned I;

    /* Walk over the entries */
    I = 0;
    while (I < CS_GetEntryCount (S)) {

        CodeEntry* N;

        /* Get next entry */
        CodeEntry* E = CS_GetEntry (S, I);

        /* Check for a compare followed by something else.
        ** Note: The test could be improved by checking the flag usage of the
        ** function explicitly against the flags set by the compare instruction.
        ** For current code generation this makes no difference, however.
        */
        if ((E->Info & OF_CMP) != 0                     &&
            (N = CS_GetNextEntry (S, I)) != 0           &&
            (N->OPC == OP65_RTS                 ||  /* Either RTS, or ... */
             (N->OPC == OP65_JSR            &&      /* ... or JSR ... */
              N->JumpTo == 0                &&      /* ... to external ... */
              (N->Use & PSTATE_ALL) == 0    &&      /* ... with no flags used ... */
              (N->Chg & PSTATE_ALL) == PSTATE_ALL))) {  /* ... but all destroyed */

            /* Found, remove the compare */
            CS_DelEntry (S, I);
            ++Changes;
        }

        /* Next entry */
        ++I;
    }

    /* Return the number of changes made */
    return Changes;
}



unsigned OptCmp7 (CodeSeg* S)
/* Search for a sequence ldx/txa/branch and remove the txa if A is not
** used later.
*/
{
    unsigned Changes = 0;

    /* Walk over the entries */
    unsigned I = 0;
    while (I < CS_GetEntryCount (S)) {

        CodeEntry* L[2];

        /* Get next entry */
        CodeEntry* E = CS_GetEntry (S, I);

        /* Check for the sequence */
        if ((E->OPC == OP65_LDX)                        &&
            CS_GetEntries (S, L, I+1, 2)                &&
            L[0]->OPC == OP65_TXA                       &&
            !CE_HasLabel (L[0])                         &&
            (L[1]->Info & OF_FBRA) != 0                 &&
            !CE_HasLabel (L[1])                         &&
            !RegAUsed (S, I+2)) {               /* On both ways */

            /* Remove the txa */
            CS_DelEntry (S, I+1);

            /* Remember, we had changes */
            ++Changes;

        }

        /* Next entry */
        ++I;

    }

    /* Return the number of changes made */
    return Changes;
}



static int UsesCompare (CodeSeg* S, CodeEntry* E)
/* Return true if the insn relies on the flags of a comparison before it: a
** boolean transformer, or an operation with the carry (OptJumpTarget2 lets a
** branch skip a clc or sec), or anything later that needs the carry.
*/
{
    return E->OPC == OP65_ADC || E->OPC == OP65_SBC ||
           E->OPC == OP65_ROL || E->OPC == OP65_ROR ||
           (E->OPC == OP65_JSR && FindBoolCmpCond (E->Arg) != CMP_INV) ||
           (GetRegInfo (S, CS_GetEntryIndex (S, E), PSTATE_C) & PSTATE_C) != 0;
}



unsigned OptCmp8 (CodeSeg* S)
/* Check for register compares where the contents of the register and therefore
** the result of the compare is known.
*/
{
    unsigned Changes = 0;
    unsigned I;

    /* Walk over the entries */
    I = 0;
    while (I < CS_GetEntryCount (S)) {

        int RegVal;

        /* Get next entry */
        CodeEntry* E = CS_GetEntry (S, I);

        /* Check for a compare against an immediate value */
        if ((E->Info & OF_CMP) != 0           &&
            (RegVal = GetCmpRegVal (E)) >= 0  &&
            CE_IsConstImm (E)) {

            /* We are able to evaluate the compare at compile time. Check if
            ** one or more branches are ahead.
            */
            unsigned ProtectCompare = 0;
            unsigned JumpsChanged = 0;
            CodeEntry* N;
            while ((N = CS_GetNextEntry (S, I)) != 0 &&   /* Followed by something.. */
                   (N->Info & OF_CBRA) != 0          &&   /* ..that is a cond branch.. */
                   !CE_HasLabel (N)) {                    /* ..and has no label */

                /* Evaluate the branch condition */
                int Cond;
                switch (GetBranchCond (N->OPC)) {
                    case BC_CC:
                        Cond = ((unsigned char)RegVal) < ((unsigned char)E->Num);
                        break;

                    case BC_CS:
                        Cond = ((unsigned char)RegVal) >= ((unsigned char)E->Num);
                        break;

                    case BC_EQ:
                        Cond = ((unsigned char)RegVal) == ((unsigned char)E->Num);
                        break;

                    case BC_MI:
                        /* N is bit 7 of the difference */
                        Cond = ((RegVal - E->Num) & 0x80) != 0;
                        break;

                    case BC_NE:
                        Cond = ((unsigned char)RegVal) != ((unsigned char)E->Num);
                        break;

                    case BC_PL:
                        Cond = ((RegVal - E->Num) & 0x80) == 0;
                        break;

                    case BC_VC:
                    case BC_VS:
                        /* Not set by the compare operation, bail out (Note:
                        ** Just skipping anything here is rather stupid, but
                        ** the sequence is never generated by the compiler,
                        ** so it's quite safe to skip).
                        */
                        goto NextEntry;

                    default:
                        Internal ("Unknown branch condition");

                }

                /* If the condition is false, we may remove the jump. Otherwise
                ** the branch will always be taken, so we may replace it by a
                ** jump (and bail out).
                */
                if (!Cond) {
                    CS_DelEntry (S, I+1);
                } else {
                    CodeLabel* L = N->JumpTo;
                    const char* LabelName = L? L->Name : N->Arg;
                    CodeEntry* X = NewCodeEntry (OP65_JMP, AM65_BRA, LabelName, L, N->LI);
                    CS_InsertEntry (S, X, I+2);
                    CS_DelEntry (S, I+1);
                    /* Normally we can remove the compare as well,
                    ** but some comparisons generate code with a
                    ** shared branch operation. This prevents the unsafe
                    ** removal of the compare for known problem cases.
                    */
                    if (L == 0) {
                        /* Jump to something outside of the function */
                        ++Changes;
                        break;
                    }
                    if ((L->Owner->Info & (OF_CBRA | OF_ZBRA)) != 0 || UsesCompare (S, L->Owner)) {
                        ++ProtectCompare;
                    }
                }

                /* Remember, we had changes */
                ++JumpsChanged;
                ++Changes;
            }

            /* The code that follows may use the flags, too */
            if (N != 0 && UsesCompare (S, N)) {
                ++ProtectCompare;
            }

            /* Delete the original compare, if safe to do so. */
            if (JumpsChanged && !ProtectCompare) {
                CS_DelEntry (S, I);
            }
        }

NextEntry:
        /* Next entry */
        ++I;

    }

    /* Return the number of changes made */
    return Changes;
}



static int CarryUsed (CodeSeg* S, unsigned I, unsigned Depth)
/* May the carry be used from the insn with index I on? Not more than Depth
** jumps are followed.
*/
{
    while (I < CS_GetEntryCount (S)) {
        const CodeEntry* E = CS_GetEntry (S, I);
        switch (E->OPC) {
            case OP65_CLC:
            case OP65_SEC:
            case OP65_CMP:
            case OP65_CPX:
            case OP65_CPY:
            case OP65_ASL:
            case OP65_LSR:
            case OP65_RTS:
                return 0;
            case OP65_JMP:
            case OP65_BRA:
                if (E->JumpTo == 0) {
                    return 0;           /* Another function */
                }
                if (Depth-- == 0) {
                    return 1;           /* Perhaps */
                }
                I = CS_GetEntryIndex (S, E->JumpTo->Owner);
                continue;
            case OP65_JSR:
                /* Functions don't expect anything in the carry, but those that
                ** make a value from the flags do.
                */
                return strncmp (E->Arg, "bool", 4) == 0;
            case OP65_ADC:
            case OP65_SBC:
            case OP65_ROL:
            case OP65_ROR:
            case OP65_PHP:
            case OP65_BCC:
            case OP65_BCS:
            case OP65_JCC:
            case OP65_JCS:
                return 1;
            default:
                if ((E->Info & OF_BRA) != 0 && E->JumpTo != 0 &&
                    (Depth-- == 0 || CarryUsed (S, CS_GetEntryIndex (S, E->JumpTo->Owner), Depth))) {
                    return 1;
                }
                break;
        }
        ++I;
    }
    return 0;
}



unsigned OptCmp9 (CodeSeg* S)
/* Search for the sequence
**
**    sbc       xx
**    bvs/bvc   L
**    eor       #$80
** L: asl       a
**    bcc/bcs   somewhere
**
** If A is not used later (which should be the case), we can branch on the N
** flag instead of the carry flag and remove the asl.
*/
{
    unsigned Changes = 0;
    unsigned I;

    /* Walk over the entries */
    I = 0;
    while (I < CS_GetEntryCount (S)) {

        CodeEntry* L[5];

        /* Get next entry */
        L[0] = CS_GetEntry (S, I);

        /* Check for the sequence */
        if (L[0]->OPC == OP65_SBC                       &&
            CS_GetEntries (S, L+1, I+1, 4)              &&
            (L[1]->OPC == OP65_BVC              ||
             L[1]->OPC == OP65_BVS              ||
             L[1]->OPC == OP65_JVC              ||
             L[1]->OPC == OP65_JVS)                     &&
            L[1]->JumpTo != 0                           &&
            L[1]->JumpTo->Owner == L[3]                 &&
            L[2]->OPC == OP65_EOR                       &&
            CE_IsKnownImm (L[2], 0x80)                  &&
            L[3]->OPC == OP65_ASL                       &&
            L[3]->AM == AM65_ACC                        &&
            (L[4]->OPC == OP65_BCC              ||
             L[4]->OPC == OP65_BCS              ||
             L[4]->OPC == OP65_JCC              ||
             L[4]->OPC == OP65_JCS)                     &&
            !CE_HasLabel (L[4])                         &&
            !RegAUsed (S, I+4)                          &&
            !CarryUsed (S, I+5, 6)                         &&
            (L[4]->JumpTo == 0 ||
             !CarryUsed (S, CS_GetEntryIndex (S, L[4]->JumpTo->Owner), 6))) {

            /* Replace the branch condition */
            switch (GetBranchCond (L[4]->OPC)) {
                case BC_CC:     CE_ReplaceOPC (L[4], OP65_JPL); break;
                case BC_CS:     CE_ReplaceOPC (L[4], OP65_JMI); break;
                default:        Internal ("Unknown branch condition in OptCmp9");
            }

            /* Delete the asl insn */
            CS_DelEntry (S, I+3);

            /* Next sequence is somewhat ahead (if any) */
            I += 3;

            /* Remember, we had changes */
            ++Changes;
        }

        /* Next entry */
        ++I;
    }

    /* Return the number of changes made */
    return Changes;
}
