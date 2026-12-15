/* locks.c - the "fix then lock" list of docs/cc65-iigs.md:53-61.
   abi_audit.py (item 1.1) compiles this file for both targets and
   asserts the locked behavior per function, so a regression names the
   case that failed instead of just going red.  Keep one function per
   locked behavior; the audit maps function names to assertions. */

volatile long vl;
volatile int  vi;
int           i_sink;
long          l_sink;

/* g_preamble: the output contains .A16 and .I16; checked file-wide. */
void f_preamble (void) { }

/* g_getimmed: 0x12345678 lands as A = $5678, X = $1234, unmasked. */
void f_getimmed (void) { vl = 0x12345678L; }

/* g_add CF_INT: 1+2 stays 16-bit; no sec. */
void f_addint (void)   { i_sink = vi + 2; }

/* g_sub CF_INT */
void f_subint (void)   { i_sink = vi - 2; }

/* g_and CF_INT: the and sequence carries no sec */
void f_andint (void)   { i_sink = vi & 0x0FF0; }

/* g_or CF_INT: and the or sequence carries no clc */
void f_orint (void)    { i_sink = vi | 0x00F0; }

/* g_enter/g_leave: no locals -> RTS only */
void f_frameless (void) { }

/* g_enter/g_leave: with locals -> they are dropped before RTS */
void f_frame (void)    { int loc[3]; loc[0] = 1; loc[1] = 2; l_sink = loc[0] + loc[1]; }

/* g_call: the call itself emits its target setup only; the sequence
   around jsr carries no leftover staging for the callee. */
int  g_ret (int a)     { return a; }
void f_call (void)     { i_sink = g_ret (vi); }

/* getind: Y is set before any (,s),y read of a local */
void f_getind (void)   { int loc[4]; loc[1] = vi; i_sink = loc[1]; vi = loc[vi & 3]; }

/* g_switch cascade: cmp #$00xx then bne/jmp, char precision */
void f_switch (char c) { switch (c) { case 'a': i_sink = 1; break;
                                      case 'b': i_sink = 2; break;
                                      default:  i_sink = 0; } }

/* g_switch depth 2: int selector compares whole in A, negative cases
   arrive sign-extended into the 16-bit pattern */
void f_swint (int c)   { switch (c) { case -3: i_sink = 3; break;
                                      case 0x1234: i_sink = 4; break;
                                      default: i_sink = 0; } }

/* g_switch depth 4: long selector compares the X half first, then A;
   cpx keeps X, so a failed case must not have consumed it */
void f_swlong (long c) { switch (c) { case -70000L: i_sink = 5; break;
                                      case 70000L:  i_sink = 6; break;
                                      default:      i_sink = 0; } }

/* g_push/g_drop: two int arguments pass on S and both arrive */
int  g_pair (int a, int b) { return a + b; }
void f_push2 (void)        { i_sink = g_pair (vi, vi); }

/* char local slot: g_getlocal/g_putlocal char is sign-extended in a
   16-bit stack slot (the sep/rep dance brackets the 8-bit store) */
void f_charslot (void)   { char c = (char) vi; i_sink = c; }

/* g_putlocal CF_CHAR on ucgs (remediation 1.3): a char object is one
   byte, so the store merges the value into its own halfword lane
   instead of writing a whole halfword. The cast carries sign
   extension in the primary's upper byte, and an unmasked merge would
   write that extension over the neighbouring byte - ucgs masks $EE
   down to the value's low byte inside UCGS_CharSt before either the
   even ora or the odd shift uses it. */
void f_charst (void)     { char arr[4]; arr[1] = (char) vi; }

/* g_initauto (remediation 2.3, pair walk in 1.3): a compound
   initializer for a local is copied from the static template into the
   frame. apple2gs stages SP+1 into $00EA (tsc/ina) and walks the
   template as aligned byte pairs - ascending Y, stride 2, cpy limit -
   whatever the size, so there is one shape below and above 128; an
   odd Size re-stores the last template byte at Y-1, and Size 1 takes
   the byte-only sep/rep splice. f_initauto is six bytes (three ints
   on apple2gs, twelve on ucgs' 32-bit int), f_initauto3 is three so
   apple2gs shows the odd tail and ucgs the parity-spliced CopyPair
   tail, f_initauto_one is a single byte, and f_initauto_big is 200
   bytes, above 128, so the cpy limit runs past $0080 with the shape
   unchanged. ucgs walks $E8 as the template through the cell op. */
void f_initauto (void)   { int loc[3] = {1, 2, 3}; i_sink = loc[1]; }
void f_initauto3 (void)  { char loc[3] = {1, 2, 3}; i_sink = loc[2]; }
void f_initauto_one (void) { char one[1] = {'q'}; i_sink = one[0]; }
void f_initauto_big (void) { char buf[200] = "x"; i_sink = buf[3]; }

/* g_initstatic (remediation 2.3): every front end - the 6502 reference
   included - images an initialized static local directly, so the body
   must carry no copy loop; the g_initstatic 65816 arms are on standby
   until a front end starts calling them. */
void f_initstatic (void) { static int sloc[2] = {7, 8}; i_sink = sloc[1]; }

/* f_libsurface (remediation 2.6): the ten library members are declared
   through <conio.h>/<string.h>/<apple2gs.h>/<ucgs.h> and every call
   emits a jsr in the generated assembly for both targets; the audit
   asserts the dispatch.  Runtime behavior is covered by the harness
   probes (uC-GS), archive exports by the COVERAGE matrix. */
#if defined(__APPLE2GS__) || defined(__UCGS__)
#include <conio.h>
#include <string.h>
#if defined(__APPLE2GS__)
#include <apple2gs.h>
#else
#include <ucgs.h>
#endif

static char f_buf[8];

void f_libsurface (void)
{
    cputc ('x');
    cputs ("hi");
    gotoxy (1, 2);
    clrscr ();
    memcpy (f_buf, "abc", 4);
    memset (f_buf, 'z', 4);
    i_sink = (int) strlen ("abcd");
    i_sink = strcmp ("ab", "ac");
    speed_fast ();
    speed_slow ();
}
#endif

/* remediation 2.4: struct assignment copies through memcpy, which takes
   the two object addresses on the stack; every slot is exactly as wide
   as sizeofarg reports - two bytes on the classic word stack, four on
   ucgs' widened slots - so the ArgSize handed to g_call must count the
   pushes, never a fixed literal: the old literal 4 was one slot short
   per ucgs argument (the frame bookkeeping fell off with a StackPtr
   ICE) and apple2gs' caller cleanup lands only because PLY pops 16-bit
   pairs.  f_frame_odd_big locks the matching reserve/drop pair for an
   odd frame above 16: apple2gs reserves with a one-byte phb pad plus
   nine pha, the epilogue releases with phb plus ten 16-bit ply; the
   pre-fix rounding reserved a tenth pha and left rts one byte off.
   ucgs stays in SSP arithmetic for the same frame. */
struct SS { char a; char b[8]; };
struct SS gs1, gs2;

void f_strassign (void)     { gs1 = gs2; }
void f_frame_odd_big (void) { char pad[19]; pad[0] = 1; i_sink = pad[18]; }
