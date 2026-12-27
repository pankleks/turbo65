/*****************************************************************************/
/*                                                                           */
/*                                 proginfo.c                                */
/*                                                                           */
/*       What the modules contain, for the 65816 code generator of cc65      */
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



/* cc65 --cpu 65816 compiles better if it knows the whole program. For the C
** files it finds out itself what they do (cc65 --program-info-out). About
** object files and libraries it is told by this module, with these lines (the
** others are described in src/cc65/n816prog.c):
**
**   A file         a module
**   D name         it defines this symbol
**   R name         it refers to this symbol
**   T name         .. and may use its address for more than to jump there
**   I              it may call functions through pointers
**   H              it may run in an interrupt
**
** I and H are there if the module doesn't say that it isn't so, with
** .fopt comment, "program-info: .." (see OptComment() in ca65). With such a
** line there is no T if ca65 has seen only jumps and memory operands.
**
** The names of C symbols have no underline here, all others have a dot in
** front.
**
** What the functions of the libraries of cc65 (--program-info-lib) do is
** described in asminc/library.info. Of them only the names with a special
** meaning are written: _16 and _16via.
*/



#include <stdio.h>
#include <string.h>
#include <errno.h>

/* common */
#include "coll.h"
#include "filetype.h"
#include "fname.h"
#include "objdefs.h"
#include "symdefs.h"

/* ld65 */
#include "error.h"
#include "exports.h"
#include "global.h"
#include "library.h"
#include "objdata.h"
#include "proginfo.h"
#include "spool.h"



/*****************************************************************************/
/*                                   Data                                    */
/*****************************************************************************/



/* All modules */
static Collection Modules = STATIC_COLLECTION_INITIALIZER;



/*****************************************************************************/
/*                                   Code                                    */
/*****************************************************************************/



static int EndsWith (const char* Name, const char* End)
/* Return true if Name has something in front of End */
{
    size_t L = strlen (Name);
    size_t E = strlen (End);
    return L > E && strcmp (Name + L - E, End) == 0;
}



static int IsTargetLib (const ObjData* O)
/* Return true if the module comes from one of the libraries of cc65 */
{
    unsigned I;
    for (I = 0; O->Lib && I < CollCount (&ProgInfoLibs); ++I) {
        if (strcmp (FindName (GetLibFileName (O->Lib)), FindName (CollConstAt (&ProgInfoLibs, I))) == 0) {
            return 1;
        }
    }
    return 0;
}



static void PutName (FILE* F, char Kind, const char* Name)
/* Write a line with the name of a symbol */
{
    if (Name[0] == '_') {
        fprintf (F, "%c %s\n", Kind, Name + 1);
    } else {
        fprintf (F, "%c .%s\n", Kind, Name);
    }
}



static int MayDo (const ObjData* O, unsigned Flag)
/* Return true if the module says that it does this, or says nothing */
{
    return (O->Header.Flags & OBJ_FLAGS_PROGINFO) == 0 || (O->Header.Flags & Flag) != 0;
}



void ProgInfoModule (const ObjData* O)
/* Remember a module, an object file or a member of a library */
{
    CollAppend (&Modules, (void*) O);
}



void ProgInfoWrite (void)
/* Write ProgInfoName */
{
    unsigned I, J;
    int MayTakeAddress;

    /* Create the file */
    FILE* F = fopen (ProgInfoName, "w");
    if (F == 0) {
        Error ("Cannot create `%s': %s", ProgInfoName, strerror (errno));
    }

    /* The special names of cc65's libraries */
    fprintf (F, "A *\n");
    for (I = 0; I < CollCount (&Modules); ++I) {
        const ObjData* O = CollConstAt (&Modules, I);
        for (J = 0; IsTargetLib (O) && J < CollCount (&O->Exports); ++J) {
            const Export* E = CollConstAt (&O->Exports, J);
            const char* Name = GetString (E->Name);
            if (EndsWith (Name, "_16") || EndsWith (Name, "_16via")) {
                PutName (F, 'D', Name);
            }
        }
        /* .. and what they call: it may be a function of the program */
        for (J = 0; IsTargetLib (O) && J < CollCount (&O->Imports); ++J) {
            const Import* Imp = CollConstAt (&O->Imports, J);
            const char* Name = GetString (Imp->Name);
            if (Name[0] == '_') {
                PutName (F, 'R', Name);
            }
        }
    }

    /* All that the other modules tell. The name of the module isn't used */
    for (I = 0; I < CollCount (&Modules); ++I) {
        const ObjData* O = CollConstAt (&Modules, I);
        if (IsTargetLib (O)) {
            continue;
        }
        MayTakeAddress = (O->Header.Flags & (OBJ_FLAGS_PROGINFO | OBJ_FLAGS_NOADDRESS)) != (OBJ_FLAGS_PROGINFO | OBJ_FLAGS_NOADDRESS);
        fprintf (F, "A %u\n", I + 1);
        for (J = 0; J < CollCount (&O->Exports); ++J) {
            const Export* E = CollConstAt (&O->Exports, J);
            const char* Name = GetString (E->Name);
            if ((O->Header.Flags & OBJ_FLAGS_PROGINFO) || !(EndsWith (Name, "_16") || EndsWith (Name, "_16via"))) {
                PutName (F, 'D', Name);
            }
        }
        for (J = 0; J < CollCount (&O->Imports); ++J) {
            const Import* Imp = CollConstAt (&O->Imports, J);
            PutName (F, 'R', GetString (Imp->Name));
            if (MayTakeAddress) {
                PutName (F, 'T', GetString (Imp->Name));
            }
        }
        if (MayDo (O, OBJ_FLAGS_POINTERS)) {
            fprintf (F, "I\n");
        }
        if (MayDo (O, OBJ_FLAGS_INTERRUPT)) {
            fprintf (F, "H\n");
        }
    }

    /* Close the file, check for errors */
    if (ferror (F) != 0 || fclose (F) != 0) {
        Error ("Cannot write to `%s': %s", ProgInfoName, strerror (errno));
    }
}
