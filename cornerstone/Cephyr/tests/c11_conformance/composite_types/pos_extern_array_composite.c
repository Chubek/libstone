/* C11 6.2.7p3: repeated declarations of an array with an incomplete type and a
 * complete type compose to the complete type. */
extern int table[];
int table[5] = {1, 2, 3, 4, 5};

int main(void) {
    _Static_assert(sizeof table == 5 * sizeof(int), "composite array bound");
    return table[4] - 5;
}
