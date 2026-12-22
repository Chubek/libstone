#include "pipeline.h"

#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    char *buffer;
    size_t size;
    int total;
} Writer;

static void write_text(Writer *writer, const char *text, size_t length) {
    if (writer->total < 0) return;
    if (length > (size_t)(INT_MAX - writer->total)) {
        writer->total = -1;
        return;
    }
    if ((size_t)writer->total < writer->size) {
        size_t remaining = writer->size - (size_t)writer->total - 1;
        size_t copy = length < remaining ? length : remaining;
        memcpy(writer->buffer + writer->total, text, copy);
        writer->buffer[writer->total + copy] = '\0';
    }
    writer->total += (int)length;
}

static void write_format(Writer *writer, const char *format, ...) {
    char text[96];
    int length;
    va_list ap;
    va_start(ap, format);
    length = vsnprintf(text, sizeof(text), format, ap);
    va_end(ap);
    if (length < 0 || (size_t)length >= sizeof(text)) {
        writer->total = -1;
        return;
    }
    write_text(writer, text, (size_t)length);
}

static void write_escaped(Writer *writer, const char *text, size_t length) {
    size_t i;
    for (i = 0; i < length; i++) {
        unsigned char byte = (unsigned char)text[i];
        switch (byte) {
            case '\\': write_text(writer, "\\\\", 2); break;
            case '"': write_text(writer, "\\\"", 2); break;
            case '\n': write_text(writer, "\\n", 2); break;
            case '\r': write_text(writer, "\\r", 2); break;
            case '\t': write_text(writer, "\\t", 2); break;
            default:
                if (byte < 0x20 || byte == 0x7f) {
                    write_format(writer, "\\x%02x", (unsigned)byte);
                } else {
                    write_text(writer, text + i, 1);
                }
                break;
        }
    }
}

static void write_quoted(Writer *writer, const char *text, size_t length) {
    write_text(writer, "\"", 1);
    write_escaped(writer, text, length);
    write_text(writer, "\"", 1);
}

static void write_call(Writer *writer, const Xtl_ILInsn *insn) {
    const Xtl_Command *cmd = insn->callCmd;
    const Xtl_WordSeg *dependency = Xtl_ILImportTarget(insn);
    size_t w;
    write_format(writer, "t%d = call ", insn->dst);
    for (w = 0; w < cmd->nwords; w++) {
        const Xtl_Word *word = &cmd->words[w];
        size_t s;
        if (w) write_text(writer, ", ", 2);
        write_text(writer, "\"", 1);
        for (s = 0; s < word->nsegs; s++) {
            const Xtl_WordSeg *seg = &word->segs[s];
            if (seg->kind == WORD_BRACED) write_text(writer, "{", 1);
            if (seg->kind == WORD_QUOTED) write_text(writer, "\\\"", 2);
            write_escaped(writer, seg->text, seg->len);
            if (seg->kind == WORD_QUOTED) write_text(writer, "\\\"", 2);
            if (seg->kind == WORD_BRACED) write_text(writer, "}", 1);
        }
        write_text(writer, "\"", 1);
    }
    if (*insn->callHead) write_format(writer, " [v%lu]", insn->callVersion);
    if (dependency) {
        write_text(writer, " [import ", 9);
        write_quoted(writer, dependency->text, dependency->len);
        write_text(writer, "]", 1);
    }
}

static void write_name(Writer *writer, const char *name) {
    size_t length = strlen(name);
    if (length && strspn(name, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ"
                               "0123456789_:-") == length) {
        write_text(writer, name, length);
    } else {
        write_quoted(writer, name, length);
    }
}

int Xtl_ILPrint(const Xtl_ILUnit *unit, char *buffer, size_t bufferSize) {
    Writer writer = { buffer, buffer ? bufferSize : 0, 0 };
    size_t i;
    if (writer.size) buffer[0] = '\0';
    if (Xtl_ILVerify(unit, NULL, 0) != 0) return -1;
    for (i = 0; i < unit->count; i++) {
        const Xtl_ILInsn *insn = &unit->insns[i];
        switch (insn->op) {
            case XTL_IL_CONST:
                write_format(&writer, "t%d = const ", insn->dst);
                write_quoted(&writer, insn->text, strlen(insn->text));
                break;
            case XTL_IL_LOADVAR:
                write_format(&writer, "t%d = loadvar ", insn->dst);
                write_name(&writer, insn->text);
                break;
            case XTL_IL_STOREVAR:
                write_text(&writer, "storevar ", 9);
                write_name(&writer, insn->text);
                write_format(&writer, ", t%d", insn->src1);
                break;
            case XTL_IL_ADD:
            case XTL_IL_SUB:
            case XTL_IL_MUL:
            case XTL_IL_DIV:
            case XTL_IL_MOD:
            case XTL_IL_AND:
            case XTL_IL_OR:
            case XTL_IL_XOR: {
                const char *name = Xtl_ILArithmeticName(insn->op);
                write_format(&writer, "t%d = %s t%d, t%d", insn->dst, name,
                             insn->src1, insn->src2);
                break;
            }
            case XTL_IL_CALL: write_call(&writer, insn); break;
            case XTL_IL_RETURN: write_format(&writer, "ret t%d", insn->src1); break;
            case XTL_IL_JUMP: write_format(&writer, "jump %zu", insn->target); break;
            case XTL_IL_JUMP_IF_FALSE:
                write_format(&writer, "jump_if_false t%d, %zu", insn->src1, insn->target);
                break;
            case XTL_IL_DONE: write_text(&writer, "done", 4); break;
        }
        if (insn->line > 0) write_format(&writer, " @%d", insn->line);
        write_text(&writer, "\n", 1);
    }
    return writer.total;
}
