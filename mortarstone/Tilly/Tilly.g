%{
#include "TillyAST.h"
static tilly_ast_arena *arena;
typedef struct Forms { struct Forms *prev; tilly_ast_form_t form; size_t count; } Forms;
static Forms *append(Forms *, tilly_ast_form_t);
static tilly_ast_form_seq items(Forms *);
static char *keep(char *);
static tilly_ast_form_t make(char *, char *, char *, Forms *, size_t);
static tilly_ast_form_t make_meta(char *, size_t);
%}
%%
%start tilly_program
%skip /([ \t\r\n]+|--[^\n]*|#[ \t][^\n]*)+/
tilly_program: forms { $$ = tilly_ast_make_program(arena, items($1)); };
forms: forms form { $$ = append($1,$2); }
     | form { $$ = append(NULL,$1); };
form: node ';' { $$ = $1; } | node { $$ = $1; };
node: /([A-Za-z_][A-Za-z_0-9]*:(Literal|Regex|Until|Eval|System|Exec|SystemCall|LoadLib)|SExpr:(Parse|Render))/ args /\{[^{}]*\}/ { glr_skip(&save); $$ = make(keep($1),$2,$3,NULL,(size_t)(save.s-save.begin)); }
    | /%\{([^}\`"']|\\.|`([^`\\]|\\.)*`|"([^"\\]|\\.)*"|'([^'\\]|\\.)*')*\}/ { glr_skip(&save); $$ = make_meta($1,(size_t)(save.s-save.begin)); }
    | head args '{' forms '}' { glr_skip(&save); $$ = make($1,$2,NULL,$4,(size_t)(save.s-save.begin)); }
    | head args /\{[^{}]*\}/ { glr_skip(&save); $$ = make($1,$2,$3,NULL,(size_t)(save.s-save.begin)); }
    | head args { glr_skip(&save); $$ = make($1,$2,NULL,NULL,(size_t)(save.s-save.begin)); };
head: /[A-Za-z_][A-Za-z_0-9]*:[A-Za-z_][A-Za-z_0-9]*/ { $$ = keep($1); };
args: group { glr_skip(&save); const char *end=attempt.s; while(end>save.s && end[-1]!=')') --end; size_t n=(size_t)(end-save.s); char *copy=tilly_ast_arena_alloc(arena,n+1); if(copy){memcpy(copy,save.s,n);copy[n]=0;} $$=copy; }
    | %empty { $$ = NULL; };
group: '(' pieces ')' ;
pieces: pieces piece | %empty ;
piece: group | /"[^"\n]*"/ | /[^()" \t\r\n]+/ ;

%%
static Forms *append(Forms *prev, tilly_ast_form_t form) {
    Forms *f = tilly_ast_arena_alloc(arena,sizeof(*f));
    if (f) { f->prev=prev; f->form=form; f->count=prev ? prev->count+1 : 1; }
    return f;
}
static tilly_ast_form_seq items(Forms *f) {
    tilly_ast_form_seq seq=tilly_ast_form_seq_new(arena,f ? f->count : 0);
    size_t i=seq.length;
    if (!arena->error) for (; f; f=f->prev) seq.items[--i]=f->form;
    return seq;
}
/* Nonterminal results must survive speculative alternatives. */
static char *keep(char *s) {
    size_t n=strlen(s)+1;
    char *copy=tilly_ast_arena_alloc(arena,n);
    if (copy) memcpy(copy,s,n);
    aurocks_free(s);
    return copy;
}
static tilly_ast_string_t inside(char *s) {
    return tilly_ast_string_copy(arena,s ? s+1 : "",s ? strlen(s)-2 : 0);
}
static tilly_ast_form_t make(char *head,char *args,char *payload,Forms *children,size_t offset) {
    tilly_ast_form_t form=tilly_ast_Form(arena,tilly_ast_identifier(arena,head),inside(args),
                                      inside(payload),items(children),offset);
    aurocks_free(payload);
    return form;
}
static tilly_ast_form_t make_meta(char *token, size_t offset) {
    tilly_ast_form_t form = tilly_ast_Form(arena, tilly_ast_identifier(arena,"%meta"),
      inside(NULL), inside(token+1), items(NULL), offset);
    aurocks_free(token);
    return form;
}
tilly_ast_program_t tilly_parse(const char *text,tilly_ast_arena *owner,size_t *offset) {
    arena=owner;
    tilly_ast_program_t p=parse_tilly_program(text);
    const char *err=parse_tilly_program_error();
    *offset=err ? (size_t)(err-text) : 0;
    arena=NULL;
    return owner->error ? NULL : p;
}
