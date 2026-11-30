/* C11 6.7.9p14: successive bytes including the terminating null character
 * initialize the array; there must be room for them. */
int main(void) {
    char s[2] = "abc";
    return s[0];
}
