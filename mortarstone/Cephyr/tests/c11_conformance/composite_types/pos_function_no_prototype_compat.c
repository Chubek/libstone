/* C11 6.7.6.3p15: a function type with no parameter list is compatible with a
 * prototyped type when every parameter type is compatible with its default
 * argument promotion. */
int f();
int f(int);

int f(int x) { return x; }

int main(void) {
    return f(0);
}
