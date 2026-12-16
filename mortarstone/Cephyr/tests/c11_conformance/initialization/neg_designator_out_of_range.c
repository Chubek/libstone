/* C11 6.7.9p2 and p6: an array designator must lie within the array bound. */
int main(void) {
    int a[2] = {[5] = 1};
    return a[0];
}
