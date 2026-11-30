/* C11 6.8.4.2p2: no two case constant expressions in the same switch shall
 * have the same value after conversion to the promoted type of the
 * controlling expression. */
int main(void) {
    int x = 0;
    switch (x) {
    case 1:
    case 1:
        break;
    }
    return 0;
}
