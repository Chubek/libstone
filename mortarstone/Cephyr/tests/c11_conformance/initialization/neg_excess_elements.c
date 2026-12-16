/* C11 6.7.9p2: no initializer shall provide a value for an object not
 * contained within the entity being initialized. */
int main(void) {
    int a[2] = {1, 2, 3};
    return a[0];
}
