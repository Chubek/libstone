/* frontend.cpp - standalone tests for AST translation and accessors.
 *
 * Run from the tilly directory (repo root of this project):
 *   c++ -std=c++20 -I include -I src/sdk tests/sdk/frontend.cpp \
 *       src/sdk/frontend.cpp src/sdk/value.cpp src/sdk/diagnostics.cpp \
 *       build/TillyAST.o build/TillyParser.o -o /tmp/frontend_test
 *   /tmp/frontend_test
 */

#include "tilly/TillyCore.h"
#include "tilly/TillyDiagnostics.h"
#include "tilly/TillyFrontend.h"

#include "internal.hpp"

#include <cassert>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

namespace {

std::string text_of(tilly_string_t value) {
    if (!value.data || value.size == 0)
        return std::string();
    return std::string(value.data, value.size);
}

tilly_string_t S(const std::string &text) {
    return tilly_string_t{text.data(), text.size()};
}

const char *last_code(tilly_diagnostics_t *diagnostics) {
    size_t count = tilly_diagnostics_count(diagnostics, TILLY_SEVERITY_ERROR);
    if (count == 0)
        return "";
    const tilly_diagnostic_t *record =
        tilly_diagnostics_at(diagnostics, count - 1);
    return (record && record->code) ? record->code : "";
}

const tilly_diagnostic_t *last_diagnostic(tilly_diagnostics_t *diagnostics) {
    size_t count = tilly_diagnostics_count(diagnostics, TILLY_SEVERITY_ERROR);
    if (count == 0)
        return nullptr;
    return tilly_diagnostics_at(diagnostics, count - 1);
}

std::string read_file(const char *path) {
    std::ifstream input(path, std::ios::binary);
    if (!input)
        return std::string();
    return std::string((std::istreambuf_iterator<char>(input)),
                       std::istreambuf_iterator<char>());
}

std::string example_path(const char *name) {
    const std::string candidates[] = {
        std::string("examples/") + name,
        std::string("../examples/") + name,
        std::string("mortarstone/tilly/examples/") + name,
    };
    for (const auto &path : candidates) {
        std::ifstream probe(path, std::ios::binary);
        if (probe)
            return path;
    }
    return candidates[0];
}

std::string read_example(const char *name) {
    return read_file(example_path(name).c_str());
}

bool same_form(const tilly_form_t *left, const tilly_form_t *right) {
    if (!left || !right)
        return left == right;
    if (text_of(tilly_form_head(left)) != text_of(tilly_form_head(right)))
        return false;
    if (text_of(tilly_form_arguments(left)) !=
        text_of(tilly_form_arguments(right)))
        return false;
    if (text_of(tilly_form_payload(left)) != text_of(tilly_form_payload(right)))
        return false;
    if (tilly_form_child_count(left) != tilly_form_child_count(right))
        return false;
    for (size_t index = 0; index < tilly_form_child_count(left); ++index) {
        if (!same_form(tilly_form_child(left, index),
                       tilly_form_child(right, index)))
            return false;
    }
    return true;
}

bool same_forest(const tilly_forms_t *left, const tilly_forms_t *right) {
    if (tilly_forms_count(left) != tilly_forms_count(right))
        return false;
    for (size_t index = 0; index < tilly_forms_count(left); ++index) {
        if (!same_form(tilly_forms_at(left, index), tilly_forms_at(right, index)))
            return false;
    }
    return true;
}

struct Fixture {
    tilly_diagnostics_t *diagnostics;
    tilly_frontend_t *frontend;

    Fixture() {
        diagnostics = tilly_diagnostics_create();
        assert(diagnostics != nullptr);
        frontend = tilly_frontend_create(diagnostics);
        assert(frontend != nullptr);
    }
    ~Fixture() {
        tilly_frontend_destroy(frontend);
        tilly_diagnostics_destroy(diagnostics);
    }
    void reset() { tilly_diagnostics_clear(diagnostics); }

    const tilly_forms_t *parse(const std::string &source,
                               const char *name = "test.tly") {
        const tilly_forms_t *forms = nullptr;
        tilly_status_t status =
            tilly_frontend_parse(frontend, S(source), name, &forms);
        assert(status == TILLY_OK);
        assert(forms != nullptr);
        return forms;
    }
};

/* ---------------------------------------------------------------------- */

void test_parse_basic() {
    Fixture fixture;
    const std::string source =
        "G:Declare(Program, type: CLI, specs: YAML){name: \"Demo\"};\n"
        "G:Import(Grammar){std.parsers.peg};\n"
        "A:Do(one, two: \"x\") {\n"
        "  B:Leaf{x};\n"
        "  B:Empty;\n"
        "};\n";
    const tilly_forms_t *forms = fixture.parse(source);

    assert(tilly_forms_count(forms) == 3);
    assert(tilly_forms_at(forms, 3) == nullptr);

    const tilly_form_t *declare = tilly_forms_at(forms, 0);
    assert(declare != nullptr);
    assert(text_of(tilly_form_head(declare)) == "G:Declare");
    assert(text_of(tilly_form_arguments(declare)) ==
           "Program, type: CLI, specs: YAML");
    assert(text_of(tilly_form_payload(declare)) == "name: \"Demo\"");
    assert(tilly_form_offset(declare) == 0);

    const tilly_form_t *import = tilly_forms_at(forms, 1);
    assert(text_of(tilly_form_head(import)) == "G:Import");
    assert(text_of(tilly_form_arguments(import)) == "Grammar");
    assert(text_of(tilly_form_payload(import)) == "std.parsers.peg");
    assert(tilly_form_offset(import) == source.find("G:Import"));

    const tilly_form_t *do_form = tilly_forms_at(forms, 2);
    assert(text_of(tilly_form_head(do_form)) == "A:Do");
    assert(tilly_form_offset(do_form) == source.find("A:Do"));
    assert(tilly_form_child_count(do_form) == 2);

    const tilly_form_t *leaf = tilly_form_child(do_form, 0);
    assert(leaf != nullptr);
    assert(text_of(tilly_form_head(leaf)) == "B:Leaf");
    assert(text_of(tilly_form_arguments(leaf)).empty());
    assert(tilly_form_arguments(leaf).data == nullptr);
    assert(text_of(tilly_form_payload(leaf)) == "x");
    assert(tilly_form_offset(leaf) == source.find("B:Leaf"));
    assert(tilly_form_child_count(leaf) == 0);
    assert(tilly_form_child(leaf, 0) == nullptr);
    assert(tilly_form_child(do_form, 7) == nullptr);

    /* Empty payload and arguments are canonical {NULL, 0}. */
    const tilly_form_t *empty = tilly_form_child(do_form, 1);
    assert(text_of(tilly_form_head(empty)) == "B:Empty");
    assert(tilly_form_arguments(empty).data == nullptr);
    assert(tilly_form_arguments(empty).size == 0);
    assert(tilly_form_payload(empty).data == nullptr);
    assert(tilly_form_payload(empty).size == 0);
    assert(tilly_form_child_count(empty) == 0);

    /* The children view borrows the same pointers as tilly_form_child. */
    const tilly_forms_t *children = tilly_form_children(do_form);
    assert(children != nullptr);
    assert(tilly_forms_count(children) == 2);
    assert(tilly_forms_at(children, 0) == leaf);
    assert(tilly_forms_at(children, 1) == empty);
    assert(tilly_form_children(nullptr) == nullptr);

    /* Source accessor and offsets. */
    tilly_string_t retained = tilly_frontend_source(fixture.frontend);
    assert(text_of(retained) == source);
    assert(tilly_frontend_error_offset(fixture.frontend) == source.size());

    /* Null argument handling must not crash. */
    assert(tilly_form_head(nullptr).data == nullptr);
    assert(tilly_form_arguments(nullptr).data == nullptr);
    assert(tilly_form_payload(nullptr).data == nullptr);
    assert(tilly_form_offset(nullptr) == 0);
    assert(tilly_form_child_count(nullptr) == 0);
}

void test_split_head() {
    Fixture fixture;
    const tilly_forms_t *forms = fixture.parse("A:Do;\n");
    const tilly_form_t *form = tilly_forms_at(forms, 0);
    tilly_string_t name_space{};
    tilly_string_t name{};
    assert(tilly_form_split_head(form, &name_space, &name) == TILLY_OK);
    assert(text_of(name_space) == "A");
    assert(text_of(name) == "Do");

    /* A head without a colon yields an empty namespace. */
    tilly_form plain;
    plain.head = "Plain";
    tilly_forms single;
    single.items.push_back(&plain);
    assert(tilly_form_split_head(&plain, &name_space, &name) == TILLY_OK);
    assert(name_space.size == 0);
    assert(name_space.data == nullptr);
    assert(text_of(name) == "Plain");
    assert(tilly_forms_count(&single) == 1);

    /* Only the first colon separates namespace and name. */
    tilly_form nested;
    nested.head = "Ns:Op:Extra";
    assert(tilly_form_split_head(&nested, &name_space, &name) == TILLY_OK);
    assert(text_of(name_space) == "Ns");
    assert(text_of(name) == "Op:Extra");

    assert(tilly_form_split_head(nullptr, &name_space, &name) ==
           TILLY_INVALID_ARGUMENT);
    assert(tilly_form_split_head(form, nullptr, &name) ==
           TILLY_INVALID_ARGUMENT);
}

void test_declaration_kinds() {
    Fixture fixture;

    {
        const tilly_forms_t *forms =
            fixture.parse("G:Declare(Program, type: CLI, specs: YAML)"
                          "{name: \"Demo\"};\nG:Import(Grammar){x};\n");
        tilly_declaration_t declaration{};
        assert(tilly_frontend_declaration(forms, &declaration,
                                          fixture.diagnostics) == TILLY_OK);
        assert(declaration.struct_size == sizeof(tilly_declaration_t));
        assert(declaration.kind == TILLY_DECLARATION_PROGRAM);
        assert(text_of(declaration.name) == "name: \"Demo\"");
        assert(declaration.alias.data == nullptr);
        assert(declaration.alias.size == 0);
        assert(text_of(declaration.arguments) ==
               "Program, type: CLI, specs: YAML");
        assert(declaration.form == tilly_forms_at(forms, 0));
    }

    fixture.reset();
    {
        const tilly_forms_t *forms =
            fixture.parse("G:Declare(Module){foo.bar.buzz};\n");
        tilly_declaration_t declaration{};
        assert(tilly_frontend_declaration(forms, &declaration,
                                          fixture.diagnostics) == TILLY_OK);
        assert(declaration.kind == TILLY_DECLARATION_MODULE);
        assert(text_of(declaration.name) == "foo.bar.buzz");
        assert(text_of(declaration.arguments) == "Module");
        assert(declaration.alias.data == nullptr);
    }

    fixture.reset();
    {
        const tilly_forms_t *forms =
            fixture.parse("G:Declare(Interface as Intf){foo.bar.buzz};\n");
        tilly_declaration_t declaration{};
        assert(tilly_frontend_declaration(forms, &declaration,
                                          fixture.diagnostics) == TILLY_OK);
        assert(declaration.kind == TILLY_DECLARATION_INTERFACE);
        assert(text_of(declaration.alias) == "Intf");
        assert(text_of(declaration.name) == "foo.bar.buzz");
    }

    fixture.reset();
    {
        const tilly_forms_t *forms = fixture.parse("G:Declare(Widget){x};\n");
        tilly_declaration_t declaration{};
        assert(tilly_frontend_declaration(forms, &declaration,
                                          fixture.diagnostics) == TILLY_REJECT);
        assert(declaration.kind == TILLY_DECLARATION_NONE);
        assert(std::strcmp(last_code(fixture.diagnostics),
                           "tilly.frontend.declaration") == 0);
    }

    fixture.reset();
    {
        const tilly_forms_t *forms = fixture.parse("G:Import(Grammar){x};\n");
        tilly_declaration_t declaration{};
        assert(tilly_frontend_declaration(forms, &declaration,
                                          fixture.diagnostics) ==
               TILLY_NOT_FOUND);
        assert(tilly_frontend_declaration(nullptr, &declaration,
                                          fixture.diagnostics) ==
               TILLY_NOT_FOUND);
        assert(tilly_frontend_declaration(forms, nullptr,
                                          fixture.diagnostics) ==
               TILLY_INVALID_ARGUMENT);
    }
}

void test_check_declaration() {
    Fixture fixture;

    {
        const tilly_forms_t *forms =
            fixture.parse("G:Declare(Module){a};\nG:Import(Grammar){x};\n");
        assert(tilly_frontend_check_declaration(forms, fixture.diagnostics) ==
               TILLY_OK);
    }

    fixture.reset();
    {
        const tilly_forms_t *forms = fixture.parse("G:Import(Grammar){x};\n");
        assert(tilly_frontend_check_declaration(forms, fixture.diagnostics) ==
               TILLY_REJECT);
        assert(std::strcmp(last_code(fixture.diagnostics),
                           "tilly.frontend.declaration.missing") == 0);
    }

    fixture.reset();
    {
        const tilly_forms_t *forms =
            fixture.parse("G:Declare(Module){a};\n"
                          "G:Import(Grammar){x};\n"
                          "G:Declare(Module){b};\n");
        assert(tilly_frontend_check_declaration(forms, fixture.diagnostics) ==
               TILLY_REJECT);
        assert(std::strcmp(last_code(fixture.diagnostics),
                           "tilly.frontend.declaration.duplicate") == 0);
    }

    fixture.reset();
    {
        const tilly_forms_t *forms = fixture.parse("G:Declare(Module){a};\n");
        assert(tilly_frontend_check_declaration(forms, fixture.diagnostics) ==
               TILLY_OK);
        assert(tilly_frontend_check_declaration(nullptr, fixture.diagnostics) ==
               TILLY_REJECT);
        assert(std::strcmp(last_code(fixture.diagnostics),
                           "tilly.frontend.declaration.missing") == 0);
    }

    /* A head without ':' is impossible to parse, so construct one directly. */
    fixture.reset();
    {
        tilly_form declare;
        declare.head = "G:Declare";
        declare.arguments = "Module";
        declare.payload = "a";
        tilly_form stray;
        stray.head = "NoColon";
        stray.offset = 23;
        tilly_forms forms;
        forms.items.push_back(&declare);
        forms.items.push_back(&stray);
        assert(tilly_frontend_check_declaration(&forms, fixture.diagnostics) ==
               TILLY_REJECT);
        assert(std::strcmp(last_code(fixture.diagnostics),
                           "tilly.frontend.head") == 0);
    }

    /* A duplicate declaration is still rejected without a leading one. */
    fixture.reset();
    {
        tilly_form import;
        import.head = "G:Import";
        tilly_form declare;
        declare.head = "G:Declare";
        declare.arguments = "Module";
        tilly_forms forms;
        forms.items.push_back(&import);
        forms.items.push_back(&declare);
        assert(tilly_frontend_check_declaration(&forms, fixture.diagnostics) ==
               TILLY_REJECT);
        assert(std::strcmp(last_code(fixture.diagnostics),
                           "tilly.frontend.declaration.duplicate") == 0);
    }
}

void test_rejections() {
    Fixture fixture;

    /* Embedded NUL. */
    {
        const char raw[] = "G:Declare(Module){a}\0;";
        tilly_string_t source{raw, sizeof(raw) - 1};
        const tilly_forms_t *forms = nullptr;
        assert(tilly_frontend_parse(fixture.frontend, source, "nul.tly",
                                    &forms) == TILLY_REJECT);
        assert(forms == nullptr);
        assert(std::strcmp(last_code(fixture.diagnostics),
                           "tilly.frontend.nul") == 0);
        assert(tilly_frontend_error_offset(fixture.frontend) == 20);
        const tilly_diagnostic_t *record =
            last_diagnostic(fixture.diagnostics);
        assert(record != nullptr && record->source != nullptr);
        assert(std::strcmp(record->source, "nul.tly") == 0);
    }

    /* Unterminated payload is a syntax error. */
    fixture.reset();
    {
        const std::string source = "G:Declare(Module{a};\n";
        const tilly_forms_t *forms = nullptr;
        assert(tilly_frontend_parse(fixture.frontend, S(source), "bad.tly",
                                    &forms) == TILLY_REJECT);
        assert(forms == nullptr);
        assert(std::strcmp(last_code(fixture.diagnostics),
                           "tilly.frontend.syntax") == 0);
        size_t offset = tilly_frontend_error_offset(fixture.frontend);
        assert(offset <= source.size());
    }

    /* A form without its terminating semicolon is accepted by the grammar. */
    fixture.reset();
    {
        const std::string source = "G:Declare(Module){a}\nG:Import(Grammar){x}\n";
        const tilly_forms_t *forms = fixture.parse(source);
        assert(tilly_forms_count(forms) == 2);
    }

    /* An empty program cannot match `forms: form`. */
    fixture.reset();
    {
        const tilly_forms_t *forms = nullptr;
        assert(tilly_frontend_parse(fixture.frontend, S(std::string()),
                                    "empty.tly", &forms) == TILLY_REJECT);
        assert(forms == nullptr);
        assert(std::strcmp(last_code(fixture.diagnostics),
                           "tilly.frontend.syntax") == 0);
    }

    /* A caller slice is not guaranteed to be NUL terminated. */
    fixture.reset();
    {
        const std::string content = "G:Declare(Module){a};\nG:Import(Grammar){x};\n";
        std::unique_ptr<char[]> exact(new char[content.size()]);
        std::memcpy(exact.get(), content.data(), content.size());
        const tilly_forms_t *forms = nullptr;
        assert(tilly_frontend_parse(
                   fixture.frontend,
                   tilly_string_t{exact.get(), content.size()}, "slice.tly",
                   &forms) == TILLY_OK);
        assert(forms != nullptr && tilly_forms_count(forms) == 2);
        assert(text_of(tilly_frontend_source(fixture.frontend)) == content);
    }

    /* Null handles are argument errors, not crashes. */
    {
        const tilly_forms_t *forms = nullptr;
        assert(tilly_frontend_parse(nullptr, S(std::string("A:B;")), "x",
                                    &forms) == TILLY_INVALID_ARGUMENT);
        assert(tilly_frontend_parse(fixture.frontend, S(std::string("A:B;")),
                                    "x", nullptr) == TILLY_INVALID_ARGUMENT);
        assert(tilly_frontend_parse_file(nullptr, "examples/Module.tly",
                                         &forms) == TILLY_INVALID_ARGUMENT);
        assert(tilly_frontend_parse_file(fixture.frontend, nullptr, &forms) ==
               TILLY_INVALID_ARGUMENT);
    }
}

void test_render_round_trip() {
    Fixture fixture;
    const std::string source =
        "G:Declare(Module){foo};\n"
        "G:Import(Grammar){std.parsers.peg};\n"
        "Proc:Run;\n"
        "A:Outer(x, y: 1) {\n"
        "  B:Inner{  spaced payload  };\n"
        "  B:Empty;\n"
        "};\n";
    const tilly_forms_t *forms = fixture.parse(source);

    tilly_owned_string_t rendered{};
    assert(tilly_frontend_render(forms, &rendered) == TILLY_OK);
    assert(rendered.owned == 1);
    std::string canonical(rendered.data, rendered.size);
    assert(canonical ==
           "G:Declare(Module){foo};\n"
           "G:Import(Grammar){std.parsers.peg};\n"
           "Proc:Run();\n"
           "A:Outer(x, y: 1){B:Inner(){  spaced payload  };\n"
           "B:Empty();};\n");

    /* Canonical output re-parses to the same forest.  A second frontend is
     * used because a parse invalidates the previous forest, including the
     * borrowed `forms` pointer. */
    Fixture reparse;
    const tilly_forms_t *again = reparse.parse(canonical, "render.tly");
    assert(same_forest(forms, again));

    tilly_owned_string_destroy(&rendered);
    assert(rendered.data == nullptr && rendered.size == 0 && rendered.owned == 0);

    /* Empty forest renders to the empty string. */
    tilly_forms empty;
    tilly_owned_string_t empty_text{};
    assert(tilly_frontend_render(&empty, &empty_text) == TILLY_OK);
    assert(empty_text.size == 0);
    tilly_owned_string_destroy(&empty_text);
    assert(tilly_frontend_render(nullptr, &empty_text) ==
           TILLY_INVALID_ARGUMENT);
}

void test_examples() {
    /* examples/Heading.tly exercises deep nesting and verbatim payloads. */
    const std::string heading = read_example("Heading.tly");
    assert(!heading.empty());

    Fixture fixture;
    const tilly_forms_t *forms =
        fixture.parse(heading, "examples/Heading.tly");
    assert(tilly_forms_count(forms) > 5);
    assert(text_of(tilly_form_head(tilly_forms_at(forms, 0))) == "G:Declare");

    tilly_declaration_t declaration{};
    assert(tilly_frontend_declaration(forms, &declaration,
                                      fixture.diagnostics) == TILLY_OK);
    assert(declaration.kind == TILLY_DECLARATION_PROGRAM);
    assert(tilly_frontend_check_declaration(forms, fixture.diagnostics) ==
           TILLY_OK);

    /* Find the nested Grammar:Rule and walk down to a payload form. */
    bool found_rule = false;
    for (size_t index = 0; index < tilly_forms_count(forms); ++index) {
        const tilly_form_t *form = tilly_forms_at(forms, index);
        if (text_of(tilly_form_head(form)) != "Proc:Define")
            continue;
        for (size_t child = 0; child < tilly_form_child_count(form); ++child) {
            const tilly_form_t *define = tilly_form_child(form, child);
            if (text_of(tilly_form_head(define)) != "Grammar:Define")
                continue;
            const tilly_form_t *rule = tilly_form_child(define, 0);
            assert(text_of(tilly_form_head(rule)) == "Grammar:Rule");
            const tilly_form_t *sequence = tilly_form_child(rule, 0);
            assert(text_of(tilly_form_head(sequence)) == "Grammar:Sequence");
            const tilly_form_t *literal = tilly_form_child(sequence, 1);
            assert(text_of(tilly_form_head(literal)) == "Grammar:Literal");
            assert(text_of(tilly_form_payload(literal)) == " ");
            found_rule = true;
        }
    }
    assert(found_rule);

    tilly_owned_string_t rendered{};
    assert(tilly_frontend_render(forms, &rendered) == TILLY_OK);
    std::string canonical(rendered.data, rendered.size);
    assert(!canonical.empty());
    assert(canonical.find("Grammar:Literal(){ }") != std::string::npos);
    assert(canonical.find("Grammar:End();") != std::string::npos);
    assert(canonical.back() == '\n');

    Fixture reparse;
    const tilly_forms_t *again =
        reparse.parse(canonical, "examples/Heading.tly.rendered");
    assert(same_forest(forms, again));
    tilly_owned_string_destroy(&rendered);

    /* examples/Module.tly is the minimal declaration shape. */
    const std::string module_path = example_path("Module.tly");
    const tilly_forms_t *module = nullptr;
    assert(tilly_frontend_parse_file(fixture.frontend, module_path.c_str(),
                                     &module) == TILLY_OK);
    assert(module != nullptr);
    assert(tilly_forms_count(module) == 1);
    tilly_declaration_t module_declaration{};
    assert(tilly_frontend_declaration(module, &module_declaration,
                                      fixture.diagnostics) == TILLY_OK);
    assert(module_declaration.kind == TILLY_DECLARATION_MODULE);
    assert(text_of(module_declaration.name) == "foo.bar.buzz");
    assert(tilly_frontend_source(fixture.frontend).size ==
           read_example("Module.tly").size());

    /* A missing file is TILLY_IO with a stable diagnostic. */
    fixture.reset();
    const tilly_forms_t *missing = nullptr;
    assert(tilly_frontend_parse_file(fixture.frontend,
                                     "examples/NoSuchFile.tly",
                                     &missing) == TILLY_IO);
    assert(missing == nullptr);
}

} // namespace

int main() {
    test_parse_basic();
    test_split_head();
    test_declaration_kinds();
    test_check_declaration();
    test_rejections();
    test_render_round_trip();
    test_examples();

    std::printf("frontend tests passed\n");
    return 0;
}
