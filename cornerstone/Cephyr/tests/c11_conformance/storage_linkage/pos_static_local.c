/* C11 6.2.4p3: an object declared with static has static storage duration for
 * the whole program. */
int next(void) {
    static int n = 0;
    return ++n;
}

int main(void) {
    return next() - 1;
}
