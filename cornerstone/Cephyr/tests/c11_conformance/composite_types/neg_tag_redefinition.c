/* C11 6.7.2.3p1: a specific type shall have its content defined at most once. */
struct S { int a; };
struct S { int b; };

int main(void) {
    return 0;
}
