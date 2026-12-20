#include <txl_dialect.h>

struct XtlDialect dialect =
{
    .Grammar =
        "program  ::= expr EOF ;                         \n"
        "expr     ::= number                              \n"
        "           | binary expr expr                    \n"
        "           | unary expr                          \n"
        "           | '(' expr ')' ;                      \n"
        "binary   ::= '+' | '-' | '*' | '/' | '%' | '^' ;\n"
        "unary    ::= 'neg' | 'abs' | 'sqrt'              \n"
        "           | 'sin' | 'cos' | 'tan'               \n"
        "           | 'log' | 'exp' ;                     \n"
        "number   ::= digit+ ('.' digit+)? ;              \n"
        "digit    ::= [0-9] ;                             \n",

    .Summary = "A Polish notation calculator",
    .Type    = XTL_DIALECT_EBNF,
};
