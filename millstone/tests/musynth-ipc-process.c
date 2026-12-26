/* SPDX-License-Identifier: MIT
 * Relocatable message channel test with a file-backed shared memory mapping.
 */
#define _POSIX_C_SOURCE 200809L
#include "mulib-audio-pluginipc.h"
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>
#include <assert.h>
#include <stdio.h>
#define ITEMS 10000u
int main(void){
    alarm(15);size_t bytes=mulib_audio_pluginipc_shared_size(17);assert(bytes);
    FILE *f=tmpfile();assert(f);int fd=fileno(f);assert(!ftruncate(fd,(off_t)bytes));
    mulib_audio_pluginipc_shared *a=mmap(NULL,bytes,PROT_READ|PROT_WRITE,MAP_SHARED,fd,0);
    mulib_audio_pluginipc_shared *b=mmap(NULL,bytes,PROT_READ|PROT_WRITE,MAP_SHARED,fd,0);
    assert(a!=MAP_FAILED&&b!=MAP_FAILED&&a!=b);
    assert(mulib_audio_pluginipc_shared_init(a,bytes,17));
    pid_t pid=fork();assert(pid>=0);
    if(!pid){
        alarm(15);
        for(uint64_t i=0;i<ITEMS;i++){mulib_audio_pluginipc_message m={0};while(!mulib_audio_pluginipc_shared_recv(b,&m)){}if(m.serial!=i||m.bytes!=1||m.payload[0]!=(unsigned char)i)_exit(1);}
        _exit(0);
    }
    for(uint64_t i=0;i<ITEMS;i++){mulib_audio_pluginipc_message m={0};m.serial=i;m.bytes=1;m.payload[0]=(unsigned char)i;while(!mulib_audio_pluginipc_shared_send(a,&m)){}}
    int status;assert(waitpid(pid,&status,0)==pid&&WIFEXITED(status)&&WEXITSTATUS(status)==0);
    assert(!munmap(a,bytes));assert(!munmap(b,bytes));fclose(f);puts("cross-process relocatable IPC passed");return 0;
}
