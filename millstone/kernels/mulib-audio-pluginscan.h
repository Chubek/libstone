/* SPDX-License-Identifier: MIT
 * @file mulib-audio-pluginscan.h
 * Plugin candidate classification and isolated POSIX scan subprocess status (caller supplies scanner executable).
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_PLUGINSCAN_H
#define MULIB_AUDIO_PLUGINSCAN_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>
#ifdef MULIB_AUDIO_ENABLE_POSIX
#include <spawn.h>
#include <sys/wait.h>
extern char **environ;
#endif
#ifdef __cplusplus
extern "C" {
#endif
typedef enum{MULIB_AUDIO_PLUGIN_UNKNOWN,MULIB_AUDIO_PLUGIN_CLAP,MULIB_AUDIO_PLUGIN_VST3,MULIB_AUDIO_PLUGIN_LV2,MULIB_AUDIO_PLUGIN_LADSPA}mulib_audio_plugin_format;
static inline mulib_audio_plugin_format mulib_audio_pluginscan_format(const char *path){size_t n=strlen(path);if(n>=5&&!strcmp(path+n-5,".clap"))return MULIB_AUDIO_PLUGIN_CLAP;if(n>=5&&!strcmp(path+n-5,".vst3"))return MULIB_AUDIO_PLUGIN_VST3;if(n>=4&&!strcmp(path+n-4,".lv2"))return MULIB_AUDIO_PLUGIN_LV2;if(n>=3&&!strcmp(path+n-3,".so"))return MULIB_AUDIO_PLUGIN_LADSPA;return MULIB_AUDIO_PLUGIN_UNKNOWN;}
#ifdef MULIB_AUDIO_ENABLE_POSIX
static inline int mulib_audio_pluginscan_spawn(const char *scanner,const char *candidate,pid_t *pid){char *argv[3]={(char*)scanner,(char*)candidate,NULL};return posix_spawn(pid,scanner,NULL,NULL,argv,environ);}
static inline int mulib_audio_pluginscan_poll(pid_t pid,int *status){pid_t r=waitpid(pid,status,WNOHANG);return r==pid?1:r==0?0:-1;}
#endif
#ifdef __cplusplus
}
#endif
#endif
