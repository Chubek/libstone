#include <kerncc/kerncc.h>
#include <assert.h>
#include <string.h>
#include <stdio.h>
static int prefix(void* user,const char* file,const void* source,size_t size,kerncc_write write,void* w) {
    (void)file;
    const char* text=user;
    return write(w,text,strlen(text))&&write(w,source,size);
}
int main(void) {
    kerncc_parameters p;
    assert(kerncc_abi_version()==KERNCC_ABI_VERSION);
    assert(kerncc_preset_parameters(KERNCC_EVER_LASTING,&p)&&p.collect_analysis);
    kerncc_context* c=kerncc_create(KERNCC_ONE_AND_DONE);assert(c);
    p.collect_analysis=0;assert(kerncc_configure(c,&p));
    assert(kerncc_add_filter(c,"prefix",prefix,"#define VALUE 9\n"));
    const char* s="int value(void){return VALUE;}";
    kerncc_result* out=NULL;
    assert(kerncc_compile(c,"value","value.h",s,strlen(s),1,&out));
    assert(kerncc_result_size(out)>80&&!memcmp(kerncc_result_data(out),"KRNIR\x01\r\n",8));
    kerncc_result* bad=NULL;
    assert(!kerncc_compile(c,"bad","bad.h","int (",5,0,&bad)&&!bad&&strlen(kerncc_error(c)));
    kerncc_destroy(c);
    assert(kerncc_result_size(out)>80);
    kerncc_result_destroy(out);
    puts("C11 ABI filter, custom preset, failure and ownership checks passed");
}
