#define MULIB_IMPL_VFS
#define MULIB_IMPL_SYSFS
#define MULIB_IMPL_DEVFS
#define MULIB_IMPL_PARSEC
#define MULIB_IMPL_UDEV
#include "mulib-udev.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static mulib_udev_rules rules, saved_rules;
static mulib_udev_rules_result result, saved_result;

static const char *
result_env(const mulib_udev_rules_result *value, const char *key)
{
    for (size_t i = 0; i < value->env_count; ++i)
        if (!strcmp(value->env[i].key, key))
            return value->env[i].value;
    return NULL;
}

typedef struct attr_fixture
{
    unsigned calls;
    unsigned fail;
} attr_fixture;

static int
provide(char *value, size_t capacity, size_t *length, const char *text)
{
    size_t n = strlen(text);
    if (n >= capacity) return 0;
    memcpy(value, text, n + 1);
    if (length) *length = n;
    return 1;
}

static int
attr_callback(void *user, int parent, const char *name, char *value,
              size_t capacity, size_t *length)
{
    attr_fixture *fixture = (attr_fixture *)user;
    ++fixture->calls;
    if (fixture->fail) return -1;
    if (!parent && !strcmp(name, "vendor")) return provide(value, capacity, length, "ACME\n");
    if (parent && !strcmp(name, "serial")) return provide(value, capacity, length, "1234\n");
    if (!strcmp(name, "present")) return provide(value, capacity, length, "1");
    return 0;
}

static const char basic_rules[] =
    "# an initial comment\n"
    "\n"
    "KERNEL==\"sd*\", SUBSYSTEM==\"block\", ACTION==\"add\", \\\n"
    "  ENV{DEVTYPE}==\"disk\", SYMLINK+=\"disk/by-id/foo\", \\\n"
    "  TAG+=\"seat\", ENV{FOO}=\"bar\", NAME=\"mydisk\"\n"
    "KERNEL==\"sd*\", TAG+=\"seat\", TAG-=\"seat\", ENV{FOO}+=\"baz\", \\\n"
    "  ENV{FOO}-=\"bar\", SYMLINK+=\"disk/by-label/data\", \\\n"
    "  SYMLINK-=\"disk/by-id/foo\", MODE=\"0660\"\n"
    "KERNEL==\"sd*\", ENV{FOO}:=\"final\", ENV{FOO}=\"ignored\", \\\n"
    "  NAME:=\"finalname\", NAME=\"ignored\"\n"
    "KERNEL==\"sd*\", RUN+=\"/bin/true\", IMPORT{program}=\"/bin/false\", \\\n"
    "  OWNER=\"root\", GROUP=\"disk\", WAIT_FOR=\"/dev/x\"\n"
    "KERNEL==\"sda\", ATTR{vendor}==\"ACME\", ATTRS{serial}==\"1234\", \\\n"
    "  TEST{present}==\"\"\n"
    "KERNEL==\"sda\", ATTR{vendor}==\"MISS\", ENV{MISSED}=\"1\"\n"
    "KERNEL==\"sda\", ATTR{vendor}!=\"OTHER\", TEST{absent}!=\"\", \\\n"
    "  ENV{NEG}=\"yes\"\n";

static void
parsing(void)
{
    const char empty[] = "# only a comment\n\n   \n";
    const char crlf[] = "KERNEL==\"sda\", \\\r\nSUBSYSTEM==\"block\"\r\n";
    mulib_udev_rules_error error;
    mulib_udev_rules scratch;

    memset(&error, 0xAA, sizeof(error));
    assert(mulib_udev_rules_parse(basic_rules, sizeof(basic_rules) - 1, &rules, &error) == MULIB_UDEV_OK);
    assert(rules.count == 7);
    assert(error.code == MULIB_UDEV_RULES_ERROR_NONE && !error.line && !error.column);
    assert(rules.lines[0].count == 8 && rules.lines[1].count == 8);
    assert(rules.lines[2].count == 5 && rules.lines[3].count == 6);
    assert(rules.lines[4].count == 4 && rules.lines[5].count == 3);
    assert(rules.lines[6].count == 4);
    assert(rules.lines[0].clauses[0].key == MULIB_UDEV_RULES_KEY_KERNEL);
    assert(rules.lines[0].clauses[0].op == MULIB_UDEV_RULES_OP_MATCH);
    assert(!strcmp(rules.lines[0].clauses[0].value, "sd*"));
    assert(rules.lines[0].clauses[3].key == MULIB_UDEV_RULES_KEY_ENV);
    assert(!strcmp(rules.lines[0].clauses[3].argument, "DEVTYPE"));
    assert(rules.lines[1].clauses[2].op == MULIB_UDEV_RULES_OP_DEL);
    assert(rules.lines[2].clauses[1].op == MULIB_UDEV_RULES_OP_SET_FINAL);
    assert(rules.lines[3].clauses[1].key == MULIB_UDEV_RULES_KEY_RUN);
    assert(!strcmp(rules.lines[3].clauses[1].value, "/bin/true"));
    assert(rules.lines[4].clauses[1].key == MULIB_UDEV_RULES_KEY_ATTR);
    assert(!strcmp(rules.lines[4].clauses[1].argument, "vendor"));
    assert(rules.lines[4].clauses[2].key == MULIB_UDEV_RULES_KEY_ATTRS);

    assert(mulib_udev_rules_parse(empty, sizeof(empty) - 1, &scratch, &error) == MULIB_UDEV_OK);
    assert(!scratch.count && error.code == MULIB_UDEV_RULES_ERROR_NONE);
    assert(mulib_udev_rules_parse(crlf, sizeof(crlf) - 1, &scratch, &error) == MULIB_UDEV_OK);
    assert(scratch.count == 1 && scratch.lines[0].count == 2);
}

static void
evaluation(void)
{
    mulib_udev_rules_variable variable = { "DEVTYPE", "disk" };
    mulib_udev_rules_context context;
    attr_fixture fixture = { 0, 0 };
    mulib_udev_db_record record;

    assert(mulib_udev_rules_parse(basic_rules, sizeof(basic_rules) - 1, &rules, NULL) == MULIB_UDEV_OK);
    context.sysname = "sda";
    context.subsystem = "block";
    context.driver = "sd";
    context.action = "add";
    context.env = &variable;
    context.env_count = 1;
    context.attr = attr_callback;
    context.user = &fixture;
    assert(mulib_udev_rules_eval(&rules, &context, &result) == MULIB_UDEV_OK);
    assert(result.matched_lines == 6);
    assert(result.applied == 15);
    assert(result.inert == 6);
    assert(result.env_count == 3);
    assert(result_env(&result, "DEVTYPE") && !strcmp(result_env(&result, "DEVTYPE"), "disk"));
    assert(result_env(&result, "FOO") && !strcmp(result_env(&result, "FOO"), "final"));
    assert(result_env(&result, "NEG") && !strcmp(result_env(&result, "NEG"), "yes"));
    assert(!result_env(&result, "MISSED"));
    assert(!result.tag_count);
    assert(result.symlink_count == 1);
    assert(!strcmp(result.symlinks[0], "disk/by-label/data"));
    assert(result.name_set && !strcmp(result.name, "finalname"));
    assert(fixture.calls == 6);

    memset(&record, 0, sizeof(record));
    memcpy(record.path, "/devices/sda", sizeof("/devices/sda"));
    assert(mulib_udev_rules_store(&result, &record) == MULIB_UDEV_OK);
    assert(!strcmp(record.path, "/devices/sda"));
    assert(!strcmp(mulib_udev_db_get(&record, "DEVTYPE"), "disk"));
    assert(!strcmp(mulib_udev_db_get(&record, "FOO"), "final"));
    assert(!strcmp(mulib_udev_db_get(&record, "NEG"), "yes"));
    assert(!mulib_udev_db_get(&record, "MISSED"));
    assert(!mulib_udev_db_get(&record, "TAG"));
    assert(!strcmp(mulib_udev_db_get(&record, "SYMLINK"), "disk/by-label/data"));
    assert(!strcmp(mulib_udev_db_get(&record, "NAME"), "finalname"));

    saved_result = result;
    fixture.calls = 0;
    fixture.fail = 1;
    assert(mulib_udev_rules_eval(&rules, &context, &result) == MULIB_UDEV_EIO);
    assert(!memcmp(&result, &saved_result, sizeof(result)));
}

static void
operators(void)
{
    const char text[] =
        "KERNEL==\"a\", KERNEL!=\"b\", ENV{A}=\"1\", ENV{A}+=\"2\", "
        "ENV{A}-=\"2\", ENV{A}:=\"3\"\n";
    mulib_udev_rules_context context;
    assert(mulib_udev_rules_parse(text, sizeof(text) - 1, &rules, NULL) == MULIB_UDEV_OK);
    assert(rules.count == 1 && rules.lines[0].count == 6);
    assert(rules.lines[0].clauses[0].op == MULIB_UDEV_RULES_OP_MATCH);
    assert(rules.lines[0].clauses[1].op == MULIB_UDEV_RULES_OP_NOMATCH);
    assert(rules.lines[0].clauses[2].op == MULIB_UDEV_RULES_OP_SET);
    assert(rules.lines[0].clauses[3].op == MULIB_UDEV_RULES_OP_ADD);
    assert(rules.lines[0].clauses[4].op == MULIB_UDEV_RULES_OP_DEL);
    assert(rules.lines[0].clauses[5].op == MULIB_UDEV_RULES_OP_SET_FINAL);
    memset(&context, 0, sizeof(context));
    context.sysname = "a";
    assert(mulib_udev_rules_eval(&rules, &context, &result) == MULIB_UDEV_OK);
    assert(result_env(&result, "A") && !strcmp(result_env(&result, "A"), "3"));
}

static void
quoting(void)
{
    const char text[] =
        "ENV{Q}=\"a\\\"b\\\\c\\n\\t\\s\\x41\\,d\"\n"
        "ENV{U}=a\\ b\\,c\n"
        "ENV{H}=\"x#y\"\n";
    const char expected[] = "a\"b\\c\n\t A,d";
    mulib_udev_rules_context context;
    memset(&context, 0, sizeof(context));
    assert(mulib_udev_rules_parse(text, sizeof(text) - 1, &rules, NULL) == MULIB_UDEV_OK);
    assert(rules.count == 3);
    assert(!strcmp(rules.lines[0].clauses[0].value, expected));
    assert(!strcmp(rules.lines[1].clauses[0].value, "a b,c"));
    assert(!strcmp(rules.lines[2].clauses[0].value, "x#y"));
    assert(mulib_udev_rules_eval(&rules, &context, &result) == MULIB_UDEV_OK);
    assert(!strcmp(result_env(&result, "Q"), expected));
    assert(!strcmp(result_env(&result, "U"), "a b,c"));
    assert(!strcmp(result_env(&result, "H"), "x#y"));
}

static void
duplicates(void)
{
    const char text[] =
        "KERNEL==\"sda\", KERNEL==\"sd*\", ENV{FOO}=\"a\", ENV{FOO}=\"b\", "
        "TAG+=\"x\", TAG+=\"x\"\n";
    mulib_udev_rules_context context;
    memset(&context, 0, sizeof(context));
    context.sysname = "sda";
    assert(mulib_udev_rules_parse(text, sizeof(text) - 1, &rules, NULL) == MULIB_UDEV_OK);
    assert(rules.lines[0].count == 6);
    assert(mulib_udev_rules_eval(&rules, &context, &result) == MULIB_UDEV_OK);
    assert(result.matched_lines == 1);
    assert(result.applied == 4);
    assert(!strcmp(result_env(&result, "FOO"), "b"));
    assert(result.tag_count == 1 && !strcmp(result.tags[0], "x"));
}

static void
malformed(void)
{
    static const struct
    {
        const char *text;
        size_t line;
        mulib_udev_rules_error_code code;
    } cases[] = {
        { "KERNEL==\"x\"\nBAD==\"y\"\n", 2, MULIB_UDEV_RULES_ERROR_KEY },
        { "UNKNOWN==\"x\"\n", 1, MULIB_UDEV_RULES_ERROR_KEY },
        { "KERNEL=\"x\"\n", 1, MULIB_UDEV_RULES_ERROR_OPERATOR },
        { "KERNEL==\"x\",\n", 1, MULIB_UDEV_RULES_ERROR_SYNTAX },
        { "KERNEL==\"x\\q\"\n", 1, MULIB_UDEV_RULES_ERROR_ESCAPE },
        { "ENV==\"x\"\n", 1, MULIB_UDEV_RULES_ERROR_KEY },
        { "KERNEL{x}==\"x\"\n", 1, MULIB_UDEV_RULES_ERROR_KEY },
        { "ENV{}==\"x\"\n", 1, MULIB_UDEV_RULES_ERROR_KEY },
        { "KERNEL==\"x\" junk\n", 1, MULIB_UDEV_RULES_ERROR_VALUE },
        { "KERNEL==\"sda\", \\\nSUBSYSTEM??\"block\"\n", 1, MULIB_UDEV_RULES_ERROR_OPERATOR }
    };
    mulib_udev_rules_error error;
    const char valid[] = "KERNEL==\"sda\"\n";

    assert(mulib_udev_rules_parse(valid, sizeof(valid) - 1, &rules, NULL) == MULIB_UDEV_OK);
    saved_rules = rules;
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i)
    {
        memset(&error, 0, sizeof(error));
        assert(mulib_udev_rules_parse(cases[i].text, strlen(cases[i].text), &rules, &error) == MULIB_UDEV_INVALID);
        assert(!memcmp(&rules, &saved_rules, sizeof(rules)));
        assert(error.line == cases[i].line && error.code == cases[i].code);
        assert(error.column);
    }
    memset(&error, 0xAA, sizeof(error));
    assert(mulib_udev_rules_parse(valid, sizeof(valid) - 1, &rules, &error) == MULIB_UDEV_OK);
    assert(error.code == MULIB_UDEV_RULES_ERROR_NONE && !error.line && !error.column);
}

static void
limits(void)
{
    char text[8192], overlong[MULIB_UDEV_RULES_LINE_MAX + 32];
    char many[1024], clauses[1024];
    size_t n;
    mulib_udev_rules_error error;
    mulib_udev_rules_context context;

    assert(mulib_udev_rules_parse("KERNEL==\"sda\"\n", 13, &rules, NULL) == MULIB_UDEV_OK);
    saved_rules = rules;

    n = 0;
    memcpy(overlong + n, "KERNEL==\"", 9);
    n += 9;
    memset(overlong + n, 'a', sizeof(overlong) - n - 2);
    n = sizeof(overlong) - 2;
    overlong[n++] = '"';
    overlong[n++] = '\n';
    assert(mulib_udev_rules_parse(overlong, n, &rules, &error) == MULIB_UDEV_LIMIT);
    assert(error.code == MULIB_UDEV_RULES_ERROR_LIMIT);
    assert(!memcmp(&rules, &saved_rules, sizeof(rules)));

    n = 0;
    memcpy(text + n, "ENV{X}=\"", 8);
    n += 8;
    memset(text + n, 'a', MULIB_UDEV_RULES_VALUE_CAP + 32);
    n += MULIB_UDEV_RULES_VALUE_CAP + 32;
    text[n++] = '"';
    text[n++] = '\n';
    assert(mulib_udev_rules_parse(text, n, &rules, &error) == MULIB_UDEV_LIMIT);
    assert(error.code == MULIB_UDEV_RULES_ERROR_LIMIT);
    assert(!memcmp(&rules, &saved_rules, sizeof(rules)));

    n = 0;
    memcpy(text + n, "ENV{", 4);
    n += 4;
    memset(text + n, 'A', MULIB_UDEV_RULES_ARG_CAP + 16);
    n += MULIB_UDEV_RULES_ARG_CAP + 16;
    memcpy(text + n, "}=\"v\"\n", 7);
    n += 7;
    assert(mulib_udev_rules_parse(text, n, &rules, &error) == MULIB_UDEV_LIMIT);
    assert(!memcmp(&rules, &saved_rules, sizeof(rules)));

    n = 0;
    for (unsigned i = 0; i < MULIB_UDEV_RULES_LINES_MAX + 1; ++i)
        n += (size_t)snprintf(many + n, sizeof(many) - n, "ENV{K%u}=\"v\"\n", i);
    assert(mulib_udev_rules_parse(many, n, &rules, &error) == MULIB_UDEV_LIMIT);
    assert(error.code == MULIB_UDEV_RULES_ERROR_LIMIT);
    assert(!memcmp(&rules, &saved_rules, sizeof(rules)));

    n = 0;
    for (unsigned i = 0; i < MULIB_UDEV_RULES_CLAUSES_MAX + 1; ++i)
        n += (size_t)snprintf(clauses + n, sizeof(clauses) - n, "%sENV{K%u}=\"v\"",
                              i ? ", " : "", i);
    clauses[n++] = '\n';
    assert(mulib_udev_rules_parse(clauses, n, &rules, &error) == MULIB_UDEV_LIMIT);
    assert(!memcmp(&rules, &saved_rules, sizeof(rules)));

    assert(mulib_udev_rules_parse("KERNEL==\"x\"\n", MULIB_UDEV_RULES_TEXT_MAX + 1, &rules, &error) == MULIB_UDEV_LIMIT);
    assert(!memcmp(&rules, &saved_rules, sizeof(rules)));

    assert(mulib_udev_rules_parse("ENV{A}=\"1\"\n", 11, &rules, NULL) == MULIB_UDEV_OK);
    memset(&context, 0, sizeof(context));
    assert(mulib_udev_rules_eval(&rules, &context, &result) == MULIB_UDEV_OK);
    saved_result = result;

    n = 0;
    for (unsigned i = 0; i < MULIB_UDEV_RULES_ENV_MAX + 1; ++i)
        n += (size_t)snprintf(text + n, sizeof(text) - n, "ENV{K%u}=\"v\"%s", i,
                              (i == MULIB_UDEV_RULES_ENV_MAX) ? "\n"
                              : ((i % MULIB_UDEV_RULES_CLAUSES_MAX) == MULIB_UDEV_RULES_CLAUSES_MAX - 1) ? "\n" : ", ");
    assert(mulib_udev_rules_parse(text, n, &rules, NULL) == MULIB_UDEV_OK);
    assert(mulib_udev_rules_eval(&rules, &context, &result) == MULIB_UDEV_LIMIT);
    assert(!memcmp(&result, &saved_result, sizeof(result)));

    n = 0;
    for (unsigned i = 0; i < MULIB_UDEV_RULES_TAG_MAX; ++i)
        n += (size_t)snprintf(text + n, sizeof(text) - n, "%sTAG+=\"t%u\"",
                              i ? ", " : "", i);
    memcpy(text + n, "\nTAG+=\"overflow\"\n", sizeof("\nTAG+=\"overflow\"\n"));
    n += sizeof("\nTAG+=\"overflow\"\n") - 1;
    assert(mulib_udev_rules_parse(text, n, &rules, NULL) == MULIB_UDEV_OK);
    assert(mulib_udev_rules_eval(&rules, &context, &result) == MULIB_UDEV_LIMIT);
    assert(!memcmp(&result, &saved_result, sizeof(result)));

    n = 0;
    for (unsigned i = 0; i < MULIB_UDEV_RULES_SYMLINK_MAX; ++i)
        n += (size_t)snprintf(text + n, sizeof(text) - n, "%sSYMLINK+=\"s%u\"",
                              i ? ", " : "", i);
    memcpy(text + n, "\nSYMLINK+=\"overflow\"\n", sizeof("\nSYMLINK+=\"overflow\"\n"));
    n += sizeof("\nSYMLINK+=\"overflow\"\n") - 1;
    assert(mulib_udev_rules_parse(text, n, &rules, NULL) == MULIB_UDEV_OK);
    assert(mulib_udev_rules_eval(&rules, &context, &result) == MULIB_UDEV_LIMIT);
    assert(!memcmp(&result, &saved_result, sizeof(result)));
}

static void
inert(void)
{
    const char text[] =
        "KERNEL==\"sda\", RUN+=\"/bin/rm -rf /tmp/mulib-udev-sentinel\", "
        "IMPORT{program}=\"/bin/false\"\n"
        "KERNEL==\"sda\", OWNER=\"nobody\", GROUP=\"nogroup\", MODE=\"0000\", "
        "WAIT_FOR=\"/dev/sda\"\n";
    mulib_udev_rules_context context;
    memset(&context, 0, sizeof(context));
    context.sysname = "sda";
    assert(mulib_udev_rules_parse(text, sizeof(text) - 1, &rules, NULL) == MULIB_UDEV_OK);
    assert(mulib_udev_rules_eval(&rules, &context, &result) == MULIB_UDEV_OK);
    assert(result.matched_lines == 2);
    assert(result.applied == 0 && result.inert == 6);
    assert(!result.env_count && !result.tag_count && !result.symlink_count);
    assert(!result.name_set && !result.name[0]);
    assert(!strcmp(rules.lines[0].clauses[1].value, "/bin/rm -rf /tmp/mulib-udev-sentinel"));
}

static void
record_limits(void)
{
    mulib_udev_db_record record, saved_record;
    memset(&record, 0, sizeof(record));
    record.count = 32;
    for (unsigned i = 0; i < 32; ++i)
    {
        (void)snprintf(record.properties[i].key, sizeof(record.properties[i].key), "K%u", i);
        memcpy(record.properties[i].value, "v", 2);
    }
    saved_record = record;
    assert(mulib_udev_rules_parse("ENV{X}=\"1\"\n", 11, &rules, NULL) == MULIB_UDEV_OK);
    {
        mulib_udev_rules_context context;
        memset(&context, 0, sizeof(context));
        assert(mulib_udev_rules_eval(&rules, &context, &result) == MULIB_UDEV_OK);
    }
    assert(mulib_udev_rules_store(&result, &record) == MULIB_UDEV_LIMIT);
    assert(!memcmp(&record, &saved_record, sizeof(record)));
}

int
main(void)
{
    parsing();
    evaluation();
    operators();
    quoting();
    duplicates();
    malformed();
    limits();
    inert();
    record_limits();
    return 0;
}
