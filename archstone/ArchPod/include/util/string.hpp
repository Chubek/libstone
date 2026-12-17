#ifndef DOMPOD_UTIL_STRING_HPP
#define DOMPOD_UTIL_STRING_HPP

#include <string>
#include <vector>
#include <cstdint>

namespace dompod {
namespace util {

std::vector<std::string> split(const std::string &s, char delimiter);
std::string trim(const std::string &s);
std::string to_lower(const std::string &s);
bool starts_with(const std::string &s, const std::string &prefix);
bool ends_with(const std::string &s, const std::string &suffix);
std::string replace_all(const std::string &s, const std::string &from,
                        const std::string &to);
std::string sha256_hex(const std::string &data);
std::string sha256_hex(const std::vector<uint8_t> &data);

} // namespace util
} // namespace dompod

#endif
