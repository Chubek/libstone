/* C11 6.7.2p2: the list of type specifiers must be one of the permitted
 * multisets; `int int` is not. */
int main(void) {
    int int x = 1;
    return x;
}
