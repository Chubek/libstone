/* C11 6.7p3: a typedef name may be redefined to denote the same type.
 * Positive: the second declaration is not an error. */
typedef int T;
typedef int T;
typedef T U;
typedef U T;

int main(void) {
    T a = 1;
    U b = 2;
    return a + b - 3;
}
