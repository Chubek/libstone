/* SPDX-License-Identifier: MIT
 * @file mulib-audio-clap.h
 * Optional CLAP host plugin instantiation, lifecycle and native process forwarding.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_CLAP_H
#define MULIB_AUDIO_CLAP_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>
#ifdef MULIB_AUDIO_ENABLE_CLAP
#include <clap/clap.h>
#endif
#ifdef __cplusplus
extern "C" {
#endif
#ifdef MULIB_AUDIO_ENABLE_CLAP
typedef struct{const clap_plugin_t *plugin;bool active,processing;}mulib_audio_clap;
static inline bool mulib_audio_clap_create(mulib_audio_clap *s,const clap_plugin_factory_t *factory,const clap_host_t *host,const char *id){
    if(!factory||!host||!id)return false;
    const clap_plugin_t *p=factory->create_plugin(factory,host,id);if(!p)return false;if(!p->init(p)){p->destroy(p);return false;}s->plugin=p;s->active=s->processing=false;return true;
}
/* activate/deactivate on main thread; start/stop on designated audio thread. */
static inline bool mulib_audio_clap_activate(mulib_audio_clap *s,double rate,uint32_t min_frames,uint32_t max_frames){if(!s->plugin||s->active||!min_frames||min_frames>max_frames)return false;s->active=s->plugin->activate(s->plugin,rate,min_frames,max_frames);return s->active;}
static inline bool mulib_audio_clap_start(mulib_audio_clap *s){if(!s->active||s->processing)return false;s->processing=s->plugin->start_processing(s->plugin);return s->processing;}
static inline clap_process_status mulib_audio_clap_process(mulib_audio_clap *s,const clap_process_t *p){return s->processing?s->plugin->process(s->plugin,p):CLAP_PROCESS_ERROR;}
static inline void mulib_audio_clap_stop(mulib_audio_clap *s){if(s->processing){s->plugin->stop_processing(s->plugin);s->processing=false;}}
static inline void mulib_audio_clap_destroy(mulib_audio_clap *s){if(!s->plugin||s->processing)return;if(s->active)s->plugin->deactivate(s->plugin);s->plugin->destroy(s->plugin);s->plugin=NULL;s->active=false;}
/* entry is obtained from the module by the caller; retain module until deinit. */
static inline const clap_plugin_factory_t *mulib_audio_clap_entry_open(const clap_plugin_entry_t *entry,const char *path){
    if(!entry||!path||!clap_version_is_compatible(entry->clap_version)||!entry->init(path))return NULL;
    const clap_plugin_factory_t *factory=(const clap_plugin_factory_t*)entry->get_factory(CLAP_PLUGIN_FACTORY_ID);
    if(!factory)entry->deinit();
    return factory;
}
static inline void mulib_audio_clap_entry_close(const clap_plugin_entry_t *entry){entry->deinit();}
static inline bool mulib_audio_clap_save(mulib_audio_clap *s,const clap_ostream_t *stream){
    const clap_plugin_state_t *ext=s->plugin?(const clap_plugin_state_t*)s->plugin->get_extension(s->plugin,CLAP_EXT_STATE):NULL;
    return ext&&ext->save(s->plugin,stream);
}
static inline bool mulib_audio_clap_load(mulib_audio_clap *s,const clap_istream_t *stream){
    const clap_plugin_state_t *ext=s->plugin?(const clap_plugin_state_t*)s->plugin->get_extension(s->plugin,CLAP_EXT_STATE):NULL;
    return ext&&ext->load(s->plugin,stream);
}
static inline bool mulib_audio_clap_parameter_info(mulib_audio_clap *s,uint32_t index,clap_param_info_t *info){
    const clap_plugin_params_t *ext=s->plugin?(const clap_plugin_params_t*)s->plugin->get_extension(s->plugin,CLAP_EXT_PARAMS):NULL;
    return ext&&index<ext->count(s->plugin)&&ext->get_info(s->plugin,index,info);
}
static inline bool mulib_audio_clap_gui_create(mulib_audio_clap *s,const clap_window_t *parent,bool floating){
    const clap_plugin_gui_t *g=s->plugin?(const clap_plugin_gui_t*)s->plugin->get_extension(s->plugin,CLAP_EXT_GUI):NULL;
    if(!g||!parent||!g->is_api_supported(s->plugin,parent->api,floating)||!g->create(s->plugin,parent->api,floating))return false;
    if((!floating&&!g->set_parent(s->plugin,parent))||(floating&&!g->set_transient(s->plugin,parent))||!g->show(s->plugin)){g->destroy(s->plugin);return false;}return true;
}
static inline void mulib_audio_clap_gui_destroy(mulib_audio_clap *s){
    const clap_plugin_gui_t *g=s->plugin?(const clap_plugin_gui_t*)s->plugin->get_extension(s->plugin,CLAP_EXT_GUI):NULL;
    if(g){g->hide(s->plugin);g->destroy(s->plugin);}
}
#endif
#ifdef __cplusplus
}
#endif
#endif
