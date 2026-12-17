#ifndef DOMPOD_RUNTIME_PROCESS_HPP
#define DOMPOD_RUNTIME_PROCESS_HPP

#include <string>
#include <vector>

namespace dompod {
namespace runtime {

struct ProcessSpec {
    std::vector<std::string> args;
    std::vector<std::string> env;
    std::string cwd;
    bool terminal = false;
    std::string console_socket;
    int uid = 0;
    int gid = 0;
};

class ProcessRunner {
public:
    explicit ProcessRunner(const ProcessSpec &spec);
    int run();
    int wait();
    int signal(int sig);

private:
    ProcessSpec spec_;
    int child_pid_;
    bool waited_ = false;
    int setup_stdio();
    int setup_console();
};

} // namespace runtime
} // namespace dompod

#endif
