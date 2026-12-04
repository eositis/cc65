/* Shape golden for 16 bit immediates in M16: storing the int constant
** zero must load a 16 bit immediate, never a byte sized stz shortcut.
*/
int x;

void f (void)
{
    x = 0;
}
