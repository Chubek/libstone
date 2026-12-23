#pragma once
#include <filesystem>
#include <string>
#include <vector>
namespace tb {
std::filesystem::path directory();
std::string endpoint();
/* Filesystem path of the single-writer lock guarding an endpoint. */
std::filesystem::path endpoint_lock();
bool valid_name(const std::string &);
void publish(const std::filesystem::path &, const std::string &, const std::filesystem::path &);
std::filesystem::path lookup(const std::filesystem::path &, const std::string &);
/* Irreversible: drops the catalogue entry, then unlinks the ELF. */
std::filesystem::path forget(const std::filesystem::path &, const std::string &);
std::vector<std::string> list(const std::filesystem::path &);
}
