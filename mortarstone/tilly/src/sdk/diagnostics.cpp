/* diagnostics.cpp - the Tilly structured diagnostic collector.
 *
 * Records are stored in the object so embedders can query them after a failed
 * call.  An optional sink observes every stored record; installing one never
 * disables the in-memory collector.  Reporting must never throw across the C
 * ABI, so every entry point catches allocation failures and reports a status.
 */
#include "internal.hpp"

#include "tilly/TillyDiagnostics.h"

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <new>
#include <string>
#include <utility>
#include <vector>

namespace {

/* A single rendered message is capped so a runaway format string cannot
 * exhaust the embedder's memory.  Longer messages are truncated on a UTF-8
 * boundary rather than in the middle of a code point. */
constexpr size_t kMaxMessageBytes = 64u << 10;
constexpr size_t kInitialMessageBytes = 256;

/* Drops a trailing incomplete UTF-8 sequence after truncation. */
void trim_partial_utf8(std::string &text) {
    size_t index = text.size();
    size_t continuation = 0;
    while (index > 0 && continuation < 4 &&
           (static_cast<unsigned char>(text[index - 1]) & 0xC0u) == 0x80u) {
        --index;
        ++continuation;
    }
    if (index == 0) {
        /* The whole buffer was continuation bytes: nothing usable to keep. */
        text.clear();
        return;
    }
    const unsigned char lead = static_cast<unsigned char>(text[index - 1]);
    size_t needed = 1;
    if ((lead & 0x80u) == 0) {
        needed = 1;
    } else if ((lead & 0xE0u) == 0xC0u) {
        needed = 2;
    } else if ((lead & 0xF0u) == 0xE0u) {
        needed = 3;
    } else if ((lead & 0xF8u) == 0xF0u) {
        needed = 4;
    } else {
        /* Not a valid lead byte; keep what we have. */
        return;
    }
    const size_t available = text.size() - (index - 1);
    if (needed > available) text.resize(index - 1);
}

std::string format_message(const char *format, va_list args) {
    if (!format) return std::string();
    size_t capacity = kInitialMessageBytes;
    for (;;) {
        std::string buffer(capacity, '\0');
        va_list probe;
        va_copy(probe, args);
        const int written = std::vsnprintf(buffer.data(), buffer.size(), format, probe);
        va_end(probe);
        if (written < 0) return std::string();
        const size_t needed = static_cast<size_t>(written);
        if (needed < capacity) {
            buffer.resize(needed);
            return buffer;
        }
        if (capacity > kMaxMessageBytes) {
            /* vsnprintf already truncated to the cap plus the terminator. */
            buffer.resize(kMaxMessageBytes);
            trim_partial_utf8(buffer);
            return buffer;
        }
        const size_t next = needed > kMaxMessageBytes ? kMaxMessageBytes : needed;
        capacity = next + 1 <= kMaxMessageBytes + 1 ? next + 1 : kMaxMessageBytes + 1;
        if (capacity <= buffer.size()) capacity = buffer.size() * 2;
    }
}

tilly_severity_t clamp_severity(tilly_severity_t severity) {
    switch (severity) {
    case TILLY_SEVERITY_NOTE:
    case TILLY_SEVERITY_WARNING:
    case TILLY_SEVERITY_ERROR:
    case TILLY_SEVERITY_FATAL:
        return severity;
    }
    return TILLY_SEVERITY_NOTE;
}

} // namespace

extern "C" {

const char *tilly_severity_name(tilly_severity_t severity) {
    switch (severity) {
    case TILLY_SEVERITY_NOTE: return "note";
    case TILLY_SEVERITY_WARNING: return "warning";
    case TILLY_SEVERITY_ERROR: return "error";
    case TILLY_SEVERITY_FATAL: return "fatal";
    }
    return "note";
}

tilly_diagnostics_t *tilly_diagnostics_create(void) {
    try {
        return new tilly_diagnostics_t();
    } catch (...) {
        return nullptr;
    }
}

void tilly_diagnostics_destroy(tilly_diagnostics_t *diagnostics) {
    delete diagnostics;
}

tilly_status_t tilly_diagnostics_set_sink(tilly_diagnostics_t *diagnostics,
                                          const tilly_diag_sink_t *sink) {
    if (!diagnostics) return TILLY_INVALID_ARGUMENT;
    try {
        if (!sink || !sink->emit) {
            diagnostics->sink = tilly_diag_sink_t{};
            diagnostics->has_sink = false;
            return TILLY_OK;
        }
        diagnostics->sink = *sink;
        diagnostics->sink.struct_size = sizeof(tilly_diag_sink_t);
        diagnostics->has_sink = true;
        return TILLY_OK;
    } catch (...) {
        return TILLY_FAIL;
    }
}

tilly_status_t tilly_diagnostics_set_source(tilly_diagnostics_t *diagnostics,
                                            const char *source) {
    if (!diagnostics) return TILLY_INVALID_ARGUMENT;
    try {
        diagnostics->source = source ? source : "";
        return TILLY_OK;
    } catch (...) {
        return TILLY_OUT_OF_MEMORY;
    }
}

size_t tilly_diagnostics_vreport(tilly_diagnostics_t *diagnostics,
                                 tilly_severity_t severity, const char *code,
                                 tilly_span_t span, const char *format, va_list args) {
    if (!diagnostics) return 0;
    try {
        std::string message = format_message(format, args);
        auto record = std::make_unique<tilly_detail::DiagnosticRecord>();
        record->code = code ? code : "";
        record->message = std::move(message);
        record->source = diagnostics->source;
        record->pub.struct_size = sizeof(tilly_diagnostic_t);
        record->pub.severity = clamp_severity(severity);
        record->pub.code = record->code.c_str();
        record->pub.message = record->message.c_str();
        record->pub.source = record->source.empty() ? nullptr : record->source.c_str();
        record->pub.span = span;

        tilly_detail::DiagnosticRecord *stored = record.get();
        diagnostics->records.push_back(std::move(record));

        /* The record is always stored; a sink only observes it.  Callers can
         * therefore query count()/at() even when a sink is installed. */
        if (diagnostics->has_sink && diagnostics->sink.emit)
            diagnostics->sink.emit(diagnostics->sink.user, &stored->pub);
        return 1;
    } catch (...) {
        return 0;
    }
}

size_t tilly_diagnostics_report(tilly_diagnostics_t *diagnostics,
                                tilly_severity_t severity, const char *code,
                                tilly_span_t span, const char *format, ...) {
    va_list args;
    va_start(args, format);
    const size_t stored = tilly_diagnostics_vreport(diagnostics, severity, code, span,
                                                    format, args);
    va_end(args);
    return stored;
}

int tilly_diagnostics_error(tilly_diagnostics_t *diagnostics, const char *code,
                            tilly_span_t span, const char *format, ...) {
    va_list args;
    va_start(args, format);
    const size_t stored = tilly_diagnostics_vreport(diagnostics, TILLY_SEVERITY_ERROR,
                                                    code, span, format, args);
    va_end(args);
    return stored ? 1 : 0;
}

int tilly_diagnostics_warning(tilly_diagnostics_t *diagnostics, const char *code,
                              tilly_span_t span, const char *format, ...) {
    va_list args;
    va_start(args, format);
    const size_t stored = tilly_diagnostics_vreport(diagnostics, TILLY_SEVERITY_WARNING,
                                                    code, span, format, args);
    va_end(args);
    return stored ? 1 : 0;
}

int tilly_diagnostics_note(tilly_diagnostics_t *diagnostics, const char *code,
                           tilly_span_t span, const char *format, ...) {
    va_list args;
    va_start(args, format);
    const size_t stored = tilly_diagnostics_vreport(diagnostics, TILLY_SEVERITY_NOTE,
                                                    code, span, format, args);
    va_end(args);
    return stored ? 1 : 0;
}

int tilly_diagnostics_failed(const tilly_diagnostics_t *diagnostics) {
    if (!diagnostics) return 0;
    for (const auto &record : diagnostics->records) {
        if (record->pub.severity == TILLY_SEVERITY_ERROR ||
            record->pub.severity == TILLY_SEVERITY_FATAL)
            return 1;
    }
    return 0;
}

size_t tilly_diagnostics_count(const tilly_diagnostics_t *diagnostics,
                               tilly_severity_t minimum) {
    if (!diagnostics) return 0;
    size_t count = 0;
    for (const auto &record : diagnostics->records) {
        if (static_cast<int>(record->pub.severity) >= static_cast<int>(minimum)) ++count;
    }
    return count;
}

const tilly_diagnostic_t *tilly_diagnostics_at(const tilly_diagnostics_t *diagnostics,
                                               size_t index) {
    if (!diagnostics || index >= diagnostics->records.size()) return nullptr;
    return &diagnostics->records[index]->pub;
}

void tilly_diagnostics_clear(tilly_diagnostics_t *diagnostics) {
    if (!diagnostics) return;
    diagnostics->records.clear();
}

tilly_status_t tilly_diagnostics_render(const tilly_diagnostics_t *diagnostics,
                                        tilly_owned_string_t *out) {
    if (out) {
        out->data = nullptr;
        out->size = 0;
        out->owned = 0;
    }
    if (!diagnostics || !out) return TILLY_INVALID_ARGUMENT;
    try {
        std::string text;
        for (const auto &record : diagnostics->records) {
            const tilly_diagnostic_t &pub = record->pub;
            if (pub.source) {
                text += pub.source;
                text += ':';
                text += std::to_string(pub.span.line);
                text += ':';
                text += std::to_string(pub.span.column);
                text += ": ";
            } else if (pub.span.line != 0) {
                text += std::to_string(pub.span.line);
                text += ':';
                text += std::to_string(pub.span.column);
                text += ": ";
            }
            text += tilly_severity_name(pub.severity);
            if (pub.code && pub.code[0] != '\0') {
                text += '[';
                text += pub.code;
                text += ']';
            }
            text += ": ";
            if (pub.message) text += pub.message;
            text += '\n';
        }
        char *data = static_cast<char *>(std::malloc(text.size() + 1));
        if (!data) return TILLY_OUT_OF_MEMORY;
        if (!text.empty()) std::memcpy(data, text.data(), text.size());
        data[text.size()] = '\0';
        out->data = data;
        out->size = text.size();
        out->owned = 1;
        return TILLY_OK;
    } catch (...) {
        return TILLY_OUT_OF_MEMORY;
    }
}

} // extern "C"
