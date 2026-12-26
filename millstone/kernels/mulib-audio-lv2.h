/* SPDX-License-Identifier: MIT
 * @file mulib-audio-lv2.h
 * Optional Lilv LV2 instantiation and port binding (caller supplies world and host features).
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_LV2_H
#define MULIB_AUDIO_LV2_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>
#ifdef MULIB_AUDIO_ENABLE_LV2
#include <lilv/lilv.h>
#endif
#ifdef __cplusplus
extern "C" {
#endif
#ifdef MULIB_AUDIO_ENABLE_LV2
typedef struct{LilvInstance *instance;bool active;}mulib_audio_lv2;
static inline bool mulib_audio_lv2_create(mulib_audio_lv2 *s,const LilvPlugin *p,double rate,const LV2_Feature *const *features){if(!p||rate<=0)return false;s->instance=lilv_plugin_instantiate(p,rate,features);s->active=false;return s->instance!=NULL;}
static inline void mulib_audio_lv2_connect(mulib_audio_lv2 *s,uint32_t port,void *buffer){lilv_instance_connect_port(s->instance,port,buffer);}
static inline void mulib_audio_lv2_start(mulib_audio_lv2 *s){if(!s->active){lilv_instance_activate(s->instance);s->active=true;}}
static inline void mulib_audio_lv2_run(mulib_audio_lv2 *s,uint32_t frames){if(s->active)lilv_instance_run(s->instance,frames);}
static inline void mulib_audio_lv2_destroy(mulib_audio_lv2 *s){if(s->instance){if(s->active)lilv_instance_deactivate(s->instance);lilv_instance_free(s->instance);s->instance=NULL;s->active=false;}}
static inline const LilvPlugin *mulib_audio_lv2_find(LilvWorld *world,const char *uri){
    LilvNode *node=lilv_new_uri(world,uri);if(!node)return NULL;
    const LilvPlugin *p=lilv_plugins_get_by_uri(lilv_world_get_all_plugins(world),node);lilv_node_free(node);return p;
}
#endif
#ifdef __cplusplus
}
#endif
#endif
