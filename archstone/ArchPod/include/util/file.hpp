#ifndef DOMPOD_UTIL_FILE_HPP
#define DOMPOD_UTIL_FILE_HPP

#include <string>
#include <vector>
#include <cstdint>
#include <sys/types.h>

namespace dompod {
namespace util {

bool file_exists(const std::string &path);
bool is_directory(const std::string &path);
int create_directory(const std::string &path, mode_t mode = 0755);
int create_directories(const std::string &path, mode_t mode = 0755);
int remove_file(const std::string &path);
int remove_directory(const std::string &path);
std::string read_file(const std::string &path);
int write_file(const std::string &path, const std::string &data);
std::vector<uint8_t> read_binary_file(const std::string &path);
int write_binary_file(const std::string &path, const std::vector<uint8_t> &data);
std::string temp_directory();
std::string temp_file(const std::string &prefix);

} // namespace util
} // namespace dompod

#endif
