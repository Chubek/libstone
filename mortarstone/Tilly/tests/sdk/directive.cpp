/* directive.cpp test - registry, argument splitting, decoding, validation. */
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include "tilly/TillyCore.h"
#include "tilly/TillyDiagnostics.h"
#include "tilly/TillyDirective.h"

namespace {

tilly_status_t invoke_noop(tilly_executor_t *, tilly_call_t *,
                           tilly_value_t *out) {
    if (out)
        *out = tilly_value_nil();
    return TILLY_OK;
}

bool slice_equal(tilly_string_t value, const char *expected) {
    size_t size = std::strlen(expected);
    return value.size == size &&
           (size == 0 || std::memcmp(value.data, expected, size) == 0);
}

bool has_code(const tilly_diagnostics_t *diagnostics, const char *code) {
    size_t count =
        tilly_diagnostics_count(diagnostics, TILLY_SEVERITY_ERROR);
    for (size_t i = 0; i < count; ++i) {
        const tilly_diagnostic_t *record = tilly_diagnostics_at(diagnostics, i);
        if (record && record->code && std::strcmp(record->code, code) == 0)
            return true;
    }
    return false;
}

tilly_option_spec_t make_spec(const char *name, tilly_arg_kind_t kind,
                              int required) {
    tilly_option_spec_t spec{};
    spec.name.data = name;
    spec.name.size = std::strlen(name);
    spec.kind = kind;
    spec.required = required;
    return spec;
}

struct DecoderState {
    int calls = 0;
    bool reject = false;
    bool wrong_kind = false;
};

tilly_status_t custom_decoder(void *user, tilly_string_t token,
                              tilly_value_t *out) {
    auto *state = static_cast<DecoderState *>(user);
    state->calls++;
    if (state->reject)
        return TILLY_REJECT;
    if (state->wrong_kind) {
        *out = tilly_value_int(1);
        return TILLY_OK;
    }
    std::string prefixed = "custom:" + std::string(token.data, token.size);
    tilly_status_t status = TILLY_OK;
    *out = tilly_value_string(tilly_string_t{prefixed.data(), prefixed.size()},
                              &status);
    return status;
}

void test_registry(tilly_diagnostics_t *diag) {
    tilly_directive_t *registry = tilly_directive_registry_create(diag);
    assert(registry != nullptr);
    assert(tilly_directive_count(registry) == 0);
    assert(tilly_directive_at(registry, 0) == nullptr);
    assert(tilly_directive_lookup(registry, TILLY_STRING("Proc"),
                                  TILLY_STRING("Define")) == nullptr);

    tilly_option_spec_t options[] = {
        make_spec("alpha", TILLY_ARG_STRING, 1),
        make_spec("beta", TILLY_ARG_NUMBER, 0),
    };
    tilly_directive_desc_t first{};
    first.struct_size = sizeof(first);
    first.name = TILLY_STRING("Define");
    first.name_space = TILLY_STRING("Proc");
    first.flags = TILLY_DIRECTIVE_DECLARATION;
    first.options = options;
    first.option_count = 2;
    first.invoke = &invoke_noop;
    first.user = reinterpret_cast<void *>(0x1234);

    assert(tilly_directive_register(registry, &first) == TILLY_OK);
    assert(tilly_directive_count(registry) == 1);

    /* The descriptor is copied: changing the source spec must not leak in. */
    options[0].name = TILLY_STRING("changed");
    const tilly_directive_desc_t *looked = tilly_directive_lookup(
        registry, TILLY_STRING("Proc"), TILLY_STRING("Define"));
    assert(looked != nullptr);
    assert(slice_equal(looked->name, "Define"));
    assert(slice_equal(looked->name_space, "Proc"));
    assert(looked->flags == TILLY_DIRECTIVE_DECLARATION);
    assert(looked->option_count == 2);
    assert(slice_equal(looked->options[0].name, "alpha"));
    assert(looked->options[0].kind == TILLY_ARG_STRING);
    assert(looked->options[0].required == 1);
    assert(slice_equal(looked->options[1].name, "beta"));
    assert(looked->invoke == &invoke_noop);
    assert(looked->user == reinterpret_cast<void *>(0x1234));

    /* Duplicate (namespace, name) is rejected and diagnosed. */
    tilly_diagnostics_clear(diag);
    tilly_directive_desc_t duplicate = first;
    duplicate.name = TILLY_STRING("Define");
    duplicate.name_space = TILLY_STRING("Proc");
    assert(tilly_directive_register(registry, &duplicate) == TILLY_REJECT);
    assert(tilly_directive_count(registry) == 1);
    assert(has_code(diag, "tilly.directive.duplicate"));

    /* Same operation in another namespace is a distinct directive. */
    duplicate.name_space = TILLY_STRING("Other");
    assert(tilly_directive_register(registry, &duplicate) == TILLY_OK);
    assert(tilly_directive_count(registry) == 2);

    /* Names and namespaces are matched case-sensitively. */
    assert(tilly_directive_lookup(registry, TILLY_STRING("proc"),
                                  TILLY_STRING("Define")) == nullptr);
    assert(tilly_directive_lookup(registry, TILLY_STRING("Proc"),
                                  TILLY_STRING("define")) == nullptr);

    /* at() observes registration order. */
    assert(slice_equal(tilly_directive_at(registry, 0)->name_space, "Proc"));
    assert(slice_equal(tilly_directive_at(registry, 1)->name_space, "Other"));
    assert(tilly_directive_at(registry, 2) == nullptr);

    /* A global (empty namespace) directive is legal. */
    tilly_directive_desc_t global{};
    global.struct_size = sizeof(global);
    global.name = TILLY_STRING("Echo");
    global.name_space = TILLY_STRING_EMPTY;
    global.invoke = &invoke_noop;
    assert(tilly_directive_register(registry, &global) == TILLY_OK);
    assert(tilly_directive_lookup(registry, TILLY_STRING_EMPTY,
                                  TILLY_STRING("Echo")) != nullptr);

    /* Option-name copies stay stable as further directives are inserted. */
    assert(slice_equal(looked->options[0].name, "alpha"));
    assert(slice_equal(looked->options[1].name, "beta"));

    /* Unregister. */
    assert(tilly_directive_unregister(registry, TILLY_STRING("Proc"),
                                      TILLY_STRING("Define")) == TILLY_OK);
    assert(tilly_directive_count(registry) == 2);
    assert(tilly_directive_lookup(registry, TILLY_STRING("Proc"),
                                  TILLY_STRING("Define")) == nullptr);
    assert(tilly_directive_unregister(registry, TILLY_STRING("Proc"),
                                      TILLY_STRING("Define")) == TILLY_NOT_FOUND);
    assert(slice_equal(tilly_directive_at(registry, 0)->name_space, "Other"));
    assert(slice_equal(tilly_directive_at(registry, 1)->name, "Echo"));

    /* Once removed, the pair may be registered again. */
    duplicate.name_space = TILLY_STRING("Proc");
    assert(tilly_directive_register(registry, &duplicate) == TILLY_OK);
    assert(tilly_directive_count(registry) == 3);

    /* Malformed descriptors. */
    assert(tilly_directive_register(nullptr, &first) == TILLY_INVALID_ARGUMENT);
    assert(tilly_directive_register(registry, nullptr) ==
           TILLY_INVALID_ARGUMENT);
    tilly_diagnostics_clear(diag);
    tilly_directive_desc_t invalid = first;
    invalid.name = TILLY_STRING("Broken");
    invalid.options = nullptr;
    invalid.option_count = 1;
    assert(tilly_directive_register(registry, &invalid) == TILLY_REJECT);
    assert(has_code(diag, "tilly.directive.invalid"));

    tilly_directive_registry_destroy(registry);
}

void test_split(tilly_diagnostics_t *diag) {
    tilly_string_t text =
        TILLY_STRING("a, f(x, y), \"q, r\", [1, 2], {k: v}");

    assert(tilly_directive_split_args(text, nullptr, 0, diag) == 5);

    tilly_string_t slices[8];
    size_t count = tilly_directive_split_args(text, slices, 8, diag);
    assert(count == 5);
    assert(slice_equal(slices[0], "a"));
    assert(slice_equal(slices[1], "f(x, y)"));
    assert(slice_equal(slices[2], "\"q, r\""));
    assert(slice_equal(slices[3], "[1, 2]"));
    assert(slice_equal(slices[4], "{k: v}"));

    /* Capacity caps writes but not the reported count. */
    tilly_string_t small[2];
    assert(tilly_directive_split_args(text, small, 2, diag) == 5);
    assert(slice_equal(small[0], "a"));
    assert(slice_equal(small[1], "f(x, y)"));

    /* Whitespace is trimmed on each slice. */
    tilly_string_t padded = TILLY_STRING("  a  ,\t b\n ");
    assert(tilly_directive_split_args(padded, slices, 8, diag) == 2);
    assert(slice_equal(slices[0], "a"));
    assert(slice_equal(slices[1], "b"));

    /* Empty and whitespace-only text carry no arguments. */
    assert(tilly_directive_split_args(TILLY_STRING(""), nullptr, 0, diag) == 0);
    assert(tilly_directive_split_args(TILLY_STRING("   "), nullptr, 0, diag) ==
           0);

    /* A comma inside a quoted escape is not a separator. */
    tilly_string_t escaped = TILLY_STRING("\"a\\\", b\", c");
    assert(tilly_directive_split_args(escaped, slices, 8, diag) == 2);
    assert(slice_equal(slices[0], "\"a\\\", b\""));
    assert(slice_equal(slices[1], "c"));

    const size_t error = static_cast<size_t>(-1);

    tilly_diagnostics_clear(diag);
    assert(tilly_directive_split_args(TILLY_STRING("a, (b"), nullptr, 0, diag) ==
           error);
    assert(has_code(diag, "tilly.directive.arguments"));

    tilly_diagnostics_clear(diag);
    assert(tilly_directive_split_args(TILLY_STRING("a, b]"), nullptr, 0, diag) ==
           error);
    assert(has_code(diag, "tilly.directive.arguments"));

    tilly_diagnostics_clear(diag);
    assert(tilly_directive_split_args(TILLY_STRING("\"a, b"), nullptr, 0, diag) ==
           error);
    assert(has_code(diag, "tilly.directive.arguments"));

    /* Mismatched but closed delimiters are also unbalanced. */
    assert(tilly_directive_split_args(TILLY_STRING("(a]"), nullptr, 0, diag) ==
           error);
}

struct ParsedOptions {
    tilly_option_spec_t specs[7];
    tilly_directive_desc_t descriptor{};
    tilly_directive_desc_t bare{};

    ParsedOptions() {
        specs[0] = make_spec("name", TILLY_ARG_STRING, 1);
        specs[1] = make_spec("flag", TILLY_ARG_BOOLEAN, 0);
        specs[2] = make_spec("count", TILLY_ARG_NUMBER, 0);
        specs[3] = make_spec("ratio", TILLY_ARG_NUMBER, 0);
        specs[4] = make_spec("ident", TILLY_ARG_IDENTIFIER, 0);
        specs[5] = make_spec("expr", TILLY_ARG_EXPRESSION, 0);
        specs[6] = make_spec("any", TILLY_ARG_ANY, 0);

        descriptor.struct_size = sizeof(descriptor);
        descriptor.name = TILLY_STRING("Decode");
        descriptor.name_space = TILLY_STRING("Test");
        descriptor.options = specs;
        descriptor.option_count = 7;
        descriptor.invoke = &invoke_noop;

        bare.struct_size = sizeof(bare);
        bare.name = TILLY_STRING("Bare");
        bare.name_space = TILLY_STRING("Test");
        bare.invoke = &invoke_noop;
    }
};

void test_parse(tilly_diagnostics_t *diag) {
    ParsedOptions table;

    tilly_call_t call{};
    tilly_string_t text = TILLY_STRING(
        "name: \"hello, world\", flag: true, count: -42, ratio: 3.5, "
        "ident: foo.bar, any: 7");
    assert(tilly_directive_parse_args(&table.descriptor, text, nullptr, nullptr,
                                      diag, &call) == TILLY_OK);
    assert(call.arg_count == 6);
    assert(call.args != nullptr);
    assert(tilly_directive_validate(&table.descriptor, &call, diag) == TILLY_OK);

    const tilly_value_t *name = tilly_call_value(&call, "name");
    assert(name && name->kind == TILLY_VALUE_STRING);
    assert(slice_equal(name->as.string, "hello, world"));

    const tilly_arg_t *flag = tilly_call_arg(&call, TILLY_STRING("flag"));
    assert(flag && flag->kind == TILLY_ARG_BOOLEAN);
    int boolean = 0;
    assert(tilly_value_as_bool(&flag->value, &boolean) == 1 && boolean == 1);

    int64_t integer = 0;
    const tilly_arg_t *count = tilly_call_arg(&call, TILLY_STRING("count"));
    assert(count && count->kind == TILLY_ARG_NUMBER);
    assert(tilly_value_as_int(&count->value, &integer) == 1 && integer == -42);

    double real = 0.0;
    const tilly_value_t *ratio = tilly_call_value(&call, "ratio");
    assert(ratio && ratio->kind == TILLY_VALUE_REAL);
    assert(tilly_value_as_real(ratio, &real) == 1 && real == 3.5);

    const tilly_value_t *ident = tilly_call_value(&call, "ident");
    assert(ident && ident->kind == TILLY_VALUE_STRING);
    assert(slice_equal(ident->as.string, "foo.bar"));

    const tilly_arg_t *any = tilly_call_arg(&call, TILLY_STRING("any"));
    assert(any && any->kind == TILLY_ARG_ANY);
    assert(tilly_value_as_int(&any->value, &integer) == 1 && integer == 7);

    assert(tilly_call_has(&call, "name") == 1);
    assert(tilly_call_has(&call, "flag") == 1);
    assert(tilly_call_has(&call, "missing") == 0);
    assert(tilly_call_value(&call, "missing") == nullptr);
    assert(tilly_call_arg(&call, TILLY_STRING("missing")) == nullptr);
    assert(tilly_call_arg(&call, TILLY_STRING("NAME")) == nullptr);

    tilly_call_destroy(&call);
    assert(call.args == nullptr);
    assert(call.arg_count == 0);
    assert(call.struct_size == 0);

    /* A descriptor with no required options accepts empty argument text. */
    tilly_call_t empty{};
    assert(tilly_directive_parse_args(&table.bare, TILLY_STRING(""), nullptr,
                                      nullptr, diag, &empty) == TILLY_OK);
    assert(empty.arg_count == 0 && empty.args == nullptr);
    assert(tilly_directive_validate(&table.bare, &empty, diag) == TILLY_OK);
    tilly_call_destroy(&empty);

    /* Required option absent. */
    tilly_diagnostics_clear(diag);
    tilly_call_t missing{};
    assert(tilly_directive_parse_args(&table.bare, TILLY_STRING_EMPTY, nullptr,
                                      nullptr, diag,
                                      &missing) == TILLY_OK);
    assert(tilly_directive_validate(&table.descriptor, &missing, diag) ==
           TILLY_REJECT);
    assert(has_code(diag, "tilly.directive.arguments"));
    tilly_call_destroy(&missing);

    tilly_diagnostics_clear(diag);
    assert(tilly_directive_parse_args(&table.descriptor, TILLY_STRING(""),
                                      nullptr, nullptr, diag,
                                      &missing) == TILLY_REJECT);
    assert(has_code(diag, "tilly.directive.arguments"));

    /* Quoted escapes decode; empty quoted strings are values. */
    tilly_call_t escaped{};
    assert(tilly_directive_parse_args(&table.bare,
                                      TILLY_STRING("name: \"a\\\"b\", name2: x"),
                                      nullptr, nullptr, diag,
                                      &escaped) == TILLY_REJECT);
    assert(tilly_directive_parse_args(
               &table.descriptor, TILLY_STRING("name: \"\""), nullptr, nullptr,
               diag, &escaped) == TILLY_OK);
    const tilly_value_t *empty_string = tilly_call_value(&escaped, "name");
    assert(empty_string && empty_string->kind == TILLY_VALUE_STRING &&
           empty_string->as.string.size == 0);
    tilly_call_destroy(&escaped);

    /* Default decoding: false, integers with signs, reals with exponents. */
    tilly_call_t scalars{};
    assert(tilly_directive_parse_args(
               &table.descriptor,
               TILLY_STRING("name: plain, flag: false, count: +17, ratio: 1e3"),
               nullptr, nullptr, diag, &scalars) == TILLY_OK);
    boolean = 1;
    assert(tilly_value_as_bool(tilly_call_value(&scalars, "flag"), &boolean) ==
               1 &&
           boolean == 0);
    integer = 0;
    assert(tilly_value_as_int(tilly_call_value(&scalars, "count"), &integer) ==
               1 &&
           integer == 17);
    real = 0.0;
    assert(tilly_value_as_real(tilly_call_value(&scalars, "ratio"), &real) == 1 &&
           real == 1000.0);
    tilly_call_destroy(&scalars);

    /* Rejections. */
    struct RejectCase {
        const char *text;
        const char *code;
    };
    const RejectCase rejects[] = {
        {"name: \"a\", name: \"b\"", "tilly.directive.duplicate"},
        {"name: \"a\", zzz: 1", "tilly.directive.arguments"},
        {"name:", "tilly.directive.arguments"},
        {": 1", "tilly.directive.arguments"},
        {"name: \"a\", flag: hello", "tilly.directive.arguments"},
        {"name: \"a\", count: nope", "tilly.directive.arguments"},
        {"name: \"a\", ident: 42", "tilly.directive.arguments"},
        {"name \"a\"", "tilly.directive.arguments"},
        {"name: \"a\", (x", "tilly.directive.arguments"},
        {"name: 1e", "tilly.directive.arguments"},
    };
    for (const RejectCase &reject : rejects) {
        tilly_diagnostics_clear(diag);
        tilly_call_t rejected{};
        tilly_status_t status = tilly_directive_parse_args(
            &table.descriptor, tilly_string_t{reject.text,
                                              std::strlen(reject.text)},
            nullptr, nullptr, diag, &rejected);
        assert(status == TILLY_REJECT);
        assert(has_code(diag, reject.code));
        assert(rejected.args == nullptr && rejected.arg_count == 0);
    }

    /* Invalid inputs. */
    assert(tilly_directive_parse_args(nullptr, TILLY_STRING(""), nullptr,
                                      nullptr, diag, &call) ==
           TILLY_INVALID_ARGUMENT);
    assert(tilly_directive_parse_args(&table.descriptor, TILLY_STRING(""),
                                      nullptr, nullptr, diag, nullptr) ==
           TILLY_INVALID_ARGUMENT);
}

void test_custom_decoder(tilly_diagnostics_t *diag) {
    tilly_option_spec_t spec = make_spec("value", TILLY_ARG_STRING, 1);
    tilly_directive_desc_t descriptor{};
    descriptor.struct_size = sizeof(descriptor);
    descriptor.name = TILLY_STRING("Custom");
    descriptor.name_space = TILLY_STRING("Test");
    descriptor.options = &spec;
    descriptor.option_count = 1;
    descriptor.invoke = &invoke_noop;

    DecoderState state;
    tilly_call_t call{};
    assert(tilly_directive_parse_args(
               &descriptor, TILLY_STRING("value: anything!"), &custom_decoder,
               &state, diag, &call) == TILLY_OK);
    assert(state.calls == 1);
    const tilly_value_t *value = tilly_call_value(&call, "value");
    assert(value && value->kind == TILLY_VALUE_STRING);
    assert(slice_equal(value->as.string, "custom:anything!"));
    assert(tilly_directive_validate(&descriptor, &call, diag) == TILLY_OK);
    tilly_call_destroy(&call);

    /* Decoder failures propagate. */
    state = DecoderState();
    state.reject = true;
    assert(tilly_directive_parse_args(&descriptor, TILLY_STRING("value: x"),
                                      &custom_decoder, &state, diag,
                                      &call) == TILLY_REJECT);
    assert(call.args == nullptr);

    /* A decoder that produces the wrong shape is rejected. */
    state = DecoderState();
    state.wrong_kind = true;
    assert(tilly_directive_parse_args(&descriptor, TILLY_STRING("value: x"),
                                      &custom_decoder, &state, diag,
                                      &call) == TILLY_REJECT);
    assert(call.args == nullptr);
}

void test_validate(tilly_diagnostics_t *diag) {
    ParsedOptions table;
    tilly_value_t text_value = tilly_value_string_cstr("hello", nullptr);

    tilly_arg_t args[3]{};
    args[0].name = TILLY_STRING("name");
    args[0].kind = TILLY_ARG_STRING;
    args[0].value = text_value;

    tilly_call_t call{};
    call.struct_size = sizeof(call);
    call.args = args;
    call.arg_count = 1;
    assert(tilly_directive_validate(&table.descriptor, &call, diag) == TILLY_OK);

    /* Missing required option. */
    tilly_diagnostics_clear(diag);
    call.arg_count = 0;
    assert(tilly_directive_validate(&table.descriptor, &call, diag) ==
           TILLY_REJECT);
    assert(has_code(diag, "tilly.directive.arguments"));

    /* Unknown argument. */
    call.args = args;
    call.arg_count = 2;
    args[1].name = TILLY_STRING("bogus");
    args[1].kind = TILLY_ARG_STRING;
    args[1].value = tilly_value_nil();
    tilly_diagnostics_clear(diag);
    assert(tilly_directive_validate(&table.descriptor, &call, diag) ==
           TILLY_REJECT);
    assert(has_code(diag, "tilly.directive.arguments"));

    /* Kind mismatch: BOOLEAN spec with a STRING argument. */
    args[1].name = TILLY_STRING("flag");
    args[1].kind = TILLY_ARG_STRING;
    tilly_diagnostics_clear(diag);
    assert(tilly_directive_validate(&table.descriptor, &call, diag) ==
           TILLY_REJECT);
    assert(has_code(diag, "tilly.directive.arguments"));

    /* BOOLEAN accepts a BOOLEAN argument. */
    args[1].kind = TILLY_ARG_BOOLEAN;
    assert(tilly_directive_validate(&table.descriptor, &call, diag) == TILLY_OK);

    /* NUMBER accepts NUMBER, not STRING. */
    args[1].name = TILLY_STRING("count");
    args[1].kind = TILLY_ARG_STRING;
    assert(tilly_directive_validate(&table.descriptor, &call, diag) ==
           TILLY_REJECT);
    args[1].kind = TILLY_ARG_NUMBER;
    assert(tilly_directive_validate(&table.descriptor, &call, diag) == TILLY_OK);

    /* ANY accepts every kind. */
    args[1].name = TILLY_STRING("any");
    for (tilly_arg_kind_t kind :
         {TILLY_ARG_ANY, TILLY_ARG_STRING, TILLY_ARG_NUMBER, TILLY_ARG_BOOLEAN,
          TILLY_ARG_IDENTIFIER, TILLY_ARG_EXPRESSION}) {
        args[1].kind = kind;
        assert(tilly_directive_validate(&table.descriptor, &call, diag) ==
               TILLY_OK);
    }

    /* EXPRESSION accepts only STRING or ANY. */
    args[1].name = TILLY_STRING("expr");
    args[1].kind = TILLY_ARG_STRING;
    assert(tilly_directive_validate(&table.descriptor, &call, diag) == TILLY_OK);
    args[1].kind = TILLY_ARG_ANY;
    assert(tilly_directive_validate(&table.descriptor, &call, diag) == TILLY_OK);
    args[1].kind = TILLY_ARG_NUMBER;
    assert(tilly_directive_validate(&table.descriptor, &call, diag) ==
           TILLY_REJECT);

    /* Null inputs. */
    assert(tilly_directive_validate(nullptr, &call, diag) ==
           TILLY_INVALID_ARGUMENT);
    assert(tilly_directive_validate(&table.descriptor, nullptr, diag) ==
           TILLY_INVALID_ARGUMENT);

    tilly_value_destroy(&text_value);
}

} // namespace

int main() {
    tilly_diagnostics_t *diagnostics = tilly_diagnostics_create();
    assert(diagnostics != nullptr);

    test_registry(diagnostics);
    test_split(diagnostics);
    test_parse(diagnostics);
    test_custom_decoder(diagnostics);
    test_validate(diagnostics);

    /* Destroying null handles is safe. */
    tilly_directive_registry_destroy(nullptr);
    tilly_call_destroy(nullptr);

    tilly_diagnostics_destroy(diagnostics);
    std::puts("directive tests passed");
    return 0;
}
