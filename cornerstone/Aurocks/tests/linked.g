%{
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
static int split_capture, keyword, identifier, scanner_actions;
%}
%start expr
%skip /[ \t\r\n]+/
%%
expr: expr '+' number { $$ = (void *)((uintptr_t)$1 + (uintptr_t)$3); }
    | number          { $$ = $1; }
    | 'split:' split  { $$ = $2; }
    | 'word:' word    { $$ = $2; }
    ;
number: /\d+/ {
    if ($1 == $TOKEN) $$ = (void *)(uintptr_t)strtoul($TOKEN, NULL, 10);
    aurocks_free($TOKEN);
};
split: /[0-9]+/ '2' {
    ++scanner_actions;
    if ($1 && strcmp($1, "1") == 0) $$ = &split_capture;
    aurocks_free($1);
};
word: 'if' { ++scanner_actions; $$ = &keyword; }
    | /[a-z]+/ { ++scanner_actions; $$ = &identifier; }
    ;
%%
int main(void) {
    if ((uintptr_t)parse_linked("  21 +  7 +\t14 \n") != 42) return 1;
    if ((uintptr_t)parse_expr("20+22") != 42) return 2;
    if ((uintptr_t)yyparse("42") != 42) return 3;
    const char *invalid = "42?";
    if (parse_linked(invalid) != NULL || parse_linked_error() != invalid + 2) return 4;
    if (parse_expr_error() != parse_linked_error()) return 5;
    if (yyparse("split: 12") != &split_capture || yyparse_error() || scanner_actions != 1) return 6;
    if (yyparse("word: if") != &keyword || yyparse_error() || scanner_actions != 2) return 7;
    if (yyparse("word: ifx") != &identifier || yyparse_error() || scanner_actions != 3) return 8;
    return 0;
}
