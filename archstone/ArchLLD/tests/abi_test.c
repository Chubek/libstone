#include <archlld/archlld.h>
#include <stdio.h>
#include <string.h>
int main(int argc,char **argv){
  if(argc!=2||archlld_abi_version()!=ARCHLLD_ABI_VERSION)return 1;
  archlld_context *ctx=archlld_open(argv[1]);if(!ctx)return 2;
  archlld_result *r=NULL;archlld_input in={"bad",(const uint8_t*)"bad",3};
  if(archlld_inspect(ctx,&in,"elf64le",&r)==0||r||!strlen(archlld_error(ctx)))return 3;
  archlld_options opts=archlld_default_options();
  if(opts.abi_version!=1||opts.proof_required!=1)return 4;
  if(archlld_link(ctx,NULL,0,&opts,&r)==0||r)return 5;
  archlld_close(ctx);
  puts("C ABI error paths passed");return 0;
}
