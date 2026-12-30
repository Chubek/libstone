#pragma once
#include <kerncc/kerncc.hpp>
#include <map>
namespace millstone::kerncc {
struct KernelRecord {
    std::string name, header, implementation, macro;
    std::vector<std::string> dependencies;
};
class Catalog {
    std::filesystem::path root_;
    std::map<std::string,KernelRecord> records_;
public:
    static Catalog read(const std::filesystem::path& millstone_directory);
    const auto& records() const noexcept { return records_; }
    const KernelRecord& at(std::string_view) const;
    std::vector<KernelRecord> closure(std::string_view) const;
    Module compile(std::string_view, Parameters = Parameters::one_and_done(),
                   const std::vector<Filter>& = {}) const;
};
} // namespace millstone::kerncc
