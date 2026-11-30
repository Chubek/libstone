/* C11 6.7p3: a typedef name may be redefined only to denote the same type. */
typedef int T;
typedef double T;

int main(void) {
    return 0;
}
