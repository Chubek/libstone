%{
/*
 * Markdown.g -- scannerless Aurocks reader for the Pandoc-shaped Markdown.asdl.
 * Build: perl asdl.pl --header Markdown.h Markdown.asdl
 *        perl aurocks.pl --no-strpool Markdown.g > Markdown.c
 *        cc -std=c11 -c Markdown.c
 * Public API: markdown_parse(arena, UTF-8 NUL-terminated source, error_offset).
 * The caller initializes/destroys the arena; serialize parser calls.
 * No global skip: Markdown's whitespace and line boundaries are significant.
 * Supported dialect: ATX/Setext, paragraphs, breaks, three-character fences,
 * four-space code, simple lists and definitions, quotes, pipe tables, line
 * blocks, figures, fenced divs, inline styles, links, notes, simple citations,
 * raw HTML, TeX math, and a scalar/list subset of YAML metadata.
 * Not a full Pandoc reader: reference/link/footnote resolution, automatic IDs,
 * arbitrary fence lengths, full nested list indentation, grid/multiline
 * tables, complete YAML, smart delimiter flanking, multiline HTML and citation
 * processing require additional grammar/reader passes.
 * The semantic actions call only ASDL constructors and small AST/value
 * assembly helpers; there is no hand-written fallback parser.
 */
#include "Markdown.h"
#include <limits.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>

static markdown_arena *md_a;

/* Immutable reverse accumulator: safe when an alternative is abandoned.
 * All intermediate values and final AST nodes are owned by the ASDL arena. */
typedef struct md_list {
    struct md_list *prev;
    void *val;
    size_t n;
} md_list;
static md_list *md_push(md_list *xs, void *val) {
    md_list *p = markdown_arena_alloc(md_a, sizeof(*p));
    if (!p) return NULL;
    p->prev = xs; p->val = val; p->n = xs ? xs->n + 1 : 1;
    return p;
}
static md_list *md_prepend(void *first, md_list *rest) {
    md_list *rev=NULL, *out=md_push(NULL,first);
    for (;rest;rest=rest->prev) rev=md_push(rev,rest->val);
    for (;rev;rev=rev->prev) out=md_push(out,rev->val);
    return out;
}
#define MD_SEQ(T) \
static markdown_##T##_seq md_##T##s(md_list *p) { \
    markdown_##T##_seq s = markdown_##T##_seq_new(md_a, p ? p->n : 0); \
    for (size_t i = s.length; i && p; p = p->prev) \
        s.items[--i] = (markdown_##T##_t)p->val; \
    return s; \
}
MD_SEQ(mukdown)
MD_SEQ(inline_list)
MD_SEQ(list_item)
MD_SEQ(definition_item)
MD_SEQ(tblrow)
MD_SEQ(tblcell)
MD_SEQ(colspec)
MD_SEQ(citation)
MD_SEQ(meta_entry)
MD_SEQ(meta_value)
#undef MD_SEQ

static markdown_string_t md_s(const char *s) {
    return markdown_string_copy(md_a, s, strlen(s));
}
static markdown_string_t md_capture(char *s) {
    markdown_string_t out = s ? md_s(s) : md_s("");
    aurocks_free(s);
    return out;
}
static markdown_string_t md_trim_capture(char *s) {
    size_t n = s ? strlen(s) : 0, k = 0;
    while (k < n && (s[k] == ' ' || s[k] == '\t')) ++k;
    while (n > k && (s[n-1] == ' ' || s[n-1] == '\t')) --n;
    markdown_string_t out = markdown_string_copy(md_a, s ? s+k : "", n-k);
    aurocks_free(s); return out;
}
static int md_ws(markdown_inline_t i) {
    if (!i || i->kind != markdown_Str_kind || !i->v.Str.text.length) return 0;
    for (size_t j=0; j<i->v.Str.text.length; ++j)
        if (i->v.Str.text.data[j] != ' ' && i->v.Str.text.data[j] != '\t') return 0;
    return 1;
}
static int md_backslash(markdown_inline_t i) {
    return i && i->kind == markdown_Str_kind && i->v.Str.text.length == 1
        && i->v.Str.text.data[0] == '\\';
}
/* Normalize lexical whitespace while constructing the inline sequence.
 * Preserve explicit hard breaks (two trailing spaces or a trailing slash). */
static markdown_inline_seq md_inlines(md_list *p, int line) {
    markdown_inline_seq s = markdown_inline_seq_new(md_a, p ? p->n : 0);
    for (size_t i = s.length; i && p; p=p->prev) s.items[--i] = p->val;
    if (!s.length) return s;
    size_t start=0, end=s.length, w=0;
    while (start<end && md_ws(s.items[start])) ++start;
    int hard=0;
    if (end>start && md_ws(s.items[end-1])) {
        hard=line && s.items[end-1]->v.Str.text.length>=2;
        --end;
    } else if (line && end>start && md_backslash(s.items[end-1])) {
        hard=1; --end;
    }
    for (size_t j=start; j<end; ++j) {
        markdown_inline_t n=s.items[j];
        if (md_ws(n)) {
            if (!w || s.items[w-1]->kind == markdown_Space_kind) continue;
            n=markdown_Space(md_a);
        }
        if (!n) return (markdown_inline_seq){0};
        s.items[w++]=n;
    }
    if (hard && w) s.items[w++]=markdown_LineBreak(md_a);
    s.length=w;
    return s;
}
static markdown_inline_t md_text(char *s) {
    return markdown_Str(md_a, md_capture(s));
}
static markdown_inline_t md_escape(char *s) {
    markdown_inline_t n=markdown_Str(md_a, markdown_string_copy(md_a,s+1,strlen(s+1)));
    aurocks_free(s); return n;
}
static markdown_attr_t md_none_attr(void) {
    return markdown_make_attr(md_a, md_s(""), (markdown_string_seq){0},
                              (markdown_key_value_seq){0});
}
typedef struct md_attr_part {
    int tag; markdown_string_t s; markdown_key_value_t kv;
} md_attr_part;
static md_attr_part *md_attr_text(int tag,char *s) {
    md_attr_part *p=markdown_arena_alloc(md_a,sizeof(*p));
    if (p) { p->tag=tag; p->s=md_capture(s); p->kv=NULL; }
    else aurocks_free(s);
    return p;
}
static md_attr_part *md_attr_kv(char *k,char *v,int quoted) {
    md_attr_part *p=markdown_arena_alloc(md_a,sizeof(*p));
    markdown_string_t key=md_capture(k);
    size_t n=strlen(v);
    markdown_string_t value=markdown_string_copy(md_a,v+quoted,n-2*quoted);
    aurocks_free(v);
    if (p) { p->tag=2; p->kv=markdown_make_key_value(md_a,key,value); }
    return p;
}
static markdown_attr_t md_attrs(md_list *p) {
    size_t nc=0,nk=0;
    markdown_string_t id=md_s("");
    for (md_list *q=p;q;q=q->prev) {
        md_attr_part *a=q->val; if (!a) return NULL;
        nc+=(a->tag==1); nk+=(a->tag==2);
        if (a->tag==0 && !id.length) id=a->s;
    }
    markdown_string_seq cs=markdown_string_seq_new(md_a,nc);
    markdown_key_value_seq ks=markdown_key_value_seq_new(md_a,nk);
    if (md_a->error) return NULL;
    for (;p;p=p->prev) {
        md_attr_part *a=p->val;
        if (a->tag==1) cs.items[--nc]=a->s;
        if (a->tag==2) ks.items[--nk]=a->kv;
    }
    return markdown_make_attr(md_a,id,cs,ks);
}
static markdown_attr_t md_lang(char *s) {
    return md_attrs(md_push(NULL,md_attr_text(1,s)));
}
static markdown_target_t md_target(char *url,char *title) {
    markdown_string_t u=md_capture(url), t=md_s("");
    if (title) {
        size_t n=strlen(title);
        t=markdown_string_copy(md_a,title+1,n-2);
        aurocks_free(title);
    }
    return markdown_make_target(md_a,u,t);
}
static markdown_mukdown_seq md_one_block(markdown_mukdown_t b) {
    markdown_mukdown_seq s=markdown_mukdown_seq_new(md_a,1);
    if (s.length) s.items[0]=b;
    return s;
}
static markdown_mukdown_t md_para(md_list *p) {
    return markdown_Para(md_a,md_inlines(p,1));
}
static markdown_list_item_t md_item(md_list *p) {
    return markdown_ListItem(md_a,md_one_block(markdown_Plain(md_a,md_inlines(p,0))));
}
/* Join adjacent ordinary paragraph lines, never across a blank line or
 * non-paragraph block. This is AST construction, not a second parser. */
static markdown_mukdown_seq md_blocks(md_list *p) {
    markdown_mukdown_seq s=md_mukdowns(p);
    if (md_a->error) return (markdown_mukdown_seq){0};
    size_t w=0;
    for (size_t i=0;i<s.length;) {
        markdown_mukdown_t b=s.items[i++];
        if (!b) continue; /* explicit blank-line separator */
        if (b->kind!=markdown_Para_kind) { s.items[w++]=b; continue; }
        size_t end=i, total=b->v.Para.elts.length;
        while (end<s.length && s.items[end] && s.items[end]->kind==markdown_Para_kind) {
            total+=1+s.items[end]->v.Para.elts.length; ++end;
        }
        if (end!=i) {
            markdown_inline_seq seq=markdown_inline_seq_new(md_a,total);
            if (md_a->error) return (markdown_mukdown_seq){0};
            size_t k=0;
            for (size_t j=i-1;j<end;++j) {
                markdown_inline_seq part=s.items[j]->v.Para.elts;
                if (k && seq.items[k-1]->kind!=markdown_LineBreak_kind)
                    seq.items[k++]=markdown_SoftBreak(md_a);
                if (part.length) memcpy(seq.items+k,part.items,part.length*sizeof(*part.items));
                k+=part.length;
            }
            seq.length=k; b=markdown_Para(md_a,seq);
        }
        s.items[w++]=b; i=end;
    }
    s.length=w; return s;
}
static markdown_mukdown_t md_header(char *marks,md_list *p,markdown_attr_t a) {
    size_t n=strlen(marks); while (n && marks[n-1]!='#') --n;
    size_t k=0; while (k<n && marks[k]!='#') ++k;
    aurocks_free(marks);
    markdown_inline_seq seq=md_inlines(p,0);
    if(seq.length) {
        markdown_inline_t last=seq.items[seq.length-1];
        if(last && last->kind==markdown_Str_kind) {
            markdown_string_t text=last->v.Str.text;
            size_t j=0; while(j<text.length && text.data[j]=='#') ++j;
            if(j==text.length && j && (seq.length==1 ||
               seq.items[seq.length-2]->kind==markdown_Space_kind))
                seq.length-=seq.length==1 ? 1 : 2;
        }
    }
    return markdown_Header(md_a,(markdown_int_t)(n-k),a,seq);
}
static markdown_list_attrs_t md_listattr(char *s) {
    char *end; long long n=strtoll(s,&end,10);
    markdown_list_number_delim_t delim=*end==')'?markdown_OneParen:markdown_Period;
    aurocks_free(s);
    return markdown_make_list_attrs(md_a,n,markdown_Decimal,delim);
}
typedef struct md_numbered { markdown_list_attrs_t attrs; md_list *items; } md_numbered;
static md_numbered *md_numbered_first(char *s,md_list *p) {
    md_numbered *n=markdown_arena_alloc(md_a,sizeof(*n));
    if (!n) { aurocks_free(s); return NULL; }
    n->attrs=md_listattr(s); n->items=md_push(NULL,md_item(p)); return n;
}
static md_numbered *md_numbered_more(md_numbered *n,md_list *p) {
    if (!n) return NULL;
    md_numbered *out=markdown_arena_alloc(md_a,sizeof(*out));
    if (out) { *out=*n; out->items=md_push(n->items,md_item(p)); }
    return out;
}
static markdown_mukdown_t md_ordered(md_numbered *n) {
    return n ? markdown_OrderedList(md_a,n->attrs,md_list_items(n->items)) : NULL;
}
static markdown_string_t *md_box_text(char *s) {
    markdown_string_t v=md_capture(s);
    markdown_string_t *p=markdown_arena_alloc(md_a,sizeof(*p));
    if(p) *p=v;
    return p;
}
static markdown_string_t md_join_text(md_list *p) {
    size_t total=0;
    for(md_list*q=p;q;q=q->prev) {
        markdown_string_t *s=q->val; if (!s || s->length>SIZE_MAX-total)
            return md_s("");
        total+=s->length;
    }
    char *b=markdown_arena_alloc(md_a,total+1);
    if(!b) return (markdown_string_t){0};
    b[total]=0; size_t at=total;
    for(;p;p=p->prev) {
        markdown_string_t *s=p->val; at-=s->length;
        if(s->length) memcpy(b+at,s->data,s->length);
    }
    /* CodeBlock literal excludes the final line ending. */
    if(total && b[total-1]=='\n') { --total; if(total && b[total-1]=='\r') --total; }
    return markdown_string_view(b,total);
}
static markdown_colspec_t md_column(char *s) {
    size_t n=strlen(s); int left=s[0]==':', right=n && s[n-1]==':';
    aurocks_free(s);
    markdown_alignment_t a=left?(right?markdown_AlignCenter:markdown_AlignLeft)
                             :(right?markdown_AlignRight:markdown_AlignDefault);
    return markdown_make_colspec(md_a,a,markdown_ColWidthDefault(md_a));
}
static markdown_tblcell_t md_cell(md_list *p) {
    markdown_inline_seq in=md_inlines(p,0);
    markdown_mukdown_seq blocks={0};
    if (in.length) blocks=md_one_block(markdown_Plain(md_a,in));
    return markdown_Cell(md_a,md_none_attr(),markdown_AlignDefault,1,1,blocks);
}
static markdown_tblrow_t md_row(md_list *cells) {
    return markdown_Row(md_a,md_none_attr(),md_tblcells(cells));
}
static markdown_caption_t md_caption(md_list *p) {
    markdown_mukdown_seq blocks={0};
    if(p) blocks=md_one_block(markdown_Plain(md_a,md_inlines(p,0)));
    return markdown_Caption(md_a,markdown_inline_list_none(),blocks);
}
static markdown_mukdown_t md_table(markdown_tblrow_t hdr,md_list *cols,md_list *rows,
                                   markdown_caption_t cap) {
    markdown_tblrow_seq hs=markdown_tblrow_seq_new(md_a,1);
    if(hs.length) hs.items[0]=hdr;
    markdown_table_body_seq bs=markdown_table_body_seq_new(md_a,1);
    if(bs.length) bs.items[0]=markdown_TableBody(md_a,md_none_attr(),0,
                            (markdown_tblrow_seq){0},md_tblrows(rows));
    return markdown_Table(md_a,md_none_attr(),cap,md_colspecs(cols),
            markdown_TableHead(md_a,md_none_attr(),hs),bs,
            markdown_TableFoot(md_a,md_none_attr(),(markdown_tblrow_seq){0}));
}
static markdown_inline_t md_cite(char *id,markdown_citation_mode_t mode) {
    markdown_string_t s=md_capture(id);
    markdown_citation_seq cs=markdown_citation_seq_new(md_a,1);
    if(cs.length) cs.items[0]=markdown_Citation(md_a,s,(markdown_inline_seq){0},
        (markdown_inline_seq){0},mode,0,0);
    markdown_inline_seq label=markdown_inline_seq_new(md_a,1);
    const char *prefix=mode==markdown_SuppressAuthor?"[-@":mode==markdown_NormalCitation?"[@":"@";
    const char *suffix=mode==markdown_AuthorInText?"":"]";
    size_t a=strlen(prefix), b=strlen(suffix), n=a+s.length+b;
    char *buf=markdown_arena_alloc(md_a,n+1);
    if(!buf) return NULL;
    memcpy(buf,prefix,a); if(s.length) memcpy(buf+a,s.data,s.length);
    memcpy(buf+a+s.length,suffix,b+1);
    if(label.length) label.items[0]=markdown_Str(md_a,markdown_string_view(buf,n));
    return markdown_Cite(md_a,cs,label);
}
static markdown_mukdown_t md_figure(markdown_inline_t im) {
    if(!im) return NULL;
    markdown_inline_seq seq=markdown_inline_seq_new(md_a,1);
    if(seq.length) seq.items[0]=im;
    markdown_caption_t cap=markdown_Caption(md_a,markdown_inline_list_none(),
        md_one_block(markdown_Plain(md_a,im->v.Image.alt)));
    return markdown_Figure(md_a,im->v.Image.attrs,cap,
                            md_one_block(markdown_Plain(md_a,seq)));
}
static markdown_meta_value_t md_scalar(char *s) {
    markdown_string_t v=md_trim_capture(s);
    if(v.length==4 && !memcmp(v.data,"true",4)) return markdown_MetaBool(md_a,markdown_True);
    if(v.length==5 && !memcmp(v.data,"false",5)) return markdown_MetaBool(md_a,markdown_False);
    if(v.length>=2 && ((v.data[0]=='"' && v.data[v.length-1]=='"') ||
                      (v.data[0]=='\'' && v.data[v.length-1]=='\'')))
        v=markdown_string_view(v.data+1,v.length-2);
    return markdown_MetaString(md_a,v);
}
%}
%%
%start document

document:
      metadata blocks { $$ = markdown_Pandoc(md_a,md_meta_entrys($1),md_blocks($2)); }
    | blocks { $$ = markdown_Pandoc(md_a,(markdown_meta_entry_seq){0},md_blocks($1)); }
    ;

eol: /\r?\n/ ;
hspace: /[ \t]+/ ;
ws: hspace | %empty ;
blank: /[ \t]*\r?\n/ ;

blocks:
      %empty { $$ = NULL; }
    | blocks blank { $$ = md_push($1,NULL); }
    | blocks block { $$ = md_push($1,$2); }
    ;

block:
      fenced_code { $$ = $1; }
    | atx_header { $$ = $1; }
    | table { $$ = $1; }
    | setext_header { $$ = $1; }
    | thematic_break { $$ = $1; }
    | bullet_list { $$ = $1; }
    | ordered_list { $$ = $1; }
    | block_quote { $$ = $1; }
    | line_block { $$ = $1; }
    | definition_list { $$ = $1; }
    | div_block { $$ = $1; }
    | figure { $$ = $1; }
    | raw_html { $$ = $1; }
    | indented_code { $$ = $1; }
    | paragraph { $$ = $1; }
    ;

paragraph: inline_top eol { $$ = md_para($1); } ;
atx_header:
      /[ ]{0,3}#{1,6}[ \t]+/ inline_header_opt attributes ws eol
          { $$ = md_header($1,$2,$3); }
    | /[ ]{0,3}#{1,6}[ \t]+/ inline_top_opt eol
          { $$ = md_header($1,$2,md_none_attr()); }
    | /[ ]{0,3}#{1,6}/ eol { $$ = md_header($1,NULL,md_none_attr()); }
    ;
setext_header:
      inline_top eol /[ ]{0,3}=+[ \t]*/ eol
          { $$ = markdown_Header(md_a,1,md_none_attr(),md_inlines($1,0)); }
    | inline_top eol /[ ]{0,3}-+[ \t]*/ eol
          { $$ = markdown_Header(md_a,2,md_none_attr(),md_inlines($1,0)); }
    ;
thematic_break:
      /[ ]{0,3}(-[ \t]*){3,}/ eol { $$ = markdown_HorizontalRule(md_a); }
    | /[ ]{0,3}(\*[ \t]*){3,}/ eol { $$ = markdown_HorizontalRule(md_a); }
    | /[ ]{0,3}(_[ \t]*){3,}/ eol { $$ = markdown_HorizontalRule(md_a); }
    ;

fenced_code:
      /```[ \t]*/ fence_attr ws eol backtick_lines /```[ \t]*/ eol
          { $$ = markdown_CodeBlock(md_a,$2,md_join_text($5)); }
    | /~~~[ \t]*/ fence_attr ws eol tilde_lines /~~~[ \t]*/ eol
          { $$ = markdown_CodeBlock(md_a,$2,md_join_text($5)); }
    ;
fence_attr:
      attributes { $$ = $1; }
    | /[A-Za-z0-9_+.-]+/ { $$ = md_lang($1); }
    | %empty { $$ = md_none_attr(); }
    ;
backtick_lines:
      %empty { $$ = NULL; }
    | backtick_lines /([^`\r\n][^\r\n]*|`[^`\r\n][^\r\n]*|``[^`\r\n][^\r\n]*|`{1,2})?\r?\n/
      { $$ = md_push($1,md_box_text($2)); }
    | backtick_lines /```[ \t]*[^ \t\r\n][^\r\n]*\r?\n/
      { $$ = md_push($1,md_box_text($2)); }
    ;
tilde_lines:
      %empty { $$ = NULL; }
    | tilde_lines /([^~\r\n][^\r\n]*|~[^~\r\n][^\r\n]*|~~[^~\r\n][^\r\n]*|~{1,2})?\r?\n/
      { $$ = md_push($1,md_box_text($2)); }
    | tilde_lines /~~~[ \t]*[^ \t\r\n][^\r\n]*\r?\n/
      { $$ = md_push($1,md_box_text($2)); }
    ;
indented_code:
      indented_lines { $$ = markdown_CodeBlock(md_a,md_none_attr(),md_join_text($1)); }
    ;
indented_lines:
      '    ' /[^\r\n]*\r?\n/ { $$ = md_push(NULL,md_box_text($2)); }
    | indented_lines '    ' /[^\r\n]*\r?\n/ { $$ = md_push($1,md_box_text($3)); }
    ;

bullet_list: bullet_items { $$ = markdown_BulletList(md_a,md_list_items($1)); } ;
bullet_items:
      bullet_item { $$ = md_push(NULL,$1); }
    | bullet_items bullet_item { $$ = md_push($1,$2); }
    ;
bullet_item: /[ ]{0,3}[-+*][ \t]+/ inline_top_opt eol { $$ = md_item($2); } ;
ordered_list: numbered_items { $$ = md_ordered($1); } ;
numbered_items:
      /[ ]{0,3}[0-9]{1,9}[.)][ \t]+/ inline_top_opt eol
          { $$ = md_numbered_first($1,$2); }
    | numbered_items /[ ]{0,3}[0-9]{1,9}[.)][ \t]+/ inline_top_opt eol
          { $$ = md_numbered_more($1,$3); }
    ;
block_quote: quote_lines { $$ = markdown_BlockQuote(md_a,md_blocks($1)); } ;
quote_lines:
      quote_line { $$ = md_push(NULL,$1); }
    | quote_lines quote_line { $$ = md_push($1,$2); }
    ;
quote_line:
      /[ ]{0,3}>[ \t]?/ quote_line { $$ = markdown_BlockQuote(md_a,($2 ? md_one_block($2) : (markdown_mukdown_seq){0})); }
    | /[ ]{0,3}>[ \t]?/ atx_header { $$ = $2; }
    | /[ ]{0,3}>[ \t]?/ inline_top eol { $$ = md_para($2); }
    | /[ ]{0,3}>[ \t]?/ eol { $$ = NULL; }
    ;
line_block: line_items { $$ = markdown_LineBlock(md_a,md_inline_lists($1)); } ;
line_items:
      line_item { $$ = md_push(NULL,$1); }
    | line_items line_item { $$ = md_push($1,$2); }
    ;
line_item: '|' hspace inline_top_opt eol { $$ = markdown_InlineList(md_a,md_inlines($3,0)); } ;

definition_list: definition_items { $$ = markdown_DefinitionList(md_a,md_definition_items($1)); } ;
definition_items:
      definition_item { $$ = md_push(NULL,$1); }
    | definition_items definition_item { $$ = md_push($1,$2); }
    ;
definition_item: inline_top eol definitions
      { $$ = markdown_DefinitionItem(md_a,md_inlines($1,0),md_list_items($3)); } ;
definitions:
      definition { $$ = md_push(NULL,$1); }
    | definitions definition { $$ = md_push($1,$2); }
    ;
definition: /[ ]{0,3}:[ \t]+/ inline_top_opt eol { $$ = md_item($2); } ;

table:
      pipe_row separator_row table_rows table_caption
          { $$ = md_table($1,$2,$3,$4); }
    ;
pipe_row:
      '|' pipe_cells ws eol { $$ = md_row($2); }
    | '|' pipe_cells cell eol { $$ = md_row(md_push($2,$3)); }
    | cell '|' pipe_cells ws eol { $$ = md_row(md_prepend($1,$3)); }
    | cell '|' pipe_cells cell eol { $$ = md_row(md_push(md_prepend($1,$3),$4)); }
    | cell '|' cell eol { $$ = md_row(md_push(md_push(NULL,$1),$3)); }
    ;
pipe_cells:
      cell '|' { $$ = md_push(NULL,$1); }
    | pipe_cells cell '|' { $$ = md_push($1,$2); }
    ;
cell: inline_cell_opt { $$ = md_cell($1); } ;
separator_row:
      '|' separator_cells ws eol { $$ = $2; }
    | '|' separator_cells separator_cell eol { $$ = md_push($2,$3); }
    | separator_cells ws eol { $$ = $1; }
    | separator_cells separator_cell eol { $$ = md_push($1,$2); }
    ;
separator_cells:
      separator_cell '|' { $$ = md_push(NULL,$1); }
    | separator_cells separator_cell '|' { $$ = md_push($1,$2); }
    ;
separator_cell: ws /:?-{3,}:?/ ws { $$ = md_column($2); } ;
table_rows:
      %empty { $$ = NULL; }
    | table_rows pipe_row { $$ = md_push($1,$2); }
    ;
table_caption:
      'Table:' ws inline_top_opt eol { $$ = md_caption($3); }
    | %empty { $$ = md_caption(NULL); }
    ;

div_block:
      ':::' ws attributes ws eol div_blocks ':::' ws eol
          { $$ = markdown_Div(md_a,$3,md_blocks($6)); }
    ;
div_blocks:
      %empty { $$ = NULL; }
    | div_blocks blank { $$ = md_push($1,NULL); }
    | div_blocks div_member { $$ = md_push($1,$2); }
    ;
div_member:
      div_block { $$ = $1; }
    | fenced_code { $$ = $1; }
    | atx_header { $$ = $1; }
    | bullet_list { $$ = $1; }
    | ordered_list { $$ = $1; }
    | block_quote { $$ = $1; }
    | table { $$ = $1; }
    | inline_nocolon_unit inline_top_opt eol { $$ = md_para(md_prepend($1,$2)); }
    ;
figure: image eol { $$ = md_figure($1); } ;
raw_html:
      /[ ]{0,3}<(div|section|article|header|footer|p|pre|table|script|style|ul|ol|blockquote)([ \t][^>\r\n]*)?>[^\r\n]*/ eol
          { $$ = markdown_RawBlock(md_a,md_s("html"),md_capture($1)); }
    | /[ ]{0,3}<!--[^\r\n]*-->/ eol
          { $$ = markdown_RawBlock(md_a,md_s("html"),md_capture($1)); }
    ;

metadata:
      '---' ws eol meta_entries '---' ws eol { $$ = $4; }
    | '---' ws eol meta_entries '...' ws eol { $$ = $4; }
    ;
meta_entries:
      meta_entry { $$ = md_push(NULL,$1); }
    | meta_entries meta_entry { $$ = md_push($1,$2); }
    ;
meta_entry:
      /[A-Za-z_][A-Za-z0-9_.-]*/ ':' ws /[^\r\n]+/ eol
          { $$ = markdown_MetaEntry(md_a,md_capture($1),md_scalar($4)); }
    | /[A-Za-z_][A-Za-z0-9_.-]*/ ':' ws eol meta_list
          { $$ = markdown_MetaEntry(md_a,md_capture($1),markdown_MetaList(md_a,md_meta_values($5))); }
    | /[A-Za-z_][A-Za-z0-9_.-]*/ ':' ws eol
          { $$ = markdown_MetaEntry(md_a,md_capture($1),markdown_MetaString(md_a,md_s(""))); }
    ;
meta_list:
      /[ ]{1,8}-[ \t]+/ /[^\r\n]+/ eol { $$ = md_push(NULL,md_scalar($2)); }
    | meta_list /[ ]{1,8}-[ \t]+/ /[^\r\n]+/ eol { $$ = md_push($1,md_scalar($3)); }
    ;

attributes: '{' ws attr_parts ws '}' { $$ = md_attrs($3); } ;
attr_parts:
      attr_part { $$ = md_push(NULL,$1); }
    | attr_parts hspace attr_part { $$ = md_push($1,$3); }
    ;
attr_part:
      '#' /[A-Za-z0-9_.:-]+/ { $$ = md_attr_text(0,$2); }
    | '.' /[A-Za-z0-9_.:-]+/ { $$ = md_attr_text(1,$2); }
    | /[A-Za-z_][A-Za-z0-9_-]*/ '=' /"[^"\r\n]*"/ { $$ = md_attr_kv($1,$3,1); }
    | /[A-Za-z_][A-Za-z0-9_-]*/ '=' /[^ \t\r\n}]+/ { $$ = md_attr_kv($1,$3,0); }
    ;

destination:
      '(' ws /[^ \t\r\n()]+/ hspace /"[^"\r\n]*"/ ws ')' { $$ = md_target($3,$5); }
    | '(' ws /[^ \t\r\n()]+/ ws ')' { $$ = md_target($3,NULL); }
    | '(' ws ')' { $$ = markdown_make_target(md_a,md_s(""),md_s("")); }
    ;
link:
      '[' inline_label_opt ']' destination attributes
          { $$ = markdown_Link(md_a,$5,md_inlines($2,0),$4); }
    | '[' inline_label_opt ']' destination
          { $$ = markdown_Link(md_a,md_none_attr(),md_inlines($2,0),$4); }
    ;
image:
      '![' inline_label_opt ']' destination attributes
          { $$ = markdown_Image(md_a,$5,md_inlines($2,0),$4); }
    | '![' inline_label_opt ']' destination
          { $$ = markdown_Image(md_a,md_none_attr(),md_inlines($2,0),$4); }
    ;
span: '[' inline_label_opt ']' attributes { $$ = markdown_Span(md_a,$4,md_inlines($2,0)); } ;
note: '^[' inline_label_opt ']' { $$ = markdown_Note(md_a,md_one_block(md_para($2))); } ;
citation:
      '[-@' /[A-Za-z0-9_:.+-]+/ ']' { $$ = md_cite($2,markdown_SuppressAuthor); }
    | '[@' /[A-Za-z0-9_:.+-]+/ ']' { $$ = md_cite($2,markdown_NormalCitation); }
    | '@' /[A-Za-z0-9_:.+-]+/ { $$ = md_cite($2,markdown_AuthorInText); }
    ;
autolink:
      '<' /https?:\/\/[^<> \t\r\n]+/ '>'
          { markdown_string_t u=md_capture($2);
            markdown_inline_seq s=markdown_inline_seq_new(md_a,1);
            if(s.length) s.items[0]=markdown_Str(md_a,u);
            $$=markdown_Link(md_a,md_none_attr(),s,markdown_make_target(md_a,u,md_s(""))); }
    ;
inline_html:
      /<\/?[A-Za-z][A-Za-z0-9-]*([ \t][^<>\r\n]*)?\/?>/
          { $$ = markdown_RawInline(md_a,md_s("html"),md_capture($1)); }
    ;
code:
      '``' /([^`\r\n]|`[^`\r\n])+/ '``'
          { $$ = markdown_Code(md_a,md_none_attr(),md_capture($2)); }
    | '`' /[^`\r\n]+/ '`' attributes
          { $$ = markdown_Code(md_a,$4,md_capture($2)); }
    | '`' /[^`\r\n]+/ '`'
          { $$ = markdown_Code(md_a,md_none_attr(),md_capture($2)); }
    ;
math:
      '$$' /[^$\r\n]+/ '$$' { $$ = markdown_Math(md_a,markdown_DisplayMath,md_capture($2)); }
    | '$' /[^$\r\n]+/ '$' { $$ = markdown_Math(md_a,markdown_InlineMath,md_capture($2)); }
    ;
strong_star: '**' inline_star '**' { $$=markdown_Strong(md_a,md_inlines($2,0)); } ;
strong_under: '__' inline_under '__' { $$=markdown_Strong(md_a,md_inlines($2,0)); } ;
emph_star: '*' inline_star '*' { $$=markdown_Emph(md_a,md_inlines($2,0)); } ;
emph_under: '_' inline_under '_' { $$=markdown_Emph(md_a,md_inlines($2,0)); } ;
strike: '~~' inline_tilde '~~' { $$=markdown_Strikeout(md_a,md_inlines($2,0)); } ;
subscript: '~' inline_tilde '~' { $$=markdown_Subscript(md_a,md_inlines($2,0)); } ;
superscript: '^' inline_caret '^' { $$=markdown_Superscript(md_a,md_inlines($2,0)); } ;
smallcaps: '[' inline_label_opt ']' '{.smallcaps}' { $$=markdown_SmallCaps(md_a,md_inlines($2,0)); } ;
underline: '[' inline_label_opt ']' '{.underline}' { $$=markdown_Underline(md_a,md_inlines($2,0)); } ;
double_quote: '"' inline_double '"' { $$=markdown_Quoted(md_a,markdown_DoubleQuote,md_inlines($2,0)); } ;
single_quote: "'" inline_single "'" { $$=markdown_Quoted(md_a,markdown_SingleQuote,md_inlines($2,0)); } ;
escape: /\\[!"#$%&'()*+,\-.\/:;<=>?@\[\]\\^_`{|}~]/ { $$=md_escape($1); } ;
space: /[ \t]+/ { $$=md_text($1); } ;
/* Exclude recognized punctuation from a greedy text run. Context-specific
 * fallback below consumes unmatched delimiters as literal text. */
word: /[^ \t\r\n*_~^`$\[\]{}!<>|\\@:"']+/ { $$=md_text($1); } ;

inline_top:
      inline_top_unit { $$=md_push(NULL,$1); }
    | inline_top inline_top_unit { $$=md_push($1,$2); }
    ;
inline_top_opt: inline_top { $$=$1; } | %empty { $$=NULL; } ;
inline_top_unit:
      escape { $$=$1; }
    | code { $$=$1; }
    | math { $$=$1; }
    | image { $$=$1; }
    | link { $$=$1; }
    | smallcaps { $$=$1; }
    | underline { $$=$1; }
    | span { $$=$1; }
    | note { $$=$1; }
    | citation { $$=$1; }
    | autolink { $$=$1; }
    | inline_html { $$=$1; }
    | strong_star { $$=$1; }
    | strong_under { $$=$1; }
    | emph_star { $$=$1; }
    | emph_under { $$=$1; }
    | strike { $$=$1; }
    | subscript { $$=$1; }
    | superscript { $$=$1; }
    | double_quote { $$=$1; }
    | single_quote { $$=$1; }
    | space { $$=$1; }
    | word { $$=$1; }
    | /[^ \t\r\n]/ { $$=md_text($1); }
    ;

inline_star:
      inline_star_unit { $$=md_push(NULL,$1); }
    | inline_star inline_star_unit { $$=md_push($1,$2); }
    ;
inline_star_unit:
      escape { $$=$1; }
    | code { $$=$1; }
    | math { $$=$1; }
    | image { $$=$1; }
    | link { $$=$1; }
    | smallcaps { $$=$1; }
    | underline { $$=$1; }
    | span { $$=$1; }
    | note { $$=$1; }
    | citation { $$=$1; }
    | autolink { $$=$1; }
    | inline_html { $$=$1; }
    | strong_under { $$=$1; }
    | emph_under { $$=$1; }
    | strike { $$=$1; }
    | subscript { $$=$1; }
    | superscript { $$=$1; }
    | double_quote { $$=$1; }
    | single_quote { $$=$1; }
    | space { $$=$1; }
    | word { $$=$1; }
    | /[^ \t\r\n*]/ { $$=md_text($1); }
    ;

inline_under:
      inline_under_unit { $$=md_push(NULL,$1); }
    | inline_under inline_under_unit { $$=md_push($1,$2); }
    ;
inline_under_unit:
      escape { $$=$1; }
    | code { $$=$1; }
    | math { $$=$1; }
    | image { $$=$1; }
    | link { $$=$1; }
    | smallcaps { $$=$1; }
    | underline { $$=$1; }
    | span { $$=$1; }
    | note { $$=$1; }
    | citation { $$=$1; }
    | autolink { $$=$1; }
    | inline_html { $$=$1; }
    | strong_star { $$=$1; }
    | emph_star { $$=$1; }
    | strike { $$=$1; }
    | subscript { $$=$1; }
    | superscript { $$=$1; }
    | double_quote { $$=$1; }
    | single_quote { $$=$1; }
    | space { $$=$1; }
    | word { $$=$1; }
    | /[^ \t\r\n_]/ { $$=md_text($1); }
    ;

inline_tilde:
      inline_tilde_unit { $$=md_push(NULL,$1); }
    | inline_tilde inline_tilde_unit { $$=md_push($1,$2); }
    ;
inline_tilde_unit:
      escape { $$=$1; }
    | code { $$=$1; }
    | math { $$=$1; }
    | image { $$=$1; }
    | link { $$=$1; }
    | smallcaps { $$=$1; }
    | underline { $$=$1; }
    | span { $$=$1; }
    | note { $$=$1; }
    | citation { $$=$1; }
    | autolink { $$=$1; }
    | inline_html { $$=$1; }
    | strong_star { $$=$1; }
    | strong_under { $$=$1; }
    | emph_star { $$=$1; }
    | emph_under { $$=$1; }
    | superscript { $$=$1; }
    | double_quote { $$=$1; }
    | single_quote { $$=$1; }
    | space { $$=$1; }
    | word { $$=$1; }
    | /[^ \t\r\n~]/ { $$=md_text($1); }
    ;

inline_caret:
      inline_caret_unit { $$=md_push(NULL,$1); }
    | inline_caret inline_caret_unit { $$=md_push($1,$2); }
    ;
inline_caret_unit:
      escape { $$=$1; }
    | code { $$=$1; }
    | math { $$=$1; }
    | image { $$=$1; }
    | link { $$=$1; }
    | smallcaps { $$=$1; }
    | underline { $$=$1; }
    | span { $$=$1; }
    | citation { $$=$1; }
    | autolink { $$=$1; }
    | inline_html { $$=$1; }
    | strong_star { $$=$1; }
    | strong_under { $$=$1; }
    | emph_star { $$=$1; }
    | emph_under { $$=$1; }
    | strike { $$=$1; }
    | subscript { $$=$1; }
    | double_quote { $$=$1; }
    | single_quote { $$=$1; }
    | space { $$=$1; }
    | word { $$=$1; }
    | /[^ \t\r\n^]/ { $$=md_text($1); }
    ;

inline_label:
      inline_label_unit { $$=md_push(NULL,$1); }
    | inline_label inline_label_unit { $$=md_push($1,$2); }
    ;
inline_label_opt: inline_label { $$=$1; } | %empty { $$=NULL; } ;
inline_label_unit:
      escape { $$=$1; }
    | code { $$=$1; }
    | math { $$=$1; }
    | autolink { $$=$1; }
    | inline_html { $$=$1; }
    | strong_star { $$=$1; }
    | strong_under { $$=$1; }
    | emph_star { $$=$1; }
    | emph_under { $$=$1; }
    | strike { $$=$1; }
    | subscript { $$=$1; }
    | superscript { $$=$1; }
    | double_quote { $$=$1; }
    | single_quote { $$=$1; }
    | space { $$=$1; }
    | word { $$=$1; }
    | /[^ \t\r\n\]]/ { $$=md_text($1); }
    ;

inline_cell:
      inline_cell_unit { $$=md_push(NULL,$1); }
    | inline_cell inline_cell_unit { $$=md_push($1,$2); }
    ;
inline_cell_opt: inline_cell { $$=$1; } | %empty { $$=NULL; } ;
inline_cell_unit:
      escape { $$=$1; }
    | code { $$=$1; }
    | math { $$=$1; }
    | image { $$=$1; }
    | link { $$=$1; }
    | smallcaps { $$=$1; }
    | underline { $$=$1; }
    | span { $$=$1; }
    | note { $$=$1; }
    | citation { $$=$1; }
    | autolink { $$=$1; }
    | inline_html { $$=$1; }
    | strong_star { $$=$1; }
    | strong_under { $$=$1; }
    | emph_star { $$=$1; }
    | emph_under { $$=$1; }
    | strike { $$=$1; }
    | subscript { $$=$1; }
    | superscript { $$=$1; }
    | double_quote { $$=$1; }
    | single_quote { $$=$1; }
    | space { $$=$1; }
    | word { $$=$1; }
    | /[^ \t\r\n|]/ { $$=md_text($1); }
    ;

inline_header:
      inline_header_unit { $$=md_push(NULL,$1); }
    | inline_header inline_header_unit { $$=md_push($1,$2); }
    ;
inline_header_opt: inline_header { $$=$1; } | %empty { $$=NULL; } ;
inline_header_unit:
      escape { $$=$1; }
    | code { $$=$1; }
    | math { $$=$1; }
    | image { $$=$1; }
    | link { $$=$1; }
    | smallcaps { $$=$1; }
    | underline { $$=$1; }
    | span { $$=$1; }
    | note { $$=$1; }
    | citation { $$=$1; }
    | autolink { $$=$1; }
    | inline_html { $$=$1; }
    | strong_star { $$=$1; }
    | strong_under { $$=$1; }
    | emph_star { $$=$1; }
    | emph_under { $$=$1; }
    | strike { $$=$1; }
    | subscript { $$=$1; }
    | superscript { $$=$1; }
    | double_quote { $$=$1; }
    | single_quote { $$=$1; }
    | space { $$=$1; }
    | word { $$=$1; }
    | /[^ \t\r\n{]/ { $$=md_text($1); }
    ;

inline_double:
      inline_double_unit { $$=md_push(NULL,$1); }
    | inline_double inline_double_unit { $$=md_push($1,$2); }
    ;
inline_double_unit:
      escape { $$=$1; }
    | code { $$=$1; }
    | math { $$=$1; }
    | image { $$=$1; }
    | link { $$=$1; }
    | smallcaps { $$=$1; }
    | underline { $$=$1; }
    | span { $$=$1; }
    | note { $$=$1; }
    | citation { $$=$1; }
    | autolink { $$=$1; }
    | inline_html { $$=$1; }
    | strong_star { $$=$1; }
    | strong_under { $$=$1; }
    | emph_star { $$=$1; }
    | emph_under { $$=$1; }
    | strike { $$=$1; }
    | subscript { $$=$1; }
    | superscript { $$=$1; }
    | single_quote { $$=$1; }
    | space { $$=$1; }
    | word { $$=$1; }
    | /[^ \t\r\n"]/ { $$=md_text($1); }
    ;

inline_single:
      inline_single_unit { $$=md_push(NULL,$1); }
    | inline_single inline_single_unit { $$=md_push($1,$2); }
    ;
inline_single_unit:
      escape { $$=$1; }
    | code { $$=$1; }
    | math { $$=$1; }
    | image { $$=$1; }
    | link { $$=$1; }
    | smallcaps { $$=$1; }
    | underline { $$=$1; }
    | span { $$=$1; }
    | note { $$=$1; }
    | citation { $$=$1; }
    | autolink { $$=$1; }
    | inline_html { $$=$1; }
    | strong_star { $$=$1; }
    | strong_under { $$=$1; }
    | emph_star { $$=$1; }
    | emph_under { $$=$1; }
    | strike { $$=$1; }
    | subscript { $$=$1; }
    | superscript { $$=$1; }
    | double_quote { $$=$1; }
    | space { $$=$1; }
    | word { $$=$1; }
    | /[^ \t\r\n']/ { $$=md_text($1); }
    ;
inline_nocolon_unit:
      escape { $$=$1; }
    | code { $$=$1; }
    | math { $$=$1; }
    | image { $$=$1; }
    | link { $$=$1; }
    | smallcaps { $$=$1; }
    | underline { $$=$1; }
    | span { $$=$1; }
    | note { $$=$1; }
    | citation { $$=$1; }
    | autolink { $$=$1; }
    | inline_html { $$=$1; }
    | strong_star { $$=$1; }
    | strong_under { $$=$1; }
    | emph_star { $$=$1; }
    | emph_under { $$=$1; }
    | strike { $$=$1; }
    | subscript { $$=$1; }
    | superscript { $$=$1; }
    | double_quote { $$=$1; }
    | single_quote { $$=$1; }
    | space { $$=$1; }
    | word { $$=$1; }
    | /[^ \t\r\n:]/ { $$=md_text($1); }
    ;
%%
/* The generated yyparse()/parse_document() entrypoints use md_a, hence call
 * this wrapper, not those raw entrypoints. The input copy is kept only until
 * parsing finishes; all captured lexemes are copied into the ASDL arena. */
markdown_document_t markdown_parse(markdown_arena *arena, const char *source,
                                   size_t *error_offset) {
    if (error_offset) *error_offset=0;
    if (!arena || !source || arena->error || md_a) return NULL;
    size_t n=strlen(source);
    if (n>SIZE_MAX-2) return NULL;
    char *buf=malloc(n+2);
    if (!buf) return NULL;
    memcpy(buf,source,n);
    size_t end=n;
    if(n && buf[n-1]!='\n') buf[end++]='\n';
    buf[end]=0;
    md_a=arena;
    markdown_document_t doc=parse_document(buf);
    const char *error=parse_document_error();
    if(error_offset) *error_offset=error?(size_t)(error-buf):n;
    if(error_offset && *error_offset>n) *error_offset=n;
    if(arena->error || !doc || !markdown_validate_document(doc,512)) doc=NULL;
    md_a=NULL;
    free(buf);
    return doc;
}
