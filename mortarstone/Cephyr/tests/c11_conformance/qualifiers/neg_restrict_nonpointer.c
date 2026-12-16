/* C11 6.7.3p2: restrict shall be applied only to pointers to object types. */
int main(void) {
    restrict int x = 0;
    return x;
}
