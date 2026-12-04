/* Shape golden for the char stack slot on the 65816: an uninitialized
** char local occupies a two byte slot, reserved with pha (a 16 bit
** push).  The pre fix byte sized slot emitted an odd size pad via phb.
*/
unsigned char f (void)
{
    unsigned char c;
    c = 1;
    return c;
}
