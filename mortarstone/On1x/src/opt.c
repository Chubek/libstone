#include "opt.h"

static bool integer_result(TokenKind op, int64_t a, int64_t b, int64_t *z) {
    switch (op) {
    case TOK_PLUS: return !__builtin_add_overflow(a, b, z);
    case TOK_MINUS: return !__builtin_sub_overflow(a, b, z);
    case TOK_STAR: return !__builtin_mul_overflow(a, b, z);
    case TOK_SLASH: case TOK_PERCENT:
        if (!b || (a == INT64_MIN && b == -1)) return false;
        *z = op == TOK_SLASH ? a / b : a % b;
        return true;
    default: return false;
    }
}

size_t opt_fold_literals(Expr *e) {
    if (!e) return 0;
    size_t n = 0;
    switch (e->kind) {
    case EX_UNARY: {
        n += opt_fold_literals(e->as.unary.operand);
        Expr *v = e->as.unary.operand;
        if (e->as.unary.op == TOK_MINUS && v->kind == EX_INT &&
            v->as.integer != INT64_MIN) {
            int64_t z = -v->as.integer;
            e->kind = EX_INT; e->as.integer = z; ++n;
        } else if (e->as.unary.op == TOK_BANG && v->kind == EX_BOOL) {
            bool z = !v->as.boolean;
            e->kind = EX_BOOL; e->as.boolean = z; ++n;
        }
        break;
    }
    case EX_BINARY: {
        n += opt_fold_literals(e->as.binary.left);
        n += opt_fold_literals(e->as.binary.right);
        Expr *a = e->as.binary.left, *b = e->as.binary.right;
        int64_t z;
        if (a->kind == EX_INT && b->kind == EX_INT &&
            integer_result(e->as.binary.op, a->as.integer, b->as.integer, &z)) {
            e->kind = EX_INT; e->as.integer = z; ++n;
        }
        break;
    }
    case EX_LET:
        n += opt_fold_literals(e->as.let.value);
        n += opt_fold_literals(e->as.let.body); break;
    case EX_BLOCK: case EX_TUPLE:
        for (size_t i = 0; i < e->as.list.count; ++i)
            n += opt_fold_literals(e->as.list.items[i]);
        break;
    case EX_IF:
        n += opt_fold_literals(e->as.conditional.condition);
        n += opt_fold_literals(e->as.conditional.then_branch);
        n += opt_fold_literals(e->as.conditional.else_branch); break;
    case EX_FN: n += opt_fold_literals(e->as.fn.body); break;
    case EX_CALL:
        n += opt_fold_literals(e->as.call.callee);
        for (size_t i = 0; i < e->as.call.count; ++i)
            n += opt_fold_literals(e->as.call.args[i]);
        break;
    case EX_MATCH:
        n += opt_fold_literals(e->as.match.subject);
        for (size_t i = 0; i < e->as.match.count; ++i)
            n += opt_fold_literals(e->as.match.arms[i].body);
        break;
    case EX_WHILE:
        n += opt_fold_literals(e->as.loop.condition);
        n += opt_fold_literals(e->as.loop.body); break;
    case EX_INT: case EX_BOOL: case EX_UNIT: case EX_STRING: case EX_VAR: break;
    }
    return n;
}
