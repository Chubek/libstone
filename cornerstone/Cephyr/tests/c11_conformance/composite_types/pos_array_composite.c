/* C11 6.2.7p3: if one type is an array of unknown size and the other is an
 * array of known size, the composite type is the array of known size. */
int a[];
int a[10];

int main(void) {
    _Static_assert(sizeof a == 10 * sizeof(int), "composite array bound");
    return a[0];
}
