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
#include <dirent.h>
#include <stdio.h>
#include <dlfcn.h>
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
typedef bool (*mulib_audio_pluginscan_visit)(void*,const char*,mulib_audio_plugin_format);
static inline bool mulib_audio_pluginscan_directory(const char *dir,char *path,size_t cap,mulib_audio_pluginscan_visit visit,void *user){
    if(!dir||!path||!cap||!visit)return false;
    DIR *d=opendir(dir);if(!d)return false;
    struct dirent *entry;bool ok=true;
    while((entry=readdir(d))!=NULL){
        if(!strcmp(entry->d_name,".")||!strcmp(entry->d_name,".."))continue;
        mulib_audio_plugin_format format=mulib_audio_pluginscan_format(entry->d_name);if(format==MULIB_AUDIO_PLUGIN_UNKNOWN)continue;
        int n=snprintf(path,cap,"%s/%s",dir,entry->d_name);if(n<0||(size_t)n>=cap){ok=false;break;}if(!visit(user,path,format))break;
    }
    closedir(d);return ok;
}
/* Module loading must be isolated during discovery. Symbols are borrowed from
 * the handle, which must outlive all instances and editor/controller objects. */
static inline void *mulib_audio_pluginscan_dlopen(const char *path){return dlopen(path,RTLD_NOW|RTLD_LOCAL);}
static inline void *mulib_audio_pluginscan_symbol(void *module,const char *name){return dlsym(module,name);}
static inline int mulib_audio_pluginscan_dlclose(void *module){return dlclose(module);}
#endif
#ifdef __cplusplus
}
#endif
#endif
