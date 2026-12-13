/* Leaf kept in its own file so both compilers emit a real call.
** cc65 does not inline across files.
*/

int leaf_add(int a, int b)
{
    return a + b;
}

/* Marker: one byte store to $03E0, which the harness reads between
** kernel intervals.  Lives here, in C, so both halves of the comparison
** run the same source and neither assembler supplies a private copy;
** volatile so the store is not elided or merged.
*/
void mark(unsigned char id)
{
    *(volatile unsigned char *)0x03E0 = id;
}
