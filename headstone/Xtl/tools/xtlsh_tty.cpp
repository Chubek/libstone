#include "tcl.h"
#include "xtlsh_input.hpp"
#include "xtlsh_ipc.hpp"
#include "xtlsh_syntax.hpp"

#include <TTyUtils/TTyUtils-App.hpp>
#include <TTyUtils/TTyUtils-Completion.hpp>
#include <TTyUtils/TTyUtils-LogView.hpp>
#include <TTyUtils/TTyUtils-Multiplex.hpp>
#include <TTyUtils/TTyUtils-StatusBar.hpp>
#include <TTyUtils/TTyUtils-TextArea.hpp>

#include <csignal>
#include <cstdio>
#include <pwd.h>
#include <set>

extern "C" int xtlsh_set_startup_vars(Xtl_Interp*, const char*, int, char* const*, int);
extern "C" void xtlsh_flush_standard_output();

namespace xtlsh {
namespace ui = ttyutils::ui;
namespace theme = ttyutils::theme;
namespace mux = ttyutils::mux;
namespace completion = ttyutils::completion;
namespace textbuf = ttyutils::textbuf;
namespace input = ttytk::input;
using Text = std::string_view;
using Words = std::vector<std::string>;

const char help_text[] =
    "Enter evaluates a complete script\n"
    "Alt+Enter inserts a new line\n"
    "Tab completes; at indentation it inserts spaces\n"
    "Up/Down recalls history at a buffer boundary\n"
    "Page Up/Down browses output; F7 returns to its end\n"
    "Alt+Left/Right scrolls output horizontally\n"
    "Shift+Page Up/Down scrolls the side panel\n"
    "F1 toggles this side panel; F2 splits this tab\n"
    "F3 switches panes; F4 switches tabs\n"
    "Ctrl+C clears input; Ctrl+D quits on empty input\n"
    "\n"
    "@tab name        open or switch to a tab\n"
    "@split          open a second interpreter pane\n"
    "@next           switch to the next pane\n"
    "@find literal    search output\n"
    "@follow          return to the end of output\n"
    "@history ?count? list recent input (default 10)\n"
    "@panel ?mode?    show, hide, or toggle the side panel\n"
    "@clear          clear output\n"
    "@quit           quit xtlsh\n";

Text text(Xtl_Obj* obj) {
    int size;
    const auto* bytes = Xtl_GetStringFromObj(obj, &size);
    return {bytes, static_cast<std::size_t>(size)};
}

int result(Xtl_Interp* ip, Text value, int status = XTL_OK) {
    auto* obj = Xtl_NewStringObj(value.empty() ? "" : value.data(), static_cast<int>(value.size()));
    if (!obj) return XTL_ERROR;
    Xtl_SetObjResult(ip, obj);
    Xtl_DecrRefCount(obj);
    return status;
}

bool valid_name(Text word) {
    return !word.empty() && word.size() <= 48 &&
           std::all_of(word.begin(), word.end(), [](char c) {
               return (name_byte(c) && c != ':') || c == '-';
           });
}

bool completion_byte(char c) {
    return name_byte(c) || c == '@' || c == '-' || c == '.';
}

fs::path config_directory() {
    const auto base = ttyutils::config::xdg_path("config");
    if (base.is_absolute()) return base / "xtlsh";
    if (const auto* account = getpwuid(geteuid()); account && fs::path(account->pw_dir).is_absolute())
        return fs::path(account->pw_dir) / ".config" / "xtlsh";
    return {};
}

// Keep stdout/stderr semantics of the runtime's puts and of native commands.
// Back the capture with an anonymous file so large synchronous writes cannot
// deadlock waiting for the UI thread to drain a pipe.
class Capture {
public:
    Capture() : file_(std::tmpfile()) {
        xtlsh_flush_standard_output();
        if (!file_) throw std::runtime_error("cannot open an output capture file");
        const int fd = fileno(file_.get());
        if (fcntl(fd, F_SETFD, FD_CLOEXEC) < 0 ||
            (out_ = fcntl(STDOUT_FILENO, F_DUPFD_CLOEXEC, 3)) < 0 ||
            (err_ = fcntl(STDERR_FILENO, F_DUPFD_CLOEXEC, 3)) < 0 ||
            replace(fd, STDOUT_FILENO) < 0 || replace(fd, STDERR_FILENO) < 0) {
            restore();
            throw std::runtime_error("cannot redirect terminal output");
        }
    }

    ~Capture() { restore(); }
    Capture(const Capture&) = delete;
    Capture& operator=(const Capture&) = delete;

    std::string finish() {
        restore();
        const int fd = fileno(file_.get());
        struct stat st {};
        if (fstat(fd, &st) < 0 || !st.st_size) return {};
        std::string output(static_cast<std::size_t>(std::min<off_t>(st.st_size, max_output)), '\0');
        std::size_t used = 0;
        while (used < output.size()) {
            const auto count = pread(fd, output.data() + used, output.size() - used, static_cast<off_t>(used));
            if (count < 0 && errno == EINTR) continue;
            if (count <= 0) break;
            used += static_cast<std::size_t>(count);
        }
        output.resize(used);
        if (st.st_size > static_cast<off_t>(used))
            output += "\n[output truncated]\n";
        return output;
    }

private:
    static int replace(int from, int to) {
        int rc;
        do { rc = dup2(from, to); } while (rc < 0 && errno == EINTR);
        return rc;
    }

    void restore() noexcept {
        if (out_ < 0 && err_ < 0) return;
        xtlsh_flush_standard_output();
        if (out_ >= 0) {
            (void)replace(out_, STDOUT_FILENO);
            close(std::exchange(out_, -1));
            std::clearerr(stdout);
        }
        if (err_ >= 0) {
            (void)replace(err_, STDERR_FILENO);
            close(std::exchange(err_, -1));
            std::clearerr(stderr);
        }
    }

    struct CloseFile { void operator()(FILE* file) const { std::fclose(file); } };
    std::unique_ptr<FILE, CloseFile> file_;
    int out_{-1};
    int err_{-1};
};

struct Evaluation {
    int status;
    std::string output;
    std::string value;
};

// Avoid interpreting control bytes as ANSI styling inside the output pager.
std::string plain_output(Text bytes) {
    std::string cleaned;
    for (const auto cp : ttytk::utf8::decode(bytes)) {
        if (cp == '\n' || cp == '\t' || cp == '\r' || (cp >= 0x20 && (cp < 0x7f || cp >= 0xa0)))
            cleaned += ttytk::utf8::encode(cp);
        else if (cp == 0x1b) cleaned += "^[";
    }
    return cleaned;
}

theme::Theme default_theme() {
    theme::Theme palette;
    palette.set_role("command", {{ttytk::color::Rgb{104, 210, 243}}, {}, 1});
    palette.set_role("comment", {{ttytk::color::Rgb{151, 164, 170}}, {}, 0});
    palette.set_role("string", {{ttytk::color::Rgb{147, 211, 131}}, {}, 0});
    palette.set_role("variable", {{ttytk::color::Rgb{251, 193, 103}}, {}, 0});
    palette.set_role("number", {{ttytk::color::Rgb{222, 164, 244}}, {}, 0});
    palette.set_role("bracket", {{ttytk::color::Rgb{145, 182, 244}}, {}, 0});
    palette.set_role("escape", {{ttytk::color::Rgb{255, 164, 137}}, {}, 0});
    palette.set_role("chrome", {{ttytk::color::Rgb{104, 210, 243}}, {}, 1});
    palette.set_role("prompt", {{ttytk::color::Rgb{104, 210, 243}}, {}, 1});
    return palette;
}

enum class Action { tab, split, next, quit };
struct Request {
    Action action;
    std::string name;
};

class Pane {
public:
    Pane(const char* argv0, bool interactive, const fs::path& directory, bool load_config)
        : directory_(directory), interactive_(interactive), ip_(Xtl_CreateInterp()) {
        if (ip_) Tcl_Preserve(ip_.get());
        if (!ip_ || xtlsh_set_startup_vars(ip_.get(), argv0, 0, nullptr, interactive) != XTL_OK)
            throw std::runtime_error("could not initialize the Xtl interpreter");
        (void)Tcl_GetCommandInfo(ip_.get(), "::info", &info_);
        output_.set_wrap(false);
        panel_.set_wrap(true);
        panel_.append(help_text);
        install_commands();
        if (load_config && !directory_.empty()) read_config();
    }

    [[nodiscard]] std::string_view script() const { return editor_.text(); }

    Evaluation evaluate(Text script) {
        if (script.size() > max_script) return {XTL_ERROR, {}, "script exceeds 256 KiB"};
        if (script.find('\0') != Text::npos) return {XTL_ERROR, {}, "script contains a NUL byte"};
        return capture([&] { return Tcl_EvalEx(ip_.get(), script.data(), script.size(), 0); });
    }

    void append(Text bytes) {
        auto cleaned = plain_output(bytes);
        if (cleaned.empty()) return;
        if (transcript_.size() + cleaned.size() > 2 * max_output) {
            const auto desired = transcript_.size() + cleaned.size() - max_output;
            const auto newline = transcript_.find('\n', desired);
            transcript_.erase(0, newline == std::string::npos ? transcript_.size() : newline + 1);
            transcript_ += cleaned;
            output_.set_source(ttyutils::pager::Source::stream(transcript_));
        } else {
            transcript_ += cleaned;
            output_.append(cleaned);
        }
    }

    void show(const Evaluation& evaluation) {
        append(evaluation.output);
        if (!evaluation.value.empty() || evaluation.status != XTL_OK) {
            if (!transcript_.empty() && transcript_.back() != '\n') append("\n");
            if (evaluation.status != XTL_OK) append("error: ");
            append(evaluation.value);
            append("\n");
        }
    }

    [[nodiscard]] Text output() const { return transcript_; }

    void record(std::string script) {
        history_pos_ = 0;
        draft_.clear();
        if (!script.empty() && (history_.empty() || history_.back() != script)) {
            if (history_.size() == 100) history_.erase(history_.begin());
            history_.push_back(std::move(script));
        }
    }

    void clear_editor() {
        editor_.set_text({});
        suggestions_.clear();
        history_pos_ = 0;
        draft_.clear();
    }

    void newline() {
        const auto snapshot = script();
        const auto at = byte_cursor();
        const Syntax syntax(snapshot.substr(0, at));
        const auto closing = snapshot.substr(at).find_first_not_of(" \t");
        const bool immediately_closed = closing != Text::npos && snapshot[at + closing] == syntax.innermost;
        const auto depth = syntax.depth + (syntax.continued && syntax.depth == 0) -
                           (immediately_closed && syntax.depth != 0);
        const auto spaces = std::min(depth * indent_, 60U);
        editor_.handle(input::Paste{"\n" + std::string(spaces, ' ')});
    }

    bool edit(const input::Event& event) {
        const auto* key = std::get_if<input::Key>(&event);
        if (key && key->event_type != 3 && key->codepoint == U'\t' && !key->modifiers) {
            complete();
            return true;
        }
        suggestions_.clear();
        if (key && key->event_type != 3 && !key->modifiers) {
            const auto position = cursor();
            const auto count = textbuf::LineIndex(script()).lines();
            if ((key->codepoint == 57352 && position.line == 0) ||
                (key->codepoint == 57353 && position.line + 1 == count && history_pos_ != 0)) {
                recall(key->codepoint == 57352);
                return true;
            }
        }
        if (const auto* paste = std::get_if<input::Paste>(&event);
            paste && paste->text.size() > max_script - std::min(max_script, script().size())) return true;
        if (key && key->codepoint >= 0x20 && key->codepoint != 127 && script().size() >= max_script &&
            !(key->codepoint >= 57344 && key->codepoint <= 57454)) return true;
        if (key && key->event_type != 3 && (key->codepoint == 57356 || key->codepoint == 57357)) {
            auto position = cursor();
            position.col = key->codepoint == 57356 ? 0 : textbuf::LineIndex(script()).columns(position.line);
            auto selected = editor_.cursor().cursors().front();
            selected.set_position(position, key->modifiers & 1);
            editor_.cursor().restore({selected});
            return true;
        }
        if (key && key->event_type != 3 && (key->codepoint == U'}' || key->codepoint == U']') && !key->modifiers)
            dedent(static_cast<char>(key->codepoint));
        return editor_.handle(event);
    }

    void paint(ui::Canvas& canvas, ui::Rect area, bool active, Text label, const theme::Theme& palette) {
        if (area.empty()) return;
        const auto bar = palette.role("chrome");
        canvas.text(area.x, area.y, ui::fit_text(std::string(active ? "* " : "  ") +
                    std::string(label) + " / Output", area.width), bar);
        const int editor_rows = std::min(6, std::min(std::max(0, area.height - 2),
            static_cast<int>(textbuf::LineIndex(script()).lines())));
        const int hint_rows = active && !suggestions_.empty() && area.height >= editor_rows + 4 ? 1 : 0;
        const int output_rows = std::max(0, area.height - editor_rows - 2 - hint_rows);
        output_.set_rect({area.x, area.y + 1, area.width, output_rows});
        output_.paint(canvas);
        if (!editor_rows) return;
        const int separator = area.y + output_rows + 1;
        canvas.text(area.x, separator, ui::fit_text(" Input " + std::string(std::max(0, area.width - 7), '-'),
                                                    area.width), bar);
        paint_editor(canvas, {area.x, separator + 1, area.width, editor_rows}, active, palette);
        if (hint_rows) canvas.text(area.x, area.y + area.height - 1, ui::fit_text(suggestions_, area.width), bar);
    }

    void paint_panel(ui::Canvas& canvas, ui::Rect area, const theme::Theme& palette) {
        if (area.empty()) return;
        canvas.text(area.x, area.y, ui::fit_text(panel_title_, area.width), palette.role("chrome"));
        panel_.set_rect({area.x, area.y + 1, area.width, area.height - 1});
        panel_.paint(canvas);
    }

    void page(bool down, bool panel) {
        auto& pager = panel ? panel_ : static_cast<ttyutils::pager::Pager&>(output_);
        const auto at = pager.offset();
        const auto step = pager.visible_length();
        pager.scroll_to(down ? at + step : at - std::min(at, step));
    }

    void pan_output(bool right) {
        constexpr std::size_t step = 12;
        horizontal_ = right ? std::min(horizontal_ + step, 2 * max_output) :
                              horizontal_ - std::min(horizontal_, step);
        output_.set_horizontal(horizontal_);
    }

    void follow() {
        horizontal_ = 0;
        output_.set_horizontal(0);
        output_.resume();
    }

    bool panel_visible{};
    theme::Theme palette{default_theme()};
    std::optional<Request> request;

private:
    using Handler = std::function<int(Xtl_Interp*, int, Xtl_Obj* const*)>;
    struct DeleteInterpreter {
        void operator()(Xtl_Interp* ip) const {
            Xtl_DeleteInterp(ip);
            Tcl_Release(ip);
        }
    };
    struct Binding { Handler handler; };

    void bind(const std::string& name, Handler handler) {
        auto binding = std::make_unique<Binding>(Binding{std::move(handler)});
        const auto invoke = [](void* data, Xtl_Interp* ip, int count, Xtl_Obj* const* args) {
            try {
                // A Tcl handler can replace the directive that called it.
                const auto callback = static_cast<Binding*>(data)->handler;
                return callback(ip, count, args);
            } catch (const std::exception& error) {
                return result(ip, error.what(), XTL_ERROR);
            } catch (...) {
                return result(ip, "shell directive failed", XTL_ERROR);
            }
        };
        const auto release = [](void* data) { delete static_cast<Binding*>(data); };
        if (Xtl_CreateObjCommand(ip_.get(), name.c_str(), invoke, binding.get(), release) != XTL_OK)
            throw std::runtime_error("could not register " + name);
        (void)binding.release();
    }

    int queue(Xtl_Interp* ip, Action action, std::string name = {}) {
        if (loading_) return result(ip, "layout and quit directives cannot run at startup", XTL_ERROR);
        if (!interactive_ && action != Action::quit)
            return result(ip, "directive requires a terminal shell", XTL_ERROR);
        if (request) return result(ip, "one layout or quit directive is allowed per evaluation", XTL_ERROR);
        request = Request{action, std::move(name)};
        return result(ip, {});
    }

    void install_commands() {
        bind("@help", [](auto* ip, int count, auto) {
            return count == 1 ? result(ip, help_text) : result(ip, "usage: @help", XTL_ERROR);
        });
        bind("@clear", [this](auto* ip, int count, auto) {
            if (count != 1) return result(ip, "usage: @clear", XTL_ERROR);
            transcript_.clear();
            output_.set_source({});
            follow();
            return result(ip, {});
        });
        bind("@find", [this](auto* ip, int count, auto args) {
            if (count != 2 || text(args[1]).empty()) return result(ip, "usage: @find literal", XTL_ERROR);
            if (!output_.find(ttyutils::search::Query::literal(std::string(text(args[1])))))
                return result(ip, "no matching output", XTL_ERROR);
            output_.follow(false);
            return result(ip, {});
        });
        bind("@follow", [this](auto* ip, int count, auto) {
            if (count != 1) return result(ip, "usage: @follow", XTL_ERROR);
            follow();
            return result(ip, {});
        });
        bind("@history", [this](auto* ip, int count, auto args) {
            long limit = 10;
            if (count > 2 || (count == 2 &&
                (Xtl_GetIntFromObj(ip, args[1], &limit) != XTL_OK || limit < 0)))
                return result(ip, "usage: @history ?nonnegativeCount?", XTL_ERROR);

            auto* entries = Xtl_NewStringObj("", 0);
            if (!entries) return XTL_ERROR;
            const auto length = std::min(history_.size(), static_cast<std::size_t>(limit));
            int status = XTL_OK;
            for (std::size_t i = history_.size() - length; i < history_.size(); ++i) {
                const auto& script = history_[i];
                auto* entry = Xtl_NewStringObj(script.data(), static_cast<int>(script.size()));
                status = entry ? Xtl_ListObjAppendElement(ip, entries, entry) : XTL_ERROR;
                if (entry) Xtl_DecrRefCount(entry);
                if (status != XTL_OK) break;
            }
            if (status == XTL_OK) Xtl_SetObjResult(ip, entries);
            Xtl_DecrRefCount(entries);
            return status;
        });
        bind("@panel", [this](auto* ip, int count, auto args) {
            const auto mode = count == 2 ? text(args[1]) : Text{"toggle"};
            if (count > 2 || (mode != "show" && mode != "hide" && mode != "toggle"))
                return result(ip, "usage: @panel ?show|hide|toggle?", XTL_ERROR);
            panel_visible = mode == "toggle" ? !panel_visible : mode == "show";
            return result(ip, {});
        });
        bind("@tab", [this](auto* ip, int count, auto args) {
            if (count != 2 || !valid_name(text(args[1]))) return result(ip, "usage: @tab name", XTL_ERROR);
            return queue(ip, Action::tab, std::string(text(args[1])));
        });
        bind("@split", [this](auto* ip, int count, auto) {
            return count == 1 ? queue(ip, Action::split) : result(ip, "usage: @split", XTL_ERROR);
        });
        bind("@next", [this](auto* ip, int count, auto) {
            return count == 1 ? queue(ip, Action::next) : result(ip, "usage: @next", XTL_ERROR);
        });
        bind("@quit", [this](auto* ip, int count, auto) {
            return count == 1 ? queue(ip, Action::quit) : result(ip, "usage: @quit", XTL_ERROR);
        });
        bind("::xtlsh::directive", [this](auto* ip, int count, auto args) { return directive(ip, count, args); });
        bind("::xtlsh::complete", [this](auto* ip, int count, auto args) {
            if (count < 2) return result(ip, "usage: ::xtlsh::complete candidate ?candidate ...?", XTL_ERROR);
            for (int i = 1; i < count; ++i) {
                const auto word = text(args[i]);
                if (word.empty() || word.size() > 256 || !std::all_of(word.begin(), word.end(), completion_byte))
                    return result(ip, "completion candidates must be plain command words", XTL_ERROR);
            }
            for (int i = 1; i < count; ++i) custom_words_.emplace(text(args[i]));
            return result(ip, {});
        });
        bind("::xtlsh::indent", [this](auto* ip, int count, auto args) {
            long width;
            if (count != 2 || Xtl_GetIntFromObj(ip, args[1], &width) != XTL_OK || width < 0 || width > 8)
                return result(ip, "usage: ::xtlsh::indent columns (0-8)", XTL_ERROR);
            indent_ = static_cast<unsigned>(width);
            return result(ip, {});
        });
        bind("::xtlsh::theme", [this](auto* ip, int count, auto args) {
            if (count != 2 || !valid_name(text(args[1])))
                return result(ip, "usage: ::xtlsh::theme name", XTL_ERROR);
            if (directory_.empty()) return result(ip, "configuration directory unavailable", XTL_ERROR);
            const auto path = directory_ / "themes" / (std::string(text(args[1])) + ".conf");
            if (!fs::is_regular_file(path)) return result(ip, "no such theme: " + path.string(), XTL_ERROR);
            palette = theme::load(path);
            return result(ip, {});
        });
        bind("::xtlsh::panel", [this](auto* ip, int count, auto args) {
            if (count != 3 || text(args[1]).size() > 256 || text(args[2]).size() > max_output)
                return result(ip, "usage: ::xtlsh::panel title text", XTL_ERROR);
            panel_title_ = plain_output(text(args[1]));
            panel_.set_source(ttyutils::pager::Source::stream(plain_output(text(args[2]))));
            panel_.follow(false);
            panel_visible = true;
            return result(ip, {});
        });
    }

    int directive(Xtl_Interp* ip, int count, Xtl_Obj* const* args) {
        Tcl_Size length;
        Tcl_Obj** elements;
        if (count != 3 || !valid_name(text(args[1])) ||
            Tcl_ListObjGetElements(ip, args[2], &length, &elements) != TCL_OK || length < 1)
            return result(ip, "usage: ::xtlsh::directive name commandPrefix", XTL_ERROR);
        const auto name = "@" + std::string(text(args[1]));
        static constexpr Text reserved[] = {
            "@help", "@clear", "@find", "@follow", "@history", "@panel",
            "@tab", "@split", "@next", "@quit"
        };
        if (std::find(std::begin(reserved), std::end(reserved), name) != std::end(reserved))
            return result(ip, "cannot replace a built-in shell directive", XTL_ERROR);
        Words prefix;
        prefix.reserve(static_cast<std::size_t>(length));
        for (Tcl_Size i = 0; i < length; ++i) prefix.emplace_back(text(elements[i]));
        bind(name, [prefix = std::move(prefix)](auto* target, int argc, auto argv) {
            std::vector<Xtl_Obj*> objects;
            objects.reserve(prefix.size() + argc - 1);
            struct Release {
                std::vector<Xtl_Obj*>& objects;
                ~Release() { for (auto* object : objects) Xtl_DecrRefCount(object); }
            } refs{objects};
            for (const auto& word : prefix) {
                auto* item = Xtl_NewStringObj(word.c_str(), static_cast<int>(word.size()));
                if (!item) return result(target, "cannot allocate directive argument", XTL_ERROR);
                objects.push_back(item);
            }
            // Borrowed Tcl arguments stay live through the callback.
            for (int i = 1; i < argc; ++i) {
                Xtl_IncrRefCount(argv[i]);
                objects.push_back(argv[i]);
            }
            return Tcl_EvalObjv(target, static_cast<Tcl_Size>(objects.size()), objects.data(), 0);
        });
        return result(ip, {});
    }

    template<class Script>
    Evaluation capture(Script evaluate) {
        Capture capture;
        const int code = evaluate();
        const auto value = text(Xtl_GetObjResult(ip_.get()));
        auto display = std::string(value.substr(0, max_output));
        if (value.size() > max_output) display += "\n[result truncated]";
        return {code, capture.finish(), std::move(display)};
    }

    void source(const fs::path& path) {
        auto evaluation = capture([&] { return Tcl_EvalFile(ip_.get(), path.c_str()); });
        if (evaluation.status != XTL_OK) evaluation.value = path.string() + ": " + evaluation.value;
        else evaluation.value.clear();
        show(evaluation);
    }

    void read_config() {
        loading_ = true;
        std::error_code error;
        std::vector<fs::path> paths;
        const auto extensions = directory_ / "extensions";
        for (fs::directory_iterator it(extensions, error), end; !error && it != end; it.increment(error)) {
            std::error_code type_error;
            if (it->path().extension() == ".xcl" && it->is_regular_file(type_error))
                paths.push_back(it->path());
        }
        if (error && error != std::errc::no_such_file_or_directory)
            append(extensions.string() + ": " + error.message() + "\n");
        std::sort(paths.begin(), paths.end());
        for (const auto& path : paths) source(path);
        const auto config = directory_ / "Config.xcl";
        if (fs::is_regular_file(config, error)) source(config);
        else if (error && error != std::errc::no_such_file_or_directory)
            append(config.string() + ": " + error.message() + "\n");
        loading_ = false;
    }

    ttyutils::textcur::Position cursor() {
        return editor_.cursor().cursors().front().position();
    }

    std::size_t byte_cursor() {
        return textbuf::LineIndex(script()).offset(cursor(), script());
    }

    void recall(bool older) {
        if (older && history_pos_ < history_.size()) {
            if (history_pos_ == 0) draft_ = script();
            ++history_pos_;
        } else if (!older && history_pos_ != 0) --history_pos_;
        else return;
        editor_.set_text(history_pos_ == 0 ? draft_ : history_[history_.size() - history_pos_]);
        editor_.jump(textbuf::LineIndex(script()).position(script().size(), script()));
    }

    void dedent(char closing) {
        const auto snapshot = script();
        const auto at = byte_cursor();
        const auto previous = snapshot.substr(0, at).find_last_of('\n');
        if (previous == Text::npos || at == previous + 1 ||
            snapshot.substr(previous + 1, at - previous - 1).find_first_not_of(' ') != Text::npos ||
            Syntax(snapshot.substr(0, at)).innermost != closing) return;
        const auto pos = cursor();
        auto selected = editor_.cursor().cursors().front();
        selected.set_position({pos.line, pos.col - std::min(pos.col, static_cast<std::size_t>(indent_))});
        selected.set_position(pos, true);
        editor_.cursor().restore({selected});
    }

    Words names(const char* type, Text prefix) {
        Words names;
        auto* ip = ip_.get();
        if (!info_.isNativeObjectProc || !info_.objProc || Tcl_InterpDeleted(ip)) return names;
        const auto pattern = std::string(prefix) + '*';
        struct Call {
            Xtl_Interp* ip;
            Tcl_InterpState state;
            std::array<Xtl_Obj*, 3> argv;
            ~Call() {
                for (auto* object : argv) Xtl_DecrRefCount(object);
                if (state) Tcl_RestoreInterpState(ip, state);
            }
        } call{ip, Tcl_SaveInterpState(ip, XTL_OK),
               {Xtl_NewStringObj("info", -1), Xtl_NewStringObj(type, -1), Xtl_NewStringObj(pattern.c_str(), -1)}};
        // Use the original built-in so pressing Tab never evaluates a
        // user-defined replacement for `info`.
        if (!call.state || std::find(call.argv.begin(), call.argv.end(), nullptr) != call.argv.end() ||
            info_.objProc(info_.objClientData, ip, call.argv.size(), call.argv.data()) != XTL_OK) return names;
        Tcl_Size length;
        Tcl_Obj** elements;
        if (Tcl_ListObjGetElements(ip, Xtl_GetObjResult(ip), &length, &elements) != TCL_OK) return names;
        for (Tcl_Size i = 0; i < length; ++i) {
            const auto candidate = text(elements[i]);
            if (candidate.starts_with(prefix) && std::all_of(candidate.begin(), candidate.end(), completion_byte))
                names.emplace_back(candidate);
        }
        return names;
    }

    void complete() {
        const auto snapshot = script();
        const auto at = byte_cursor();
        auto prefix = snapshot.substr(0, at);
        auto line = prefix.substr(prefix.find_last_of('\n') == Text::npos ? 0 : prefix.find_last_of('\n') + 1);
        suggestions_.clear();
        if (line.find_first_not_of(" \t") == Text::npos) {
            editor_.handle(input::Paste{std::string(indent_, ' ')});
            return;
        }
        const Syntax syntax(prefix);
        auto start = at;
        while (start && completion_byte(prefix[start - 1])) --start;
        const bool variable = (start && prefix[start - 1] == '$' && syntax.roles[start - 1] == Token::variable) ||
                              (start >= 2 && prefix.substr(start - 2, 2) == "${" &&
                               syntax.roles[start - 2] == Token::variable);
        auto token = prefix.substr(start);
        if (!token.empty() && syntax.roles[start] == Token::comment) return;
        std::vector<completion::Candidate> choices;
        const auto add = [&](Text candidate) {
            if (candidate.starts_with(token)) choices.push_back({std::string(candidate)});
        };
        bool filenames = false;
        if (variable) {
            for (const auto& var : names("vars", token)) add(var);
        } else if (!token.empty() && syntax.roles[start] == Token::command) {
            for (const auto& name : names("commands", token)) add(name);
            for (const auto& name : custom_words_) add(name);
        } else {
            line.remove_prefix(std::min(line.find_first_not_of(" \t"), line.size()));
            if (line.starts_with("source ") || line.starts_with("::source ")) {
                token = line.substr(line.find(' ') + 1);
                if (token.find_first_of(" \t\r\n\\\"{}[]$;") != Text::npos) return;
                completion::FilenameSource files;
                for (auto& choice : files.complete(token))
                    if (choice.text.find_first_of(" \t\r\n\\\"{}[]$;") == Text::npos) choices.push_back(std::move(choice));
                filenames = true;
            }
        }
        std::sort(choices.begin(), choices.end(), [](const auto& a, const auto& b) { return a.text < b.text; });
        const auto last = std::unique(choices.begin(), choices.end(),
                                      [](const auto& a, const auto& b) { return a.text == b.text; });
        choices.erase(last, choices.end());
        const auto common = completion::Engine::common_prefix(choices);
        if (common.size() > token.size()) {
            auto end = at;
            if (!filenames && choices.size() == 1)
                while (end < snapshot.size() && completion_byte(snapshot[end])) ++end;
            if (end != at) {
                const textbuf::LineIndex index(snapshot);
                auto selection = editor_.cursor().cursors().front();
                selection.set_position(index.position(at, snapshot));
                selection.set_position(index.position(end, snapshot), true);
                editor_.cursor().restore({selection});
            }
            editor_.handle(input::Paste{common.substr(token.size())});
        }
        if (choices.size() > 1)
            for (std::size_t i = 0; i < std::min(choices.size(), std::size_t{8}); ++i)
                suggestions_ += (i ? "  " : "Tab: ") + choices[i].text;
    }

    void paint_editor(ui::Canvas& canvas, ui::Rect area, bool active, const theme::Theme& colors) {
        const auto snapshot = script();
        const textbuf::LineIndex index(snapshot);
        const auto at = cursor();
        const auto cursor_byte = index.offset(at, snapshot);
        const auto selection = editor_.cursor().cursors().front().selection();
        const auto select_start = index.offset(selection.begin(), snapshot);
        const auto select_end = index.offset(selection.end(), snapshot);
        const Syntax syntax(snapshot);
        std::size_t bracket = Syntax::none;
        if (cursor_byte < snapshot.size() && syntax.roles[cursor_byte] == Token::bracket)
            bracket = cursor_byte;
        else if (cursor_byte && syntax.roles[cursor_byte - 1] == Token::bracket)
            bracket = cursor_byte - 1;
        const auto partner = bracket == Syntax::none ? bracket : syntax.pairs[bracket];
        const auto first = at.line >= static_cast<std::size_t>(area.height) ? at.line - area.height + 1 : 0;
        const int margin = area.width >= 4 ? 2 : 0;
        const int available = area.width - margin;
        static constexpr Text roles[] = {"", "command", "comment", "string", "variable", "number", "bracket", "escape"};
        std::array<theme::Style, static_cast<std::size_t>(Token::count)> styles;
        for (std::size_t i = 0; i < styles.size(); ++i) styles[i] = colors.role(roles[i]);
        for (std::size_t row = first; row < index.lines() && row - first < static_cast<unsigned>(area.height); ++row) {
            const auto line = index.line(row, snapshot);
            const auto offset = index.offset({row, 0}, snapshot);
            const int y = area.y + static_cast<int>(row - first);
            if (margin) canvas.text(area.x, y, row == 0 ? "% " : "> ", colors.role("prompt"));
            const auto glyph = [&](std::size_t begin, std::size_t end) -> Text {
                return line[begin] == '\t' ? Text("    ") : line.substr(begin, end - begin);
            };
            int left = 0;
            if (row == at.line) {
                int cells = 0;
                for (std::size_t i = 0; offset + i < cursor_byte && i < line.size();) {
                    const auto end = ttytk::grapheme::next_break(line, i);
                    cells += ui::cell_width(glyph(i, end));
                    i = end;
                }
                left = std::max(0, cells - available + 1);
            }
            int column = 0;
            int run_start = 0;
            std::string run;
            theme::Style run_style;
            const auto flush = [&] {
                if (!run.empty()) canvas.text(area.x + margin + run_start - left, y, run, run_style);
                run.clear();
            };
            for (std::size_t i = 0; i < line.size() && column - left < available;) {
                const auto end = ttytk::grapheme::next_break(line, i);
                const auto displayed = glyph(i, end);
                const auto width = ui::cell_width(displayed);
                const auto byte = offset + i;
                if (column >= left && column - left + width <= available) {
                    auto style = styles[static_cast<std::size_t>(syntax.roles[byte])];
                    if (byte == bracket || (partner != Syntax::none && byte == partner)) {
                        style.attributes |= 1U << 3; // underline
                        if (partner == Syntax::none) style.foreground = ttytk::color::Rgb{255, 96, 96};
                    }
                    if (active && (byte == cursor_byte || (byte >= select_start && byte < select_end)))
                        style.attributes |= 1U << 6; // reverse
                    if (run.empty() || run_style != style) {
                        flush();
                        run_start = column;
                        run_style = style;
                    }
                    run += displayed;
                }
                column += width;
                i = end;
            }
            flush();
            if (active && row == at.line && cursor_byte == offset + line.size() && column - left < available)
                canvas.text(area.x + margin + column - left, y, " ", {{}, {}, 1U << 6});
        }
    }

    const fs::path& directory_;
    bool interactive_;
    bool loading_{};
    unsigned indent_{2};
    ui::TextArea editor_;
    ttyutils::logview::LogView output_;
    ttyutils::pager::Pager panel_;
    std::string panel_title_{"Help"};
    std::string transcript_;
    std::size_t horizontal_{};
    Words history_;
    std::size_t history_pos_{};
    std::string draft_;
    std::string suggestions_;
    std::set<std::string> custom_words_;
    Tcl_CmdInfo info_{};
    // Destroy the interpreter before the Pane state used by its callbacks.
    std::unique_ptr<Xtl_Interp, DeleteInterpreter> ip_;
};

class Shell : public ui::Widget {
public:
    Shell(ttyutils::app::App& app, const char* argv0, const char* listen_path, bool interactive, bool no_config)
        : app_(app), argv0_(argv0), directory_(config_directory()),
          interactive_(interactive), load_config_(!no_config) {
        workspaces_.reserve(8);
        open_tab("main");
        if (listen_path) {
            ipc_ = std::make_unique<IpcServer>(app_.loop(), listen_path, [this](Text script) {
                return remote(script);
            });
        }
    }

    [[nodiscard]] Text startup_output() { return pane().output(); }

    void service_events() {
        if (quit_pending_ && !ipc_->writing()) {
            app_.quit();
            return;
        }
        // Xtl queues events per thread, not per interpreter. Keep evaluation
        // on this thread and label output that can originate from any pane.
        Capture capture;
        for (int i = 0; i < 4 && Tcl_DoOneEvent(TCL_DONT_WAIT); ++i) {}
        const auto output = capture.finish();
        if (!output.empty()) {
            auto& active = pane();
            active.append("[Tcl events]\n");
            active.append(output);
            if (!interactive_) {
                (void)std::fwrite(output.data(), 1, output.size(), stderr);
                std::fflush(stderr);
            }
            invalidate(rect());
        }
        // A scheduled script may have queued a layout action. Collect the
        // requests before any action can add a workspace or change focus.
        struct Scheduled { Request request; std::size_t tab; std::size_t pane; };
        std::vector<Scheduled> requests;
        for (std::size_t i = 0; i < workspaces_.size(); ++i)
            for (std::size_t j = 0; j < workspaces_[i].panes.size(); ++j)
                if (auto request = std::exchange(workspaces_[i].panes[j]->request, {}))
                    requests.push_back({std::move(*request), i, j});
        for (const auto& scheduled : requests) {
            (void)perform(scheduled.request, scheduled.tab, scheduled.pane);
            invalidate(rect());
        }
    }

    bool handle(const input::Event& event) override {
        if (const auto* key = std::get_if<input::Key>(&event); key && key->event_type != 3) {
            const auto cp = key->codepoint;
            const bool ctrl = (key->modifiers & 4) != 0;
            const bool shift = (key->modifiers & 1) != 0;
            if (cp == '\r' || cp == '\n') {
                if (key->modifiers & 3) pane().newline();
                else submit();
                invalidate(rect());
                return true;
            }
            if (ctrl && (cp == 'c' || cp == 'd' || cp == 'l')) {
                if (cp == 'd' && pane().script().empty()) app_.quit();
                else if (cp == 'c') pane().clear_editor();
                else if (cp == 'd') pane().edit(input::Key{57349});
                invalidate(rect());
                return true;
            }
            if (cp == 57364) pane().panel_visible = !pane().panel_visible; // F1
            else if (cp == 57365) perform({Action::split, {}}, current_, workspaces_[current_].active); // F2
            else if (cp == 57366) perform({Action::next, {}}, current_, workspaces_[current_].active);  // F3
            else if (cp == 57367) current_ = (current_ + 1) % workspaces_.size(); // F4
            else if (cp == 57370) pane().follow();                       // F7
            else if (cp == 57354 || cp == 57355) pane().page(cp == 57355, shift);
            else if ((cp == 57350 || cp == 57351) && key->modifiers == 2)
                pane().pan_output(cp == 57351);
            else if (!pane().edit(event)) return false;
        } else if (!pane().edit(event)) return false;
        invalidate(rect());
        return true;
    }

    void paint(ui::Canvas& canvas) override {
        const auto bounds = rect();
        if (bounds.empty()) return;
        const auto& palette = pane().palette;
        const auto chrome = palette.role("chrome");
        const auto& workspace = workspaces_[current_];
        std::string tabs = workspace.session->name();
        for (std::size_t step = 1; step < workspaces_.size(); ++step) {
            const auto i = (current_ + step) % workspaces_.size();
            tabs += " | " + workspaces_[i].session->name();
        }
        canvas.text(bounds.x, bounds.y, ui::fit_text("xtlsh [ " + tabs + " ]", bounds.width), chrome);
        const int status_row = bounds.height > 4 ? 1 : 0;
        ui::Rect content{bounds.x, bounds.y + 1, bounds.width, bounds.height - 1 - status_row};
        const int side = pane().panel_visible && content.width >= 60 ? std::min(content.width / 3, 42) : 0;
        if (side) {
            content.width -= side + 1;
            pane().paint_panel(canvas, {content.x + content.width + 1, content.y, side, content.height}, palette);
        }
        const auto& labels = workspace.session->window(0).panes();
        if (workspace.panes.size() == 2 && content.width >= 50) {
            const auto left = (content.width - 1) / 2;
            workspace.panes[0]->paint(canvas, {content.x, content.y, left, content.height},
                                      workspace.active == 0, labels[0].command(), workspace.panes[0]->palette);
            for (int y = content.y; y < content.y + content.height; ++y)
                canvas.text(content.x + left, y, "|", chrome);
            workspace.panes[1]->paint(canvas, {content.x + left + 1, content.y, content.width - left - 1, content.height},
                                      workspace.active == 1, labels[1].command(), workspace.panes[1]->palette);
        } else if (!side && pane().panel_visible && content.height >= 8) {
            const int below = std::min(5, content.height / 3);
            content.height -= below;
            pane().paint_panel(canvas, {content.x, content.y + content.height, content.width, below}, palette);
            pane().paint(canvas, content, true, labels[workspace.active].command(), palette);
        } else {
            pane().paint(canvas, content, true, labels[workspace.active].command(), palette);
        }
        if (status_row) {
            status_.set_rect({bounds.x, bounds.y + bounds.height - 1, bounds.width, 1});
            status_.left({{" F1 Panel  F2 Split  F3 Pane  F4 Tab ", chrome, 1}});
            status_.right({{ipc_ ? " IPC " : " Ctrl+D Quit ", chrome, 0}});
            status_.paint(canvas);
        }
    }

private:
    struct Workspace {
        mux::Session* session;
        std::vector<std::unique_ptr<Pane>> panes;
        std::size_t active{};
    };

    Pane& pane() {
        auto& current = workspaces_[current_];
        return *current.panes[current.active];
    }

    std::unique_ptr<Pane> make_pane() {
        return std::make_unique<Pane>(argv0_, interactive_, directory_, load_config_);
    }

    void open_tab(const std::string& name) {
        for (std::size_t i = 0; i < workspaces_.size(); ++i) {
            if (workspaces_[i].session->name() != name) continue;
            current_ = i;
            return;
        }
        if (workspaces_.size() == 8) throw std::runtime_error("tab limit reached (8)");
        Workspace workspace{nullptr, {}};
        workspace.panes.reserve(2);
        workspace.panes.push_back(make_pane());
        workspace.session = &mux_.create(name);
        workspace.session->window(0).add(mux::Pane{"Pane 1"});
        workspaces_.push_back(std::move(workspace));
        current_ = workspaces_.size() - 1;
    }

    Evaluation perform(const Request& request, std::size_t tab, std::size_t index) {
        auto& current = workspaces_[tab];
        auto& origin = *current.panes[index];
        try {
            switch (request.action) {
            case Action::tab:
                open_tab(request.name);
                break;
            case Action::split:
                if (current.panes.size() == 1) {
                    auto next = make_pane();
                    current.session->window(0).split(mux::Pane{"Pane 2"});
                    current.panes.push_back(std::move(next));
                    current.active = 1;
                } else {
                    origin.show({XTL_ERROR, {}, "a tab supports two panes"});
                    return {XTL_ERROR, {}, "a tab supports two panes"};
                }
                break;
            case Action::next:
                current.active = (index + 1) % current.panes.size();
                break;
            case Action::quit:
                app_.quit();
                break;
            }
            return {XTL_OK, {}, {}};
        } catch (const std::exception& error) {
            origin.show({XTL_ERROR, {}, error.what()});
            return {XTL_ERROR, {}, error.what()};
        }
    }

    void submit() {
        auto& active = pane();
        std::string script(active.script());
        if (script.empty()) return;
        if (!Tcl_CommandComplete((script + '\n').c_str())) {
            active.newline();
            return;
        }
        active.clear_editor();
        if (script.find_first_not_of(" \n\r\t") == std::string::npos) return;
        active.append("% " + script + "\n");
        active.record(script);
        (void)evaluate(active, script);
    }

    Evaluation evaluate(Pane& active, Text script, bool remote = false) {
        auto evaluation = active.evaluate(script);
        active.show(evaluation);
        auto request = std::exchange(active.request, {});
        if (request && evaluation.status == XTL_OK) {
            if (remote && request->action == Action::quit) {
                quit_pending_ = true;
                return evaluation;
            }
            auto action = perform(*request, current_, workspaces_[current_].active);
            if (action.status != XTL_OK) {
                evaluation.status = action.status;
                evaluation.value = std::move(action.value);
            }
        }
        return evaluation;
    }

    std::string remote(Text script) {
        if (quit_pending_) return std::string("\1\0\0\0\0", 5) + "shell is shutting down";
        auto& active = pane();
        if (interactive_) active.append("[IPC]\n");
        const auto evaluated = evaluate(active, script, true);
        invalidate(rect());
        return std::string(1, evaluated.status == XTL_OK ? '\0' : '\1') +
               length_bytes(evaluated.output.size()) + evaluated.output + evaluated.value;
    }

    ttyutils::app::App& app_;
    const char* argv0_;
    fs::path directory_;
    bool interactive_;
    bool load_config_;
    mux::Server mux_;
    std::vector<Workspace> workspaces_;
    std::size_t current_{};
    ui::StatusBar status_;
    std::unique_ptr<IpcServer> ipc_;
    bool quit_pending_{};
};

volatile std::sig_atomic_t exit_signal = 0;

class ExitSignals {
public:
    ExitSignals() {
        exit_signal = 0;
        struct sigaction action {};
        action.sa_handler = [](int signal) { exit_signal = signal; };
        sigemptyset(&action.sa_mask);
        while (installed_ < signals_.size()) {
            const auto index = installed_;
            if (sigaction(signals_[index], &action, &previous_[index]) < 0) {
                restore();
                throw std::runtime_error("could not register terminal signal handlers");
            }
            ++installed_;
        }
    }

    ~ExitSignals() { restore(); }
    ExitSignals(const ExitSignals&) = delete;
    ExitSignals& operator=(const ExitSignals&) = delete;

private:
    void restore() noexcept {
        while (installed_ > 0) {
            --installed_;
            (void)sigaction(signals_[installed_], &previous_[installed_], nullptr);
        }
    }

    static constexpr std::array signals_{SIGINT, SIGTERM, SIGHUP, SIGQUIT};
    std::array<struct sigaction, signals_.size()> previous_{};
    std::size_t installed_{};
};

} // namespace xtlsh

extern "C" int xtlsh_run_tty(const char* argv0, const char* listen_path, int serve, int no_config) {
    using namespace xtlsh;
    try {
        ExitSignals signals;
        ttyutils::app::App app({.raw_input = false, .input_fd = -1,
                                .output_fd = serve ? -1 : STDOUT_FILENO});
        auto shell = std::make_unique<Shell>(app, argv0, listen_path, !serve, no_config);
        if (serve) {
            const auto startup = shell->startup_output();
            (void)std::fwrite(startup.data(), 1, startup.size(), stderr);
        }
        auto* active_shell = shell.get();
        app.set_root(std::move(shell));
        auto timer = app.loop().every(50ms, [&] {
            if (exit_signal) app.quit(128 + exit_signal);
            else active_shell->service_events();
        });
        std::optional<TerminalInput> keyboard;
        if (!serve) keyboard.emplace(app, max_script);
        const int status = app.run();
        timer.cancel();
        return status;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "xtlsh: %s\n", error.what());
        return 1;
    }
}

extern "C" int xtlsh_send(const char* path, const char* script) {
    using namespace xtlsh;
    try {
        if (Text(script).size() > max_script) throw std::runtime_error("script exceeds 256 KiB");
        auto channel = ipc::connect(socket_path(path).string());
        if (!channel) throw std::runtime_error(channel.error().message);
        const auto fd = channel.value().native_fd();
        if (!same_user(fd)) throw std::runtime_error("unexpected IPC peer owner");
        const struct timeval timeout {10, 0};
        if (setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)) < 0 ||
            setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout)) < 0)
            throw std::runtime_error("cannot set IPC client timeouts");
        const auto sent = channel.value().send({script});
        if (!sent) throw std::runtime_error(sent.error().message);
        const auto received = channel.value().receive();
        if (!received) throw std::runtime_error(received.error().message);
        const auto response = Text(received.value().payload);
        if (response.size() < 5 || (response.front() != '\0' && response.front() != '\1'))
            throw std::runtime_error("invalid IPC reply");
        const auto printed = read_length(response.substr(1));
        if (printed > response.size() - 5) throw std::runtime_error("invalid IPC output length");
        if (printed) (void)std::fwrite(response.data() + 5, 1, printed, stdout);
        const auto value = response.substr(5 + printed);
        const bool ok = response.front() == '\0';
        auto* stream = ok ? stdout : stderr;
        if (!value.empty()) {
            if (ok && printed && response[4 + printed] != '\n') std::fputc('\n', stream);
            (void)std::fwrite(value.data(), 1, value.size(), stream);
            std::fputc('\n', stream);
        }
        return ok ? 0 : 1;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "xtlsh IPC: %s\n", error.what());
        return 1;
    }
}
