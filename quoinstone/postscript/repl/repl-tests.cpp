#include "model.hpp"

#include <postscript/operator.hpp>

#include <iostream>
#include <sstream>
#include <stdexcept>

namespace {

namespace ps = quoinstone::postscript;
namespace repl = quoinstone::postscript::repl;

void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

class FixtureRasterizer final : public ps::Rasterizer {
public:
    ps::RasterPage rasterize(const ps::RecordedPage&) override {
        ++calls;
        if (calls == fail_on_call) throw std::runtime_error("fixture render failed");
        if (malformed) return {2, 1, {1, 2}};
        return {2, 2, {234, 17, 91, 255, 234, 17, 91, 255, 23, 181, 84, 255, 23, 181, 84, 255}};
    }

    int calls = 0;
    int fail_on_call = 0;
    bool malformed = false;
};

class CountingSink final : public ps::OutputSink {
public:
    void write_page(const ps::RecordedPage&) override { ++calls; }
    int calls = 0;
};

void syntax() {
    const auto balanced = repl::analyze("{ [(outer (inner) \\) \\() <> <~z~> <<>>] } % }");
    check(!balanced.incomplete && balanced.pairs.size() == 7, "nested strings, comments and bracket pairs");
    check(repl::analyze("[ <~abc\n").incomplete, "unterminated ASCII85");
    check(repl::analyze("{ % }\n").incomplete, "comments do not close procedures");
    check(!repl::analyze("[ }").incomplete, "a mismatch should reach the interpreter");
    check(!repl::analyze("{!reset").incomplete, "malformed directives submit immediately");
    check(repl::display_text("\x1b[2J") == "\\x1b[2J", "terminal controls must be escaped");
}

void workspace() {
    FixtureRasterizer rasterizer;
    CountingSink sink;
    ps::OperatorRegistry registry;
    registry.add(R"ccamr(
{!PSCommand#apply:"shop-test"}
{!PSStack:"->"}
local function apply(vm) return true end
return {name = "shop-test", apply = apply}
)ccamr");
    ps::ReplOptions options;
    options.session.output = &sink;
    options.session.operators = &registry;
    options.rasterizer = &rasterizer;
    options.completion_words = {"pluginoperator"};
    repl::Workspace workspace(options);

    const auto submit = [&](std::string code) {
        workspace.active().draft = std::move(code);
        workspace.submit();
    };
    auto& main = workspace.active();
    main.draft = "2 ad 3";
    main.cursor = 4;
    auto completion = workspace.complete(main);
    check(completion.begin == 2 && completion.end == 4 &&
          completion.words == std::vector<std::string>{"add"}, "operator completion at cursor");
    main.draft = "{!ren";
    main.cursor = main.draft.size();
    check(workspace.complete(main).words == std::vector<std::string>{"rename"}, "directive completion");
    main.draft = "pluginop";
    main.cursor = main.draft.size();
    check(workspace.complete(main).words == options.completion_words, "host completion");
    main.draft = "shop-t";
    main.cursor = main.draft.size();
    check(workspace.complete(main).words == std::vector<std::string>{"shop-test"},
          "registry module names participate in completion");
    main.draft = "(pluginop";
    main.cursor = main.draft.size();
    check(workspace.complete(main).words.empty(), "no completion inside strings");

    submit("10 /x 23 def showpage");
    check(main.preview.raster() && main.preview.raster()->rgba[0] == 234 &&
          rasterizer.calls == 1 && sink.calls == 1, "recording sink and valid raster both receive page");
    submit("{!tab:\"second\"}");
    check(workspace.tabs.size() == 2 && workspace.active().title == "second" &&
          !workspace.active().preview.raster(), "second tab has independent preview");
    submit("x");
    check(workspace.active().transcript.back().text.find("undefined") != std::string::npos,
          "dictionary must not leak between tabs");
    submit("99");
    submit("{!switch:\"main\"}");
    submit("x add");
    check(main.transcript.back().text == "stack: 33", "main stack and dictionary survive switching");
    submit("{!preview:(off)}");
    check(!main.preview_visible && main.preview.raster(), "hide preserves the raster");
    submit("{!reset} print('must not execute')");
    check(main.transcript.back().tone == repl::Tone::error && main.preview.page_count() == 1,
          "directive with trailing Lua is rejected without side effects");
    submit("{!reset#target}");
    check(main.transcript.back().tone == repl::Tone::error && main.preview.page_count() == 1,
          "target qualifiers are rejected");
    submit("{!reset:()}");
    check(main.transcript.back().tone == repl::Tone::error && main.preview.page_count() == 1,
          "no-payload directives reject explicit payloads");
    rasterizer.malformed = true;
    submit("showpage");
    check(!main.preview.raster() && !main.preview.error().empty() && main.preview.page_count() == 2,
          "malformed renderer result is reported without exposing stale pixels");
    submit("{!reset}");
    check(!main.preview.raster() && main.preview.error().empty() && main.preview.page_count() == 0,
          "reset clears the recording preview");
    submit("count");
    check(main.transcript.back().text == "stack: 0", "reset clears the stack");
    submit("{!switch:\"second\"}");
    submit("1 add");
    check(workspace.active().transcript.back().text == "stack: 100", "reset does not affect other tabs");
    submit("{!close}");
    check(&workspace.active() == &main, "close selects a surviving tab");
}

void batch() {
    std::istringstream input("/sum {\n2 3 add\n} def\nsum\n{!quit}\nwrong\n");
    std::ostringstream output;
    check(ps::run_repl_batch(input, output) == 0 &&
          output.str().find("stack: 5") != std::string::npos, "batch multiline and quit");
    std::istringstream incomplete("{ 3");
    check(ps::run_repl_batch(incomplete, output) == 1 &&
          output.str().find("Incomplete PostScript input") != std::string::npos, "batch incomplete EOF");
    std::istringstream long_line(std::string(repl::input_limit + 3, '1') + "\n7");
    std::ostringstream recovered;
    check(ps::run_repl_batch(long_line, recovered) == 1 &&
          recovered.str() == "error: Input exceeds 64 KiB.\nstack: 7\n", "batch oversized line recovery");

    FixtureRasterizer renderer;
    renderer.fail_on_call = 1;
    ps::ReplOptions options;
    options.rasterizer = &renderer;
    std::istringstream pages("showpage showpage\n");
    std::ostringstream transcript;
    check(ps::run_repl_batch(pages, transcript, options) == 1 &&
          transcript.str() == "Recorded page 1\nerror: Preview: fixture render failed\n"
                              "Recorded page 2\nstack: (empty)\n",
          "batch reports every page and retains earlier renderer failures");

    std::istringstream guest("(café\\tline\\n) print 4\n"
                             "(before) print <001b5d393939079bc29bff> print missing\n");
    std::ostringstream displayed;
    check(ps::run_repl_batch(guest, displayed) == 1 &&
          displayed.str() == "stdout: café    line\nstack: 4\n"
                             "stdout: before\\x00\\x1b]999\\x07\\x9b\\x9b\\xff\n"
                             "error: undefined at byte 46\n",
          "batch displays readable text and escapes control bytes before reporting the error");
}

void preview_observer() {
    FixtureRasterizer renderer;
    renderer.fail_on_call = 2;
    CountingSink forwarded;
    std::vector<std::string> events;
    ps::ReplPreview preview(&renderer, &forwarded, [&](const ps::ReplPreview& updated) {
        check(updated.page_count() == static_cast<std::size_t>(forwarded.calls),
              "forwarding should precede the preview observer");
        check(updated.raster().has_value() == updated.error().empty(),
              "the observer should see current pixels or the current error");
        events.push_back(updated.error());
    });
    ps::SessionOptions options;
    options.output = &preview;
    ps::Session session(options);
    check(session.evaluate("showpage showpage showpage").error.empty() &&
          events == std::vector<std::string>{"", "fixture render failed", ""} &&
          preview.page_count() == 3 && preview.raster() && preview.error().empty(),
          "preview observer sees a failure between successful pages");
    preview.clear();
    check(events.size() == 3 && !preview.raster() && preview.page_count() == 0,
          "clearing is not a recorded page");

    std::size_t recorded = 0;
    ps::ReplPreview recording_only(nullptr, nullptr, [&](const ps::ReplPreview& updated) {
        check(!updated.raster() && updated.error().empty(), "recording needs no rasterizer");
        recorded = updated.page_count();
    });
    recording_only.write_page({});
    check(recorded == 1, "recording-only pages notify observers");
}

} // namespace

int main(int argc, char**) try {
    if (argc > 1) {
        FixtureRasterizer rasterizer;
        ps::ReplOptions options;
        options.rasterizer = &rasterizer;
        return ps::run_repl(options);
    }
    syntax();
    workspace();
    batch();
    preview_observer();
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
