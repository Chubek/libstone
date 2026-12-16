/* C11 6.2.7p2: declarations of the same function must have compatible types. */
int f(int);
double f(int x) { return x; }

int main(void) {
    return 0;
}
