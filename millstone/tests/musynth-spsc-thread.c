/* SPDX-License-Identifier: MIT
 * Compile separately with -pthread, or run tests/check-musynth.sh. */
#include "mulib-audio-spsc.h"
#include <pthread.h>
#include <assert.h>
#include <stdio.h>
#define ITEMS 200000u
static mulib_audio_spsc q;
static uint32_t storage[31];
static void *producer(void *unused){
    (void)unused;
    for(uint32_t i=0;i<ITEMS;i++)while(!mulib_audio_spsc_push(&q,&i)){}
    return NULL;
}
static void *consumer(void *unused){
    (void)unused;
    for(uint32_t i=0;i<ITEMS;i++){uint32_t x;while(!mulib_audio_spsc_pop(&q,&x)){}assert(x==i);}
    return NULL;
}
int main(void){
    pthread_t a,b;assert(mulib_audio_spsc_init(&q,storage,31,sizeof(*storage)));
    assert(!pthread_create(&a,NULL,producer,NULL));assert(!pthread_create(&b,NULL,consumer,NULL));
    assert(!pthread_join(a,NULL));assert(!pthread_join(b,NULL));puts("SPSC stress passed");return 0;
}
