#define _POSIX_C_SOURCE 200809L
#include "objchain.h"
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

enum { SCRIPT_END, SCRIPT_WORD, SCRIPT_QUOTED };

typedef struct {
    const char *path;
    const unsigned char *cursor, *end, *word;
    size_t length, line, token_line;
    int token;
    OcError *error;
} Script;

static int script_error(const Script *script,const char *message)
{
    return oc_error(script->error,"%s:%zu: %s",script->path,script->token_line,message);
}

static int at_comment(const Script *script)
{
    return script->end-script->cursor>=2 && script->cursor[0]=='/' && script->cursor[1]=='*';
}

static void advance(Script *script)
{
    if(*script->cursor++=='\n') ++script->line;
}

static int next_token(Script *script)
{
    while(script->cursor!=script->end) {
        if(isspace(*script->cursor)) {
            advance(script);
        } else if(at_comment(script)) {
            script->token_line=script->line;
            script->cursor+=2;
            while(script->end-script->cursor>=2 &&
                  (script->cursor[0]!='*' || script->cursor[1]!='/'))
                advance(script);
            if(script->end-script->cursor<2)
                return script_error(script,"unterminated comment");
            script->cursor+=2;
        } else break;
    }
    script->token_line=script->line;
    script->token=SCRIPT_END;
    if(script->cursor==script->end) return 0;
    int first=*script->cursor;
    if(strchr("(),;",first)) {
        script->token=first;
        ++script->cursor;
        return 0;
    }
    if(first=='"') {
        script->token=SCRIPT_QUOTED;
        script->word=++script->cursor;
        while(script->cursor!=script->end && *script->cursor!='"' && *script->cursor!='\n')
            ++script->cursor;
        if(script->cursor==script->end || *script->cursor!='"')
            return script_error(script,"unterminated quoted name");
        script->length=(size_t)(script->cursor++-script->word);
    } else {
        script->token=SCRIPT_WORD;
        script->word=script->cursor;
        while(script->cursor!=script->end && !isspace(*script->cursor) &&
              !strchr("(),;\"",*script->cursor) && !at_comment(script))
            ++script->cursor;
        script->length=(size_t)(script->cursor-script->word);
    }
    return 0;
}

static int keyword(const Script *script,const char *name)
{
    return script->token==SCRIPT_WORD && script->length==strlen(name) &&
           !memcmp(script->word,name,script->length);
}

typedef enum { DIRECTIVE_ENTRY, DIRECTIVE_INPUT, DIRECTIVE_SEARCH } Directive;

static int argument(Script *script,OcLinkPlan *plan,Directive directive)
{
    if((script->token!=SCRIPT_WORD && script->token!=SCRIPT_QUOTED) || !script->length)
        return script_error(script,"expected a nonempty name");
    /* A bare -l prefix selects a library; quoting makes a path literal. */
    int library=directive==DIRECTIVE_INPUT && script->token==SCRIPT_WORD &&
                script->length>=2 && !memcmp(script->word,"-l",2);
    size_t skip=library?2:0;
    char *name=strndup((const char *)script->word+skip,script->length-skip);
    if(!name) return script_error(script,"out of memory");
    OcError error={0};
    int rc;
    switch(directive) {
    case DIRECTIVE_ENTRY: rc=oc_plan_entry(plan,name,&error); break;
    case DIRECTIVE_SEARCH: rc=oc_plan_search(plan,name,&error); break;
    default: rc=oc_plan_input(plan,name,library,&error); break;
    }
    free(name);
    return rc?script_error(script,error.text):next_token(script);
}

static int parse_script(Script *script,OcLinkPlan *plan)
{
    if(next_token(script)) return -1;
    while(script->token!=SCRIPT_END) {
        Directive directive;
        if(keyword(script,"ENTRY")) directive=DIRECTIVE_ENTRY;
        else if(keyword(script,"INPUT")) directive=DIRECTIVE_INPUT;
        else if(keyword(script,"SEARCH_DIR")) directive=DIRECTIVE_SEARCH;
        else return script_error(script,"expected ENTRY, INPUT, or SEARCH_DIR; use host-link for other GNU directives");
        if(next_token(script)) return -1;
        if(script->token!='(') return script_error(script,"expected '('");
        if(next_token(script) || argument(script,plan,directive)) return -1;
        while(directive==DIRECTIVE_INPUT && script->token!=')') {
            if(script->token==',' && next_token(script)) return -1;
            if(argument(script,plan,directive)) return -1;
        }
        if(script->token!=')') return script_error(script,"expected ')'");
        if(next_token(script)) return -1;
        if(script->token==';' && next_token(script)) return -1;
    }
    return 0;
}

int oc_link_script(const char *path,const char *output,OcError *error)
{
    OcBytes bytes={0};
    OcLinkPlan plan={.path=path,.mode=OC_PLAN_STATIC};
    int rc=oc_read(path,&bytes,error);
    if(!rc && !bytes.n)
        rc=oc_error(error,"%s: empty linker script",path);
    if(!rc && memchr(bytes.p,0,bytes.n))
        rc=oc_error(error,"%s: embedded NUL in linker script",path);
    if(!rc) {
        Script script={.path=path,.cursor=bytes.p,.end=bytes.p+bytes.n,.line=1,.error=error};
        rc=parse_script(&script,&plan);
    }
    if(!rc) rc=oc_plan_link(&plan,output,error);
    oc_plan_free(&plan);
    free(bytes.p);
    return rc;
}
