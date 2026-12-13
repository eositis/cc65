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
