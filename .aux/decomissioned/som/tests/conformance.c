#include "som.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define COUNT(items) (sizeof(items) / sizeof((items)[0]))

typedef enum {
    INTEGER_RESULT, DOUBLE_RESULT, STRING_RESULT, SYMBOL_RESULT,
    CLASS_RESULT, RECEIVER_RESULT
} result_kind;

typedef struct {
    const char *class_name;
    const char *selector;
    result_kind kind;
    union {
        int64_t integer;
        double real;
        const char *text;
    } expected;
} test_case;

#define INT_CASE(cls, selector, value) {cls, selector, INTEGER_RESULT, {.integer = value}}
#define REAL_CASE(cls, selector, value) {cls, selector, DOUBLE_RESULT, {.real = value}}
#define TEXT_CASE(cls, selector, kind, value) {cls, selector, kind, {.text = value}}
#define SELF_CASE(cls, selector) {cls, selector, RECEIVER_RESULT, {.integer = 0}}

static const test_case programs[] = {
    INT_CASE("Conformance", "inheritance", 5233),
    TEXT_CASE("Conformance", "classSide", STRING_RESULT, "base-middle79"),
    INT_CASE("Conformance", "closures", 1432),
    INT_CASE("Conformance", "nonLocalReturn", 402),
    INT_CASE("Conformance", "sendOrder", 12363),
    INT_CASE("Conformance", "keywords", 42),
    INT_CASE("Conformance", "reflectedSuper", 17),
    INT_CASE("Conformance", "reflectedMethod", 26),
    INT_CASE("Conformance", "missingSend", 2445),
    INT_CASE("Conformance", "missingGlobal", 28),
    INT_CASE("Conformance", "escapedReturn", 71),
    INT_CASE("Conformance", "collections", 143),
    REAL_CASE("Conformance", "coercion", 2.75)
};

/*
 * Additional cases run the original SOM-st/SOM files, selected from
 * TestSuite/BasicInterpreterTests. Expected types and values come from
 * SOM-st/PySOM tests/test_basic_interpreter.py (50f0cee5684b1).
 * The selection omits the library-dependent Hash fixture, ObjectCreation's
 * million allocations, NumberOfTests (suite metadata), and Self (invalid
 * assignment probes disabled in the upstream PySOM case table).
 */
static const test_case upstream[] = {
    INT_CASE("MethodCall", "test", 42),
    INT_CASE("MethodCall", "test2", 42),
    INT_CASE("NonLocalReturn", "test1", 42),
    INT_CASE("NonLocalReturn", "test2", 43),
    INT_CASE("NonLocalReturn", "test3", 3),
    INT_CASE("NonLocalReturn", "test4", 42),
    INT_CASE("NonLocalReturn", "test5", 22),
    INT_CASE("Blocks", "testArg1", 42),
    INT_CASE("Blocks", "testArg2", 77),
    INT_CASE("Blocks", "testArgAndLocal", 8),
    INT_CASE("Blocks", "testArgAndContext", 8),
    INT_CASE("Blocks", "testEmptyZeroArg", 1),
    INT_CASE("Blocks", "testEmptyOneArg", 1),
    INT_CASE("Blocks", "testEmptyTwoArg", 1),
    SELF_CASE("Return", "testReturnSelf"),
    SELF_CASE("Return", "testReturnSelfImplicitly"),
    SELF_CASE("Return", "testNoReturnReturnsSelf"),
    INT_CASE("Return", "testBlockReturnsImplicitlyLastValue", 4),
    INT_CASE("IfTrueIfFalse", "test", 42),
    INT_CASE("IfTrueIfFalse", "test2", 33),
    INT_CASE("IfTrueIfFalse", "test3", 4),
    TEXT_CASE("IfTrueIfFalse", "testIfTrueTrueResult", CLASS_RESULT, "Integer"),
    TEXT_CASE("IfTrueIfFalse", "testIfTrueFalseResult", CLASS_RESULT, "Nil"),
    TEXT_CASE("IfTrueIfFalse", "testIfFalseTrueResult", CLASS_RESULT, "Nil"),
    TEXT_CASE("IfTrueIfFalse", "testIfFalseFalseResult", CLASS_RESULT, "Integer"),
    TEXT_CASE("CompilerSimplification", "testReturnConstantSymbol", SYMBOL_RESULT, "constant"),
    INT_CASE("CompilerSimplification", "testReturnConstantInt", 42),
    SELF_CASE("CompilerSimplification", "testReturnSelf"),
    SELF_CASE("CompilerSimplification", "testReturnSelfImplicitly"),
    INT_CASE("CompilerSimplification", "testReturnArgumentN", 55),
    INT_CASE("CompilerSimplification", "testReturnArgumentA", 44),
    TEXT_CASE("CompilerSimplification", "testSetField", SYMBOL_RESULT, "foo"),
    INT_CASE("CompilerSimplification", "testGetField", 40),
    INT_CASE("Arrays", "testEmptyToInts", 3),
    INT_CASE("Arrays", "testPutAllInt", 5),
    TEXT_CASE("Arrays", "testPutAllNil", CLASS_RESULT, "Nil"),
    INT_CASE("Arrays", "testPutAllBlock", 3),
    INT_CASE("Arrays", "testNewWithAll", 1),
    INT_CASE("BlockInlining", "testNoInlining", 1),
    INT_CASE("BlockInlining", "testOneLevelInlining", 1),
    INT_CASE("BlockInlining", "testOneLevelInliningWithLocalShadowTrue", 2),
    INT_CASE("BlockInlining", "testOneLevelInliningWithLocalShadowFalse", 1),
    INT_CASE("BlockInlining", "testShadowDoesntStoreWrongLocal", 33),
    TEXT_CASE("BlockInlining", "testShadowDoesntReadUnrelated", CLASS_RESULT, "Nil"),
    INT_CASE("BlockInlining", "testBlockNestedInIfTrue", 2),
    INT_CASE("BlockInlining", "testBlockNestedInIfFalse", 42),
    INT_CASE("BlockInlining", "testStackDisciplineTrue", 1),
    INT_CASE("BlockInlining", "testStackDisciplineFalse", 2),
    INT_CASE("BlockInlining", "testDeepNestedInlinedIfTrue", 3),
    INT_CASE("BlockInlining", "testDeepNestedInlinedIfFalse", 42),
    INT_CASE("BlockInlining", "testDeepNestedBlocksInInlinedIfTrue", 5),
    INT_CASE("BlockInlining", "testDeepNestedBlocksInInlinedIfFalse", 43),
    INT_CASE("BlockInlining", "testDeepDeepNestedTrue", 9),
    INT_CASE("BlockInlining", "testDeepDeepNestedFalse", 43),
    INT_CASE("BlockInlining", "testToDoNestDoNestIfTrue", 2),
    REAL_CASE("NonLocalVars", "testWriteDifferentTypes", 3.75),
    INT_CASE("Regressions", "testSymbolEquality", 1),
    INT_CASE("Regressions", "testSymbolReferenceEquality", 1),
    INT_CASE("Regressions", "testUninitializedLocal", 1),
    INT_CASE("Regressions", "testUninitializedLocalInBlock", 1),
    INT_CASE("BinaryOperation", "test", 11)
};

static void check_cases(som_vm *vm, som_value instance, const test_case *cases,
                        size_t count, size_t *failures) {
    for (size_t i = 0; i < count; ++i) {
        const test_case *test = &cases[i];
        som_value receiver = instance ? instance : som_load_class(vm, test->class_name);
        som_value result = receiver ? som_send(vm, receiver, test->selector, 0, NULL) : NULL;
        if (!result) {
            fprintf(stderr, "%s>>%s: %s\n", test->class_name, test->selector, som_error(vm));
            ++*failures;
            continue;
        }

        int64_t integer;
        double real;
        const char *text;
        switch (test->kind) {
        case INTEGER_RESULT:
            if (som_get_int(result, &integer) && integer == test->expected.integer)
                continue;
            fprintf(stderr, "expected Integer %" PRId64, test->expected.integer);
            break;
        case DOUBLE_RESULT:
            if (som_type(result) == SOM_DOUBLE && som_get_double(result, &real) &&
                real == test->expected.real)
                continue;
            fprintf(stderr, "expected Double %.17g", test->expected.real);
            break;
        case STRING_RESULT:
        case SYMBOL_RESULT:
            text = som_get_string(result);
            if (som_type(result) == (test->kind == SYMBOL_RESULT ? SOM_SYMBOL : SOM_STRING) &&
                text && strcmp(text, test->expected.text) == 0)
                continue;
            fprintf(stderr, "expected %s %s", test->kind == SYMBOL_RESULT ? "Symbol" : "String",
                    test->expected.text);
            break;
        case CLASS_RESULT:
            if (result == som_global(vm, test->expected.text))
                continue;
            fprintf(stderr, "expected class %s", test->expected.text);
            break;
        case RECEIVER_RESULT:
            if (result == receiver)
                continue;
            fputs("expected the original receiver", stderr);
            break;
        }
        fprintf(stderr, " from %s>>%s", test->class_name, test->selector);
        if (som_get_int(result, &integer))
            fprintf(stderr, ", got Integer %" PRId64, integer);
        else if (som_get_double(result, &real))
            fprintf(stderr, ", got Double %.17g", real);
        else if ((text = som_get_string(result)))
            fprintf(stderr, ", got text %s", text);
        fprintf(stderr, " (SOM kind %d)\n", som_type(result));
        ++*failures;
    }
}

typedef struct {
    char text[256];
    size_t length;
} output;

static int capture(void *context, const char *text, size_t length) {
    output *out = context;
    if (length >= sizeof(out->text) - out->length)
        return 0;
    memcpy(out->text + out->length, text, length);
    out->length += length;
    out->text[out->length] = '\0';
    return 1;
}

static size_t check_programs(const char *directory) {
    static const char expected[] =
        "5233\nbase-middle79\n1432\n402\n12363\n42\n17\n26\n2445\n28\n71\n143\n2.75\n";
    output out = {0};
    som_config conf = som_defaults();
    conf.write = capture;
    conf.context = &out;
    som_vm *vm = som_create(&conf);
    size_t failures = 0;
    if (!vm) {
        fputs("cannot create conformance VM\n", stderr);
        return 1;
    }

    som_value cls = som_set_classpath(vm, 1, &directory) ? som_load_class(vm, "Conformance") : NULL;
    som_value instance = cls ? som_send(vm, cls, "new", 0, NULL) : NULL;
    if (!instance) {
        fprintf(stderr, "%s: cannot instantiate Conformance: %s\n", directory, som_error(vm));
        som_destroy(vm);
        return 1;
    }

    check_cases(vm, instance, programs, COUNT(programs), &failures);
    som_value args = som_array(vm, 1);
    if (!args || !som_put(args, 1, som_string(vm, "Conformance")) || !som_run(vm, cls, args)) {
        fprintf(stderr, "Conformance>>run: %s\n", som_error(vm));
        ++failures;
    } else if (strcmp(out.text, expected) != 0) {
        fprintf(stderr, "Conformance>>run: expected output:\n%sactual output:\n%s", expected, out.text);
        ++failures;
    }
    som_destroy(vm);
    return failures;
}

static size_t check_upstream(const char *directory) {
    som_vm *vm = som_create(NULL);
    size_t failures = 0;
    if (!vm) {
        fputs("cannot create upstream fixture VM\n", stderr);
        return 1;
    }
    if (som_set_classpath(vm, 1, &directory))
        check_cases(vm, NULL, upstream, COUNT(upstream), &failures);
    else {
        fprintf(stderr, "%s: %s\n", directory, som_error(vm));
        ++failures;
    }
    som_destroy(vm);
    return failures;
}

int main(int argc, char **argv) {
    if (argc != 2 && argc != 3) {
        fprintf(stderr, "usage: %s FIXTURE_DIR [UPSTREAM_BASIC_INTERPRETER_TESTS_DIR]\n", argv[0]);
        return EXIT_FAILURE;
    }

    size_t failures = check_programs(argv[1]);
    if (argc == 3)
        failures += check_upstream(argv[2]);
    if (failures) {
        fprintf(stderr, "SOM conformance: %zu failed checks\n", failures);
        return EXIT_FAILURE;
    }
    printf("SOM conformance: %zu local checks passed", COUNT(programs) + 1);
    if (argc == 3)
        printf(", %zu upstream cases passed", COUNT(upstream));
    putchar('\n');
    return EXIT_SUCCESS;
}
