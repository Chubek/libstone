/* SPDX-License-Identifier: MIT
 * Render a single original test tone to a PCM16 WAV file.
 * Usage: mulib-musynth OUTPUT.wav [MIDI-note]
 */
#include "mulib-musynth-subtractive.h"
#include "mulib-music-pitch.h"
#include "mulib-audio-writer.h"
#include <stdio.h>
#include <stdlib.h>
int main(int argc,char **argv){
    if(argc<2||argc>3){fprintf(stderr,"usage: %s output.wav [midi-note]\n",argv[0]);return 2;}
    char *end=NULL;long note=argc==3?strtol(argv[2],&end,10):69;
    if((argc==3&&(!*argv[2]||*end))||note<0||note>127)return 2;
    const unsigned rate=48000;
    mulib_musynth_subtractive s={0};s.osc[0].wave=MULIB_DSP_SAW;s.osc[1].wave=MULIB_DSP_SINE;s.mix=.5;s.detune=4;
    s.amp.attack=rate/100;s.amp.decay=rate/10;s.amp.sustain=.5;s.amp.release=rate/5;
    if(!mulib_dsp_svf_set(&s.filter,rate,1800,.707))return 1;
    FILE *f=fopen(argv[1],"wb");if(!f)return 1;
    mulib_audio_writer writer;bool ok=mulib_audio_writer_wav_begin(&writer,f,rate,1);mulib_dsp_adsr_on(&s.amp,true);
    float block[128];double hz=mulib_music_pitch_hz(note,440);
    for(size_t pos=0;ok&&pos<rate;){
        size_t n=rate-pos<128?rate-pos:128;
        for(size_t i=0;i<n;i++){if(pos+i==rate*3/4)mulib_dsp_adsr_off(&s.amp);block[i]=(float)(.4*mulib_musynth_subtractive_tick(&s,hz,rate));}
        ok=mulib_audio_writer_write(&writer,block,n)==n;pos+=n;
    }
    if(ok)ok=mulib_audio_writer_wav_finish(&writer,rate);
    if(fclose(f))ok=false;
    return ok?0:1;
}
