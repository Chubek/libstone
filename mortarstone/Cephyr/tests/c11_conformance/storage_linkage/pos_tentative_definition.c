/* C11 6.9.2p2: a file-scope declaration without an initializer and without
 * extern is a tentative definition; several are permitted. */
int x;
int x;
int x = 5;

int main(void) {
    return x - 5;
}
