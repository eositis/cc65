/*****************************************************************************/
/*                                                                           */
/*                                 codegen.c                                 */
/*                                                                           */
/*                            6502 code generator                            */
/*                                                                           */
/*                                                                           */
/*                                                                           */
/* (C) 1998-2013, Ullrich von Bassewitz                                      */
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


#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdarg.h>

/* common */
#include "check.h"
#include "cpu.h"
#include "inttypes.h"
#include "strbuf.h"
#include "xmalloc.h"
#include "xsprintf.h"
#include "version.h"

/* cc65 */
#include "asmcode.h"
#include "asmlabel.h"
#include "casenode.h"
#include "codeseg.h"
#include "dataseg.h"
#include "datatype.h"
#include "error.h"
#include "global.h"
#include "segments.h"
#include "stackptr.h"
#include "target.h"
#include "stdfunc.h"
#include "textseg.h"
#include "util.h"
#include "codegen.h"



/*****************************************************************************/
/*                                  Helpers                                  */
/*****************************************************************************/



static void typeerror (unsigned type)
/* Print an error message about an invalid operand type */
{
    /* Special handling for floats here: */
    if ((type & CF_TYPEMASK) == CF_FLOAT) {
        Fatal ("Floating point type is currently unsupported");
    } else {
        Internal ("Invalid type in CF flags: %04X, type = %u", type, type & CF_TYPEMASK);
    }
}



static int CheckLocalOffs (unsigned Offs)
/* Check the offset into the stack for 8bit range.  Returns 0 (and has
** reported the error) when the offset is out of range, so emitters can
** return instead of falling through with a garbage operand.
*/
{
    if (Offs >= 256) {
        /* Too many local vars */
        Error ("Too many local variables");
        return 0;
    }
    return 1;
}



static const char* GetLabelName (unsigned Flags, uintptr_t Label, long Offs)
{
    static char Buf [256];              /* Label name */

    /* Create the correct label name */
    switch (Flags & CF_ADDRMASK) {

        case CF_STATIC:
            /* Static memory cell */
            if (Offs) {
                xsprintf (Buf, sizeof (Buf), "%s%+ld", LocalLabelName (Label), Offs);
            } else {
                xsprintf (Buf, sizeof (Buf), "%s", LocalLabelName (Label));
            }
            break;

        case CF_EXTERNAL:
            /* External label */
            if (Offs) {
                xsprintf (Buf, sizeof (Buf), "_%s%+ld", (char*) Label, Offs);
            } else {
                xsprintf (Buf, sizeof (Buf), "_%s", (char*) Label);
            }
            break;

        case CF_ABSOLUTE:
            /* Absolute address */
            xsprintf (Buf, sizeof (Buf), "$%04X", (unsigned)((Label+Offs) & 0xFFFF));
            break;

        case CF_REGVAR:
            if (CPU == CPU_65816) {
                Internal("CF_REGVAR addressing not implemented for 65816");
            }

            /* Variable in register bank */
            xsprintf (Buf, sizeof (Buf), "regbank+%u", (unsigned)((Label+Offs) & 0xFFFF));
            break;

        default:
            Internal ("Invalid address flags: %04X", Flags);
    }

    /* Return a pointer to the static buffer */
    return Buf;
}



/*****************************************************************************/
/*                            Pre- and postamble                             */
/*****************************************************************************/



void g_preamble (void)
/* Generate the assembler code preamble */
{
    /* Identify the compiler version */
    AddTextLine (";");
    AddTextLine ("; File generated by cc65 v %s", GetVersionAsString ());
    AddTextLine (";");

    /* Insert some object file options */
    AddTextLine ("\t.fopt\t\tcompiler,\"cc65 v %s\"",
                 GetVersionAsString ());

    /* If we're producing code for some other CPU, switch the command set */
    switch (CPU) {
        case CPU_6502:      AddTextLine ("\t.setcpu\t\t\"6502\"");      break;
        case CPU_6502X:     AddTextLine ("\t.setcpu\t\t\"6502X\"");     break;
        case CPU_65SC02:    AddTextLine ("\t.setcpu\t\t\"65SC02\"");    break;
        case CPU_65C02:     AddTextLine ("\t.setcpu\t\t\"65C02\"");     break;
        case CPU_65816:     AddTextLine ("\t.setcpu\t\t\"65816\"");     break;
        case CPU_HUC6280:   AddTextLine ("\t.setcpu\t\t\"HUC6280\"");   break;
        default:            Internal ("Unknown CPU: %d", CPU);
    }

    /* Use smart mode */
    AddTextLine ("\t.smart\t\ton");

    /* Allow auto import for runtime library routines */
    AddTextLine ("\t.autoimport\ton");

    /* Switch the assembler into case sensitive mode */
    AddTextLine ("\t.case\t\ton");

    /* Tell the assembler if we want to generate debug info */
    AddTextLine ("\t.debuginfo\t%s", (DebugInfo != 0)? "on" : "off");

    /* Import zero page variables */
    if (CPU == CPU_65816) {

    } else {
        AddTextLine ("\t.importzp\tsp, sreg, regsave, regbank");
        AddTextLine ("\t.importzp\ttmp1, tmp2, tmp3, tmp4, ptr1, ptr2, ptr3, ptr4");
    }

    /* Define long branch macros */
    AddTextLine ("\t.macpack\tlongbranch");

    if (CPU == CPU_65816) {
        AddTextLine(".P816");
        AddTextLine(".A16");
        AddTextLine(".I16");
    }
}



void g_fileinfo (const char* Name, unsigned long Size, unsigned long MTime)
/* If debug info is enabled, place a file info into the source */
{
    if (DebugInfo) {
        /* We have to place this into the global text segment, so it will
        ** appear before all .dbg line statements.
        */
        TS_AddLine (GS->Text, "\t.dbg\t\tfile, \"%s\", %lu, %lu", Name, Size, MTime);
    }
}



/*****************************************************************************/
/*                              Segment support                              */
/*****************************************************************************/



void g_userodata (void)
/* Switch to the read only data segment */
{
    UseDataSeg (SEG_RODATA);
}



void g_usedata (void)
/* Switch to the data segment */
{
    UseDataSeg (SEG_DATA);
}



void g_usebss (void)
/* Switch to the bss segment */
{
    UseDataSeg (SEG_BSS);
}



void g_segname (segment_t Seg)
/* Emit the name of a segment if necessary */
{
    /* Emit a segment directive for the data style segments */
    DataSeg* S;
    switch (Seg) {
        case SEG_RODATA: S = CS->ROData; break;
        case SEG_DATA:   S = CS->Data;   break;
        case SEG_BSS:    S = CS->BSS;    break;
        default:         S = 0;          break;
    }
    if (S) {
        DS_AddLine (S, ".segment\t\"%s\"", GetSegName (Seg));
    }
}



/*****************************************************************************/
/*                                   Code                                    */
/*****************************************************************************/



unsigned sizeofarg (unsigned flags)
/* Return the size of a function argument type that is encoded in flags */
{
    switch (flags & CF_TYPEMASK) {

        case CF_CHAR:
            if (Target == TGT_UCGS) {
                /* The frozen ucgs ABI widens every expression slot to
                ** 32 bits: a char value sits sign or zero extended in
                ** a four byte slot, because consumers reach operands
                ** through the CF_LONG class (int is remapped there)
                ** and pop four bytes. Push and pop must agree, so all
                ** slot arithmetic for the narrow types reports four.
                */
                return 4;
            }
            if (CPU == CPU_65816) {
                return 2;
            } else {
                return (flags & CF_FORCECHAR)? 1 : 2;
            }

        case CF_INT:
            return (Target == TGT_UCGS)? 4 : 2;

        case CF_SHORT:
            /* A short object owns two bytes, but its expression slot
            ** follows the char rule: the fully extended primary is
            ** handed over in four bytes, which is what helper code
            ** reads back and frees. Only ever seen on ucgs.
            */
            return 4;

        case CF_LONG:
            return 4;

        case CF_FLOAT:
            return 4;

        default:
            typeerror (flags);
            /* NOTREACHED */
            return 2;
    }
}



unsigned CFIntVal (void)
/* Return the code generator flags for values with the width of a C int.
** sizeof(int) is 2 on all classic targets, in which case this returns
** CF_INT/CF_PTR and all output is unchanged. The uC-GS ucgs target uses
** 32-bit ints and pointers, which the code generator knows as the CF_LONG
** class. Written as a function because CF_PTR is an alias of CF_INT and
** CF_LONG is zero, so no macro can express both arms. */
{
    return (SizeOfInt > 2)? CF_LONG : CF_PTR;
}



int pop (unsigned flags)
/* Pop an argument of the given size */
{
    return StackPtr += sizeofarg (flags);
}



int push (unsigned flags)
/* Push an argument of the given size */
{
    return StackPtr -= sizeofarg (flags);
}



static unsigned MakeByteOffs (unsigned Flags, unsigned Offs)
/* The value in Offs is an offset to an address in a/x. Make sure, an object
** of the type given in Flags can be loaded or stored into this address by
** adding part of the offset to the address in ax, so that the remaining
** offset fits into an index register. Return the remaining offset.
*/
{
    if (CPU == CPU_65816) {
        /* we have no problem with 16-bit offsets */
        return Offs;
    }

    /* If the offset is too large for a byte register, add the high byte
    ** of the offset to the primary. Beware: We need a special correction
    ** if the offset in the low byte will overflow in the operation.
    */
    unsigned O = Offs & ~0xFFU;
    if ((Offs & 0xFF) > 256 - sizeofarg (Flags)) {
        /* We need to add the low byte also */
        O += Offs & 0xFF;
    }

    /* Do the correction if we need one */
    if (O != 0) {
        g_inc (CF_INT | CF_CONST, O);
        Offs -= O;
    }

    /* Return the new offset */
    return Offs;
}



/*****************************************************************************/
/*                      Functions handling local labels                      */
/*****************************************************************************/



void g_defcodelabel (unsigned label)
/* Define a local code label */
{
    CS_AddLabel (CS->Code, LocalLabelName (label));
}



void g_flushcodelabels (void)
/* Commit any labels that are pending in the label pool of the current code
** segment to an explicit entry in the code stream. The 65816 conditional
** jump helpers define their skip label at the very end of the emitted test
** code; if that label were left in the pool, it would attach to the next
** instruction appended -- even when that instruction is outside the code
** range that gets relocated afterwards (for example the loop body when a
** while-loop condition is moved to the loop end by MoveCode()). The label
** definition would then follow the wrong instruction and the skip branch
** would land inside the loop. Emitting a nop now pins the label to the
** current position so it moves together with the surrounding code.
*/
{
    if (CS_HavePendingLabel (CS->Code)) {
        AddCodeLine ("nop");
    }
}



void g_defdatalabel (unsigned label)
/* Define a local data label */
{
    AddDataLine ("%s:", LocalLabelName (label));
}



void g_aliasdatalabel (unsigned label, unsigned baselabel, long offs)
/* Define label as a local alias for baselabel+offs */
{
    /* We need an intermediate buffer here since LocalLabelName uses a
    ** static buffer which changes with each call.
    */
    StrBuf L = AUTO_STRBUF_INITIALIZER;
    SB_AppendStr (&L, LocalLabelName (label));
    SB_Terminate (&L);
    AddDataLine ("%s\t:=\t%s+%ld",
                 SB_GetConstBuf (&L),
                 LocalLabelName (baselabel),
                 offs);
    SB_Done (&L);
}



/*****************************************************************************/
/*                     Functions handling global labels                      */
/*****************************************************************************/



void g_defgloblabel (const char* Name)
/* Define a global label with the given name */
{
    /* Global labels are always data labels */
    AddDataLine ("_%s:", Name);
}



void g_defexport (const char* Name, int ZP)
/* Export the given label */
{
    if (ZP) {
        AddTextLine ("\t.exportzp\t_%s", Name);
    } else {
        AddTextLine ("\t.export\t\t_%s", Name);
    }
}



void g_defimport (const char* Name, int ZP)
/* Import the given label */
{
    if (ZP) {
        AddTextLine ("\t.importzp\t_%s", Name);
    } else {
        AddTextLine ("\t.import\t\t_%s", Name);
    }
}



void g_importstartup (void)
/* Forced import of the startup module */
{
    AddTextLine ("\t.forceimport\t__STARTUP__");
}



void g_importmainargs (void)
/* Forced import of a special symbol that handles arguments to main */
{
    if (CPU == CPU_65816) {
        Error ("Main function with arguments is not supported on this target");
        return;
    }

    AddTextLine ("\t.forceimport\tinitmainargs");
}



/*****************************************************************************/
/*                          Function entry and exit                          */
/*****************************************************************************/



/* Remember the argument size of a function. The variable is set by g_enter
** and used by g_leave. If the function gets its argument size by the caller
** (variable param list or function without prototype), g_enter will set the
** value to -1.
*/
static int funcargs;


void g_enter (unsigned flags, unsigned argsize)
/* Function prologue */
{
    if (CPU == CPU_65816) {
        if ((flags & CF_FIXARGC) != 0) {
            funcargs = argsize;
        } else {
            funcargs = -1;
        }

        return;
    }

    if ((flags & CF_FIXARGC) != 0) {
        /* Just remember the argument size for the leave */
        funcargs = argsize;
    } else {
        funcargs = -1;
        AddCodeLine ("jsr enter");
    }
}



void g_leave (void)
/* Function epilogue */
{
    if (CPU == CPU_65816) {
        unsigned int todrop = (unsigned) -StackPtr;

        if (StackPtr != 0) {
            g_drop(todrop);
        }

        AddCodeLine("rts");
        return;
    }

    /* How many bytes of locals do we have to drop? */
    unsigned ToDrop = (unsigned) -StackPtr;

    /* If we didn't have a variable argument list, don't call leave */
    if (funcargs >= 0) {

        /* Drop stackframe if needed */
        g_drop (ToDrop + funcargs);

    } else if (StackPtr != 0) {

        /* We've a stack frame to drop */
        if (ToDrop > 255) {
            g_drop (ToDrop);            /* Inlines the code */
            AddCodeLine ("jsr leave");
        } else {
            AddCodeLine ("ldy #$%02X", ToDrop);
            AddCodeLine ("jsr leavey");
        }

    } else {

        /* Nothing to drop */
        AddCodeLine ("jsr leave");

    }

    /* Add the final rts */
    AddCodeLine ("rts");
}



/*****************************************************************************/
/*                            Register variables                             */
/*****************************************************************************/



void g_swap_regvars (int StackOffs, int RegOffs, unsigned Bytes)
/* Swap a register variable with a location on the stack */
{
    if (CPU == CPU_65816) {
        Internal("g_swap_regvars not implemented for 65816");
    }

    /* Calculate the actual stack offset and check it */
    StackOffs -= StackPtr;
    CheckLocalOffs (StackOffs);

    /* Generate code */
    AddCodeLine ("ldy #$%02X", StackOffs & 0xFF);
    if (Bytes == 1) {

        if (IS_Get (&CodeSizeFactor) < 165) {
            AddCodeLine ("ldx #$%02X", RegOffs & 0xFF);
            AddCodeLine ("jsr regswap1");
        } else {
            AddCodeLine ("lda (sp),y");
            AddCodeLine ("ldx regbank%+d", RegOffs);
            AddCodeLine ("sta regbank%+d", RegOffs);
            AddCodeLine ("txa");
            AddCodeLine ("sta (sp),y");
        }

    } else if (Bytes == 2) {

        AddCodeLine ("ldx #$%02X", RegOffs & 0xFF);
        AddCodeLine ("jsr regswap2");

    } else {

        AddCodeLine ("ldx #$%02X", RegOffs & 0xFF);
        AddCodeLine ("lda #$%02X", Bytes & 0xFF);
        AddCodeLine ("jsr regswap");
    }
}



void g_save_regvars (int RegOffs, unsigned Bytes)
/* Save register variables */
{
    if (CPU == CPU_65816) {
        Internal("g_save_regvars not implemented for 65816");
    }

    /* Don't loop for up to two bytes */
    if (Bytes == 1) {

        AddCodeLine ("lda regbank%+d", RegOffs);
        AddCodeLine ("jsr pusha");

    } else if (Bytes == 2) {

        AddCodeLine ("lda regbank%+d", RegOffs);
        AddCodeLine ("ldx regbank%+d", RegOffs+1);
        AddCodeLine ("jsr pushax");

    } else {

        /* More than two bytes - loop */
        unsigned Label = GetLocalLabel ();
        g_space (Bytes);
        AddCodeLine ("ldy #$%02X", (unsigned char) (Bytes - 1));
        AddCodeLine ("ldx #$%02X", (unsigned char) Bytes);
        g_defcodelabel (Label);
        AddCodeLine ("lda regbank%+d,x", RegOffs-1);
        AddCodeLine ("sta (sp),y");
        AddCodeLine ("dey");
        AddCodeLine ("dex");
        AddCodeLine ("bne %s", LocalLabelName (Label));

    }

    /* We pushed stuff, correct the stack pointer */
    StackPtr -= Bytes;
}



void g_restore_regvars (int StackOffs, int RegOffs, unsigned Bytes)
/* Restore register variables */
{
    if (CPU == CPU_65816) {
        Internal("g_restore_regvars not implemented for 65816");
    }

    /* Calculate the actual stack offset and check it */
    StackOffs -= StackPtr;
    CheckLocalOffs (StackOffs);

    /* Don't loop for up to two bytes */
    if (Bytes == 1) {

        AddCodeLine ("ldy #$%02X", StackOffs);
        AddCodeLine ("lda (sp),y");
        AddCodeLine ("sta regbank%+d", RegOffs);

    } else if (Bytes == 2) {

        AddCodeLine ("ldy #$%02X", StackOffs);
        AddCodeLine ("lda (sp),y");
        AddCodeLine ("sta regbank%+d", RegOffs);
        AddCodeLine ("iny");
        AddCodeLine ("lda (sp),y");
        AddCodeLine ("sta regbank%+d", RegOffs+1);

    } else if (Bytes == 3 && IS_Get (&CodeSizeFactor) >= 133) {

        AddCodeLine ("ldy #$%02X", StackOffs);
        AddCodeLine ("lda (sp),y");
        AddCodeLine ("sta regbank%+d", RegOffs);
        AddCodeLine ("iny");
        AddCodeLine ("lda (sp),y");
        AddCodeLine ("sta regbank%+d", RegOffs+1);
        AddCodeLine ("iny");
        AddCodeLine ("lda (sp),y");
        AddCodeLine ("sta regbank%+d", RegOffs+2);

    } else if (StackOffs <= RegOffs) {

        /* More bytes, but the relation between the register offset in the
        ** register bank and the stack offset allows us to generate short
        ** code that uses just one index register.
        */
        unsigned Label = GetLocalLabel ();
        AddCodeLine ("ldy #$%02X", StackOffs);
        g_defcodelabel (Label);
        AddCodeLine ("lda (sp),y");
        AddCodeLine ("sta regbank%+d,y", RegOffs - StackOffs);
        AddCodeLine ("iny");
        AddCodeLine ("cpy #$%02X", StackOffs + Bytes);
        AddCodeLine ("bne %s", LocalLabelName (Label));

    } else {

        /* OK, this is the generic code. We need to save X because the
        ** caller will only save A.
        */
        unsigned Label = GetLocalLabel ();
        AddCodeLine ("stx tmp1");
        AddCodeLine ("ldy #$%02X", (unsigned char) (StackOffs + Bytes - 1));
        AddCodeLine ("ldx #$%02X", (unsigned char) (Bytes - 1));
        g_defcodelabel (Label);
        AddCodeLine ("lda (sp),y");
        AddCodeLine ("sta regbank%+d,x", RegOffs);
        AddCodeLine ("dey");
        AddCodeLine ("dex");
        AddCodeLine ("bpl %s", LocalLabelName (Label));
        AddCodeLine ("ldx tmp1");

    }
}



/*****************************************************************************/
/*                           Fetching memory cells                           */
/*****************************************************************************/



void g_getimmed (unsigned Flags, unsigned long Val, long Offs)
/* Load a constant into the primary register */
{
    if (Target == TGT_UCGS) {
        if ((Flags & CF_CONST) != 0) {
            /* Every numeric constant travels fully extended through the
            ** 32 bit primary: low word into A, sign or zero word into X,
            ** whichever of char, int or long the source type was. The
            ** apple2 byte forms and the 816 half-width int form would
            ** both leave a stale X behind, breaking the slot invariant.
            */
            AddCodeLine ("ldx #$%04X", (unsigned) ((Val >> 16) & 0xFFFF));
            AddCodeLine ("lda #$%04X", (unsigned) (Val & 0xFFFF));
        } else {
            /* Label constants: the pointer value carries the image bank
            ** in its high word.  Patch 11: the bank is no longer a
            ** literal - it is the UCGS_ADRBANK cell at $FC, seeded per
            ** execution context (the fork crt0 seeds $02; a hosted
            ** system seeds its own image bank), so one object image
            ** runs in any bank.
            */
            const char *label = GetLabelName (Flags, Val, Offs);
            AddCodeLine ("ldx $FC");
            AddCodeLine ("lda #%s", label);
        }
        return;
    }
    if (CPU == CPU_65816) {

        if ((Flags & CF_CONST) != 0) {
            /* numeric constant */

            switch (Flags & CF_TYPEMASK) {
                case CF_CHAR:
                    if ((Flags & CF_FORCECHAR) != 0) {
                        AddCodeLine("lda #$%04x", (uint16_t)(Val & 0xFF));
                        break;
                    }

                    /* fall-through*/
                case CF_INT:
                    AddCodeLine("lda #$%04X", (uint16_t) Val);
                    break;
                case CF_LONG:
                    AddCodeLine("ldx #$%04x", (uint16_t)(Val >> 16));
                    AddCodeLine("lda #$%04x", (uint16_t)(Val & 0xFFFF));
                    break;
                default:
                    typeerror (Flags);
                    break;
            }
        } else {
            /* label: all stage A addresses live in bank $00, so the high
            ** word of a long label address is always zero.
            */
            const char *label = GetLabelName(Flags, Val, Offs);
            if ((Flags & CF_TYPEMASK) == CF_LONG) {
                AddCodeLine("ldx #$0000");
            }
            AddCodeLine("lda #%s", label);
        }

        return;
    }

    unsigned char B1, B2, B3, B4;
    unsigned      Done;


    if ((Flags & CF_CONST) != 0) {

        /* Numeric constant */
        switch (Flags & CF_TYPEMASK) {

            case CF_CHAR:
                if ((Flags & CF_FORCECHAR) != 0) {
                    AddCodeLine ("lda #$%02X", (unsigned char) Val);
                    break;
                }
                /* FALL THROUGH */
            case CF_INT:
                AddCodeLine ("ldx #$%02X", (unsigned char) (Val >> 8));
                AddCodeLine ("lda #$%02X", (unsigned char) Val);
                break;

            case CF_LONG:
                /* Split the value into 4 bytes */
                B1 = (unsigned char) (Val >>  0);
                B2 = (unsigned char) (Val >>  8);
                B3 = (unsigned char) (Val >> 16);
                B4 = (unsigned char) (Val >> 24);

                /* Remember which bytes are done */
                Done = 0;

                /* Load the value */
                AddCodeLine ("ldx #$%02X", B2);
                Done |= 0x02;
                if (B2 == B3) {
                    AddCodeLine ("stx sreg");
                    Done |= 0x04;
                }
                if (B2 == B4) {
                    AddCodeLine ("stx sreg+1");
                    Done |= 0x08;
                }
                if ((Done & 0x04) == 0 && B1 != B3) {
                    AddCodeLine ("lda #$%02X", B3);
                    AddCodeLine ("sta sreg");
                    Done |= 0x04;
                }
                if ((Done & 0x08) == 0 && B1 != B4) {
                    AddCodeLine ("lda #$%02X", B4);
                    AddCodeLine ("sta sreg+1");
                    Done |= 0x08;
                }
                AddCodeLine ("lda #$%02X", B1);
                Done |= 0x01;
                if ((Done & 0x04) == 0) {
                    CHECK (B1 == B3);
                    AddCodeLine ("sta sreg");
                }
                if ((Done & 0x08) == 0) {
                    CHECK (B1 == B4);
                    AddCodeLine ("sta sreg+1");
                }
                break;

            default:
                typeerror (Flags);
                break;

        }

    } else {

        /* Some sort of label */
        const char* Label = GetLabelName (Flags, Val, Offs);

        /* Load the address into the primary */
        AddCodeLine ("lda #<(%s)", Label);
        AddCodeLine ("ldx #>(%s)", Label);

    }
}



static void g_regchar (unsigned Flags);
static void g_regshort (unsigned Flags);

/* ------------------------------------------------------------------------ */
/* uC-GS target (ucgs) code generation helpers.                             */
/*                                                                          */
/* The ucgs target runs a 65C02-flavoured core (no width flags, no stack-   */
/* relative addressing for C data): the C frame lives on a software stack   */
/* pointer at DP $E4 (lo16) / $E6 (bank). Slots are addressed through the   */
/* 24-bit pointer cell $EA (lo16) / $EC (bank): the .byt forms below are    */
/* the core's direct-page cell load ($A7, 16-bit) and store ($87,      */
/* 16-bit); ca65 has no mnemonics for them, hence raw bytes. The DP scratch */
/* budget for this target is $EA..$FF (libsrc/ucgs/crt0.s owns the map).    */
/* ------------------------------------------------------------------------ */

static void UCGS_Stage (int Offs)
/* Store SSP + Offs into the address cell $EA/$EC. */
{
    AddCodeLine ("lda $E4");
    AddCodeLine ("clc");
    if (Offs > 0) {
        AddCodeLine ("adc #$%04X", (unsigned) Offs & 0xFFFF);
    } else if (Offs < 0) {
        AddCodeLine ("sec");
        AddCodeLine ("sbc #$%04X", (unsigned) (-Offs) & 0xFFFF);
    }
    AddCodeLine ("sta $EA");
    AddCodeLine ("lda $E6");
    if (Offs > 0) {
        AddCodeLine ("adc #$0000");
    } else if (Offs < 0) {
        AddCodeLine ("sbc #$0000");
    }
    AddCodeLine ("sta $EC");
}

static void UCGS_LdA (int Offs)
/* Load the 16-bit slot at SSP + Offs into A (sets N/Z). */
{
    UCGS_Stage (Offs);
    AddCodeLine ("jsr __ldcell");
}

static void UCGS_StA (int Offs)
/* Store A into the 16-bit slot at SSP + Offs. */
{
    AddCodeLine ("sta $EE");
    UCGS_Stage (Offs);
    AddCodeLine ("lda $EE");
    AddCodeLine ("jsr __stcell");
}

static void UCGS_StX (int Offs)
/* Store X into the 16-bit slot at SSP + Offs. The primary must survive
** the call: upstream store helpers never disturb it, and g_test tails
** rely on A (low half) being intact right after g_putlocal. Park A in
** the X-stash cell first, stage the operand (staging clobbers A, so
** the txa that feeds the cell store must come after it) and reload
** both halves afterwards. X itself survives staging and __stcell, so
** the mirror needs no repair.
*/
{
    AddCodeLine ("sta $F0");
    UCGS_Stage (Offs);
    AddCodeLine ("txa");
    AddCodeLine ("jsr __stcell");
    AddCodeLine ("lda $F0");
}

static void UCGS_MirrorX (unsigned flags)
/* Turn the extended 16-bit value currently in A into the full-width
** primary: X gets the matching extension ($0000 or $FFFF) so the pair
** satisfies the frozen slot invariant. Uses the X stash at $F0, which
** is dead at all call sites below. Unsigned and test contexts take
** the cheap zero: a byte truth test never reads the upper half.
*/
{
    if (flags & (CF_UNSIGNED | CF_TEST)) {
        AddCodeLine ("ldx #$0000");
    } else {
        /* The mirror byte comes from bit 15 of the extended value. The
        ** asl then sbc trick reads the carry the shift sets, but the
        ** subtract inverts it again: carry set means negative yet sbc
        ** with carry set yields zero. A compare against #$8000 sets
        ** carry for exactly the negative half of the address space, so
        ** the spread goes through an explicit branch like g_regchar.
        */
        unsigned int LNeg = GetLocalLabel ();
        unsigned int LJoin = GetLocalLabel ();
        AddCodeLine ("sta $F0");
        AddCodeLine ("cmp #$8000");
        AddCodeLine ("bcs %s", LocalLabelName (LNeg));
        AddCodeLine ("lda #$0000");
        AddCodeLine ("tax");
        AddCodeLine ("jmp %s", LocalLabelName (LJoin));
        g_defcodelabel (LNeg);
        AddCodeLine ("lda #$FFFF");
        AddCodeLine ("tax");
        g_defcodelabel (LJoin);
        AddCodeLine ("lda $F0");
    }
}



static void UCGS_Push2 (void)
/* Push the 16-bit value in A into a 2 byte slot. */
{
    AddCodeLine ("sta $EE");
    AddCodeLine ("lda $E4");
    AddCodeLine ("sec");
    AddCodeLine ("sbc #$0002");
    AddCodeLine ("sta $E4");
    AddCodeLine ("lda $E6");
    AddCodeLine ("sbc #$0000");
    AddCodeLine ("sta $E6");
    UCGS_Stage (0);
    AddCodeLine ("lda $EE");
    AddCodeLine ("jsr __stcell");
}

static void UCGS_Push4 (void)
/* Push A:X as a 32-bit value into a 4 byte slot. */
{
    AddCodeLine ("sta $EE");
    AddCodeLine ("stx $F0");
    AddCodeLine ("lda $E4");
    AddCodeLine ("sec");
    AddCodeLine ("sbc #$0004");
    AddCodeLine ("sta $E4");
    AddCodeLine ("lda $E6");
    AddCodeLine ("sbc #$0000");
    AddCodeLine ("sta $E6");
    UCGS_Stage (0);
    AddCodeLine ("lda $EE");
    AddCodeLine ("jsr __stcell");
    UCGS_Stage (2);
    AddCodeLine ("lda $F0");
    AddCodeLine ("jsr __stcell");
    /* Restore the low half: __stcell preserves X, so the pair A:X again
    ** holds the pushed value. Callers like PushAddr rely on the primary
    ** surviving the push; the tail above leaves A at the high half, so
    ** the reload is part of the contract, mirroring UCGS_Push2.
    */
    AddCodeLine ("lda $EE");
}

static void UCGS_AddSSP (int Delta)
/* SSP += Delta (positive frees space). The primary must survive the
** adjust: it is the return value at caller-pop sites and the result
** at binary op tails, so A parks in the X-stash cell $F0 and comes
** back at the end. The park restores $F0 to its own incoming value,
** leaving callers that keep data there untouched, and X is never
** touched at all.
*/
{
    if (Delta == 0) {
        return;
    }
    AddCodeLine ("sta $F0");
    AddCodeLine ("lda $E4");
    if (Delta > 0) {
        AddCodeLine ("clc");
        AddCodeLine ("adc #$%04X", (unsigned) Delta & 0xFFFF);
    } else {
        AddCodeLine ("sec");
        AddCodeLine ("sbc #$%04X", (unsigned) (-Delta) & 0xFFFF);
    }
    AddCodeLine ("sta $E4");
    AddCodeLine ("lda $E6");
    if (Delta > 0) {
        AddCodeLine ("adc #$0000");
    } else {
        AddCodeLine ("sbc #$0000");
    }
    AddCodeLine ("sta $E6");
    AddCodeLine ("lda $F0");
}

/* ------------------------------------------------------------------
** Bitwise binary helper for ucgs. The primary register arrives with
** the left hand side; a non-constant right hand side sits in the slot
** that the core already pushed at [SSP]. Bitwise operations carry no
** carry semantics, so the halves merge independently and the staging
** cell may clobber C between halves. Immediate forms of ora, and and
** eor have never been proven on this core, so constants travel through
** the same direct page memory operand class as everything else.
*/
static void UCGS_BitOp (unsigned flags, unsigned long val, const char* Op)
{
    AddCodeLine ("sta $EE");
    AddCodeLine ("stx $F0");
    if (flags & CF_CONST) {
        AddCodeLine ("lda #$%04X", (unsigned short) val);
        AddCodeLine ("%s $EE", Op);
        AddCodeLine ("sta $EE");
        AddCodeLine ("lda #$%04X", (unsigned short) (val >> 16));
        AddCodeLine ("%s $F0", Op);
        AddCodeLine ("tax");
    } else {
        UCGS_Stage (0);
        AddCodeLine ("jsr __ldcell");
        AddCodeLine ("%s $EE", Op);
        AddCodeLine ("sta $EE");
        UCGS_Stage (2);
        AddCodeLine ("jsr __ldcell");
        AddCodeLine ("%s $F0", Op);
        AddCodeLine ("tax");
        UCGS_AddSSP (sizeofarg (flags));
        pop (flags);
    }
    AddCodeLine ("lda $EE");
    if ((flags & CF_TYPEMASK) == CF_CHAR) {
        g_regchar (flags);
    }
}

static void UCGS_Shift (unsigned flags, unsigned long val, int right)
/* Common body of g_asl and g_asr for the frozen target. Both shapes of
** the cc65 contract are honored here: with CF_CONST the value to shift
** is the primary register and val carries the count; without it the
** count is in the primary register while the value sits in the slot at
** the software stack pointer, which is read through the staging cell
** and freed. The pair travels over scratch words $00C0 and $00C2 with
** the count at $00C4; that window belongs to the division runtime
** workspace, which stays silent while the loop runs because the loop
** itself calls nothing.
*/
{
    int n = (int) (val & 0x1F);
    unsigned LLoop = GetLocalLabel ();
    unsigned LDone = GetLocalLabel ();

    if (flags & CF_CONST) {
        if (n == 0) {
            /* Shifting by zero leaves the value alone; the char pass
            ** keeps the range promise of the primary register.
            */
            if ((flags & CF_TYPEMASK) == CF_CHAR) {
                g_regchar (flags);
            }
            return;
        }
        AddCodeLine ("sta $C0");
        AddCodeLine ("stx $C2");
        AddCodeLine ("lda #$%04X", (unsigned short) n);
        AddCodeLine ("sta $C4");
    } else {
        /* The count must survive the cell loads, so park it first. */
        AddCodeLine ("sta $C4");
        UCGS_Stage (0);
        AddCodeLine ("jsr __ldcell");
        AddCodeLine ("sta $C0");
        UCGS_Stage (2);
        AddCodeLine ("jsr __ldcell");
        AddCodeLine ("sta $C2");
        UCGS_AddSSP (sizeofarg (flags));
        pop (flags);

        /* Large counts are undefined in C; mask them into loop range
        ** and skip an empty shift before entering the rotation.
        */
        AddCodeLine ("lda #$001F");
        AddCodeLine ("and $C4");
        AddCodeLine ("beq %s", LocalLabelName (LDone));
        AddCodeLine ("sta $C4");
    }

    /* Seed the carry: the sign bit for an arithmetic right shift, zero
    ** for every logical variant. Inside the loop the last rotation
    ** leaves what the next bit needs, so the arithmetic pass refreshes
    ** the seed from the sign bit that ror keeps pinned in place, while
    ** the logical passes just clear it again.
    */
    if (right && (flags & CF_UNSIGNED) == 0) {
        AddCodeLine ("lda $C2");
        AddCodeLine ("asl a");
    } else {
        AddCodeLine ("clc");
    }
    g_defcodelabel (LLoop);
    if (right) {
        AddCodeLine ("ror $C2");
        AddCodeLine ("ror $C0");
        if (flags & CF_UNSIGNED) {
            AddCodeLine ("clc");
        } else {
            AddCodeLine ("lda $C2");
            AddCodeLine ("asl a");
        }
    } else {
        AddCodeLine ("rol $C0");
        AddCodeLine ("rol $C2");
        AddCodeLine ("clc");
    }
    AddCodeLine ("dec $C4");
    AddCodeLine ("bne %s", LocalLabelName (LLoop));
    g_defcodelabel (LDone);

    AddCodeLine ("lda $C0");
    AddCodeLine ("ldx $C2");
    if ((flags & CF_TYPEMASK) == CF_CHAR) {
        g_regchar (flags);
    }
}



/* UCGS_ADRBANK cell ($FC, asminc/ucgs.inc): the runtime image-bank byte.
** Patch 11 removed the literal bank $02 from every address
** materializer: a CF_CONST address label IS the flat 24-bit value, so
** its bank is the literal's own high word, but a static symbol
** reference now loads the bank from this cell, seeded per execution
** context (fork crt0 seeds $02; uC-GS seeds the process image bank or
** the kernel mirror bank $00), so one object image runs in any bank.
*/
#define UCGS_ADRBANK_CELL  "$FC"

static void UCGS_StaticCell (const char* L, unsigned Flags,
                             uintptr_t Label, long Offs)
/* Point $EA/$EC at the near address denoted by expression L. ld65
** truncates symbol relocs to 16 bits, so the low word arrives via #;
** the bank halfword is the literal's own high word for CF_CONST
** address labels and the UCGS_ADRBANK cell for symbols.
*/
{
    AddCodeLine ("lda #%s", L);
    AddCodeLine ("sta $EA");
    if (((Flags) & CF_ADDRMASK) == CF_ABSOLUTE) {
        unsigned Bank = (unsigned) ((((uintptr_t) (Label)) + (Offs)) >> 16)
                        & 0xFFFFU;
        AddCodeLine ("lda #$%04X", Bank);
    } else {
        AddCodeLine ("lda %s", UCGS_ADRBANK_CELL);
    }
    AddCodeLine ("sta $EC");
}

static void UCGS_CharRMW (unsigned Flags, int IsAdd)
/* Read the byte at the address in cell $EA/$EC, add or subtract the
** 16-bit signed operand in $F6, normalize to char, and merge the result
** back into that single byte lane. The cell keeps pointing at the target;
** the odd-parity path retargets it one byte down and restores it by
** rewriting $EA after the merge store.
*/
{
    unsigned LOdd = GetLocalLabel ();
    unsigned LEnd = GetLocalLabel ();

    AddCodeLine ("lda $EA");
    AddCodeLine ("and #$0001");
    AddCodeLine ("bne %s", LocalLabelName (LOdd));

    /* Even: the target is the low half of the aligned halfword below. */
    AddCodeLine ("jsr __ldcell");
    g_regchar (Flags);
    AddCodeLine ("sta $F0");
    AddCodeLine ("lda $F0");
    AddCodeLine (IsAdd ? "clc" : "sec");
    AddCodeLine (IsAdd ? "adc $F6" : "sbc $F6");
    g_regchar (Flags);
    AddCodeLine ("sta $F0");
    AddCodeLine ("jsr __ldcell");
    AddCodeLine ("and #$FF00");
    AddCodeLine ("ora $F0");
    AddCodeLine ("jsr __stcell");
    AddCodeLine ("lda $F0");
    /* Join the odd path unconditionally. The old clc/bcc pair only
    ** skipped because clc forced the test true, and the distance over
    ** the odd block now exceeds the long-branch macro's size estimate,
    ** so a plain jmp is both the honest form and the safe one.
    */
    AddCodeLine ("jmp %s", LocalLabelName (LEnd));

    /* Odd: the target is the high half of the aligned halfword below. */
    g_defcodelabel (LOdd);
    AddCodeLine ("lda $EA");
    AddCodeLine ("sec");
    AddCodeLine ("sbc #$0001");
    AddCodeLine ("sta $EA");
    AddCodeLine ("lda $EC");
    AddCodeLine ("sbc #$0000");
    AddCodeLine ("sta $EC");
    AddCodeLine ("jsr __ldcell");
    AddCodeLine ("lsr a");
    AddCodeLine ("lsr a");
    AddCodeLine ("lsr a");
    AddCodeLine ("lsr a");
    AddCodeLine ("lsr a");
    AddCodeLine ("lsr a");
    AddCodeLine ("lsr a");
    AddCodeLine ("lsr a");
    g_regchar (Flags);
    AddCodeLine ("sta $F0");
    AddCodeLine ("lda $F0");
    AddCodeLine (IsAdd ? "clc" : "sec");
    AddCodeLine (IsAdd ? "adc $F6" : "sbc $F6");
    g_regchar (Flags);
    AddCodeLine ("sta $F0");
    AddCodeLine ("asl a");
    AddCodeLine ("asl a");
    AddCodeLine ("asl a");
    AddCodeLine ("asl a");
    AddCodeLine ("asl a");
    AddCodeLine ("asl a");
    AddCodeLine ("asl a");
    AddCodeLine ("asl a");
    AddCodeLine ("sta $F1");
    AddCodeLine ("jsr __ldcell");
    AddCodeLine ("and #$00FF");
    AddCodeLine ("ora $F1");
    AddCodeLine ("jsr __stcell");
    AddCodeLine ("lda $F0");
    g_defcodelabel (LEnd);
}

static void UCGS_LongRMW (int IsAdd)
/* 32-bit read-modify-write at the cell; the operand halves live in
** $F6/$F8 and must not alias the staging registers. The low-half carry
** (add) or borrow (sub) is captured in $F0 before re-staging the cell to
** addr+2, because UCGS-style staging rewrites the carry flag.
*/
{
    AddCodeLine ("jsr __ldcell");
    if (IsAdd) {
        AddCodeLine ("clc");
        AddCodeLine ("adc $F6");
        AddCodeLine ("sta $EE");
        AddCodeLine ("lda #$0000");
        AddCodeLine ("adc #$0000");
        AddCodeLine ("sta $F0");
    } else {
        unsigned Lnb = GetLocalLabel ();
        AddCodeLine ("sec");
        AddCodeLine ("sbc $F6");
        AddCodeLine ("sta $EE");
        AddCodeLine ("lda #$0000");
        AddCodeLine ("sta $F0");
        AddCodeLine ("bcs %s", LocalLabelName (Lnb));  /* no borrow */
        AddCodeLine ("lda #$0001");
        AddCodeLine ("sta $F0");
        g_defcodelabel (Lnb);
    }
    AddCodeLine ("lda $EE");
    AddCodeLine ("jsr __stcell");
    AddCodeLine ("lda $EA");
    AddCodeLine ("clc");
    AddCodeLine ("adc #$0002");
    AddCodeLine ("sta $EA");
    /* Fold the captured carry/borrow into the operand high halfword
    ** first: carry and operand high are addends of the SAME halfword,
    ** so they must be summed into a single operand before the
    ** read-modify-write. Two chained adc (or sbc) instructions feed
    ** the intermediate carry out of this very halfword back into it,
    ** corrupting every wraparound (0xFFFF + 1 became 0x1_0001).
    */
    AddCodeLine ("lda $F0");
    AddCodeLine ("clc");
    AddCodeLine ("adc $F8");
    AddCodeLine ("sta $F8");
    AddCodeLine ("jsr __ldcell");
    if (IsAdd) {
        AddCodeLine ("clc");
        AddCodeLine ("adc $F8");
    } else {
        AddCodeLine ("sec");
        AddCodeLine ("sbc $F8");
    }
    AddCodeLine ("jsr __stcell");
    AddCodeLine ("tax");
    AddCodeLine ("lda $EE");
}

static void UCGS_CharLd (unsigned Flags)
/* Load the byte at the address in cell $EA/$EC into the primary (full
** sign/zero extension), branching on the parity of the address.
*/
{
    unsigned LOdd = GetLocalLabel ();
    unsigned LEnd = GetLocalLabel ();

    AddCodeLine ("lda $EA");
    AddCodeLine ("and #$0001");
    AddCodeLine ("bne %s", LocalLabelName (LOdd));
    AddCodeLine ("jsr __ldcell");
    g_regchar (Flags);
    AddCodeLine ("clc");
    AddCodeLine ("bcc %s", LocalLabelName (LEnd));
    g_defcodelabel (LOdd);
    AddCodeLine ("lda $EA");
    AddCodeLine ("sec");
    AddCodeLine ("sbc #$0001");
    AddCodeLine ("sta $EA");
    AddCodeLine ("lda $EC");
    AddCodeLine ("sbc #$0000");
    AddCodeLine ("sta $EC");
    AddCodeLine ("jsr __ldcell");
    AddCodeLine ("lsr a");
    AddCodeLine ("lsr a");
    AddCodeLine ("lsr a");
    AddCodeLine ("lsr a");
    AddCodeLine ("lsr a");
    AddCodeLine ("lsr a");
    AddCodeLine ("lsr a");
    AddCodeLine ("lsr a");
    g_regchar (Flags);
    g_defcodelabel (LEnd);
}


static void UCGS_CopyPair (const char* DestBank)
/* Copy one 16-bit pair from the template walk into the destination walk
** for g_initauto/g_initstatic (remediation 2.3). $E8 holds the template
** walk low word (statics resolve in the UCGS_ADRBANK cell $FC, patch
** 11) and X the destination walk low word; the address is staged into
** the cell and the pair travels through __ldcell/__stcell parked in $F0 between the
** two, which the copy loops own outright while they run (same parking
** precedent as UCGS_AddSSP). Both walks then advance by two. Callers
** keep the walks in lockstep; an odd frame base still copies exact
** bytes because the 16-bit cell access is an absolute-long data access
** on the 65816, which touches consecutive addresses across a page just
** like two byte stores would.
*/
{
    AddCodeLine ("lda $E8");
    AddCodeLine ("sta $EA");
    AddCodeLine ("lda %s", UCGS_ADRBANK_CELL);
    AddCodeLine ("sta $EC");
    AddCodeLine ("jsr __ldcell");
    AddCodeLine ("sta $F0");
    AddCodeLine ("txa");
    AddCodeLine ("sta $EA");
    AddCodeLine ("lda %s", DestBank);
    AddCodeLine ("sta $EC");
    AddCodeLine ("lda $F0");
    AddCodeLine ("jsr __stcell");
    AddCodeLine ("inx");
    AddCodeLine ("inx");
    AddCodeLine ("lda $E8");
    AddCodeLine ("clc");
    AddCodeLine ("adc #$0002");
    AddCodeLine ("sta $E8");
}



static void UCGS_CopyLastByte (const char* DestBank, unsigned LEven,
                               const char* DestBase, unsigned WordOffs)
/* Copy the trailing odd byte of a g_initauto/g_initstatic object.
** UCGS_CharLd extracts the template byte from the halfword at $E8
** whatever its parity; the byte is parked in $F0. The destination
** address can have any parity: an odd Size moves SSP to an odd frame
** base for locals, and a static object sits wherever BSS places it.
** Each branch aligns the destination down, reads the covering halfword
** and clears only the object's own byte slot (AND #$00FF when the
** object is the high byte, AND #$FF00 when it is the low byte) before
** OR-ing the template byte in, shifted into the high half for an odd
** destination. Clearing the slot - not assuming it reads zero - is
** required because a frame slot holds whatever the previous call left
** on the stack; the neighbouring byte still round-trips unchanged
** through __stcell. The destination byte is DestBase+WordOffs rather
** than the X walker: UCGS_CharLd closes with LDX #$0000 for the
** extracted byte's sign half, so X cannot survive the extraction.
*/
{
    unsigned I;
    unsigned LDone = GetLocalLabel ();
    AddCodeLine ("lda $E8");
    AddCodeLine ("sta $EA");
    AddCodeLine ("lda %s", UCGS_ADRBANK_CELL);
    AddCodeLine ("sta $EC");
    UCGS_CharLd (CF_UNSIGNED);
    AddCodeLine ("sta $F0");
    AddCodeLine ("lda %s", DestBase);
    AddCodeLine ("clc");
    AddCodeLine ("adc #$%04X", WordOffs);
    AddCodeLine ("sta $EA");
    AddCodeLine ("lda %s", DestBank);
    AddCodeLine ("sta $EC");
    AddCodeLine ("lda $EA");
    AddCodeLine ("and #$0001");
    AddCodeLine ("beq %s", LocalLabelName (LEven));
    AddCodeLine ("lda $EA");
    AddCodeLine ("and #$FFFE");
    AddCodeLine ("sta $EA");
    AddCodeLine ("lda %s", DestBank);
    AddCodeLine ("sta $EC");
    AddCodeLine ("jsr __ldcell");
    AddCodeLine ("and #$00FF");
    AddCodeLine ("sta $EE");
    AddCodeLine ("lda $F0");
    for (I = 0; I < 8; ++I) {
        AddCodeLine ("asl a");
    }
    AddCodeLine ("ora $EE");
    AddCodeLine ("jsr __stcell");
    AddCodeLine ("jmp %s", LocalLabelName (LDone));
    g_defcodelabel (LEven);
    AddCodeLine ("lda $EA");
    AddCodeLine ("and #$FFFE");
    AddCodeLine ("sta $EA");
    AddCodeLine ("lda %s", DestBank);
    AddCodeLine ("sta $EC");
    AddCodeLine ("jsr __ldcell");
    AddCodeLine ("and #$FF00");
    AddCodeLine ("ora $F0");
    AddCodeLine ("jsr __stcell");
    g_defcodelabel (LDone);
}


/* Comparison codes for UCGS_Compare. */
#define UCGS_CMP_EQ     0
#define UCGS_CMP_NE     1
#define UCGS_CMP_LT     2
#define UCGS_CMP_LE     3
#define UCGS_CMP_GT     4
#define UCGS_CMP_GE     5

static void UCGS_Compare (unsigned flags, unsigned long val, unsigned char Cmp)
/* Compare for the ucgs target. With CF_CONST the left hand side sits in
** the primary register and val is the right hand side; without it the
** left hand side occupies the four byte slot at [SSP] and the primary
** is the right hand side, because the core pushes the lhs before the
** rhs is evaluated. Every value arrives fully extended, so every type
** compares as a plain 32 bit operand pair. Ordering compares flip the
** sign bit of both operands and finish as unsigned compares; the flip
** runs through the proven DP memory form of eor because the immediate
** form is unavailable on this core, and for constants it folds into
** the immediates. The result materializes as a fully extended 0/1 with
** flags describing that value, satisfying the ED_TestDone contract.
*/
{
    char LoCmp [24];
    char HiCmp [24];
    const char* LhsLo;
    const char* LhsHi;
    unsigned LTrue = GetLocalLabel ();
    unsigned LFalse = GetLocalLabel ();
    unsigned LDone = GetLocalLabel ();
    unsigned LWord = GetLocalLabel ();
    int IsConst = (flags & CF_CONST) != 0;
    int Ordered = (Cmp != UCGS_CMP_EQ && Cmp != UCGS_CMP_NE);
    int Signed = Ordered && (flags & CF_UNSIGNED) == 0;
    unsigned RhsLo = (unsigned) (val & 0xFFFF);
    unsigned RhsHi = (unsigned) ((val >> 16) & 0xFFFF);

    /* Park the primary: it holds the lhs for constant compares and the
    ** rhs otherwise.
    */
    AddCodeLine ("sta $EE");
    AddCodeLine ("stx $F0");

    if (IsConst) {
        LhsLo = "$EE";
        LhsHi = "$F0";
    } else {
        /* Copy both halves of the lhs slot into scratch cells the
        ** compare can read at leisure.
        */
        UCGS_Stage (0);
        AddCodeLine ("jsr __ldcell");
        AddCodeLine ("sta $C0");
        UCGS_Stage (2);
        AddCodeLine ("jsr __ldcell");
        AddCodeLine ("sta $C2");
        LhsLo = "$C0";
        LhsHi = "$C2";
    }

    if (Signed) {
        /* The sign bit is bit 31 of the fully extended value, so the flip
        ** may only touch the high halfwords.  Inverting bit 15 of a low
        ** halfword as well scrambles the order whenever the high halves
        ** are equal, which is exactly where the low half decides.
        */
        if (!IsConst) {
            AddCodeLine ("lda #$8000");
            AddCodeLine ("eor $C2");
            AddCodeLine ("sta $C2");
        }
        AddCodeLine ("lda #$8000");
        AddCodeLine ("eor $F0");
        AddCodeLine ("sta $F0");
        RhsHi ^= 0x8000;
    }

    if (IsConst) {
        xsprintf (LoCmp, sizeof (LoCmp), "cmp #$%04X", RhsLo);
        xsprintf (HiCmp, sizeof (HiCmp), "cmp #$%04X", RhsHi);
    } else {
        xsprintf (LoCmp, sizeof (LoCmp), "cmp $EE");
        xsprintf (HiCmp, sizeof (HiCmp), "cmp $F0");
    }

    if (Ordered) {

        /* High word first: anything but equal decides the result, only
        ** equal hands over to the low word.
        */
        AddCodeLine ("lda %s", LhsHi);
        AddCodeLine ("%s", HiCmp);
        AddCodeLine ("beq %s", LocalLabelName (LWord));
        if (Cmp == UCGS_CMP_LT || Cmp == UCGS_CMP_LE) {
            AddCodeLine ("bcc %s", LocalLabelName (LTrue));
        } else {
            AddCodeLine ("bcs %s", LocalLabelName (LTrue));
        }
        AddCodeLine ("jmp %s", LocalLabelName (LFalse));
        g_defcodelabel (LWord);
        AddCodeLine ("lda %s", LhsLo);
        AddCodeLine ("%s", LoCmp);
        switch (Cmp) {
            case UCGS_CMP_LT:
                AddCodeLine ("bcc %s", LocalLabelName (LTrue));
                break;
            case UCGS_CMP_LE:
                AddCodeLine ("bcc %s", LocalLabelName (LTrue));
                AddCodeLine ("beq %s", LocalLabelName (LTrue));
                break;
            case UCGS_CMP_GT:
                AddCodeLine ("beq %s", LocalLabelName (LFalse));
                AddCodeLine ("bcs %s", LocalLabelName (LTrue));
                break;
            default:  /* GE: carry after the compare means greater or equal */
                AddCodeLine ("bcs %s", LocalLabelName (LTrue));
                break;
        }
        AddCodeLine ("jmp %s", LocalLabelName (LFalse));

    } else if (IsConst) {

        /* Both halves must match to establish equality, so a low half
        ** mismatch jumps to the false materialization for EQ. For NE the
        ** polarities invert per half, not per chain: a low half mismatch
        ** is decisive for true, and the high half only decides when the
        ** low half was equal (De Morgan). The existing tail jump into
        ** LTrue catches a high half mismatch in the NE case.
        */
        if (Cmp == UCGS_CMP_EQ) {
            AddCodeLine ("lda $EE");
            AddCodeLine ("%s", LoCmp);
            AddCodeLine ("bne %s", LocalLabelName (LFalse));
            AddCodeLine ("lda $F0");
            AddCodeLine ("%s", HiCmp);
            AddCodeLine ("bne %s", LocalLabelName (LFalse));
        } else {
            AddCodeLine ("lda $EE");
            AddCodeLine ("%s", LoCmp);
            AddCodeLine ("bne %s", LocalLabelName (LTrue));
            AddCodeLine ("lda $F0");
            AddCodeLine ("%s", HiCmp);
            AddCodeLine ("beq %s", LocalLabelName (LFalse));
        }

    } else {

        /* Xor both words and merge; the combination is zero exactly
        ** when the operands are equal. The slot free clobbers the
        ** flags, so the merged word parks in scratch until it can
        ** drive the materialization after the free.
        */
        AddCodeLine ("lda $C0");
        AddCodeLine ("eor $EE");
        AddCodeLine ("sta $C0");
        AddCodeLine ("lda $C2");
        AddCodeLine ("eor $F0");
        AddCodeLine ("ora $C0");
        AddCodeLine ("sta $C4");
        UCGS_AddSSP (sizeofarg (flags));
        pop (flags);
        AddCodeLine ("lda $C4");
        AddCodeLine (Cmp == UCGS_CMP_EQ? "bne %s" : "beq %s",
                     LocalLabelName (LFalse));
    }

    /* Materialize the fully extended boolean. The final load of A
    ** re-establishes the flags for the produced value. Equality tests
    ** take their true outcome by falling through, so the tail entry
    ** must hop into the true materialization, not to the join point.
    */
    AddCodeLine ("jmp %s", LocalLabelName (LTrue));
    g_defcodelabel (LFalse);
    AddCodeLine ("ldx #$0000");
    AddCodeLine ("lda #$0000");
    AddCodeLine ("jmp %s", LocalLabelName (LDone));
    g_defcodelabel (LTrue);
    AddCodeLine ("ldx #$0000");
    AddCodeLine ("lda #$0001");
    g_defcodelabel (LDone);

    if (!IsConst && Ordered) {
        /* Free the lhs slot after materializing; the adjust parks and
        ** reloads A through $F0, which re-flags the result value and
        ** leaves X untouched.
        */
        UCGS_AddSSP (sizeofarg (flags));
        pop (flags);
    }
}

static void UCGS_CharSt (void)
/* Store the low byte of $EE as the byte at the address in the cell,
** merging with the untouched lane of the aligned halfword.
*/
{
    unsigned LOdd = GetLocalLabel ();
    unsigned LEnd = GetLocalLabel ();

    /* The value travels in the full-width primary, so a signed char
    ** carries its extension in the upper byte of $EE ($FFC7 for -57).
    ** The even merge ORs $EE straight into the halfword and the odd
    ** one shifts it left eight, so mask the value down to its byte
    ** first: otherwise the extension lands in the neighbouring byte
    ** the merge is about to preserve.
    */
    AddCodeLine ("lda $EE");
    AddCodeLine ("and #$00FF");
    AddCodeLine ("sta $EE");
    AddCodeLine ("lda $EA");
    AddCodeLine ("and #$0001");
    AddCodeLine ("bne %s", LocalLabelName (LOdd));
    AddCodeLine ("jsr __ldcell");
    AddCodeLine ("and #$FF00");
    AddCodeLine ("ora $EE");
    AddCodeLine ("jsr __stcell");
    AddCodeLine ("clc");
    AddCodeLine ("bcc %s", LocalLabelName (LEnd));
    g_defcodelabel (LOdd);
    AddCodeLine ("lda $EA");
    AddCodeLine ("sec");
    AddCodeLine ("sbc #$0001");
    AddCodeLine ("sta $EA");
    AddCodeLine ("lda $EC");
    AddCodeLine ("sbc #$0000");
    AddCodeLine ("sta $EC");
    AddCodeLine ("jsr __ldcell");
    AddCodeLine ("and #$00FF");
    AddCodeLine ("sta $F6");
    AddCodeLine ("lda $EE");
    AddCodeLine ("asl a");
    AddCodeLine ("asl a");
    AddCodeLine ("asl a");
    AddCodeLine ("asl a");
    AddCodeLine ("asl a");
    AddCodeLine ("asl a");
    AddCodeLine ("asl a");
    AddCodeLine ("asl a");
    AddCodeLine ("ora $F6");
    AddCodeLine ("jsr __stcell");
    g_defcodelabel (LEnd);
}





void g_getstatic (unsigned flags, uintptr_t label, long offs)
/* Fetch an static memory cell into the primary register */
{
    /* Create the correct label name */
    const char* lbuf = GetLabelName (flags, label, offs);

    /* Check the size and generate the correct load operation */
    switch (flags & CF_TYPEMASK) {

        case CF_CHAR:
            if (Target == TGT_UCGS) {
                /* Byte object: the cell fetch is 16-bit, so the byte at
                ** an odd symbol address sits in the high half of the
                ** aligned cell below it. The parity helper loads the
                ** aligned halfword, extracts the byte and normalizes
                ** the sign or zero extension; $EA/$EC may be retargeted
                ** by one byte, which is safe because every use stages
                ** the cell pointer first.
                */
                UCGS_StaticCell (lbuf, flags, label, offs);
                UCGS_CharLd (flags);
                break;
            }
            if (CPU == CPU_65816) {
                if (flags & CF_FORCECHAR) {
                    /* 8-bit load, this is important for hardware io */
                    AddCodeLine("sep #$20");
                    AddTextLine("\t.A8");
                    AddCodeLine("lda %s", lbuf);
                    AddTextLine("\t.A16");
                    AddCodeLine("rep #$20");
                } else {
                    AddCodeLine("lda %s", lbuf);
                    AddCodeLine("and #$00FF"); /* set upper 8 bits to zero */
                    if ((flags & CF_UNSIGNED) == 0) {
                        /* Values >= 0x80 are negative chars: subtract 256.
                        ** Use cmp/bcc, not bpl: the mask just cleared the
                        ** sign bit position, so N is always clear here.
                        ** C is set by the compare, so the subtract needs
                        ** no extra adjust.
                        */
                        unsigned int l = GetLocalLabel();
                        AddCodeLine("cmp #$0080");
                        AddCodeLine("bcc %s", LocalLabelName (l));
                        AddCodeLine("sbc #$0100");
                        g_defcodelabel(l);
                    }
                }
                break;
            }

            if ((flags & CF_FORCECHAR) || (flags & CF_TEST)) {
                AddCodeLine ("lda %s", lbuf);   /* load A from the label */
            } else {
                AddCodeLine ("ldx #$00");
                AddCodeLine ("lda %s", lbuf);   /* load A from the label */
                if (!(flags & CF_UNSIGNED)) {
                    /* Must sign extend */
                    unsigned L = GetLocalLabel ();
                    AddCodeLine ("bpl %s", LocalLabelName (L));
                    AddCodeLine ("dex");
                    g_defcodelabel (L);
                }
            }
            break;

        case CF_SHORT:
            if (Target == TGT_UCGS) {
                /* A short owns exactly two bytes: the cell fetch takes
                ** the halfword at the symbol and never the word of a
                ** neighbouring object that the four byte int path
                ** would drag in. X gets the matching extension so the
                ** pair stays a fully extended primary.
                */
                UCGS_StaticCell (lbuf, flags, label, offs);
                AddCodeLine ("jsr __ldcell");
                UCGS_MirrorX (flags);
                break;
            }
            typeerror (flags);
            break;

        case CF_INT:
            if (Target == TGT_UCGS) {
                /* int statics are 4 bytes wide (SizeOfInt = 4), same
                ** shape as longs: high word into X first, low word
                ** into A; X is the extension for free.
                */
                if (flags & CF_TEST) {
                    unsigned int l = GetLocalLabel ();
                    UCGS_StaticCell (lbuf, flags, label, offs);
                    AddCodeLine ("jsr __ldcell");
                    AddCodeLine ("bne %s", LocalLabelName (l));
                    AddCodeLine ("lda #%s+2", lbuf);
                    AddCodeLine ("sta $EA");
                    AddCodeLine ("jsr __ldcell");
                    g_defcodelabel (l);
                } else {
                    UCGS_StaticCell (lbuf, flags, label, offs);
                    AddCodeLine ("lda #%s+2", lbuf);
                    AddCodeLine ("sta $EA");
                    AddCodeLine ("jsr __ldcell");
                    AddCodeLine ("tax");
                    AddCodeLine ("lda #%s", lbuf);
                    AddCodeLine ("sta $EA");
                    AddCodeLine ("jsr __ldcell");
                }
                break;
            }
            if (CPU == CPU_65816) {
                AddCodeLine("lda %s", lbuf);
                break;
            }

            AddCodeLine ("lda %s", lbuf);
            if (flags & CF_TEST) {
                AddCodeLine ("ora %s+1", lbuf);
            } else {
                AddCodeLine ("ldx %s+1", lbuf);
            }
            break;

        case CF_LONG:
            if (Target == TGT_UCGS) {
                /* Long = 2 words: low at +0, high at +2 (NOT +1!). */
                if (flags & CF_TEST) {
                    unsigned int l = GetLocalLabel ();
                    UCGS_StaticCell (lbuf, flags, label, offs);
                    AddCodeLine ("jsr __ldcell");
                    AddCodeLine ("bne %s", LocalLabelName (l));
                    AddCodeLine ("lda #%s+2", lbuf);
                    AddCodeLine ("sta $EA");
                    AddCodeLine ("jsr __ldcell");
                    g_defcodelabel (l);
                } else {
                    UCGS_StaticCell (lbuf, flags, label, offs);
                    AddCodeLine ("lda #%s+2", lbuf);
                    AddCodeLine ("sta $EA");
                    AddCodeLine ("jsr __ldcell");
                    AddCodeLine ("tax");
                    AddCodeLine ("lda #%s", lbuf);
                    AddCodeLine ("sta $EA");
                    AddCodeLine ("jsr __ldcell");
                }
                break;
            }
            if (CPU == CPU_65816) {
                /* Long = 2 words: low at +0, high at +2 (NOT +1!) */
                if (flags & CF_TEST) {
                    AddCodeLine("lda %s+2", lbuf);
                    AddCodeLine("ora %s", lbuf);
                } else {
                    AddCodeLine("lda %s", lbuf);
                    AddCodeLine("ldx %s + 2", lbuf);
                }
                break;
            }

            if (flags & CF_TEST) {
                AddCodeLine ("lda %s+3", lbuf);
                AddCodeLine ("ora %s+2", lbuf);
                AddCodeLine ("ora %s+1", lbuf);
                AddCodeLine ("ora %s+0", lbuf);
            } else {
                AddCodeLine ("lda %s+3", lbuf);
                AddCodeLine ("sta sreg+1");
                AddCodeLine ("lda %s+2", lbuf);
                AddCodeLine ("sta sreg");
                AddCodeLine ("ldx %s+1", lbuf);
                AddCodeLine ("lda %s", lbuf);
            }
            break;

        default:
            typeerror (flags);

    }
}



void g_getlocal (unsigned Flags, int Offs)
/* Fetch specified local object (local var). */
{
    if (Target == TGT_UCGS) {
        /* Char locals live in 4 byte slots holding the fully extended
        ** value; the low halfword at the slot start carries the byte
        ** and the sign or zero lane above it (ParseAutoDecl rounds the
        ** reservation up to match UCGS_Push4); short locals sit in
        ** their own 2 byte halfword slots; int, long and pointer
        ** locals sit in 4 byte slots, low word at Offs, high word at
        ** Offs+2. No hardware stack slots.
        */
        Offs -= StackPtr;
        switch (Flags & CF_TYPEMASK) {
            case CF_CHAR:
                UCGS_LdA (Offs);
                AddCodeLine ("and #$00FF");
                if ((Flags & CF_UNSIGNED) == 0 && (Flags & CF_TEST) == 0) {
                    unsigned int l = GetLocalLabel ();
                    AddCodeLine ("cmp #$0080");
                    AddCodeLine ("bcc %s", LocalLabelName (l));
                    AddCodeLine ("sbc #$0100");
                    g_defcodelabel (l);
                }
                UCGS_MirrorX (Flags);
                break;
            case CF_SHORT:
                /* The two byte slot holds the whole value; X receives
                ** the matching extension to complete the primary.
                */
                UCGS_LdA (Offs);
                UCGS_MirrorX (Flags);
                break;
            case CF_INT:
                /* int is 4 bytes on this target (SizeOfInt = 4): pull
                ** the high word into X first, then the low word into
                ** A; X carries the sign extension for free.
                */
                UCGS_LdA (Offs + 2);
                AddCodeLine ("tax");
                UCGS_LdA (Offs);
                break;
            case CF_LONG:
                UCGS_LdA (Offs + 2);
                AddCodeLine ("tax");
                UCGS_LdA (Offs);
                break;
            default:
                typeerror (Flags);
                break;
        }
        return;
    }
    if (CPU == CPU_65816) {
        /* Check exactly the offsets the 6502 tail arms hand to
        ** CheckLocalOffs, and leave the function with the error
        ** reported when the window check fails: without the return,
        ** the invariant asserts below turn the ordinary "Too many
        ** local variables" diagnostic into SIGABRT on -t apple2gs
        ** (remediation 2.7).
        */
        Offs -= StackPtr;
        switch (Flags & CF_TYPEMASK) {
            case CF_CHAR:
                if (!CheckLocalOffs (Offs)) {
                    return;
                }
                assert((Offs + 1 >= 0) && (Offs + 1 <= 256));
                if ((Flags & CF_FORCECHAR) || (Flags & CF_TEST)) {
                    AddCodeLine("lda $%02x,s", Offs + 1);
                    AddCodeLine("and #$00ff");
                } else {
                    AddCodeLine("lda $%02x,s", Offs + 1);
                    AddCodeLine("and #$00FF"); /* set upper 8 bits to zero */

                    if ((Flags & CF_UNSIGNED) == 0) {
                        /* sign-extend: same cmp/bcc/sbc idiom as g_regchar;
                        ** bpl would test the bit the mask just cleared.
                        */
                        unsigned int l = GetLocalLabel();
                        AddCodeLine("cmp #$0080");
                        AddCodeLine("bcc %s", LocalLabelName (l));
                        AddCodeLine("sbc #$0100");
                        g_defcodelabel(l);
                    }
                }

                break;
            case CF_INT:
                if (!CheckLocalOffs (Offs + 1)) {
                    return;
                }
                assert((Offs + 1 >= 0) && (Offs + 1 <= 256));
                AddCodeLine("lda $%02X,s", Offs + 1);
                break;
            case CF_LONG:
                if (!CheckLocalOffs(Offs + 3)) {
                    return;
                }
                assert((Offs + 3 >= 0) && (Offs + 3 <= 256));
                /* The long occupies two 16-bit stack slots: the low word
                ** is at Offs + 1, the high word at Offs + 3. Beware: With
                ** A16, lda reads two bytes, so lda Offs+2 would mix the
                ** two words.
                */
                AddCodeLine("lda $%02X,s", Offs + 3);
                AddCodeLine("tax");
                AddCodeLine("lda $%02X,s", Offs + 1);
                break;
            default:
                typeerror(Flags);
                break;
        }

        return;
    }

    Offs -= StackPtr;
    switch (Flags & CF_TYPEMASK) {

        case CF_CHAR:
            CheckLocalOffs (Offs);
            if ((Flags & CF_FORCECHAR) || (Flags & CF_TEST)) {
                AddCodeLine ("ldy #$%02X", Offs);
                AddCodeLine ("lda (sp),y");
            } else {
                AddCodeLine ("ldy #$%02X", Offs);
                AddCodeLine ("ldx #$00");
                AddCodeLine ("lda (sp),y");
                if ((Flags & CF_UNSIGNED) == 0) {
                    unsigned L = GetLocalLabel();
                    AddCodeLine ("bpl %s", LocalLabelName (L));
                    AddCodeLine ("dex");
                    g_defcodelabel (L);
                }
            }
            break;

        case CF_INT:
            CheckLocalOffs (Offs + 1);
            AddCodeLine ("ldy #$%02X", (unsigned char) (Offs+1));
            if (Flags & CF_TEST) {
                AddCodeLine ("lda (sp),y");
                AddCodeLine ("dey");
                AddCodeLine ("ora (sp),y");
            } else {
                AddCodeLine ("jsr ldaxysp");
            }
            break;

        case CF_LONG:
            CheckLocalOffs (Offs + 3);
            AddCodeLine ("ldy #$%02X", (unsigned char) (Offs+3));
            AddCodeLine ("jsr ldeaxysp");
            if (Flags & CF_TEST) {
                g_test (Flags);
            }
            break;

        default:
            typeerror (Flags);
    }
}



void g_getind (unsigned Flags, unsigned Offs)
/* Fetch the specified object type indirect through the primary register
** into the primary register
*/
{
    if (Target == TGT_UCGS) {
        /* A = low 16 bits of the address, X = bank byte. The byte offset
        ** is folded into the address directly; MakeByteOffs assumes the
        ** 6502 zero page stack pointer.
        */
        if (Offs != 0) {
            AddCodeLine ("clc");
            AddCodeLine ("adc #$%04X", (unsigned short) Offs);
            AddCodeLine ("sta $EE");
            AddCodeLine ("txa");
            AddCodeLine ("adc #$0000");
            AddCodeLine ("tax");
            AddCodeLine ("lda $EE");
        }
        AddCodeLine ("sta $EA");
        AddCodeLine ("txa");
        AddCodeLine ("sta $EC");
        switch (Flags & CF_TYPEMASK) {

            case CF_CHAR:
                UCGS_CharLd (Flags);
                break;

            case CF_SHORT:
                /* The halfword at the cell is the whole short object;
                ** X picks up its extension and the bytes of whatever
                ** follows belong to someone else.
                */
                AddCodeLine ("jsr __ldcell");
                UCGS_MirrorX (Flags);
                break;

            case CF_INT:
            case CF_LONG:
                AddCodeLine ("jsr __ldcell");
                AddCodeLine ("sta $EE");
                AddCodeLine ("lda $EA");
                AddCodeLine ("clc");
                AddCodeLine ("adc #$0002");
                AddCodeLine ("sta $EA");
                AddCodeLine ("jsr __ldcell");
                AddCodeLine ("tax");
                AddCodeLine ("lda $EE");
                break;

            default:
                typeerror (Flags);
        }
        if (Flags & CF_TEST) {
            g_test (Flags);
        }
        return;
    }

    /* If the offset is greater than 255, add the part that is > 255 to
    ** the primary. This way we get an easy addition and use the low byte
    ** as the offset
    */
    Offs = MakeByteOffs (Flags, Offs);

    /* Handle the indirect fetch */
    switch (Flags & CF_TYPEMASK) {

        case CF_CHAR:
            if (CPU == CPU_65816) {
                AddCodeLine("pha");
                AddCodeLine("ldy #$%04x", Offs);
                AddCodeLine("lda ($1,s),y");
                AddCodeLine("ply"); /* cleanup stack */
                AddCodeLine("and #$00ff");

                if ((Flags & CF_UNSIGNED) == 0) {
                    /* sign-extend */
                    unsigned int l = GetLocalLabel();
                    AddCodeLine("cmp #$80");
                    AddCodeLine("bcc %s", LocalLabelName(l));
                    AddCodeLine("eor #$ff00");
                    g_defcodelabel(l);
                }

                if (Flags & CF_TEST) {
                    g_test(Flags);
                }

                break;
            }

            /* Character sized */
            AddCodeLine ("ldy #$%02X", Offs);
            if (Flags & CF_UNSIGNED) {
                AddCodeLine ("jsr ldauidx");
            } else {
                AddCodeLine ("jsr ldaidx");
            }
            break;

        case CF_INT:
            if (CPU == CPU_65816) {
                AddCodeLine("pha");
                AddCodeLine("ldy #$%04x", Offs);
                AddCodeLine("lda ($1,s),y");
                AddCodeLine("ply"); /* cleanup stack */

                if (Flags & CF_TEST) {
                    g_test(Flags);
                }

                break;
            }

            if (Flags & CF_TEST) {
                AddCodeLine ("ldy #$%02X", Offs);
                AddCodeLine ("sta ptr1");
                AddCodeLine ("stx ptr1+1");
                AddCodeLine ("lda (ptr1),y");
                AddCodeLine ("iny");
                AddCodeLine ("ora (ptr1),y");
            } else {
                AddCodeLine ("ldy #$%02X", Offs+1);
                AddCodeLine ("jsr ldaxidx");
            }
            break;

        case CF_LONG:
            if (CPU == CPU_65816) {
                /* Two words: the low word at +0 goes to A, the high word
                ** at +2 goes to X. A16 loads read whole words, so there is
                ** no byte-pair shuffle here at all; $E2 stages the low
                ** word across the tax.
                */
                AddCodeLine("pha");
                AddCodeLine("ldy #$%04X", Offs);
                AddCodeLine("lda ($1,s),y");
                AddCodeLine("sta $00E2");
                AddCodeLine("iny");
                AddCodeLine("iny");
                AddCodeLine("lda ($1,s),y");
                AddCodeLine("tax");
                AddCodeLine("lda $00E2");
                AddCodeLine("ply"); /* cleanup stack */

                if (Flags & CF_TEST) {
                    g_test(Flags);
                }
                break;
            }

            AddCodeLine ("ldy #$%02X", Offs+3);
            AddCodeLine ("jsr ldeaxidx");
            if (Flags & CF_TEST) {
                g_test (Flags);
            }
            break;

        default:
            typeerror (Flags);

    }
}



void g_leasp (int Offs)
/* Fetch the address of the specified symbol into the primary register */
{
    if (Target == TGT_UCGS) {
        /* The frame is emulated: the address of a slot is the SSP cell
        ** pair plus the offset, and the high word carries the stack bank
        ** so the result is a fully extended 32 bit pointer.
        */
        Offs -= StackPtr;
        AddCodeLine ("lda $E4");
        AddCodeLine ("clc");
        AddCodeLine ("adc #$%04X", (unsigned) (Offs & 0xFFFF));
        AddCodeLine ("sta $EE");
        AddCodeLine ("lda $E6");
        AddCodeLine ("adc #$0000");
        AddCodeLine ("tax");
        AddCodeLine ("lda $EE");
        return;
    }
    if (CPU == CPU_65816) {
        /* The frame is the hardware stack, so the address is S relative.
        ** The slot for Offs is addressed by the compiler as
        ** (Offs - StackPtr + 1),s, which is the same position in S.
        */
        Offs -= StackPtr;
        AddCodeLine ("tsx");
        AddCodeLine ("txa");
        AddCodeLine ("clc");
        AddCodeLine ("adc #$%04X", (unsigned short) (Offs + 1));
        return;
    }

    unsigned char Lo, Hi;

    /* Calculate the offset relative to sp */
    Offs -= StackPtr;

    /* Get low and high byte */
    Lo = (unsigned char) Offs;
    Hi = (unsigned char) (Offs >> 8);

    /* Generate code */
    if (Lo == 0) {
        if (Hi <= 3) {
            AddCodeLine ("lda sp");
            AddCodeLine ("ldx sp+1");
            while (Hi--) {
                AddCodeLine ("inx");
            }
        } else {
            AddCodeLine ("lda sp+1");
            AddCodeLine ("clc");
            AddCodeLine ("adc #$%02X", Hi);
            AddCodeLine ("tax");
            AddCodeLine ("lda sp");
        }
    } else if (Hi == 0) {
        /* 8 bit offset */
        if (IS_Get (&CodeSizeFactor) < 200) {
            /* 8 bit offset with subroutine call */
            AddCodeLine ("lda #$%02X", Lo);
            AddCodeLine ("jsr leaa0sp");
        } else {
            /* 8 bit offset inlined */
            unsigned L = GetLocalLabel ();
            AddCodeLine ("lda sp");
            AddCodeLine ("ldx sp+1");
            AddCodeLine ("clc");
            AddCodeLine ("adc #$%02X", Lo);
            AddCodeLine ("bcc %s", LocalLabelName (L));
            AddCodeLine ("inx");
            g_defcodelabel (L);
        }
    } else if (IS_Get (&CodeSizeFactor) < 170) {
        /* Full 16 bit offset with subroutine call */
        AddCodeLine ("lda #$%02X", Lo);
        AddCodeLine ("ldx #$%02X", Hi);
        AddCodeLine ("jsr leaaxsp");
    } else {
        /* Full 16 bit offset inlined */
        AddCodeLine ("lda sp");
        AddCodeLine ("clc");
        AddCodeLine ("adc #$%02X", Lo);
        AddCodeLine ("pha");
        AddCodeLine ("lda sp+1");
        AddCodeLine ("adc #$%02X", Hi);
        AddCodeLine ("tax");
        AddCodeLine ("pla");
    }
}



void g_leavariadic (int Offs)
/* Fetch the address of a parameter in a variadic function into the primary
** register
*/
{
    if (CPU == CPU_65816) {
        /* The parser rejects variadic functions on this target */
        Internal ("Variadic functions are not supported on this target");
        return;
    }

    unsigned ArgSizeOffs;

    /* Calculate the offset relative to sp */
    Offs -= StackPtr;

    /* Get the offset of the parameter which is stored at sp+0 on function
    ** entry and check if this offset is reachable with a byte offset.
    */
    CHECK (StackPtr <= 0);
    ArgSizeOffs = -StackPtr;
    CheckLocalOffs (ArgSizeOffs);

    /* Get the size of all parameters. */
    AddCodeLine ("ldy #$%02X", ArgSizeOffs);
    AddCodeLine ("lda (sp),y");

    /* Add the value of the stackpointer */
    if (IS_Get (&CodeSizeFactor) > 250) {
        unsigned L = GetLocalLabel();
        AddCodeLine ("ldx sp+1");
        AddCodeLine ("clc");
        AddCodeLine ("adc sp");
        AddCodeLine ("bcc %s", LocalLabelName (L));
        AddCodeLine ("inx");
        g_defcodelabel (L);
    } else {
        AddCodeLine ("ldx #$00");
        AddCodeLine ("jsr leaaxsp");
    }

    /* Add the offset to the primary */
    if (Offs > 0) {
        g_inc (CF_INT | CF_CONST, Offs);
    } else if (Offs < 0) {
        g_dec (CF_INT | CF_CONST, -Offs);
    }
}



/*****************************************************************************/
/*                             Store into memory                             */
/*****************************************************************************/



void g_putstatic (unsigned flags, uintptr_t label, long offs)
/* Store the primary register into the specified static memory cell */
{
    /* Create the correct label name */
    const char* lbuf = GetLabelName (flags, label, offs);

    /* Check the size and generate the correct store operation */
    switch (flags & CF_TYPEMASK) {

        case CF_CHAR:
            if (Target == TGT_UCGS) {
                /* $87 stores a full word: merge the byte into the aligned
                ** word so the neighbouring object survives the store.
                */
                unsigned int Lo = GetLocalLabel ();
                unsigned int Ld = GetLocalLabel ();
                /* Stash the byte value before the pointer setup clobbers
                ** A: the merge below reads it back from $EE.
                */
                AddCodeLine ("and #$00FF");
                AddCodeLine ("sta $EE");
                UCGS_StaticCell (lbuf, flags, label, offs);
                AddCodeLine ("lda $EA");
                AddCodeLine ("lsr a");
                AddCodeLine ("bcs %s", LocalLabelName (Lo));
                AddCodeLine ("lda $EA");  /* lsr shifted A: reload address */
                AddCodeLine ("and #$FFFE");
                AddCodeLine ("sta $EA");
                AddCodeLine ("jsr __ldcell");
                AddCodeLine ("and #$FF00");
                AddCodeLine ("ora $EE");
                AddCodeLine ("jmp %s", LocalLabelName (Ld));
                g_defcodelabel (Lo);
                AddCodeLine ("lda $EE");
                AddCodeLine ("asl a");
                AddCodeLine ("asl a");
                AddCodeLine ("asl a");
                AddCodeLine ("asl a");
                AddCodeLine ("asl a");
                AddCodeLine ("asl a");
                AddCodeLine ("asl a");
                AddCodeLine ("asl a");
                AddCodeLine ("sta $F6");
                AddCodeLine ("lda $EA");
                AddCodeLine ("and #$FFFE");
                AddCodeLine ("sta $EA");
                AddCodeLine ("jsr __ldcell");
                AddCodeLine ("and #$00FF");
                AddCodeLine ("ora $F6");
                g_defcodelabel (Ld);
                AddCodeLine ("jsr __stcell");
                AddCodeLine ("lda $EE");   /* primary survives the store */
                break;
            }
            if (CPU == CPU_65816) {
                /* 8-bit store, this is important for hardware io */
                AddCodeLine("sep #$20");
                AddTextLine("\t.A8");
                AddCodeLine("sta %s", lbuf);
                AddTextLine("\t.A16");
                AddCodeLine("rep #$20");
                break;
            }

            AddCodeLine ("sta %s", lbuf);
            break;

        case CF_SHORT:
            if (Target == TGT_UCGS) {
                /* Halfword store through the cell: exactly the two
                ** bytes of the short change, the neighbour keeps its
                ** own half, and the primary survives as every store
                ** contract demands.
                */
                AddCodeLine ("sta $EE");
                UCGS_StaticCell (lbuf, flags, label, offs);
                AddCodeLine ("lda $EE");
                AddCodeLine ("jsr __stcell");
                AddCodeLine ("lda $EE");   /* primary survives the store */
                break;
            }
            typeerror (flags);
            break;

        case CF_INT:
            if (Target == TGT_UCGS) {
                /* int statics are 4 bytes wide: low half at the
                ** label, high half at label+2 (mirrors the long arm).
                */
                AddCodeLine ("stx $F0");
                AddCodeLine ("sta $EE");
                UCGS_StaticCell (lbuf, flags, label, offs);
                AddCodeLine ("lda $EE");
                AddCodeLine ("jsr __stcell");
                AddCodeLine ("lda #%s+2", lbuf);
                AddCodeLine ("sta $EA");
                AddCodeLine ("lda $F0");
                AddCodeLine ("jsr __stcell");
                AddCodeLine ("lda $EE");   /* primary survives the store */
                break;
            }
            if (CPU == CPU_65816) {
                AddCodeLine("sta %s", lbuf);
                break;
            }

            AddCodeLine ("sta %s", lbuf);
            AddCodeLine ("stx %s+1", lbuf);
            break;

        case CF_LONG:
            if (Target == TGT_UCGS) {
                AddCodeLine ("stx $F0");
                AddCodeLine ("sta $EE");
                UCGS_StaticCell (lbuf, flags, label, offs);
                AddCodeLine ("lda $EE");
                AddCodeLine ("jsr __stcell");
                AddCodeLine ("lda #%s+2", lbuf);
                AddCodeLine ("sta $EA");
                AddCodeLine ("lda $F0");
                AddCodeLine ("jsr __stcell");
                AddCodeLine ("lda $EE");   /* primary survives the store */
                break;
            }
            if (CPU == CPU_65816) {
                /* Long = 2 words: low at +0, high at +2 (NOT +1!) */
                AddCodeLine("sta %s", lbuf);
                AddCodeLine("stx %s+2", lbuf);
                break;
            }

            AddCodeLine ("sta %s", lbuf);
            AddCodeLine ("stx %s+1", lbuf);
            AddCodeLine ("ldy sreg");
            AddCodeLine ("sty %s+2", lbuf);
            AddCodeLine ("ldy sreg+1");
            AddCodeLine ("sty %s+3", lbuf);
            break;

        default:
            typeerror (flags);

    }
}



void g_putlocal (unsigned Flags, int Offs, long Val)
/* Put data into local object. */
{
    Offs -= StackPtr;
    CheckLocalOffs (Offs);
    switch (Flags & CF_TYPEMASK) {

        case CF_CHAR:
            if (Target == TGT_UCGS) {
                /* A char is a one-byte object: $87 stores a full
                ** halfword, so a raw StA of the zero-extended value
                ** would overwrite the neighbouring half of the covering
                ** aligned halfword with zero — array elements share the
                ** word. Park the zero-extended byte and merge it into
                ** its own lane with UCGS_CharSt, the same contract as
                ** the g_putind CF_CHAR arm. Reload A with the clean
                ** byte afterwards: CharSt leaves the merged halfword
                ** in A and retargets the cell on the odd path, while
                ** g_test tails rely on the low half surviving here. The
                ** load side extends signed chars when the context
                ** demands it.
                */
                if (Flags & CF_CONST) {
                    AddCodeLine ("lda #$%04X", (unsigned) (Val & 0xFF));
                }
                AddCodeLine ("and #$00FF");
                AddCodeLine ("sta $EE");
                UCGS_Stage (Offs);
                UCGS_CharSt ();
                AddCodeLine ("lda $EE");
                break;
            }
            if (CPU == CPU_65816) {
                /* 8-bit accumulator */
                AddCodeLine("sep #$20");
                AddTextLine("\t.A8");
                if (Flags & CF_CONST) {
                    AddCodeLine("lda #%02x", (uint8_t)Val);
                }
                AddCodeLine("sta $%02x,s", Offs + 1);
                AddTextLine("\t.A16");
                AddCodeLine("rep #$20");
                break;
            }

            if (Flags & CF_CONST) {
                AddCodeLine ("lda #$%02X", (unsigned char) Val);
            }
            AddCodeLine ("ldy #$%02X", Offs);
            AddCodeLine ("sta (sp),y");
            break;

        case CF_SHORT:
            if (Target == TGT_UCGS) {
                /* 2 byte slot: the low halfword of the primary is the
                ** whole value; the extension in X is rederived by the
                ** load arms, so storing the halfword is enough.
                */
                if (Flags & CF_CONST) {
                    AddCodeLine ("lda #$%04X", (unsigned) Val & 0xFFFF);
                }
                UCGS_StA (Offs);
                break;
            }
            typeerror (Flags);
            break;

        case CF_INT:
            if (Target == TGT_UCGS) {
                /* 4 byte slot: both halves travel through the staging
                ** cell, the high word at Offs + 2 (X carries it, with
                ** the extension, for computed values).
                */
                if (Flags & CF_CONST) {
                    AddCodeLine ("lda #$%04X", (unsigned) Val & 0xFFFF);
                    UCGS_StA (Offs);
                    AddCodeLine ("ldx #$%04X", ((unsigned) (Val >> 16)) & 0xFFFF);
                    UCGS_StX (Offs + 2);
                } else {
                    UCGS_StA (Offs);
                    UCGS_StX (Offs + 2);
                }
                break;
            }
            if (CPU == CPU_65816) {
                if (Flags & CF_CONST) {
                    /* load into A */
                    g_getimmed(Flags, Val, 0);
                }
                AddCodeLine("sta $%02x,s", Offs + 1);
                break;
            }

            if (Flags & CF_CONST) {
                AddCodeLine ("ldy #$%02X", Offs+1);
                AddCodeLine ("lda #$%02X", (unsigned char) (Val >> 8));
                AddCodeLine ("sta (sp),y");
                if ((Flags & CF_NOKEEP) == 0) {
                    /* Place high byte into X */
                    AddCodeLine ("tax");
                }
                if ((Val & 0xFF) == Offs+1) {
                    /* The value we need is already in Y */
                    AddCodeLine ("tya");
                    AddCodeLine ("dey");
                } else {
                    AddCodeLine ("dey");
                    AddCodeLine ("lda #$%02X", (unsigned char) Val);
                }
                AddCodeLine ("sta (sp),y");
            } else {
                AddCodeLine ("ldy #$%02X", Offs);
                if ((Flags & CF_NOKEEP) == 0 || IS_Get (&CodeSizeFactor) < 160) {
                    AddCodeLine ("jsr staxysp");
                } else {
                    AddCodeLine ("sta (sp),y");
                    AddCodeLine ("iny");
                    AddCodeLine ("txa");
                    AddCodeLine ("sta (sp),y");
                }
            }
            break;

        case CF_LONG:
            if (Target == TGT_UCGS) {
                if (Flags & CF_CONST) {
                    g_getimmed (Flags, Val, 0);
                }
                UCGS_StA (Offs);
                UCGS_StX (Offs + 2);
                break;
            }

            if (Flags & CF_CONST) {
                g_getimmed (Flags, Val, 0);
            }

            if (CPU == CPU_65816) {
                /* Store the low word directly from A, then move X to A
                ** with txa and store the high word. Pushing A aside with
                ** pha/pla instead would shift the hardware stack between
                ** the two stack-relative operands, which forces a fake
                ** operand offset (the old Offs+5 with a load-bearing
                ** pha/pla pair): as soon as a peep pass removes that
                ** "no-op" pair, the store lands in a neighbouring slot.
                ** Reload A from the slot just written instead, so the
                ** stack never moves and both operands stay honest.
                */
                AddCodeLine("sta $%02x,s", Offs + 1);
                AddCodeLine("txa");
                AddCodeLine("sta $%02x,s", Offs + 3);
                AddCodeLine("lda $%02x,s", Offs + 1);
                break;
            }

            AddCodeLine ("ldy #$%02X", Offs);
            AddCodeLine ("jsr steaxysp");
            break;

        default:
            typeerror (Flags);

    }
}



void g_putind (unsigned Flags, unsigned Offs)
/* Store the specified object type in the primary register at the address
** on the top of the stack
*/
{
    if (Target == TGT_UCGS) {
        /* The value is in the primary; the pointer was pushed as a
        ** 4 byte slot by the g_push arm and now lives at [SSP]. Stash
        ** the value, read the pointer into the cell (folding Offs), then
        ** write the value at the target and free the slot.
        */
        AddCodeLine ("sta $F6");
        AddCodeLine ("stx $F8");
        UCGS_Stage (0);
        AddCodeLine ("jsr __ldcell");
        AddCodeLine ("sta $EE");
        UCGS_Stage (2);
        AddCodeLine ("jsr __ldcell");
        AddCodeLine ("sta $F0");
        AddCodeLine ("lda $EE");
        AddCodeLine ("clc");
        AddCodeLine ("adc #$%04X", (unsigned short) Offs);
        AddCodeLine ("sta $EE");
        AddCodeLine ("lda $F0");
        AddCodeLine ("adc #$0000");
        AddCodeLine ("tax");
        AddCodeLine ("lda $EE");
        AddCodeLine ("sta $EA");
        AddCodeLine ("txa");
        AddCodeLine ("sta $EC");
        switch (Flags & CF_TYPEMASK) {

            case CF_CHAR:
                AddCodeLine ("lda $F6");
                AddCodeLine ("sta $EE");
                UCGS_CharSt ();
                /* CharSt reads the byte from $EE and clobbers A, X and
                ** $F6 on the odd path: reload the primary from $EE and
                ** the high extension from its $F8 stash.
                */
                AddCodeLine ("ldx $F8");
                AddCodeLine ("lda $EE");
                break;

            case CF_SHORT:
                /* A short owns the two bytes at the cell: one halfword
                ** store, and whatever shares the word stays untouched.
                */
                AddCodeLine ("lda $F6");
                AddCodeLine ("jsr __stcell");
                /* Staging the pointer clobbered A and X: reload both. */
                AddCodeLine ("ldx $F8");
                AddCodeLine ("lda $F6");
                break;

            case CF_INT:
            case CF_LONG:
                AddCodeLine ("lda $F6");
                AddCodeLine ("jsr __stcell");
                AddCodeLine ("lda $EA");
                AddCodeLine ("clc");
                AddCodeLine ("adc #$0002");
                AddCodeLine ("sta $EA");
                AddCodeLine ("lda $F8");
                AddCodeLine ("jsr __stcell");
                /* Staging the pointer clobbered A and X: reload both. */
                AddCodeLine ("ldx $F8");
                AddCodeLine ("lda $F6");
                break;

            default:
                typeerror (Flags);
        }
        UCGS_AddSSP (sizeofarg (CFIntVal ()));
        pop (CFIntVal ());
        return;
    }

    if (CPU == CPU_65816) {
        /* The pointer sits in the two bytes at the top of the hardware
        ** stack, so ($1,s),y addresses target + y. With A16 a plain sta
        ** stores two bytes at once, so each size needs its own width:
        ** chars drop to 8-bit mode for exactly one instruction, ints are
        ** a single full-word store, and longs are two words, low (A) at
        ** +0 and high (X) at +2. Beware: iny steps a single byte, so a
        ** word step needs it twice.
        */
        AddCodeLine("ldy #$%04X", Offs);
        switch (Flags & CF_TYPEMASK) {
            case CF_CHAR:
                AddCodeLine("sep #$20");
                AddCodeLine("sta ($1,s),y");
                AddCodeLine("rep #$30");
                break;
            case CF_INT:
                AddCodeLine("sta ($1,s),y");
                break;
            case CF_LONG:
                AddCodeLine("sta ($1,s),y");
                AddCodeLine("iny");
                AddCodeLine("iny");
                AddCodeLine("txa");
                AddCodeLine("sta ($1,s),y");
                break;
            default:
                typeerror(Flags);
        }

        /* fixup stack */
        AddCodeLine("ply");
        pop (CFIntVal ());

        return;
    }

    /* We can handle offsets below $100 directly, larger offsets must be added
    ** to the address. Since a/x is in use, best code is achieved by adding
    ** just the high byte. Be sure to check if the low byte will overflow while
    ** while storing.
    */
    if ((Offs & 0xFF) > 256 - sizeofarg (Flags | CF_FORCECHAR)) {

        /* Overflow - we need to add the low byte also */
        AddCodeLine ("ldy #$00");
        AddCodeLine ("clc");
        AddCodeLine ("pha");
        AddCodeLine ("lda #$%02X", Offs & 0xFF);
        AddCodeLine ("adc (sp),y");
        AddCodeLine ("sta (sp),y");
        AddCodeLine ("iny");
        AddCodeLine ("lda #$%02X", (Offs >> 8) & 0xFF);
        AddCodeLine ("adc (sp),y");
        AddCodeLine ("sta (sp),y");
        AddCodeLine ("pla");

        /* Complete address is on stack, new offset is zero */
        Offs = 0;

    } else if ((Offs & 0xFF00) != 0) {

        /* We can just add the high byte */
        AddCodeLine ("ldy #$01");
        AddCodeLine ("clc");
        AddCodeLine ("pha");
        AddCodeLine ("lda #$%02X", (Offs >> 8) & 0xFF);
        AddCodeLine ("adc (sp),y");
        AddCodeLine ("sta (sp),y");
        AddCodeLine ("pla");

        /* Offset is now just the low byte */
        Offs &= 0x00FF;
    }

    /* Check the size and determine operation */
    AddCodeLine ("ldy #$%02X", Offs);
    switch (Flags & CF_TYPEMASK) {

        case CF_CHAR:
            AddCodeLine ("jsr staspidx");
            break;

        case CF_INT:
            AddCodeLine ("jsr staxspidx");
            break;

        case CF_LONG:
            AddCodeLine ("jsr steaxspidx");
            break;

        default:
            typeerror (Flags);

    }

    /* Pop the argument which is always a pointer */
    pop (CFIntVal ());
}



/*****************************************************************************/
/*                    type conversion and similiar stuff                     */
/*****************************************************************************/



void g_toslong (unsigned flags)
/* Make sure, the value on TOS is a long. Convert if necessary */
{
    if (Target == TGT_UCGS) {
        /* Frozen slots already store sign or zero extended values
        ** across four bytes, so every narrow type on the stack sits in
        ** long form; there is nothing to widen and no bookkeeping to
        ** change. The 816 path below replays hardware stack traffic
        ** and would corrupt the software frame and the call pointer.
        */
        return;
    }
    if (CPU == CPU_65816) {
        /* The value on TOS is a 16 bit word at $1,s. Push one more word
        ** with the sign/zero extension; the long then occupies the four
        ** bytes $1,s up to $4,s with its low word first.
        */
        switch (flags & CF_TYPEMASK) {

            case CF_CHAR:
            case CF_INT:
                /* Absorb the int slot and rebuild it in place as a long,
                ** so the net stack effect is exactly one word. Save the
                ** primary register first: it holds the other operand for
                ** the binary operations that call this. The stage slot
                ** $00E6 holds the int value while the extension word is
                ** built; the extension is pushed first so the low word
                ** ends up at $1,s and the high word at $3,s.
                */
                AddCodeLine ("sta $00E2");
                AddCodeLine ("stx $00E4");
                AddCodeLine ("pla");
                AddCodeLine ("sta $00E6");
                if ((flags & CF_UNSIGNED) == 0) {
                    /* Build the sign extension: C gets bit 15 of the
                    ** word, SBC maps it onto $0000/$FFFF and EOR flips
                    ** it to the final $FFFF/$0000 extension word.
                    */
                    AddCodeLine ("asl a");
                    AddCodeLine ("lda #$0000");
                    AddCodeLine ("sbc #$0000");
                    AddCodeLine ("eor #$FFFF");
                } else {
                    /* Zero extension */
                    AddCodeLine ("lda #$0000");
                }
                AddCodeLine ("pha");
                AddCodeLine ("lda $00E6");
                AddCodeLine ("pha");
                AddCodeLine ("lda $00E2");
                AddCodeLine ("ldx $00E4");
                push (CF_INT);
                break;

            case CF_LONG:
                break;

            default:
                typeerror (flags);
        }
        return;
    }

    switch (flags & CF_TYPEMASK) {

        case CF_CHAR:
        case CF_INT:
            if (flags & CF_UNSIGNED) {
                AddCodeLine ("jsr tosulong");
            } else {
                AddCodeLine ("jsr toslong");
            }
            push (CF_INT);
            break;

        case CF_LONG:
            break;

        default:
            typeerror (flags);
    }
}



void g_tosint (unsigned flags)
/* Make sure, the value on TOS is an int. Convert if necessary */
{
    if (Target == TGT_UCGS) {
        /* Slots are four bytes holding fully extended values, which
        ** are already valid ints on this target.
        */
        return;
    }
    if (CPU == CPU_65816) {
        /* Drop the high word of the long on TOS and hand the low word
        ** to the primary register.
        */
        switch (flags & CF_TYPEMASK) {

            case CF_CHAR:
            case CF_INT:
                break;

            case CF_LONG:
                AddCodeLine ("lda $1,s");
                AddCodeLine ("ply");
                pop (CF_INT);
                break;

            default:
                typeerror (flags);
        }
        return;
    }

    switch (flags & CF_TYPEMASK) {

        case CF_CHAR:
        case CF_INT:
            break;

        case CF_LONG:
            AddCodeLine ("jsr tosint");
            pop (CF_INT);
            break;

        default:
            typeerror (flags);
    }
}



static void g_regchar (unsigned Flags)
/* Make sure, the value in the primary register is in the range of char. Truncate if necessary */
{
    if (Target == TGT_UCGS) {
        /* Truncation has to fold the full 32 bit primary: cut the value
        ** down to a single byte and then spread the sign or zero byte
        ** over both halves, because the invariant requires X to mirror
        ** the extension of A. Direct page memory operands replace the
        ** immediate forms of and, which this core has not been seen to
        ** encode, and the mask runs through the same stash cell.
        */
        AddCodeLine ("sta $EE");
        AddCodeLine ("lda #$00FF");
        AddCodeLine ("and $EE");
        if (Flags & CF_UNSIGNED) {
            AddCodeLine ("ldx #$0000");
        } else {
            /* A compare with #$0080 leaves carry set for bytes >= $80,
            ** i.e. exactly the negative chars. The sbb mask trick would
            ** invert that carry and strip the sign instead of spreading
            ** it, so the spread goes through an explicit branch.
            */
            unsigned int LPos = GetLocalLabel ();
            unsigned int LMerge = GetLocalLabel ();
            AddCodeLine ("sta $EE");
            AddCodeLine ("cmp #$0080");
            AddCodeLine ("bcc %s", LocalLabelName (LPos));
            AddCodeLine ("lda #$FFFF");
            AddCodeLine ("sta $F0");
            AddCodeLine ("jmp %s", LocalLabelName (LMerge));
            g_defcodelabel (LPos);
            AddCodeLine ("lda #$0000");
            AddCodeLine ("sta $F0");
            g_defcodelabel (LMerge);
            AddCodeLine ("lda #$FF00");
            AddCodeLine ("and $F0");
            AddCodeLine ("ora $EE");
            AddCodeLine ("ldx $F0");
        }
        return;
    }
    if (CPU == CPU_65816) {
        unsigned int l = GetLocalLabel();
        AddCodeLine("and #$00FF"); /* truncate to the char value */
        if ((Flags & CF_UNSIGNED) == 0) {
            /* Values >= 0x80 are negative chars: subtract 256. C is set
            ** by the compare, so the subtract needs no extra adjust.
            */
            AddCodeLine("cmp #$0080");
            AddCodeLine("bcc %s", LocalLabelName (l));
            AddCodeLine("sbc #$0100");
            g_defcodelabel(l);
        }

        return;
    }

    unsigned L;

    AddCodeLine ("ldx #$00");

    if ((Flags & CF_UNSIGNED) == 0) {
        /* Sign extend */
        L = GetLocalLabel();
        AddCodeLine ("cmp #$80");
        AddCodeLine ("bcc %s", LocalLabelName (L));
        AddCodeLine ("dex");
        g_defcodelabel (L);
    }
}



static void g_regshort (unsigned Flags)
/* Make sure, the value in the primary register is in the range of a
** short. Truncate if necessary. CF_SHORT is a ucgs-only code: there a
** short owns exactly two bytes, so the low halfword of A is the value
** and X takes the matching sign or zero extension of that halfword.
*/
{
    if (Target == TGT_UCGS) {
        UCGS_MirrorX (Flags);
        return;
    }
    typeerror (Flags);
}



void g_regint (unsigned Flags)
/* Make sure, the value in the primary register an int. Convert if necessary */
{
    if (Target == TGT_UCGS) {
        /* Integers are four bytes wide, so the primary register is
        ** already an int and truncation would be wrong.
        */
        return;
    }
    switch (Flags & CF_TYPEMASK) {

        case CF_CHAR:
            if (Flags & CF_FORCECHAR) {
                /* Conversion is from char */
                g_regchar (Flags);
            }
            /* FALLTHROUGH */

        case CF_INT:
        case CF_LONG:
            break;

        default:
            typeerror (Flags);
    }
}



void g_reglong (unsigned Flags)
/* Make sure, the value in the primary register a long. Convert if necessary */
{
    if (Target == TGT_UCGS) {
        /* The primary register carries the 32 bit form: low half in A,
        ** sign or zero extension replicated in X. Narrow values keep
        ** that invariant through every load and g_regchar pass.
        */
        return;
    }
    if (CPU == CPU_65816) {
        /* A holds the low word and stays untouched; X receives the
        ** sign/zero extension into the high word.
        */
        switch (Flags & CF_TYPEMASK) {

            case CF_CHAR:
                if ((Flags & CF_FORCECHAR) != 0) {
                    if ((Flags & CF_UNSIGNED) == 0) {
                        /* Normalize the char first, the extension test
                        ** below works on bit 15 of the normalized value.
                        */
                        g_regchar (Flags);
                    }
                }
                /* FALL THROUGH */

            case CF_INT:
                if (Flags & CF_UNSIGNED) {
                    AddCodeLine ("ldx #$0000");
                } else {
                    /* BIT #imm sets Z from A AND imm without touching A:
                    ** branch when bit 15 is clear. (BIT takes N from the
                    ** immediate, so BPL/BMI cannot be used after it.)
                    */
                    unsigned L = GetLocalLabel ();
                    AddCodeLine ("ldx #$0000");
                    AddCodeLine ("bit #$8000");
                    AddCodeLine ("beq %s", LocalLabelName (L));
                    AddCodeLine ("ldx #$FFFF");
                    g_defcodelabel (L);
                }
                break;

            case CF_LONG:
                break;

            default:
                typeerror (Flags);
        }
        return;
    }

    switch (Flags & CF_TYPEMASK) {

        case CF_CHAR:
            if (Flags & CF_FORCECHAR) {
                /* Conversion is from char */
                if (Flags & CF_UNSIGNED) {
                    if (IS_Get (&CodeSizeFactor) >= 200) {
                        AddCodeLine ("ldx #$00");
                        AddCodeLine ("stx sreg");
                        AddCodeLine ("stx sreg+1");
                    } else {
                        AddCodeLine ("jsr aulong");
                    }
                } else {
                    if (IS_Get (&CodeSizeFactor) >= 366) {
                        g_regchar (Flags);
                        AddCodeLine ("stx sreg");
                        AddCodeLine ("stx sreg+1");
                    } else {
                        AddCodeLine ("jsr along");
                    }
                }
            }
            /* FALLTHROUGH */

        case CF_INT:
            if (Flags & CF_UNSIGNED) {
                if (IS_Get (&CodeSizeFactor) >= 200) {
                    AddCodeLine ("ldy #$00");
                    AddCodeLine ("sty sreg");
                    AddCodeLine ("sty sreg+1");
                } else {
                    AddCodeLine ("jsr axulong");
                }
            } else {
                AddCodeLine ("jsr axlong");
            }
            break;

        case CF_LONG:
            break;

        default:
            typeerror (Flags);
    }
}



unsigned g_typeadjust (unsigned lhs, unsigned rhs)
/* Adjust the integer operands before doing a binary operation. lhs is a flags
** value, that corresponds to the value on TOS, rhs corresponds to the value
** in (e)ax. The return value is the the flags value for the resulting type.
*/
{
    unsigned ltype, rtype;
    unsigned result;

    /* Get the type spec from the flags */
    ltype = lhs & CF_TYPEMASK;
    rtype = rhs & CF_TYPEMASK;

    /* Check if a conversion is needed */
    if (ltype == CF_LONG && rtype != CF_LONG && (rhs & CF_CONST) == 0) {
        /* We must promote the primary register to long */
        g_reglong (rhs);
        /* Get the new rhs type */
        rhs = (rhs & ~CF_TYPEMASK) | CF_LONG;
        rtype = CF_LONG;
    } else if (ltype != CF_LONG && (lhs & CF_CONST) == 0 && rtype == CF_LONG) {
        /* We must promote the lhs to long */
        if (lhs & CF_REG) {
            g_reglong (lhs);
        } else {
            g_toslong (lhs);
        }
        /* Get the new rhs type */
        lhs = (lhs & ~CF_TYPEMASK) | CF_LONG;
        ltype = CF_LONG;
    }

    /* Determine the result type for the operation:
    **  - The result is const if both operands are const.
    **  - The result is unsigned if one of the operands is unsigned.
    **  - The result is long if one of the operands is long.
    **  - Otherwise the result is int sized.
    */
    result = (lhs & CF_CONST) & (rhs & CF_CONST);
    result |= (lhs & CF_UNSIGNED) | (rhs & CF_UNSIGNED);
    if (rtype == CF_LONG || ltype == CF_LONG) {
        result |= CF_LONG;
    } else {
        result |= CFIntVal ();
    }
    return result;
}



unsigned g_typecast (unsigned lhs, unsigned rhs)
/* Cast the value in the primary register to the operand size that is flagged
** by the lhs value. Return the result value.
*/
{
    /* Check if a conversion is needed */
    if ((rhs & CF_CONST) == 0) {
        switch (lhs & CF_TYPEMASK) {

            case CF_LONG:
                /* We must promote the primary register to long */
                g_reglong (rhs);
                break;

            case CF_INT:
                /* We must promote the primary register to int */
                g_regint (rhs);
                break;

            case CF_SHORT:
                /* We must truncate the primary register to short */
                g_regshort (lhs);
                break;

            case CF_CHAR:
                /* We must truncate the primary register to char */
                g_regchar (lhs);
                break;

            default:
                typeerror (lhs);
        }
    }

    /* Do not need any other action. If the left type is int, and the primary
    ** register is long, it will be automagically truncated. If the right hand
    ** side is const, it is not located in the primary register and handled by
    ** the expression parser code.
    */

    /* Result is const if the right hand side was const */
    lhs |= (rhs & CF_CONST);

    /* The resulting type is that of the left hand side (that's why you called
    ** this function :-)
    */
    return lhs;
}



void g_scale (unsigned flags, long val)
/* Scale the value in the primary register by the given value. If val is positive,
** scale up, is val is negative, scale down. This function is used to scale
** the operands or results of pointer arithmetic by the size of the type, the
** pointer points to.
*/
{
    if (Target == TGT_UCGS) {
        /* The primary is a full 32 bit value spread over A and X, so a
        ** scaling shift has to fold the two halves through the direct
        ** page stash cells; this core knows no rol x or ror x.
        */
        if (val > 1L) {
            if ((val & (val - 1)) != 0) {
                Error ("Scaling pointer arithmetic by %ld is not supported "
                       "on this target", val);
                return;
            }
            unsigned Shifts = 0;
            long v = val;
            while ((v >>= 1) != 0) {
                ++Shifts;
            }
            while (Shifts--) {
                AddCodeLine ("asl a");
                AddCodeLine ("sta $EE");
                AddCodeLine ("txa");
                AddCodeLine ("rol a");
                AddCodeLine ("tax");
                AddCodeLine ("lda $EE");
            }
        } else if (val < -1L) {
            if ((val & (val - 1)) != 0) {
                Error ("Scaling pointer arithmetic by %ld is not supported "
                       "on this target", val);
                return;
            }
            unsigned Shifts = 0;
            long v = -val;
            while ((v >>= 1) != 0) {
                ++Shifts;
            }
            if ((flags & CF_UNSIGNED) == 0) {
                /* Arithmetic shift: each bit reseeds the sign mask from
                ** X, then hands X's outgoing bit to the low half via
                ** the carry, which ora and lda keep alive.
                */
                while (Shifts--) {
                    AddCodeLine ("sta $EE");
                    AddCodeLine ("txa");
                    AddCodeLine ("asl a");
                    AddCodeLine ("lda #$0000");
                    AddCodeLine ("ror a");
                    AddCodeLine ("sta $F0");
                    AddCodeLine ("txa");
                    AddCodeLine ("lsr a");
                    AddCodeLine ("ora $F0");
                    AddCodeLine ("tax");
                    AddCodeLine ("lda $EE");
                    AddCodeLine ("ror a");
                }
            } else {
                while (Shifts--) {
                    AddCodeLine ("sta $EE");
                    AddCodeLine ("txa");
                    AddCodeLine ("lsr a");
                    AddCodeLine ("tax");
                    AddCodeLine ("lda $EE");
                    AddCodeLine ("ror a");
                }
            }
        }
        return;
    }
    if (CPU == CPU_65816) {
        /* The primary is A = low word, X = high word for long, A only for
        ** int. Positive val scales up (multiply), negative val scales down
        ** (divide, only exact powers of two are supported).
        */
        if (val > 1L) {

            if ((val & (val - 1)) == 0) {

                /* Multiply by a power of two: shift left */
                unsigned Shifts = 0;
                long v = val;
                while ((v >>= 1) != 0) {
                    ++Shifts;
                }
                if ((flags & CF_TYPEMASK) == CF_LONG) {
                    while (Shifts--) {
                        AddCodeLine ("asl a");
                        AddCodeLine ("rol x");
                    }
                } else {
                    while (Shifts--) {
                        AddCodeLine ("asl a");
                    }
                }

            } else if ((flags & CF_TYPEMASK) == CF_LONG) {

                /* Multiply by an arbitrary small constant: push the value
                ** and add it val times. The result width wraps like the
                ** C operation does.
                */
                unsigned L = GetLocalLabel ();
                AddCodeLine ("phx");
                AddCodeLine ("pha");
                AddCodeLine ("lda #$0000");
                AddCodeLine ("tax");
                AddCodeLine ("ldy #$%02X", (unsigned) (val - 1));
                g_defcodelabel (L);
                AddCodeLine ("clc");
                AddCodeLine ("adc $1,s");
                AddCodeLine ("pha");
                AddCodeLine ("txa");
                AddCodeLine ("adc $5,s");        /* the pha moved the
                ** stacked value from $1,s/$3,s to $3,s/$5,s: add the
                ** high word, not the low word again. */
                AddCodeLine ("tax");
                AddCodeLine ("pla");
                AddCodeLine ("dey");
                AddCodeLine ("bpl %s", LocalLabelName (L));
                AddCodeLine ("ply");
                AddCodeLine ("ply");

            } else {

                /* Same for int sized values, one stack word */
                unsigned L = GetLocalLabel ();
                AddCodeLine ("pha");
                AddCodeLine ("lda #$0000");
                AddCodeLine ("ldy #$%02X", (unsigned) (val - 1));
                g_defcodelabel (L);
                AddCodeLine ("clc");
                AddCodeLine ("adc $1,s");
                AddCodeLine ("dey");
                AddCodeLine ("bpl %s", LocalLabelName (L));
                AddCodeLine ("ply");
            }

        } else if (val < -1L) {

            /* Scale down: division by shifting right. Only exact powers
            ** of two are possible from type sizes here.
            */
            if ((val & (val - 1)) != 0) {
                Error ("Scaling pointer arithmetic by %ld is not supported "
                       "on this target", val);
                return;
            }

            unsigned Shifts = 0;
            long v = -val;
            while ((v >>= 1) != 0) {
                ++Shifts;
            }
            unsigned Signed = ((flags & CF_UNSIGNED) == 0);

            if ((flags & CF_TYPEMASK) == CF_LONG) {
                unsigned L = GetLocalLabel ();
                if (Signed) {
                    /* Sign extension mask for the high word, kept in the
                    ** direct page scratch slot.
                    */
                    AddCodeLine ("pha");
                    AddCodeLine ("lda #$0000");
                    AddCodeLine ("sta $00E2");
                    AddCodeLine ("txa");
                    AddCodeLine ("bit #$8000");
                    AddCodeLine ("beq %s", LocalLabelName (L));
                    AddCodeLine ("lda #$8000");
                    AddCodeLine ("sta $00E2");
                    g_defcodelabel (L);
                    AddCodeLine ("pla");
                }
                L = GetLocalLabel ();
                AddCodeLine ("ldy #$%02X", Shifts - 1);
                g_defcodelabel (L);
                AddCodeLine ("lsr x");
                if (Signed) {
                    AddCodeLine ("txa");
                    AddCodeLine ("ora $00E2");
                    AddCodeLine ("tax");
                }
                AddCodeLine ("ror a");
                AddCodeLine ("dey");
                AddCodeLine ("bpl %s", LocalLabelName (L));

            } else if (Signed) {
                /* Sign extension mask for the word, kept in the direct
                ** page scratch slot. The value itself is staged in $00E4
                ** so that BIT can test it before it is reloaded.
                */
                unsigned L = GetLocalLabel ();
                unsigned L2 = GetLocalLabel ();
                AddCodeLine ("sta $00E4");
                AddCodeLine ("bit #$8000");
                AddCodeLine ("beq %s", LocalLabelName (L));
                AddCodeLine ("lda #$8000");
                AddCodeLine ("sta $00E2");
                AddCodeLine ("jmp %s", LocalLabelName (L2));
                g_defcodelabel (L);
                AddCodeLine ("lda #$0000");
                AddCodeLine ("sta $00E2");
                g_defcodelabel (L2);
                AddCodeLine ("lda $00E4");
                L = GetLocalLabel ();
                AddCodeLine ("ldy #$%02X", Shifts - 1);
                g_defcodelabel (L);
                AddCodeLine ("lsr a");
                AddCodeLine ("ora $00E2");
                AddCodeLine ("dey");
                AddCodeLine ("bpl %s", LocalLabelName (L));

            } else {
                while (Shifts--) {
                    AddCodeLine ("lsr a");
                }
            }

        }
        return;
    }

    int p2;

    /* Value may not be zero */
    if (val == 0) {
        Internal ("Data type has no size");
    } else if (val > 0) {

        /* Scale up */
        if ((p2 = PowerOf2 (val)) > 0 && p2 <= 4) {

            /* Factor is 2, 4, 8 and 16, use special function */
            switch (flags & CF_TYPEMASK) {

                case CF_CHAR:
                    if (flags & CF_FORCECHAR) {
                        while (p2--) {
                            AddCodeLine ("asl a");
                        }
                        break;
                    }
                    /* FALLTHROUGH */

                case CF_INT:
                    if (flags & CF_UNSIGNED) {
                        AddCodeLine ("jsr shlax%d", p2);
                    } else {
                        AddCodeLine ("jsr aslax%d", p2);
                    }
                    break;

                case CF_LONG:
                    if (flags & CF_UNSIGNED) {
                        AddCodeLine ("jsr shleax%d", p2);
                    } else {
                        AddCodeLine ("jsr asleax%d", p2);
                    }
                    break;

                default:
                    typeerror (flags);

            }

        } else if (val != 1) {

            /* Use a multiplication instead */
            g_mul (flags | CF_CONST, val);

        }

    } else {

        /* Scale down */
        val = -val;
        if ((p2 = PowerOf2 (val)) > 0 && p2 <= 4) {

            /* Factor is 2, 4, 8 and 16 use special function */
            switch (flags & CF_TYPEMASK) {

                case CF_CHAR:
                    if (flags & CF_FORCECHAR) {
                        if (flags & CF_UNSIGNED) {
                            while (p2--) {
                                AddCodeLine ("lsr a");
                            }
                            break;
                        } else if (p2 <= 2) {
                            AddCodeLine ("cmp #$80");
                            AddCodeLine ("ror a");
                            break;
                        }
                    }
                    /* FALLTHROUGH */

                case CF_INT:
                    if (flags & CF_UNSIGNED) {
                        AddCodeLine ("jsr lsrax%d", p2);
                    } else {
                        AddCodeLine ("jsr asrax%d", p2);
                    }
                    break;

                case CF_LONG:
                    if (flags & CF_UNSIGNED) {
                        AddCodeLine ("jsr lsreax%d", p2);
                    } else {
                        AddCodeLine ("jsr asreax%d", p2);
                    }
                    break;

                default:
                    typeerror (flags);

            }

        } else if (val != 1) {

            /* Use a division instead */
            g_div (flags | CF_CONST, val);

        }
    }
}



/*****************************************************************************/
/*              Adds and subs of variables fix a fixed address               */
/*****************************************************************************/



void g_addlocal (unsigned flags, int offs)
/* Add a local variable to ax */
{
    /* Correct the offset and check it */
    offs -= StackPtr;
    CheckLocalOffs (offs);

    if (Target == TGT_UCGS) {
        /* Software stack: the slot at SSP + offs holds a fully extended
        ** value. Spill the primary, load the slot through the cell helper
        ** and add it with direct-page arithmetic ($F6..$F9 are the scratch
        ** halfwords). CHAR slots are two bytes holding the full value, so
        ** char adds as one halfword; int and long slots are four bytes and
        ** add as two halfwords.
        */
        switch (flags & CF_TYPEMASK) {

            case CF_CHAR:
                AddCodeLine ("sta $F6");
                UCGS_LdA (offs);
                AddCodeLine ("clc");
                AddCodeLine ("adc $F6");
                g_regchar (flags);
                break;

            case CF_INT:
            case CF_LONG:
                AddCodeLine ("sta $F6");
                AddCodeLine ("stx $F8");
                UCGS_Stage (offs);
                AddCodeLine ("jsr __ldcell");
                AddCodeLine ("sta $EE");
                UCGS_Stage (offs + 2);
                AddCodeLine ("jsr __ldcell");
                AddCodeLine ("sta $F0");
                AddCodeLine ("lda $EE");
                AddCodeLine ("clc");
                AddCodeLine ("adc $F6");
                AddCodeLine ("sta $EE");
                AddCodeLine ("lda $F0");
                AddCodeLine ("adc $F8");
                AddCodeLine ("tax");
                AddCodeLine ("lda $EE");
                break;

            default:
                typeerror (flags);
        }
        return;
    }

    if (CPU == CPU_65816) {
        /* Local slots live on the hardware stack at (offs + 1),s. All
        ** char slots are two bytes wide and already sign/zero extended,
        ** so char and int add the same way.
        */
        switch (flags & CF_TYPEMASK) {

            case CF_CHAR:
            case CF_INT:
                AddCodeLine ("clc");
                AddCodeLine ("adc $%02X,s", offs + 1);
                break;

            case CF_LONG:
                /* Keep the low word result in DP scratch: pha would shift
                ** the stack frame, making the Offs + 3 operand point to
                ** the wrong slot while it is on the stack.
                */
                AddCodeLine ("clc");
                AddCodeLine ("adc $%02X,s", offs + 1);
                AddCodeLine ("sta $00E2");
                AddCodeLine ("txa");
                AddCodeLine ("adc $%02X,s", offs + 3);
                AddCodeLine ("tax");
                AddCodeLine ("lda $00E2");
                break;

            default:
                typeerror (flags);
        }
        return;
    }

    unsigned L;

    switch (flags & CF_TYPEMASK) {

        case CF_CHAR:
            L = GetLocalLabel();
            AddCodeLine ("ldy #$%02X", offs & 0xFF);
            AddCodeLine ("clc");
            AddCodeLine ("adc (sp),y");
            AddCodeLine ("bcc %s", LocalLabelName (L));
            AddCodeLine ("inx");
            g_defcodelabel (L);
            break;

        case CF_INT:
            AddCodeLine ("ldy #$%02X", offs & 0xFF);
            AddCodeLine ("clc");
            AddCodeLine ("adc (sp),y");
            AddCodeLine ("pha");
            AddCodeLine ("txa");
            AddCodeLine ("iny");
            AddCodeLine ("adc (sp),y");
            AddCodeLine ("tax");
            AddCodeLine ("pla");
            break;

        case CF_LONG:
            /* Do it the old way */
            g_push (flags, 0);
            g_getlocal (flags, offs);
            g_add (flags, 0);
            break;

        default:
            typeerror (flags);

    }
}



void g_addstatic (unsigned flags, uintptr_t label, long offs)
/* Add a static variable to ax */
{
    /* Create the correct label name */
    const char* lbuf = GetLabelName (flags, label, offs);

    if (Target == TGT_UCGS) {
        /* Same shape as g_addlocal, but the rhs is the static cell: stage
        ** the symbol into $EA..$ED, then read it through __ldcell.
        */
        switch (flags & CF_TYPEMASK) {

            case CF_CHAR:
                AddCodeLine ("sta $F6");
                UCGS_StaticCell (lbuf, flags, label, offs);
                AddCodeLine ("jsr __ldcell");
                AddCodeLine ("clc");
                AddCodeLine ("adc $F6");
                g_regchar (flags);
                break;

            case CF_INT:
            case CF_LONG:
                AddCodeLine ("sta $F6");
                AddCodeLine ("stx $F8");
                UCGS_StaticCell (lbuf, flags, label, offs);
                AddCodeLine ("jsr __ldcell");
                AddCodeLine ("sta $EE");
                UCGS_StaticCell (GetLabelName (flags, label, offs + 2),
                             flags, label, offs + 2);
                AddCodeLine ("jsr __ldcell");
                AddCodeLine ("sta $F0");
                AddCodeLine ("lda $EE");
                AddCodeLine ("clc");
                AddCodeLine ("adc $F6");
                AddCodeLine ("sta $EE");
                AddCodeLine ("lda $F0");
                AddCodeLine ("adc $F8");
                AddCodeLine ("tax");
                AddCodeLine ("lda $EE");
                break;

            default:
                typeerror (flags);
        }
        return;
    }

    if (CPU == CPU_65816) {

        switch (flags & CF_TYPEMASK) {

            case CF_CHAR:
            case CF_INT:
                AddCodeLine ("clc");
                AddCodeLine ("adc %s", lbuf);
                break;

            case CF_LONG:
                AddCodeLine ("clc");
                AddCodeLine ("adc %s", lbuf);
                AddCodeLine ("pha");
                AddCodeLine ("txa");
                AddCodeLine ("adc %s+2", lbuf);
                AddCodeLine ("tax");
                AddCodeLine ("pla");
                break;

            default:
                typeerror (flags);
        }
        return;
    }

    unsigned L;

    switch (flags & CF_TYPEMASK) {

        case CF_CHAR:
            L = GetLocalLabel();
            AddCodeLine ("clc");
            AddCodeLine ("adc %s", lbuf);
            AddCodeLine ("bcc %s", LocalLabelName (L));
            AddCodeLine ("inx");
            g_defcodelabel (L);
            break;

        case CF_INT:
            AddCodeLine ("clc");
            AddCodeLine ("adc %s", lbuf);
            AddCodeLine ("tay");
            AddCodeLine ("txa");
            AddCodeLine ("adc %s+1", lbuf);
            AddCodeLine ("tax");
            AddCodeLine ("tya");
            break;

        case CF_LONG:
            /* Do it the old way */
            g_push (flags, 0);
            g_getstatic (flags, label, offs);
            g_add (flags, 0);
            break;

        default:
            typeerror (flags);

    }
}



/*****************************************************************************/
/*                           Special op= functions                           */
/*****************************************************************************/



void g_addeqstatic (unsigned flags, uintptr_t label, long offs,
                    unsigned long val)
/* Emit += for a static variable */
{
    /* Create the correct label name */
    const char* lbuf = GetLabelName (flags, label, offs);

    if (Target == TGT_UCGS) {
        /* Read-modify-write of the static through the cell. The operand
        ** lands in $F6 (char) or $F6/$F8 (int/long) first; the helpers do
        ** the rest. The result is the new value of the object.
        */
        switch (flags & CF_TYPEMASK) {

            case CF_CHAR:
                if (flags & CF_CONST) {
                    AddCodeLine ("lda #$%04X", (unsigned short) val);
                }
                AddCodeLine ("sta $F6");
                UCGS_StaticCell (lbuf, flags, label, offs);
                UCGS_CharRMW (flags, 1);
                break;

            case CF_INT:
            case CF_LONG:
                if (flags & CF_CONST) {
                    AddCodeLine ("lda #$%04X", (unsigned short) val);
                    AddCodeLine ("sta $F6");
                    AddCodeLine ("lda #$%04X", (unsigned short) (val >> 16));
                    AddCodeLine ("sta $F8");
                } else {
                    AddCodeLine ("sta $F6");
                    AddCodeLine ("stx $F8");
                }
                UCGS_StaticCell (lbuf, flags, label, offs);
                UCGS_LongRMW (1);
                break;

            default:
                typeerror (flags);
        }
        return;
    }

    if (CPU == CPU_65816) {

        if ((flags & CF_CONST) != 0) {
            /* Constant right hand side */
            switch (flags & CF_TYPEMASK) {

                case CF_CHAR:
                    AddCodeLine ("lda #$%04X", (unsigned short) val);
                    AddCodeLine ("clc");
                    AddCodeLine ("adc %s", lbuf);
                    g_regchar (flags);
                    AddCodeLine ("sta %s", lbuf);
                    break;

                case CF_INT:
                    AddCodeLine ("lda #$%04X", (unsigned short) val);
                    AddCodeLine ("clc");
                    AddCodeLine ("adc %s", lbuf);
                    AddCodeLine ("sta %s", lbuf);
                    break;

                case CF_LONG:
                    AddCodeLine ("lda #$%04X", (unsigned short) val);
                    AddCodeLine ("clc");
                    AddCodeLine ("adc %s", lbuf);
                    AddCodeLine ("sta %s", lbuf);
                    AddCodeLine ("lda #$%04X", (unsigned short) (val >> 16));
                    AddCodeLine ("adc %s+2", lbuf);
                    AddCodeLine ("sta %s+2", lbuf);
                    AddCodeLine ("ldx %s+2", lbuf);
                    AddCodeLine ("lda %s", lbuf);
                    break;

                default:
                    typeerror (flags);
            }

        } else {
            /* The addend is in the primary register */
            switch (flags & CF_TYPEMASK) {

                case CF_CHAR:
                    AddCodeLine ("clc");
                    AddCodeLine ("adc %s", lbuf);
                    g_regchar (flags);
                    AddCodeLine ("sta %s", lbuf);
                    break;

                case CF_INT:
                    AddCodeLine ("clc");
                    AddCodeLine ("adc %s", lbuf);
                    AddCodeLine ("sta %s", lbuf);
                    break;

                case CF_LONG:
                    AddCodeLine ("clc");
                    AddCodeLine ("adc %s", lbuf);
                    AddCodeLine ("sta %s", lbuf);
                    AddCodeLine ("txa");
                    AddCodeLine ("adc %s+2", lbuf);
                    AddCodeLine ("sta %s+2", lbuf);
                    AddCodeLine ("ldx %s+2", lbuf);
                    AddCodeLine ("lda %s", lbuf);
                    break;

                default:
                    typeerror (flags);
            }
        }
        return;
    }

    /* Check the size and determine operation */
    switch (flags & CF_TYPEMASK) {

        case CF_CHAR:
            if (flags & CF_FORCECHAR) {
                AddCodeLine ("ldx #$00");
                if (flags & CF_CONST) {
                    if (val == 1) {
                        AddCodeLine ("inc %s", lbuf);
                        AddCodeLine ("lda %s", lbuf);
                    } else {
                        AddCodeLine ("lda #$%02X", (int)(val & 0xFF));
                        AddCodeLine ("clc");
                        AddCodeLine ("adc %s", lbuf);
                        AddCodeLine ("sta %s", lbuf);
                    }
                } else {
                    AddCodeLine ("clc");
                    AddCodeLine ("adc %s", lbuf);
                    AddCodeLine ("sta %s", lbuf);
                }
                if ((flags & CF_UNSIGNED) == 0) {
                    unsigned L = GetLocalLabel();
                    AddCodeLine ("bpl %s", LocalLabelName (L));
                    AddCodeLine ("dex");
                    g_defcodelabel (L);
                }
                break;
            }
            /* FALLTHROUGH */

        case CF_INT:
            if (flags & CF_CONST) {
                if (val == 1) {
                    unsigned L = GetLocalLabel ();
                    AddCodeLine ("inc %s", lbuf);
                    AddCodeLine ("bne %s", LocalLabelName (L));
                    AddCodeLine ("inc %s+1", lbuf);
                    g_defcodelabel (L);
                    AddCodeLine ("lda %s", lbuf);               /* Hmmm... */
                    AddCodeLine ("ldx %s+1", lbuf);
                } else {
                    AddCodeLine ("lda #$%02X", (int)(val & 0xFF));
                    AddCodeLine ("clc");
                    AddCodeLine ("adc %s", lbuf);
                    AddCodeLine ("sta %s", lbuf);
                    if (val < 0x100) {
                        unsigned L = GetLocalLabel ();
                        AddCodeLine ("bcc %s", LocalLabelName (L));
                        AddCodeLine ("inc %s+1", lbuf);
                        g_defcodelabel (L);
                        AddCodeLine ("ldx %s+1", lbuf);
                    } else {
                        AddCodeLine ("lda #$%02X", (unsigned char)(val >> 8));
                        AddCodeLine ("adc %s+1", lbuf);
                        AddCodeLine ("sta %s+1", lbuf);
                        AddCodeLine ("tax");
                        AddCodeLine ("lda %s", lbuf);
                    }
                }
            } else {
                AddCodeLine ("clc");
                AddCodeLine ("adc %s", lbuf);
                AddCodeLine ("sta %s", lbuf);
                AddCodeLine ("txa");
                AddCodeLine ("adc %s+1", lbuf);
                AddCodeLine ("sta %s+1", lbuf);
                AddCodeLine ("tax");
                AddCodeLine ("lda %s", lbuf);
            }
            break;

        case CF_LONG:
            if (flags & CF_CONST) {
                if (val < 0x100) {
                    AddCodeLine ("ldy #<(%s)", lbuf);
                    AddCodeLine ("sty ptr1");
                    AddCodeLine ("ldy #>(%s)", lbuf);
                    if (val == 1) {
                        AddCodeLine ("jsr laddeq1");
                    } else {
                        AddCodeLine ("lda #$%02X", (int)(val & 0xFF));
                        AddCodeLine ("jsr laddeqa");
                    }
                } else {
                    g_getstatic (flags, label, offs);
                    g_inc (flags, val);
                    g_putstatic (flags, label, offs);
                }
            } else {
                AddCodeLine ("ldy #<(%s)", lbuf);
                AddCodeLine ("sty ptr1");
                AddCodeLine ("ldy #>(%s)", lbuf);
                AddCodeLine ("jsr laddeq");
            }
            break;

        default:
            typeerror (flags);
    }
}



void g_addeqlocal (unsigned flags, int Offs, unsigned long val)
/* Emit += for a local variable */
{
    /* Calculate the true offset, check it, load it into Y */
    Offs -= StackPtr;
    CheckLocalOffs (Offs);

    if (Target == TGT_UCGS) {
        /* slot += rhs; result = new slot value in the primary. The rhs is
        ** either the constant val or the current primary. Slot layout:
        ** char = one halfword with the full value; int/long = two
        ** halfwords at Offs and Offs+2.
        */
        switch (flags & CF_TYPEMASK) {

            case CF_CHAR:
                if (flags & CF_CONST) {
                    AddCodeLine ("lda #$%04X", (unsigned short) val);
                }
                AddCodeLine ("sta $F6");
                UCGS_LdA (Offs);
                AddCodeLine ("clc");
                AddCodeLine ("adc $F6");
                g_regchar (flags);
                UCGS_StA (Offs);
                break;

            case CF_INT:
            case CF_LONG:
                if (flags & CF_CONST) {
                    g_getimmed (flags | CF_CONST, val, 0);
                }
                AddCodeLine ("sta $F6");
                AddCodeLine ("stx $F8");
                UCGS_Stage (Offs);
                AddCodeLine ("jsr __ldcell");
                AddCodeLine ("sta $EE");
                UCGS_Stage (Offs + 2);
                AddCodeLine ("jsr __ldcell");
                AddCodeLine ("sta $F0");
                AddCodeLine ("lda $EE");
                AddCodeLine ("clc");
                AddCodeLine ("adc $F6");
                AddCodeLine ("sta $EE");
                AddCodeLine ("lda $F0");
                AddCodeLine ("adc $F8");
                AddCodeLine ("tax");
                AddCodeLine ("lda $EE");
                UCGS_StA (Offs);
                UCGS_StX (Offs + 2);
                break;

            default:
                typeerror (flags);
        }
        return;
    }

    /* Check the size and determine operation */
    switch (flags & CF_TYPEMASK) {

        case CF_CHAR:
            if (CPU == CPU_65816) {
                /* Char locals live in two byte slots holding the full
                ** extended value. Add at 16 bit, then normalize back to
                ** the char range and store.
                */
                if (flags & CF_CONST) {
                    AddCodeLine ("lda #$%04X", (unsigned short) val);
                    AddCodeLine ("clc");
                    AddCodeLine ("adc $%02X,s", Offs + 1);
                } else {
                    AddCodeLine ("clc");
                    AddCodeLine ("adc $%02X,s", Offs + 1);
                }
                g_regchar (flags);
                AddCodeLine ("sta $%02X,s", Offs + 1);
                break;
            }
            if (flags & CF_FORCECHAR) {
                AddCodeLine ("ldy #$%02X", Offs);
                AddCodeLine ("ldx #$00");
                if (flags & CF_CONST) {
                    AddCodeLine ("clc");
                    AddCodeLine ("lda #$%02X", (int)(val & 0xFF));
                    AddCodeLine ("adc (sp),y");
                    AddCodeLine ("sta (sp),y");
                } else {
                    AddCodeLine ("clc");
                    AddCodeLine ("adc (sp),y");
                    AddCodeLine ("sta (sp),y");
                }
                if ((flags & CF_UNSIGNED) == 0) {
                    unsigned L = GetLocalLabel();
                    AddCodeLine ("bpl %s", LocalLabelName (L));
                    AddCodeLine ("dex");
                    g_defcodelabel (L);
                }
                break;
            }
            /* FALLTHROUGH */

        case CF_INT:
            if (CPU == CPU_65816) {
                if (flags & CF_CONST) {
                    g_getimmed(flags, val, 0);
                }
                AddCodeLine("clc");
                AddCodeLine("adc $%02x,s", Offs + 1);
                AddCodeLine("sta $%02x,s", Offs + 1);
                break;
            }

            AddCodeLine ("ldy #$%02X", Offs);
            if (flags & CF_CONST) {
                if (IS_Get (&CodeSizeFactor) >= 400) {
                    AddCodeLine ("clc");
                    AddCodeLine ("lda #$%02X", (int)(val & 0xFF));
                    AddCodeLine ("adc (sp),y");
                    AddCodeLine ("sta (sp),y");
                    AddCodeLine ("iny");
                    AddCodeLine ("lda #$%02X", (int) ((val >> 8) & 0xFF));
                    AddCodeLine ("adc (sp),y");
                    AddCodeLine ("sta (sp),y");
                    AddCodeLine ("tax");
                    AddCodeLine ("dey");
                    AddCodeLine ("lda (sp),y");
                } else {
                    g_getimmed (flags, val, 0);
                    AddCodeLine ("jsr addeqysp");
                }
            } else {
                AddCodeLine ("jsr addeqysp");
            }
            break;

        case CF_LONG:
            if (CPU == CPU_65816) {
                if (flags & CF_CONST) {
                    g_getimmed (flags, val, 0);
                }
                AddCodeLine ("clc");
                AddCodeLine ("adc $%02X,s", Offs + 1);
                AddCodeLine ("sta $%02X,s", Offs + 1);
                AddCodeLine ("txa");
                AddCodeLine ("adc $%02X,s", Offs + 3);
                AddCodeLine ("sta $%02X,s", Offs + 3);
                /* Reload the high word into X: The assembler doesn't
                ** accept ldx/stx with stack-relative addressing, so load
                ** into A and transfer.
                */
                AddCodeLine ("lda $%02X,s", Offs + 3);
                AddCodeLine ("tax");
                AddCodeLine ("lda $%02X,s", Offs + 1);
                break;
            }

            if (flags & CF_CONST) {
                g_getimmed (flags, val, 0);
            }
            AddCodeLine ("ldy #$%02X", Offs);
            AddCodeLine ("jsr laddeqysp");
            break;

        default:
            typeerror (flags);
    }
}



void g_addeqind (unsigned flags, unsigned offs, unsigned long val)
/* Emit += for the location with address in ax */
{
    if (Target == TGT_UCGS) {
        /* The primary holds the 24-bit target address (A = low 16, X =
        ** bank); the byte offset is folded into the address here rather
        ** than through MakeByteOffs, which assumes stack-relative slots.
        ** This path is reached only from ++/-- (same as apple2gs), so the
        ** rhs is a compile-time constant; the address goes into the cell
        ** first, then the constant into the scratch halfwords.
        */
        if (offs != 0) {
            AddCodeLine ("clc");
            AddCodeLine ("adc #$%04X", (unsigned short) offs);
            AddCodeLine ("sta $EE");
            AddCodeLine ("txa");
            AddCodeLine ("adc #$0000");
            AddCodeLine ("tax");
            AddCodeLine ("lda $EE");
        }
        if ((flags & CF_CONST) == 0) {
            Error ("ucgs: non-constant compound assignment through a pointer");
            return;
        }
        AddCodeLine ("sta $EA");
        AddCodeLine ("txa");
        AddCodeLine ("sta $EC");
        switch (flags & CF_TYPEMASK) {

            case CF_CHAR:
                AddCodeLine ("lda #$%04X", (unsigned short) val);
                AddCodeLine ("sta $F6");
                UCGS_CharRMW (flags, 1);
                break;

            case CF_INT:
            case CF_LONG:
                AddCodeLine ("lda #$%04X", (unsigned short) val);
                AddCodeLine ("sta $F6");
                AddCodeLine ("lda #$%04X", (unsigned short) (val >> 16));
                AddCodeLine ("sta $F8");
                UCGS_LongRMW (1);
                break;

            default:
                typeerror (flags);
        }
        return;
    }

    /* If the offset is too large for a byte register, add the high byte
    ** of the offset to the primary. Beware: We need a special correction
    ** if the offset in the low byte will overflow in the operation.
    */
    offs = MakeByteOffs (flags, offs);

    if (CPU == CPU_65816) {
        /* Reached only from ++/--, so the primary holds the address and
        ** the increment is a constant. Save the address on the stack: it
        ** is then reachable as a word at $1,s, and the pushes inside this
        ** function stay balanced.
        */
        AddCodeLine ("pha");
        push (CFIntVal ());

        switch (flags & CF_TYPEMASK) {

            case CF_CHAR:
                AddCodeLine ("lda #$%04X", (unsigned short) val);
                AddCodeLine ("sta $00E2");
                AddCodeLine ("ldy #$%02X", offs);
                AddCodeLine ("lda ($1,s),y");
                AddCodeLine ("and #$00FF");
                if ((flags & CF_UNSIGNED) == 0) {
                    /* The loaded byte is a signed char value */
                    unsigned L = GetLocalLabel ();
                    AddCodeLine ("cmp #$0080");
                    AddCodeLine ("bcc %s", LocalLabelName (L));
                    AddCodeLine ("sbc #$0100");
                    g_defcodelabel (L);
                }
                AddCodeLine ("clc");
                AddCodeLine ("adc $00E2");
                g_regchar (flags);
                AddCodeLine ("sep #$20");
                AddCodeLine ("sta ($1,s),y");
                AddCodeLine ("rep #$30");
                break;

            case CF_INT:
                if (flags & CF_CONST) {
                    g_getimmed (flags, val, 0);
                }
                AddCodeLine ("sta $00E2");
                AddCodeLine ("ldy #$%02X", offs);
                /* A16: one load reads the whole word, one store writes it
                ** back; no byte shuffling.
                */
                AddCodeLine ("lda ($1,s),y");
                AddCodeLine ("clc");
                AddCodeLine ("adc $00E2");
                AddCodeLine ("sta ($1,s),y");
                break;

            case CF_LONG:
                if (flags & CF_CONST) {
                    g_getimmed (flags, val, 0);
                }
                AddCodeLine ("sta $00E2");
                AddCodeLine ("stx $00E4");
                AddCodeLine ("ldy #$%02X", offs);
                AddCodeLine ("lda ($1,s),y");
                AddCodeLine ("sta $00E6");
                AddCodeLine ("iny");
                AddCodeLine ("iny");
                AddCodeLine ("lda ($1,s),y");
                AddCodeLine ("tax");
                AddCodeLine ("lda $00E6");
                AddCodeLine ("clc");
                AddCodeLine ("adc $00E2");
                AddCodeLine ("sta $00E6");
                AddCodeLine ("txa");
                AddCodeLine ("adc $00E4");
                AddCodeLine ("tax");
                AddCodeLine ("lda $00E6");
                AddCodeLine ("ldy #$%02X", offs);
                AddCodeLine ("sta ($1,s),y");
                AddCodeLine ("iny");
                AddCodeLine ("iny");
                AddCodeLine ("txa");
                AddCodeLine ("sta ($1,s),y");
                break;

            default:
                typeerror (flags);
        }
        AddCodeLine ("ply");
        pop (CFIntVal ());
        return;
    }

    /* Check the size and determine operation */
    switch (flags & CF_TYPEMASK) {

        case CF_CHAR:
            AddCodeLine ("sta ptr1");
            AddCodeLine ("stx ptr1+1");
            AddCodeLine ("ldy #$%02X", offs);
            AddCodeLine ("ldx #$00");
            AddCodeLine ("lda #$%02X", (int)(val & 0xFF));
            AddCodeLine ("clc");
            AddCodeLine ("adc (ptr1),y");
            AddCodeLine ("sta (ptr1),y");
            break;

        case CF_INT:
        case CF_LONG:
            AddCodeLine ("jsr pushax");         /* Push the address */
            push (CFIntVal ());                      /* Correct the internal sp */
            g_getind (flags, offs);             /* Fetch the value */
            g_inc (flags, val);                 /* Increment value in primary */
            g_putind (flags, offs);             /* Store the value back */
            break;

        default:
            typeerror (flags);
    }
}



void g_subeqstatic (unsigned flags, uintptr_t label, long offs,
                    unsigned long val)
/* Emit -= for a static variable */
{
    /* Create the correct label name */
    const char* lbuf = GetLabelName (flags, label, offs);

    if (Target == TGT_UCGS) {
        /* Read-modify-write of the static through the cell. The operand
        ** lands in $F6 (char) or $F6/$F8 (int/long) first; the helpers do
        ** the rest. The result is the new value of the object.
        */
        switch (flags & CF_TYPEMASK) {

            case CF_CHAR:
                if (flags & CF_CONST) {
                    AddCodeLine ("lda #$%04X", (unsigned short) val);
                }
                AddCodeLine ("sta $F6");
                UCGS_StaticCell (lbuf, flags, label, offs);
                UCGS_CharRMW (flags, 0);
                break;

            case CF_INT:
            case CF_LONG:
                if (flags & CF_CONST) {
                    AddCodeLine ("lda #$%04X", (unsigned short) val);
                    AddCodeLine ("sta $F6");
                    AddCodeLine ("lda #$%04X", (unsigned short) (val >> 16));
                    AddCodeLine ("sta $F8");
                } else {
                    AddCodeLine ("sta $F6");
                    AddCodeLine ("stx $F8");
                }
                UCGS_StaticCell (lbuf, flags, label, offs);
                UCGS_LongRMW (0);
                break;

            default:
                typeerror (flags);
        }
        return;
    }

    if (CPU == CPU_65816) {

        if ((flags & CF_CONST) != 0) {

            switch (flags & CF_TYPEMASK) {

                case CF_CHAR:
                    AddCodeLine ("lda %s", lbuf);
                    AddCodeLine ("sec");
                    AddCodeLine ("sbc #$%04X", (unsigned short) val);
                    g_regchar (flags);
                    AddCodeLine ("sta %s", lbuf);
                    break;

                case CF_INT:
                    AddCodeLine ("lda %s", lbuf);
                    AddCodeLine ("sec");
                    AddCodeLine ("sbc #$%04X", (unsigned short) val);
                    AddCodeLine ("sta %s", lbuf);
                    break;

                case CF_LONG:
                    AddCodeLine ("lda %s", lbuf);
                    AddCodeLine ("sec");
                    AddCodeLine ("sbc #$%04X", (unsigned short) val);
                    AddCodeLine ("sta $00E2");
                    AddCodeLine ("lda %s+2", lbuf);
                    AddCodeLine ("sbc #$%04X", (unsigned short) (val >> 16));
                    AddCodeLine ("sta %s+2", lbuf);
                    AddCodeLine ("tax");
                    AddCodeLine ("lda $00E2");
                    AddCodeLine ("sta %s", lbuf);
                    break;

                default:
                    typeerror (flags);
            }

        } else {
            /* The subtrahend is in the primary register */

            switch (flags & CF_TYPEMASK) {

                case CF_CHAR:
                    AddCodeLine ("sta $00E2");
                    AddCodeLine ("lda %s", lbuf);
                    AddCodeLine ("sec");
                    AddCodeLine ("sbc $00E2");
                    g_regchar (flags);
                    AddCodeLine ("sta %s", lbuf);
                    break;

                case CF_INT:
                    AddCodeLine ("sta $00E2");
                    AddCodeLine ("lda %s", lbuf);
                    AddCodeLine ("sec");
                    AddCodeLine ("sbc $00E2");
                    AddCodeLine ("sta %s", lbuf);
                    break;

                case CF_LONG:
                    AddCodeLine ("sta $00E2");
                    AddCodeLine ("stx $00E4");
                    AddCodeLine ("lda %s", lbuf);
                    AddCodeLine ("sec");
                    AddCodeLine ("sbc $00E2");
                    AddCodeLine ("sta $00E6");
                    AddCodeLine ("lda %s+2", lbuf);
                    AddCodeLine ("sbc $00E4");
                    AddCodeLine ("sta %s+2", lbuf);
                    AddCodeLine ("tax");
                    AddCodeLine ("lda $00E6");
                    AddCodeLine ("sta %s", lbuf);
                    break;

                default:
                    typeerror (flags);
            }
        }
        return;
    }

    /* Check the size and determine operation */
    switch (flags & CF_TYPEMASK) {

        case CF_CHAR:
            if (flags & CF_FORCECHAR) {
                AddCodeLine ("ldx #$00");
                if (flags & CF_CONST) {
                    if (val == 1) {
                        AddCodeLine ("dec %s", lbuf);
                        AddCodeLine ("lda %s", lbuf);
                    } else {
                        AddCodeLine ("lda %s", lbuf);
                        AddCodeLine ("sec");
                        AddCodeLine ("sbc #$%02X", (int)(val & 0xFF));
                        AddCodeLine ("sta %s", lbuf);
                    }
                } else {
                    AddCodeLine ("eor #$FF");
                    AddCodeLine ("sec");
                    AddCodeLine ("adc %s", lbuf);
                    AddCodeLine ("sta %s", lbuf);
                }
                if ((flags & CF_UNSIGNED) == 0) {
                    unsigned L = GetLocalLabel();
                    AddCodeLine ("bpl %s", LocalLabelName (L));
                    AddCodeLine ("dex");
                    g_defcodelabel (L);
                }
                break;
            }
            /* FALLTHROUGH */

        case CF_INT:
            if (flags & CF_CONST) {
                AddCodeLine ("lda %s", lbuf);
                AddCodeLine ("sec");
                AddCodeLine ("sbc #$%02X", (unsigned char)val);
                AddCodeLine ("sta %s", lbuf);
                if (val < 0x100) {
                    unsigned L = GetLocalLabel ();
                    AddCodeLine ("bcs %s", LocalLabelName (L));
                    AddCodeLine ("dec %s+1", lbuf);
                    g_defcodelabel (L);
                    AddCodeLine ("ldx %s+1", lbuf);
                } else {
                    AddCodeLine ("lda %s+1", lbuf);
                    AddCodeLine ("sbc #$%02X", (unsigned char)(val >> 8));
                    AddCodeLine ("sta %s+1", lbuf);
                    AddCodeLine ("tax");
                    AddCodeLine ("lda %s", lbuf);
                }
            } else {
                AddCodeLine ("eor #$FF");
                AddCodeLine ("sec");
                AddCodeLine ("adc %s", lbuf);
                AddCodeLine ("sta %s", lbuf);
                AddCodeLine ("txa");
                AddCodeLine ("eor #$FF");
                AddCodeLine ("adc %s+1", lbuf);
                AddCodeLine ("sta %s+1", lbuf);
                AddCodeLine ("tax");
                AddCodeLine ("lda %s", lbuf);
            }
            break;

        case CF_LONG:
            if (flags & CF_CONST) {
                if (val < 0x100) {
                    AddCodeLine ("ldy #<(%s)", lbuf);
                    AddCodeLine ("sty ptr1");
                    AddCodeLine ("ldy #>(%s)", lbuf);
                    AddCodeLine ("lda #$%02X", (unsigned char)val);
                    AddCodeLine ("jsr lsubeqa");
                } else {
                    g_getstatic (flags, label, offs);
                    g_dec (flags, val);
                    g_putstatic (flags, label, offs);
                }
            } else {
                AddCodeLine ("ldy #<(%s)", lbuf);
                AddCodeLine ("sty ptr1");
                AddCodeLine ("ldy #>(%s)", lbuf);
                AddCodeLine ("jsr lsubeq");
            }
            break;

        default:
            typeerror (flags);
    }
}



void g_subeqlocal (unsigned flags, int Offs, unsigned long val)
/* Emit -= for a local variable */
{
    /* Calculate the true offset, check it, load it into Y */
    Offs -= StackPtr;
    CheckLocalOffs (Offs);

    if (Target == TGT_UCGS) {
        /* slot -= rhs; result = new slot value. Same layout as
        ** g_addeqlocal; the subtraction order is slot - rhs.
        */
        switch (flags & CF_TYPEMASK) {

            case CF_CHAR:
                if (flags & CF_CONST) {
                    AddCodeLine ("lda #$%04X", (unsigned short) val);
                }
                AddCodeLine ("sta $F6");
                UCGS_LdA (Offs);
                AddCodeLine ("sec");
                AddCodeLine ("sbc $F6");
                g_regchar (flags);
                UCGS_StA (Offs);
                break;

            case CF_INT:
            case CF_LONG:
                if (flags & CF_CONST) {
                    g_getimmed (flags | CF_CONST, val, 0);
                }
                AddCodeLine ("sta $F6");
                AddCodeLine ("stx $F8");
                UCGS_Stage (Offs);
                AddCodeLine ("jsr __ldcell");
                AddCodeLine ("sta $EE");
                UCGS_Stage (Offs + 2);
                AddCodeLine ("jsr __ldcell");
                AddCodeLine ("sta $F0");
                AddCodeLine ("lda $EE");
                AddCodeLine ("sec");
                AddCodeLine ("sbc $F6");
                AddCodeLine ("sta $EE");
                AddCodeLine ("lda $F0");
                AddCodeLine ("sbc $F8");
                AddCodeLine ("tax");
                AddCodeLine ("lda $EE");
                UCGS_StA (Offs);
                UCGS_StX (Offs + 2);
                break;

            default:
                typeerror (flags);
        }
        return;
    }

    if (CPU == CPU_65816) {
        /* Object slots are wide (char slots hold the extended value), so
        ** subtract at object width and normalize chars afterwards.
        */
        switch (flags & CF_TYPEMASK) {

            case CF_CHAR:
                if (flags & CF_CONST) {
                    AddCodeLine ("lda $%02X,s", Offs + 1);
                    AddCodeLine ("sec");
                    AddCodeLine ("sbc #$%04X", (unsigned short) val);
                } else {
                    AddCodeLine ("sta $00E2");
                    AddCodeLine ("lda $%02X,s", Offs + 1);
                    AddCodeLine ("sec");
                    AddCodeLine ("sbc $00E2");
                }
                g_regchar (flags);
                AddCodeLine ("sta $%02X,s", Offs + 1);
                break;

            case CF_INT:
                if (flags & CF_CONST) {
                    AddCodeLine ("lda $%02X,s", Offs + 1);
                    AddCodeLine ("sec");
                    AddCodeLine ("sbc #$%04X", (unsigned short) val);
                } else {
                    AddCodeLine ("sta $00E2");
                    AddCodeLine ("lda $%02X,s", Offs + 1);
                    AddCodeLine ("sec");
                    AddCodeLine ("sbc $00E2");
                }
                AddCodeLine ("sta $%02X,s", Offs + 1);
                break;

            case CF_LONG:
                if (flags & CF_CONST) {
                    AddCodeLine ("lda $%02X,s", Offs + 1);
                    AddCodeLine ("sec");
                    AddCodeLine ("sbc #$%04X", (unsigned short) val);
                    AddCodeLine ("sta $00E2");
                    AddCodeLine ("lda $%02X,s", Offs + 3);
                    AddCodeLine ("sbc #$%04X", (unsigned short) (val >> 16));
                    AddCodeLine ("sta $%02X,s", Offs + 3);
                    AddCodeLine ("tax");
                    AddCodeLine ("lda $00E2");
                    AddCodeLine ("sta $%02X,s", Offs + 1);
                } else {
                    AddCodeLine ("sta $00E2");
                    AddCodeLine ("stx $00E4");
                    AddCodeLine ("lda $%02X,s", Offs + 1);
                    AddCodeLine ("sec");
                    AddCodeLine ("sbc $00E2");
                    AddCodeLine ("sta $00E6");
                    AddCodeLine ("lda $%02X,s", Offs + 3);
                    AddCodeLine ("sbc $00E4");
                    AddCodeLine ("sta $%02X,s", Offs + 3);
                    AddCodeLine ("tax");
                    AddCodeLine ("lda $00E6");
                    AddCodeLine ("sta $%02X,s", Offs + 1);
                }
                break;

            default:
                typeerror (flags);
        }
        return;
    }


    /* Check the size and determine operation */
    switch (flags & CF_TYPEMASK) {

        case CF_CHAR:
            if (flags & CF_FORCECHAR) {
                AddCodeLine ("ldy #$%02X", Offs);
                AddCodeLine ("ldx #$00");
                if (flags & CF_CONST) {
                    AddCodeLine ("lda (sp),y");
                    AddCodeLine ("sec");
                    AddCodeLine ("sbc #$%02X", (unsigned char)val);
                } else {
                    AddCodeLine ("eor #$FF");
                    AddCodeLine ("sec");
                    AddCodeLine ("adc (sp),y");
                }
                AddCodeLine ("sta (sp),y");
                if ((flags & CF_UNSIGNED) == 0) {
                    unsigned L = GetLocalLabel();
                    AddCodeLine ("bpl %s", LocalLabelName (L));
                    AddCodeLine ("dex");
                    g_defcodelabel (L);
                }
                break;
            }
            /* FALLTHROUGH */

        case CF_INT:
            if (flags & CF_CONST) {
                g_getimmed (flags, val, 0);
            }
            AddCodeLine ("ldy #$%02X", Offs);
            AddCodeLine ("jsr subeqysp");
            break;

        case CF_LONG:
            if (flags & CF_CONST) {
                g_getimmed (flags, val, 0);
            }
            AddCodeLine ("ldy #$%02X", Offs);
            AddCodeLine ("jsr lsubeqysp");
            break;

        default:
            typeerror (flags);
    }
}


void g_subeqind (unsigned flags, unsigned offs, unsigned long val)
/* Emit -= for the location with address in ax */
{
    if (Target == TGT_UCGS) {
        /* The primary holds the 24-bit target address (A = low 16, X =
        ** bank); the byte offset is folded into the address here rather
        ** than through MakeByteOffs, which assumes stack-relative slots.
        ** This path is reached only from ++/-- (same as apple2gs), so the
        ** rhs is a compile-time constant; the address goes into the cell
        ** first, then the constant into the scratch halfwords.
        */
        if (offs != 0) {
            AddCodeLine ("clc");
            AddCodeLine ("adc #$%04X", (unsigned short) offs);
            AddCodeLine ("sta $EE");
            AddCodeLine ("txa");
            AddCodeLine ("adc #$0000");
            AddCodeLine ("tax");
            AddCodeLine ("lda $EE");
        }
        if ((flags & CF_CONST) == 0) {
            Error ("ucgs: non-constant compound assignment through a pointer");
            return;
        }
        AddCodeLine ("sta $EA");
        AddCodeLine ("txa");
        AddCodeLine ("sta $EC");
        switch (flags & CF_TYPEMASK) {

            case CF_CHAR:
                AddCodeLine ("lda #$%04X", (unsigned short) val);
                AddCodeLine ("sta $F6");
                UCGS_CharRMW (flags, 0);
                break;

            case CF_INT:
            case CF_LONG:
                AddCodeLine ("lda #$%04X", (unsigned short) val);
                AddCodeLine ("sta $F6");
                AddCodeLine ("lda #$%04X", (unsigned short) (val >> 16));
                AddCodeLine ("sta $F8");
                UCGS_LongRMW (0);
                break;

            default:
                typeerror (flags);
        }
        return;
    }

    /* If the offset is too large for a byte register, add the high byte
    ** of the offset to the primary. Beware: We need a special correction
    ** if the offset in the low byte will overflow in the operation.
    */
    offs = MakeByteOffs (flags, offs);

    if (CPU == CPU_65816) {
        /* Reached only from ++/--, so the primary holds the address and
        ** the decrement is a constant. Save the address on the stack: it
        ** is then reachable as a word at $1,s, and the pushes inside this
        ** function stay balanced.
        */
        AddCodeLine ("pha");
        push (CFIntVal ());

        switch (flags & CF_TYPEMASK) {

            case CF_CHAR:
                AddCodeLine ("lda #$%04X", (unsigned short) val);
                AddCodeLine ("sta $00E2");
                AddCodeLine ("ldy #$%02X", offs);
                AddCodeLine ("lda ($1,s),y");
                AddCodeLine ("and #$00FF");
                if ((flags & CF_UNSIGNED) == 0) {
                    /* The loaded byte is a signed char value */
                    unsigned L = GetLocalLabel ();
                    AddCodeLine ("cmp #$0080");
                    AddCodeLine ("bcc %s", LocalLabelName (L));
                    AddCodeLine ("sbc #$0100");
                    g_defcodelabel (L);
                }
                AddCodeLine ("sec");
                AddCodeLine ("sbc $00E2");
                g_regchar (flags);
                AddCodeLine ("sep #$20");
                AddCodeLine ("sta ($1,s),y");
                AddCodeLine ("rep #$30");
                break;

            case CF_INT:
                if (flags & CF_CONST) {
                    g_getimmed (flags, val, 0);
                }
                AddCodeLine ("sta $00E2");
                AddCodeLine ("ldy #$%02X", offs);
                /* A16: whole-word load and store, no byte shuffle. */
                AddCodeLine ("lda ($1,s),y");
                AddCodeLine ("sec");
                AddCodeLine ("sbc $00E2");
                AddCodeLine ("sta ($1,s),y");
                break;

            case CF_LONG:
                if (flags & CF_CONST) {
                    g_getimmed (flags, val, 0);
                }
                AddCodeLine ("sta $00E2");
                AddCodeLine ("stx $00E4");
                AddCodeLine ("ldy #$%02X", offs);
                AddCodeLine ("lda ($1,s),y");
                AddCodeLine ("sta $00E6");
                AddCodeLine ("iny");
                AddCodeLine ("iny");
                AddCodeLine ("lda ($1,s),y");
                AddCodeLine ("tax");
                AddCodeLine ("lda $00E6");
                AddCodeLine ("sec");
                AddCodeLine ("sbc $00E2");
                AddCodeLine ("sta $00E6");
                AddCodeLine ("txa");
                AddCodeLine ("sbc $00E4");
                AddCodeLine ("tax");
                AddCodeLine ("lda $00E6");
                AddCodeLine ("ldy #$%02X", offs);
                AddCodeLine ("sta ($1,s),y");
                AddCodeLine ("iny");
                AddCodeLine ("iny");
                AddCodeLine ("txa");
                AddCodeLine ("sta ($1,s),y");
                break;

            default:
                typeerror (flags);
        }
        AddCodeLine ("ply");
        pop (CFIntVal ());
        return;
    }

    /* Check the size and determine operation */
    switch (flags & CF_TYPEMASK) {

        case CF_CHAR:
            AddCodeLine ("sta ptr1");
            AddCodeLine ("stx ptr1+1");
            AddCodeLine ("ldy #$%02X", offs);
            AddCodeLine ("ldx #$00");
            AddCodeLine ("lda (ptr1),y");
            AddCodeLine ("sec");
            AddCodeLine ("sbc #$%02X", (unsigned char)val);
            AddCodeLine ("sta (ptr1),y");
            break;

        case CF_INT:
        case CF_LONG:
            AddCodeLine ("jsr pushax");         /* Push the address */
            push (CFIntVal ());                      /* Correct the internal sp */
            g_getind (flags, offs);             /* Fetch the value */
            g_dec (flags, val);                 /* Increment value in primary */
            g_putind (flags, offs);             /* Store the value back */
            break;

        default:
            typeerror (flags);
    }
}



/*****************************************************************************/
/*                 Add a variable address to the value in ax                 */
/*****************************************************************************/



void g_addaddr_local (unsigned flags attribute ((unused)), int offs)
/* Add the address of a local variable to ax */
{
    if (Target == TGT_UCGS) {
        /* Primary plus equals SSP + offs, 32 bit wide; the high word
        ** accumulates the stack bank halfword together with the whole
        ** carry chain, which survives because loads and stores never
        ** touch the carry flag on this core.
        */
        offs -= StackPtr;
        AddCodeLine ("sta $EE");
        AddCodeLine ("stx $F0");
        AddCodeLine ("lda $E4");
        AddCodeLine ("clc");
        AddCodeLine ("adc #$%04X", (unsigned) (offs & 0xFFFF));
        AddCodeLine ("adc $EE");
        AddCodeLine ("sta $EE");
        AddCodeLine ("ldx $F0");
        AddCodeLine ("lda $E6");
        AddCodeLine ("adc #$0000");
        AddCodeLine ("sta $F0");
        AddCodeLine ("txa");
        AddCodeLine ("adc $F0");
        AddCodeLine ("tax");
        AddCodeLine ("lda $EE");
        return;
    }
    if (CPU == CPU_65816) {
        /* The address of a slot is the hardware stack pointer plus the
        ** distance to the slot (one past the saved flags byte).
        */
        offs -= StackPtr;
        CheckLocalOffs (offs);
        AddCodeLine ("sta $00E2");
        AddCodeLine ("tsx");
        AddCodeLine ("txa");
        AddCodeLine ("clc");
        AddCodeLine ("adc #$%04X", (unsigned short) (offs + 1));
        AddCodeLine ("adc $00E2");
        return;
    }

    unsigned L = 0;

    /* Add the offset */
    offs -= StackPtr;
    if (offs != 0) {
        /* We cannot address more then 256 bytes of locals anyway */
        L = GetLocalLabel();
        CheckLocalOffs (offs);
        AddCodeLine ("clc");
        AddCodeLine ("adc #$%02X", offs & 0xFF);
        /* Do also skip the CLC insn below */
        AddCodeLine ("bcc %s", LocalLabelName (L));
        AddCodeLine ("inx");
    }

    /* Add the current stackpointer value */
    AddCodeLine ("clc");
    if (L != 0) {
        /* Label was used above */
        g_defcodelabel (L);
    }
    AddCodeLine ("adc sp");
    AddCodeLine ("tay");
    AddCodeLine ("txa");
    AddCodeLine ("adc sp+1");
    AddCodeLine ("tax");
    AddCodeLine ("tya");
}



void g_addaddr_static (unsigned flags, uintptr_t label, long offs)
/* Add the address of a static variable to ax */
{
    /* Create the correct label name */
    const char* lbuf = GetLabelName (flags, label, offs);

    /* Add the address to the current ax value */
    if (Target == TGT_UCGS) {
        /* Statics live in the runtime image bank (UCGS_ADRBANK cell
        ** $FC, patch 11), which forms the high word of the addend; the
        ** carry from the low halfword add propagates into it and on
        ** into X. lda never touches the carry flag, so the cell load
        ** slots in exactly where the literal bank load was.
        */
        AddCodeLine ("sta $EE");
        AddCodeLine ("stx $F0");
        AddCodeLine ("lda #%s", lbuf);
        AddCodeLine ("clc");
        AddCodeLine ("adc $EE");
        AddCodeLine ("sta $EE");
        AddCodeLine ("ldx $F0");
        AddCodeLine ("lda %s", UCGS_ADRBANK_CELL);
        AddCodeLine ("adc #$0000");
        AddCodeLine ("sta $F0");
        AddCodeLine ("txa");
        AddCodeLine ("adc $F0");
        AddCodeLine ("tax");
        AddCodeLine ("lda $EE");
        return;
    }
    if (CPU == CPU_65816) {
        AddCodeLine("clc");
        AddCodeLine("adc #%s", lbuf);
        return;
    }
    AddCodeLine ("clc");
    AddCodeLine ("adc #<(%s)", lbuf);
    AddCodeLine ("tay");
    AddCodeLine ("txa");
    AddCodeLine ("adc #>(%s)", lbuf);
    AddCodeLine ("tax");
    AddCodeLine ("tya");
}



/*****************************************************************************/
/*                                                                           */
/*****************************************************************************/



void g_save (unsigned flags)
/* Copy primary register to hold register. */
{
    if (Target == TGT_UCGS) {
        /* DP slots $F2/$F4 (crt0.s owns the DP map). Every expression
        ** value on this target, char included, occupies the full 32 bit
        ** primary, so the sign mirror travels with it into the hold
        ** slots or g_restore hands back a half-loaded primary.
        */
        switch (flags & CF_TYPEMASK) {
            case CF_CHAR:
            case CF_INT:
            case CF_LONG:
                AddCodeLine ("sta $F2");
                AddCodeLine ("stx $F4");
                break;
            default:
                typeerror (flags);
                break;
        }
        return;
    }
    if (CPU == CPU_65816) {
        /* Use the zero page scratch slots, not the hardware stack: the
        ** caller (PostInc/PostDec) stores through a stack-relative
        ** address between save and restore, so every byte pushed here
        ** would shift the local variable frame out of position.
        */
        switch (flags & CF_TYPEMASK) {
            case CF_CHAR:
            case CF_INT:
                AddCodeLine("sta $00E2");
                break;
            case CF_LONG:
                AddCodeLine("sta $00E2");
                AddCodeLine("stx $00E4");
                break;
            default:
                typeerror(flags);
        }

        return;
    }

    /* Check the size and determine operation */
    switch (flags & CF_TYPEMASK) {

        case CF_CHAR:
            if (flags & CF_FORCECHAR) {
                AddCodeLine ("pha");
                break;
            }
            /* FALLTHROUGH */

        case CF_INT:
            AddCodeLine ("sta regsave");
            AddCodeLine ("stx regsave+1");
            break;

        case CF_LONG:
            AddCodeLine ("jsr saveeax");
            break;

        default:
            typeerror (flags);
    }
}



void g_restore (unsigned flags)
/* Copy hold register to primary. */
{
    if (Target == TGT_UCGS) {
        switch (flags & CF_TYPEMASK) {
            case CF_CHAR:
            case CF_INT:
            case CF_LONG:
                AddCodeLine ("ldx $F4");
                AddCodeLine ("lda $F2");
                break;
            default:
                typeerror (flags);
                break;
        }
        return;
    }
    if (CPU == CPU_65816) {
        /* Must mirror g_save: restore from the zero page scratch slots
        ** (the loads set N/Z like the old pla did).
        */
        switch (flags & CF_TYPEMASK) {
            case CF_CHAR:
            case CF_INT:
                AddCodeLine("lda $00E2");
                break;
            case CF_LONG:
                AddCodeLine("lda $00E2");
                AddCodeLine("ldx $00E4");
                break;
            default:
                typeerror(flags);
        }

        return;
    }

    /* Check the size and determine operation */
    switch (flags & CF_TYPEMASK) {

        case CF_CHAR:
            if (flags & CF_FORCECHAR) {
                AddCodeLine ("pla");
                break;
            }
            /* FALLTHROUGH */

        case CF_INT:
            AddCodeLine ("lda regsave");
            AddCodeLine ("ldx regsave+1");
            break;

        case CF_LONG:
            AddCodeLine ("jsr resteax");
            break;

        default:
            typeerror (flags);
    }
}



void g_cmp (unsigned flags, unsigned long val)
/* Immidiate compare. The primary register will not be changed, Z flag
** will be set.
*/
{
    if (CPU == CPU_65816) {
        Internal("g_cmp immediate compare not implemented for 65816");
    }

    unsigned L;

    /* Check the size and determine operation */
    switch (flags & CF_TYPEMASK) {

        case CF_CHAR:
            if (flags & CF_FORCECHAR) {
                AddCodeLine ("cmp #$%02X", (unsigned char)val);
                break;
            }
            /* FALLTHROUGH */

        case CF_INT:
            L = GetLocalLabel();
            AddCodeLine ("cmp #$%02X", (unsigned char)val);
            AddCodeLine ("bne %s", LocalLabelName (L));
            AddCodeLine ("cpx #$%02X", (unsigned char)(val >> 8));
            g_defcodelabel (L);
            break;

        case CF_LONG:
            Internal ("g_cmp: Long compares not implemented");
            break;

        default:
            typeerror (flags);
    }
}



static void oper (unsigned Flags, unsigned long Val, const char* const* Subs)
/* Encode a binary operation. subs is a pointer to four strings:
**      0       --> Operate on ints
**      1       --> Operate on unsigneds
**      2       --> Operate on longs
**      3       --> Operate on unsigned longs
*/
{
    if (CPU == CPU_65816) {
        Internal("oper TOS-based binary ops not implemented for 65816");
    }

    /* Determine the offset into the array */
    if (Flags & CF_UNSIGNED) {
        ++Subs;
    }
    if ((Flags & CF_TYPEMASK) == CF_LONG) {
        Subs += 2;
    }

    /* Load the value if it is not already in the primary */
    if (Flags & CF_CONST) {
        /* Load value */
        g_getimmed (Flags, Val, 0);
    }

    /* Output the operation */
    AddCodeLine ("jsr %s", *Subs);

    /* The operation will pop it's argument */
    pop (Flags);
}



void g_test (unsigned flags)
/* Test the value in the primary and set the condition codes */
{
    if (Target == TGT_UCGS && ((flags & CF_TYPEMASK) == CF_INT ||
                               (flags & CF_TYPEMASK) == CF_SHORT)) {
        /* 32-bit zero test: A holds bits 0..15, X bits 16..31. The char
        ** (cmp #0) and long (__tst32) paths below are already correct.
        */
        AddCodeLine ("stx $F0");
        AddCodeLine ("ora $F0");
        return;
    }

    switch (flags & CF_TYPEMASK) {

        case CF_CHAR:
            if (CPU == CPU_65816) {
                if (flags & CF_FORCECHAR) {
                    AddCodeLine("and #$00FF");
                }

                AddCodeLine("cmp #$0000");
                break;
            }

            if (flags & CF_FORCECHAR) {
                AddCodeLine ("tax");
                break;
            }
            /* FALLTHROUGH */

        case CF_INT:
            if (CPU == CPU_65816) {
                AddCodeLine("cmp #$0000");
                break;
            }

            AddCodeLine ("stx tmp1");
            AddCodeLine ("ora tmp1");
            break;

        case CF_LONG:
            if (CPU == CPU_65816) {
                /* __tst32 sets Z for "A == 0 and X == 0" and leaves A and
                ** X untouched.
                */
                AddCodeLine ("jsr __tst32");
                break;
            }

            if (flags & CF_UNSIGNED) {
                AddCodeLine ("jsr utsteax");
            } else {
                AddCodeLine ("jsr tsteax");
            }
            break;

        default:
            typeerror (flags);

    }
}



void g_push (unsigned flags, unsigned long val)
/* Push the primary register or a constant value onto the stack */
{
    if (Target == TGT_UCGS) {
        /* Software stack: allocate a slot below SSP and store through the
        ** cell pointer. Constants are materialised into the primary with
        ** g_getimmed first; this keeps char/short slots zero/sign extended
        ** by the same rules as g_putlocal.
        */
        if (flags & CF_CONST) {
            if ((flags & CF_TYPEMASK) == CF_FLOAT) {
                typeerror (flags);
            } else {
                /* Every value class occupies a four byte slot. For the
                ** narrow types g_getimmed produces the sign or zero
                ** extended 32 bit form in the primary register, so the
                ** slot content is the promoted value; a short travels
                ** as its extended halfword in exactly the same shape.
                */
                g_getimmed (flags, val, 0);
                UCGS_Push4 ();
            }
        } else {
            switch (flags & CF_TYPEMASK) {
                case CF_CHAR:
                case CF_SHORT:
                case CF_INT:
                case CF_LONG:
                    UCGS_Push4 ();
                    break;
                default:
                    typeerror (flags);
                    break;
            }
        }
        push (flags);
        return;
    }
    if (CPU == CPU_65816) {
        if (flags & CF_CONST && (flags & CF_TYPEMASK) != CF_LONG) {
            /* constant 8 or 16 bit value */
            AddCodeLine("pea $%04x", (uint16_t) val);
        } else {
            /* value is not 16/8 bit or not constant */

            if (flags & CF_CONST) {
                /* constant 32 value: load into primary register */
                g_getimmed(flags, val, 0);
            }

            /* push primary register */
            switch (flags & CF_TYPEMASK) {
                case CF_CHAR:
                    /* fall-through: for the stack char (8 bit) is handled as int (16 bit) */
                case CF_INT:
                    AddCodeLine("pha");
                    break;
                case CF_LONG:
                    AddCodeLine("phx");
                    AddCodeLine("pha");
                    break;
                default:
                    typeerror(flags);
            }
        }

        /* adjust stack offset */
        push(flags);

        return;
    }

    if (flags & CF_CONST && (flags & CF_TYPEMASK) != CF_LONG) {

        /* We have a constant 8 or 16 bit value */
        if ((flags & CF_TYPEMASK) == CF_CHAR && (flags & CF_FORCECHAR)) {

            /* Handle as 8 bit value */
            AddCodeLine ("lda #$%02X", (unsigned char) val);
            AddCodeLine ("jsr pusha");

        } else {

            /* Handle as 16 bit value */
            g_getimmed (flags, val, 0);
            AddCodeLine ("jsr pushax");
        }

    } else {

        /* Value is not 16 bit or not constant */
        if (flags & CF_CONST) {
            /* Constant 32 bit value, load into eax */
            g_getimmed (flags, val, 0);
        }

        /* Push the primary register */
        switch (flags & CF_TYPEMASK) {

            case CF_CHAR:
                if (flags & CF_FORCECHAR) {
                    /* Handle as char */
                    AddCodeLine ("jsr pusha");
                    break;
                }
                /* FALL THROUGH */
            case CF_INT:
                AddCodeLine ("jsr pushax");
                break;

            case CF_LONG:
                AddCodeLine ("jsr pusheax");
                break;

            default:
                typeerror (flags);

        }

    }

    /* Adjust the stack offset */
    push (flags);
}



void g_swap (unsigned flags)
/* Swap the primary register and the top of the stack. flags give the type
** of *both* values (must have same size).
*/
{
    if (CPU == CPU_65816) {
        /* Fixed direct page scratch slots, see the crt0.s header:
        ** $E0/$E1 = indirect call target, $E2..$E9 = swap staging.
        */
        switch (flags & CF_TYPEMASK) {

            case CF_CHAR:
            case CF_INT:
                /* Exchange the 16 bit primary (entirely in A) with the
                ** word at the top of the hardware stack. X untouched.
                ** Two staging words: one holds the old primary until it
                ** is written to the stack, the other the old TOS until
                ** it becomes the new primary.
                */
                AddCodeLine ("sta $00E2");
                AddCodeLine ("lda $1,s");
                AddCodeLine ("sta $00E4");
                AddCodeLine ("lda $00E2");
                AddCodeLine ("sta $1,s");
                AddCodeLine ("lda $00E4");
                break;

            case CF_LONG:
                /* Exchange the 32 bit primary (A = low, X = high) with the
                ** two words at the top of the stack. Staging through the
                ** direct page leaves the stack depth, and with it the
                ** return address, exactly as it was. The two stack words
                ** live at $1,s and $3,s — NOT at $5,s/$7,s.
                */
                AddCodeLine ("sta $00E2");
                AddCodeLine ("stx $00E4");
                AddCodeLine ("lda $1,s");
                AddCodeLine ("sta $00E6");
                AddCodeLine ("lda $3,s");
                AddCodeLine ("sta $00E8");
                AddCodeLine ("lda $00E2");
                AddCodeLine ("sta $1,s");
                AddCodeLine ("lda $00E4");
                AddCodeLine ("sta $3,s");
                AddCodeLine ("lda $00E6");
                AddCodeLine ("ldx $00E8");
                break;

            default:
                typeerror (flags);

        }
        return;
    }

    switch (flags & CF_TYPEMASK) {

        case CF_CHAR:
        case CF_INT:
            AddCodeLine ("jsr swapstk");
            break;

        case CF_LONG:
            AddCodeLine ("jsr swapestk");
            break;

        default:
            typeerror (flags);

    }
}



void g_call (unsigned Flags, const char* Label, unsigned ArgSize)
/* Call the specified subroutine name */
{
    if (CPU == CPU_65816) {
        /* The caller always pops. ArgSize is the exact number of bytes
        ** pushed, so it is correct even when the front end did not have a
        ** prototype (CF_FIXARGC clear); variadic functions are rejected
        ** by the parser on this target.
        */
        AddCodeLine("jsr _%s", Label);

        g_drop(ArgSize);
        StackPtr += ArgSize;

        return;
    }

    if ((Flags & CF_FIXARGC) == 0) {
        /* Pass the argument count */
        AddCodeLine ("ldy #$%02X", ArgSize);
    }
    AddCodeLine ("jsr _%s", Label);
    StackPtr += ArgSize;                /* callee pops args */
}



void g_callind (unsigned Flags, unsigned ArgSize, int Offs)
/* Call subroutine indirect */
{
    if (Target == TGT_UCGS) {
        /* The call target slot is the 3 byte fptr cell $E0/$E1/$E2; the
        ** lib carries __callind (jmp [abs] trampoline, DP indirect).
        */
        if (Flags & CF_LOCAL) {
            /* A:X may hold the live last argument: stash it across the
            ** slot load (the slot moves with the frame, not the HW stack).
            */
            AddCodeLine ("sta $EE");
            AddCodeLine ("stx $F0");
            Offs -= StackPtr;
            UCGS_LdA (Offs);
            AddCodeLine ("sta $E0");
            UCGS_LdA (Offs + 2);
            AddCodeLine ("and #$00FF");
            AddCodeLine ("sta $E2");
            AddCodeLine ("lda $EE");
            AddCodeLine ("ldx $F0");
        } else {
            AddCodeLine ("sta $E0");
            AddCodeLine ("txa");
            AddCodeLine ("and #$00FF");
            AddCodeLine ("sta $E2");
        }
        AddCodeLine ("jsr __callind");

        /* The caller pops the arguments */
        g_drop (ArgSize);
        StackPtr += ArgSize;
        return;
    }
    if (CPU == CPU_65816) {

        if (Flags & CF_LOCAL) {
            /* The function pointer sits on the stack under the arguments.
            ** The last argument of a fastcall is still live in the
            ** primary, so it must survive the load of the pointer slot.
            ** The pha shifts the stack down by two bytes, the slot moves
            ** with it, hence offset + 3 instead of + 1.
            */
            AddCodeLine ("pha");
            Offs -= StackPtr;
            CheckLocalOffs (Offs);
            AddCodeLine ("lda $%02x,s", (unsigned short) (Offs + 3));
            AddCodeLine ("sta $00E0");
            AddCodeLine ("pla");
        } else {
            /* Store the 16 bit target address into the data page scratch slot
            ** and enter the trampoline with jsr. The hardware stack then holds
            ** the same two byte return address as for a direct call, so the
            ** callee can end with rts.
            */
            /* Fixed direct page slot for the call target (crt0.s owns the map) */
            AddCodeLine ("sta $00E0");
        }
        AddCodeLine ("jsr __callind");

        /* The caller pops the arguments */
        g_drop (ArgSize);
        StackPtr += ArgSize;
        return;
    }

    if ((Flags & CF_LOCAL) == 0) {
        /* Address is in a/x */
        if ((Flags & CF_FIXARGC) == 0) {
            /* Pass arg count */
            AddCodeLine ("ldy #$%02X", ArgSize);
        }
        AddCodeLine ("jsr callax");
    } else {
        /* The address is on stack, offset is on Val */
        Offs -= StackPtr;
        CheckLocalOffs (Offs);
        AddCodeLine ("pha");
        AddCodeLine ("ldy #$%02X", Offs);
        AddCodeLine ("lda (sp),y");
        AddCodeLine ("sta jmpvec+1");
        AddCodeLine ("iny");
        AddCodeLine ("lda (sp),y");
        AddCodeLine ("sta jmpvec+2");
        AddCodeLine ("pla");
        AddCodeLine ("jsr jmpvec");
    }

    /* Callee pops args */
    StackPtr += ArgSize;
}



void g_jump (unsigned Label)
/* Jump to specified internal label number */
{
    AddCodeLine ("jmp %s", LocalLabelName (Label));
}



void g_truejump (unsigned flags attribute ((unused)), unsigned label)
/* Jump to label if zero flag clear */
{
    if (CPU == CPU_65816) {
        /* The 65816 has no 16-bit relative conditional branch, the
        ** assembler does not widen branches and it doesn't know the Jcc
        ** pseudo mnemonics, so jump over an absolute jump with the
        ** inverse short branch. The skip label distance is fixed.
        */
        unsigned L = GetLocalLabel ();
        AddCodeLine ("beq %s", LocalLabelName (L));
        AddCodeLine ("jmp %s", LocalLabelName (label));
        g_defcodelabel (L);
        return;
    }
    AddCodeLine ("jne %s", LocalLabelName (label));
}



void g_falsejump (unsigned flags attribute ((unused)), unsigned label)
/* Jump to label if zero flag set */
{
    if (CPU == CPU_65816) {
        /* See g_truejump() above */
        unsigned L = GetLocalLabel ();
        AddCodeLine ("bne %s", LocalLabelName (L));
        AddCodeLine ("jmp %s", LocalLabelName (label));
        g_defcodelabel (L);
        return;
    }
    AddCodeLine ("jeq %s", LocalLabelName (label));
}


void g_lateadjustSP (unsigned label)
/* Adjust stack based on non-immediate data */
{
    if (CPU == CPU_65816) {
        /* The caller pops the exact ArgSize with g_drop right after the
        ** call, so the hardware stack pointer is already balanced here.
        */
        return;
    }

    AddCodeLine ("pha");
    AddCodeLine ("lda %s", LocalLabelName (label));
    AddCodeLine ("clc");
    AddCodeLine ("adc sp");
    AddCodeLine ("sta sp");
    AddCodeLine ("lda %s+1", LocalLabelName (label));
    AddCodeLine ("adc sp+1");
    AddCodeLine ("sta sp+1");
    AddCodeLine ("pla");
}

void g_drop (unsigned Space)
/* Drop space allocated on the stack */
{
    if (Target == TGT_UCGS) {
        UCGS_AddSSP ((int) Space);
        return;
    }
    if (CPU == CPU_65816) {
        if (Space % 2 == 1) {
            /* make space 2-byte aligned */
            AddCodeLine("phb");
            Space += 1;
        }

        /* TODO: implement more efficiently for large @Space */
        for (unsigned int i = 0; i < Space; i += 2) {
            /* XXX: assumes that Y is unimportant */
            AddCodeLine("ply");
        }

        return;
    }

    if (Space > 255) {
        /* Inline the code since calling addysp repeatedly is quite some
        ** overhead.
        */
        AddCodeLine ("pha");
        AddCodeLine ("lda #$%02X", (unsigned char) Space);
        AddCodeLine ("clc");
        AddCodeLine ("adc sp");
        AddCodeLine ("sta sp");
        AddCodeLine ("lda #$%02X", (unsigned char) (Space >> 8));
        AddCodeLine ("adc sp+1");
        AddCodeLine ("sta sp+1");
        AddCodeLine ("pla");
    } else if (Space > 8) {
        AddCodeLine ("ldy #$%02X", Space);
        AddCodeLine ("jsr addysp");
    } else if (Space != 0) {
        AddCodeLine ("jsr incsp%u", Space);
    }
}



void g_space (int Space)
/* Create or drop space on the stack */
{
    if (Target == TGT_UCGS) {
        /* Contents of freshly created space are undefined, mirroring the
        ** apple2gs 65816 path.
        */
        UCGS_AddSSP (-Space);
        return;
    }
    if (CPU == CPU_65816) {
        if (Space < 0) {
            /* this is actually a drop operation */
            g_drop(-Space);
        } else if (Space > 16) {
            /* Create the space by pushing copies of the primary. Like the
            ** 6502 addysp path the contents are undefined; pha disturbs
            ** neither the primary, the index registers nor the flags. An
            ** odd size must reserve exactly Space bytes, so the odd byte
            ** is padded the same way the small case and g_drop do: one
            ** phb pushes the single pad byte. Rounding up with a second
            ** pha instead (the old (Space + 1) / 2) reserved one byte more
            ** than the frame bookkeeping accounted for, so the epilogue's
            ** drop came out one byte short and rts pulled a misaligned
            ** return address for every odd frame above 16 bytes.
            */
            if (Space % 2 == 1) {
                AddCodeLine("phb");
                Space -= 1;
            }

            unsigned Count = Space / 2;
            while (Count--) {
                AddCodeLine ("pha");
            }

        } else if (Space != 0) {
            if (Space % 2 == 1) {
                AddCodeLine("phb");
                Space -= 1;
            }

            for (int i = 0; i < Space; i += 2) {
                /* simply push garbage */
                AddCodeLine("pha");
            }
        }

        return;
    }

    if (Space < 0) {
        /* This is actually a drop operation */
        g_drop (-Space);
    } else if (Space > 255) {
        /* Inline the code since calling subysp repeatedly is quite some
        ** overhead.
        */
        AddCodeLine ("pha");
        AddCodeLine ("lda sp");
        AddCodeLine ("sec");
        AddCodeLine ("sbc #$%02X", (unsigned char) Space);
        AddCodeLine ("sta sp");
        AddCodeLine ("lda sp+1");
        AddCodeLine ("sbc #$%02X", (unsigned char) (Space >> 8));
        AddCodeLine ("sta sp+1");
        AddCodeLine ("pla");
    } else if (Space > 8) {
        AddCodeLine ("ldy #$%02X", Space);
        AddCodeLine ("jsr subysp");
    } else if (Space != 0) {
        AddCodeLine ("jsr decsp%u", Space);
    }
}



void g_cstackcheck (void)
/* Check for a C stack overflow */
{
    if (CPU == CPU_65816) {
        /* No stack overflow check in the 65816 port */
        return;
    }

    AddCodeLine ("jsr cstkchk");
}



void g_stackcheck (void)
/* Check for a stack overflow */
{
    if (CPU == CPU_65816) {
        /* No stack overflow check in the 65816 port */
        return;
    }

    AddCodeLine ("jsr stkchk");
}



void g_add (unsigned flags, unsigned long val)
/* Primary = TOS + Primary */
{
    if (Target == TGT_UCGS) {
        /* With CF_CONST the primary is the lhs and val the rhs; without
        ** it the lhs sits in the primary and the rhs occupies the slot at
        ** [SSP] that g_push wrote. The rhs slot is removed by advancing
        ** SSP; pop() mirrors that in the compiler-side bookkeeping.
        */
        if ((flags & CF_TYPEMASK) == CF_CHAR) {
            if (flags & CF_CONST) {
                AddCodeLine ("clc");
                AddCodeLine ("adc #$%04X", (unsigned short) val);
            } else {
                AddCodeLine ("sta $F6");
                UCGS_LdA (0);
                AddCodeLine ("clc");
                AddCodeLine ("adc $F6");
                UCGS_AddSSP (4);
                pop (CF_CHAR);
            }
            g_regchar (flags);
            return;
        }

        switch (flags & CF_TYPEMASK) {
            case CF_INT:
            case CF_LONG:
                if (flags & CF_CONST) {
                    AddCodeLine ("clc");
                    AddCodeLine ("adc #$%04X", (unsigned short) val);
                    AddCodeLine ("sta $EE");
                    AddCodeLine ("txa");
                    AddCodeLine ("adc #$%04X", (unsigned short) (val >> 16));
                    AddCodeLine ("tax");
                    AddCodeLine ("lda $EE");
                } else {
                    AddCodeLine ("sta $F6");
                    AddCodeLine ("stx $F8");
                    UCGS_Stage (0);
                    AddCodeLine ("jsr __ldcell");
                    AddCodeLine ("sta $EE");
                    UCGS_Stage (2);
                    AddCodeLine ("jsr __ldcell");
                    AddCodeLine ("sta $F0");
                    AddCodeLine ("lda $F6");
                    AddCodeLine ("clc");
                    AddCodeLine ("adc $EE");
                    AddCodeLine ("sta $EE");
                    AddCodeLine ("lda $F8");
                    AddCodeLine ("adc $F0");
                    AddCodeLine ("tax");
                    AddCodeLine ("lda $EE");
                    UCGS_AddSSP (4);
                    pop (flags & ~CF_CONST);
                }
                break;
            default:
                typeerror (flags);
        }
        return;
    }

    if (CPU == CPU_65816) {
        /* NOTE: with CF_CONST the lhs is still in the primary register and
        ** val holds the rhs; without CF_CONST the lhs sits on the stack and
        ** the rhs is in the primary register.
        */
        if ((flags & CF_TYPEMASK) == CF_CHAR) {
            /* Char arithmetic is done 16-bit and normalized afterwards */
            if (flags & CF_CONST) {
                AddCodeLine("clc");
                AddCodeLine("adc #$%04X", (unsigned short) val);
            } else {
                AddCodeLine("clc");
                AddCodeLine("adc $1,s");
                AddCodeLine("ply");              /* cleanup stack */
                pop(CF_CHAR);
            }
            g_regchar (flags);
            return;
        }

        switch (flags & CF_TYPEMASK) {
            case CF_INT:
                if (flags & CF_CONST) {
                    AddCodeLine("clc");
                    AddCodeLine("adc #$%04X", (unsigned short) val);
                } else {
                    AddCodeLine("clc");
                    AddCodeLine("adc $1,s");
                    AddCodeLine("ply");          /* cleanup stack */
                    pop(CF_INT);
                }
                break;
            case CF_LONG:
                if (flags & CF_CONST) {
                    AddCodeLine("clc");
                    AddCodeLine("adc #$%04X", (unsigned short) val);
                    AddCodeLine("pha");
                    AddCodeLine("txa");
                    AddCodeLine("adc #$%04X", (unsigned short) (val >> 16));
                    AddCodeLine("tax");
                    AddCodeLine("pla");
                } else {
                    AddCodeLine("clc");
                    AddCodeLine("adc $1,s");     /* TOS low word */
                    AddCodeLine("pha");
                    AddCodeLine("txa");
                    AddCodeLine("adc $5,s");     /* TOS high word: the pha
                    ** shifted the stack by 2, so the high word moved from
                    ** $3,s to $5,s. */
                    AddCodeLine("tax");
                    AddCodeLine("pla");
                    AddCodeLine("ply");          /* cleanup stack */
                    AddCodeLine("ply");
                    pop(CF_LONG);
                }
                break;
            default:
                typeerror(flags);
                break;
        }

        return;
    }

    static const char* const ops[4] = {
        "tosaddax", "tosaddax", "tosaddeax", "tosaddeax"
    };

    if (flags & CF_CONST) {
        flags &= ~CF_FORCECHAR; /* Handle chars as ints */
        g_push (flags & ~CF_CONST, 0);
    }
    oper (flags, val, ops);
}



void g_sub (unsigned flags, unsigned long val)
/* Primary = TOS - Primary */
{
    if (Target == TGT_UCGS) {
        /* Same convention as g_add: CF_CONST keeps the lhs in the primary
        ** and val is the rhs; otherwise the lhs is the slot at [SSP] and
        ** the primary holds the rhs. Result = lhs - rhs.
        */
        if ((flags & CF_TYPEMASK) == CF_CHAR) {
            if (flags & CF_CONST) {
                AddCodeLine ("sec");
                AddCodeLine ("sbc #$%04X", (unsigned short) val);
            } else {
                /* [SSP] - primary: spill rhs, load lhs slot, subtract. */
                AddCodeLine ("sta $F6");
                UCGS_LdA (0);
                AddCodeLine ("sec");
                AddCodeLine ("sbc $F6");
                UCGS_AddSSP (4);
                pop (CF_CHAR);
            }
            g_regchar (flags);
            return;
        }

        switch (flags & CF_TYPEMASK) {
            case CF_INT:
            case CF_LONG:
                if (flags & CF_CONST) {
                    AddCodeLine ("sec");
                    AddCodeLine ("sbc #$%04X", (unsigned short) val);
                    AddCodeLine ("sta $EE");
                    AddCodeLine ("txa");
                    AddCodeLine ("sbc #$%04X", (unsigned short) (val >> 16));
                    AddCodeLine ("tax");
                    AddCodeLine ("lda $EE");
                } else {
                    /* [SSP] - primary */
                    AddCodeLine ("sta $F6");
                    AddCodeLine ("stx $F8");
                    UCGS_Stage (0);
                    AddCodeLine ("jsr __ldcell");
                    AddCodeLine ("sta $EE");
                    UCGS_Stage (2);
                    AddCodeLine ("jsr __ldcell");
                    AddCodeLine ("sta $F0");
                    AddCodeLine ("lda $EE");
                    AddCodeLine ("sec");
                    AddCodeLine ("sbc $F6");
                    AddCodeLine ("sta $EE");
                    AddCodeLine ("lda $F0");
                    AddCodeLine ("sbc $F8");
                    AddCodeLine ("tax");
                    AddCodeLine ("lda $EE");
                    UCGS_AddSSP (4);
                    pop (flags & ~CF_CONST);
                }
                break;
            default:
                typeerror (flags);
        }
        return;
    }

    if (CPU == CPU_65816) {
        /* NOTE: with CF_CONST the lhs is still in the primary register and
        ** val holds the rhs; without CF_CONST the lhs sits on the stack and
        ** the rhs is in the primary register. In both cases the result is
        ** lhs - rhs.
        */
        if ((flags & CF_TYPEMASK) == CF_CHAR) {
            /* Char arithmetic is done 16-bit and normalized afterwards */
            if (flags & CF_CONST) {
                AddCodeLine("sec");
                AddCodeLine("sbc #$%04X", (unsigned short) val);
            } else {
                /* TOS - primary = ~primary + TOS + 1 */
                AddCodeLine("eor #$FFFF");
                AddCodeLine("clc");
                AddCodeLine("adc $1,s");
                AddCodeLine("ply");              /* cleanup stack */
                AddCodeLine("clc");
                AddCodeLine("adc #$0001");
                pop(CF_CHAR);
            }
            g_regchar (flags);
            return;
        }

        switch (flags & CF_TYPEMASK) {
            case CF_INT:
                if (flags & CF_CONST) {
                    AddCodeLine("sec");
                    AddCodeLine("sbc #$%04X", (unsigned short) val);
                } else {
                    /* TOS - primary = ~primary + TOS + 1 */
                    AddCodeLine("eor #$FFFF");
                    AddCodeLine("clc");
                    AddCodeLine("adc $1,s");
                    AddCodeLine("clc");
                    AddCodeLine("adc #$0001");
                    AddCodeLine("ply");          /* cleanup stack */
                    pop(CF_INT);
                }
                break;
            case CF_LONG:
                if (flags & CF_CONST) {
                    AddCodeLine("sec");
                    AddCodeLine("sbc #$%04X", (unsigned short) val);
                    AddCodeLine("pha");
                    AddCodeLine("txa");
                    AddCodeLine("sbc #$%04X", (unsigned short) (val >> 16));
                    AddCodeLine("tax");
                    AddCodeLine("pla");
                } else {
                    /* Negate primary (~+1), then add TOS */
                    AddCodeLine("eor #$FFFF");
                    AddCodeLine("clc");
                    AddCodeLine("adc #$0001");
                    AddCodeLine("pha");
                    AddCodeLine("txa");
                    AddCodeLine("eor #$FFFF");
                    AddCodeLine("adc #$0000");
                    AddCodeLine("tax");
                    AddCodeLine("pla");
                    AddCodeLine("clc");
                    AddCodeLine("adc $1,s");     /* TOS low word */
                    AddCodeLine("pha");
                    AddCodeLine("txa");
                    AddCodeLine("adc $5,s");     /* TOS high word: the pha
                    ** shifted the stack by 2, so the high word moved from
                    ** $3,s to $5,s. */
                    AddCodeLine("tax");
                    AddCodeLine("pla");
                    AddCodeLine("ply");          /* cleanup stack */
                    AddCodeLine("ply");
                    pop(CF_LONG);
                }
                break;
            default:
                typeerror(flags);
                break;
        }

        return;
    }

    static const char* const ops[4] = {
        "tossubax", "tossubax", "tossubeax", "tossubeax"
    };

    if (flags & CF_CONST) {
        flags &= ~CF_FORCECHAR; /* Handle chars as ints */
        g_push (flags & ~CF_CONST, 0);
    }
    oper (flags, val, ops);
}



void g_rsub (unsigned flags, unsigned long val)
/* Primary = Primary - TOS */
{
    if (CPU == CPU_65816) {
        Internal("g_rsub not implemented for 65816");
    }

    static const char* const ops[4] = {
        "tosrsubax", "tosrsubax", "tosrsubeax", "tosrsubeax"
    };
    oper (flags, val, ops);
}



void g_mul (unsigned flags, unsigned long val)
/* Primary = TOS * Primary */
{
    if (Target == TGT_UCGS) {
        /* Frozen software stack ABI: operands travel in slots at
        ** [SSP], results in the primary register. The lib entries keep
        ** the truncated low word of the product, so signed and
        ** unsigned operands share one entry per size. Multiplication
        ** is commutative, so the const form may push the left hand
        ** side into a slot first and load the constant as multiplier.
        */
        switch (flags & CF_TYPEMASK) {

            case CF_CHAR:
            case CF_INT:
                if (flags & CF_CONST) {
                    UCGS_Push2 ();              /* left hand side */
                    AddCodeLine ("lda #$%04X", (unsigned short) val);
                    AddCodeLine ("jsr __mul16");
                    UCGS_AddSSP (2);
                } else {
                    AddCodeLine ("jsr __mul16");
                    UCGS_AddSSP (sizeofarg (flags));
                    pop (flags);
                }
                if ((flags & CF_TYPEMASK) == CF_CHAR) {
                    g_regchar (flags);
                }
                return;

            case CF_LONG:
                if (flags & CF_CONST) {
                    UCGS_Push4 ();              /* left hand side */
                    AddCodeLine ("lda #$%04X", (unsigned short) val);
                    AddCodeLine ("ldx #$%04X", (unsigned short) (val >> 16));
                    AddCodeLine ("jsr __mul32");
                    UCGS_AddSSP (4);
                } else {
                    AddCodeLine ("jsr __mul32");
                    UCGS_AddSSP (sizeofarg (flags));
                    pop (flags);
                }
                return;

            default:
                typeerror (flags);
                return;
        }
    }
    if (CPU == CPU_65816) {
        /* Multiply by a shift and add loop in a library subroutine. The
        ** truncated low word of the product only depends on the low bits
        ** of the operands, so signed and unsigned operands use the same
        ** routines.
        */
        switch (flags & CF_TYPEMASK) {

            case CF_CHAR:
            case CF_INT:
                if (flags & CF_CONST) {
                    /* The left hand side is in the primary register while
                    ** the push was removed. Multiplication is commutative:
                    ** push the left hand side and multiply the constant by
                    ** it; the subroutine finds the pushed value on its own
                    ** stack frame at $3,s.
                    */
                    AddCodeLine ("pha");
                    AddCodeLine ("lda #$%04X", (unsigned short) val);
                    AddCodeLine ("jsr __mul16");
                    AddCodeLine ("ply");           /* discard the left hand side */
                } else {
                    /* The left hand side sits on the stack below the return
                    ** address, the right hand side is in A.
                    */
                    AddCodeLine ("jsr __mul16");
                    AddCodeLine ("ply");           /* discard the left hand side */
                    pop (flags);
                }
                break;

            case CF_LONG:
                if (flags & CF_CONST) {
                    /* Same trick as above for longs: push high word first,
                    ** so the low word ends up at $1,s; then load the
                    ** constant as the right hand side.
                    */
                    AddCodeLine ("phx");
                    AddCodeLine ("pha");
                    AddCodeLine ("ldx #$%04X", (unsigned short) (val >> 16));
                    AddCodeLine ("lda #$%04X", (unsigned short) val);
                    AddCodeLine ("jsr __mul32");
                    AddCodeLine ("ply");           /* discard the left hand side */
                    AddCodeLine ("ply");
                } else {
                    AddCodeLine ("jsr __mul32");
                    AddCodeLine ("ply");           /* discard the left hand side */
                    AddCodeLine ("ply");
                    pop (flags);
                }
                break;

            default:
                typeerror (flags);
                break;
        }
        return;
    }

    static const char* const ops[4] = {
        "tosmulax", "tosumulax", "tosmuleax", "tosumuleax"
    };

    int p2;

    /* Do strength reduction if the value is constant and a power of two */
    if (flags & CF_CONST && (p2 = PowerOf2 (val)) >= 0) {
        /* Generate a shift instead */
        g_asl (flags, p2);
        return;
    }

    /* If the right hand side is const, the lhs is not on stack but still
    ** in the primary register.
    */
    if (flags & CF_CONST) {

        switch (flags & CF_TYPEMASK) {

            case CF_CHAR:
                if (flags & CF_FORCECHAR) {
                    /* Handle some special cases */
                    switch (val) {

                        case 3:
                            AddCodeLine ("sta tmp1");
                            AddCodeLine ("asl a");
                            AddCodeLine ("clc");
                            AddCodeLine ("adc tmp1");
                            return;

                        case 5:
                            AddCodeLine ("sta tmp1");
                            AddCodeLine ("asl a");
                            AddCodeLine ("asl a");
                            AddCodeLine ("clc");
                            AddCodeLine ("adc tmp1");
                            return;

                        case 6:
                            AddCodeLine ("sta tmp1");
                            AddCodeLine ("asl a");
                            AddCodeLine ("clc");
                            AddCodeLine ("adc tmp1");
                            AddCodeLine ("asl a");
                            return;

                        case 10:
                            AddCodeLine ("sta tmp1");
                            AddCodeLine ("asl a");
                            AddCodeLine ("asl a");
                            AddCodeLine ("clc");
                            AddCodeLine ("adc tmp1");
                            AddCodeLine ("asl a");
                            return;
                    }
                }
                /* FALLTHROUGH */

            case CF_INT:
                switch (val) {
                    case 3:
                        AddCodeLine ("jsr mulax3");
                        return;
                    case 5:
                        AddCodeLine ("jsr mulax5");
                        return;
                    case 6:
                        AddCodeLine ("jsr mulax6");
                        return;
                    case 7:
                        AddCodeLine ("jsr mulax7");
                        return;
                    case 9:
                        AddCodeLine ("jsr mulax9");
                        return;
                    case 10:
                        AddCodeLine ("jsr mulax10");
                        return;
                }
                break;

            case CF_LONG:
                break;

            default:
                typeerror (flags);
        }

        /* If we go here, we didn't emit code. Push the lhs on stack and fall
        ** into the normal, non-optimized stuff.
        */
        flags &= ~CF_FORCECHAR; /* Handle chars as ints */
        g_push (flags & ~CF_CONST, 0);

    }

    /* Use long way over the stack */
    oper (flags, val, ops);
}



void g_div (unsigned flags, unsigned long val)
/* Primary = TOS / Primary */
{
    if (Target == TGT_UCGS) {
        /* Frozen software stack ABI: the dividend travels in a slot at
        ** [SSP], the divisor arrives in the primary register. The
        ** signed lib entries truncate toward zero and the remainder
        ** follows the dividend. Power of two strength reduction is
        ** deliberately skipped: shift-subtract long division is the
        ** only shape that keeps remainder sign rules uniform, and a
        ** shift shortcut would change rounding for negative dividends.
        */
        const char* Name16 = (flags & CF_UNSIGNED)? "__udiv16" : "__div16";
        const char* Name32 = (flags & CF_UNSIGNED)? "__udiv32" : "__div32";

        switch (flags & CF_TYPEMASK) {

            case CF_CHAR:
            case CF_INT:
                if (flags & CF_CONST) {
                    UCGS_Push2 ();              /* dividend first */
                    AddCodeLine ("lda #$%04X", (unsigned short) val);
                    AddCodeLine ("jsr %s", Name16);
                    UCGS_AddSSP (2);
                } else {
                    AddCodeLine ("jsr %s", Name16);
                    UCGS_AddSSP (sizeofarg (flags));
                    pop (flags);
                }
                if ((flags & CF_TYPEMASK) == CF_CHAR) {
                    g_regchar (flags);
                }
                return;

            case CF_LONG:
                if (flags & CF_CONST) {
                    UCGS_Push4 ();              /* dividend first */
                    AddCodeLine ("lda #$%04X", (unsigned short) val);
                    AddCodeLine ("ldx #$%04X", (unsigned short) (val >> 16));
                    AddCodeLine ("jsr %s", Name32);
                    UCGS_AddSSP (4);
                } else {
                    AddCodeLine ("jsr %s", Name32);
                    UCGS_AddSSP (sizeofarg (flags));
                    pop (flags);
                }
                return;

            default:
                typeerror (flags);
                return;
        }
    }
    if (CPU == CPU_65816) {
        /* Library subroutines implement division with truncation
        ** towards zero. Power of two strength reduction is skipped on
        ** purpose: an arithmetic shift rounds towards minus infinity
        ** and would change the result for negative dividends.
        */
        const char* Name16 = (flags & CF_UNSIGNED)? "__udiv16" : "__div16";
        const char* Name32 = (flags & CF_UNSIGNED)? "__udiv32" : "__div32";
        switch (flags & CF_TYPEMASK) {

            case CF_CHAR:
            case CF_INT:
                if (flags & CF_CONST) {
                    /* The dividend is in the primary register and the
                    ** divisor is the constant: push the dividend, then
                    ** load the divisor into A. The subroutine picks the
                    ** dividend up from $3,s below its return address.
                    */
                    AddCodeLine ("pha");
                    AddCodeLine ("lda #$%04X", (unsigned short) val);
                    AddCodeLine ("jsr %s", Name16);
                    AddCodeLine ("ply");           /* discard the dividend */
                } else {
                    /* The dividend sits on the stack below the return
                    ** address, the divisor is in A.
                    */
                    AddCodeLine ("jsr %s", Name16);
                    AddCodeLine ("ply");           /* discard the dividend */
                    pop (flags);
                }
                break;

            case CF_LONG:
                if (flags & CF_CONST) {
                    /* Push the dividend high word first, so the low word
                    ** ends up at $1,s; then load the constant divisor.
                    */
                    AddCodeLine ("phx");
                    AddCodeLine ("pha");
                    AddCodeLine ("ldx #$%04X", (unsigned short) (val >> 16));
                    AddCodeLine ("lda #$%04X", (unsigned short) val);
                    AddCodeLine ("jsr %s", Name32);
                    AddCodeLine ("ply");           /* discard the dividend */
                    AddCodeLine ("ply");
                } else {
                    AddCodeLine ("jsr %s", Name32);
                    AddCodeLine ("ply");           /* discard the dividend */
                    AddCodeLine ("ply");
                    pop (flags);
                }
                break;

            default:
                typeerror (flags);
                break;
        }
        return;
    }

    static const char* const ops[4] = {
        "tosdivax", "tosudivax", "tosdiveax", "tosudiveax"
    };

    /* Do strength reduction if the value is constant and a power of two */
    int p2;
    if ((flags & CF_CONST) && (p2 = PowerOf2 (val)) >= 0) {
        /* Generate a shift instead */
        g_asr (flags, p2);
    } else {
        /* Generate a division */
        if (flags & CF_CONST) {
            /* lhs is not on stack */
            flags &= ~CF_FORCECHAR;     /* Handle chars as ints */
            g_push (flags & ~CF_CONST, 0);
        }
        oper (flags, val, ops);
    }
}



void g_mod (unsigned flags, unsigned long val)
/* Primary = TOS % Primary */
{
    if (Target == TGT_UCGS) {
        /* Same frozen ABI shape as g_div: remainder slot contract and
        ** primary-register result. The signed lib entry returns a
        ** remainder that follows the sign of the dividend, matching C;
        ** strength reduction is skipped for the same rounding reason
        ** g_div gives.
        */
        const char* Name16 = (flags & CF_UNSIGNED)? "__umod16" : "__mod16";
        const char* Name32 = (flags & CF_UNSIGNED)? "__umod32" : "__mod32";

        switch (flags & CF_TYPEMASK) {

            case CF_CHAR:
            case CF_INT:
                if (flags & CF_CONST) {
                    UCGS_Push2 ();              /* dividend first */
                    AddCodeLine ("lda #$%04X", (unsigned short) val);
                    AddCodeLine ("jsr %s", Name16);
                    UCGS_AddSSP (2);
                } else {
                    AddCodeLine ("jsr %s", Name16);
                    UCGS_AddSSP (sizeofarg (flags));
                    pop (flags);
                }
                if ((flags & CF_TYPEMASK) == CF_CHAR) {
                    g_regchar (flags);
                }
                return;

            case CF_LONG:
                if (flags & CF_CONST) {
                    UCGS_Push4 ();              /* dividend first */
                    AddCodeLine ("lda #$%04X", (unsigned short) val);
                    AddCodeLine ("ldx #$%04X", (unsigned short) (val >> 16));
                    AddCodeLine ("jsr %s", Name32);
                    UCGS_AddSSP (4);
                } else {
                    AddCodeLine ("jsr %s", Name32);
                    UCGS_AddSSP (sizeofarg (flags));
                    pop (flags);
                }
                return;

            default:
                typeerror (flags);
                return;
        }
    }
    if (CPU == CPU_65816) {
        /* Library subroutines, remainder follows the sign of the
        ** dividend like the division itself. The remainder is the same
        ** division run, so the arms mirror g_div with the mod entry.
        */
        const char* Name16 = (flags & CF_UNSIGNED)? "__umod16" : "__mod16";
        const char* Name32 = (flags & CF_UNSIGNED)? "__umod32" : "__mod32";
        switch (flags & CF_TYPEMASK) {

            case CF_CHAR:
            case CF_INT:
                if (flags & CF_CONST) {
                    AddCodeLine ("pha");
                    AddCodeLine ("lda #$%04X", (unsigned short) val);
                    AddCodeLine ("jsr %s", Name16);
                    AddCodeLine ("ply");           /* discard the dividend */
                } else {
                    AddCodeLine ("jsr %s", Name16);
                    AddCodeLine ("ply");           /* discard the dividend */
                    pop (flags);
                }
                break;

            case CF_LONG:
                if (flags & CF_CONST) {
                    AddCodeLine ("phx");
                    AddCodeLine ("pha");
                    AddCodeLine ("ldx #$%04X", (unsigned short) (val >> 16));
                    AddCodeLine ("lda #$%04X", (unsigned short) val);
                    AddCodeLine ("jsr %s", Name32);
                    AddCodeLine ("ply");           /* discard the dividend */
                    AddCodeLine ("ply");
                } else {
                    AddCodeLine ("jsr %s", Name32);
                    AddCodeLine ("ply");           /* discard the dividend */
                    AddCodeLine ("ply");
                    pop (flags);
                }
                break;

            default:
                typeerror (flags);
                break;
        }
        return;
    }

    static const char* const ops[4] = {
        "tosmodax", "tosumodax", "tosmodeax", "tosumodeax"
    };
    int p2;

    /* Check if we can do some cost reduction */
    if ((flags & CF_CONST) && (flags & CF_UNSIGNED) && val != 0xFFFFFFFF && (p2 = PowerOf2 (val)) >= 0) {
        /* We can do that with an AND operation */
        g_and (flags, val - 1);
    } else {
        /* Do it the hard way... */
        if (flags & CF_CONST) {
            /* lhs is not on stack */
            flags &= ~CF_FORCECHAR;     /* Handle chars as ints */
            g_push (flags & ~CF_CONST, 0);
        }
        oper (flags, val, ops);
    }
}



void g_or (unsigned flags, unsigned long val)
/* Primary = TOS | Primary */
{
    if (Target == TGT_UCGS) {
        /* Half-parallel merge: low halves first, then the slot restage
        ** plus two for the high halves. The helper frees the operand
        ** slot through the software stack pointer and pops the core
        ** bookkeeping; the result returns in the primary register.
        */
        UCGS_BitOp (flags, val, "ora");
        return;
    }
    if (CPU == CPU_65816) {
        if ((flags & CF_TYPEMASK) == CF_CHAR) {
            if (flags & CF_CONST) {
                AddCodeLine("ora #$%04x", (uint16_t)(val & 0xffff));
            } else {
                AddCodeLine("ora $1,s");
                AddCodeLine("ply");              /* cleanup stack */
                pop(CF_CHAR);
            }
            g_regchar (flags);
            return;
        }

        switch (flags & CF_TYPEMASK) {
            case CF_INT:
                if (flags & CF_CONST) {
                    AddCodeLine("ora #$%04x", (uint16_t)(val & 0xffff));
                } else {
                    AddCodeLine("ora $1,s");

                    /* cleanup the stack*/
                    AddCodeLine("ply");
                    pop(CF_INT);
                }
                break;
            case CF_LONG:
                if (flags & CF_CONST) {
                    AddCodeLine("ora #$%04x", (uint16_t)(val & 0xffff));
                    AddCodeLine("pha");
                    AddCodeLine("txa");
                    AddCodeLine("ora #$%04x", (uint16_t)(val >> 16));
                    AddCodeLine("tax");
                    AddCodeLine("pla");
                } else {
                    AddCodeLine("ora $1,s");     /* TOS low word */
                    AddCodeLine("pha");
                    AddCodeLine("txa");
                    AddCodeLine("ora $5,s");     /* TOS high word: the pha
                    ** shifted the stack by 2, so the high word moved from
                    ** $3,s to $5,s. */
                    AddCodeLine("tax");
                    AddCodeLine("pla");
                    AddCodeLine("ply");          /* cleanup stack */
                    AddCodeLine("ply");
                    pop(CF_LONG);
                }
                break;
            default:
                typeerror(flags);
        }

        return;
    }

    static const char* const ops[4] = {
        "tosorax", "tosorax", "tosoreax", "tosoreax"
    };

    /* If the right hand side is const, the lhs is not on stack but still
    ** in the primary register.
    */
    if (flags & CF_CONST) {

        switch (flags & CF_TYPEMASK) {

            case CF_CHAR:
                if (flags & CF_FORCECHAR) {
                    if ((val & 0xFF) != 0) {
                        AddCodeLine ("ora #$%02X", (unsigned char)val);
                    }
                    return;
                }
                /* FALLTHROUGH */

            case CF_INT:
                if (val <= 0xFF) {
                    if ((val & 0xFF) != 0) {
                        AddCodeLine ("ora #$%02X", (unsigned char)val);
                    }
                } else if ((val & 0xFF00) == 0xFF00) {
                    if ((val & 0xFF) != 0) {
                        AddCodeLine ("ora #$%02X", (unsigned char)val);
                    }
                    AddCodeLine ("ldx #$FF");
                } else if (val != 0) {
                    AddCodeLine ("ora #$%02X", (unsigned char)val);
                    AddCodeLine ("pha");
                    AddCodeLine ("txa");
                    AddCodeLine ("ora #$%02X", (unsigned char)(val >> 8));
                    AddCodeLine ("tax");
                    AddCodeLine ("pla");
                }
                return;

            case CF_LONG:
                if (val <= 0xFF) {
                    if ((val & 0xFF) != 0) {
                        AddCodeLine ("ora #$%02X", (unsigned char)val);
                    }
                    return;
                }
                break;

            default:
                typeerror (flags);
        }

        /* If we go here, we didn't emit code. Push the lhs on stack and fall
        ** into the normal, non-optimized stuff. Note: The standard stuff will
        ** always work with ints.
        */
        flags &= ~CF_FORCECHAR;
        g_push (flags & ~CF_CONST, 0);
    }

    /* Use long way over the stack */
    oper (flags, val, ops);
}



void g_xor (unsigned flags, unsigned long val)
/* Primary = TOS ^ Primary */
{
    if (Target == TGT_UCGS) {
        /* Half-parallel merge: low halves first, then the slot restage
        ** plus two for the high halves. The helper frees the operand
        ** slot through the software stack pointer and pops the core
        ** bookkeeping; the result returns in the primary register.
        */
        UCGS_BitOp (flags, val, "eor");
        return;
    }
    if (CPU == CPU_65816) {
        if ((flags & CF_TYPEMASK) == CF_CHAR) {
            if (flags & CF_CONST) {
                AddCodeLine("eor #$%04x", (uint16_t)(val & 0xffff));
            } else {
                AddCodeLine("eor $1,s");
                AddCodeLine("ply");              /* cleanup stack */
                pop(CF_CHAR);
            }
            g_regchar (flags);
            return;
        }

        switch (flags & CF_TYPEMASK) {
            case CF_INT:
                if (flags & CF_CONST) {
                    AddCodeLine("eor #$%04x", (uint16_t)(val & 0xffff));
                } else {
                    AddCodeLine("eor $1,s");
                    AddCodeLine("ply");          /* cleanup stack */
                    pop(CF_INT);
                }
                break;
            case CF_LONG:
                if (flags & CF_CONST) {
                    AddCodeLine("eor #$%04x", (uint16_t)(val & 0xffff));
                    AddCodeLine("pha");
                    AddCodeLine("txa");
                    AddCodeLine("eor #$%04x", (uint16_t)(val >> 16));
                    AddCodeLine("tax");
                    AddCodeLine("pla");
                } else {
                    AddCodeLine("eor $1,s");     /* TOS low word */
                    AddCodeLine("pha");
                    AddCodeLine("txa");
                    AddCodeLine("eor $5,s");     /* TOS high word: the pha
                    ** shifted the stack by 2, so the high word moved from
                    ** $3,s to $5,s. */
                    AddCodeLine("tax");
                    AddCodeLine("pla");
                    AddCodeLine("ply");          /* cleanup stack */
                    AddCodeLine("ply");
                    pop(CF_LONG);
                }
                break;
            default:
                typeerror(flags);
                break;
        }

        return;
    }

    static const char* const ops[4] = {
        "tosxorax", "tosxorax", "tosxoreax", "tosxoreax"
    };


    /* If the right hand side is const, the lhs is not on stack but still
    ** in the primary register.
    */
    if (flags & CF_CONST) {

        switch (flags & CF_TYPEMASK) {

            case CF_CHAR:
                if (flags & CF_FORCECHAR) {
                    if ((val & 0xFF) != 0) {
                        AddCodeLine ("eor #$%02X", (unsigned char)val);
                    }
                    return;
                }
                /* FALLTHROUGH */

            case CF_INT:
                if (val <= 0xFF) {
                    if (val != 0) {
                        AddCodeLine ("eor #$%02X", (unsigned char)val);
                    }
                } else if (val != 0) {
                    if ((val & 0xFF) != 0) {
                        AddCodeLine ("eor #$%02X", (unsigned char)val);
                    }
                    AddCodeLine ("pha");
                    AddCodeLine ("txa");
                    AddCodeLine ("eor #$%02X", (unsigned char)(val >> 8));
                    AddCodeLine ("tax");
                    AddCodeLine ("pla");
                }
                return;

            case CF_LONG:
                if (val <= 0xFF) {
                    if (val != 0) {
                        AddCodeLine ("eor #$%02X", (unsigned char)val);
                    }
                    return;
                }
                break;

            default:
                typeerror (flags);
        }

        /* If we go here, we didn't emit code. Push the lhs on stack and fall
        ** into the normal, non-optimized stuff. Note: The standard stuff will
        ** always work with ints.
        */
        flags &= ~CF_FORCECHAR;
        g_push (flags & ~CF_CONST, 0);
    }

    /* Use long way over the stack */
    oper (flags, val, ops);
}



void g_and (unsigned Flags, unsigned long Val)
/* Primary = TOS & Primary */
{
    if (Target == TGT_UCGS) {
        /* Half-parallel merge: low halves first, then the slot restage
        ** plus two for the high halves. The helper frees the operand
        ** slot through the software stack pointer and pops the core
        ** bookkeeping; the result returns in the primary register.
        */
        UCGS_BitOp (Flags, Val, "and");
        return;
    }
    if (CPU == CPU_65816) {
        if ((Flags & CF_TYPEMASK) == CF_CHAR) {
            if (Flags & CF_CONST) {
                AddCodeLine("and #$%04x", (uint16_t)Val);
            } else {
                AddCodeLine("and $1,s");
                AddCodeLine("ply");              /* cleanup stack */
                pop(CF_CHAR);
            }
            g_regchar (Flags);
            return;
        }

        switch (Flags & CF_TYPEMASK) {
            case CF_INT:
                if (Flags & CF_CONST) {
                    AddCodeLine("and #$%04x", (uint16_t)Val);
                } else {
                    AddCodeLine("sec");
                    AddCodeLine("and $1,s");
                    AddCodeLine("ply"); /* cleanup stack */
                    pop(CF_INT);
                }
                break;
            case CF_LONG:
                if (Flags & CF_CONST) {
                    AddCodeLine("and #$%04x", (uint16_t)Val);
                    AddCodeLine("pha");
                    AddCodeLine("txa");
                    AddCodeLine("and #$%04x", (uint16_t)(Val >> 16));
                    AddCodeLine("tax");
                    AddCodeLine("pla");
                } else {
                    AddCodeLine("and $1,s");     /* TOS low word */
                    AddCodeLine("pha");
                    AddCodeLine("txa");
                    AddCodeLine("and $5,s");     /* TOS high word: the pha
                    ** shifted the stack by 2, so the high word moved from
                    ** $3,s to $5,s. */
                    AddCodeLine("tax");
                    AddCodeLine("pla");
                    AddCodeLine("ply");          /* cleanup stack */
                    AddCodeLine("ply");
                    pop(CF_LONG);
                }
                break;
            default:
                typeerror(Flags);
                break;
        }

        return;
    }

    static const char* const ops[4] = {
        "tosandax", "tosandax", "tosandeax", "tosandeax"
    };

    /* If the right hand side is const, the lhs is not on stack but still
    ** in the primary register.
    */
    if (Flags & CF_CONST) {

        switch (Flags & CF_TYPEMASK) {

            case CF_CHAR:
                if (Flags & CF_FORCECHAR) {
                    if ((Val & 0xFF) == 0x00) {
                        AddCodeLine ("lda #$00");
                    } else if ((Val & 0xFF) != 0xFF) {
                        AddCodeLine ("and #$%02X", (unsigned char)Val);
                    }
                    return;
                }
                /* FALLTHROUGH */
            case CF_INT:
                if ((Val & 0xFFFF) != 0xFFFF) {
                    if (Val <= 0xFF) {
                        AddCodeLine ("ldx #$00");
                        if (Val == 0) {
                            AddCodeLine ("lda #$00");
                        } else if (Val != 0xFF) {
                            AddCodeLine ("and #$%02X", (unsigned char)Val);
                        }
                    } else if ((Val & 0xFFFF) == 0xFF00) {
                        AddCodeLine ("lda #$00");
                    } else if ((Val & 0xFF00) == 0xFF00) {
                        AddCodeLine ("and #$%02X", (unsigned char)Val);
                    } else if ((Val & 0x00FF) == 0x0000) {
                        AddCodeLine ("txa");
                        AddCodeLine ("and #$%02X", (unsigned char)(Val >> 8));
                        AddCodeLine ("tax");
                        AddCodeLine ("lda #$00");
                    } else {
                        AddCodeLine ("tay");
                        AddCodeLine ("txa");
                        AddCodeLine ("and #$%02X", (unsigned char)(Val >> 8));
                        AddCodeLine ("tax");
                        AddCodeLine ("tya");
                        if ((Val & 0x00FF) == 0x0000) {
                            AddCodeLine ("lda #$00");
                        } else if ((Val & 0x00FF) != 0x00FF) {
                            AddCodeLine ("and #$%02X", (unsigned char)Val);
                        }
                    }
                }
                return;

            case CF_LONG:
                if (Val <= 0xFF) {
                    AddCodeLine ("ldx #$00");
                    AddCodeLine ("stx sreg+1");
                    AddCodeLine ("stx sreg");
                    if ((Val & 0xFF) != 0xFF) {
                         AddCodeLine ("and #$%02X", (unsigned char)Val);
                    }
                    return;
                } else if (Val == 0xFF00) {
                    AddCodeLine ("lda #$00");
                    AddCodeLine ("sta sreg+1");
                    AddCodeLine ("sta sreg");
                    return;
                }
                break;

            default:
                typeerror (Flags);
        }

        /* If we go here, we didn't emit code. Push the lhs on stack and fall
        ** into the normal, non-optimized stuff. Note: The standard stuff will
        ** always work with ints.
        */
        Flags &= ~CF_FORCECHAR;
        g_push (Flags & ~CF_CONST, 0);
    }

    /* Use long way over the stack */
    oper (Flags, Val, ops);
}



void g_asr (unsigned flags, unsigned long val)
/* Primary = TOS >> Primary */
{
    if (Target == TGT_UCGS) {
        /* The 816 paths below use hardware stack offsets, stage over
        ** the frame cells, and fold sign masks with immediate eor,
        ** none of which this target can encode. Take the frozen path
        ** built on rotating memory words instead.
        */
        UCGS_Shift (flags, val, 1);
        return;
    }
    if (CPU == CPU_65816) {
        unsigned LDone, LLoop, LSkip;
        int n;

        switch (flags & CF_TYPEMASK) {

            case CF_CHAR:
            case CF_INT:
                if (flags & CF_CONST) {
                    n = (int) (val & 0x0F);
                    if (n > 0) {
                        if (flags & CF_UNSIGNED) {
                            AddCodeLine ("sta $00E2");
                            while (n--) {
                                AddCodeLine ("lsr $00E2");
                            }
                            AddCodeLine ("lda $00E2");
                        } else {
                            /* Branchless arithmetic shift: with M set to
                            ** $FFFF for negative values and $0000 else,
                            ** v >> n == ((v ^ M) >> n) ^ M for a logical
                            ** right shift, for every n >= 1.
                            */
                            AddCodeLine ("sta $00E2");
                            AddCodeLine ("asl a");
                            AddCodeLine ("lda #$0000");
                            AddCodeLine ("sbc #$0000");
                            AddCodeLine ("eor #$FFFF");
                            AddCodeLine ("sta $00E4");
                            AddCodeLine ("lda $00E2");
                            AddCodeLine ("eor $00E4");
                            AddCodeLine ("sta $00E2");
                            n = (int) (val & 0x0F);
                            while (n--) {
                                AddCodeLine ("lsr $00E2");
                            }
                            AddCodeLine ("lda $00E2");
                            AddCodeLine ("eor $00E4");
                        }
                    }
                } else {
                    LDone = GetLocalLabel ();
                    AddCodeLine ("and #$000F");
                    AddCodeLine ("tax");
                    AddCodeLine ("beq %s", LocalLabelName (LDone));
                    AddCodeLine ("lda $1,s");
                    AddCodeLine ("sta $00E2");
                    LLoop = GetLocalLabel ();
                    g_defcodelabel (LLoop);
                    AddCodeLine ("lsr $00E2");
                    if ((flags & CF_UNSIGNED) == 0) {
                        /* The old sign bit has moved down to bit 14 with
                        ** the logical shift; copy it back into bit 15.
                        */
                        LSkip = GetLocalLabel ();
                        AddCodeLine ("lda $00E2");
                        AddCodeLine ("and #$4000");
                        AddCodeLine ("beq %s", LocalLabelName (LSkip));
                        AddCodeLine ("lda $00E2");
                        AddCodeLine ("ora #$8000");
                        AddCodeLine ("sta $00E2");
                        g_defcodelabel (LSkip);
                    }
                    AddCodeLine ("dex");
                    AddCodeLine ("bne %s", LocalLabelName (LLoop));
                    AddCodeLine ("lda $00E2");
                    g_defcodelabel (LDone);
                    AddCodeLine ("ply");           /* drop the value */
                    pop (flags);
                }
                break;

            case CF_LONG:
                if (flags & CF_CONST) {
                    n = (int) (val & 0x1F);
                    if (n > 0) {
                        if (flags & CF_UNSIGNED) {
                            if (n >= 16) {
                                /* Whole word step: low word takes the high
                                ** word, the high word becomes zero.
                                */
                                AddCodeLine ("txa");
                                AddCodeLine ("ldx #$0000");
                                n -= 16;
                            }
                            if (n > 0) {
                                AddCodeLine ("sta $00E2");
                                AddCodeLine ("stx $00E4");
                                while (n--) {
                                    AddCodeLine ("lsr $00E4");
                                    AddCodeLine ("ror $00E2");
                                }
                                AddCodeLine ("lda $00E2");
                                AddCodeLine ("ldx $00E4");
                            }
                        } else {
                            /* Branchless arithmetic shift with an XOR
                            ** mask, same identity as CF_INT: M = $FFFF
                            ** per word for negative values, zero else.
                            */
                            AddCodeLine ("sta $00E2");
                            AddCodeLine ("stx $00E4");
                            AddCodeLine ("txa");
                            AddCodeLine ("asl a");
                            AddCodeLine ("lda #$0000");
                            AddCodeLine ("sbc #$0000");
                            AddCodeLine ("eor #$FFFF");
                            AddCodeLine ("sta $00E6");
                            AddCodeLine ("lda $00E2");
                            AddCodeLine ("eor $00E6");
                            AddCodeLine ("sta $00E2");
                            AddCodeLine ("lda $00E4");
                            AddCodeLine ("eor $00E6");
                            AddCodeLine ("sta $00E4");
                            n = (int) (val & 0x1F);
                            while (n--) {
                                AddCodeLine ("lsr $00E4");
                                AddCodeLine ("ror $00E2");
                            }
                            AddCodeLine ("lda $00E4");
                            AddCodeLine ("eor $00E6");
                            AddCodeLine ("tax");
                            AddCodeLine ("lda $00E2");
                            AddCodeLine ("eor $00E6");
                        }
                    }
                } else {
                    LDone = GetLocalLabel ();
                    AddCodeLine ("and #$001F");
                    AddCodeLine ("tax");
                    AddCodeLine ("beq %s", LocalLabelName (LDone));
                    AddCodeLine ("lda $1,s");
                    AddCodeLine ("sta $00E2");
                    AddCodeLine ("lda $3,s");
                    AddCodeLine ("sta $00E4");
                    LLoop = GetLocalLabel ();
                    g_defcodelabel (LLoop);
                    AddCodeLine ("lsr $00E4");
                    AddCodeLine ("ror $00E2");
                    if ((flags & CF_UNSIGNED) == 0) {
                        LSkip = GetLocalLabel ();
                        AddCodeLine ("lda $00E4");
                        AddCodeLine ("and #$4000");
                        AddCodeLine ("beq %s", LocalLabelName (LSkip));
                        AddCodeLine ("lda $00E4");
                        AddCodeLine ("ora #$8000");
                        AddCodeLine ("sta $00E4");
                        g_defcodelabel (LSkip);
                    }
                    AddCodeLine ("dex");
                    AddCodeLine ("bne %s", LocalLabelName (LLoop));
                    AddCodeLine ("lda $00E2");
                    AddCodeLine ("ldx $00E4");
                    g_defcodelabel (LDone);
                    AddCodeLine ("ply");           /* drop the value */
                    AddCodeLine ("ply");
                    pop (flags);
                }
                break;

            default:
                typeerror (flags);
                break;
        }
        return;
    }

    static const char* const ops[4] = {
        "tosasrax", "tosshrax", "tosasreax", "tosshreax"
    };

    /* If the right hand side is const, the lhs is not on stack but still
    ** in the primary register.
    */
    if (flags & CF_CONST) {

        switch (flags & CF_TYPEMASK) {

            case CF_CHAR:
            case CF_INT:
                val &= 0x0F;
                if (val >= 8) {
                    if (flags & CF_UNSIGNED) {
                        AddCodeLine ("txa");
                        AddCodeLine ("ldx #$00");
                    } else {
                        unsigned L = GetLocalLabel();
                        AddCodeLine ("cpx #$80");   /* Sign bit into carry */
                        AddCodeLine ("txa");
                        AddCodeLine ("ldx #$00");
                        AddCodeLine ("bcc %s", LocalLabelName (L));
                        AddCodeLine ("dex");        /* Make $FF */
                        g_defcodelabel (L);
                    }
                    val -= 8;
                }
                if (val >= 4) {
                    if (flags & CF_UNSIGNED) {
                        AddCodeLine ("jsr shrax4");
                    } else {
                        AddCodeLine ("jsr asrax4");
                    }
                    val -= 4;
                }
                if (val > 0) {
                    if (flags & CF_UNSIGNED) {
                        AddCodeLine ("jsr shrax%ld", val);
                    } else {
                        AddCodeLine ("jsr asrax%ld", val);
                    }
                }
                return;

            case CF_LONG:
                val &= 0x1F;
                if (val >= 24) {
                    AddCodeLine ("ldx #$00");
                    AddCodeLine ("lda sreg+1");
                    if ((flags & CF_UNSIGNED) == 0) {
                        unsigned L = GetLocalLabel();
                        AddCodeLine ("bpl %s", LocalLabelName (L));
                        AddCodeLine ("dex");
                        g_defcodelabel (L);
                    }
                    AddCodeLine ("stx sreg");
                    AddCodeLine ("stx sreg+1");
                    val -= 24;
                }
                if (val >= 16) {
                    AddCodeLine ("ldy #$00");
                    AddCodeLine ("ldx sreg+1");
                    if ((flags & CF_UNSIGNED) == 0) {
                        unsigned L = GetLocalLabel();
                        AddCodeLine ("bpl %s", LocalLabelName (L));
                        AddCodeLine ("dey");
                        g_defcodelabel (L);
                    }
                    AddCodeLine ("lda sreg");
                    AddCodeLine ("sty sreg+1");
                    AddCodeLine ("sty sreg");
                    val -= 16;
                }
                if (val >= 8) {
                    AddCodeLine ("txa");
                    AddCodeLine ("ldx sreg");
                    AddCodeLine ("ldy sreg+1");
                    AddCodeLine ("sty sreg");
                    if ((flags & CF_UNSIGNED) == 0) {
                        unsigned L = GetLocalLabel();
                        AddCodeLine ("cpy #$80");
                        AddCodeLine ("ldy #$00");
                        AddCodeLine ("bcc %s", LocalLabelName (L));
                        AddCodeLine ("dey");
                        g_defcodelabel (L);
                    } else {
                        AddCodeLine ("ldy #$00");
                    }
                    AddCodeLine ("sty sreg+1");
                    val -= 8;
                }
                if (val >= 4) {
                    if (flags & CF_UNSIGNED) {
                        AddCodeLine ("jsr shreax4");
                    } else {
                        AddCodeLine ("jsr asreax4");
                    }
                    val -= 4;
                }
                if (val > 0) {
                    if (flags & CF_UNSIGNED) {
                        AddCodeLine ("jsr shreax%ld", val);
                    } else {
                        AddCodeLine ("jsr asreax%ld", val);
                    }
                }
                return;

            default:
                typeerror (flags);
        }

        /* If we go here, we didn't emit code. Push the lhs on stack and fall
        ** into the normal, non-optimized stuff. Note: The standard stuff will
        ** always work with ints.
        */
        flags &= ~CF_FORCECHAR;
        g_push (flags & ~CF_CONST, 0);
    }

    /* Use long way over the stack */
    oper (flags, val, ops);
}



void g_asl (unsigned flags, unsigned long val)
/* Primary = TOS << Primary */
{
    if (Target == TGT_UCGS) {
        /* The 816 paths below use hardware stack offsets, stage over
        ** the frame cells, and fold sign masks with immediate eor,
        ** none of which this target can encode. Take the frozen path
        ** built on rotating memory words instead.
        */
        UCGS_Shift (flags, val, 0);
        return;
    }
    if (CPU == CPU_65816) {
        unsigned LDone, LLoop;
        int n;

        switch (flags & CF_TYPEMASK) {

            case CF_CHAR:
            case CF_INT:
                if (flags & CF_CONST) {
                    n = (int) (val & 0x0F);
                    if (n > 0) {
                        AddCodeLine ("sta $00E2");
                        while (n--) {
                            AddCodeLine ("asl $00E2");
                        }
                        AddCodeLine ("lda $00E2");
                    }
                } else {
                    /* The shift count is in the primary register while the
                    ** value to shift sits on the stack above the frame.
                    */
                    LDone = GetLocalLabel ();
                    AddCodeLine ("and #$000F");
                    AddCodeLine ("tax");
                    AddCodeLine ("beq %s", LocalLabelName (LDone));
                    AddCodeLine ("lda $1,s");
                    AddCodeLine ("sta $00E2");
                    LLoop = GetLocalLabel ();
                    g_defcodelabel (LLoop);
                    AddCodeLine ("asl $00E2");
                    AddCodeLine ("dex");
                    AddCodeLine ("bne %s", LocalLabelName (LLoop));
                    AddCodeLine ("lda $00E2");
                    g_defcodelabel (LDone);
                    AddCodeLine ("ply");           /* drop the value */
                    pop (flags);
                }
                break;

            case CF_LONG:
                if (flags & CF_CONST) {
                    n = (int) (val & 0x1F);
                    if (n >= 16) {
                        /* Whole word steps: the high word is the old low
                        ** word, the low word becomes zero.
                        */
                        AddCodeLine ("tax");
                        AddCodeLine ("lda #$0000");
                        n -= 16;
                    }
                    if (n > 0) {
                        AddCodeLine ("sta $00E2");
                        AddCodeLine ("stx $00E4");
                        while (n--) {
                            AddCodeLine ("asl $00E2");
                            AddCodeLine ("rol $00E4");
                        }
                        AddCodeLine ("lda $00E2");
                        AddCodeLine ("ldx $00E4");
                    }
                } else {
                    LDone = GetLocalLabel ();
                    AddCodeLine ("and #$001F");
                    AddCodeLine ("tax");
                    AddCodeLine ("beq %s", LocalLabelName (LDone));
                    AddCodeLine ("lda $1,s");
                    AddCodeLine ("sta $00E2");
                    AddCodeLine ("lda $3,s");
                    AddCodeLine ("sta $00E4");
                    LLoop = GetLocalLabel ();
                    g_defcodelabel (LLoop);
                    AddCodeLine ("asl $00E2");
                    AddCodeLine ("rol $00E4");
                    AddCodeLine ("dex");
                    AddCodeLine ("bne %s", LocalLabelName (LLoop));
                    AddCodeLine ("lda $00E2");
                    AddCodeLine ("ldx $00E4");
                    g_defcodelabel (LDone);
                    AddCodeLine ("ply");           /* drop the value */
                    AddCodeLine ("ply");
                    pop (flags);
                }
                break;

            default:
                typeerror (flags);
                break;
        }
        return;
    }

    static const char* const ops[4] = {
        "tosaslax", "tosshlax", "tosasleax", "tosshleax"
    };


    /* If the right hand side is const, the lhs is not on stack but still
    ** in the primary register.
    */
    if (flags & CF_CONST) {

        switch (flags & CF_TYPEMASK) {

            case CF_CHAR:
            case CF_INT:
                val &= 0x0F;
                if (val >= 8) {
                    AddCodeLine ("tax");
                    AddCodeLine ("lda #$00");
                    val -= 8;
                }
                if (val >= 4) {
                    if (flags & CF_UNSIGNED) {
                        AddCodeLine ("jsr shlax4");
                    } else {
                        AddCodeLine ("jsr aslax4");
                    }
                    val -= 4;
                }
                if (val > 0) {
                    if (flags & CF_UNSIGNED) {
                        AddCodeLine ("jsr shlax%ld", val);
                    } else {
                        AddCodeLine ("jsr aslax%ld", val);
                    }
                }
                return;

            case CF_LONG:
                val &= 0x1F;
                if (val >= 24) {
                    AddCodeLine ("sta sreg+1");
                    AddCodeLine ("lda #$00");
                    AddCodeLine ("tax");
                    AddCodeLine ("sta sreg");
                    val -= 24;
                }
                if (val >= 16) {
                    AddCodeLine ("stx sreg+1");
                    AddCodeLine ("sta sreg");
                    AddCodeLine ("lda #$00");
                    AddCodeLine ("tax");
                    val -= 16;
                }
                if (val >= 8) {
                    AddCodeLine ("ldy sreg");
                    AddCodeLine ("sty sreg+1");
                    AddCodeLine ("stx sreg");
                    AddCodeLine ("tax");
                    AddCodeLine ("lda #$00");
                    val -= 8;
                }
                if (val > 4) {
                    if (flags & CF_UNSIGNED) {
                        AddCodeLine ("jsr shleax4");
                    } else {
                        AddCodeLine ("jsr asleax4");
                    }
                    val -= 4;
                }
                if (val > 0) {
                    if (flags & CF_UNSIGNED) {
                        AddCodeLine ("jsr shleax%ld", val);
                    } else {
                        AddCodeLine ("jsr asleax%ld", val);
                    }
                }
                return;

            default:
                typeerror (flags);
        }

        /* If we go here, we didn't emit code. Push the lhs on stack and fall
        ** into the normal, non-optimized stuff. Note: The standard stuff will
        ** always work with ints.
        */
        flags &= ~CF_FORCECHAR;
        g_push (flags & ~CF_CONST, 0);
    }

    /* Use long way over the stack */
    oper (flags, val, ops);
}



void g_neg (unsigned Flags)
/* Primary = -Primary */
{
    if (Target == TGT_UCGS) {
        /* 32-bit two's complement by subtracting the value from zero:
        ** the low half leaves its borrow in C and the high half picks
        ** it up. No xor form is needed here and only machine-proven
        ** operand classes appear.
        */
        AddCodeLine ("sta $EE");
        AddCodeLine ("stx $F0");
        AddCodeLine ("lda #$0000");
        AddCodeLine ("sec");
        AddCodeLine ("sbc $EE");
        AddCodeLine ("sta $EE");
        AddCodeLine ("lda #$0000");
        AddCodeLine ("sbc $F0");
        AddCodeLine ("tax");
        AddCodeLine ("lda $EE");
        if ((Flags & CF_TYPEMASK) == CF_CHAR) {
            g_regchar (Flags);
        }
        return;
    }

    if (CPU == CPU_65816) {
        /* Two's complement in the primary register */
        switch (Flags & CF_TYPEMASK) {
            case CF_CHAR:
            case CF_INT:
                AddCodeLine("eor #$FFFF");
                AddCodeLine("clc");
                AddCodeLine("adc #$0001");
                if ((Flags & CF_TYPEMASK) == CF_CHAR) {
                    g_regchar (Flags);
                }
                break;
            case CF_LONG:
                AddCodeLine("eor #$FFFF");
                AddCodeLine("clc");
                AddCodeLine("adc #$0001");
                AddCodeLine("pha");
                AddCodeLine("txa");
                AddCodeLine("eor #$FFFF");
                AddCodeLine("adc #$0000");
                AddCodeLine("tax");
                AddCodeLine("pla");
                break;
            default:
                typeerror(Flags);
                break;
        }
        return;
    }

    switch (Flags & CF_TYPEMASK) {

        case CF_CHAR:
            if (Flags & CF_FORCECHAR) {
                AddCodeLine ("eor #$FF");
                AddCodeLine ("clc");
                AddCodeLine ("adc #$01");
                return;
            }
            /* FALLTHROUGH */

        case CF_INT:
            AddCodeLine ("jsr negax");
            break;

        case CF_LONG:
            AddCodeLine ("jsr negeax");
            break;

        default:
            typeerror (Flags);
    }
}



void g_bneg (unsigned flags)
/* Primary = !Primary */
{
    if (Target == TGT_UCGS) {
        unsigned L1 = GetLocalLabel ();
        unsigned L2 = GetLocalLabel ();
        /* X carries the extension mirror, so it must be set on both
        ** paths; but no X loader sets flags the way the consumer needs.
        ** The materialization therefore puts X first and the A load
        ** last on every path, so N/Z mirror the result byte.
        */
        AddCodeLine ("stx $F0");
        AddCodeLine ("ora $F0");
        AddCodeLine ("beq %s", LocalLabelName (L1));
        AddCodeLine ("ldx #$0000");
        AddCodeLine ("lda #$0000");
        AddCodeLine ("jmp %s", LocalLabelName (L2));
        g_defcodelabel (L1);
        AddCodeLine ("ldx #$0000");
        AddCodeLine ("lda #$0001");
        g_defcodelabel (L2);
        return;
    }

    if (CPU == CPU_65816) {
        unsigned L = GetLocalLabel ();
        unsigned L2 = GetLocalLabel ();

        switch (flags & CF_TYPEMASK) {
            case CF_CHAR:
            case CF_INT:
                /* cmp sets carry on A <> 0 (A >= 1 unsigned) */
                AddCodeLine ("cmp #$0001");
                AddCodeLine ("bcs %s", LocalLabelName (L2));
                AddCodeLine ("lda #$0001");
                AddCodeLine ("jmp %s", LocalLabelName (L));
                g_defcodelabel (L2);
                AddCodeLine ("lda #$0000");
                g_defcodelabel (L);
                break;

            case CF_LONG:
                /* Test low or high word for zero using DP scratch */
                AddCodeLine ("sta $00E4");
                AddCodeLine ("txa");
                AddCodeLine ("ora $00E4");
                AddCodeLine ("bne %s", LocalLabelName (L2));
                AddCodeLine ("lda #$0001");
                AddCodeLine ("jmp %s", LocalLabelName (L));
                g_defcodelabel (L2);
                AddCodeLine ("lda #$0000");
                g_defcodelabel (L);
                break;

            default:
                typeerror (flags);
                break;
        }
        return;
    }

    switch (flags & CF_TYPEMASK) {

        case CF_CHAR:
            AddCodeLine ("jsr bnega");
            break;

        case CF_INT:
            AddCodeLine ("jsr bnegax");
            break;

        case CF_LONG:
            AddCodeLine ("jsr bnegeax");
            break;

        default:
            typeerror (flags);
    }
}



void g_com (unsigned Flags)
/* Primary = ~Primary */
{
    if (Target == TGT_UCGS) {
        /* Bitwise complement as FFFFFFFF minus the value. The low half
        ** complement never borrows out of its FFFF minuend, and the
        ** high half keeps the same subtract shape as g_neg.
        */
        AddCodeLine ("sta $EE");
        AddCodeLine ("stx $F0");
        AddCodeLine ("lda #$FFFF");
        AddCodeLine ("sec");
        AddCodeLine ("sbc $EE");      /* ~low */
        AddCodeLine ("sta $EE");
        AddCodeLine ("lda #$FFFF");
        AddCodeLine ("sbc $F0");      /* ~high */
        AddCodeLine ("tax");
        AddCodeLine ("lda $EE");
        if ((Flags & CF_TYPEMASK) == CF_CHAR) {
            g_regchar (Flags);
        }
        return;
    }

    if (CPU == CPU_65816) {
        switch(Flags & CF_TYPEMASK) {
            case CF_CHAR:
                if (Flags & CF_FORCECHAR) {
                    AddCodeLine("eor #$FFFF");
                    g_regchar (Flags);
                    break;
                }
                /* fall-through */
            case CF_INT:
                AddCodeLine("eor #$FFFF");
                break;
            case CF_LONG:
                AddCodeLine("eor #$FFFF");
                AddCodeLine("pha");
                AddCodeLine("txa");
                AddCodeLine("eor #$FFFF");
                AddCodeLine("tax");
                AddCodeLine("pla");
                break;
            default:
                typeerror(Flags);
        }

        return;
    }

    switch (Flags & CF_TYPEMASK) {

        case CF_CHAR:
            if (Flags & CF_FORCECHAR) {
                AddCodeLine ("eor #$FF");
                return;
            }
            /* FALLTHROUGH */

        case CF_INT:
            AddCodeLine ("jsr complax");
            break;

        case CF_LONG:
            AddCodeLine ("jsr compleax");
            break;

        default:
            typeerror (Flags);
    }
}



void g_inc (unsigned flags, unsigned long val)
/* Increment the primary register by a given number */
{
    /* Don't inc by zero */
    if (val == 0) {
        return;
    }

    if (Target == TGT_UCGS) {
        switch (flags & CF_TYPEMASK) {

            case CF_CHAR:
            case CF_INT:
            case CF_LONG:
                AddCodeLine ("clc");
                AddCodeLine ("adc #$%04X", (unsigned short) val);
                AddCodeLine ("sta $EE");
                AddCodeLine ("txa");
                AddCodeLine ("adc #$%04X", (unsigned short) (val >> 16));
                AddCodeLine ("tax");
                AddCodeLine ("lda $EE");
                if ((flags & CF_TYPEMASK) == CF_CHAR) {
                    g_regchar (flags);
                }
                break;

            default:
                typeerror (flags);
        }
        return;
    }

    /* Generate code for the supported types */
    flags &= ~CF_CONST;
    switch (flags & CF_TYPEMASK) {

        case CF_CHAR:
            if (flags & CF_FORCECHAR) {
                if (CPU == CPU_65816) {
                    AddCodeLine ("clc");
                    AddCodeLine ("adc #$%04X", (unsigned short) val);
                    g_regchar (flags);
                    break;
                }

                if ((CPUIsets[CPU] & CPU_ISET_65SC02) != 0 && val <= 2) {
                    while (val--) {
                        AddCodeLine ("ina");
                    }
                } else {
                    AddCodeLine ("clc");
                    AddCodeLine ("adc #$%02X", (unsigned char)val);
                }
                break;
            }
            /* FALLTHROUGH */

        case CF_INT:
            if (CPU == CPU_65816) {
                AddCodeLine("sec");
                AddCodeLine("adc #$%04x", (uint16_t)(val - 1));
                break;
            }

            if ((CPUIsets[CPU] & CPU_ISET_65SC02) != 0 && val == 1) {
                unsigned L = GetLocalLabel();
                AddCodeLine ("ina");
                AddCodeLine ("bne %s", LocalLabelName (L));
                AddCodeLine ("inx");
                g_defcodelabel (L);
            } else if (IS_Get (&CodeSizeFactor) < 200) {
                /* Use jsr calls */
                if (val <= 8) {
                    AddCodeLine ("jsr incax%lu", val);
                } else if (val <= 255) {
                    AddCodeLine ("ldy #$%02X", (unsigned char) val);
                    AddCodeLine ("jsr incaxy");
                } else {
                    g_add (flags | CF_CONST, val);
                }
            } else {
                /* Inline the code */
                if (val <= 0x300) {
                    if ((val & 0xFF) != 0) {
                        unsigned L = GetLocalLabel();
                        AddCodeLine ("clc");
                        AddCodeLine ("adc #$%02X", (unsigned char) val);
                        AddCodeLine ("bcc %s", LocalLabelName (L));
                        AddCodeLine ("inx");
                        g_defcodelabel (L);
                    }
                    if (val >= 0x100) {
                        AddCodeLine ("inx");
                    }
                    if (val >= 0x200) {
                        AddCodeLine ("inx");
                    }
                    if (val >= 0x300) {
                        AddCodeLine ("inx");
                    }
                } else if ((val & 0xFF) != 0) {
                    AddCodeLine ("clc");
                    AddCodeLine ("adc #$%02X", (unsigned char) val);
                    AddCodeLine ("pha");
                    AddCodeLine ("txa");
                    AddCodeLine ("adc #$%02X", (unsigned char) (val >> 8));
                    AddCodeLine ("tax");
                    AddCodeLine ("pla");
                } else {
                    AddCodeLine ("pha");
                    AddCodeLine ("txa");
                    AddCodeLine ("clc");
                    AddCodeLine ("adc #$%02X", (unsigned char) (val >> 8));
                    AddCodeLine ("tax");
                    AddCodeLine ("pla");
                }
            }
            break;

        case CF_LONG:
            if (CPU == CPU_65816) {
                AddCodeLine ("clc");
                AddCodeLine ("adc #$%04X", (unsigned short) val);
                AddCodeLine ("pha");
                AddCodeLine ("txa");
                AddCodeLine ("adc #$%04X", (unsigned short) (val >> 16));
                AddCodeLine ("tax");
                AddCodeLine ("pla");
                break;
            }

            if (val <= 255) {
                AddCodeLine ("ldy #$%02X", (unsigned char) val);
                AddCodeLine ("jsr inceaxy");
            } else {
                g_add (flags | CF_CONST, val);
            }
            break;

        default:
            typeerror (flags);

    }
}



void g_dec (unsigned flags, unsigned long val)
/* Decrement the primary register by a given number */
{
    /* Don't dec by zero */
    if (val == 0) {
        return;
    }

    if (Target == TGT_UCGS) {
        switch (flags & CF_TYPEMASK) {

            case CF_CHAR:
            case CF_INT:
            case CF_LONG:
                AddCodeLine ("sec");
                AddCodeLine ("sbc #$%04X", (unsigned short) val);
                AddCodeLine ("sta $EE");
                AddCodeLine ("txa");
                AddCodeLine ("sbc #$%04X", (unsigned short) (val >> 16));
                AddCodeLine ("tax");
                AddCodeLine ("lda $EE");
                if ((flags & CF_TYPEMASK) == CF_CHAR) {
                    g_regchar (flags);
                }
                break;

            default:
                typeerror (flags);
        }
        return;
    }

    /* Generate code for the supported types */
    flags &= ~CF_CONST;
    switch (flags & CF_TYPEMASK) {

        case CF_CHAR:
            if (flags & CF_FORCECHAR) {
                if (CPU == CPU_65816) {
                    AddCodeLine ("sec");
                    AddCodeLine ("sbc #$%04X", (unsigned short) val);
                    g_regchar (flags);
                    break;
                }
                if ((CPUIsets[CPU] & CPU_ISET_65SC02) != 0 && val <= 2) {
                    while (val--) {
                        AddCodeLine ("dea");
                    }
                } else {
                    AddCodeLine ("sec");
                    AddCodeLine ("sbc #$%02X", (unsigned char)val);
                }
                break;
            }
            /* FALLTHROUGH */

        case CF_INT:
            if (CPU == CPU_65816) {
                AddCodeLine ("sec");
                AddCodeLine ("sbc #$%04X", (unsigned short) val);
                break;
            }
            if (IS_Get (&CodeSizeFactor) < 200) {
                /* Use subroutines */
                if (val <= 8) {
                    AddCodeLine ("jsr decax%d", (int) val);
                } else if (val <= 255) {
                    AddCodeLine ("ldy #$%02X", (unsigned char) val);
                    AddCodeLine ("jsr decaxy");
                } else {
                    g_sub (flags | CF_CONST, val);
                }
            } else {
                /* Inline the code */
                if (val < 0x300) {
                    if ((val & 0xFF) != 0) {
                        unsigned L = GetLocalLabel();
                        AddCodeLine ("sec");
                        AddCodeLine ("sbc #$%02X", (unsigned char) val);
                        AddCodeLine ("bcs %s", LocalLabelName (L));
                        AddCodeLine ("dex");
                        g_defcodelabel (L);
                    }
                    if (val >= 0x100) {
                        AddCodeLine ("dex");
                    }
                    if (val >= 0x200) {
                        AddCodeLine ("dex");
                    }
                } else {
                    if ((val & 0xFF) != 0) {
                        AddCodeLine ("sec");
                        AddCodeLine ("sbc #$%02X", (unsigned char) val);
                        AddCodeLine ("pha");
                        AddCodeLine ("txa");
                        AddCodeLine ("sbc #$%02X", (unsigned char) (val >> 8));
                        AddCodeLine ("tax");
                        AddCodeLine ("pla");
                    } else {
                        AddCodeLine ("pha");
                        AddCodeLine ("txa");
                        AddCodeLine ("sec");
                        AddCodeLine ("sbc #$%02X", (unsigned char) (val >> 8));
                        AddCodeLine ("tax");
                        AddCodeLine ("pla");
                    }
                }
            }
            break;

        case CF_LONG:
            if (CPU == CPU_65816) {
                AddCodeLine ("sec");
                AddCodeLine ("sbc #$%04X", (unsigned short) val);
                AddCodeLine ("pha");
                AddCodeLine ("txa");
                AddCodeLine ("sbc #$%04X", (unsigned short) (val >> 16));
                AddCodeLine ("tax");
                AddCodeLine ("pla");
                break;
            }
            if (val <= 255) {
                AddCodeLine ("ldy #$%02X", (unsigned char) val);
                AddCodeLine ("jsr deceaxy");
            } else {
                g_sub (flags | CF_CONST, val);
            }
            break;

        default:
            typeerror (flags);

    }
}



/*
** Following are the conditional operators. They compare the TOS against
** the primary and put a literal 1 in the primary if the condition is
** true, otherwise they clear the primary register
*/



void g_eq (unsigned flags, unsigned long val)
/* Test for equal */
{
    if (Target == TGT_UCGS) {
        UCGS_Compare (flags, val, UCGS_CMP_EQ);
        return;
    }

    if (CPU == CPU_65816) {
        /* Result is an integer 0/1 in the primary register, with condition
        ** codes valid for testing that value (ED_TestDone contract).
        */
        unsigned L1 = GetLocalLabel ();
        unsigned L2 = GetLocalLabel ();
        unsigned L3 = GetLocalLabel ();   /* Entry of the false materialization */

        switch (flags & CF_TYPEMASK) {
            case CF_CHAR:
            case CF_INT:
                if (flags & CF_CONST) {
                    AddCodeLine ("cmp #$%04X", (unsigned short) val);
                } else {
                    AddCodeLine ("sta $00E2");
                    AddCodeLine ("lda $1,s");
                    AddCodeLine ("ply");           /* discard the lhs */
                    pop (flags);
                    AddCodeLine ("cmp $00E2");
                }
                break;

            case CF_LONG:
                if (flags & CF_CONST) {
                    AddCodeLine ("cmp #$%04X", (unsigned short) val);
                    AddCodeLine ("bne %s", LocalLabelName (L3));
                    AddCodeLine ("txa");
                    AddCodeLine ("cmp #$%04X", (unsigned short) (val >> 16));
                } else {
                    /* Xor both words, the combination is zero if equal */
                    AddCodeLine ("eor $1,s");
                    AddCodeLine ("sta $00E2");
                    AddCodeLine ("txa");
                    AddCodeLine ("eor $3,s");
                    AddCodeLine ("ora $00E2");
                    AddCodeLine ("sta $00E6");     /* keep the combined Z across the pops */
                    AddCodeLine ("ply");           /* discard the lhs */
                    AddCodeLine ("ply");
                    pop (flags);
                    AddCodeLine ("lda $00E6");     /* restore N/Z for the materialization */
                }
                break;

            default:
                typeerror (flags);
                break;
        }

        /* Materialize the boolean result: Z set means equal. L3 is the entry
        ** of the false materialization: the early exit from the low word
        ** compare of a constant long arrives here, so it must set A to a
        ** consistent 0/false value instead of landing at L2 with stale flags.
        */
        AddCodeLine ("beq %s", LocalLabelName (L1));
        g_defcodelabel (L3);
        AddCodeLine ("lda #$0000");
        AddCodeLine ("jmp %s", LocalLabelName (L2));
        g_defcodelabel (L1);
        AddCodeLine ("lda #$0001");
        g_defcodelabel (L2);
        return;
    }

    static const char* const ops[4] = {
        "toseqax", "toseqax", "toseqeax", "toseqeax"
    };

    unsigned L;

    /* If the right hand side is const, the lhs is not on stack but still
    ** in the primary register.
    */
    if (flags & CF_CONST) {

        switch (flags & CF_TYPEMASK) {

            case CF_CHAR:
                if (flags & CF_FORCECHAR) {
                    AddCodeLine ("cmp #$%02X", (unsigned char)val);
                    AddCodeLine ("jsr booleq");
                    return;
                }
                /* FALLTHROUGH */

            case CF_INT:
                L = GetLocalLabel();
                AddCodeLine ("cpx #$%02X", (unsigned char)(val >> 8));
                AddCodeLine ("bne %s", LocalLabelName (L));
                AddCodeLine ("cmp #$%02X", (unsigned char)val);
                g_defcodelabel (L);
                AddCodeLine ("jsr booleq");
                return;

            case CF_LONG:
                break;

            default:
                typeerror (flags);
        }

        /* If we go here, we didn't emit code. Push the lhs on stack and fall
        ** into the normal, non-optimized stuff. Note: The standard stuff will
        ** always work with ints.
        */
        flags &= ~CF_FORCECHAR;
        g_push (flags & ~CF_CONST, 0);
    }

    /* Use long way over the stack */
    oper (flags, val, ops);
}



void g_ne (unsigned flags, unsigned long val)
/* Test for not equal */
{
    if (Target == TGT_UCGS) {
        UCGS_Compare (flags, val, UCGS_CMP_NE);
        return;
    }

    if (CPU == CPU_65816) {
        /* Result is an integer 0/1 in the primary register, with condition
        ** codes valid for testing that value (ED_TestDone contract).
        */
        unsigned L1 = GetLocalLabel ();
        unsigned L2 = GetLocalLabel ();

        switch (flags & CF_TYPEMASK) {
            case CF_CHAR:
            case CF_INT:
                if (flags & CF_CONST) {
                    AddCodeLine ("cmp #$%04X", (unsigned short) val);
                } else {
                    AddCodeLine ("sta $00E2");
                    AddCodeLine ("lda $1,s");
                    AddCodeLine ("ply");           /* discard the lhs */
                    pop (flags);
                    AddCodeLine ("cmp $00E2");
                }
                /* Materialize: Z clear means not equal */
                AddCodeLine ("bne %s", LocalLabelName (L1));
                AddCodeLine ("lda #$0000");
                AddCodeLine ("jmp %s", LocalLabelName (L2));
                g_defcodelabel (L1);
                AddCodeLine ("lda #$0001");
                g_defcodelabel (L2);
                break;

            case CF_LONG:
                if (flags & CF_CONST) {
                    AddCodeLine ("cmp #$%04X", (unsigned short) val);
                    AddCodeLine ("bne %s", LocalLabelName (L1));
                    AddCodeLine ("txa");
                    AddCodeLine ("cmp #$%04X", (unsigned short) (val >> 16));
                    AddCodeLine ("bne %s", LocalLabelName (L1));
                } else {
                    /* Xor both words, the combination is nonzero if unequal */
                    AddCodeLine ("eor $1,s");
                    AddCodeLine ("sta $00E2");
                    AddCodeLine ("txa");
                    AddCodeLine ("eor $3,s");
                    AddCodeLine ("ora $00E2");
                    AddCodeLine ("sta $00E6");     /* keep the combined Z across the pops */
                    AddCodeLine ("ply");           /* discard the lhs */
                    AddCodeLine ("ply");
                    pop (flags);
                    AddCodeLine ("lda $00E6");     /* restore N/Z for the branch */
                    AddCodeLine ("bne %s", LocalLabelName (L1));
                }
                /* Materialize the boolean result */
                AddCodeLine ("lda #$0000");
                AddCodeLine ("jmp %s", LocalLabelName (L2));
                g_defcodelabel (L1);
                AddCodeLine ("lda #$0001");
                g_defcodelabel (L2);
                break;

            default:
                typeerror (flags);
                break;
        }
        return;
    }

    static const char* const ops[4] = {
        "tosneax", "tosneax", "tosneeax", "tosneeax"
    };

    unsigned L;

    /* If the right hand side is const, the lhs is not on stack but still
    ** in the primary register.
    */
    if (flags & CF_CONST) {

        switch (flags & CF_TYPEMASK) {

            case CF_CHAR:
                if (flags & CF_FORCECHAR) {
                    if (CPU == CPU_65816) {
                        /* TODO: actually emit calls to makebool.s since this will
                         * generate _a lot_ of duplicate code, but this is easier
                         * since we can't actually build libruntime */
                        unsigned int l = GetLocalLabel();
                        unsigned int l2 = GetLocalLabel();

                        AddCodeLine("cmp #$%02x", (uint8_t)val);
                        AddCodeLine("bne %s", LocalLabelName(l));
                        AddCodeLine("lda #$0000");
                        AddCodeLine("bra %s", LocalLabelName(l2));
                        g_defcodelabel(l);
                        AddCodeLine("lda #$0001");
                        g_defcodelabel(l2);
                        return;
                    };

                    AddCodeLine ("cmp #$%02X", (unsigned char)val);
                    AddCodeLine ("jsr boolne");
                    return;
                }
                /* FALLTHROUGH */

            case CF_INT:
                if (CPU == CPU_65816) {
                    Internal("g_tobool CF_INT not implemented for 65816");
                    break;
                }

                L = GetLocalLabel();
                AddCodeLine ("cpx #$%02X", (unsigned char)(val >> 8));
                AddCodeLine ("bne %s", LocalLabelName (L));
                AddCodeLine ("cmp #$%02X", (unsigned char)val);
                g_defcodelabel (L);
                AddCodeLine ("jsr boolne");
                return;

            case CF_LONG:
                if (CPU == CPU_65816) {
                    Internal("g_tobool CF_LONG not implemented for 65816");
                    break;
                }
                break;

            default:
                typeerror (flags);
        }

        /* If we go here, we didn't emit code. Push the lhs on stack and fall
        ** into the normal, non-optimized stuff. Note: The standard stuff will
        ** always work with ints.
        */
        flags &= ~CF_FORCECHAR;
        g_push (flags & ~CF_CONST, 0);
    }

    /* Use long way over the stack */
    oper (flags, val, ops);
}



void g_lt (unsigned flags, unsigned long val)
/* Test for less than */
{
    if (Target == TGT_UCGS) {
        UCGS_Compare (flags, val, UCGS_CMP_LT);
        return;
    }

    if (CPU == CPU_65816) {
        /* Set carry on greater or equal, signed compares invert the sign bit
        ** of both operands to use the unsigned carry. Materialize 0/1.
        */
        unsigned L1 = GetLocalLabel ();
        unsigned L2 = GetLocalLabel ();
        int signedcmp = (flags & CF_UNSIGNED) == 0;

        switch (flags & CF_TYPEMASK) {
            case CF_CHAR:
            case CF_INT:
                if (flags & CF_CONST) {
                    if (signedcmp) {
                        AddCodeLine ("eor #$8000");
                        AddCodeLine ("cmp #$%04X", (unsigned short) (val ^ 0x8000));
                    } else {
                        AddCodeLine ("cmp #$%04X", (unsigned short) val);
                    }
                } else {
                    if (signedcmp) {
                        AddCodeLine ("eor #$8000");
                    }
                    AddCodeLine ("sta $00E2");
                    AddCodeLine ("lda $1,s");
                    AddCodeLine ("ply");           /* discard the lhs */
                    pop (flags);
                    if (signedcmp) {
                        AddCodeLine ("eor #$8000");
                    }
                    AddCodeLine ("sec");
                    AddCodeLine ("sbc $00E2");
                }
                break;

            case CF_LONG:
                if (flags & CF_CONST) {
                    AddCodeLine ("sec");
                    AddCodeLine ("sbc #$%04X", (unsigned short) val);
                    AddCodeLine ("txa");
                    if (signedcmp) {
                        AddCodeLine ("eor #$8000");
                    }
                    AddCodeLine ("sbc #$%04X",
                                  (unsigned short) ((val >> 16) ^ (signedcmp? 0x8000 : 0)));
                } else {
                    AddCodeLine ("sta $00E2");
                    AddCodeLine ("txa");
                    if (signedcmp) {
                        AddCodeLine ("eor #$8000");
                    }
                    AddCodeLine ("sta $00E4");
                    AddCodeLine ("lda $1,s");
                    AddCodeLine ("sta $00EA");
                    AddCodeLine ("lda $3,s");
                    AddCodeLine ("sta $00EC");
                    AddCodeLine ("ply");           /* discard the lhs */
                    AddCodeLine ("ply");
                    pop (flags);
                    AddCodeLine ("sec");
                    AddCodeLine ("lda $00EA");
                    AddCodeLine ("sbc $00E2");
                    AddCodeLine ("lda $00EC");
                    if (signedcmp) {
                        AddCodeLine ("eor #$8000");
                    }
                    AddCodeLine ("sbc $00E4");
                }
                break;

            default:
                typeerror (flags);
                break;
        }

        /* Carry set means greater or equal: result is the opposite */
        AddCodeLine ("bcs %s", LocalLabelName (L2));
        AddCodeLine ("lda #$0001");
        AddCodeLine ("jmp %s", LocalLabelName (L1));
        g_defcodelabel (L2);
        AddCodeLine ("lda #$0000");
        g_defcodelabel (L1);
        return;
    }

    static const char* const ops[4] = {
        "tosltax", "tosultax", "toslteax", "tosulteax"
    };

    unsigned Label;

    /* If the right hand side is const, the lhs is not on stack but still
    ** in the primary register.
    */
    if (flags & CF_CONST) {

        /* Because the handling of the overflow flag is too complex for
        ** inlining, we can handle only unsigned compares, and signed
        ** compares against zero here.
        */
        if (flags & CF_UNSIGNED) {

            /* Give a warning in some special cases */
            if (val == 0) {
                Warning ("Condition is never true");
                AddCodeLine ("jsr return0");
                return;
            }

            /* Look at the type */
            switch (flags & CF_TYPEMASK) {

                case CF_CHAR:
                    if (flags & CF_FORCECHAR) {
                        AddCodeLine ("cmp #$%02X", (unsigned char)val);
                        AddCodeLine ("jsr boolult");
                        return;
                    }
                    /* FALLTHROUGH */

                case CF_INT:
                    /* If the low byte is zero, we must only test the high byte */
                    AddCodeLine ("cpx #$%02X", (unsigned char)(val >> 8));
                    if ((val & 0xFF) != 0) {
                        unsigned L = GetLocalLabel();
                        AddCodeLine ("bne %s", LocalLabelName (L));
                        AddCodeLine ("cmp #$%02X", (unsigned char)val);
                        g_defcodelabel (L);
                    }
                    AddCodeLine ("jsr boolult");
                    return;

                case CF_LONG:
                    /* Do a subtraction */
                    AddCodeLine ("cmp #$%02X", (unsigned char)val);
                    AddCodeLine ("txa");
                    AddCodeLine ("sbc #$%02X", (unsigned char)(val >> 8));
                    AddCodeLine ("lda sreg");
                    AddCodeLine ("sbc #$%02X", (unsigned char)(val >> 16));
                    AddCodeLine ("lda sreg+1");
                    AddCodeLine ("sbc #$%02X", (unsigned char)(val >> 24));
                    AddCodeLine ("jsr boolult");
                    return;

                default:
                    typeerror (flags);
            }

        } else if (val == 0) {

            /* A signed compare against zero must only look at the sign bit */
            switch (flags & CF_TYPEMASK) {

                case CF_CHAR:
                    if (flags & CF_FORCECHAR) {
                        AddCodeLine ("asl a");          /* Bit 7 -> carry */
                        AddCodeLine ("lda #$00");
                        AddCodeLine ("ldx #$00");
                        AddCodeLine ("rol a");
                        return;
                    }
                    /* FALLTHROUGH */

                case CF_INT:
                    /* Just check the high byte */
                    AddCodeLine ("cpx #$80");           /* Bit 7 -> carry */
                    AddCodeLine ("lda #$00");
                    AddCodeLine ("ldx #$00");
                    AddCodeLine ("rol a");
                    return;

                case CF_LONG:
                    /* Just check the high byte */
                    AddCodeLine ("lda sreg+1");
                    AddCodeLine ("asl a");              /* Bit 7 -> carry */
                    AddCodeLine ("lda #$00");
                    AddCodeLine ("ldx #$00");
                    AddCodeLine ("rol a");
                    return;

                default:
                    typeerror (flags);
            }

        } else {

            /* Signed compare against a constant != zero */
            switch (flags & CF_TYPEMASK) {

                case CF_CHAR:
                    if (flags & CF_FORCECHAR) {
                        Label = GetLocalLabel ();
                        AddCodeLine ("sec");
                        AddCodeLine ("sbc #$%02X", (unsigned char)val);
                        AddCodeLine ("bvc %s", LocalLabelName (Label));
                        AddCodeLine ("eor #$80");
                        g_defcodelabel (Label);
                        AddCodeLine ("asl a");          /* Bit 7 -> carry */
                        AddCodeLine ("lda #$00");
                        AddCodeLine ("ldx #$00");
                        AddCodeLine ("rol a");
                        return;
                    }
                    /* FALLTHROUGH */

                case CF_INT:
                    /* Do a subtraction */
                    Label = GetLocalLabel ();
                    AddCodeLine ("cmp #$%02X", (unsigned char)val);
                    AddCodeLine ("txa");
                    AddCodeLine ("sbc #$%02X", (unsigned char)(val >> 8));
                    AddCodeLine ("bvc %s", LocalLabelName (Label));
                    AddCodeLine ("eor #$80");
                    g_defcodelabel (Label);
                    AddCodeLine ("asl a");          /* Bit 7 -> carry */
                    AddCodeLine ("lda #$00");
                    AddCodeLine ("ldx #$00");
                    AddCodeLine ("rol a");
                    return;

                case CF_LONG:
                    /* This one is too costly */
                    break;

                default:
                    typeerror (flags);
            }

        }

        /* If we go here, we didn't emit code. Push the lhs on stack and fall
        ** into the normal, non-optimized stuff. Note: The standard stuff will
        ** always work with ints.
        */
        flags &= ~CF_FORCECHAR;
        g_push (flags & ~CF_CONST, 0);
    }

    /* Use long way over the stack */
    oper (flags, val, ops);
}



void g_le (unsigned flags, unsigned long val)
/* Test for less than or equal to */
{
    if (Target == TGT_UCGS) {
        UCGS_Compare (flags, val, UCGS_CMP_LE);
        return;
    }

    if (CPU == CPU_65816) {
        /* Result is true when the difference is negative (carry clear after
        ** the subtract chain) or zero. Signed compares invert the sign bit
        ** of both operands to use the unsigned flags.
        */
        unsigned L1 = GetLocalLabel ();
        unsigned L2 = GetLocalLabel ();
        int signedcmp = (flags & CF_UNSIGNED) == 0;

        switch (flags & CF_TYPEMASK) {
            case CF_CHAR:
            case CF_INT:
                if (flags & CF_CONST) {
                    if (signedcmp) {
                        AddCodeLine ("eor #$8000");
                    }
                    AddCodeLine ("cmp #$%04X",
                                  (unsigned short) (val ^ (signedcmp? 0x8000 : 0)));
                } else {
                    if (signedcmp) {
                        AddCodeLine ("eor #$8000");
                    }
                    AddCodeLine ("sta $00E2");
                    AddCodeLine ("lda $1,s");
                    AddCodeLine ("ply");           /* discard the lhs */
                    pop (flags);
                    if (signedcmp) {
                        AddCodeLine ("eor #$8000");
                    }
                    AddCodeLine ("sec");
                    AddCodeLine ("sbc $00E2");
                }
                break;

            case CF_LONG:
                if (flags & CF_CONST) {
                    AddCodeLine ("sec");
                    AddCodeLine ("sbc #$%04X", (unsigned short) val);
                    AddCodeLine ("sta $00E6");
                    AddCodeLine ("txa");
                    if (signedcmp) {
                        AddCodeLine ("eor #$8000");
                    }
                    AddCodeLine ("sbc #$%04X",
                                  (unsigned short) ((val >> 16) ^ (signedcmp? 0x8000 : 0)));
                    AddCodeLine ("ora $00E6");     /* Combine both words for Z */
                } else {
                    AddCodeLine ("sta $00E2");
                    AddCodeLine ("txa");
                    if (signedcmp) {
                        AddCodeLine ("eor #$8000");
                    }
                    AddCodeLine ("sta $00E4");
                    AddCodeLine ("lda $1,s");
                    AddCodeLine ("sta $00EA");
                    AddCodeLine ("lda $3,s");
                    AddCodeLine ("sta $00EC");
                    AddCodeLine ("ply");           /* discard the lhs */
                    AddCodeLine ("ply");
                    pop (flags);
                    AddCodeLine ("sec");
                    AddCodeLine ("lda $00EA");
                    AddCodeLine ("sbc $00E2");
                    AddCodeLine ("sta $00E6");
                    AddCodeLine ("lda $00EC");
                    if (signedcmp) {
                        AddCodeLine ("eor #$8000");
                    }
                    AddCodeLine ("sbc $00E4");
                    AddCodeLine ("ora $00E6");     /* Combine both words for Z */
                }
                break;

            default:
                typeerror (flags);
                break;
        }

        /* Carry clear means less, carry set and zero means equal */
        AddCodeLine ("bcc %s", LocalLabelName (L1));
        AddCodeLine ("beq %s", LocalLabelName (L1));
        AddCodeLine ("lda #$0000");
        AddCodeLine ("jmp %s", LocalLabelName (L2));
        g_defcodelabel (L1);
        AddCodeLine ("lda #$0001");
        g_defcodelabel (L2);
        return;
    }

    static const char* const ops[4] = {
        "tosleax", "tosuleax", "tosleeax", "tosuleeax"
    };


    /* If the right hand side is const, the lhs is not on stack but still
    ** in the primary register.
    */
    if (flags & CF_CONST) {

        /* Look at the type */
        switch (flags & CF_TYPEMASK) {

            case CF_CHAR:
                if (flags & CF_FORCECHAR) {
                    if (flags & CF_UNSIGNED) {
                        /* Unsigned compare */
                        if (val < 0xFF) {
                            /* Use < instead of <= because the former gives
                            ** better code on the 6502 than the latter.
                            */
                            g_lt (flags, val+1);
                        } else {
                            /* Always true */
                            Warning ("Condition is always true");
                            AddCodeLine ("jsr return1");
                        }
                    } else {
                        /* Signed compare */
                        if ((long) val < 0x7F) {
                            /* Use < instead of <= because the former gives
                            ** better code on the 6502 than the latter.
                            */
                            g_lt (flags, val+1);
                        } else {
                            /* Always true */
                            Warning ("Condition is always true");
                            AddCodeLine ("jsr return1");
                        }
                    }
                    return;
                }
                /* FALLTHROUGH */

            case CF_INT:
                if (flags & CF_UNSIGNED) {
                    /* Unsigned compare */
                    if (val < 0xFFFF) {
                        /* Use < instead of <= because the former gives
                        ** better code on the 6502 than the latter.
                        */
                        g_lt (flags, val+1);
                    } else {
                        /* Always true */
                        Warning ("Condition is always true");
                        AddCodeLine ("jsr return1");
                    }
                } else {
                    /* Signed compare */
                    if ((long) val < 0x7FFF) {
                        g_lt (flags, val+1);
                    } else {
                        /* Always true */
                        Warning ("Condition is always true");
                        AddCodeLine ("jsr return1");
                    }
                }
                return;

            case CF_LONG:
                if (flags & CF_UNSIGNED) {
                    /* Unsigned compare */
                    if (val < 0xFFFFFFFF) {
                        /* Use < instead of <= because the former gives
                        ** better code on the 6502 than the latter.
                        */
                        g_lt (flags, val+1);
                    } else {
                        /* Always true */
                        Warning ("Condition is always true");
                        AddCodeLine ("jsr return1");
                    }
                } else {
                    /* Signed compare */
                    if ((long) val < 0x7FFFFFFF) {
                        g_lt (flags, val+1);
                    } else {
                        /* Always true */
                        Warning ("Condition is always true");
                        AddCodeLine ("jsr return1");
                    }
                }
                return;

            default:
                typeerror (flags);
        }

        /* If we go here, we didn't emit code. Push the lhs on stack and fall
        ** into the normal, non-optimized stuff. Note: The standard stuff will
        ** always work with ints.
        */
        flags &= ~CF_FORCECHAR;
        g_push (flags & ~CF_CONST, 0);
    }

    /* Use long way over the stack */
    oper (flags, val, ops);
}



void g_gt (unsigned flags, unsigned long val)
/* Test for greater than */
{
    if (Target == TGT_UCGS) {
        UCGS_Compare (flags, val, UCGS_CMP_GT);
        return;
    }

    if (CPU == CPU_65816) {
        /* Result is true when the difference is positive and not zero.
        ** Signed compares invert the sign bit of both operands to use the
        ** unsigned flags.
        */
        unsigned L1 = GetLocalLabel ();
        unsigned L2 = GetLocalLabel ();
        int signedcmp = (flags & CF_UNSIGNED) == 0;

        switch (flags & CF_TYPEMASK) {
            case CF_CHAR:
            case CF_INT:
                if (flags & CF_CONST) {
                    if (signedcmp) {
                        AddCodeLine ("eor #$8000");
                    }
                    AddCodeLine ("cmp #$%04X",
                                  (unsigned short) (val ^ (signedcmp? 0x8000 : 0)));
                } else {
                    if (signedcmp) {
                        AddCodeLine ("eor #$8000");
                    }
                    AddCodeLine ("sta $00E2");
                    AddCodeLine ("lda $1,s");
                    AddCodeLine ("ply");           /* discard the lhs */
                    pop (flags);
                    if (signedcmp) {
                        AddCodeLine ("eor #$8000");
                    }
                    AddCodeLine ("sec");
                    AddCodeLine ("sbc $00E2");
                }
                break;

            case CF_LONG:
                if (flags & CF_CONST) {
                    AddCodeLine ("sec");
                    AddCodeLine ("sbc #$%04X", (unsigned short) val);
                    AddCodeLine ("sta $00E6");
                    AddCodeLine ("txa");
                    if (signedcmp) {
                        AddCodeLine ("eor #$8000");
                    }
                    AddCodeLine ("sbc #$%04X",
                                  (unsigned short) ((val >> 16) ^ (signedcmp? 0x8000 : 0)));
                    AddCodeLine ("ora $00E6");     /* Combine both words for Z */
                } else {
                    AddCodeLine ("sta $00E2");
                    AddCodeLine ("txa");
                    if (signedcmp) {
                        AddCodeLine ("eor #$8000");
                    }
                    AddCodeLine ("sta $00E4");
                    AddCodeLine ("lda $1,s");
                    AddCodeLine ("sta $00EA");
                    AddCodeLine ("lda $3,s");
                    AddCodeLine ("sta $00EC");
                    AddCodeLine ("ply");           /* discard the lhs */
                    AddCodeLine ("ply");
                    pop (flags);
                    AddCodeLine ("sec");
                    AddCodeLine ("lda $00EA");
                    AddCodeLine ("sbc $00E2");
                    AddCodeLine ("sta $00E6");
                    AddCodeLine ("lda $00EC");
                    if (signedcmp) {
                        AddCodeLine ("eor #$8000");
                    }
                    AddCodeLine ("sbc $00E4");
                    AddCodeLine ("ora $00E6");     /* Combine both words for Z */
                }
                break;

            default:
                typeerror (flags);
                break;
        }

        /* Result is true when carry set (positive) and not zero */
        AddCodeLine ("bcc %s", LocalLabelName (L2));
        AddCodeLine ("beq %s", LocalLabelName (L2));
        AddCodeLine ("lda #$0001");
        AddCodeLine ("jmp %s", LocalLabelName (L1));
        g_defcodelabel (L2);
        AddCodeLine ("lda #$0000");
        g_defcodelabel (L1);
        return;
    }

    static const char* const ops[4] = {
        "tosgtax", "tosugtax", "tosgteax", "tosugteax"
    };


    /* If the right hand side is const, the lhs is not on stack but still
    ** in the primary register.
    */
    if (flags & CF_CONST) {

        /* Look at the type */
        switch (flags & CF_TYPEMASK) {

            case CF_CHAR:
                if (flags & CF_FORCECHAR) {
                    if (flags & CF_UNSIGNED) {
                        if (val == 0) {
                            /* If we have a compare > 0, we will replace it by
                            ** != 0 here, since both are identical but the
                            ** latter is easier to optimize.
                            */
                            g_ne (flags, val);
                        } else if (val < 0xFF) {
                            /* Use >= instead of > because the former gives
                            ** better code on the 6502 than the latter.
                            */
                            g_ge (flags, val+1);
                        } else {
                            /* Never true */
                            Warning ("Condition is never true");
                            AddCodeLine ("jsr return0");
                        }
                    } else {
                        if ((long) val < 0x7F) {
                            /* Use >= instead of > because the former gives
                            ** better code on the 6502 than the latter.
                            */
                            g_ge (flags, val+1);
                        } else {
                            /* Never true */
                            Warning ("Condition is never true");
                            AddCodeLine ("jsr return0");
                        }
                    }
                    return;
                }
                /* FALLTHROUGH */

            case CF_INT:
                if (flags & CF_UNSIGNED) {
                    /* Unsigned compare */
                    if (val == 0) {
                        /* If we have a compare > 0, we will replace it by
                        ** != 0 here, since both are identical but the latter
                        ** is easier to optimize.
                        */
                        g_ne (flags, val);
                    } else if (val < 0xFFFF) {
                        /* Use >= instead of > because the former gives better
                        ** code on the 6502 than the latter.
                        */
                        g_ge (flags, val+1);
                    } else {
                        /* Never true */
                        Warning ("Condition is never true");
                        AddCodeLine ("jsr return0");
                    }
                } else {
                    /* Signed compare */
                    if ((long) val < 0x7FFF) {
                        g_ge (flags, val+1);
                    } else {
                        /* Never true */
                        Warning ("Condition is never true");
                        AddCodeLine ("jsr return0");
                    }
                }
                return;

            case CF_LONG:
                if (flags & CF_UNSIGNED) {
                    /* Unsigned compare */
                    if (val == 0) {
                        /* If we have a compare > 0, we will replace it by
                        ** != 0 here, since both are identical but the latter
                        ** is easier to optimize.
                        */
                        g_ne (flags, val);
                    } else if (val < 0xFFFFFFFF) {
                        /* Use >= instead of > because the former gives better
                        ** code on the 6502 than the latter.
                        */
                        g_ge (flags, val+1);
                    } else {
                        /* Never true */
                        Warning ("Condition is never true");
                        AddCodeLine ("jsr return0");
                    }
                } else {
                    /* Signed compare */
                    if ((long) val < 0x7FFFFFFF) {
                        g_ge (flags, val+1);
                    } else {
                        /* Never true */
                        Warning ("Condition is never true");
                        AddCodeLine ("jsr return0");
                    }
                }
                return;

            default:
                typeerror (flags);
        }

        /* If we go here, we didn't emit code. Push the lhs on stack and fall
        ** into the normal, non-optimized stuff. Note: The standard stuff will
        ** always work with ints.
        */
        flags &= ~CF_FORCECHAR;
        g_push (flags & ~CF_CONST, 0);
    }

    /* Use long way over the stack */
    oper (flags, val, ops);
}



void g_ge (unsigned flags, unsigned long val)
/* Test for greater than or equal to */
{
    if (Target == TGT_UCGS) {
        UCGS_Compare (flags, val, UCGS_CMP_GE);
        return;
    }

    if (CPU == CPU_65816) {
        /* Set carry on greater or equal, signed compares invert the sign bit
        ** of both operands to use the unsigned carry. Materialize 0/1.
        */
        unsigned L1 = GetLocalLabel ();
        unsigned L2 = GetLocalLabel ();
        int signedcmp = (flags & CF_UNSIGNED) == 0;

        switch (flags & CF_TYPEMASK) {
            case CF_CHAR:
            case CF_INT:
                if (flags & CF_CONST) {
                    if (signedcmp) {
                        AddCodeLine ("eor #$8000");
                        AddCodeLine ("cmp #$%04X", (unsigned short) (val ^ 0x8000));
                    } else {
                        AddCodeLine ("cmp #$%04X", (unsigned short) val);
                    }
                } else {
                    if (signedcmp) {
                        AddCodeLine ("eor #$8000");
                    }
                    AddCodeLine ("sta $00E2");
                    AddCodeLine ("lda $1,s");
                    AddCodeLine ("ply");           /* discard the lhs */
                    pop (flags);
                    if (signedcmp) {
                        AddCodeLine ("eor #$8000");
                    }
                    AddCodeLine ("sec");
                    AddCodeLine ("sbc $00E2");
                }
                break;

            case CF_LONG:
                if (flags & CF_CONST) {
                    AddCodeLine ("sec");
                    AddCodeLine ("sbc #$%04X", (unsigned short) val);
                    AddCodeLine ("txa");
                    if (signedcmp) {
                        AddCodeLine ("eor #$8000");
                    }
                    AddCodeLine ("sbc #$%04X",
                                  (unsigned short) ((val >> 16) ^ (signedcmp? 0x8000 : 0)));
                } else {
                    AddCodeLine ("sta $00E2");
                    AddCodeLine ("txa");
                    if (signedcmp) {
                        AddCodeLine ("eor #$8000");
                    }
                    AddCodeLine ("sta $00E4");
                    AddCodeLine ("lda $1,s");
                    AddCodeLine ("sta $00EA");
                    AddCodeLine ("lda $3,s");
                    AddCodeLine ("sta $00EC");
                    AddCodeLine ("ply");           /* discard the lhs */
                    AddCodeLine ("ply");
                    pop (flags);
                    AddCodeLine ("sec");
                    AddCodeLine ("lda $00EA");
                    AddCodeLine ("sbc $00E2");
                    AddCodeLine ("lda $00EC");
                    if (signedcmp) {
                        AddCodeLine ("eor #$8000");
                    }
                    AddCodeLine ("sbc $00E4");
                }
                break;

            default:
                typeerror (flags);
                break;
        }

        /* Carry set means greater or equal */
        AddCodeLine ("bcs %s", LocalLabelName (L1));
        AddCodeLine ("lda #$0000");
        AddCodeLine ("jmp %s", LocalLabelName (L2));
        g_defcodelabel (L1);
        AddCodeLine ("lda #$0001");
        g_defcodelabel (L2);
        return;
    }

    static const char* const ops[4] = {
        "tosgeax", "tosugeax", "tosgeeax", "tosugeeax"
    };

    unsigned Label;


    /* If the right hand side is const, the lhs is not on stack but still
    ** in the primary register.
    */
    if (flags & CF_CONST) {

        /* Because the handling of the overflow flag is too complex for
        ** inlining, we can handle only unsigned compares, and signed
        ** compares against zero here.
        */
        if (flags & CF_UNSIGNED) {

            /* Give a warning in some special cases */
            if (val == 0) {
                Warning ("Condition is always true");
                AddCodeLine ("jsr return1");
                return;
            }

            /* Look at the type */
            switch (flags & CF_TYPEMASK) {

                case CF_CHAR:
                    if (flags & CF_FORCECHAR) {
                        /* Do a subtraction. Condition is true if carry set */
                        AddCodeLine ("cmp #$%02X", (unsigned char)val);
                        AddCodeLine ("lda #$00");
                        AddCodeLine ("ldx #$00");
                        AddCodeLine ("rol a");
                        return;
                    }
                    /* FALLTHROUGH */

                case CF_INT:
                    /* Do a subtraction. Condition is true if carry set */
                    AddCodeLine ("cmp #$%02X", (unsigned char)val);
                    AddCodeLine ("txa");
                    AddCodeLine ("sbc #$%02X", (unsigned char)(val >> 8));
                    AddCodeLine ("lda #$00");
                    AddCodeLine ("ldx #$00");
                    AddCodeLine ("rol a");
                    return;

                case CF_LONG:
                    /* Do a subtraction. Condition is true if carry set */
                    AddCodeLine ("cmp #$%02X", (unsigned char)val);
                    AddCodeLine ("txa");
                    AddCodeLine ("sbc #$%02X", (unsigned char)(val >> 8));
                    AddCodeLine ("lda sreg");
                    AddCodeLine ("sbc #$%02X", (unsigned char)(val >> 16));
                    AddCodeLine ("lda sreg+1");
                    AddCodeLine ("sbc #$%02X", (unsigned char)(val >> 24));
                    AddCodeLine ("lda #$00");
                    AddCodeLine ("ldx #$00");
                    AddCodeLine ("rol a");
                    return;

                default:
                    typeerror (flags);
            }

        } else if (val == 0) {

            /* A signed compare against zero must only look at the sign bit */
            switch (flags & CF_TYPEMASK) {

                case CF_CHAR:
                    if (flags & CF_FORCECHAR) {
                        AddCodeLine ("tax");
                        AddCodeLine ("jsr boolge");
                        return;
                    }
                    /* FALLTHROUGH */

                case CF_INT:
                    /* Just test the high byte */
                    AddCodeLine ("txa");
                    AddCodeLine ("jsr boolge");
                    return;

                case CF_LONG:
                    /* Just test the high byte */
                    AddCodeLine ("lda sreg+1");
                    AddCodeLine ("jsr boolge");
                    return;

                default:
                    typeerror (flags);
            }

        } else {

            /* Signed compare against a constant != zero */
            switch (flags & CF_TYPEMASK) {

                case CF_CHAR:
                    if (flags & CF_FORCECHAR) {
                        Label = GetLocalLabel ();
                        AddCodeLine ("sec");
                        AddCodeLine ("sbc #$%02X", (unsigned char)val);
                        AddCodeLine ("bvs %s", LocalLabelName (Label));
                        AddCodeLine ("eor #$80");
                        g_defcodelabel (Label);
                        AddCodeLine ("asl a");          /* Bit 7 -> carry */
                        AddCodeLine ("lda #$00");
                        AddCodeLine ("ldx #$00");
                        AddCodeLine ("rol a");
                        return;
                    }
                    /* FALLTHROUGH */

                case CF_INT:
                    /* Do a subtraction */
                    Label = GetLocalLabel ();
                    AddCodeLine ("cmp #$%02X", (unsigned char)val);
                    AddCodeLine ("txa");
                    AddCodeLine ("sbc #$%02X", (unsigned char)(val >> 8));
                    AddCodeLine ("bvs %s", LocalLabelName (Label));
                    AddCodeLine ("eor #$80");
                    g_defcodelabel (Label);
                    AddCodeLine ("asl a");          /* Bit 7 -> carry */
                    AddCodeLine ("lda #$00");
                    AddCodeLine ("ldx #$00");
                    AddCodeLine ("rol a");
                    return;

                case CF_LONG:
                    /* This one is too costly */
                    break;

                default:
                    typeerror (flags);
            }
        }

        /* If we go here, we didn't emit code. Push the lhs on stack and fall
        ** into the normal, non-optimized stuff. Note: The standard stuff will
        ** always work with ints.
        */
        flags &= ~CF_FORCECHAR;
        g_push (flags & ~CF_CONST, 0);
    }

    /* Use long way over the stack */
    oper (flags, val, ops);
}



/*****************************************************************************/
/*                         Allocating static storage                         */
/*****************************************************************************/



void g_res (unsigned n)
/* Reserve static storage, n bytes */
{
    AddDataLine ("\t.res\t%u,$00", n);
}



void g_defdata (unsigned flags, unsigned long val, long offs)
/* Define data with the size given in flags */
{
    if (flags & CF_CONST) {

        /* Numeric constant */
        switch (flags & CF_TYPEMASK) {

            case CF_CHAR:
                AddDataLine ("\t.byte\t$%02lX", val & 0xFF);
                break;

            case CF_INT:
                AddDataLine ("\t.word\t$%04lX", val & 0xFFFF);
                break;

            case CF_LONG:
                AddDataLine ("\t.dword\t$%08lX", val & 0xFFFFFFFF);
                break;

            default:
                typeerror (flags);
                break;

        }

    } else {

        /* Create the correct label name */
        const char* Label = GetLabelName (flags, val, offs);

        /* Labels are always 16 bit */
        AddDataLine ("\t.addr\t%s", Label);

    }
}



void g_defbytes (const void* Bytes, unsigned Count)
/* Output a row of bytes as a constant */
{
    unsigned Chunk;
    char Buf [128];
    char* B;

    /* Cast the buffer pointer */
    const unsigned char* Data = (const unsigned char*) Bytes;

    /* Output the stuff */
    while (Count) {

        /* How many go into this line? */
        if ((Chunk = Count) > 16) {
            Chunk = 16;
        }
        Count -= Chunk;

        /* Output one line */
        strcpy (Buf, "\t.byte\t");
        B = Buf + 7;
        do {
            B += sprintf (B, "$%02X", *Data++);
            if (--Chunk) {
                *B++ = ',';
            }
        } while (Chunk);

        /* Output the line */
        AddDataLine ("%s", Buf);
    }
}



void g_zerobytes (unsigned Count)
/* Output Count bytes of data initialized with zero */
{
    if (Count > 0) {
        AddDataLine ("\t.res\t%u,$00", Count);
    }
}



void g_initregister (unsigned Label, unsigned Reg, unsigned Size)
/* Initialize a register variable from static initialization data */
{
    if (CPU == CPU_65816) {
        Internal("g_initregister not implemented for 65816");
    }

    /* Register variables do always have less than 128 bytes */
    unsigned CodeLabel = GetLocalLabel ();
    AddCodeLine ("ldx #$%02X", (unsigned char) (Size - 1));
    g_defcodelabel (CodeLabel);
    AddCodeLine ("lda %s,x", GetLabelName (CF_STATIC, Label, 0));
    AddCodeLine ("sta %s,x", GetLabelName (CF_REGVAR, Reg, 0));
    AddCodeLine ("dex");
    AddCodeLine ("bpl %s", LocalLabelName (CodeLabel));
}



void g_initauto (unsigned Label, unsigned Size)
/* Initialize a local variable at stack offset zero from static data */
{
    if (CPU == CPU_65816) {
        /* Copy the initializer template into the frame (remediation
        ** 2.3, loop shape re-taken by remediation 1.3). On apple2gs
        ** the frame lives on the hardware stack: the GSSquared core
        ** writes every implicit push (PHB/PEA/JSR/PHA) to the two
        ** bytes above SP and stack-relative loads read from SP+d, so
        ** the slot a Size-byte auto was pushed into spans
        ** [SP+1 .. SP+Size].  SP+1 (not SP!) is staged into the $00EA
        ** cell; the template then walks in 16-bit pair stores at
        ** stride 2, which is byte exact without any mode switch and
        ** keeps every read inside [template .. template+Size-1] and
        ** every write inside the slot.  Odd addresses are legal for
        ** M16 accesses on this core (the old loop already used them).
        ** The two 6502 loop shapes ported verbatim from the 6502 arm
        ** copied overlapping M16 pairs at byte stride: they skewed
        ** the frame one byte low and wrote one template byte past the
        ** slot top - into the next frame slot or the return address.
        ** On ucgs the frame hangs off the SSP cell: X walks the frame
        ** from the $E4/$E6 base while $E8 walks the template, whole
        ** pairs travel through the cell op - byte exact whatever the
        ** frame base parity is, since an odd Size leaves SSP odd for
        ** the next frame - and an odd final byte is spliced in without
        ** the walker, whose X does not survive UCGS_CharLd.
        ** CheckLocalOffs reports too large frames with Error in both
        ** arms.
        */
        unsigned CodeLabel = GetLocalLabel ();

        CheckLocalOffs (Size);
        if (Target != TGT_UCGS) {
            /* Pair walk (remediation 1.3): stage SP+1, then copy the
            ** template in M16 pairs at stride 2.  The walk covers the
            ** half-open pair range [0 .. Limit), so an even Size is
            ** done by the loop and an odd one ends with a single
            ** shifted pair store at offset Size-2 whose low byte
            ** rewrites the template byte already sitting there.  No
            ** load reads past template+Size-1 and no store leaves
            ** [SP+1 .. SP+Size].  A one-byte object takes a byte
            ** store under sep #$20 (proved on this core by the 2.1
            ** closure); its pair store would reach below the slot.
            */
            unsigned Limit = (Size & 0x01U) ? Size - 1 : Size;
            AddCodeLine ("tsc");
            AddCodeLine ("ina");
            AddCodeLine ("sta $00EA");
            AddCodeLine ("ldy #$0000");
            if (Size == 1) {
                AddCodeLine ("sep #$20");
                AddCodeLine ("lda %s", GetLabelName (CF_STATIC, Label, 0));
                AddCodeLine ("sta ($00EA),y");
                AddCodeLine ("rep #$20");
            } else {
                g_defcodelabel (CodeLabel);
                AddCodeLine ("lda %s,y", GetLabelName (CF_STATIC, Label, 0));
                AddCodeLine ("sta ($00EA),y");
                AddCodeLine ("iny");
                AddCodeLine ("iny");
                AddCodeLine ("cpy #$%04X", Limit);
                AddCodeLine ("bne %s", LocalLabelName (CodeLabel));
                if ((Size & 0x01U) != 0) {
                    AddCodeLine ("dey");
                    AddCodeLine ("lda %s+%u",
                                 GetLabelName (CF_STATIC, Label, 0),
                                 Size - 2);
                    AddCodeLine ("sta ($00EA),y");
                }
            }
        } else {
            AddCodeLine ("lda #%s", GetLabelName (CF_STATIC, Label, 0));
            AddCodeLine ("sta $E8");
            AddCodeLine ("lda $E4");
            AddCodeLine ("tax");
            if ((Size & 0x02U) != 0) {
                UCGS_CopyPair ("$E6");
            }
            if ((Size & 0xFCU) != 0) {
                AddCodeLine ("ldy #$0000");
                g_defcodelabel (CodeLabel);
                UCGS_CopyPair ("$E6");
                UCGS_CopyPair ("$E6");
                AddCodeLine ("iny");
                AddCodeLine ("cpy #$%04X", Size / 4);
                AddCodeLine ("bne %s", LocalLabelName (CodeLabel));
            }
            if ((Size & 0x01U) != 0) {
                UCGS_CopyLastByte ("$E6", GetLocalLabel (), "$E4", Size - 1);
            }
        }
        return;
    }

    unsigned CodeLabel = GetLocalLabel ();

    CheckLocalOffs (Size);

    if (Size <= 128) {
        AddCodeLine ("ldy #$%02X", Size-1);
        g_defcodelabel (CodeLabel);
        AddCodeLine ("lda %s,y", GetLabelName (CF_STATIC, Label, 0));
        AddCodeLine ("sta (sp),y");
        AddCodeLine ("dey");
        AddCodeLine ("bpl %s", LocalLabelName (CodeLabel));
    } else if (Size <= 256) {
        AddCodeLine ("ldy #$00");
        g_defcodelabel (CodeLabel);
        AddCodeLine ("lda %s,y", GetLabelName (CF_STATIC, Label, 0));
        AddCodeLine ("sta (sp),y");
        AddCodeLine ("iny");
        AddCmpCodeIfSizeNot256 ("cpy #$%02X", Size);
        AddCodeLine ("bne %s", LocalLabelName (CodeLabel));
    }
}



void g_initstatic (unsigned InitLabel, unsigned VarLabel, unsigned Size)
/* Initialize a static local variable from static initialization data */
{
    if (CPU == CPU_65816) {
        /* The g_initauto loops with an absolute destination (remediation
        ** 2.3). Statics resolve in the UCGS_ADRBANK cell $FC on ucgs (patch 11),
        ** so X walks the object while $E8 walks the template and the
        ** pair travels through the cell op; an odd byte splices at
        ** whatever parity the object address has. The memcpy() shape
        ** below needs a library the 65816 targets do not have yet, but
        ** the loops cover every size, so it stays out of reach here.
        */
        unsigned CodeLabel = GetLocalLabel ();

        if (Target != TGT_UCGS) {
            /* Pair walk mirroring g_initauto (remediation 1.3): M16
            ** pairs at stride 2 cover [VarLabel .. VarLabel+Size-1]
            ** exactly.  The old byte-stride loop wrote one stray
            ** template byte at VarLabel+Size, into the next DATA
            ** object.  Odd sizes end with the idempotent shifted pair
            ** at offset Size-2; Size 1 takes the sep #$20 byte store.
            */
            unsigned Limit = (Size & 0x01U) ? Size - 1 : Size;
            AddCodeLine ("ldy #$0000");
            if (Size == 1) {
                AddCodeLine ("sep #$20");
                AddCodeLine ("lda %s", GetLabelName (CF_STATIC, InitLabel, 0));
                AddCodeLine ("sta %s,y", GetLabelName (CF_STATIC, VarLabel, 0));
                AddCodeLine ("rep #$20");
            } else {
                g_defcodelabel (CodeLabel);
                AddCodeLine ("lda %s,y", GetLabelName (CF_STATIC, InitLabel, 0));
                AddCodeLine ("sta %s,y", GetLabelName (CF_STATIC, VarLabel, 0));
                AddCodeLine ("iny");
                AddCodeLine ("iny");
                AddCodeLine ("cpy #$%04X", Limit);
                AddCodeLine ("bne %s", LocalLabelName (CodeLabel));
                if ((Size & 0x01U) != 0) {
                    AddCodeLine ("dey");
                    AddCodeLine ("lda %s+%u",
                                 GetLabelName (CF_STATIC, InitLabel, 0),
                                 Size - 2);
                    AddCodeLine ("sta %s,y", GetLabelName (CF_STATIC, VarLabel, 0));
                }
            }
        } else {
            char BaseBuf [256];
            /* Capture the object base before any later GetLabelName ()
            ** reuses its static buffer; the tail byte is computed from
            ** this immediate because X cannot cross UCGS_CharLd. */
            xsprintf (BaseBuf, sizeof (BaseBuf), "#%s",
                      GetLabelName (CF_STATIC, VarLabel, 0));
            AddCodeLine ("lda #%s", GetLabelName (CF_STATIC, InitLabel, 0));
            AddCodeLine ("sta $E8");
            AddCodeLine ("ldx #%s", GetLabelName (CF_STATIC, VarLabel, 0));
            if ((Size & 0x02U) != 0) {
                UCGS_CopyPair (UCGS_ADRBANK_CELL);
            }
            if ((Size & 0xFCU) != 0) {
                AddCodeLine ("ldy #$0000");
                g_defcodelabel (CodeLabel);
                UCGS_CopyPair (UCGS_ADRBANK_CELL);
                UCGS_CopyPair (UCGS_ADRBANK_CELL);
                AddCodeLine ("iny");
                AddCodeLine ("cpy #$%04X", Size / 4);
                AddCodeLine ("bne %s", LocalLabelName (CodeLabel));
            }
            if ((Size & 0x01U) != 0) {
                UCGS_CopyLastByte (UCGS_ADRBANK_CELL, GetLocalLabel (), BaseBuf,
                                   Size - 1);
            }
        }
        return;
    }

    if (Size <= 128) {
        unsigned CodeLabel = GetLocalLabel ();
        AddCodeLine ("ldy #$%02X", Size-1);
        g_defcodelabel (CodeLabel);
        AddCodeLine ("lda %s,y", GetLabelName (CF_STATIC, InitLabel, 0));
        AddCodeLine ("sta %s,y", GetLabelName (CF_STATIC, VarLabel, 0));
        AddCodeLine ("dey");
        AddCodeLine ("bpl %s", LocalLabelName (CodeLabel));
    } else if (Size <= 256) {
        unsigned CodeLabel = GetLocalLabel ();
        AddCodeLine ("ldy #$00");
        g_defcodelabel (CodeLabel);
        AddCodeLine ("lda %s,y", GetLabelName (CF_STATIC, InitLabel, 0));
        AddCodeLine ("sta %s,y", GetLabelName (CF_STATIC, VarLabel, 0));
        AddCodeLine ("iny");
        AddCmpCodeIfSizeNot256 ("cpy #$%02X", Size);
        AddCodeLine ("bne %s", LocalLabelName (CodeLabel));
    } else {
        /* Use the easy way here: memcpy() */
        g_getimmed (CF_STATIC, VarLabel, 0);
        AddCodeLine ("jsr pushax");
        g_getimmed (CF_STATIC, InitLabel, 0);
        AddCodeLine ("jsr pushax");
        g_getimmed (CF_INT | CF_UNSIGNED | CF_CONST, Size, 0);
        AddCodeLine ("jsr %s", GetLabelName (CF_EXTERNAL, (uintptr_t) "memcpy", 0));
    }
}



/*****************************************************************************/
/*                             Switch statement                              */
/*****************************************************************************/



static void EmitFlatCases65816 (Collection* Nodes, unsigned Depth,
                                unsigned Sel, unsigned long Prefix)
/* Recurse through the byte-keyed case tree accumulating the full case
** value, then compare each whole value against the primary registers.
** The bytes come from the tree itself, so a negative case value carries
** its 0xFF extension bytes already.  Sel is the selector's tree depth
** at the top: 2 compares only A (the whole int), 3 and 4 compare X for
** the high half first, then A, so each case still preserves both
** registers for the next one.
*/
{
    unsigned I;

    for (I = 0; I < CollCount (Nodes); ++I) {
        CaseNode* N = CollAtUnchecked (Nodes, I);
        unsigned long Val = Prefix |
                            ((unsigned long) CN_GetValue (N) << ((Depth - 1) * 8));
        if (Depth > 1) {
            EmitFlatCases65816 (N->Nodes, Depth - 1, Sel, Val);
        } else if (CN_GetLabel (N) != 0) {
            if (Sel == 2) {
                AddCodeLine ("cmp #$%04X", (unsigned) (Val & 0xFFFFUL));
                g_falsejump (0, CN_GetLabel (N));
            } else {
                /* ca65 has no 16-bit relative conditional branch and no
                ** Jcc form, so the two-stage match is a pair of bne
                ** hops over a jmp, landing on the skip label; cpx and
                ** cmp leave their registers for the next case.
                */
                unsigned L = GetLocalLabel ();
                AddCodeLine ("cpx #$%04X", (unsigned) ((Val >> 16) & 0xFFFFUL));
                AddCodeLine ("bne %s", LocalLabelName (L));
                AddCodeLine ("cmp #$%04X", (unsigned) (Val & 0xFFFFUL));
                AddCodeLine ("bne %s", LocalLabelName (L));
                AddCodeLine ("jmp %s", LocalLabelName (CN_GetLabel (N)));
                g_defcodelabel (L);
            }
        }
    }
}



void g_switch (Collection* Nodes, unsigned DefaultLabel, unsigned Depth)
/* Generate code for a switch statement */
{
    if (CPU == CPU_65816) {
        unsigned I;

        /* Char selectors are one byte and arrive in A, zero- or
        ** sign-extended to 16 bits.  cmp keeps A, so each case can
        ** reuse it.  This is the shape the recorded switch kernel was
        ** measured on, so it stays exactly as it was.
        */
        if (Depth == 1) {
            for (I = 0; I < CollCount (Nodes); ++I) {
                CaseNode* N = CollAtUnchecked (Nodes, I);
                AddCodeLine ("cmp #$00%02X", CN_GetValue (N));
                g_falsejump (0, CN_GetLabel (N));
            }
            g_jump (DefaultLabel);
            return;
        }

        /* Wider selectors are a byte tree keyed on the 6502 A/X byte
        ** split this target does not use: the value sits in the A:X
        ** pair as 16-bit halves.  Flatten the tree back to whole case
        ** values and compare them one 16-bit register stage at a time.
        */
        if (Depth > 4) {
            Internal ("Invalid depth in g_switch: %u", Depth);
        }
        EmitFlatCases65816 (Nodes, Depth, Depth, 0);
        g_jump (DefaultLabel);
        return;
    }

    unsigned NextLabel = 0;
    unsigned I;

    /* Setup registers and determine which compare insn to use */
    const char* Compare;
    switch (Depth) {
        case 1:
            Compare = "cmp #$%02X";
            break;
        case 2:
            Compare = "cpx #$%02X";
            break;
        case 3:
            AddCodeLine ("ldy sreg");
            Compare = "cpy #$%02X";
            break;
        case 4:
            AddCodeLine ("ldy sreg+1");
            Compare = "cpy #$%02X";
            break;
        default:
            Internal ("Invalid depth in g_switch: %u", Depth);
    }

    /* Walk over all nodes */
    for (I = 0; I < CollCount (Nodes); ++I) {

        /* Get the next case node */
        CaseNode* N = CollAtUnchecked (Nodes, I);

        /* If we have a next label, define it */
        if (NextLabel) {
            g_defcodelabel (NextLabel);
            NextLabel = 0;
        }

        /* Do the compare */
        AddCodeLine (Compare, CN_GetValue (N));

        /* If this is the last level, jump directly to the case code if found */
        if (Depth == 1) {

            /* Branch if equal */
            g_falsejump (0, CN_GetLabel (N));

        } else {

            /* Determine the next label */
            if (I == CollCount (Nodes) - 1) {
                /* Last node means not found */
                g_truejump (0, DefaultLabel);
            } else {
                /* Jump to the next check */
                NextLabel = GetLocalLabel ();
                g_truejump (0, NextLabel);
            }

            /* Check the next level */
            g_switch (N->Nodes, DefaultLabel, Depth-1);

        }
    }

    /* If we go here, we haven't found the label */
    g_jump (DefaultLabel);
}



/*****************************************************************************/
/*                       User supplied assembler code                        */
/*****************************************************************************/



void g_asmcode (struct StrBuf* B)
/* Output one line of assembler code. */
{
    AddCodeLine ("%.*s", (int) SB_GetLen (B), SB_GetConstBuf (B));
}
