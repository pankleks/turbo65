/*****************************************************************************/
/*                                                                           */
/*                                  access.h                                 */
/*                                                                           */
/*               The accesses of the simulated CPU to its data               */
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


#ifndef ACCESS_H
#define ACCESS_H



void Watch (unsigned Addr, unsigned Count);
/* Print all accesses to these bytes from now on */

int WatchOut (const char* Name);
/* Write the accesses to this file, but not more than 200000 of them. Return
** false if it can't be created.
*/

int CheckAccess (int OneBank);
/* Look at the data that the next instruction reads and writes. Return false if
** OneBank is set, and an instruction in the native mode reaches data outside of
** bank 0. (Instructions with long addresses are for that, and may do it.)
*/



/* End of access.h */

#endif
