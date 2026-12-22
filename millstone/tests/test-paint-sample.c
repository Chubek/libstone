#include "mulib-paint-sample.h"
#undef NDEBUG
#include <assert.h>

int main(void)
{
    mulib_xy origin = {0, 0}, right = {4, 0};
    double t;
    assert(mulib_tile_first(-1, 0, 4) == 3);
    assert(mulib_tile_first(7, 2, -4) == 3);
    assert(mulib_tile_first(10, 2, 4) == 2);
    assert(mulib_axial_parameter((mulib_xy){1, 3}, origin, right, 0, 0, &t) && t == .25);
    assert(!mulib_axial_parameter((mulib_xy){-1, 3}, origin, right, 0, 0, &t));
    assert(mulib_axial_parameter((mulib_xy){-1, 3}, origin, right, 1, 0, &t) && t == 0);
    assert(mulib_radial_parameter((mulib_xy){2, 0}, origin, 4, origin, 0, 0, 0, &t) && t == .5);
    assert(!mulib_radial_parameter((mulib_xy){5, 0}, origin, 0, origin, 4, 0, 0, &t));
    assert(mulib_radial_parameter((mulib_xy){5, 0}, origin, 0, origin, 4, 0, 1, &t) && t == 1);
    assert(mulib_radial_parameter((mulib_xy){.5, 0}, origin, 4, origin, 1, 0, 1, &t) && t == 1);
    assert(mulib_radial_parameter((mulib_xy){2, 0}, origin, 1, right, 1, 0, 0, &t) && t == .75);
    assert(!mulib_radial_parameter((mulib_xy){2, 2}, origin, 1, right, 1, 0, 0, &t));
    /* The leading circle boundary continues beyond t=1 at constant radius. */
    assert(mulib_radial_parameter((mulib_xy){6, 0}, origin, 1, right, 1, 0, 1, &t) && t == 1);
}
