/* C11 6.7.9p19: initializers are applied in list order and the last one for a
 * given subobject wins; a union member may be selected by designator. */
union U { int i; unsigned u; };

int main(void) {
    union U v = {.u = 5};
    return (int)v.u - 5;
}
