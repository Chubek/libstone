/* C11 6.2.7p3: composite types are formed recursively for pointer, array and
 * function types. */
int (*p)(int);
int (*p)(int);

int g(int x) { return x; }

int main(void) {
    p = g;
    return p(0);
}
