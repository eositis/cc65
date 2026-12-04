/* Shape golden for the fastcall function pointer call: the last argument
** stays live in the primary across the pointer slot load, so the emitted
** caller code must be pha / lda $N,s / sta $00E0 / pla / jsr __callind.
*/
int add2 (int a, int b)
{
    return a + b;
}

int (*gp) (int, int);

int main (void)
{
    gp = add2;
    return gp (2, 3) != 5;
}
