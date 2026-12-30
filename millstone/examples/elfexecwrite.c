/* Generate a tiny x86-64 Linux ELF with no sections or external runtime. */
#include <stdio.h>
#include "mulib-elfexecwrite.h"
int main(int argc,char **argv)
{
    unsigned char file[256]={0};
    /* mov eax,60; mov edi,42; syscall */
    static const unsigned char code[]={0xb8,60,0,0,0,0xbf,42,0,0,0,0x0f,0x05};
    const uint64_t base=UINT64_C(0x400000);
    mulib_elf_program_t p[]={
        {1,5,0,base,base,sizeof(file),sizeof(file),4096},
        {0x6474e551u,6,0,0,0,0,0,16}
    };
    if(argc!=2) { fprintf(stderr,"usage: %s output-elf\n",argv[0]); return 1; }
    memcpy(file+192,code,sizeof(code));
    if(!mulib_elfexecwrite_headers(file,sizeof(file),64,0,62,2,0,base+192,4096,p,2)) return 1;
    FILE *f=fopen(argv[1],"wb");
    if(!f) return 1;
    int ok=fwrite(file,1,sizeof(file),f)==sizeof(file);
    if(fclose(f)) ok=0;
    return ok?0:1;
}
