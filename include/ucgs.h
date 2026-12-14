/*
** ucgs.h - target-specific C interface for the ucgs target (remediation
** item 2.6).  The console lives in <conio.h> and the string helpers in
** <string.h>; this header adds only the speed-control pair, which maps
** to the CYAREG soft switch exactly as documented in
** libsrc/ucgs/speed.s.  On the GSSquared-based harnesses the speed
** shadow (UCGS_MB_SPEED) records the choice for the test runners.
*/

#ifndef __UCGS_H
#define __UCGS_H

/* Switch the CPU to 2.8 MHz (CYAREG bit 7 set).  Index registers
** survive the call; the accumulator width is restored before return. */
void __fastcall__ speed_fast (void);

/* Switch the CPU back to 1 MHz (CYAREG bit 7 clear). */
void __fastcall__ speed_slow (void);

/* Macro variants are deliberately absent: the C symbols above are the
** contract, and the harnesses observe them through the speed shadow. */

/* Types and prototypes used by the target runtime live in the generic
** headers; include <conio.h> for cputc/cputs/gotoxy/clrscr and
** <string.h> for memcpy/memset/strlen/strcmp. */

#endif  /* __UCGS_H */
