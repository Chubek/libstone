#include "util/string.hpp"
#include "util/file.hpp"
#include <cassert>
#include <iostream>
#include <filesystem>
#include <sys/stat.h>

int main() {
    using namespace dompod::util;
    assert(trim("  hello  ") == "hello");
    assert(starts_with("hello world", "hello"));
    assert(!ends_with("hello world", "hello"));
    assert(split("a,b,c", ',') == std::vector<std::string>({"a", "b", "c"}));
    auto hash = sha256_hex(std::string("test"));
    assert(hash.size() == 64);
    auto tmp = temp_directory();
    assert(!tmp.empty());
    assert(write_file(tmp + "/text", "hello") == 0);
    assert(read_file(tmp + "/text") == "hello");
    assert(write_binary_file(tmp + "/bytes", {0, 1, 255}) == 0);
    assert(read_binary_file(tmp + "/bytes") == std::vector<uint8_t>({0, 1, 255}));
    // Small writes must report errors detected when the stream is closed.
    assert(write_file("/dev/full", "x") < 0);
    assert(write_binary_file("/dev/full", {1}) < 0);
    auto old_mask = umask(0);
    assert(create_directories(tmp + "/private/nested", 0700) == 0);
    umask(old_mask);
    struct stat st{};
    assert(stat((tmp + "/private").c_str(), &st) == 0);
    assert((st.st_mode & 0777) == 0700);
    assert(stat((tmp + "/private/nested").c_str(), &st) == 0);
    assert((st.st_mode & 0777) == 0700);
    assert(create_directories(tmp + "/text/child") < 0);
    std::filesystem::remove_all(tmp);
    std::cout << "test_util: PASSED" << std::endl;
    return 0;
}
