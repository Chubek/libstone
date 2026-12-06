// Euclid's algorithm on 48 and 18. The temporary t lives in the loop body
// and is re-initialized on every iteration.
// expect: 6
int a = 48;
int b = 18;
while (b != 0) {
    int t = b;
    b = a % b;
    a = t;
}
a;
