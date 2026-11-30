/* C11 6.3.2.3p3: only an integer constant expression with the value 0 is a
 * null pointer constant; other integers require an explicit cast. */
int main(void) {
    int *p = 1;
    (void)p;
    return 0;
}
