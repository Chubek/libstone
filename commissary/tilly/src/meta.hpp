#ifndef TILLY_META_HPP
#define TILLY_META_HPP

#include "ccamr/ccamr.hpp"
#include "tilly/TillyExecutor.h"

#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace tilly_meta {
class State {
public:
    State(const tilly_run_options_t &run, std::string_view source, size_t limit);
    void declare(std::string_view raw);
    std::string names() const;
    void start();
    ccamr::Value value(std::string_view name, const ccamr::Value &option);
    int exit_status = 0;

private:
    struct Declaration {
        std::string name, text, path;
        bool shell = false;
        int fd = 1;
    };
    const tilly_run_options_t &run_;
    std::string source_, uuid_;
    size_t limit_;
    bool started_ = false;
    std::vector<Declaration> declarations_;
    std::map<std::string, std::string, std::less<>> values_;
};

class Active {
public:
    explicit Active(State &state);
    ~Active();
    Active(const Active &) = delete;
    Active &operator=(const Active &) = delete;
private:
    State *previous_;
};

State &active();
void record_exit_status(int status);
}
#endif
