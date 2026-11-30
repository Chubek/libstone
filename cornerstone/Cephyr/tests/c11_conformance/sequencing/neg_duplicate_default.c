/* C11 6.8.4.2p3: at most one default label may appear in a switch. */
int main(void) {
    int x = 0;
    switch (x) {
    default:
        break;
    default:
        break;
    }
    return 0;
}
