#pragma once
#include <refl.hpp>

struct Point {
    double x;
    double y;
    
    double distance() const {
        return std::sqrt(x*x + y*y);
    }
};

REFL_AUTO(type(Point), field(x), field(y), func(distance))
