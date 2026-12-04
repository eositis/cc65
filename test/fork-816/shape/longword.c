/* Shape golden for CF_LONG static stores: on the 65816 a long is two
** 16 bit halves, the high half lives at symbol + 2, never + 1.
*/
long L;

void f (void)
{
    L = 1;
}
