/*
** apple2gs.h - target-specific C interface for the apple2gs target
** (remediation item 2.6).  The console lives in <conio.h> and the
** string helpers in <string.h>; this header adds only the speed-control
** pair, which maps to the CYAREG soft switch exactly as documented in
** libsrc/apple2gs/speed.s.  The test harnesses read the speed shadow
** (A2GS_MB_SPEED) to prove the switch really happened.
*/

#ifndef __APPLE2GS_H
#define __APPLE2GS_H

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

#endif  /* __APPLE2GS_H */
