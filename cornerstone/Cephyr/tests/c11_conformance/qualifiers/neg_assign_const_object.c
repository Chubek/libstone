/* C11 6.3.2.1p1: a modifiable lvalue may not have a const-qualified type. */
int main(void) {
    const int c = 1;
    c = 2;
    return c;
}
