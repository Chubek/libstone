/* C11 6.3.1.8p1: usual arithmetic conversions by rank and signedness. */
int main(void) {
    int i = 1;
    unsigned int ui = 1;
    long l = 1;
    unsigned long ul = 1;
    long long ll = 1;

    _Static_assert(_Generic(ui + i, unsigned int: 1, default: 0), "unsigned int wins over int");
    _Static_assert(_Generic(l + ui, long: 1, default: 0), "long wins over unsigned int");
    _Static_assert(_Generic(ul + l, unsigned long: 1, default: 0), "unsigned long wins over long");
    _Static_assert(_Generic(ll + ui, long long: 1, default: 0), "long long wins over unsigned int");
    _Static_assert(_Generic(1 ? ui : i, unsigned int: 1, default: 0), "conditional applies UAC");
    return 0;
}
