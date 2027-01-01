#pragma once
#include <string>
#include <string_view>
#include <memory>
namespace yass {
// Native SDK for Tilly's Host:Call phase handlers. A job owns all state,
// never publishes artifacts before validation, and cannot skip a phase.
class Job {
    struct Impl;
    std::unique_ptr<Impl> p_;
public:
    Job(std::string mode, std::string input, std::string output,
        std::string_view profile = {}, std::string_view plan = {});
    ~Job();
    Job(Job&&) noexcept;
    Job& operator=(Job&&) noexcept;
    // Select a trusted local script before parsing a generation profile.
    void set_ccamr_profile(std::string path);
    void parse();
    void synthesize();
    void verify();
    void emit();
    void run();
};
std::string read_text(const std::string& path, size_t max = 16*1024*1024);
std::string home();
int generated_main(std::string_view profile, std::string_view plan, int argc, char** argv);
int native_main(int argc, char** argv);
}
