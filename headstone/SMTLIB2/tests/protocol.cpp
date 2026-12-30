#include <smtlib2/protocol.hpp>
#include <cstdint>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace {
using namespace smtlib2;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

struct CountingOutput : std::stringbuf {
    unsigned flushes = 0;
    int sync() override { ++flushes; return 0; }
};

bool is_wire_error(const SExpr& response) {
    return response.is_list && response.children.size() == 2
        && response.children[0].atom == "error"
        && response.children[1].kind == TokenKind::string_literal;
}

void default_errors_keep_stream_spans() {
    Session session;
    const std::string prefix = "; ignored )\r\n(check-sat)\r\n  ";
    const std::string malformed = "(assert #xG)";
    std::istringstream input(prefix + malformed + "(exit)");
    std::ostringstream output;
    try {
        run_protocol(session, input, output);
    } catch (const Error& error) {
        require(error.category() == ErrorCategory::lexical, "default lost error category");
        const auto span = error.span();
        const auto offset = prefix.size() + malformed.find('#');
        require(span.begin.offset == offset && span.end.offset == offset + 3
                    && span.begin.line == 3 && span.end.line == 3
                    && span.begin.column == 11 && span.end.column == 14,
                "default did not translate both endpoints to stream positions");
        require(output.str() == "sat\n" && input.peek() == '(' && !session.exited(),
                "default rendered an error or consumed a later command");
        return;
    }
    throw std::runtime_error("default failed to throw on a malformed token");
}

void report_and_continue() {
    Session session;
    std::istringstream input("(get-info :error-behavior)"
                             "(declare-const |a \" ) (exit) ;| Bool)"
                             "(declare-const |a \" ) (exit) ;| Bool)"
                             "(assert false extra)"
                             "(assert #xG)"
                             "(assert |broken\nsymbol|)"
                             "(echo \"text with ) and \"\"quotes\"\"\")"
                             "(assert |a \" ) (exit) ;|)"
                             "(check-sat)(exit)unread");
    CountingOutput buffer;
    std::ostream output(&buffer);
    run_protocol(session, input, output, {}, ProtocolErrorPolicy::report_and_continue);
    require(session.exited() && input.peek() == 'u', "protocol read past exit");
    const auto replies = parse(buffer.str());
    require(replies.size() == 7 && buffer.flushes == 7, "wrong response or flush count");
    require(print(replies[0]) == "(:error-behavior continued-execution)", "wrong wire policy query");
    require(is_wire_error(replies[1]) && is_wire_error(replies[2]) && is_wire_error(replies[3])
                && is_wire_error(replies[4]),
            "missing errors for framed semantic, syntax, and lexical failures");
    require(replies[1].children[1].atom.find("|a \"\" ) (exit) ;|") != std::string::npos,
            "diagnostic did not double an embedded quote");
    require(replies[4].children[1].atom.find('\n') == std::string::npos,
            "diagnostic caused an extra wire line");
    require(replies[5].atom == "\"text with ) and \"\"quotes\"\"\"" && replies[6].atom == "sat",
            "failed commands changed state or corrupted the next response");
}

void behavior_query_follows_driver_policy() {
    for (const auto policy : {ProtocolErrorPolicy::throw_error, ProtocolErrorPolicy::report_and_stop,
                              ProtocolErrorPolicy::report_and_continue}) {
        Session session;
        std::istringstream input("(get-info :error-behavior)(get-info :error-behavior extra)");
        std::ostringstream output;
        if (policy == ProtocolErrorPolicy::throw_error) {
            try {
                run_protocol(session, input, output, {}, policy);
                throw std::runtime_error("malformed behavior query succeeded");
            } catch (const Error& error) {
                require(error.category() == ErrorCategory::syntax, "query validation was bypassed");
            }
        } else run_protocol(session, input, output, {}, policy);
        const auto replies = parse(output.str());
        require(print(replies[0]) == (policy == ProtocolErrorPolicy::report_and_continue
                    ? "(:error-behavior continued-execution)" : "(:error-behavior immediate-exit)"),
                "behavior query misreported the driver policy");
        require(policy == ProtocolErrorPolicy::throw_error
                    ? replies.size() == 1 : replies.size() == 2 && is_wire_error(replies[1]),
                "malformed behavior query was not rejected");
    }
}

void behavior_after_failures_and_driver_reuse() {
    constexpr auto recover = ProtocolErrorPolicy::report_and_continue;
    for (const auto policy : {ProtocolErrorPolicy::throw_error, ProtocolErrorPolicy::report_and_stop,
                              recover}) {
        Session session;
        std::istringstream input("(pop 1)(get-info :error-behavior)");
        std::ostringstream output;
        try {
            run_protocol(session, input, output, {}, policy);
            require(policy != ProtocolErrorPolicy::throw_error, "throw policy did not throw");
        } catch (const Error& error) {
            require(policy == ProtocolErrorPolicy::throw_error && error.category() == ErrorCategory::semantic,
                    "wrong exception after failed command");
        }
        if (policy != recover) {
            require(input.peek() == '(', "stop policy consumed the next command");
            run_protocol(session, input, output, {}, policy);
        }
        const auto replies = parse(output.str());
        require(replies.size() == (policy == ProtocolErrorPolicy::throw_error ? 1u : 2u),
                "wrong failure/query reply count");
        require(print(replies.back()) == (policy == recover
                    ? "(:error-behavior continued-execution)" : "(:error-behavior immediate-exit)"),
                "driver misreported behavior after failure");
        require(session.execute("(get-info :error-behavior)").back().text
                    == "(:error-behavior continued-execution)",
                "driver changed standalone behavior");
    }
    Session session;
    std::istringstream resource_failure("(push 1025)(get-info :error-behavior)");
    std::ostringstream output;
    run_protocol(session, resource_failure, output, {}, recover);
    require(resource_failure.eof(), "framed command resource error did not allow continuation");
    const auto replies = parse(output.str());
    require(replies.size() == 2 && is_wire_error(replies[0])
                && print(replies[1]) == "(:error-behavior continued-execution)",
            "driver misreported behavior after framed command resource error");
}

void continuation_preserves_last_result() {
    Session session;
    std::istringstream input("(set-option :produce-models true)"
                             "(set-option :produce-unsat-assumptions true)"
                             "(declare-const x Bool)(assert x)(check-sat)"
                             "(get-proof)(get-value (x))(check-sat-assuming ((not x)))"
                             "(get-unsat-core)(get-unsat-assumptions)(check-sat)"
                             "(get-unsat-assumptions)(get-model)(exit)unread");
    std::ostringstream output;
    run_protocol(session, input, output, {}, ProtocolErrorPolicy::report_and_continue);
    const auto replies = parse(output.str());
    require(session.exited() && input.peek() == 'u' && replies.size() == 9,
            "continuation did not stop at exit or emitted wrong reply count");
    require(replies[0].atom == "sat" && is_wire_error(replies[1])
                && print(replies[2]) == "((x true))" && replies[3].atom == "unsat"
                && is_wire_error(replies[4]) && print(replies[5]) == "((not x))"
                && replies[6].atom == "sat" && is_wire_error(replies[7])
                && print(replies[8]).find("(define-fun x () Bool true)") != std::string::npos,
            "unsupported or stale query changed state during continuation");
}

void terminal_wire_errors() {
    struct Test {
        const char* source;
        Limits limits;
        ProtocolErrorPolicy policy;
        const char* diagnostic;
        int next;
    };
    constexpr auto stop = ProtocolErrorPolicy::report_and_stop;
    const Test tests[] = {
        {"(assert false extra)(exit)", {}, ProtocolErrorPolicy::report_and_stop, "", '('},
        {"!(exit)", {}, stop, "expected command list", '('},
        {"(assert |bad\\name|)(exit)", {}, stop, "backslash in quoted symbol", 'n'},
        {"(echo \"unterminated (exit)", {}, stop, "unterminated string", std::char_traits<char>::eof()},
        {"(check-sat   )(exit)", Limits{11, 20, 4}, stop, "input size limit", ' '},
        {"(assert (not true))(exit)", Limits{32, 20, 1}, stop, "nesting limit", 'n'},
        {"(assert true)(exit)", Limits{32, 3, 4}, stop, "token limit", '('},
        {"(echo \"do not read me\")(exit)", Limits{64, 2, 4}, stop, "token limit", 'd'},
        {"(check-sat)(exit)", Limits{64, 0, 4}, stop, "token limit", 'c'},
        {"(push 1025)(exit)", {}, ProtocolErrorPolicy::report_and_stop, "scope limit", '('},
    };
    for (const auto& test : tests) {
        Session session;
        std::istringstream input(test.source);
        CountingOutput buffer;
        std::ostream output(&buffer);
        run_protocol(session, input, output, test.limits, test.policy);
        require(!session.exited() && input.peek() == test.next, "terminal error consumed more input");
        const auto replies = parse(buffer.str());
        require(replies.size() == 1 && buffer.flushes == 1 && is_wire_error(replies[0]),
                "terminal error did not emit and flush exactly one wire error");
        require(replies[0].children[1].atom.find(test.diagnostic) != std::string::npos,
                "unexpected terminal diagnostic");
    }
}

void strict_output_profiles() {
    // No files are created: an impossible path distinguishes an attempted
    // open (SMT error) from a disabled routing capability (unsupported).
    for (const auto files : {FileOutputPolicy::profile_default, FileOutputPolicy::streams_only}) {
        Session session(SyntaxMode::smtlib26, files);
        std::istringstream input("(set-option :diagnostic-output-channel \"/dev/null/impossible\")"
                                 "(reset)(set-option :regular-output-channel \"/dev/null/impossible\")"
                                 "(get-option :regular-output-channel)");
        std::ostringstream output;
        run_protocol(session, input, output, {}, ProtocolErrorPolicy::report_and_continue);
        const auto replies = parse(output.str());
        require(replies.size() == 3 && replies[2].atom == "\"stdout\"", "failed routing changed channel");
        for (unsigned i = 0; i < 2; ++i)
            require(files == FileOutputPolicy::streams_only ? replies[i].atom == "unsupported" : is_wire_error(replies[i]),
                    "routing permission did not survive reset");
    }
}

void recover_rejected_frames() {
    const std::string nested(100000, '('), closing(100000, ')');
    const std::pair<std::string, Limits> cases[] = {
        {"unexpected_token", {}}, {")", {}}, {"|)(exit)|", {}}, {"\"a\"\")(exit)\"", {}},
        {"(assert |bad\\name)(exit)|)", {}},
        {std::string("(echo \"bad") + '\0' + "\"\")(exit)\")", {}},
        {"(assert (and true ; ) (exit)\r\n false))", {64, 5, 4}},
        {"(echo \"" + std::string(200000, ')') + "(exit)\")", {32, 20, 4}},
        {nested + "(exit)" + closing, {}},
    };
    for (const auto& test : cases) {
        Session session(SyntaxMode::smtlib26);
        session.execute("(set-option :produce-models true)(set-logic QF_UF)(declare-const p Bool)(assert p)(check-sat)");
        std::istringstream input(test.first + "(get-value (p))(exit)unread");
        std::ostringstream output;
        constexpr auto recover = ProtocolErrorPolicy::report_and_continue;
        require(detail::drive_protocol(session, input, output, test.second, recover, true), "recovery lost boundary");
        require(input.peek() == '(' && !session.exited(), "discard dispatched or consumed next command");
        run_protocol(session, input, output, {}, recover);
        const auto replies = parse(output.str());
        require(replies.size() == 2 && is_wire_error(replies[0]) && print(replies[1]) == "((p true))"
                && session.exited() && input.peek() == 'u', "framing error changed model or response count");
    }
}

void effective_depth_stops_unfinished_frame() {
    Session session;
    const std::string nested(Limits{}.max_depth + 1, '(');
    std::istringstream input("(check-sat)\r\n" + nested + "unread");
    std::ostringstream output;
    Limits limits;
    limits.max_depth = Limits{}.max_depth + 20;
    try {
        run_protocol(session, input, output, limits);
    } catch (const Error& error) {
        require(error.category() == ErrorCategory::resource_limit
                    && error.span().begin.line == 2
                    && error.span().begin.column == nested.size()
                    && error.span().end.column == nested.size() + 1,
                "framer did not apply the session nesting bound");
        require(input.peek() == 'u' && output.str() == "sat\n",
                "framer consumed bytes past excess nesting");
        return;
    }
    throw std::runtime_error("expected framing depth error");
}

void token_boundaries_and_exception_masked_eof() {
    Session session;
    std::istringstream input("(echo ; in-frame comment )\r\n\"a\"\"b\")"
                             "(declare-const |x () ; \" y| Bool)"
                             "(check-sat); trailing comment");
    input.exceptions(std::ios::eofbit | std::ios::failbit);
    std::ostringstream output;
    run_protocol(session, input, output, Limits{64, 5, 1});
    require(input.eof() && !input.bad() && output.str() == "\"a\"\"b\"\nsat\n",
            "legal token boundaries or ordinary EOF were misclassified");

    std::istringstream incomplete("(echo \"unterminated");
    incomplete.exceptions(std::ios::eofbit | std::ios::failbit);
    std::ostringstream errors;
    run_protocol(session, incomplete, errors, {}, ProtocolErrorPolicy::report_and_continue);
    const auto replies = parse(errors.str());
    require(replies.size() == 1 && is_wire_error(replies[0]),
            "masked EOF bypassed the unfinished command diagnostic");
}

void per_command_limits_and_solver_unknown() {
    Session session(0);
    std::istringstream input("; discarded comment much longer than byte limit )\r\n"
                             "(declare-const x Bool)(check-sat)(exit)(check-sat)");
    std::ostringstream output;
    run_protocol(session, input, output, Limits{22, 5, 1}, ProtocolErrorPolicy::report_and_continue);
    require(session.exited() && input.peek() == '(' && output.str() == "unknown\n",
            "wire mode confused an exhausted solver with an input error");
    std::istringstream later("(check-sat)");
    run_protocol(session, later, output, {}, ProtocolErrorPolicy::report_and_continue);
    require(later.peek() == '(' && output.str() == "unknown\n", "exited session read more input");
}

void wire_unknown_diagnostics() {
    constexpr auto recover = ProtocolErrorPolicy::report_and_continue;
    Session bv(1);
    std::istringstream input("(set-logic QF_BV)(declare-const x (_ BitVec 2))"
                             "(push 1)(assert (= x #b10))(check-sat)(get-info :reason-unknown)");
    std::ostringstream output;
    run_protocol(bv, input, output, {}, recover);
    require(output.str() == "unknown\n(:reason-unknown \"BV search bit limit\")\n",
            "BV unknown reason changed on the wire");
    require(bv.last_unknown_diagnostic() &&
            bv.last_unknown_diagnostic()->category == UnknownCategory::resource_limit &&
            bv.last_unknown_diagnostic()->wire_reason == "\"BV search bit limit\"",
            "BV wire and typed diagnostics disagree");
    std::istringstream later("(pop 1)(get-info :reason-unknown)(check-sat)");
    std::ostringstream after;
    run_protocol(bv, later, after, {}, recover);
    const auto replies = parse(after.str());
    require(replies.size() == 2 && is_wire_error(replies[0]) && replies[1].atom == "sat" &&
            !bv.last_unknown_diagnostic(), "pop did not invalidate the current unknown reason");

    Session lia(SyntaxMode::smtlib26);
    std::istringstream unsupported("(set-logic QF_LIA)(declare-const x Int)"
                                   "(assert (not (and (= x 1) (= x 2))))"
                                   "(check-sat)(get-info :reason-unknown)");
    std::ostringstream incomplete;
    run_protocol(lia, unsupported, incomplete, {}, recover);
    require(incomplete.str() == "unknown\n(:reason-unknown incomplete)\n" &&
            lia.last_unknown_diagnostic() &&
            lia.last_unknown_diagnostic()->category == UnknownCategory::unsupported &&
            lia.last_unknown_diagnostic()->wire_reason == "incomplete",
            "unsupported check confused with a wire error or budget exhaustion");
}

void one_command_exit_is_a_clean_boundary() {
    Session session;
    std::istringstream input("(exit extra)(exit)not-a-command");
    std::ostringstream output;
    constexpr auto recover = ProtocolErrorPolicy::report_and_continue;
    require(detail::drive_protocol(session, input, output, {}, recover, true) && !session.exited(),
            "malformed exit did not stop at a recoverable command boundary");
    require(detail::drive_protocol(session, input, output, {}, recover, true) && session.exited(),
            "successful exit was misclassified as a terminal error");
    require(!detail::drive_protocol(session, input, output, {}, recover, true) && input.peek() == 'n',
            "one-command driver read past exit");
    const auto replies = parse(output.str());
    require(replies.size() == 1 && is_wire_error(replies[0]), "wrong one-command replies");
}

void transport_errors_are_not_wire_errors() {
    constexpr auto recover = ProtocolErrorPolicy::report_and_continue;
    Session session;
    std::istringstream input("(assert false)(exit)");
    std::ostringstream output;
    output.setstate(std::ios::badbit);
    try {
        run_protocol(session, input, output, {}, recover);
        throw std::runtime_error("expected output failure");
    } catch (const std::ios_base::failure&) {
        require(input.tellg() == std::streampos(0) && !session.exited(),
                "driver consumed input with an already failed output stream");
        require(session.execute("(check-sat)").back().text == "sat",
                "driver dispatched with an already failed output stream");
    }
    struct FailingFlush : std::stringbuf { int sync() override { return -1; } } buffer;
    std::ostream broken_output(&buffer);
    std::istringstream late_failure("(set-option :print-success true)(assert false)");
    try {
        run_protocol(session, late_failure, broken_output, {}, recover);
        throw std::runtime_error("expected flush failure");
    } catch (const std::ios_base::failure&) {
        require(late_failure.peek() == '(' && buffer.str() == "success\n",
                "driver continued or emitted a wire error after stream flush failure");
        require(std::get<OptionResponse>(session.execute("(get-option :print-success)").back().payload).value,
                "late transport failure rolled back an already executed command");
    }
    std::istringstream bad_input;
    std::ostringstream good_output;
    bad_input.setstate(std::ios::badbit);
    try {
        run_protocol(session, bad_input, good_output, {}, recover);
        throw std::runtime_error("expected input failure");
    } catch (const std::ios_base::failure&) {
        require(good_output.str().empty(), "driver rendered an I/O failure as a command error");
    }
    FailingFlush tied_buffer;
    std::ostream tied_output(&tied_buffer);
    std::istringstream tied_input("(assert false)");
    tied_input.tie(&tied_output);
    Session tied_session;
    try {
        run_protocol(tied_session, tied_input, tied_output, {}, recover);
        throw std::runtime_error("expected tied stream flush failure");
    } catch (const std::ios_base::failure&) {
        require(tied_session.execute("(check-sat)").back().text == "sat",
                "driver dispatched after tied output failed");
    }
}
}

// Deterministic random scripts: the streaming framer must dispatch exactly the
// commands a direct parse-and-execute would, with the same responses.
void framing_matches_direct_execution() {
    const char* separators[] = {" ", "\n", "\r\n", "\r", "\t", " ; ) ignored\n ", "\n; )\n"};
    const char* commands[] = {
        "(assert p)", "(assert (not q))", "(assert (or p |a b|))",
        "(assert ; comment inside )\n (and p (not |a b|)))",
        "(check-sat)", "(check-sat-assuming (p))", "(check-sat-assuming ())",
        "(push 1)", "(pop 1)", "(push 0)", "(pop 0)",
        "(get-model)", "(get-value (p q (and p q)))",
        "(echo \"text with ) ; and \"\"quotes\"\"\")",
        "(echo \"|not a symbol|\")",
        "(set-info :status sat)", "(set-info :note (nested (deep )))",
        "(reset-assertions)"
    };
    std::uint32_t bits = 0x2545f491U;
    const auto draw = [&](std::uint32_t n) {
        bits ^= bits << 13;
        bits ^= bits >> 17;
        bits ^= bits << 5;
        return bits % n;
    };
    for (unsigned test = 0; test < 200; ++test) {
        std::string script = "(set-option :produce-models true)(set-logic QF_UF)";
        script += "(declare-const p Bool)(declare-const q Bool)(declare-const |a b| Bool)";
        script += "(assert p)";
        for (unsigned step = 0, count = 1 + draw(5); step < count; ++step) {
            script += separators[draw(7)];
            script += commands[draw(sizeof(commands) / sizeof(*commands))];
        }
        // The reference executes the same commands one at a time so that the
        // responses before a rejected command remain comparable.
        Session direct, framed;
        std::string wanted, direct_error;
        for (const auto& expression : parse(script)) {
            if (!direct_error.empty()) break;
            try {
                for (const auto& response : direct.execute(print(expression)))
                    wanted += response.text + '\n';
            } catch (const Error& error) {
                direct_error = error.what();
            }
        }
        std::istringstream input(script);
        std::ostringstream output;
        std::string streaming_error;
        try {
            run_protocol(framed, input, output);
        } catch (const Error& error) {
            streaming_error = error.what();
        }
        require(output.str() == wanted, "streamed dispatch differed from direct execution");
        require(streaming_error == direct_error, "streamed and direct errors differ");
        require(direct.exited() == framed.exited(), "exit state differed");
        require(direct.last_result().status == framed.last_result().status,
                "final solver state differed");
    }
}

void output_channels_use_only_the_supplied_wire_stream() {
    Session session;
    std::istringstream input("(set-option :print-success true)"
                             "(set-option :regular-output-channel \"stdout\")"
                             "(set-option :diagnostic-output-channel \"stderr\")"
                             "(get-option :regular-output-channel)"
                             "(get-option :diagnostic-output-channel)"
                             "(check-sat)"
                             "(set-option :regular-output-channel \"some-file\")"
                             "(get-option :regular-output-channel)"
                             "(set-option :diagnostic-output-channel \"stdout\")"
                             "(get-option :diagnostic-output-channel)(exit)");
    CountingOutput buffer;
    std::ostream output(&buffer);
    run_protocol(session, input, output, {}, ProtocolErrorPolicy::report_and_continue);
    const auto replies = parse(buffer.str());
    require(replies.size() == 11 && buffer.flushes == 11 && session.exited(),
            "channel options did not preserve response boundaries");
    require(replies[0].atom == "success" && replies[1].atom == "success"
                && replies[2].atom == "success" && replies[3].atom == "\"stdout\""
                && replies[4].atom == "\"stderr\"" && replies[5].atom == "sat"
                && replies[6].atom == "unsupported" && replies[7].atom == "\"stdout\""
                && replies[8].atom == "unsupported" && replies[9].atom == "\"stderr\""
                && replies[10].atom == "success",
            "channel routing, rejection, or reset reporting was incorrect");
}

void info_levels_and_print_success_use_one_wire_boundary() {
    Session session;
    std::istringstream input("(set-option :print-success true)(push 1)"
                             "(get-info :assertion-stack-levels)(pop 1)(exit)"
                             "(get-info :name)");
    std::ostringstream output;
    run_protocol(session, input, output, {}, ProtocolErrorPolicy::report_and_continue);
    const auto replies = parse(output.str());
    require(replies.size() == 5 && replies[0].atom == "success"
                && replies[1].atom == "success"
                && print(replies[2]) == "(:assertion-stack-levels 1)"
                && replies[3].atom == "success" && replies[4].atom == "success",
            "wire print-success timing or assertion stack level was wrong");
    require(session.exited() && input.peek() == '(', "wire read past exit");

    Session disabled;
    std::istringstream off_input("(set-option :print-success true)"
                                 "(set-option :print-success false)"
                                 "(get-option :print-success)");
    std::ostringstream off_output;
    run_protocol(disabled, off_input, off_output, {}, ProtocolErrorPolicy::report_and_continue);
    const auto off_replies = parse(off_output.str());
    require(off_replies.size() == 2 && off_replies[0].atom == "success"
                && off_replies[1].atom == "false",
            "disabling print-success emitted an extra success response");
}

void standard_stream_dispatch() {
    Session session(SyntaxMode::smtlib26);
    std::istringstream input("(echo\"hello\")(get-info :unsupported-feature)"
                             "(set-option :optional-feature)(set-logic QF_MISSING)"
                             "(set-logic QF_UF)(declare-const|p| Bool)"
                             "(push)(assert p)(check-sat)");
    CountingOutput buffer;
    std::ostream output(&buffer);
    run_protocol(session, input, output, {}, ProtocolErrorPolicy::report_and_continue);
    const auto replies = parse(buffer.str());
    require(replies.size() == 6 && buffer.flushes == 6
                && replies[0].atom == "\"hello\"" && replies[1].atom == "unsupported"
                && replies[2].atom == "unsupported" && replies[3].atom == "unsupported"
                && is_wire_error(replies[4]) && replies[5].atom == "sat",
            "wire did not use Session syntax mode, adjacent delimiters or unsupported responses");
}

void strict_protocol_modes() {
    Session session(SyntaxMode::smtlib26);
    auto expect = [&](const char* command, const char* response) {
        std::istringstream input(command);
        std::ostringstream output;
        run_protocol(session, input, output, {}, ProtocolErrorPolicy::report_and_continue);
        if (std::string_view(response) == "error") {
            const auto replies = parse(output.str());
            require(replies.size() == 1 && is_wire_error(replies[0]), command);
        } else require(output.str() == response, command);
    };
    expect("(reset-assertions)", "");
    expect("(check-sat)", "error");
    expect("(get-option :unrecognized)", "unsupported\n");
    expect("(set-info :smt-lib-version 2.5)", "");
    expect("(set-info :license |not a string|)", "error");
    expect("(set-info :category crafted)", "error");
    expect("(set-info :source)", "error");
    expect("(set-info :source |quoted|)(set-info :category \"crafted\")", "");
    expect("(set-option :produce-models true)(set-logic QF_BV)", "");
    expect("(set-option :produce-models false)", "error");
    expect("(declare-const p Bool)(assert p)(check-sat)", "sat\n");
    expect("(assert (missing true))", "error");
    expect("(assert and)", "error");
    expect("(assert ((_ missing 1) #b0))", "error");
    expect("(declare-const bad (_ BitVec nope))", "error");
    expect("(assert (= (let ((bv0 #b1)) (_ bv0 1)) #b0))", "");
    expect("(check-sat)", "sat\n");
    expect("(assert (= 1 1))", "error");
    expect("(assert (forall ((x Bool)) x))", "error");
    expect("(get-value (p))", "((p true))\n");
    expect("(check-sat-assuming ((not p)))", "unsat\n");
    expect("(get-value (p))", "error");
    expect("(check-sat)", "sat\n");
    expect("(push 0)(get-model)", "error");
    expect("(push 1)(define-sort B () Bool)(reset-assertions)(get-info :assertion-stack-levels)",
           "(:assertion-stack-levels 0)\n");
    expect("(assert p)", "error");
    expect("(declare-const q B)", "error");
    expect("(declare-const p Bool)(check-sat)", "sat\n");
    expect("(reset)(set-option :global-declarations true)(set-logic QF_UF)"
           "(declare-const p Bool)(push 1)(define-fun f () Bool p)(assert false)"
           "(reset-assertions)(assert f)(check-sat)", "sat\n");
    expect("(get-model)", "error"); // reset restored the option's default
    // This fragment can establish contradictory integer bounds but cannot
    // export their derivation. A strict proof-producing check is inconclusive.
    expect("(reset)(set-option :produce-proofs true)(set-logic QF_LIA)"
           "(declare-const x Int)(assert (> x 0))(assert (< x 0))(check-sat)", "unknown\n");
    expect("(get-proof)", "error");
    expect("(declare-const * Int)", "error");
    expect("(assert (! true :named label))(declare-const label Int)", "error");
    expect("(reset)(set-option :produce-assignments true)(set-logic QF_LIA)"
           "(declare-const x Int)(assert (= x 5))(assert (! (< x 8) :named small))"
           "(check-sat)(get-assignment)", "sat\n((small true))\n");
    expect("(get-value (x))", "error");
    expect("(reset)(set-option :produce-models true)(set-option :produce-assignments true)"
           "(set-option :produce-unsat-assumptions true)(set-logic QF_LIA)"
           "(declare-const x Int)(declare-const p Bool)(push 1)"
           "(define-sort Project (Int) Int)(define-fun inc ((x Int)) Int (+ x 1))"
           "(assert (and p (= (! (inc x) :named next) 6) (! (< x next) :named below)))"
           "(check-sat)", "sat\n");
    expect("(get-model)", "(\n  (define-fun p () Bool true)\n  (define-fun x () Int 5)\n)\n");
    expect("(get-value ((as next Int) (ite below 1 0) (= p below) ((_ divisible 5) x)))",
           "(((as next Int) 6) ((ite below 1 0) 1) ((= p below) true) (((_ divisible 5) x) true))\n");
    expect("(get-value ((! (not below) :named no) no))", "(((! (not below) :named no) false) (no false))\n");
    expect("(get-value ((! x :named tentative) (and x p)))", "error");
    expect("(get-value (tentative))", "error");
    expect("(assert (let ((x 9)) (! (= x 9) :named open)))", "error");
    expect("(define-fun bad ((true Int)) Int true)", "error");
    expect("(assert (let ((+ 5)) (= + 5)))", "error");
    expect("(get-assignment)", "((below true) (no false))\n");
    expect("(check-sat-assuming ((not below)))(get-unsat-assumptions)", "unsat\n((not below))\n");
    expect("(pop 1)(check-sat)(get-assignment)", "sat\n()\n");
    expect("(get-value (next))", "error");
    expect("(reset)(set-option :global-declarations true)(set-option :produce-assignments true)"
           "(set-logic QF_LIA)(push 1)(assert (! (= 1 1) :named permanent))"
           "(reset-assertions)(assert permanent)(check-sat)(get-assignment)", "sat\n((permanent true))\n");
    expect("(reset)(set-option :produce-models true)(set-logic ALL)"
           "(declare-const x Int)(declare-const b (_ BitVec 8))(assert (= x 5))(assert (= b #x0f))"
           "(assert (= (ite (< x 8) b #x00) #x0f))(check-sat)", "sat\n");
    expect("(get-value (x b (= (bvnot b) #xf0)))", "((x 5) (b #b00001111) ((= (bvnot b) #xf0) true))\n");
    expect("(assert (= x b))", "error");
    expect("(declare-fun x (Int) Bool)", "error");
    expect("(declare-fun new (Int) Bool)", "unsupported\n");
    expect("(get-value (x))", "((x 5))\n");
    expect("(push 1)(assert (distinct b #x0f))(check-sat)(pop 1)(check-sat)", "unsat\nsat\n");
    expect("(declare-const x (_ BitVec 4097))", "error");
    expect("(declare-sort Int 0)", "error");
    expect("(declare-datatypes ((A 0) (B 0)) (((a (ab B))) ((mkB (ba A)))))", "error");
    expect("(declare-datatypes ((A 0) (B 0)) (((a (ab B))) ((mkB (ba A)) (base))))", "unsupported\n");
    expect("(declare-datatype A ((a (wide (_ BitVec 4097)) (tail A))))", "error");
    expect("(declare-datatype A ((a (bad (_ missing 1)))))", "error");
    expect("(declare-datatype A ((a (f B))))", "error");
    expect("(declare-datatype A ((a (f Int) (f Bool))))", "error");
    expect("(declare-datatype A ((a) (a)))", "error");
    expect("(declare-datatype A ((x)))", "error");
    expect("(declare-datatype Bool ((a)))", "error");
    expect("(declare-datatypes ((A 0) (|A| 0)) (((a)) ((b))))", "error");
    expect("(declare-datatypes ((D 1)) (((d))))", "error");
    expect("(declare-datatype D (par (X X) ((d))))", "error");
    expect("(declare-datatype D (par (X) ((nil) (c (head X) (tail (D D))))))", "error");
    expect("(declare-datatype D (par (X) ((nil) (c (head X) (tail (D X))))))", "unsupported\n");
    expect("(declare-datatypes ((A 1) (B 1)) ((par (X) ((a (ab (B X)))))"
           "(par (Y) ((mkB (ba (A Y))) (base)))))", "unsupported\n");
    expect("(declare-datatype A ((a (wide (_ BitVec 4097)))))", "unsupported\n");
    expect("(declare-datatype A (par (A) ((a (parameter A)))))", "unsupported\n");
    expect("(define-fun-rec x () Int 0)", "error");
    expect("(define-fun-rec new ((arg Missing)) Int 0)", "error");
    expect("(define-fun-rec f () Int true)", "error");
    expect("(define-funs-rec ((f () Bool) (|f| () Bool)) (true true))", "error");
    expect("(define-funs-rec ((f ((a Int)) Bool) (g () Int)) ((f g) (f g)))", "error");
    expect("(define-funs-rec ((f ((a Int)) Bool) (g () Int)) ((f g) 0))", "unsupported\n");
    expect("(get-value (x))", "((x 5))\n");
    expect("(get-value (f))", "error");
    expect("(declare-sort Box 1)(declare-datatype A ((a (bad (Box A))) (base)))", "error");
    expect("(reset)(set-logic QF_BV)(define-sort BitVec () Bool)(declare-const bvnego BitVec)"
           "(declare-const bvuaddo (_ BitVec 1))(assert bvnego)(assert (= bvuaddo #b1))(check-sat)", "sat\n");
    expect("(assert (= (_ bv16 4) #x0))", "error");
    expect("(assert (= (_ bv00 4) #x0))", "error");
    expect("(assert (= (_ bv15 4) #xf))(check-sat)", "sat\n");
    expect("(define-fun-rec f ((y (_ BitVec 2))) Bool (f #b0))", "error");
    expect("(define-fun-rec f ((y (_ BitVec 2))) Bool (f y))", "unsupported\n");
    expect("(reset)(set-logic QF_UF)(define-sort Id (Bool) Bool)(define-sort BitVec () Bool)"
           "(declare-const p (Id BitVec))(assert ((as not Bool) (as p BitVec)))(check-sat)", "sat\n");
    expect("(reset)(set-option :produce-models true)(set-logic QF_UF)(check-sat)", "sat\n");
    expect("(define-funs-rec ((f () Bool) (g ((y Bool)) Bool)) ((g true) (f y)))", "error");
    expect("(define-funs-rec ((f () Bool) (g ((y Bool)) Bool)) ((g true) f))", "unsupported\n");
    expect("(define-fun-rec impossible ((p Bool)) Bool (not (impossible p)))", "unsupported\n");
    expect("(get-value (true))", "((true true))\n");
    expect("(reset)(set-option :produce-models true)(set-option :produce-assignments true)"
           "(set-logic QF_LIA)(declare-const x Int)(assert (! (> x 0) :named positive))"
           "(assert (or (= x 3) (= x 4)))(check-sat)", "sat\n");
    expect("(get-value (x positive))(get-assignment)", "((x 4) (positive true))\n((positive true))\n");
}

void strict_recursive_inline_validation() {
    for (const char* global : {"false", "true"}) {
        for (const std::string logic : {"ALL", "QF_UF", "QF_BV", "QF_LIA"}) {
            Session session(SyntaxMode::smtlib26);
            auto wire = [&](const std::string& command) {
                std::istringstream input(command);
                std::ostringstream output;
                run_protocol(session, input, output, {}, ProtocolErrorPolicy::report_and_continue);
                return output.str();
            };
            const auto expect_error = [&](const std::string& command) {
                const auto replies = parse(wire(command));
                require(replies.size() == 1 && is_wire_error(replies.front()), command.c_str());
            };
            require(wire(std::string("(set-option :global-declarations ") + global
                         + ")(set-option :produce-models true)(set-option :produce-assignments true)"
                           "(set-option :produce-assertions true)(set-logic " + logic
                         + ")(push 1)(declare-const p Bool)(assert (! p :named keep))(check-sat)") == "sat\n",
                    "recursive validation fixture failed to establish a model");
            const std::string inspection = "(get-model)(get-assignment)(get-assertions)"
                                           "(get-info :assertion-stack-levels)(get-value (p keep))";
            const auto before = wire(inspection);
            const auto expect_unsupported = [&](const char* command) {
                require(wire(command) == "unsupported\n", command);
            };
            for (const char* malformed : {
                     "(define-fun-rec f ((parameter Bool)) Bool (! parameter :named tmp))",
                     "(define-fun-rec f () Bool (let ((p false)) (! p :named tmp)))",
                     "(define-fun-rec f () Bool (! true :named 0))",
                     "(define-fun-rec f () Bool (! true :named p))",
                     "(define-fun-rec f () Bool (! true :named f))",
                     "(define-fun-rec f () Bool (! f :named tmp))",
                     "(define-fun-rec f () Bool (and tmp (! true :named tmp)))",
                     "(define-fun-rec f () Bool (and (! true :named tmp) (not tmp tmp)))",
                     "(define-fun-rec f () Bool (match true ((v v))))",
                     "(define-funs-rec ((f () Bool) (g () Bool)) (tmp (! true :named tmp)))",
                     "(define-funs-rec ((f () Bool) (g () Bool)) ((! true :named tmp) (! false :named |tmp|)))",
                     "(define-funs-rec ((f () Bool) (g () Bool)) ((! true :named tmp) (not tmp tmp)))"})
                expect_error(malformed);
            expect_unsupported("(define-fun-rec f () Bool (and (! (! true :named inner) :named tmp) inner tmp))");
            expect_unsupported("(define-fun-rec f () Bool (ite (! p :named tmp) tmp f))");
            expect_unsupported("(define-funs-rec ((f () Bool) (g ((tmp Bool)) Bool)) "
                               "((and (! p :named tmp) (g tmp)) (or f tmp)))");
            if (logic == "ALL" || logic == "QF_LIA") {
                expect_error("(define-fun-rec f () Int (! true :named tmp))");
                expect_error("(define-fun-rec f () Bool (! 0 :named tmp))");
                expect_unsupported("(define-fun-rec f () Int (! 0 :named tmp))");
            }
            if (logic == "QF_BV") {
                expect_error("(define-fun-rec f () (_ BitVec 2) (! #b0 :named tmp))");
                expect_unsupported("(define-fun-rec f ((x (_ BitVec 2))) (_ BitVec 2) "
                                   "(ite (! p :named tmp) x (f #b01)))");
            }
            if (logic == "ALL") {
                expect_error("(define-fun-rec f () Bool (! (abs 0) :named tmp))");
                expect_error("(define-fun-rec f () Int (mod 0 true))");
                expect_error("(define-fun-rec f () Bool (forall ((x Int)) x))");
                expect_error("(define-fun-rec f () Bool (forall ((x Bool)) (! x :named tmp)))");
                expect_unsupported("(define-fun-rec f () Int (+ (! (div 2 0) :named tmp) tmp))");
                expect_unsupported("(define-fun-rec f () Bool (forall ((x Int) (x Bool)) (and x (! p :named tmp))))");
            }
            require(wire(inspection) == before, "recursive validation changed the previous model or stack");
            for (const auto* name : {"f", "g", "tmp", "inner"})
                expect_error(std::string("(get-value (") + name + "))");
            require(wire("(declare-const f Bool)(declare-const g Bool)(declare-const tmp Bool)"
                         "(declare-const inner Bool)(assert tmp)(check-sat)(get-assignment)") ==
                        "sat\n((keep true))\n",
                    "temporary recursive signatures or inline labels survived validation");
        }
    }

    Session session(SyntaxMode::smtlib26);
    std::istringstream input("(set-logic QF_UF)(define-fun-rec loop () Bool (not loop))(check-sat)"
                             "(define-fun-rec f () Bool (and (! loop :named tmp) (not tmp tmp)))"
                             "(define-fun-rec f () Bool (! loop :named tmp))(check-sat)");
    std::ostringstream output;
    run_protocol(session, input, output, {}, ProtocolErrorPolicy::report_and_continue);
    const auto replies = parse(output.str());
    require(replies.size() == 4 && replies[0].atom == "unknown" && is_wire_error(replies[1])
                && replies[2].atom == "unsupported" && replies[3].atom == "unknown",
            "validation unfolded or replaced a previous recursive definition");
}

void strict_definition_sort_ranks() {
    Session session(SyntaxMode::smtlib26);
    auto expect = [&](const char* command, std::string_view expected) {
        std::istringstream input(command);
        std::ostringstream output;
        run_protocol(session, input, output, {}, ProtocolErrorPolicy::report_and_continue);
        const auto replies = parse(output.str());
        require(expected == "error" ? replies.size() == 1 && is_wire_error(replies.front())
                                    : output.str() == expected,
                (std::string(command) + " -> " + output.str()).c_str());
    };
    for (const char* logic : {"ALL", "QF_UF"}) {
        const std::string setup = std::string("(reset)(set-option :produce-models true)(set-logic ") + logic
            + ")(declare-sort U 0)(declare-sort V 0)(declare-sort Box 1)(declare-sort Pair 2)"
              "(define-sort Alias (T) (Pair (Box T) U))"
              "(define-sort Swap (X Y) (Pair Y X))(define-sort AU () (Alias U))"
              "(declare-const p Bool)(assert p)(check-sat)";
        expect(setup.c_str(), "sat\n");
        expect("(define-fun-rec f () U true)", "error");
        expect("(define-fun-rec f ((x U)) V x)", "error");
        expect("(define-fun-rec f ((x AU)) (Alias V) x)", "error");
        expect("(define-fun-rec f ((x AU)) (Alias U) (as x (Swap U (Box U))))", "unsupported\n");
        expect("(define-fun-rec f ((x AU)) AU (as x (Swap U (Box V))))", "error");
        expect("(define-fun-rec f ((x U)) Bool (= x (f x)))", "error");
        expect("(define-fun-rec f ((x U) (y V)) U (f y x))", "error");
        expect("(define-funs-rec ((f ((x U)) V) (g ((y V)) U)) ((f (g (f x))) (g (f (g y)))))", "unsupported\n");
        expect("(define-funs-rec ((f ((x U)) V) (g ((y V)) U)) ((f (g (f x))) (f (g y))))", "error");
        expect("(define-fun-rec f ((x U)) U (let ((y x)) (ite (! p :named label) y (f x))))", "unsupported\n");
        expect("(define-fun-rec f ((x U)) U (let ((x true) (saved x)) (ite x saved (f saved))))", "unsupported\n");
        expect("(define-fun-rec f ((x U)) U (let ((y x)) (! y :named label)))", "error");
        expect("(define-fun-rec f ((x U)) U (f (! (f x) :named label)))", "error");
        expect("(define-fun f ((x U)) V x)", "error");
        expect("(define-fun f ((x U)) U x)", "unsupported\n");
        expect("(define-fun f ((x U)) U (f x))", "error");
        expect("(define-sort U () Missing)", "error");
        expect("(get-value (p))", "((p true))\n");
        expect("(get-value (label))", "error");
        expect("(declare-const f Bool)(push 1)(declare-sort Local 0)"
               "(define-sort L () (Box Local))(pop 1)", "");
        expect("(define-fun-rec g ((x L)) Bool true)", "error");
    }

    expect("(reset)(set-logic ALL)(declare-sort U 0)(declare-sort Box 1)", "");
    expect("(define-fun-rec f () Bool (forall ((x (Box U))) (= x x)))", "unsupported\n");
    expect("(define-fun-rec f () Bool (forall ((x (Box U))) x))", "error");
    expect("(define-funs-rec ((f () U) (g () U)) ((! true :named label) (ite label f g)))", "error");

    expect("(reset)(set-logic QF_BV)(define-sort Wide () (_ BitVec 18446744073709551616))"
           "(define-sort Wider () (_ BitVec 18446744073709551617))", "");
    expect("(define-fun-rec f ((x Wide)) Wider ((_ zero_extend 1) x))", "unsupported\n");
    expect("(define-fun-rec f ((x Wide)) Wide ((_ zero_extend 1) x))", "error");
    expect("(define-fun-rec f ((x Wide)) (_ BitVec 1) ((_ extract 18446744073709551615 18446744073709551615) x))",
           "unsupported\n");
    expect("(define-fun-rec f ((x Wide)) (_ BitVec 1) ((_ extract 18446744073709551616 0) x))", "error");
    expect("(define-fun-rec f () Wide (! (_ bv0 18446744073709551616) :named label))", "unsupported\n");
    expect("(define-fun-rec f () (_ BitVec 1) (! (_ bv0 18446744073709551616) :named label))", "error");
    expect("(define-fun-rec f ((x Wide)) Bool (not (= (bvxor x x x) (concat x #b0))))", "error");
    expect("(define-fun-rec f ((x Wide)) Wide (bvxor x x x))", "unsupported\n");
    expect("(define-fun-rec f ((x Wide)) Wide ((_ repeat 0) x))", "error");
    expect("(declare-const label Bool)(assert label)(check-sat)", "sat\n");
}

int main() {
    try {
        strict_protocol_modes();
        strict_recursive_inline_validation();
        strict_definition_sort_ranks();
        standard_stream_dispatch();
        info_levels_and_print_success_use_one_wire_boundary();
        output_channels_use_only_the_supplied_wire_stream();
        default_errors_keep_stream_spans();
        report_and_continue();
        behavior_query_follows_driver_policy();
        behavior_after_failures_and_driver_reuse();
        continuation_preserves_last_result();
        terminal_wire_errors();
        recover_rejected_frames();
        strict_output_profiles();
        effective_depth_stops_unfinished_frame();
        token_boundaries_and_exception_masked_eof();
        per_command_limits_and_solver_unknown();
        wire_unknown_diagnostics();
        one_command_exit_is_a_clean_boundary();
        transport_errors_are_not_wire_errors();
        framing_matches_direct_execution();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
