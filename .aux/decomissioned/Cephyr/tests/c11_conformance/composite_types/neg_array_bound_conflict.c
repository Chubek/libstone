/* C11 6.2.7p2: all declarations that refer to the same object shall have
 * compatible types; arrays of different known size are not compatible. */
int a[3];
int a[4];

int main(void) {
    return 0;
}
