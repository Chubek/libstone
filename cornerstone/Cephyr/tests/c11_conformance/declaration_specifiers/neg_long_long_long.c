/* C11 6.7.2p2: `long long long` is not a permitted type-specifier multiset. */
int main(void) {
    long long long x = 1;
    return (int)x;
}
