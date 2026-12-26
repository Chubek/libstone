/* SPDX-License-Identifier: MIT
 * @file mulib-audio-plugingui.h
 * Host/provider editor lifecycle and parent window handles with API negotiation.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_PLUGINGUI_H
#define MULIB_AUDIO_PLUGINGUI_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef enum{MULIB_PLUGIN_GUI_X11,MULIB_PLUGIN_GUI_WAYLAND,MULIB_PLUGIN_GUI_WIN32,MULIB_PLUGIN_GUI_COCOA}mulib_audio_plugingui_api;
typedef struct{mulib_audio_plugingui_api api;uintptr_t handle;}mulib_audio_plugingui_parent;
typedef struct{bool(*create)(void*,mulib_audio_plugingui_api);bool(*parent)(void*,mulib_audio_plugingui_parent);bool(*size)(void*,unsigned*,unsigned*);bool(*show)(void*,bool);void(*destroy)(void*);}mulib_audio_plugingui_ops;
typedef struct{void *state;const mulib_audio_plugingui_ops *ops;bool open;}mulib_audio_plugingui;
static inline bool mulib_audio_plugingui_open(mulib_audio_plugingui *g,mulib_audio_plugingui_parent p){if(g->open||!g->ops||!g->ops->create||!g->ops->parent||!g->ops->show||!g->ops->destroy||!g->ops->create(g->state,p.api))return false;if(!g->ops->parent(g->state,p)||!g->ops->show(g->state,true)){g->ops->destroy(g->state);return false;}g->open=true;return true;}
static inline void mulib_audio_plugingui_close(mulib_audio_plugingui *g){if(g->open){g->ops->show(g->state,false);g->ops->destroy(g->state);g->open=false;}}
#ifdef __cplusplus
}
#endif
#endif
