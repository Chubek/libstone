#include <edir/edir.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int main(int argc,char**argv){
    if(argc!=2) {fprintf(stderr,"usage: c_consumer PROFILE\n");return 2;}
    FILE* file=fopen(argv[1],"rb");if(!file)return 3;
    unsigned char* text=malloc(65536);
    if(!text){fclose(file);return 3;}
    size_t n=fread(text,1,65536,file);
    int bad=ferror(file)||(!feof(file)&&n==65536);
    fclose(file);
    if(bad){free(text);return 3;}
    edir_profile* profile=NULL;edir_codec* codec=NULL;edir_encoding* encoding=NULL;
    edir_stream_decoder* stream=NULL;edir_instruction* instruction=NULL;
    edir_error error;const uint64_t operands[]={1,2,3};const uint8_t expected[]={0xb3,0,0x31,0};
    uint8_t bytes[4];size_t required=0;int result=1;
    if(edir_profile_load(text,n,EDIR_FORMAT_AUTO,&profile,&error)!=EDIR_OK)goto fail;
    if(edir_codec_create(profile,NULL,NULL,0,1,&codec,&error)!=EDIR_OK)goto fail;
    if(edir_encode(codec,"rv64.add",operands,3,&encoding,&error)!=EDIR_OK)goto fail;
    if(edir_encoding_bytes(encoding,bytes,sizeof bytes,&required,&error)!=EDIR_OK)goto fail;
    if(required!=sizeof expected||memcmp(bytes,expected,sizeof expected))goto cleanup;
    if(edir_stream_decoder_create(codec,32,0,&stream,&error)!=EDIR_OK)goto fail;
    if(edir_stream_decoder_feed(stream,bytes,2,&error)!=EDIR_OK)goto fail;
    if(edir_stream_decoder_take(stream,&instruction,NULL,&required,NULL,&error)!=EDIR_NEED_MORE)goto cleanup;
    if(instruction||edir_stream_decoder_offset(stream)!=0||required!=4)goto cleanup;
    if(edir_stream_decoder_feed(stream,bytes+2,2,&error)!=EDIR_OK)goto fail;
    if(edir_stream_decoder_take(stream,&instruction,NULL,NULL,NULL,&error)!=EDIR_OK)goto fail;
    if(edir_stream_decoder_offset(stream)!=4)goto cleanup;
    puts("installed EDIR C11 consumer passed");result=0;goto cleanup;
fail:
    fprintf(stderr,"%s\n",error.message);
cleanup:
    edir_instruction_free(instruction);edir_stream_decoder_free(stream);
    edir_encoding_free(encoding);edir_codec_free(codec);edir_profile_free(profile);free(text);return result;
}
