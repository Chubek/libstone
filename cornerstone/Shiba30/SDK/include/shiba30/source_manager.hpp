#pragma once
#include <algorithm>
#include <shiba30/sdk.hpp>
namespace shiba30 {
struct source_range {
    string file;
    size_t begin, end;
};
struct position {
    size_t line, column;
};
class source_manager {
    struct buffer {
        string bytes;
        std::vector<size_t> lines{0};
    };
    std::map<string, buffer> buffers;

  public:
    void put(string file, string text) {
        buffer b{std::move(text)};
        for (size_t i = 0; i < b.bytes.size(); ++i)
            if (b.bytes[i] == '\n')
                b.lines.push_back(i + 1);
        buffers.insert_or_assign(std::move(file), std::move(b));
    }
    const string &source(const string &file) const { return buffers.at(file).bytes; }
    position locate(const string &file, size_t offset) const {
        auto &b = buffers.at(file);
        if (offset > b.bytes.size())
            throw error("offset past end");
        auto i = std::upper_bound(b.lines.begin(), b.lines.end(), offset);
        return {size_t(i - b.lines.begin()), offset - i[-1] + 1};
    }
    string slice(const source_range &r) const {
        auto &s = source(r.file);
        if (r.end < r.begin || r.end > s.size())
            throw error("bad source range");
        return s.substr(r.begin, r.end - r.begin);
    }
};
} // namespace shiba30
