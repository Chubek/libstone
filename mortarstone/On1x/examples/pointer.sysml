fn main() -> int = {
    let p = alloc(8);
    store(p, 42);
    print_int(load(p));
    free(p);
    0
};
