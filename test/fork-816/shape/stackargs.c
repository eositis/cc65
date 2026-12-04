/* Shape golden for 65816 stack argument reads after an extra push: with
** the first operand pha'd, the caller slots move down two bytes, so the
** codegen must read the parameters at $05,s and $03,s, never $03,s and
** $01,s.
*/
int f (int a, int b)
{
    return a + b + a;
}
