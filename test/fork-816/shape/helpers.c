/* helpers.c - shapes that force every library helper import.
   abi_audit.py (item 1.1) links the compiled corpus against the real
   lib/{apple2gs,ucgs}.lib; any import the archive does not export is
   a finding (this is how a memcpy-style gap surfaces as a link error
   instead of a silent one).  Each shape below exists to reach one or
   more __helpers; keep them volatile-tainted so -O cannot fold them. */

volatile int      vi;
volatile long     vl;
volatile unsigned vu;
volatile unsigned long vul;

int            i_sink;
long           l_sink;

/* __div16/__mod16 + __ldcell/__stcell on ucgs */
void f_div16 (void)  { i_sink = vi / 3; }
void f_mod16 (void)  { i_sink = vi % 7; }

/* __udiv16/__umod16 */
void f_udiv16 (void) { i_sink = (int)(vu / 5u); }
void f_umod16 (void) { i_sink = (int)(vu % 9u); }

/* __div32/__mod32 */
void f_div32 (void)  { l_sink = (int)(vl / 3L); }
void f_mod32 (void)  { l_sink = (int)(vl % 11L); }

/* __udiv32/__umod32 */
void f_udiv32 (void) { l_sink = (int)(vul / 5UL); }
void f_umod32 (void) { l_sink = (int)(vul % 13UL); }

/* __mul16 */
void f_mul16 (void)  { i_sink = vi * 5; }

/* __mul32 */
void f_mul32 (void)  { l_sink = (int)(vl * 7L); }

/* __callind */
int (* volatile fp) (int, int);
int  g_two (int a, int b) { return a + b; }
void f_callind (void)     { i_sink = fp (vi, vi); fp = g_two; }

/* __tst32 (ucgs only; 65816 compares longs inline elsewhere) */
int  f_tst32 (void)  { return vl == 0L; }

/* __ldcell/__stcell heavy: pointer chase through a struct */
struct box { long w; int  n; char tag; };
volatile struct box bx;
void f_cells (void)  { i_sink = bx.w + bx.n + bx.tag; bx.tag = 1; }
