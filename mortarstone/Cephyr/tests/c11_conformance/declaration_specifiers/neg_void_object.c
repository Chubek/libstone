/* C11 6.2.5p19: void is an incomplete object type that cannot be completed,
 * so no object may be declared with it. */
void v;

int main(void) {
    return 0;
}
