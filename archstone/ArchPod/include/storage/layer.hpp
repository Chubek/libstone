#ifndef DOMPOD_STORAGE_LAYER_HPP
#define DOMPOD_STORAGE_LAYER_HPP

#include <string>
#include <vector>

namespace dompod {
namespace storage {

struct LayerInfo {
    std::string id;
    std::string parent_id;
    std::string digest;
    int64_t size;
    std::string media_type;
};

class LayerStore {
public:
    explicit LayerStore(const std::string &root_path);
    int extract_layer(const std::string &digest, const std::string &target_dir);
    int apply_layer(const std::string &layer_id, const std::string &mountpoint);
    int remove_layer(const std::string &layer_id);
    std::vector<LayerInfo> list_layers();

private:
    std::string root_;
    std::string layer_path(const std::string &id) const;
};

} // namespace storage
} // namespace dompod

#endif
