#include "config/config.hpp"
#include <cassert>
#include <iostream>

int main() {
    auto config = dompod::config::DompodConfig::load_default();
    assert(config.data_root == "/var/lib/dompod");
    assert(!config.rootless);
    std::cout << "test_config: PASSED" << std::endl;
    return 0;
}
