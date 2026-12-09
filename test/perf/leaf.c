/* Leaf kept in its own file so both compilers emit a real call.
** cc65 does not inline across files.
*/

int leaf_add(int a, int b)
{
    return a + b;
}
