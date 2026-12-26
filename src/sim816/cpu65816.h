/*****************************************************************************/
/*                                                                           */
/*                                 cpu65816.h                                */
/*                                                                           */
/*                 The W65C816S, an instruction set simulator                */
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



#ifndef CPU65816_H
#define CPU65816_H



#include <stdint.h>



/*****************************************************************************/
/*                                   Data                                    */
/*****************************************************************************/



typedef struct CPU816Regs CPU816Regs;
struct CPU816Regs {
    uint16_t    PC, A, X, Y, SP, D;
    uint8_t     P, PB, DB;
    uint8_t     E;              /* 1: emulation mode */
};

/* The memory. The program is in bank 0 */
extern uint8_t Mem[1 << 24];

/* Set it to request an interrupt. The interrupt clears it */
extern unsigned char IRQRequest;



/*****************************************************************************/
/*                                   Code                                    */
/*****************************************************************************/



void CPU816Reset (void);
/* As the RESB pin, but the PC is not set: Emulation mode, D = 0, I = 1 */

unsigned CPU816Step (void);
/* Run one instruction, or enter an interrupt. Return the cycles, or 0 if the
** CPU was stopped by STP, or waits for an interrupt after WAI.
*/

unsigned CPU816PC (void);
/* Return the program counter */

void CPU816GetRegs (CPU816Regs* R);
/* Get the registers */

void CPU816SetRegs (const CPU816Regs* R);
/* Set the registers */



/* End of cpu65816.h */

#endif
