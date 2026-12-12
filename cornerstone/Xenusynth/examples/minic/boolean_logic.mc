// Short-circuit boolean logic feeding a conditional. The right-hand side of
// || is not evaluated when the left-hand side is true.
// expect: 11
bool enabled = true;
bool blocked = false;
int x = 0;
if (enabled || (1 / 0 == 0)) {
    if (!blocked) {
        x = 11;
    } else {
        x = 22;
    }
} else {
    x = 33;
}
x;
