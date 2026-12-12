// An inner declaration shadows the outer x without reusing its slot.
// expect: 11
int x = 1;
{
    int x = 2;
    int y = x + 3;
    y;
}
x + 10;
