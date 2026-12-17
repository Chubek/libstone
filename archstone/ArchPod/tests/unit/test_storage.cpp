#include "image/storage.hpp"
#include "util/file.hpp"
#include "storage/layer.hpp"
#include "storage/overlay.hpp"
#include <cassert>
#include <filesystem>
#include <iostream>

int main() {
    auto tmp = dompod::util::temp_directory();
    dompod::image::Storage storage(tmp);
    std::vector<uint8_t> data = {0x01, 0x02, 0x03};
    auto digest = storage.store_blob("sha256:test", data);
    assert(storage.has_blob("sha256:test"));
    dompod::storage::LayerStore layers(tmp + "/layers");
    for (const auto &id : {std::string("."), std::string(".."),
                           std::string("bad\0suffix", 10), std::string("bad\n")}) {
        assert(layers.extract_layer(id, tmp + "/extract") < 0);
        assert(layers.apply_layer(id, tmp + "/mount") < 0);
        assert(layers.remove_layer(id) < 0);
    }
    assert(dompod::util::write_file(tmp + "/layers/valid/file", "data") == 0);
    std::filesystem::create_symlink("file", tmp + "/layers/valid/link");
    std::filesystem::create_symlink("missing", tmp + "/layers/valid/dangling");
    assert(layers.apply_layer("valid", tmp + "/mount") == 0);
    assert(dompod::util::read_file(tmp + "/mount/file") == "data");
    assert(std::filesystem::is_symlink(tmp + "/mount/link"));
    assert(std::filesystem::read_symlink(tmp + "/mount/dangling") == "missing");
    assert(layers.remove_layer("valid") == 0);

    dompod::storage::OverlayFS overlay(tmp + "/work");
    auto source = tmp + "/source";
    assert(dompod::util::write_file(source + "/file", "keep") == 0);
    assert(overlay.snapshot(source, source) < 0);
    assert(overlay.snapshot(source, source + "/nested") < 0);
    assert(overlay.snapshot(source, tmp) < 0);
    std::filesystem::create_directory_symlink(source, tmp + "/alias");
    assert(overlay.snapshot(source, tmp + "/alias") < 0);
    assert(dompod::util::read_file(source + "/file") == "keep");
    std::filesystem::create_symlink("file", source + "/link");
    std::filesystem::create_symlink("missing", source + "/dangling");
    assert(overlay.snapshot(source, tmp + "/snapshot") == 0);
    assert(std::filesystem::is_symlink(tmp + "/snapshot/link"));
    assert(std::filesystem::read_symlink(tmp + "/snapshot/dangling") == "missing");
    std::filesystem::remove_all(tmp);
    std::cout << "test_storage: PASSED" << std::endl;
    return 0;
}
