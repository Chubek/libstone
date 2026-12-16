/* C11 6.7.2p2: signed and unsigned shall not both appear. */
int main(void) {
    signed unsigned int x = 1;
    return x;
}
