/* SPDX-License-Identifier: MIT
 * @file mulib-audio-vst3.h
 * Optional C++ VST3 SDK component/processor bridge, caller owns module and component references.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_VST3_H
#define MULIB_AUDIO_VST3_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>
#if defined(MULIB_AUDIO_ENABLE_VST3) && defined(__cplusplus)
#include <pluginterfaces/vst/ivstaudioprocessor.h>
#include <pluginterfaces/vst/ivstcomponent.h>
#include <pluginterfaces/base/ipluginbase.h>
#endif
#ifdef __cplusplus
extern "C" {
#endif
#if defined(MULIB_AUDIO_ENABLE_VST3) && defined(__cplusplus)
typedef struct{Steinberg::Vst::IComponent *component;Steinberg::Vst::IAudioProcessor *processor;bool active,processing;}mulib_audio_vst3;
static inline bool mulib_audio_vst3_prepare(mulib_audio_vst3 *s,double rate,int32_t frames,bool offline){
    if(!s->component||!s->processor||s->active||frames<=0||rate<=0)return false;
    Steinberg::Vst::ProcessSetup setup={};setup.processMode=offline?Steinberg::Vst::kOffline:Steinberg::Vst::kRealtime;setup.symbolicSampleSize=Steinberg::Vst::kSample32;setup.maxSamplesPerBlock=frames;setup.sampleRate=rate;
    if(s->processor->canProcessSampleSize(setup.symbolicSampleSize)!=Steinberg::kResultTrue||s->processor->setupProcessing(setup)!=Steinberg::kResultOk||s->component->setActive(true)!=Steinberg::kResultOk)return false;
    s->active=true;return true;
}
static inline bool mulib_audio_vst3_start(mulib_audio_vst3 *s){if(!s->active||s->processing)return false;s->processing=s->processor->setProcessing(true)==Steinberg::kResultOk;return s->processing;}
static inline bool mulib_audio_vst3_process(mulib_audio_vst3 *s,Steinberg::Vst::ProcessData *data){return s->processing&&s->processor->process(*data)==Steinberg::kResultOk;}
static inline void mulib_audio_vst3_stop(mulib_audio_vst3 *s){if(s->processing){s->processor->setProcessing(false);s->processing=false;}}
static inline void mulib_audio_vst3_deactivate(mulib_audio_vst3 *s){if(s->active&&!s->processing){s->component->setActive(false);s->active=false;}}
/* Instantiate an audio component from the module factory. Successful init owns
 * one component and one processor reference until release. Caller negotiates
 * buses, activates requested ports and initializes the controller separately. */
static inline bool mulib_audio_vst3_create(mulib_audio_vst3 *s,Steinberg::IPluginFactory *factory,const Steinberg::TUID cid,Steinberg::FUnknown *host){
    if(!s||!factory)return false;
    Steinberg::Vst::IComponent *c=nullptr;
    if(factory->createInstance(cid,Steinberg::Vst::IComponent::iid,(void**)&c)!=Steinberg::kResultOk||!c)return false;
    if(c->initialize(host)!=Steinberg::kResultOk){c->release();return false;}
    Steinberg::Vst::IAudioProcessor *p=nullptr;
    if(c->queryInterface(Steinberg::Vst::IAudioProcessor::iid,(void**)&p)!=Steinberg::kResultOk||!p){c->terminate();c->release();return false;}
    s->component=c;s->processor=p;s->active=s->processing=false;return true;
}
static inline void mulib_audio_vst3_release(mulib_audio_vst3 *s){
    if(s->processing||!s->component||!s->processor)return;
    mulib_audio_vst3_deactivate(s);s->processor->release();s->component->terminate();s->component->release();s->processor=nullptr;s->component=nullptr;
}
#endif
#ifdef __cplusplus
}
#endif
#endif
