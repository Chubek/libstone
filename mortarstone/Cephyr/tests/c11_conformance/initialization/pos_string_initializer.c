/* C11 6.7.9p14: an array of character type may be initialized by a character
 * string literal, including the terminating null character if there is room. */
int main(void) {
    char s[] = "abc";
    char t[5] = "ab";
    _Static_assert(sizeof s == 4, "size includes the null terminator");
    _Static_assert(sizeof t == 5, "short initializer zero-fills the remainder");
    return s[3] + t[4];
}
