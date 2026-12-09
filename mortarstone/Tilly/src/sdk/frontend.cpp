/* frontend.cpp - source bytes to an immutable form forest.
 *
 * The generated scannerless GLR parser (build/TillyParser.c, grammar in
 * Tilly.g) produces a tilly_ast_program_t.  This translation unit copies that
 * arena-backed tree into the internal tilly_form structures, which own their
 * strings and children, and exposes the frozen C accessors declared in
 * TillyFrontend.h.
 *
 * Ownership: a parse replaces the frontend's entire forest.  Every borrowed
 * string and pointer handed out by the accessors points into the current
 * forest and stays valid until the next parse or tilly_frontend_destroy().
 */
#include "internal.hpp"
#include "tilly/TillyFrontend.h"

extern "C" {
#include "TillyAST.h"
}

#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <new>
#include <string>
#include <string_view>
#include <vector>

/* Generated entry point (Tilly.g).  The AST header is a C header without
 * extern "C" guards, so it is included in a linkage block above; the parser
 * prototype must match that block. */
extern "C" tilly_ast_program_t tilly_parse(const char *text,
                                           tilly_ast_arena *owner,
                                           size_t *offset);

namespace {

constexpr size_t kMaxFormDepth = 1024;

tilly_string_t slice(const std::string &text) {
    if (text.empty())
        return tilly_string_t{nullptr, 0};
    return tilly_string_t{text.data(), text.size()};
}

tilly_span_t span_at(size_t offset) {
    tilly_span_t span{};
    uint32_t value = offset > 0xffffffffu ? 0xffffffffu
                                          : static_cast<uint32_t>(offset);
    span.begin = value;
    span.end = value;
    return span;
}

void emit(tilly_diagnostics_t *diagnostics, const char *code, size_t offset,
          const std::string &message) {
    if (!diagnostics)
        return;
    tilly_diagnostics_error(diagnostics, code, span_at(offset), "%s",
                            message.c_str());
}

/* AST string payloads are arena backed and only meaningful during the
 * translation.  A NULL or zero length slice becomes the empty string, which
 * the accessors expose as {NULL, 0}. */
std::string ast_text(tilly_ast_string_t text) {
    if (!text.data || text.length == 0)
        return std::string();
    return std::string(text.data, text.length);
}

struct TranslateState {
    bool too_deep = false;
};

std::unique_ptr<tilly_form> translate_form(tilly_ast_form_t node, size_t depth,
                                           TranslateState &state) {
    if (!node)
        return nullptr;
    if (depth > kMaxFormDepth) {
        state.too_deep = true;
        return nullptr;
    }

    auto form = std::make_unique<tilly_form>();
    form->head = node->v.Form.head ? std::string(node->v.Form.head)
                                   : std::string();
    form->arguments = ast_text(node->v.Form.arguments);
    form->payload = ast_text(node->v.Form.payload);
    form->offset = static_cast<size_t>(node->v.Form.offset);

    const size_t child_count = node->v.Form.children.length;
    form->children.reserve(child_count);
    for (size_t index = 0; index < child_count; ++index) {
        std::unique_ptr<tilly_form> child =
            translate_form(node->v.Form.children.items[index], depth + 1, state);
        if (!child)
            return nullptr;
        form->children.push_back(std::move(child));
    }

    form->child_view = std::make_unique<tilly_forms>();
    form->child_view->items.reserve(form->children.size());
    for (const auto &child : form->children)
        form->child_view->items.push_back(child.get());
    return form;
}

void clear_forest(tilly_frontend_t *frontend) {
    frontend->owned.clear();
    frontend->forest.reset();
}

/* Records the source name on the frontend and, when available, makes it the
 * default for diagnostics emitted from this point. */
void remember_source(tilly_frontend_t *frontend, const char *source_name) {
    frontend->source_name =
        source_name ? std::string(source_name) : std::string();
    if (frontend->diagnostics && !frontend->source_name.empty())
        tilly_diagnostics_set_source(frontend->diagnostics,
                                     frontend->source_name.c_str());
}

tilly_status_t parse_impl(tilly_frontend_t *frontend, tilly_string_t source,
                          const char *source_name, const tilly_forms_t **forms) {
    if (!forms)
        return TILLY_INVALID_ARGUMENT;
    *forms = nullptr;
    if (!frontend)
        return TILLY_INVALID_ARGUMENT;
    if (!source.data && source.size != 0)
        return TILLY_INVALID_ARGUMENT;

    /* A parse attempt, successful or not, invalidates the previous forest. */
    clear_forest(frontend);
    remember_source(frontend, source_name);

    const char *bytes = source.data ? source.data : "";
    if (source.size != 0) {
        const void *nul = std::memchr(bytes, '\0', source.size);
        if (nul) {
            size_t offset =
                static_cast<size_t>(static_cast<const char *>(nul) - bytes);
            frontend->error_offset = offset;
            std::string message = "embedded NUL byte at offset " +
                                  std::to_string(offset);
            if (!frontend->source_name.empty())
                message = frontend->source_name + ": " + message;
            emit(frontend->diagnostics, "tilly.frontend.nul", offset, message);
            return TILLY_REJECT;
        }
    }

    /* The scannerless parser wants a NUL terminated buffer; tilly_string_t
     * carries an explicit length, so make an owned copy rather than assuming
     * the caller's slice is terminated. */
    std::string text(bytes, source.size);

    tilly_ast_arena arena;
    tilly_ast_arena_init(&arena);
    size_t offset = 0;
    tilly_ast_program_t program = tilly_parse(text.c_str(), &arena, &offset);
    const int arena_error = static_cast<int>(arena.error);

    if (!program) {
        tilly_ast_arena_destroy(&arena);
        frontend->error_offset = offset;
        if (arena_error == TILLY_AST_OOM) {
            emit(frontend->diagnostics, "tilly.frontend.memory", offset,
                 "out of memory while parsing");
            return TILLY_OUT_OF_MEMORY;
        }
        std::string message =
            "syntax error at byte " + std::to_string(offset);
        if (!frontend->source_name.empty())
            message = frontend->source_name + ": " + message;
        emit(frontend->diagnostics, "tilly.frontend.syntax", offset, message);
        return TILLY_REJECT;
    }

    TranslateState state;
    std::vector<std::unique_ptr<tilly_form>> owned;
    const size_t form_count = program->forms.length;
    owned.reserve(form_count);
    for (size_t index = 0; index < form_count; ++index) {
        std::unique_ptr<tilly_form> form =
            translate_form(program->forms.items[index], 0, state);
        if (!form) {
            tilly_ast_arena_destroy(&arena);
            frontend->error_offset = offset;
            emit(frontend->diagnostics, "tilly.frontend.limit", offset,
                 state.too_deep ? "form nesting is too deep"
                                : "could not translate the parsed program");
            return state.too_deep ? TILLY_LIMIT : TILLY_FAIL;
        }
        owned.push_back(std::move(form));
    }
    tilly_ast_arena_destroy(&arena);

    auto forest = std::make_unique<tilly_forms>();
    forest->source_name = frontend->source_name;
    forest->items.reserve(owned.size());
    for (const auto &form : owned)
        forest->items.push_back(form.get());

    frontend->owned = std::move(owned);
    frontend->forest = std::move(forest);
    frontend->source = std::move(text);
    frontend->error_offset = source.size;
    *forms = frontend->forest.get();
    return TILLY_OK;
}

/* ---------------------------------------------------------------------- */
/* Declaration inspection                                                 */
/* ---------------------------------------------------------------------- */

bool is_argument_separator(char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == ',';
}

std::string_view first_argument_word(std::string_view arguments) {
    size_t index = 0;
    while (index < arguments.size() &&
           is_argument_separator(arguments[index]))
        ++index;
    size_t start = index;
    while (index < arguments.size() &&
           !is_argument_separator(arguments[index]))
        ++index;
    return arguments.substr(start, index - start);
}

/* Finds the token after the first standalone `as` keyword. */
std::string_view argument_alias(std::string_view arguments) {
    size_t index = 0;
    while (index < arguments.size()) {
        while (index < arguments.size() &&
               is_argument_separator(arguments[index]))
            ++index;
        if (index >= arguments.size())
            break;
        size_t start = index;
        while (index < arguments.size() &&
               !is_argument_separator(arguments[index]))
            ++index;
        std::string_view token = arguments.substr(start, index - start);
        if (token == "as") {
            while (index < arguments.size() &&
                   is_argument_separator(arguments[index]))
                ++index;
            size_t alias_start = index;
            while (index < arguments.size() &&
                   !is_argument_separator(arguments[index]))
                ++index;
            return arguments.substr(alias_start, index - alias_start);
        }
    }
    return std::string_view();
}

tilly_status_t declaration_impl(const tilly_forms_t *forms,
                                tilly_declaration_t *out,
                                tilly_diagnostics_t *diagnostics) {
    if (!out)
        return TILLY_INVALID_ARGUMENT;

    std::memset(out, 0, sizeof(*out));
    out->struct_size = sizeof(tilly_declaration_t);
    out->kind = TILLY_DECLARATION_NONE;

    if (!forms || forms->items.empty())
        return TILLY_NOT_FOUND;
    const tilly_form *first = forms->items.front();
    if (!first || first->head != "G:Declare")
        return TILLY_NOT_FOUND;

    out->arguments = slice(first->arguments);
    out->name = slice(first->payload);
    out->form = first;

    std::string_view word = first_argument_word(first->arguments);
    if (word == "Program")
        out->kind = TILLY_DECLARATION_PROGRAM;
    else if (word == "Module")
        out->kind = TILLY_DECLARATION_MODULE;
    else if (word == "Interface")
        out->kind = TILLY_DECLARATION_INTERFACE;
    else {
        out->kind = TILLY_DECLARATION_NONE;
        std::string message = "unknown declaration kind";
        if (!word.empty())
            message += " '" + std::string(word) + "'";
        message += " (expected Program, Module, or Interface)";
        emit(diagnostics, "tilly.frontend.declaration", first->offset, message);
        return TILLY_REJECT;
    }

    std::string_view alias = argument_alias(first->arguments);
    if (!alias.empty())
        out->alias = tilly_string_t{alias.data(), alias.size()};
    return TILLY_OK;
}

/* ---------------------------------------------------------------------- */
/* Rendering                                                              */
/* ---------------------------------------------------------------------- */

void render_form(const tilly_form &form, std::string &out);

void render_children(const std::vector<std::unique_ptr<tilly_form>> &children,
                     std::string &out) {
    bool first = true;
    for (const auto &child : children) {
        if (!child)
            continue;
        if (!first)
            out.push_back('\n');
        render_form(*child, out);
        out.push_back(';');
        first = false;
    }
}

void render_form(const tilly_form &form, std::string &out) {
    out += form.head;
    out.push_back('(');
    out += form.arguments;
    out.push_back(')');
    if (!form.payload.empty()) {
        out.push_back('{');
        out += form.payload;
        out.push_back('}');
    } else if (!form.children.empty()) {
        out.push_back('{');
        render_children(form.children, out);
        out.push_back('}');
    }
}

int assign_owned_string(const std::string &text, tilly_owned_string_t *out) {
    char *buffer = static_cast<char *>(std::malloc(text.size() + 1));
    if (!buffer)
        return 0;
    if (!text.empty())
        std::memcpy(buffer, text.data(), text.size());
    buffer[text.size()] = '\0';
    out->data = buffer;
    out->size = text.size();
    out->owned = 1;
    return 1;
}

} // namespace

/* ---------------------------------------------------------------------- */
/* Public C ABI                                                           */
/* ---------------------------------------------------------------------- */

extern "C" tilly_frontend_t *tilly_frontend_create(
    tilly_diagnostics_t *diagnostics) {
    try {
        auto frontend = std::make_unique<tilly_frontend>();
        frontend->diagnostics = diagnostics;
        return frontend.release();
    } catch (...) {
        return nullptr;
    }
}

extern "C" void tilly_frontend_destroy(tilly_frontend_t *frontend) {
    try {
        delete frontend;
    } catch (...) {
        /* A destructor must never propagate across the C ABI. */
    }
}

extern "C" tilly_status_t tilly_frontend_parse(tilly_frontend_t *frontend,
                                               tilly_string_t source,
                                               const char *source_name,
                                               const tilly_forms_t **forms) {
    try {
        return parse_impl(frontend, source, source_name, forms);
    } catch (const std::bad_alloc &) {
        if (forms)
            *forms = nullptr;
        return TILLY_OUT_OF_MEMORY;
    } catch (...) {
        if (forms)
            *forms = nullptr;
        return TILLY_FAIL;
    }
}

extern "C" tilly_status_t tilly_frontend_parse_file(tilly_frontend_t *frontend,
                                                    const char *path,
                                                    const tilly_forms_t **forms) {
    try {
        if (!forms)
            return TILLY_INVALID_ARGUMENT;
        *forms = nullptr;
        if (!frontend || !path || !*path)
            return TILLY_INVALID_ARGUMENT;

        std::ifstream input(path, std::ios::binary);
        if (!input) {
            remember_source(frontend, path);
            frontend->error_offset = 0;
            emit(frontend->diagnostics, "tilly.frontend.io", 0,
                 std::string("cannot open '") + path + "'");
            return TILLY_IO;
        }
        std::string bytes((std::istreambuf_iterator<char>(input)),
                          std::istreambuf_iterator<char>());
        if (input.bad()) {
            remember_source(frontend, path);
            frontend->error_offset = 0;
            emit(frontend->diagnostics, "tilly.frontend.io", 0,
                 std::string("cannot read '") + path + "'");
            return TILLY_IO;
        }
        return tilly_frontend_parse(frontend,
                                    tilly_string_t{bytes.data(), bytes.size()},
                                    path, forms);
    } catch (const std::bad_alloc &) {
        if (forms)
            *forms = nullptr;
        return TILLY_OUT_OF_MEMORY;
    } catch (...) {
        if (forms)
            *forms = nullptr;
        return TILLY_FAIL;
    }
}

extern "C" tilly_string_t tilly_frontend_source(
    const tilly_frontend_t *frontend) {
    if (!frontend)
        return tilly_string_t{nullptr, 0};
    return slice(frontend->source);
}

extern "C" size_t tilly_frontend_error_offset(
    const tilly_frontend_t *frontend) {
    return frontend ? frontend->error_offset : 0;
}

extern "C" size_t tilly_forms_count(const tilly_forms_t *forms) {
    return forms ? forms->items.size() : 0;
}

extern "C" const tilly_form_t *tilly_forms_at(const tilly_forms_t *forms,
                                              size_t index) {
    if (!forms || index >= forms->items.size())
        return nullptr;
    return forms->items[index];
}

extern "C" tilly_string_t tilly_form_head(const tilly_form_t *form) {
    return form ? slice(form->head) : tilly_string_t{nullptr, 0};
}

extern "C" tilly_string_t tilly_form_arguments(const tilly_form_t *form) {
    return form ? slice(form->arguments) : tilly_string_t{nullptr, 0};
}

extern "C" tilly_string_t tilly_form_payload(const tilly_form_t *form) {
    return form ? slice(form->payload) : tilly_string_t{nullptr, 0};
}

extern "C" size_t tilly_form_offset(const tilly_form_t *form) {
    return form ? form->offset : 0;
}

extern "C" size_t tilly_form_child_count(const tilly_form_t *form) {
    return form ? form->children.size() : 0;
}

extern "C" const tilly_form_t *tilly_form_child(const tilly_form_t *form,
                                                size_t index) {
    if (!form || index >= form->children.size())
        return nullptr;
    return form->children[index].get();
}

extern "C" const tilly_forms_t *tilly_form_children(
    const tilly_form_t *form) {
    return form ? form->child_view.get() : nullptr;
}

extern "C" tilly_status_t tilly_form_split_head(tilly_form_t const *form,
                                                tilly_string_t *name_space,
                                                tilly_string_t *name) {
    if (!form || !name_space || !name)
        return TILLY_INVALID_ARGUMENT;
    const size_t colon = form->head.find(':');
    if (colon == std::string::npos) {
        *name_space = tilly_string_t{nullptr, 0};
        *name = slice(form->head);
        return TILLY_OK;
    }
    if (colon == 0)
        *name_space = tilly_string_t{nullptr, 0};
    else
        *name_space = tilly_string_t{form->head.data(), colon};
    const size_t name_begin = colon + 1;
    if (name_begin >= form->head.size())
        *name = tilly_string_t{nullptr, 0};
    else
        *name = tilly_string_t{form->head.data() + name_begin,
                               form->head.size() - name_begin};
    return TILLY_OK;
}

extern "C" tilly_status_t tilly_frontend_declaration(
    const tilly_forms_t *forms, tilly_declaration_t *out,
    tilly_diagnostics_t *diagnostics) {
    try {
        return declaration_impl(forms, out, diagnostics);
    } catch (const std::bad_alloc &) {
        return TILLY_OUT_OF_MEMORY;
    } catch (...) {
        return TILLY_FAIL;
    }
}

extern "C" tilly_status_t tilly_frontend_check_declaration(
    const tilly_forms_t *forms, tilly_diagnostics_t *diagnostics) {
    try {
        if (!forms || forms->items.empty()) {
            emit(diagnostics, "tilly.frontend.declaration.missing", 0,
                 "the program does not begin with a G:Declare form");
            return TILLY_REJECT;
        }

        bool declared = false;
        for (size_t index = 0; index < forms->items.size(); ++index) {
            const tilly_form *form = forms->items[index];
            if (!form) {
                emit(diagnostics, "tilly.frontend.head", 0,
                     "missing top-level form");
                return TILLY_REJECT;
            }
            if (form->head == "G:Declare") {
                if (index != 0 || declared) {
                    emit(diagnostics, "tilly.frontend.declaration.duplicate",
                         form->offset,
                         "G:Declare must appear exactly once, as the first "
                         "form");
                    return TILLY_REJECT;
                }
                declared = true;
                continue;
            }
            if (form->head.find(':') == std::string::npos) {
                emit(diagnostics, "tilly.frontend.head", form->offset,
                     "form head '" + form->head +
                         "' is missing a namespace separator");
                return TILLY_REJECT;
            }
        }

        if (!declared) {
            emit(diagnostics, "tilly.frontend.declaration.missing", 0,
                 "the program does not begin with a G:Declare form");
            return TILLY_REJECT;
        }

        /* The declaration shape itself (kind and alias) must be valid too. */
        tilly_declaration_t declaration{};
        return declaration_impl(forms, &declaration, diagnostics);
    } catch (const std::bad_alloc &) {
        return TILLY_OUT_OF_MEMORY;
    } catch (...) {
        return TILLY_FAIL;
    }
}

extern "C" tilly_status_t tilly_frontend_render(const tilly_forms_t *forms,
                                                tilly_owned_string_t *out) {
    try {
        if (!forms || !out)
            return TILLY_INVALID_ARGUMENT;

        std::string text;
        for (const auto &form : forms->items) {
            if (!form)
                continue;
            render_form(*form, text);
            text += ";\n";
        }

        if (!assign_owned_string(text, out))
            return TILLY_OUT_OF_MEMORY;
        return TILLY_OK;
    } catch (const std::bad_alloc &) {
        return TILLY_OUT_OF_MEMORY;
    } catch (...) {
        return TILLY_FAIL;
    }
}
