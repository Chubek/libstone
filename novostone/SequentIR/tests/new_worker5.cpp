#include "sequentir/embed.h"
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <optional>
#include <random>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#define CHECK(condition) do { \
    if (!(condition)) { \
        std::cerr << __FILE__ << ':' << __LINE__ << ": " #condition "\n"; \
        std::abort(); \
    } \
} while (false)

static int collect(void *user, const char *data, size_t size) {
    static_cast<std::string *>(user)->append(data, size);
    return 0;
}
static int reject(void *, const char *, size_t) { return 7; }

struct NativeCase {
    const char *name;
    std::string input;
    std::optional<std::string> expected;
};

struct Output {
    size_t calls = 0;
    std::string bytes;
};

static int capture(void *user, const char *data, size_t size) {
    auto &output = *static_cast<Output *>(user);
    ++output.calls;
    output.bytes.append(data, size);
    return 0;
}

static void check_cases(seq_context *ctx, const std::vector<NativeCase> &cases) {
    for (const auto &test : cases) {
        Output output;
        int status = seq_invoke(ctx, test.name, test.input.c_str(), capture, &output);
        bool matches = test.expected ? !status && output.calls == 1 && output.bytes == *test.expected
                                     : status && !output.calls;
        if (!matches)
            std::cerr << "Unexpected result for " << test.name << "\nInput: " << test.input
                      << "\nOutput: " << output.bytes << "\nError: " << seq_error(ctx) << '\n';
        CHECK(matches);
        if (test.expected) CHECK(seq_invoke(ctx, test.name, test.input.c_str(), reject, nullptr));
    }
}

static void check_discovery(seq_context *ctx) {
    std::string output;
    CHECK(!seq_invoke(ctx, "std.library.list", "", collect, &output));
    std::istringstream listing(output);
    std::set<std::string> exports, namespaces;
    for (std::string name; std::getline(listing, name);) {
        CHECK(exports.insert(name).second);
        if (name.compare(0, 4, "std.") != 0) continue;
        const auto dot = name.find('.', 4);
        CHECK(dot != std::string::npos && dot > 4 && dot + 1 < name.size());
        namespaces.insert(name.substr(0, dot));
    }
    CHECK(namespaces.size() >= 32);
    for (const auto *name : {"std.string", "std.bytes", "std.collections", "std.logic",
                            "std.tensor", "std.control", "std.diagnostics", "std.graph",
                            "std.effects", "std.io", "std.fs"})
        CHECK(namespaces.count(name) == 1);
}

static void check_data_libraries(seq_context *ctx) {
    check_cases(ctx, {
        {"std.string.replace", "aa\nX\naaaa\naaa", "XX\nXa"},
        {"std.string.replace", "x\nxx\nx", "xx"},
        {"std.string.replace", "abc\n\n1abc2abc3", "123"},
        {"std.string.replace", "a\n\na", ""},
        {"std.string.replace", "x\ny\n", ""},
        {"std.string.replace", "x\ny\nunchanged", "unchanged"},
        {"std.string.replace", "\ny\ntext", std::nullopt},
        {"std.string.replace", "a\nb", std::nullopt},
        {"std.string.replace", "a\n" + std::string(4096, 'z') + "\n" + std::string(4097, 'a'),
         std::nullopt},
        {"std.bytes.hex_encode", "A\n\xff", "410aff"},
        {"std.bytes.hex_encode", "", ""},
        {"std.bytes.hex_decode", "00410aFf", std::string("\0A\n\xff", 4)},
        {"std.bytes.hex_decode", "", ""},
        {"std.bytes.hex_decode", "abc", std::nullopt},
        {"std.bytes.hex_decode", "abzc", std::nullopt},
        {"std.bytes.hex_decode", "ab  ", std::nullopt},
        {"std.collections.sort_unique", "7 02 7\n18446744073709551615\t2 0", "0 2 7 18446744073709551615"},
        {"std.collections.sort_unique", " \t\r\n\v\f", ""},
        {"std.collections.sort_unique", "5 5 5", "5"},
        {"std.collections.sort_unique", "2 18446744073709551616", std::nullopt},
        {"std.collections.sort_unique", "5 -1", std::nullopt},
        {"std.collections.sort_unique", "1, 2", std::nullopt},
        {"std.logic.postfix", "true false xor true and not", "false"},
        {"std.logic.postfix", "false true xor false or", "true"},
        {"std.logic.postfix", "false", "false"},
        {"std.logic.postfix", "", std::nullopt},
        {"std.logic.postfix", "true and", std::nullopt},
        {"std.logic.postfix", "true false", std::nullopt},
        {"std.logic.postfix", "true false nand", std::nullopt},
        {"std.tensor.transpose", "2 3\n1 2 3\n4 5 6", "3 2 1 4 2 5 3 6"},
        {"std.tensor.transpose", "3 2 1 4 2 5 3 6", "2 3 1 2 3 4 5 6"},
        {"std.tensor.transpose", "1 1 18446744073709551615", "1 1 18446744073709551615"},
        {"std.tensor.transpose", "1 0", std::nullopt},
        {"std.tensor.transpose", "2 2 1 2 3", std::nullopt},
        {"std.tensor.transpose", "1 1 7 8", std::nullopt},
        {"std.tensor.transpose", "1 1 18446744073709551616", std::nullopt},
        {"std.tensor.transpose", "18446744073709551615 2", std::nullopt},
        {"std.diagnostics.excerpt", "2 1\nalpha\n\nlast", "  1 | alpha\n> 2 | \n  3 | last\n"},
        {"std.diagnostics.excerpt", "1 10\nx\r\ny\n", "> 1 | x\r\n  2 | y\n"},
        {"std.diagnostics.excerpt", "2 0\nx\ny", "> 2 | y\n"},
        {"std.diagnostics.excerpt", "2 0\nx\n", std::nullopt},
        {"std.diagnostics.excerpt", "3 1\nx\ny", std::nullopt},
        {"std.diagnostics.excerpt", "0 1\nx", std::nullopt},
        {"std.diagnostics.excerpt", "1 18446744073709551615\nx", std::nullopt},
        {"std.diagnostics.excerpt", "1\n0\nx", std::nullopt},
        {"std.graph.distance", "5 0 4 0 1 1 2 2 0 2 3 3 4 1 4 1 4", "2"},
        {"std.graph.distance", "5 4 0 0 4", "-1"},
        {"std.graph.distance", "1 0 0", "0"},
        {"std.graph.distance", "1 0 0 0 1", std::nullopt},
        {"std.graph.distance", "2 0 1 0 1 1", std::nullopt},
        {"std.graph.distance", "2 2 1", std::nullopt},
        {"std.graph.distance", "1000001 0 1", std::nullopt},
    });
}

static int foreign_increment(void *user, const uint32_t *args, size_t count, uint32_t *result) {
    if (count != 1) return 1;
    ++*static_cast<int *>(user);
    *result = args[0] + 1;
    return 0;
}

static void check_ir_libraries(seq_context *ctx) {
    const std::string source =
        "sequent 1\n"
        "extern increment u32 increment fixture increment u32\n"
        "func native u32\njoin entry n:u32\n"
        "cut call.increment n -> answer:u32\nreturn answer\nend\n"
        "func constant u32\njoin entry\nreturn 99\nend\n";
    const std::string pure = "sequent 1\nfunc main u32\njoin entry\nreturn 0\nend\n";
    const std::string resources =
        "sequent 1\nfunc main u32\njoin entry\n"
        "cut acquire 0 -> owned:lin:u32\ncut release owned -> value:u32\n"
        "return value\nend\n";
    int calls = 0;
    CHECK(!seq_bind_foreign(ctx, "increment", foreign_increment, &calls));
    check_cases(ctx, {
        {"std.effects.within", "0\n" + pure, "true"},
        {"std.effects.within", "0\n" + source, "false"},
        {"std.effects.within", "1\n" + source, "true"},
        {"std.effects.within", "1\n" + resources, "false"},
        {"std.effects.within", "2\n" + resources, "true"},
        {"std.effects.within", "18446744073709551615\n" + source, "true"},
        {"std.effects.within", "18446744073709551616\n" + source, std::nullopt},
        {"std.effects.within", "7\nsequent 9\n", std::nullopt},
        {"std.control.run_if", "false\nnative 52\nconstant\n" + source, "99"},
        {"std.control.run_if", "false\nunselected 3\nconstant\n" + source, "99"},
        {"std.control.run_if", "false\nnative 4294967296\nconstant\n" + source, std::nullopt},
        {"std.control.run_if", "maybe\nnative 52\nconstant\n" + source, std::nullopt},
        {"std.control.run_if", "true\n\nconstant\n" + source, std::nullopt},
        {"std.control.run_if", "true\nnative 52\nconstant\nbogus", std::nullopt},
    });
    CHECK(calls == 0);
    check_cases(ctx, {{"std.control.run_if", "true\nnative 52\nconstant\n" + source, "53"}});
    CHECK(calls == 2);  // One invocation with each result sink.
}

static void check_io(seq_context *ctx) {
    Output host;
    check_cases(ctx, {{"std.io.write_line", "no configured sink", std::nullopt}});
    seq_set_sink(ctx, reject, nullptr);
    check_cases(ctx, {{"std.io.write_line", "host rejected", std::nullopt}});
    seq_set_sink(ctx, capture, &host);
    check_cases(ctx, {{"std.io.write_line", "line", "5"}, {"std.io.write_line", "", "1"}});
    CHECK(host.calls == 4 && host.bytes == "line\nline\n\n\n");
    seq_set_sink(ctx, nullptr, nullptr);
}

static void check_files(seq_context *ctx) {
    namespace fs = std::filesystem;
    const auto temp = fs::temp_directory_path();
    std::random_device random;
    fs::path directory;
    for (int attempt = 0; attempt < 10; ++attempt) {
        directory = temp / ("seqir-stdlib-" + std::to_string(random()));
        if (fs::create_directory(directory)) break;
        directory.clear();
    }
    CHECK(!directory.empty());
    const auto binary = directory / fs::path(u"fixture-\u00f6.bin");
    const auto empty = directory / "empty";
    const std::string bytes = std::string(4095, 'x') + std::string("\0\n\xff", 3);
    {
        std::ofstream file(binary, std::ios::binary);
        file << bytes;
        file.close();
        CHECK(file);
        std::ofstream empty_file(empty, std::ios::binary);
        empty_file.close();
        CHECK(empty_file);
    }
    auto path_bytes = [](const fs::path &path) {
        const auto utf8 = path.u8string();
        return std::string(reinterpret_cast<const char *>(utf8.data()), utf8.size());
    };
    const std::string filename = path_bytes(binary);
    check_cases(ctx, {
        {"std.fs.read", "4098\n" + filename, bytes},
        {"std.fs.read", "5000\n" + filename, bytes},
        {"std.fs.read", "4097\n" + filename, std::nullopt},
        {"std.fs.read", "0\n" + filename, std::nullopt},
        {"std.fs.read", "0\n" + path_bytes(empty), ""},
        {"std.fs.read", "16777217\n" + filename, std::nullopt},
        {"std.fs.read", "7\n" + path_bytes(directory / "missing"), std::nullopt},
        {"std.fs.read", "7\n" + path_bytes(directory), std::nullopt},
        {"std.fs.read", "7\n", std::nullopt},
    });
    CHECK(fs::remove(binary) && fs::remove(empty) && fs::remove(directory));
}

int main() {
    std::unique_ptr<seq_context, decltype(&seq_destroy)> c(seq_create(), seq_destroy);
    CHECK(c);
    std::string output;
    auto invoke = [&](const char *name, const std::string &input) {
        output.clear();
        return seq_invoke(c.get(), name, input.c_str(), collect, &output);
    };
    CHECK(!invoke("std.text.utf8_length", "") && output == "0");
    const std::string scalars = "a\xc2\x80\xe0\xa0\x80\xed\x9f\xbf"
                                "\xee\x80\x80\xf0\x90\x80\x80\xf4\x8f\xbf\xbf";
    CHECK(!invoke("std.text.utf8_length", scalars) && output == "7");
    CHECK(!invoke("std.text.length", scalars) && output == "20");
    const std::vector<std::string> invalid = {
        "\x80", "\xc0\x80", "\xc1\xbf", "\xc2", "\xc2\x20",
        "\xe0\x80\x80", "\xed\xa0\x80", "\xe1\x80", "\xe1",
        "\xf0\x80\x80\x80", "\xf4\x90\x80\x80", "\xf5\x80\x80\x80",
        "\xf0\x90\x80", "\xf0\x90", "\xf0", "\xff"
    };
    for (const auto &s : invalid) {
        CHECK(invoke("std.text.utf8_length", s));
        CHECK(output.empty());
    }
    CHECK(!invoke("std.text.trim", " \t\r\n\v\fhello \tworld\r\n") &&
           output == "hello \tworld");
    CHECK(!invoke("std.text.trim", " \t\r\n\v\f") && output.empty());
    CHECK(!invoke("std.text.trim", "\xc2\xa0 x \xc2\xa0") &&
           output == "\xc2\xa0 x \xc2\xa0");
    CHECK(seq_invoke(c.get(), "std.text.utf8_length", "x", reject, nullptr));
    CHECK(seq_invoke(c.get(), "std.text.trim", " x ", reject, nullptr));
    check_discovery(c.get());
    check_data_libraries(c.get());
    check_ir_libraries(c.get());
    check_io(c.get());
    check_files(c.get());
}
