#ifndef DOMPOD_STORAGE_OVERLAY_HPP
#define DOMPOD_STORAGE_OVERLAY_HPP

#include <string>
#include <vector>

namespace dompod {
namespace storage {

class OverlayFS {
public:
    explicit OverlayFS(const std::string &work_dir);
    int mount(const std::string &lower_dir, const std::string &upper_dir,
              const std::string &target);
    int umount(const std::string &target);
    int snapshot(const std::string &source, const std::string &dest);

private:
    std::string work_dir_;
};

} // namespace storage
} // namespace dompod

#endif
