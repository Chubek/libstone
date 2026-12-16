/* C11 6.9p2: the storage-class specifiers auto and register shall not appear
 * in the declaration specifiers in an external declaration. */
auto int x;

int main(void) {
    return 0;
}
