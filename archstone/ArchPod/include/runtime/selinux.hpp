#ifndef DOMPOD_RUNTIME_SELINUX_HPP
#define DOMPOD_RUNTIME_SELINUX_HPP

#include <string>

namespace dompod {
namespace runtime {

class SelinuxManager {
public:
    int set_process_label(const std::string &label);
    int set_file_label(const std::string &path, const std::string &label);
    int relabel_volume(const std::string &path, bool shared);
    std::string generate_container_label(const std::string &container_id);

private:
    bool enabled_;
    std::string current_label_;
};

} // namespace runtime
} // namespace dompod

#endif
