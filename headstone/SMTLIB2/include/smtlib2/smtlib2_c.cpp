// Optional C ABI implementation. Compile this single translation unit once in
// the consuming build. C++ consumers that only use Session never need it.
#include "smtlib2_c.h"
#include "session.hpp"
#include <exception>
#include <string>

struct smtlib2_session {
    // Session has an explicit constructor; give the aggregate an explicit
    // default constructor so both GCC and Clang accept value-initialization.
    smtlib2_session() : value() {}
    smtlib2::Session value;
    std::string responses;
    std::string error;
};

extern "C" {

smtlib2_session *smtlib2_session_create(void) {
    try {
        return new smtlib2_session{};
    } catch (...) {
        return nullptr;
    }
}

void smtlib2_session_destroy(smtlib2_session *session) { delete session; }

int smtlib2_exited(const smtlib2_session *session) {
    return session && session->value.exited() ? 1 : 0;
}

const char *smtlib2_version(void) { return "0.1.0"; }

smtlib2_status smtlib2_execute(smtlib2_session *session, const char *script) {
    if (!session || !script) return 1;
    session->responses.clear();
    session->error.clear();
    try {
        // Execute one framed command at a time so replies emitted before a
        // failing command survive, matching the stream driver's behaviour.
        const auto commands = smtlib2::parse(script);
        for (const auto& command : commands) {
            if (session->value.exited())
                throw smtlib2::Error(command.span, "command after exit");
            for (const auto& response : session->value.execute(smtlib2::print(command)))
                session->responses += response.text + '\n';
        }
        return 0;
    } catch (const smtlib2::Error& error) {
        session->error = error.what();
        return 1;
    } catch (const std::exception& error) {
        session->error = error.what();
        return 1;
    } catch (...) {
        session->error = "unknown C ABI failure";
        return 1;
    }
}

const char *smtlib2_responses(const smtlib2_session *session) {
    return session ? session->responses.c_str() : "";
}

const char *smtlib2_last_error(const smtlib2_session *session) {
    return session && !session->error.empty() ? session->error.c_str() : nullptr;
}

} // extern "C"
