#include <postscript/repl.hpp>

#include <iostream>
#include <stdexcept>

namespace {

namespace ps = quoinstone::postscript;
using Status = ps::ReplTabStatus;
using Tone = ps::ReplMessageTone;
using namespace std::string_literals;

void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

class FixtureRasterizer final : public ps::Rasterizer {
public:
    ps::RasterPage rasterize(const ps::RecordedPage&) override {
        if (++calls == 1) throw std::runtime_error("first page failed");
        return {1, 1, {0, 0, 0, 255}};
    }

    int calls = 0;
};

void lifecycle() {
    ps::ReplWorkspace workspace;
    check(workspace.tab_names() == std::vector<std::string>{"main"} &&
          workspace.active_tab() == "main" && workspace.close_tab() == Status::last_tab,
          "the initial tab cannot be closed");
    check(workspace.open_tab(" padded") == Status::invalid_name &&
          workspace.open_tab("\xff") == Status::invalid_name &&
          workspace.open_tab("main") == Status::duplicate_name &&
          workspace.select_tab("missing") == Status::not_found &&
          workspace.active_tab() == "main" && !workspace.failed(),
          "failed typed actions leave state unchanged");

    workspace.submit("17 /private 25 def");
    check(workspace.open_tab("proof") == Status::ok && workspace.active_tab() == "proof" &&
          workspace.transcript().empty(), "opening selects a blank tab");
    workspace.submit("8");
    check(workspace.rename_tab("main") == Status::duplicate_name &&
          workspace.rename_tab("proof 2") == Status::ok &&
          workspace.tab_names() == std::vector<std::string>{"main", "proof 2"},
          "renaming keeps display order and rejects collisions");
    check(workspace.select_tab("main") == Status::ok, "select the initial tab");
    workspace.submit("private add");
    auto messages = workspace.transcript();
    check(messages.size() == 4 && messages.back().text == "stack: 42",
          "switching preserves stack, dictionary and transcript");
    workspace.submit("{!switch:\"proof 2\"}");
    workspace.submit("1 add");
    messages = workspace.transcript();
    check(workspace.active_tab() == "proof 2" && messages.size() == 5 &&
          messages.back().text == "stack: 9", "a directive can select a tab opened through the API");
    check(workspace.open_tab("third") == Status::ok && workspace.select_tab("proof 2") == Status::ok &&
          workspace.close_tab() == Status::ok && workspace.active_tab() == "third" &&
          workspace.close_tab() == Status::ok && workspace.active_tab() == "main",
          "closing selects the next tab when possible, then the previous tab");

    for (int i = 1; i < 32; ++i)
        check(workspace.open_tab("tab " + std::to_string(i)) == Status::ok, "open a tab below the limit");
    check(workspace.open_tab("one too many") == Status::tab_limit &&
          workspace.tab_names().size() == 32 && workspace.active_tab() == "tab 31",
          "open respects the tab limit");
}

void rendering() {
    FixtureRasterizer renderer;
    ps::ReplOptions options;
    options.rasterizer = &renderer;
    ps::ReplWorkspace workspace(options);
    workspace.submit("showpage showpage");
    const auto messages = workspace.transcript();
    check(messages.size() == 5 && messages[2].tone == Tone::error &&
          messages[2].text == "Preview: first page failed" && messages[3].text == "Recorded page 2" &&
          workspace.failed() && workspace.preview().page_count == 2 && workspace.preview().raster,
          "a later page updates the preview without hiding an earlier failure");

    workspace.submit("{!tab:\"proof\"}");
    check(workspace.active_tab() == "proof" && workspace.preview().page_count == 0,
          "a directive can open a tab visible through the API");
    workspace.submit("{!preview:(off)}");
    check(!workspace.preview().visible && workspace.select_tab("main") == Status::ok &&
          workspace.preview().visible && workspace.preview().page_count == 2,
          "preview state belongs to the tab");
    workspace.submit("{!reset}");
    workspace.submit("{!clear}");
    check(workspace.preview().page_count == 0 && workspace.transcript().empty(),
          "reset and clear directives update the public views");
    workspace.submit(std::string(64 * 1024 + 1, ' '));
    const auto oversized = workspace.transcript();
    check(oversized.size() == 1 && oversized.front().tone == Tone::error &&
          oversized.front().text == "Input exceeds 64 KiB.", "public submission observes the input limit");
    workspace.submit("{!quit}");
    workspace.submit("showpage");
    check(workspace.quit_requested() && renderer.calls == 2, "submissions stop after quit");
}

void guest_stdout() {
    ps::ReplWorkspace workspace;
    const auto result = workspace.submit_with_result("7 (café\\000\\033\\377\\n) print showpage missing");
    check(result && result->stdout_bytes == "café\0\x1b\xff\n"s &&
          result->error == "undefined" && result->stack == "7" && workspace.failed(),
          "the public result preserves binary stdout emitted before an evaluation error");
    const auto messages = workspace.transcript();
    check(messages.size() == 4 && messages[1].text == "Recorded page 1" &&
          messages[2].tone == Tone::guest_output && messages[2].text == "stdout: café\\x00\\x1b\\xff\n" &&
          messages[3].tone == Tone::error, "stdout display follows page notices and precedes the final result");

    check(!workspace.submit_with_result("{!tab:\"second\"}"), "directives do not return evaluation results");
    const auto second = workspace.submit_with_result("count");
    check(second && second->stdout_bytes.empty() && second->stack == "0" &&
          workspace.transcript().size() == 3, "a different tab has independent state and stdout transcript");
    check(workspace.select_tab("main") == Status::ok, "reselect the original tab");
    const auto restored = workspace.transcript();
    check(restored.size() == messages.size() + 1 && restored[2].text == messages[2].text,
          "switching tabs restores the stdout transcript, including the tab-opening input");
    const auto next = workspace.submit_with_result("1 add");
    check(next && next->stdout_bytes.empty() && next->stack == "8",
          "a new evaluation does not repeat stdout");

    const auto large = workspace.submit_with_result("<" + std::string(1024, 'f') + "> 40 { dup print } repeat pop");
    const auto bounded = workspace.transcript();
    check(large && large->error.empty() && large->stdout_bytes == std::string(40 * 512, '\xff') &&
          bounded[bounded.size() - 2].text.ends_with(" [truncated]") &&
          bounded[bounded.size() - 2].text.size() <= 64 * 1024,
          "the transcript clips expanded display text without clipping the result");
    workspace.submit("{!clear}");
    check(workspace.transcript().empty(), "clearing the transcript also clears displayed stdout");
    check(!workspace.submit_with_result(" ") && !workspace.submit_with_result("{!quit}") &&
          !workspace.submit_with_result("(ignored) print"), "non-evaluation submissions return no result");
}

} // namespace

int main() try {
    lifecycle();
    rendering();
    guest_stdout();
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
