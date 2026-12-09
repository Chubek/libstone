#pragma once
#include <memory>

namespace ccamr { class State; }

// Private, per-execution kernel namespace. Not part of the Tilly SDK ABI.
//
// A Session owns the kernel callbacks registered on one CCAMR State and the
// thread-local lookup they use. Destruction unregisters the callbacks by
// restoring the previous session; native modules are loaded lazily and are
// released with the session. check_only projects interfaces without invoking
// the host C compiler or dlopen.
namespace tilly_kernels {
class Session {
public:
    Session(ccamr::State &, bool check_only);
    ~Session();
    Session(const Session &) = delete;
    Session &operator=(const Session &) = delete;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
