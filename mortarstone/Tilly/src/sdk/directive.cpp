/* directive.cpp - directive registry, argument decoding, and validation.
 *
 * Implements include/tilly/TillyDirective.h.  The registry is a flat,
 * insertion-ordered table keyed by the exact (namespace, name) pair.  A
 * registered descriptor owns copies of its namespace, name, option names and
 * option specs; `invoke` and `user` are borrowed from the caller.
 *
 * Diagnostics codes used by this module:
 *
 *   tilly.directive.duplicate   - duplicate registration, duplicate key
 *   tilly.directive.arguments   - malformed argument text, unknown/missing
 *                                 options, incompatible kinds
 *   tilly.directive.invalid     - malformed option table passed to register
 *
 * Note on tilly_directive_split_args(): the declared return type cannot carry
 * an error, so this implementation uses (size_t)-1 to report unbalanced
 * delimiters, an unterminated double quote, or a mismatched closing bracket.
 * The diagnostic `tilly.directive.arguments` is recorded when a diagnostics
 * object is supplied.  Every other value is the total slice count, even when
 * `capacity` is smaller.
 */
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <new>
#include <string>
#include <string_view>
#include <vector>

#include "internal.hpp"
#include "tilly/TillyDirective.h"

namespace {

constexpr size_t kSplitError = static_cast<size_t>(-1);

bool is_space(char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' ||
           c == '\v';
}

bool is_digit(char c) { return c >= '0' && c <= '9'; }

bool is_ident_start(char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_';
}

bool is_ident_continue(char c) {
    return is_ident_start(c) || is_digit(c) || c == '.';
}

std::string_view raw_view(tilly_string_t text) {
    if (!text.data)
        return std::string_view();
    return std::string_view(text.data, text.size);
}

std::string_view trimmed_view(tilly_string_t text) {
    std::string_view value = raw_view(text);
    while (!value.empty() && is_space(value.front()))
        value.remove_prefix(1);
    while (!value.empty() && is_space(value.back()))
        value.remove_suffix(1);
    return value;
}

tilly_status_t reject(tilly_diagnostics_t *diagnostics, const char *code,
                      const std::string &message) {
    return tilly_detail::fail(diagnostics, code, tilly_detail::view(message),
                              TILLY_REJECT);
}

const char *kind_name(tilly_arg_kind_t kind) {
    switch (kind) {
    case TILLY_ARG_ANY:
        return "any";
    case TILLY_ARG_STRING:
        return "string";
    case TILLY_ARG_NUMBER:
        return "number";
    case TILLY_ARG_BOOLEAN:
        return "boolean";
    case TILLY_ARG_IDENTIFIER:
        return "identifier";
    case TILLY_ARG_EXPRESSION:
        return "expression";
    }
    return "unknown";
}

/* Whether a decoded value has the shape an option spec asks for. */
bool value_matches_spec(const tilly_value_t &value, tilly_arg_kind_t spec) {
    switch (spec) {
    case TILLY_ARG_ANY:
        return true;
    case TILLY_ARG_STRING:
    case TILLY_ARG_IDENTIFIER:
        return value.kind == TILLY_VALUE_STRING;
    case TILLY_ARG_NUMBER:
        return value.kind == TILLY_VALUE_INT || value.kind == TILLY_VALUE_REAL;
    case TILLY_ARG_BOOLEAN:
        return value.kind == TILLY_VALUE_BOOL;
    case TILLY_ARG_EXPRESSION:
        /* An expression arrives as text; a pre-decoded scalar is also a
         * valid expression token.  Host values are not. */
        return value.kind != TILLY_VALUE_HOST;
    }
    return false;
}

bool arg_kind_compatible(tilly_arg_kind_t spec, tilly_arg_kind_t actual) {
    if (spec == TILLY_ARG_ANY)
        return true;
    if (spec == TILLY_ARG_EXPRESSION)
        return actual == TILLY_ARG_STRING || actual == TILLY_ARG_ANY;
    return spec == actual;
}

tilly_status_t make_string(std::string_view text, tilly_value_t *out) {
    tilly_status_t status = TILLY_OK;
    tilly_value_t value = tilly_value_string(tilly_detail::view(text), &status);
    if (status != TILLY_OK)
        return status;
    *out = value;
    return TILLY_OK;
}

/* Scans a decimal integer: optional sign followed by at least one digit. */
bool scan_integer(std::string_view token) {
    size_t i = 0;
    if (i < token.size() && (token[i] == '+' || token[i] == '-'))
        ++i;
    if (i >= token.size())
        return false;
    for (; i < token.size(); ++i) {
        if (!is_digit(token[i]))
            return false;
    }
    return true;
}

/* Scans a decimal real with an optional fraction and optional exponent. */
bool scan_real(std::string_view token) {
    size_t i = 0;
    if (i < token.size() && (token[i] == '+' || token[i] == '-'))
        ++i;
    size_t digits = 0;
    while (i < token.size() && is_digit(token[i])) {
        ++i;
        ++digits;
    }
    bool point = false;
    if (i < token.size() && token[i] == '.') {
        point = true;
        ++i;
        while (i < token.size() && is_digit(token[i])) {
            ++i;
            ++digits;
        }
    }
    if (digits == 0)
        return false;
    bool exponent = false;
    if (i < token.size() && (token[i] == 'e' || token[i] == 'E')) {
        exponent = true;
        ++i;
        if (i < token.size() && (token[i] == '+' || token[i] == '-'))
            ++i;
        size_t exp_digits = 0;
        while (i < token.size() && is_digit(token[i])) {
            ++i;
            ++exp_digits;
        }
        if (exp_digits == 0)
            return false;
    }
    return i == token.size() && (point || exponent);
}

bool scan_identifier(std::string_view token) {
    if (token.empty() || !is_ident_start(token.front()))
        return false;
    for (char c : token) {
        if (!is_ident_continue(c))
            return false;
    }
    return true;
}

/* Decodes a double-quoted string.  `token` must consist of one complete
 * quoted string; backslash escapes are resolved (\\ \" \n \r \t; other
 * escapes keep the backslash). */
bool decode_quoted(std::string_view token, std::string *out) {
    if (token.size() < 2 || token.front() != '"')
        return false;
    std::string text;
    size_t i = 1;
    while (i < token.size()) {
        char c = token[i];
        if (c == '\\') {
            if (i + 1 >= token.size())
                return false;
            char next = token[i + 1];
            switch (next) {
            case 'n':
                text.push_back('\n');
                break;
            case 'r':
                text.push_back('\r');
                break;
            case 't':
                text.push_back('\t');
                break;
            case '\\':
                text.push_back('\\');
                break;
            case '"':
                text.push_back('"');
                break;
            default:
                text.push_back('\\');
                text.push_back(next);
                break;
            }
            i += 2;
        } else if (c == '"') {
            if (i != token.size() - 1)
                return false; /* trailing text after the closing quote */
            *out = std::move(text);
            return true;
        } else {
            text.push_back(c);
            ++i;
        }
    }
    return false; /* unterminated */
}

/* The default decoder: quoted string, true/false, decimal integer, decimal
 * real, or an identifier string.  Anything else is rejected. */
tilly_status_t decode_default(std::string_view token, tilly_value_t *out) {
    if (token.empty())
        return TILLY_REJECT;

    if (token.front() == '"') {
        std::string text;
        if (!decode_quoted(token, &text))
            return TILLY_REJECT;
        return make_string(text, out);
    }
    if (token == "true") {
        *out = tilly_value_bool(1);
        return TILLY_OK;
    }
    if (token == "false") {
        *out = tilly_value_bool(0);
        return TILLY_OK;
    }
    if (scan_integer(token)) {
        std::string buffer(token);
        errno = 0;
        char *end = nullptr;
        long long value = std::strtoll(buffer.c_str(), &end, 10);
        if (errno == ERANGE || end != buffer.c_str() + buffer.size())
            return TILLY_REJECT;
        *out = tilly_value_int(static_cast<int64_t>(value));
        return TILLY_OK;
    }
    if (scan_real(token)) {
        std::string buffer(token);
        errno = 0;
        char *end = nullptr;
        double value = std::strtod(buffer.c_str(), &end);
        if (errno == ERANGE || end != buffer.c_str() + buffer.size())
            return TILLY_REJECT;
        *out = tilly_value_real(value);
        return TILLY_OK;
    }
    if (scan_identifier(token))
        return make_string(token, out);

    return TILLY_REJECT;
}

/* Compares a stored name against a requested name exactly. */
bool name_equal(tilly_string_t stored, std::string_view wanted) {
    return stored.size == wanted.size() &&
           (wanted.empty() || std::memcmp(stored.data, wanted.data(),
                                          wanted.size()) == 0);
}

tilly_directive_entry *
find_entry(tilly_directive_t *registry, std::string_view name_space,
           std::string_view name) {
    if (!registry)
        return nullptr;
    for (auto &entry : registry->entries) {
        if (entry->name_space == name_space && entry->name == name)
            return entry.get();
    }
    return nullptr;
}

const tilly_directive_entry *
find_entry(const tilly_directive_t *registry, std::string_view name_space,
           std::string_view name) {
    return find_entry(const_cast<tilly_directive_t *>(registry), name_space,
                      name);
}

} // namespace

extern "C" {

tilly_directive_t *
tilly_directive_registry_create(tilly_diagnostics_t *diagnostics) {
    try {
        auto *registry = new tilly_directive_t();
        registry->diagnostics = diagnostics;
        return registry;
    } catch (...) {
        return nullptr;
    }
}

void tilly_directive_registry_destroy(tilly_directive_t *registry) {
    delete registry;
}

tilly_status_t
tilly_directive_register(tilly_directive_t *registry,
                         const tilly_directive_desc_t *descriptor) {
    if (!registry || !descriptor)
        return TILLY_INVALID_ARGUMENT;
    try {
        std::string_view name = raw_view(descriptor->name);
        std::string_view name_space = raw_view(descriptor->name_space);

        if (descriptor->option_count > 0 && !descriptor->options)
            return reject(registry->diagnostics, "tilly.directive.invalid",
                          "directive '" + std::string(name) +
                              "' declares options without a table");

        if (find_entry(registry, name_space, name)) {
            std::string label(name_space);
            if (!label.empty())
                label += ':';
            label += name;
            return reject(registry->diagnostics, "tilly.directive.duplicate",
                          "directive '" + label + "' is already registered");
        }

        auto entry = std::make_unique<tilly_directive_entry>();
        entry->name_space = std::string(name_space);
        entry->name = std::string(name);

        const size_t option_count = descriptor->option_count;
        entry->option_names.reserve(option_count);
        entry->options.resize(option_count);
        for (size_t i = 0; i < option_count; ++i) {
            const tilly_option_spec_t &spec = descriptor->options[i];
            std::string copied = std::string(raw_view(spec.name));
            entry->option_names.push_back(std::move(copied));
            entry->options[i].name =
                tilly_detail::view(entry->option_names[i]);
            entry->options[i].kind = spec.kind;
            entry->options[i].required = spec.required;
        }

        entry->pub.struct_size = sizeof(tilly_directive_desc_t);
        entry->pub.name = tilly_detail::view(entry->name);
        entry->pub.name_space = tilly_detail::view(entry->name_space);
        entry->pub.flags = descriptor->flags;
        entry->pub.options =
            entry->options.empty() ? nullptr : entry->options.data();
        entry->pub.option_count = option_count;
        entry->pub.invoke = descriptor->invoke;
        entry->pub.user = descriptor->user;

        registry->entries.push_back(std::move(entry));
        return TILLY_OK;
    } catch (const std::bad_alloc &) {
        return TILLY_OUT_OF_MEMORY;
    } catch (...) {
        return TILLY_FAIL;
    }
}

tilly_status_t tilly_directive_unregister(tilly_directive_t *registry,
                                          tilly_string_t name_space,
                                          tilly_string_t name) {
    if (!registry)
        return TILLY_INVALID_ARGUMENT;
    try {
        std::string_view ns = raw_view(name_space);
        std::string_view op = raw_view(name);
        auto &entries = registry->entries;
        for (auto it = entries.begin(); it != entries.end(); ++it) {
            if ((*it)->name_space == ns && (*it)->name == op) {
                entries.erase(it);
                return TILLY_OK;
            }
        }
        return TILLY_NOT_FOUND;
    } catch (...) {
        return TILLY_FAIL;
    }
}

const tilly_directive_desc_t *
tilly_directive_lookup(const tilly_directive_t *registry,
                       tilly_string_t name_space, tilly_string_t name) {
    if (!registry)
        return nullptr;
    try {
        const tilly_directive_entry *entry =
            find_entry(registry, raw_view(name_space), raw_view(name));
        return entry ? &entry->pub : nullptr;
    } catch (...) {
        return nullptr;
    }
}

size_t tilly_directive_count(const tilly_directive_t *registry) {
    if (!registry)
        return 0;
    try {
        return registry->entries.size();
    } catch (...) {
        return 0;
    }
}

const tilly_directive_desc_t *tilly_directive_at(const tilly_directive_t *registry,
                                                 size_t index) {
    if (!registry)
        return nullptr;
    try {
        if (index >= registry->entries.size())
            return nullptr;
        return &registry->entries[index]->pub;
    } catch (...) {
        return nullptr;
    }
}

size_t tilly_directive_split_args(tilly_string_t text, tilly_string_t *out,
                                  size_t capacity,
                                  tilly_diagnostics_t *diagnostics) {
    try {
        std::string_view input = raw_view(text);
        if (trimmed_view(text).empty())
            return 0;

        size_t count = 0;
        size_t start = 0;
        bool in_quote = false;
        std::vector<char> closing;

        auto emit = [&](size_t begin, size_t end) {
            if (out && count < capacity) {
                tilly_string_t slice{input.data() + begin, end - begin};
                out[count] = tilly_detail::view(trimmed_view(slice));
            }
            ++count;
        };

        for (size_t i = 0; i < input.size(); ++i) {
            char c = input[i];
            if (in_quote) {
                if (c == '\\') {
                    if (i + 1 >= input.size()) {
                        if (diagnostics) {
                            tilly_diagnostics_error(
                                diagnostics, "tilly.directive.arguments",
                                tilly_span_t{},
                                "unterminated string escape in argument list");
                        }
                        return kSplitError;
                    }
                    ++i;
                } else if (c == '"') {
                    in_quote = false;
                }
                continue;
            }
            switch (c) {
            case '"':
                in_quote = true;
                break;
            case '(':
                closing.push_back(')');
                break;
            case '[':
                closing.push_back(']');
                break;
            case '{':
                closing.push_back('}');
                break;
            case ')':
            case ']':
            case '}':
                if (closing.empty() || closing.back() != c) {
                    if (diagnostics) {
                        tilly_diagnostics_error(
                            diagnostics, "tilly.directive.arguments",
                            tilly_span_t{},
                            "unbalanced '%c' in argument list", c);
                    }
                    return kSplitError;
                }
                closing.pop_back();
                break;
            case ',':
                if (closing.empty()) {
                    emit(start, i);
                    start = i + 1;
                }
                break;
            default:
                break;
            }
        }

        if (in_quote) {
            if (diagnostics) {
                tilly_diagnostics_error(diagnostics,
                                        "tilly.directive.arguments",
                                        tilly_span_t{},
                                        "unterminated string in argument list");
            }
            return kSplitError;
        }
        if (!closing.empty()) {
            if (diagnostics) {
                tilly_diagnostics_error(diagnostics,
                                        "tilly.directive.arguments",
                                        tilly_span_t{},
                                        "unbalanced delimiter in argument list");
            }
            return kSplitError;
        }

        emit(start, input.size());
        return count;
    } catch (...) {
        return kSplitError;
    }
}

tilly_status_t tilly_directive_parse_args(const tilly_directive_desc_t *descriptor,
                                          tilly_string_t text,
                                          tilly_arg_decoder_fn decoder, void *user,
                                          tilly_diagnostics_t *diagnostics,
                                          tilly_call_t *out) {
    if (!descriptor || !out)
        return TILLY_INVALID_ARGUMENT;

    std::vector<tilly_arg_t> staged;
    std::vector<std::string> staged_keys;
    auto cleanup = [&]() {
        for (auto &arg : staged)
            tilly_value_destroy(&arg.value);
        staged.clear();
    };

    try {
        std::memset(out, 0, sizeof(*out));
        out->struct_size = sizeof(tilly_call_t);

        const size_t option_count = descriptor->option_count;
        if (option_count > 0 && !descriptor->options)
            return TILLY_INVALID_ARGUMENT;

        std::vector<tilly_string_t> tokens;
        if (!trimmed_view(text).empty()) {
            size_t measured = tilly_directive_split_args(
                text, nullptr, 0, diagnostics);
            if (measured == kSplitError)
                return TILLY_REJECT;
            if (measured > 0) {
                tokens.resize(measured);
                size_t written = tilly_directive_split_args(
                    text, tokens.data(), tokens.size(), diagnostics);
                if (written == kSplitError)
                    return TILLY_REJECT;
                tokens.resize(written);
            }
        }

        staged.reserve(tokens.size());
        staged_keys.reserve(tokens.size());

        for (tilly_string_t token : tokens) {
            std::string_view slice = raw_view(token);
            size_t colon = slice.find(':');
            if (colon == std::string_view::npos) {
                cleanup();
                return reject(diagnostics, "tilly.directive.arguments",
                              "argument is not a 'key: value' pair: '" +
                                  std::string(slice) + "'");
            }
            std::string_view key = slice.substr(0, colon);
            std::string_view value = slice.substr(colon + 1);
            while (!key.empty() && is_space(key.front()))
                key.remove_prefix(1);
            while (!key.empty() && is_space(key.back()))
                key.remove_suffix(1);
            while (!value.empty() && is_space(value.front()))
                value.remove_prefix(1);
            while (!value.empty() && is_space(value.back()))
                value.remove_suffix(1);

            if (key.empty()) {
                cleanup();
                return reject(diagnostics, "tilly.directive.arguments",
                              "argument is missing its key: '" +
                                  std::string(slice) + "'");
            }
            if (value.empty()) {
                cleanup();
                return reject(diagnostics, "tilly.directive.arguments",
                              "argument '" + std::string(key) +
                                  "' is missing a value");
            }

            const tilly_option_spec_t *spec = nullptr;
            for (size_t i = 0; i < option_count; ++i) {
                if (raw_view(descriptor->options[i].name) == key) {
                    spec = &descriptor->options[i];
                    break;
                }
            }
            if (!spec) {
                cleanup();
                return reject(diagnostics, "tilly.directive.arguments",
                              "unknown option '" + std::string(key) + "'");
            }

            bool duplicate = false;
            for (const auto &existing : staged_keys) {
                if (existing == key) {
                    duplicate = true;
                    break;
                }
            }
            if (duplicate) {
                cleanup();
                return reject(diagnostics, "tilly.directive.duplicate",
                              "option '" + std::string(key) +
                                  "' was given more than once");
            }

            /* Copy the key first: the staging vectors are reserved, so the
             * stored name pointers stay stable until the final allocation. */
            staged_keys.emplace_back(key);

            tilly_value_t decoded{};
            tilly_status_t status = TILLY_OK;
            if (decoder) {
                status = decoder(user, tilly_detail::view(value), &decoded);
            } else {
                status = decode_default(value, &decoded);
            }
            if (status != TILLY_OK) {
                staged_keys.pop_back();
                cleanup();
                if (diagnostics && status == TILLY_REJECT) {
                    tilly_diagnostics_error(
                        diagnostics, "tilly.directive.arguments",
                        tilly_span_t{}, "option '%s' is not a valid %s",
                        std::string(key).c_str(), kind_name(spec->kind));
                }
                return status;
            }
            if (!value_matches_spec(decoded, spec->kind)) {
                tilly_value_destroy(&decoded);
                staged_keys.pop_back();
                cleanup();
                return reject(diagnostics, "tilly.directive.arguments",
                              "option '" + std::string(key) + "' expects a " +
                                  kind_name(spec->kind) + " value");
            }

            tilly_arg_t arg{};
            arg.name = tilly_detail::view(staged_keys.back());
            arg.kind = spec->kind;
            arg.value = decoded;
            staged.push_back(arg);
        }

        for (size_t i = 0; i < option_count; ++i) {
            const tilly_option_spec_t &spec = descriptor->options[i];
            if (!spec.required)
                continue;
            std::string_view wanted = raw_view(spec.name);
            bool present = false;
            for (const auto &key : staged_keys) {
                if (key == wanted) {
                    present = true;
                    break;
                }
            }
            if (!present) {
                cleanup();
                return reject(diagnostics, "tilly.directive.arguments",
                              "missing required option '" +
                                  std::string(wanted) + "'");
            }
        }

        if (!staged.empty()) {
            auto *args = static_cast<tilly_arg_t *>(
                std::malloc(sizeof(tilly_arg_t) * staged.size()));
            if (!args) {
                cleanup();
                return TILLY_OUT_OF_MEMORY;
            }
            size_t made = 0;
            for (size_t i = 0; i < staged.size(); ++i) {
                const std::string &key = staged_keys[i];
                char *name = static_cast<char *>(std::malloc(key.size() + 1));
                if (!name) {
                    for (size_t j = 0; j < made; ++j) {
                        std::free(const_cast<char *>(args[j].name.data));
                        tilly_value_destroy(&args[j].value);
                    }
                    std::free(args);
                    cleanup();
                    return TILLY_OUT_OF_MEMORY;
                }
                std::memcpy(name, key.data(), key.size());
                name[key.size()] = '\0';

                args[i] = staged[i];
                args[i].name = tilly_string_t{name, key.size()};
                /* Ownership moved into the output block. */
                staged[i].value = tilly_value_nil();
                ++made;
            }
            out->args = args;
            out->arg_count = made;
        }

        return TILLY_OK;
    } catch (const std::bad_alloc &) {
        cleanup();
        std::memset(out, 0, sizeof(*out));
        out->struct_size = sizeof(tilly_call_t);
        return TILLY_OUT_OF_MEMORY;
    } catch (...) {
        cleanup();
        std::memset(out, 0, sizeof(*out));
        out->struct_size = sizeof(tilly_call_t);
        return TILLY_FAIL;
    }
}

void tilly_call_destroy(tilly_call_t *call) {
    if (!call)
        return;
    try {
        if (call->args) {
            auto *args = const_cast<tilly_arg_t *>(call->args);
            for (size_t i = 0; i < call->arg_count; ++i) {
                tilly_value_destroy(&args[i].value);
                std::free(const_cast<char *>(args[i].name.data));
            }
            std::free(args);
        }
    } catch (...) {
        /* Destruction must not throw across the ABI; fall through to zeroing. */
    }
    std::memset(call, 0, sizeof(*call));
}

const tilly_arg_t *tilly_call_arg(const tilly_call_t *call,
                                  tilly_string_t name) {
    if (!call || !call->args)
        return nullptr;
    try {
        std::string_view wanted = raw_view(name);
        for (size_t i = 0; i < call->arg_count; ++i) {
            if (name_equal(call->args[i].name, wanted))
                return &call->args[i];
        }
        return nullptr;
    } catch (...) {
        return nullptr;
    }
}

const tilly_value_t *tilly_call_value(const tilly_call_t *call,
                                      const char *name) {
    if (!call || !name)
        return nullptr;
    try {
        size_t size = std::strlen(name);
        const tilly_arg_t *arg =
            tilly_call_arg(call, tilly_string_t{name, size});
        return arg ? &arg->value : nullptr;
    } catch (...) {
        return nullptr;
    }
}

int tilly_call_has(const tilly_call_t *call, const char *name) {
    return tilly_call_value(call, name) != nullptr;
}

tilly_status_t tilly_directive_validate(const tilly_directive_desc_t *descriptor,
                                        const tilly_call_t *call,
                                        tilly_diagnostics_t *diagnostics) {
    if (!descriptor || !call)
        return TILLY_INVALID_ARGUMENT;
    try {
        const size_t option_count = descriptor->option_count;
        if (option_count > 0 && !descriptor->options)
            return TILLY_INVALID_ARGUMENT;
        if (call->arg_count > 0 && !call->args)
            return TILLY_INVALID_ARGUMENT;

        for (size_t i = 0; i < option_count; ++i) {
            const tilly_option_spec_t &spec = descriptor->options[i];
            if (!spec.required)
                continue;
            std::string_view wanted = raw_view(spec.name);
            bool present = false;
            for (size_t j = 0; j < call->arg_count; ++j) {
                if (name_equal(call->args[j].name, wanted)) {
                    present = true;
                    break;
                }
            }
            if (!present) {
                return reject(diagnostics, "tilly.directive.arguments",
                              "missing required option '" +
                                  std::string(wanted) + "'");
            }
        }

        for (size_t j = 0; j < call->arg_count; ++j) {
            const tilly_arg_t &arg = call->args[j];
            std::string_view name = raw_view(arg.name);
            const tilly_option_spec_t *spec = nullptr;
            for (size_t i = 0; i < option_count; ++i) {
                if (raw_view(descriptor->options[i].name) == name) {
                    spec = &descriptor->options[i];
                    break;
                }
            }
            if (!spec) {
                return reject(diagnostics, "tilly.directive.arguments",
                              "unknown option '" + std::string(name) + "'");
            }
            if (!arg_kind_compatible(spec->kind, arg.kind)) {
                return reject(
                    diagnostics, "tilly.directive.arguments",
                    "option '" + std::string(name) + "' expects a " +
                        kind_name(spec->kind) + " argument, got " +
                        kind_name(arg.kind));
            }
        }

        return TILLY_OK;
    } catch (const std::bad_alloc &) {
        return TILLY_OUT_OF_MEMORY;
    } catch (...) {
        return TILLY_FAIL;
    }
}

} // extern "C"
