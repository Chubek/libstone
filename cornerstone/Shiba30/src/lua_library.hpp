#pragma once
#include <memory>

namespace ccamr {
class State;
}

namespace shiba_lua {
class Libraries {
    struct Impl;
    std::unique_ptr<Impl> impl;

  public:
    Libraries();
    ~Libraries();
    void bind(ccamr::State &, const char *table);
};
}
