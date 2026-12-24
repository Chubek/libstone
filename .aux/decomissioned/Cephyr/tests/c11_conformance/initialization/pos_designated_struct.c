/* C11 6.7.9p17: a designator causes the following initializer to begin
 * initialization of the designated subobject. */
struct P { int x; int y; };

int main(void) {
    struct P p = {.y = 2, .x = 1};
    _Static_assert(sizeof p == 2 * sizeof(int), "struct layout");
    return (p.x - 1) + (p.y - 2);
}
