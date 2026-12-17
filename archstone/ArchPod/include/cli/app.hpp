#ifndef DOMPOD_CLI_APP_HPP
#define DOMPOD_CLI_APP_HPP

#include <string>
#include <vector>

namespace dompod {
namespace cli {

struct AppConfig {
    bool debug = false;
    std::string config_path;
    std::string data_root;
};

class App {
public:
    explicit App(AppConfig config);
    int run(int argc, char **argv);

private:
    AppConfig config_;
    void register_commands();
};

} // namespace cli
} // namespace dompod

#endif
