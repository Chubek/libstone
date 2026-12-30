#include <stdio.h>

/* Deliberately independent of the emitted kernel and its headers. */
int main(void) {
    for (int a = -10; a <= 10; ++a)
        for (int b = -10; b <= 10; ++b)
            printf("%d\n", a + b);
    return 0;
}
