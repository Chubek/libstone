/* C11 6.7.3p1: the _Atomic type qualifier and 6.7.2.4 atomic type specifier
 * declare atomic objects. */
_Atomic int a;
int main(void) {
    _Atomic(int) b = 0;
    a = 1;
    b = 2;
    return a + b - 3;
}
