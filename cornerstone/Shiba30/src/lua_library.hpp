#pragma once
#include "shiba30.h"
#include <memory>

namespace ccamr {
class State;
}

namespace shiba_lua {
class Libraries {
    struct Impl;
    std::unique_ptr<Impl> impl;

  public:
    explicit Libraries(const sh_context *);
    ~Libraries();
    void bind(ccamr::State &, const char *table);
};
}
