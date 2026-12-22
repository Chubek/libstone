#include "repl.h"
#include "../include/quotex/quotex.h"
#include <domrl/domrl.h>

#include <algorithm>
#include <cctype>
#include <cstring>
#include <iostream>
#include <string_view>
#include <utility>

namespace quotex {

namespace {
static const char* const k_command_words[] = {
    "\\help", "\\quit", "\\exit",
    "\\begin", "\\end", "\\section", "\\subsection", "\\chapter",
    "\\textbf", "\\textit", "\\emph", "\\underline",
    "\\usepackage", "\\documentclass", "\\item", "\\itemize",
    "\\enumerate", "\\frac", "\\sqrt", "\\color", nullptr
};

static bool starts_with(std::string_view text, std::string_view prefix) {
    return text.size() >= prefix.size() &&
           std::equal(prefix.begin(), prefix.end(), text.begin());
}

static void tex_completer(drl_session*, const drl_completion_ctx* context,
                          drl_completions* completions, void*) {
    std::string_view prefix(context->word, context->word_len);
    if (prefix.empty()) return;
    for (const char* const* word = k_command_words; *word; ++word) {
        std::string_view candidate(*word);
        if (starts_with(candidate, prefix)) {
            drl_completions_add(completions, *word, *word, "TeX command");
        }
    }
}

static void add_span(drl_span* spans, size_t* count, size_t maximum,
                     size_t start, size_t end, const char* style) {
    if (*count < maximum) spans[(*count)++] = {start, end, style};
}

static void tex_highlighter(drl_session*, const char* text, size_t length,
                            drl_span* spans, size_t* count, size_t maximum, void*) {
    *count = 0;
    size_t i = 0;
    while (i < length) {
        if (text[i] == '%') {
            size_t end = i;
            while (end < length && text[end] != '\n') ++end;
            add_span(spans, count, maximum, i, end, "comment");
            i = end;
            continue;
        }
        if (text[i] == '\\') {
            size_t end = i + 1;
            while (end < length &&
                   (std::isalpha(static_cast<unsigned char>(text[end])) || text[end] == '@')) {
                ++end;
            }
            add_span(spans, count, maximum, i, end, "command");
            i = end;
            continue;
        }
        if (text[i] == '{' || text[i] == '}') {
            add_span(spans, count, maximum, i, i + 1, "bracket");
            ++i;
            continue;
        }
        if (text[i] == '$') {
            add_span(spans, count, maximum, i, i + 1, "math");
            ++i;
            continue;
        }
        ++i;
    }
}
}

struct REPL::Impl {
    Engine& engine;
    std::string prompt = "quotex> ";
    bool syntax_highlighting = true;
    bool history_enabled = true;
    bool completion_enabled = true;
    std::string history_file;
};

REPL::REPL(Engine& engine)
    : impl_(std::make_unique<Impl>(Impl{engine})) {}
REPL::~REPL() = default;

void REPL::run() {
    drl_config config;
    drl_session* editor = nullptr;
    drl_config_init(&config);
    config.history_max = 512;
    if (!impl_->syntax_highlighting) config.flags |= DRL_F_NO_COLOR;
    if (drl_session_new(&editor, &config) != DRL_OK) {
        std::fprintf(stderr, "quotex: could not initialize DomRL\n");
        return;
    }
    drl_set_word_break_chars(editor, " \t\r\n{}[]$%&");
    if (impl_->syntax_highlighting) drl_highlighter_set(editor, tex_highlighter, nullptr);
    if (impl_->completion_enabled) drl_completer_add(editor, "tex", 10, tex_completer, nullptr);
    const drl_style command = {DRL_COLOR_ANSI(14), DRL_COLOR_DEFAULT, 0};
    const drl_style comment = {DRL_COLOR_ANSI(8), DRL_COLOR_DEFAULT, DRL_ATTR_ITALIC};
    const drl_style bracket = {DRL_COLOR_ANSI(13), DRL_COLOR_DEFAULT, 0};
    const drl_style math = {DRL_COLOR_ANSI(11), DRL_COLOR_DEFAULT, 0};
    drl_theme_set_style(editor, "command", &command);
    drl_theme_set_style(editor, "comment", &comment);
    drl_theme_set_style(editor, "bracket", &bracket);
    drl_theme_set_style(editor, "math", &math);
    if (impl_->history_enabled) {
        drl_history_load(editor, impl_->history_file.empty() ? ".quotex_history" : impl_->history_file.c_str());
    }

    const std::string history_path = impl_->history_file.empty() ? ".quotex_history" : impl_->history_file;

    char* raw = nullptr;
    while (drl_session_read(editor, impl_->prompt.c_str(), &raw) == DRL_OK && raw != nullptr) {
        const std::string line(raw);
        drl_free(raw);
        raw = nullptr;
        if (std::strcmp(line.c_str(), "\\quit") == 0 || std::strcmp(line.c_str(), "\\exit") == 0) {
            break;
        }
        if (std::strcmp(line.c_str(), "\\help") == 0) {
            std::cout << "QuoTeX REPL: enter TeX source, \\quit to exit.\n";
        } else if (line[0] != '\0') {
            impl_->engine.compile_string(line.c_str());
            if (impl_->history_enabled) drl_history_add(editor, line.c_str());
        }
    }
    if (impl_->history_enabled) {
        drl_history_save(editor, history_path.c_str());
    }
    drl_session_free(editor);
}

void REPL::set_prompt(const std::string& prompt) { impl_->prompt = prompt; }
void REPL::enable_syntax_highlighting(bool enable) { impl_->syntax_highlighting = enable; }
void REPL::enable_history(bool enable) { impl_->history_enabled = enable; }
void REPL::enable_completion(bool enable) { impl_->completion_enabled = enable; }
void REPL::set_history_file(const std::string& path) { impl_->history_file = path; }

} // namespace quotex
