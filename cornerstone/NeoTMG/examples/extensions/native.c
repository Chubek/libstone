#include "neotmg_plugin.h"

#include <stdlib.h>
#include <string.h>

static int fail(const struct neotmg_call *call, const char *message)
{
    call->error(call->host_context, message, strlen(message));
    return NEOTMG_ERROR;
}

static int matches(struct neotmg_bytes value, const char *literal)
{
    return value.data && value.size == strlen(literal) &&
           (value.size == 0 || memcmp(value.data, literal, value.size) == 0);
}

/* The whole grammar is a literal prefix. A successful parse emits the
 * remaining input verbatim. This grammar has no start rules or render mode. */
static int prefix(void *context, const struct neotmg_call *call)
{
    (void)context;
    if (!call->data.data || !call->arg.data)
        return fail(call, "prefix parser needs grammar and input");

    size_t length = call->data.size;
    const unsigned char *input = call->arg.data;
    if (call->arg.size < length ||
        (length != 0 && memcmp(input, call->data.data, length) != 0))
        return fail(call, "input does not match the grammar prefix");

    return call->write(call->host_context, input + length, call->arg.size - length);
}

static int loud(void *context, const struct neotmg_call *call)
{
    (void)context;
    if (matches(call->data, "reject"))
        return call->write(call->host_context, "fail", 4);

    const unsigned char *input = call->data.data;
    unsigned char upper[256];
    for (size_t offset = 0; offset < call->data.size;) {
        size_t length = call->data.size - offset;
        if (length > sizeof(upper))
            length = sizeof(upper);
        for (size_t i = 0; i < length; ++i) {
            unsigned char byte = input[offset + i];
            upper[i] = byte >= 'a' && byte <= 'z' ? byte - 'a' + 'A' : byte;
        }
        if (call->write(call->host_context, upper, length) != NEOTMG_OK)
            return NEOTMG_ERROR;
        offset += length;
    }
    return NEOTMG_OK;
}

static int surround(void *context, const struct neotmg_call *call)
{
    (void)context;
    if (!call->arg.data)
        return fail(call, "surround needs a delimiter");
    if (call->write(call->host_context, call->arg.data, call->arg.size) != NEOTMG_OK ||
        call->write(call->host_context, call->data.data, call->data.size) != NEOTMG_OK)
        return NEOTMG_ERROR;
    return call->write(call->host_context, call->arg.data, call->arg.size);
}

/* Select instructions for a tiny IR with two constants: zero and one. */
static int select_constant(void *context, const struct neotmg_call *call)
{
    (void)context;
    if (call->arg.data && !matches(call->arg, "x86-64"))
        return fail(call, "constant selector supports only x86-64");

    const char *instruction;
    if (matches(call->data, "zero"))
        instruction = "\txorl %eax, %eax\n";
    else if (matches(call->data, "one"))
        instruction = "\tmovl $1, %eax\n";
    else
        return fail(call, "constant selector expects zero or one");

    const char header[] =
        ".text\n.globl neotmg_constant\n.type neotmg_constant, @function\nneotmg_constant:\n";
    const char footer[] =
        "\tret\n.size neotmg_constant, .-neotmg_constant\n.section .note.GNU-stack,\"\",@progbits\n";
    if (call->write(call->host_context, header, sizeof(header) - 1) != NEOTMG_OK ||
        call->write(call->host_context, instruction, strlen(instruction)) != NEOTMG_OK)
        return NEOTMG_ERROR;
    return call->write(call->host_context, footer, sizeof(footer) - 1);
}

/* Limit each allocation the bridge performs on behalf of this plugin. */
static void *allocate(void *context, size_t size)
{
    (void)context;
    return size <= 64 * 1024 ? malloc(size) : NULL;
}

static void release(void *context, void *memory)
{
    (void)context;
    free(memory);
}

static const struct neotmg_entry entries[] = {
    {NEOTMG_ROLE_PARSER, "prefix", prefix},
    {NEOTMG_ROLE_ACTION, "loud", loud},
    {NEOTMG_ROLE_PASS, "surround", surround},
    {NEOTMG_ROLE_SELECTOR, "constant", select_constant}
};

const struct neotmg_plugin *neotmg_plugin_v1(void)
{
    static const struct neotmg_plugin plugin = {
        .abi_version = NEOTMG_ABI_VERSION,
        .struct_size = sizeof(struct neotmg_plugin),
        .entries = entries,
        .entry_count = sizeof(entries) / sizeof(entries[0]),
        .allocate = allocate,
        .release = release
    };
    return &plugin;
}
