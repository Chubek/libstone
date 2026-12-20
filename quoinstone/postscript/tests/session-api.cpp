#include <postscript/operator.hpp>
#include <postscript/output.hpp>
#include <postscript/session.hpp>
#undef NDEBUG
#include <cassert>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using namespace quoinstone::postscript;

struct Pages : OutputSink {
    std::vector<RecordedPage> pages;
    Session* session = nullptr;
    bool fail = false;

    void write_page(const RecordedPage& page) override {
        pages.push_back(page);
        if (session) {
            try {
                session->collect_garbage();
                assert(false);
            } catch (const std::logic_error&) {
            }
            try {
                session->reset();
                assert(false);
            } catch (const std::logic_error&) {
            }
        }
        if (fail) throw std::runtime_error("sink failed");
    }
};

void check(Session& session, std::string_view input, std::string_view stack) {
    const auto result = session.evaluate(input);
    if (!result.error.empty() || result.stack != stack)
        std::cerr << "Input: " << input << "\nExpected stack: " << stack
                  << "\nActual stack: " << result.stack << "\nError: "
                  << result.error << " at byte " << result.offset << '\n';
    assert(result.error.empty());
    assert(result.stack == stack);
}

void retained_state() {
    Session session;
    check(session, "/twice { 2 mul } def 5 1 2 moveto", "5");
    const auto failed = session.evaluate("twice 3 4 lineto { 8 noSuchName 9 } exec");
    assert(failed.error == "undefined" && failed.offset == 36 && failed.stack == "10 8");
    check(session, "currentpoint", "10 8 3.0 4.0");
    check(session, "clear 10 dict begin /answer 42 def", "");
    const auto syntax = session.evaluate("answer {");
    assert(syntax.error == "syntaxerror" && syntax.offset == 7 && syntax.stack == "42");
    check(session, "answer end", "42 42");

    const auto budget = session.evaluate("{} loop");
    assert(budget.error == "limitcheck" && budget.offset == 3 && budget.stack == "42 42");
    check(session, "twice", "42 84");
    check(session, "stop 99", "42 84");
    check(session, "1", "42 84 1");
    check(session, "quit 99", "42 84 1");
    check(session, "2", "42 84 1 2");
    check(session, "", "42 84 1 2");

    Session other;
    assert(other.evaluate("twice").error == "undefined");
    session.reset();
    check(session, "", "");
    assert(session.evaluate("twice").error == "undefined");
    assert(session.evaluate("currentpoint").error == "nocurrentpoint");
    check(session, "(return 1:2)", "(return 1:2)");
}

void session_limits() {
    Session session({2});
    const auto full = session.evaluate("1 2 3");
    assert(full.error == "stackoverflow" && full.offset == 4 && full.stack == "1 2");
    const auto oversized = session.evaluate(std::string(1024 * 1024 + 1, ' '));
    assert(oversized.error == "limitcheck");
    check(session, "add", "3");
}

void flate_target_failure() {
    Session session;
    check(session, "/target 2 string def /encoded target /FlateEncode filter def "
                   "encoded (a) writestring /prefix target 2 string copy def", "");
    for (const auto* operation : {"encoded closefile", "encoded flushfile",
                                  "encoded (more) writestring", "encoded closefile"}) {
        assert(session.evaluate(operation).error == "ioerror");
        check(session, "clear target prefix eq", "true");
        check(session, "clear", "");
    }
}

void idle_collection() {
    Session session;
    check(session, "/a [false] def /point {currentpoint} def 1 2 moveto "
                   "/checkpoint save def a 0 42 put", "");
    check(session, "128 {1 array dup dup 0 exch put} repeat clear", "");
    assert(session.collect_garbage() > 0);
    check(session, "a 0 get point", "42 1.0 2.0");
    check(session, "clear checkpoint restore a 0 get", "false");
}

void output_once() {
    Pages sink;
    Session session({1024, nullptr, &sink});
    sink.session = &session;
    check(session, "1 2 moveto", "");
    assert(sink.pages.empty());
    const auto failed = session.evaluate("3 4 lineto stroke showpage missing");
    assert(failed.error == "undefined" && sink.pages.size() == 1);
    assert(sink.pages.front().marks.size() == 1);
    check(session, "7", "7");
    assert(sink.pages.size() == 1);

    sink.fail = true;
    try {
        session.evaluate("8 showpage showpage");
        assert(false);
    } catch (const std::runtime_error& error) {
        assert(std::string_view(error.what()) == "sink failed");
    }
    assert(sink.pages.size() == 2);
    sink.fail = false;
    check(session, "9 showpage", "7 8 9");
    assert(sink.pages.size() == 3);
    session.reset();
    assert(sink.pages.size() == 3);
    check(session, "showpage", "");
    assert(sink.pages.size() == 4);
}

void extensions_outlive_registry() {
    const auto session = [] {
        OperatorRegistry operators;
        operators.add(R"lua(
{!PSCommand#apply:"answer"}
{!PSStack:" -> answer"}
local function apply(vm)
  if #vm.stack >= vm.limit then return nil, "stackoverflow" end
  local answer = 42
  for i = 1, 40000 do answer = answer + 1 end
  vm.stack[#vm.stack + 1] = answer - 40000
  return true
end
return {name = "answer", apply = apply}
)lua");
        operators.add(R"lua(
{!PSCommand#apply:"exhaust"}
{!PSStack:" -> "}
local function apply(vm)
  while true do end
end
return {name = "exhaust", apply = apply}
)lua");
        return std::make_unique<Session>(SessionOptions{1024, &operators});
    }();
    check(*session, "answer", "42");
    // Independent submissions cumulatively exceed a single CCAMR budget.
    for (int i = 0; i < 16; ++i)
        check(*session, "answer pop", "42");
    session->reset();
    check(*session, "answer", "42");
    const auto hard_limit = session->evaluate("exhaust");
    assert(hard_limit.error == "limitcheck" && hard_limit.offset == 0);
    check(*session, "answer", "42");
}

} // namespace

int main() {
    retained_state();
    session_limits();
    idle_collection();
    flate_target_failure();
    output_once();
    extensions_outlive_registry();
}
