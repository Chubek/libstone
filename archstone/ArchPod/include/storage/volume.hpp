#ifndef DOMPOD_STORAGE_VOLUME_HPP
#define DOMPOD_STORAGE_VOLUME_HPP

#include <string>
#include <vector>

namespace dompod {
namespace storage {

struct VolumeInfo {
    std::string name;
    std::string driver;
    std::string mountpoint;
    int64_t size;
};

class VolumeManager {
public:
    explicit VolumeManager(const std::string &root_path);
    int create(const std::string &name, const std::string &driver = "local");
    int remove(const std::string &name, bool force = false);
    std::string mountpoint(const std::string &name) const;
    std::vector<VolumeInfo> list();

private:
    std::string root_;
    std::string volume_path(const std::string &name) const;
};

} // namespace storage
} // namespace dompod

#endif
