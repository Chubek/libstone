/* C11 6.7.9p11: the initializer for a scalar shall be a single expression. */
int main(void) {
    int x = {1, 2};
    return x;
}
