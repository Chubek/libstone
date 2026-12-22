#include "mulib-pathgeom.h"
#include <assert.h>
#include <string.h>

int main(void)
{
    mulib_pathgeom_command a[8] = {{0}}, b[128] = {{0}}, c[128] = {{0}};
    mulib_pathgeom src = {a, 0, 8}, mapped = {b, 0, 128}, flat = {c, 0, 128};
    mulib_pathgeom_command cmd = {MULIB_PATHGEOM_LINE, {{1, 2}, {0, 0}, {0, 0}}};
    mulib_affine m = {2, 0, 0, 3, 10, -1};
    size_t i;
    assert(!mulib_pathgeom_append(&src, cmd));
    cmd.op = MULIB_PATHGEOM_MOVE;
    assert(mulib_pathgeom_append(&src, cmd));
    cmd.op = MULIB_PATHGEOM_CUBIC;
    cmd.p[0] = (mulib_xy){1, 5};
    cmd.p[1] = (mulib_xy){4, 5};
    cmd.p[2] = (mulib_xy){4, 2};
    assert(mulib_pathgeom_append(&src, cmd));
    cmd.op = MULIB_PATHGEOM_CLOSE;
    assert(mulib_pathgeom_append(&src, cmd));
    cmd.op = MULIB_PATHGEOM_LINE;
    cmd.p[0] = (mulib_xy){2, 2};
    assert(mulib_pathgeom_append(&src, cmd));
    assert(mulib_pathgeom_transform(&src, m, &mapped));
    assert(mapped.commands[0].p[0].x == 12 && mapped.commands[0].p[0].y == 5);
    assert(mapped.commands[1].p[2].x == 18 && mapped.commands[1].p[2].y == 5);
    assert(mulib_pathgeom_flatten(&mapped, .1, &flat));
    assert(flat.count > mapped.count);
    assert(flat.commands[0].op == MULIB_PATHGEOM_MOVE);
    assert(flat.commands[flat.count-2].op == MULIB_PATHGEOM_CLOSE);
    assert(flat.commands[flat.count-1].op == MULIB_PATHGEOM_LINE);
    for (i = 1; i < flat.count-2; ++i)
        assert(flat.commands[i].op == MULIB_PATHGEOM_LINE);
    assert(flat.commands[flat.count-3].p[0].x == 18);
    {
        mulib_pathgeom_command before[128];
        size_t count = flat.count;
        memcpy(before, c, sizeof c);
        flat.capacity = 2;
        assert(!mulib_pathgeom_flatten(&mapped, .1, &flat));
        assert(flat.count == count && memcmp(before, c, sizeof c) == 0);
        flat.capacity = 128;
        m.a = INFINITY;
        assert(!mulib_pathgeom_transform(&src, m, &flat));
        assert(flat.count == count && memcmp(before, c, sizeof c) == 0);
    }
    return 0;
}
