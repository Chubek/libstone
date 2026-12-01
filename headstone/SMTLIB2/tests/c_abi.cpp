#include <smtlib2/smtlib2_c.h>
#include <cassert>
#include <cstring>
#include <string>

int main() {
    smtlib2_session* session = smtlib2_session_create();
    assert(session);
    assert(std::strcmp(smtlib2_version(), "0.1.0") == 0);
    assert(smtlib2_last_error(session) == nullptr);

    assert(smtlib2_execute(session,
                           "(declare-const p Bool)(assert p)(check-sat)") == 0);
    assert(std::string(smtlib2_responses(session)) == "sat\n");
    assert(smtlib2_last_error(session) == nullptr);

    // Replies emitted before a failing command survive; the diagnostic is
    // borrowed and does not masquerade as a solver answer.
    assert(smtlib2_execute(session, "(check-sat)(assert missing)") == 1);
    assert(std::string(smtlib2_responses(session)) == "sat\n");
    assert(smtlib2_last_error(session)
           && std::strstr(smtlib2_last_error(session), "missing") != nullptr);

    assert(smtlib2_execute(session, "(check-sat)") == 0);
    assert(smtlib2_last_error(session) == nullptr);
    assert(std::string(smtlib2_responses(session)) == "sat\n");
    assert(smtlib2_exited(session) == 0);

    assert(smtlib2_execute(session, "(exit)") == 0);
    assert(smtlib2_exited(session) == 1);
    assert(smtlib2_execute(session, "(check-sat)") == 1);
    smtlib2_session_destroy(session);

    // Null arguments are rejected rather than dereferenced.
    assert(smtlib2_execute(nullptr, "(check-sat)") == 1);
    assert(std::string(smtlib2_responses(nullptr)).empty());
    assert(smtlib2_last_error(nullptr) == nullptr);
    assert(smtlib2_exited(nullptr) == 0);
    return 0;
}
