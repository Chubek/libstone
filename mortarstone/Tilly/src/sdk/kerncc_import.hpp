#pragma once
#include <memory>
namespace ccamr { class State; }
namespace tilly_kerncc {
// One execution owns its catalog, checked KernIR modules and native libraries.
// A check/inspect session never builds a shared library or executes C code.
class Session {
public:
    Session(ccamr::State&, bool check_only);
    ~Session();
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
