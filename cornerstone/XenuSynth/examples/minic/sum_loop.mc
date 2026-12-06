// Sum the integers from 0 through 9 with a C-style for loop.
// expect: 45
int s = 0;
for (int i = 0; i < 10; i = i + 1) {
    s = s + i;
}
s;
