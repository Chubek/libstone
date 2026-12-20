#include "sysml.h"
#include <string.h>
static int peek(Lexer *l) { return l->pos < l->length ? (unsigned char)l->source[l->pos] : 0; }
static int second(Lexer *l) { return l->pos + 1 < l->length ? (unsigned char)l->source[l->pos+1] : 0; }
static int take(Lexer *l) {
    int c = peek(l); if (!c) return 0;
    ++l->pos;
    if (c == '\r') { if (peek(l) == '\n') ++l->pos; ++l->line; l->column = 1; }
    else if (c == '\n') { ++l->line; l->column = 1; }
    else ++l->column;
    return c;
}
static bool letter(int c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }
static bool digit(int c) { return c >= '0' && c <= '9'; }
static int hex(int c) {
    if (digit(c)) return c-'0';
    if (c >= 'a' && c <= 'f') return c-'a'+10;
    if (c >= 'A' && c <= 'F') return c-'A'+10;
    return -1;
}
void lexer_init(Lexer *l, const char *s, Arena *a, Diagnostics *d) {
    *l = (Lexer){s, strlen(s), 0, 1, 1, a, d};
}
static Token finish(Lexer *l, Token t, TokenKind k) {
    t.kind = k; t.span.end = l->pos; t.length = l->pos - t.span.start; return t;
}
static Token bad(Lexer *l, Token t, const char *message) {
    t = finish(l, t, TOK_ERROR); diagnostic_add(l->diagnostics, t.span, "%s", message); return t;
}
Token lexer_next(Lexer *l) {
    for (;;) {
        int c = peek(l);
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\v' || c == '\f') { take(l); continue; }
        if (c == '/' && second(l) == '/') { while (peek(l) && peek(l) != '\n' && peek(l) != '\r') take(l); continue; }
        if (c == '/' && second(l) == '*') {
            Token t = {0}; t.span = (Span){l->pos,l->pos,l->line,l->column}; t.text = l->source+l->pos;
            take(l); take(l);
            while (peek(l) && !(peek(l) == '*' && second(l) == '/')) take(l);
            if (!peek(l)) return bad(l,t,"unterminated block comment");
            take(l); take(l); continue;
        }
        break;
    }
    Token t = {0}; t.span = (Span){l->pos,l->pos,l->line,l->column}; t.text = l->source+l->pos;
    int c = take(l);
    if (!c) return finish(l,t,TOK_EOF);
    if (letter(c)) {
        while (letter(peek(l)) || digit(peek(l))) take(l);
        t = finish(l,t,TOK_IDENT);
        static const struct { const char *word; TokenKind kind; } words[] = {
            {"type",TOK_TYPE},{"extern",TOK_EXTERN},{"fn",TOK_FN},{"let",TOK_LET},
            {"if",TOK_IF},{"then",TOK_THEN},{"else",TOK_ELSE},{"true",TOK_TRUE},
            {"false",TOK_FALSE},{"match",TOK_MATCH},{"with",TOK_WITH},{"end",TOK_END},
            {"while",TOK_WHILE},{"do",TOK_DO}
        };
        for (size_t i=0; i<sizeof(words)/sizeof(words[0]); ++i)
            if (strlen(words[i].word)==t.length && !memcmp(words[i].word,t.text,t.length)) t.kind=words[i].kind;
        return t;
    }
    if (digit(c)) {
        unsigned base = 10; uint64_t n = (unsigned)(c-'0'); bool overflow = false;
        if (c == '0' && (peek(l)=='x' || peek(l)=='X')) {
            take(l); base=16; n=0;
            if (hex(peek(l))<0) return bad(l,t,"hexadecimal literal needs a digit");
        }
        while (base==16 ? hex(peek(l))>=0 : digit(peek(l))) {
            unsigned v=(unsigned)hex(take(l));
            if (n > (UINT64_C(9223372036854775808)-v)/base) overflow=true;
            else n=n*base+v;
        }
        if (letter(peek(l)) || digit(peek(l))) {
            while (letter(peek(l)) || digit(peek(l))) take(l);
            return bad(l,t,"invalid integer suffix or digit");
        }
        if (overflow) return bad(l,t,"integer magnitude exceeds signed 64-bit range");
        t.magnitude=n; return finish(l,t,TOK_INT);
    }
    if (c == '"') {
        /* Count raw bytes in this literal, not the entire remaining file.
         * Escaped quotes do not end the scan. Decoding cannot expand it. */
        size_t end=l->pos;
        while (end<l->length && l->source[end]!='"' &&
               l->source[end]!='\n' && l->source[end]!='\r') {
            if (l->source[end]=='\\' && end+1<l->length) ++end;
            ++end;
        }
        char *s=arena_alloc(l->arena,end-l->pos+1); size_t n=0; bool error=false;
        while (peek(l) && peek(l)!='"' && peek(l)!='\n' && peek(l)!='\r') {
            int v=take(l);
            if (v=='\\') {
                if (!peek(l) || peek(l)=='\n' || peek(l)=='\r')
                    return bad(l,t,"unterminated string escape");
                v=take(l);
                switch (v) {
                case 'n': v='\n'; break; case 'r': v='\r'; break;
                case 't': v='\t'; break; case '0': v=0; break;
                case '\\': case '"': break;
                case 'x': {
                    int a=hex(peek(l)); if (a<0) { error=true; break; } take(l);
                    int b=hex(peek(l)); if (b<0) { error=true; break; } take(l);
                    v=a*16+b; break;
                }
                default: error=true; break;
                }

            }
            s[n++]=(char)v;
        }
        if (peek(l)!='"') return bad(l,t,"unterminated string literal");
        take(l); s[n]=0; t.string=s; t.string_length=n;
        if (error) return bad(l,t,"invalid string escape");
        return finish(l,t,TOK_STRING);
    }
#define ONE(ch,k) case ch: return finish(l,t,k)
#define TWO(ch,next,k1,k2) case ch: if (peek(l)==next) { take(l); return finish(l,t,k2); } return finish(l,t,k1)
    switch(c) {
    ONE('(',TOK_LPAREN); ONE(')',TOK_RPAREN); ONE('{',TOK_LBRACE); ONE('}',TOK_RBRACE);
    ONE(',',TOK_COMMA); ONE(':',TOK_COLON); ONE(';',TOK_SEMI); ONE('.',TOK_DOT);
    ONE('+',TOK_PLUS); ONE('*',TOK_STAR); ONE('/',TOK_SLASH); ONE('%',TOK_PERCENT);
    TWO('-', '>', TOK_MINUS,TOK_ARROW); TWO('!', '=',TOK_BANG,TOK_NE);
    TWO('<','=',TOK_LT,TOK_LE); TWO('>','=',TOK_GT,TOK_GE);
    TWO('|','|',TOK_PIPE,TOK_OR);
    case '=': if (peek(l)=='=') { take(l); return finish(l,t,TOK_EQEQ); }
        if (peek(l)=='>') { take(l); return finish(l,t,TOK_FATARROW); } return finish(l,t,TOK_EQ);
    case '&': if (peek(l)=='&') { take(l); return finish(l,t,TOK_AND); } break;
    }
#undef ONE
#undef TWO
    return bad(l,t,"unexpected source character");
}
const char *token_kind_name(TokenKind k) {
    static const char *names[]={"end of input","invalid token","identifier","integer","string",
        "type","extern","fn","let","if","then","else","true","false","match","with","end","while","do",
        "(",")","{","}",",",":",";",".","|","->","=>","=","+","-","*","/","%","!","==","!=","<","<=",">",">=","&&","||"};
    return (unsigned)k < sizeof(names)/sizeof(names[0]) ? names[k] : "unknown token";
}
