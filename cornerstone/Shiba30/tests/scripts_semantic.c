#include "shiba30.h"
#include "shiba30_diag.h"
#include "shiba30_lua.h"
#include "shiba30_semantic.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "check failed: %s (%s:%d)\n", #x, __FILE__, __LINE__); exit(1); } } while (0)
struct buffer { char data[4096]; size_t size; };
static int write_buffer(void *user, const void *bytes, size_t count) {
    struct buffer *b = user;
    if (count >= sizeof b->data - b->size) return 0;
    memcpy(b->data + b->size, bytes, count);
    b->size += count; b->data[b->size] = 0;
    return 1;
}
static int compile(sh_context *ctx) {
    const char *source = "int f(int x) { int y = x + 1; return y; }";
    return sh_compile(ctx, source, strlen(source), "script.c", NULL);
}
static size_t report_index(const sh_context *ctx, const char *code) {
    for (size_t i = 0; i < sh_diag_count(ctx); ++i) {
        sh_diag_record r;
        if (sh_diag_at(ctx, i, &r) && !strcmp(r.code, code)) return i;
    }
    return (size_t)-1;
}
int main(void) {
    sh_context *ctx = sh_new();
    CHECK(ctx && sh_semantic_select(ctx, "c23"));
    CHECK(sh_lua_stage(ctx, SH_ANALYZE,
        "assert(lshiba30.semantic_status()==1)\n"
        "local found=false\n"
        "for i=0,lshiba30.count()-1 do\n"
        " local t=lshiba30.semantic_type(i)\n"
        " if t then assert(type(t.spelling)=='string'); found=true end\n"
        "end\n"
        "assert(found)\n"
        "assert(type(lshiba30.semantic_visible(lshiba30.root()))=='table')\n"
        "assert(lshiba30.semantic_type(4294967295)==nil)\n"
        "assert(lshiba30.semantic_declaration(-1)==nil)\n"
        "assert(lshiba30.diag(4294967296)==nil)\n"
        "assert(not pcall(function() lshiba30.semantic_emit(lshiba30.root(),'x','bad',1) end))\n"
        "lshiba30.semantic_emit(lshiba30.root(),'test.script.warning','script warning text',true)\n"));
    int compiled = compile(ctx);
    if (!compiled) fprintf(stderr, "compile: %s\n", sh_error(ctx));
    CHECK(compiled);
    CHECK(!sh_diag_has_errors(ctx));
    const size_t index = report_index(ctx, "test.script.warning");
    CHECK(index != (size_t)-1);
    struct buffer out = {{0},0};
    char script[512], error[512];
    sh_script_data data = {"script.c", "", "", 1, ctx, "", 0};
    snprintf(script,sizeof script,
             "local d=lshiba30.diag(%zu); assert(d.severity==2); lshiba30.write(d.message)",index);
    CHECK(sh_lua(script,&data,write_buffer,&out,error,sizeof error));
    CHECK(!strcmp(out.data,"script warning text"));
    out.size=0;
    snprintf(script,sizeof script,
             "set d [shiba_diag %zu]; puts -nonewline [dict get $d message]",index);
    CHECK(sh_tcl(script,&data,write_buffer,&out,error,sizeof error));
    CHECK(!strcmp(out.data,"script warning text"));
    out.size=0;
    CHECK(sh_tcl("puts -nonewline [shiba_semantic_status]",&data,write_buffer,&out,error,sizeof error));
    CHECK(atoi(out.data)==(int)sh_semantic_status(ctx));
    out.size=0;
    CHECK(sh_tcl(
        "if {[shiba_semantic_type 4294967295] ne \"\"} {error bad-type}; "
        "if {[shiba_semantic_declaration 4294967295] ne \"\"} {error bad-declaration}; "
        "if {[shiba_semantic_visible 4294967295] ne \"\"} {error bad-visible}; "
        "if {[shiba_diag 4294967296] ne \"\"} {error bad-diag}; "
        "if {![catch {shiba_diag -1}]} {error accepted-negative}; "
        "puts -nonewline ok",
        &data,write_buffer,&out,error,sizeof error));
    CHECK(!strcmp(out.data,"ok"));
    CHECK(!sh_lua("lshiba30.semantic_emit(0,'x','bad',false)",&data,write_buffer,&out,error,sizeof error));
    sh_free(ctx);

    ctx=sh_new();
    CHECK(ctx && sh_semantic_select(ctx,"c23"));
    CHECK(sh_lua_stage(ctx,SH_ANALYZE,
       "pcall(function() "
       "lshiba30.semantic_emit(lshiba30.root(),'test.script.error','script hard error',false) "
       "end)"));
    CHECK(!compile(ctx));
    CHECK(sh_diag_has_errors(ctx) && report_index(ctx,"test.script.error")!=(size_t)-1);
    sh_free(ctx);
    puts("semantic Lua and Xtl bindings passed");
    return 0;
}
