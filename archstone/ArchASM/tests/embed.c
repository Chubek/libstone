#include <archasm/archasm.h>
#include <stdio.h>
#include <string.h>
int main(int argc,char **argv){
    if(argc!=4)return 1;
    if(aa_embed_abi_version()!=1||aa_embed_initialize())return 2;
    for(int i=1;i<argc;++i)if(aa_embed_add_path(argv[i]))return 3;
    aa_buffer a={0},m={0};
    const char *src="mov rax,rbx";
    if(aa_embed_assemble("AMD64",src,strlen(src),"{}",&a,&m)){
        fprintf(stderr,"%s\n",aa_embed_error());return 4;
    }
    const unsigned char expected[]={0x48,0x89,0xd8};
    int ok=a.size==sizeof(expected)&&!memcmp(a.data,expected,sizeof(expected))&&m.size>0;
    aa_buffer_free(&a);aa_buffer_free(&m);return ok?0:5;
}
