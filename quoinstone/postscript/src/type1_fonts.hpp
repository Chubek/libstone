#pragma once

#include <postscript/session.hpp>

namespace ccamr {
class State;
}

namespace quoinstone::postscript::detail {
class Type1Fonts {
public:
    explicit Type1Fonts(std::vector<Type1FontSource> sources);
    ~Type1Fonts();
    void install(ccamr::State& state) const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
