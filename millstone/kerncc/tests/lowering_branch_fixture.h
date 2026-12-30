int choose(int a, int b) {
    if (a < 0) return b;
    else return a;
}

int nested(int a, int b) {
    if (a) {
        if (b) return a;
    }
    return b;
}

int guarded(int a, int b) {
    if (a && b) return a / b;
    if (a || b) return 7;
    return 0;
}
