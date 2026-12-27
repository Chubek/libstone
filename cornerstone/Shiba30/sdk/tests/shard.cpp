#include <shiba30/sdk.hpp>
#include <iostream>

using namespace shiba30;

template<class F> void expect_error(F fn, string_view message) {
    try {
        fn();
    } catch (const error& e) {
        if (string_view(e.what()).find(message) != string_view::npos) return;
        throw;
    }
    throw std::runtime_error("expected Shiba30 error");
}

int main(int argc, char** argv) try {
    if (argc != 4) return 1;
    session s;
    expect_error([&] { s.load_shard(argv[3]); }, "incompatible Shiba30 shard dispatch table");
    expect_error([&] { s.load_shard(argv[2]); }, "invalid pass in shard");
    s.compile("int value;");
    if (s.current().get(s.current().root()).text == "transformed by shard") return 1;

    s.on(SH_TRANSFORM, [](translation t) {
        if (t.get(t.root()).text == "transformed by shard")
            throw error("shard ran before the earlier native pass");
    });
    s.load_shard(argv[1]);
    expect_error([&] { s.load_shard(argv[1]); }, "shard already loaded");
    s.on(SH_TRANSFORM, [](translation t) {
        if (t.get(t.root()).text != "transformed by shard")
            throw error("shard did not run before the later native pass");
    });
    s.compile("int value;");

    session isolated;
    isolated.compile("int value;");
    if (isolated.current().get(isolated.current().root()).text == "transformed by shard") return 1;
    isolated.load_shard(argv[1]);
    expect_error([&] { isolated.compile("int fail_shard;"); }, "shard refused input");
    isolated.compile("int value;");
    if (isolated.current().get(isolated.current().root()).text != "transformed by shard") return 1;

    s.on(SH_TRANSFORM, [&](translation) { s.load_shard(argv[1]); });
    expect_error([&] { s.compile("int value;"); }, "configuration locked");
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
