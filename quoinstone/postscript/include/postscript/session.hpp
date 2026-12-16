#pragma once

#include <postscript/interpreter.hpp>
#include <memory>

namespace quoinstone::postscript {

class OperatorRegistry;
class OutputSink;

struct SessionOptions {
    std::size_t stack_limit = 1024;
    const OperatorRegistry* operators = nullptr; // Read during construction.
    OutputSink* output = nullptr; // Must outlive the session.
};

/// A persistent PostScript VM. Each evaluate call submits a complete input.
/// A PostScript error ends the submission; effects before the error are retained.
/// A session cannot be used concurrently or reentered from its output sink.
class Session {
public:
    explicit Session(SessionOptions options = {});
    ~Session();

    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;

    Result evaluate(std::string_view source);
    void reset();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace quoinstone::postscript
