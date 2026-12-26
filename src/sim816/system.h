/*****************************************************************************/
/*                                                                           */
/*                                  system.h                                 */
/*                                                                           */
/*              The calls of a program to the system it runs on              */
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



#ifndef SYSTEM_H
#define SYSTEM_H



/*****************************************************************************/
/*                                   Data                                    */
/*****************************************************************************/



/* The addresses of the functions, the same ones as in sim65 */
#define SYSTEM_BASE     0xFFF1
#define SYSTEM_EXIT     0xFFF9



/*****************************************************************************/
/*                                   Code                                    */
/*****************************************************************************/



void SystemInit (unsigned FirstArg, unsigned char SPAddr);
/* Tell where the arguments for the program begin on the command line, and at
** which address the program has its C stack pointer.
*/

void SystemCall (void);
/* Do what the program has called, and return to it. The PC is at one of the
** addresses above, but not at SYSTEM_EXIT.
*/



/* End of system.h */

#endif
