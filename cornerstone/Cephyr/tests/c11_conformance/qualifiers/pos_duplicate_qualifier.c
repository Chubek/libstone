/* C11 6.7.3p5: if the same qualifier appears more than once in the same
 * specifier-qualifier-list, the behavior is the same as if it appeared once. */
int main(void) {
    const const int x = 1;
    volatile volatile int y = 2;
    const volatile const int z = 3;
    return x + y + z - 6;
}
