/* tests/sdk/diagnostics.cpp - standalone tests for the Tilly diagnostics log.
 *
 * Build and run:
 *   c++ -std=c++20 -I include -I src/sdk tests/sdk/diagnostics.cpp \
 *       src/sdk/diagnostics.cpp -o /tmp/diagnostics_test && /tmp/diagnostics_test
 */
#include "tilly/TillyDiagnostics.h"
#include "tilly/TillyCore.h"

#include <cassert>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace {

int sink_calls = 0;
tilly_severity_t sink_last_severity = TILLY_SEVERITY_NOTE;
std::string sink_last_message;
std::string sink_last_code;
const char *sink_last_source = nullptr;
int sink_last_line = -1;

void sink_emit(void *, const tilly_diagnostic_t *diagnostic) {
    ++sink_calls;
    sink_last_severity = diagnostic->severity;
    sink_last_message = diagnostic->message ? diagnostic->message : "";
    sink_last_code = diagnostic->code ? diagnostic->code : "";
    sink_last_source = diagnostic->source;
    sink_last_line = static_cast<int>(diagnostic->span.line);
}

size_t report_via_v(tilly_diagnostics_t *diagnostics, const char *format, ...) {
    va_list args;
    va_start(args, format);
    const size_t stored = tilly_diagnostics_vreport(
        diagnostics, TILLY_SEVERITY_NOTE, "tilly.test.v", tilly_span_t{}, format, args);
    va_end(args);
    return stored;
}

std::string render(const tilly_diagnostics_t *diagnostics) {
    tilly_owned_string_t text{};
    const tilly_status_t status = tilly_diagnostics_render(diagnostics, &text);
    assert(status == TILLY_OK);
    assert(text.owned == 1);
    const std::string result(text.data ? text.data : "", text.size);
    tilly_owned_string_destroy(&text);
    return result;
}

} // namespace

static void test_records_and_counts() {
    tilly_diagnostics_t *diagnostics = tilly_diagnostics_create();
    assert(diagnostics != nullptr);

    assert(tilly_diagnostics_count(diagnostics, TILLY_SEVERITY_NOTE) == 0);
    assert(tilly_diagnostics_count(diagnostics, TILLY_SEVERITY_FATAL) == 0);
    assert(tilly_diagnostics_failed(diagnostics) == 0);
    assert(tilly_diagnostics_at(diagnostics, 0) == nullptr);

    assert(tilly_diagnostics_note(diagnostics, "tilly.test.note", tilly_span_t{},
                                  "hello %s", "note") == 1);
    assert(tilly_diagnostics_warning(diagnostics, "tilly.test.warn", tilly_span_t{},
                                     "watch %d", 7) == 1);
    assert(tilly_diagnostics_error(diagnostics, "tilly.test.error",
                                   tilly_span_t{1, 4, 2, 3}, "boom") == 1);

    assert(tilly_diagnostics_count(diagnostics, TILLY_SEVERITY_NOTE) == 3);
    assert(tilly_diagnostics_count(diagnostics, TILLY_SEVERITY_WARNING) == 2);
    assert(tilly_diagnostics_count(diagnostics, TILLY_SEVERITY_ERROR) == 1);
    assert(tilly_diagnostics_count(diagnostics, TILLY_SEVERITY_FATAL) == 0);
    assert(tilly_diagnostics_failed(diagnostics) == 1);

    const tilly_diagnostic_t *note = tilly_diagnostics_at(diagnostics, 0);
    assert(note != nullptr);
    assert(note->severity == TILLY_SEVERITY_NOTE);
    assert(std::strcmp(note->code, "tilly.test.note") == 0);
    assert(std::strcmp(note->message, "hello note") == 0);
    assert(note->source == nullptr);
    assert(note->span.line == 0 && note->span.column == 0);

    const tilly_diagnostic_t *warning = tilly_diagnostics_at(diagnostics, 1);
    assert(warning != nullptr);
    assert(warning->severity == TILLY_SEVERITY_WARNING);
    assert(std::strcmp(warning->message, "watch 7") == 0);

    const tilly_diagnostic_t *error = tilly_diagnostics_at(diagnostics, 2);
    assert(error != nullptr);
    assert(error->severity == TILLY_SEVERITY_ERROR);
    assert(error->span.begin == 1 && error->span.end == 4);
    assert(error->span.line == 2 && error->span.column == 3);

    assert(tilly_diagnostics_at(diagnostics, 3) == nullptr);
    assert(tilly_diagnostics_at(diagnostics, 100) == nullptr);

    /* A raw report returns 1 when the record is stored. */
    assert(tilly_diagnostics_report(diagnostics, TILLY_SEVERITY_WARNING, "tilly.test.raw",
                                    tilly_span_t{}, "raw %s", "record") == 1);
    assert(tilly_diagnostics_count(diagnostics, TILLY_SEVERITY_NOTE) == 4);

    assert(report_via_v(diagnostics, "vararg %d", 42) == 1);
    const tilly_diagnostic_t *via_v = tilly_diagnostics_at(diagnostics, 4);
    assert(via_v != nullptr);
    assert(std::strcmp(via_v->message, "vararg 42") == 0);

    tilly_diagnostics_clear(diagnostics);
    assert(tilly_diagnostics_count(diagnostics, TILLY_SEVERITY_NOTE) == 0);
    assert(tilly_diagnostics_at(diagnostics, 0) == nullptr);
    assert(tilly_diagnostics_failed(diagnostics) == 0);

    /* The sink and source survive clear(). */
    tilly_diagnostics_destroy(diagnostics);
}

static void test_sink() {
    tilly_diagnostics_t *diagnostics = tilly_diagnostics_create();
    assert(diagnostics != nullptr);

    tilly_diag_sink_t sink{};
    sink.struct_size = sizeof sink;
    sink.emit = sink_emit;
    sink.user = nullptr;
    assert(tilly_diagnostics_set_sink(diagnostics, &sink) == TILLY_OK);

    assert(tilly_diagnostics_error(diagnostics, "tilly.test.sink", tilly_span_t{0, 0, 9, 2},
                                   "through the %s", "sink") == 1);
    assert(sink_calls == 1);
    assert(sink_last_severity == TILLY_SEVERITY_ERROR);
    assert(sink_last_message == "through the sink");
    assert(sink_last_code == "tilly.test.sink");
    assert(sink_last_source == nullptr);
    assert(sink_last_line == 9);

    /* Storage happens regardless of the sink: both views are queryable. */
    assert(tilly_diagnostics_count(diagnostics, TILLY_SEVERITY_NOTE) == 1);
    assert(tilly_diagnostics_at(diagnostics, 0) != nullptr);
    assert(tilly_diagnostics_failed(diagnostics) == 1);

    /* A NULL sink restores the default collector and stops delivery. */
    assert(tilly_diagnostics_set_sink(diagnostics, nullptr) == TILLY_OK);
    assert(tilly_diagnostics_note(diagnostics, "tilly.test.silent", tilly_span_t{},
                                  "quiet") == 1);
    assert(sink_calls == 1);
    assert(tilly_diagnostics_count(diagnostics, TILLY_SEVERITY_NOTE) == 2);

    /* A zeroed sink record is treated as "no sink" rather than an error. */
    tilly_diag_sink_t empty{};
    assert(tilly_diagnostics_set_sink(diagnostics, &empty) == TILLY_OK);
    assert(tilly_diagnostics_note(diagnostics, "tilly.test.silent", tilly_span_t{},
                                  "still quiet") == 1);
    assert(sink_calls == 1);

    tilly_diagnostics_destroy(diagnostics);
    assert(tilly_diagnostics_set_sink(nullptr, nullptr) == TILLY_INVALID_ARGUMENT);
}

static void test_source_and_render() {
    tilly_diagnostics_t *diagnostics = tilly_diagnostics_create();
    assert(diagnostics != nullptr);

    assert(tilly_diagnostics_set_source(diagnostics, "unit.tilly") == TILLY_OK);
    assert(tilly_diagnostics_error(diagnostics, "tilly.test.boom", tilly_span_t{0, 0, 3, 5},
                                   "boom") == 1);
    assert(tilly_diagnostics_warning(diagnostics, "tilly.test.warn", tilly_span_t{},
                                     "careful") == 1);
    assert(tilly_diagnostics_at(diagnostics, 0)->source != nullptr);
    assert(std::strcmp(tilly_diagnostics_at(diagnostics, 0)->source, "unit.tilly") == 0);

    const std::string rendered = render(diagnostics);
    assert(rendered ==
           "unit.tilly:3:5: error[tilly.test.boom]: boom\n"
           "unit.tilly:0:0: warning[tilly.test.warn]: careful\n");

    /* An empty source renders as NULL. */
    assert(tilly_diagnostics_set_source(diagnostics, nullptr) == TILLY_OK);
    tilly_diagnostics_clear(diagnostics);
    assert(tilly_diagnostics_set_source(diagnostics, "") == TILLY_OK);
    assert(tilly_diagnostics_note(diagnostics, "tilly.test.note", tilly_span_t{},
                                  "plain") == 1);
    assert(tilly_diagnostics_at(diagnostics, 0)->source == nullptr);
    assert(render(diagnostics) == "note[tilly.test.note]: plain\n");
    tilly_diagnostics_destroy(diagnostics);

    /* No source name but a known line still carries a location. */
    tilly_diagnostics_t *located = tilly_diagnostics_create();
    assert(located != nullptr);
    assert(tilly_diagnostics_report(located, TILLY_SEVERITY_FATAL, "tilly.test.fatal",
                                    tilly_span_t{0, 0, 5, 2}, "dead") == 1);
    assert(render(located) == "5:2: fatal[tilly.test.fatal]: dead\n");
    tilly_diagnostics_destroy(located);

    /* Empty code renders without brackets. */
    tilly_diagnostics_t *codeless = tilly_diagnostics_create();
    assert(codeless != nullptr);
    assert(tilly_diagnostics_report(codeless, TILLY_SEVERITY_WARNING, nullptr,
                                    tilly_span_t{}, "bare") == 1);
    assert(render(codeless) == "warning: bare\n");
    tilly_diagnostics_destroy(codeless);

    /* Rendering an empty log is an owned empty string, not an error. */
    tilly_diagnostics_t *empty = tilly_diagnostics_create();
    assert(empty != nullptr);
    tilly_owned_string_t text{};
    assert(tilly_diagnostics_render(empty, &text) == TILLY_OK);
    assert(text.data != nullptr && text.size == 0 && text.owned == 1);
    tilly_owned_string_destroy(&text);
    assert(tilly_diagnostics_render(empty, nullptr) == TILLY_INVALID_ARGUMENT);

    tilly_owned_string_t untouched{};
    assert(tilly_diagnostics_render(nullptr, &untouched) == TILLY_INVALID_ARGUMENT);
    assert(untouched.data == nullptr && untouched.owned == 0);
    tilly_diagnostics_destroy(empty);
}

static void test_truncation() {
    tilly_diagnostics_t *diagnostics = tilly_diagnostics_create();
    assert(diagnostics != nullptr);

    const std::string small(100, 'x');
    assert(tilly_diagnostics_error(diagnostics, "tilly.test.small", tilly_span_t{}, "%s",
                                   small.c_str()) == 1);
    assert(std::strlen(tilly_diagnostics_at(diagnostics, 0)->message) == 100);
    tilly_diagnostics_clear(diagnostics);

    /* A single message is capped at 64 KiB. */
    const std::string huge(70000, 'a');
    assert(tilly_diagnostics_error(diagnostics, "tilly.test.huge", tilly_span_t{}, "%s",
                                   huge.c_str()) == 1);
    const tilly_diagnostic_t *record = tilly_diagnostics_at(diagnostics, 0);
    assert(record != nullptr);
    const size_t capped = std::strlen(record->message);
    assert(capped == (64u << 10));
    assert(record->message[0] == 'a');
    assert(record->message[capped - 1] == 'a');
    assert(record->message[capped] == '\0');
    tilly_diagnostics_clear(diagnostics);

    /* Truncation never splits a UTF-8 code point: 65535 ASCII bytes followed
     * by a three byte "euro" would cut after its lead byte. */
    std::string mixed(65535, 'a');
    mixed += "\xE2\x82\xAC";
    assert(tilly_diagnostics_error(diagnostics, "tilly.test.utf8", tilly_span_t{}, "%s",
                                   mixed.c_str()) == 1);
    const tilly_diagnostic_t *utf8 = tilly_diagnostics_at(diagnostics, 0);
    assert(utf8 != nullptr);
    const size_t trimmed = std::strlen(utf8->message);
    assert(trimmed == 65535);
    assert(utf8->message[trimmed - 1] == 'a');
    tilly_diagnostics_clear(diagnostics);

    /* A message exactly at the cap is stored whole. */
    const std::string exact(64u << 10, 'b');
    assert(tilly_diagnostics_error(diagnostics, "tilly.test.exact", tilly_span_t{}, "%s",
                                   exact.c_str()) == 1);
    assert(std::strlen(tilly_diagnostics_at(diagnostics, 0)->message) == (64u << 10));

    tilly_diagnostics_destroy(diagnostics);
}

static void test_null_and_names() {
    assert(std::strcmp(tilly_severity_name(TILLY_SEVERITY_NOTE), "note") == 0);
    assert(std::strcmp(tilly_severity_name(TILLY_SEVERITY_WARNING), "warning") == 0);
    assert(std::strcmp(tilly_severity_name(TILLY_SEVERITY_ERROR), "error") == 0);
    assert(std::strcmp(tilly_severity_name(TILLY_SEVERITY_FATAL), "fatal") == 0);

    assert(tilly_diagnostics_report(nullptr, TILLY_SEVERITY_ERROR, "c", tilly_span_t{},
                                    "x") == 0);
    assert(tilly_diagnostics_error(nullptr, "c", tilly_span_t{}, "x") == 0);
    assert(tilly_diagnostics_warning(nullptr, "c", tilly_span_t{}, "x") == 0);
    assert(tilly_diagnostics_note(nullptr, "c", tilly_span_t{}, "x") == 0);
    assert(tilly_diagnostics_count(nullptr, TILLY_SEVERITY_NOTE) == 0);
    assert(tilly_diagnostics_failed(nullptr) == 0);
    assert(tilly_diagnostics_at(nullptr, 0) == nullptr);
    tilly_diagnostics_clear(nullptr);
    assert(tilly_diagnostics_set_source(nullptr, "x") == TILLY_INVALID_ARGUMENT);
    tilly_diagnostics_destroy(nullptr);
}

int main() {
    test_records_and_counts();
    test_sink();
    test_source_and_render();
    test_truncation();
    test_null_and_names();
    std::puts("diagnostics tests passed");
    return 0;
}
