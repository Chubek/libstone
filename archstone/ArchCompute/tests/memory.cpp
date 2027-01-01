#include "archcompute/memory.hpp"
#include <cassert>
#include <limits>
#include <optional>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>

using namespace archcompute;

template<class Exception, class F> void fails(F f) {
    bool caught = false;
    try { f(); } catch (const Exception&) { caught = true; }
    assert(caught);
}

int main() {
    HostDomain domain(4 * sizeof(Word));
    auto shared = domain;
    std::optional<HostReadLease> survivor;
    {
        auto b = domain.allocate(4);
        assert(shared.used_bytes() == 4 * sizeof(Word));
        fails<std::length_error>([&] { shared.allocate(1); });
        fails<std::length_error>([&] {
            shared.allocate(std::numeric_limits<std::size_t>::max());
        });
        {
            auto w = b.map_write();
            w.words()[0] = 42;
            fails<std::logic_error>([&] { b.map_read(); });
            fails<std::logic_error>([&] { b.map_write(); });
            auto moved = std::move(w);
            assert(moved.words()[0] == 42);
        }
        survivor.emplace(b.map_read());
        {
            auto r = b.map_read();
            assert(r.words()[0] == 42);
            fails<std::logic_error>([&] { b.map_write(); });
        }
    }
    assert(domain.used_bytes() == 4 * sizeof(Word));
    assert(survivor->words()[0] == 42);
    survivor.reset();
    assert(domain.used_bytes() == 0);
    auto empty = domain.allocate(0);
    assert(empty.map_read().words().empty());
    assert(domain.used_bytes() == 0);

    // Reservations are shared and synchronized across domain copies.
    HostDomain concurrent(sizeof(Word));
    std::vector<std::thread> threads;
    for (int i = 0; i < 8; ++i) {
        threads.emplace_back([concurrent] {
            for (int n = 0; n < 1000; ++n) {
                try {
                    auto b = concurrent.allocate(1);
                    auto w = b.map_write();
                    w.words()[0] = 7;
                } catch (const std::length_error&) {}
            }
        });
    }
    for (auto& t : threads) t.join();
    assert(concurrent.used_bytes() == 0);
}
