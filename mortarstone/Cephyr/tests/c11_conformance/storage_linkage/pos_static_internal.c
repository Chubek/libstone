/* C11 6.2.2p3: a file-scope declaration with static has internal linkage. */
static int counter;
static int bump(void) { return ++counter; }

int main(void) {
    return bump() - 1;
}
