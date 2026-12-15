#ifndef DOMTEX_CLI_REPL_H
#define DOMTEX_CLI_REPL_H

#include <string>
#include <memory>

namespace domtex {

class Engine;

class REPL {
public:
    REPL(Engine& engine);
    ~REPL();

    // Start the interactive REPL
    void run();

    // Set prompt
    void set_prompt(const std::string& prompt);

    // Enable/disable features
    void enable_syntax_highlighting(bool enable);
    void enable_history(bool enable);
    void enable_completion(bool enable);

    // History file
    void set_history_file(const std::string& path);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace domtex

#endif
