#include "mulib-audio-alsa.h"
#include "mulib-audio-arena.h"
#include "mulib-audio-automation.h"
#include "mulib-audio-autowrite.h"
#include "mulib-audio-beatdetect.h"
#include "mulib-audio-bitcrusher.h"
#include "mulib-audio-block.h"
#include "mulib-audio-bounce.h"
#include "mulib-audio-bus.h"
#include "mulib-audio-cache.h"
#include "mulib-audio-chorus.h"
#include "mulib-audio-clap.h"
#include "mulib-audio-comping.h"
#include "mulib-audio-crossfade.h"
#include "mulib-audio-curve.h"
#include "mulib-audio-denormal.h"
#include "mulib-audio-deviceinfo.h"
#include "mulib-audio-dither.h"
#include "mulib-audio-event.h"
#include "mulib-audio-eventqueue.h"
#include "mulib-audio-fdn.h"
#include "mulib-audio-feedback.h"
#include "mulib-audio-flanger.h"
#include "mulib-audio-freeze.h"
#include "mulib-audio-graph.h"
#include "mulib-audio-graphswap.h"
#include "mulib-audio-jack.h"
#include "mulib-audio-ladspa.h"
#include "mulib-audio-limiter.h"
#include "mulib-audio-liveness.h"
#include "mulib-audio-lufs.h"
#include "mulib-audio-lv2.h"
#include "mulib-audio-metronome.h"
#include "mulib-audio-node.h"
#include "mulib-audio-null.h"
#include "mulib-audio-offline.h"
#include "mulib-audio-parallel.h"
#include "mulib-audio-param.h"
#include "mulib-audio-pdc.h"
#include "mulib-audio-peaks.h"
#include "mulib-audio-phaser.h"
#include "mulib-audio-pipewire.h"
#include "mulib-audio-pitchdetect.h"
#include "mulib-audio-pitchshift.h"
#include "mulib-audio-plugin.h"
#include "mulib-audio-plugingui.h"
#include "mulib-audio-pluginipc.h"
#include "mulib-audio-pluginparam.h"
#include "mulib-audio-pluginscan.h"
#include "mulib-audio-pluginstate.h"
#include "mulib-audio-pool.h"
#include "mulib-audio-portaudio.h"
#include "mulib-audio-process.h"
#include "mulib-audio-punch.h"
#include "mulib-audio-readahead.h"
#include "mulib-audio-reader.h"
#include "mulib-audio-record.h"
#include "mulib-audio-recovery.h"
#include "mulib-audio-region.h"
#include "mulib-audio-ringmod.h"
#include "mulib-audio-route.h"
#include "mulib-audio-saturation.h"
#include "mulib-audio-schedule.h"
#include "mulib-audio-smoothing.h"
#include "mulib-audio-spectrum.h"
#include "mulib-audio-spsc.h"
#include "mulib-audio-stream.h"
#include "mulib-audio-take.h"
#include "mulib-audio-timecode.h"
#include "mulib-audio-toposort.h"
#include "mulib-audio-transient.h"
#include "mulib-audio-transport.h"
#include "mulib-audio-tremolo.h"
#include "mulib-audio-truepeak.h"
#include "mulib-audio-vibrato.h"
#include "mulib-audio-vocoder.h"
#include "mulib-audio-vst3.h"
#include "mulib-audio-warp.h"
#include "mulib-audio-waveshaper.h"
#include "mulib-audio-writer.h"
#include "mulib-audio-xrun.h"
#include "mulib-dsp-adsr.h"
#include "mulib-dsp-allpass.h"
#include "mulib-dsp-biquad-design.h"
#include "mulib-dsp-blit.h"
#include "mulib-dsp-chaos.h"
#include "mulib-dsp-comb.h"
#include "mulib-dsp-convolution.h"
#include "mulib-dsp-dahdsr.h"
#include "mulib-dsp-dcblock.h"
#include "mulib-dsp-follower.h"
#include "mulib-dsp-formant.h"
#include "mulib-dsp-fractionaldelay.h"
#include "mulib-dsp-hardsync.h"
#include "mulib-dsp-ladder.h"
#include "mulib-dsp-lfo.h"
#include "mulib-dsp-minblep.h"
#include "mulib-dsp-modcurve.h"
#include "mulib-dsp-modmatrix.h"
#include "mulib-dsp-mseg.h"
#include "mulib-dsp-noise.h"
#include "mulib-dsp-onepole.h"
#include "mulib-dsp-oscillator.h"
#include "mulib-dsp-oversample.h"
#include "mulib-dsp-phase.h"
#include "mulib-dsp-phasevocoder.h"
#include "mulib-dsp-polyblep.h"
#include "mulib-dsp-portamento.h"
#include "mulib-dsp-pwm.h"
#include "mulib-dsp-samplehold.h"
#include "mulib-dsp-sinc.h"
#include "mulib-dsp-slew.h"
#include "mulib-dsp-stft.h"
#include "mulib-dsp-supersaw.h"
#include "mulib-dsp-svf.h"
#include "mulib-dsp-wavetable.h"
#include "mulib-dsp-wavetablebank.h"
#include "mulib-dsp-window.h"
#include "mulib-midi-alsa.h"
#include "mulib-midi-cc.h"
#include "mulib-midi-clock.h"
#include "mulib-midi-message.h"
#include "mulib-midi-mpe.h"
#include "mulib-midi-pattern.h"
#include "mulib-midi-pianoroll.h"
#include "mulib-midi-sequencer.h"
#include "mulib-midi-stepseq.h"
#include "mulib-midi-stream.h"
#include "mulib-midi-sysex.h"
#include "mulib-midi-ump.h"
#include "mulib-music-chord.h"
#include "mulib-music-grid.h"
#include "mulib-music-groove.h"
#include "mulib-music-interval.h"
#include "mulib-music-meter.h"
#include "mulib-music-pitch.h"
#include "mulib-music-quantize.h"
#include "mulib-music-rhythm.h"
#include "mulib-music-scala.h"
#include "mulib-music-scale.h"
#include "mulib-music-tempomap.h"
#include "mulib-music-time.h"
#include "mulib-music-tuning.h"
#include "mulib-musynth-additive.h"
#include "mulib-musynth-am.h"
#include "mulib-musynth-arpeggiator.h"
#include "mulib-musynth-fm.h"
#include "mulib-musynth-granular.h"
#include "mulib-musynth-karplus.h"
#include "mulib-musynth-modal.h"
#include "mulib-musynth-notestack.h"
#include "mulib-musynth-pm.h"
#include "mulib-musynth-polyphony.h"
#include "mulib-musynth-sampler.h"
#include "mulib-musynth-spectral.h"
#include "mulib-musynth-subtractive.h"
#include "mulib-musynth-unison.h"
#include "mulib-musynth-voice.h"
#include "mulib-musynth-waveguide.h"
#include "mulib-musynth-wavetable.h"
/* Coexist with the canonical PCM and MIDI file modules. */
#include "mulib-audio.h"
#include "mulib-midi.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#define NEAR(a,b,t) assert(fabs((double)(a)-(double)(b))<=(t))
static void infrastructure(void){
    float a[8]={1,2,3,4,5,6,7,8},b[8]={0},*ap[2]={a,a+1},*bp[2]={b,b+1};
    mulib_audio_block src={ap,2,4,2},dst={bp,2,4,2};assert(mulib_audio_block_copy(dst,src));assert(!memcmp(a,b,sizeof a));assert(mulib_audio_bus_add(dst,src,.5));NEAR(b[7],12,1e-6);mulib_audio_block_clear(dst);NEAR(b[7],0,0);
    int data[4],item;mulib_audio_spsc q;assert(mulib_audio_spsc_init(&q,data,4,sizeof(int)));
    for(int i=1;i<=3;i++)assert(mulib_audio_spsc_push(&q,&i));
    item=5;assert(!mulib_audio_spsc_push(&q,&item));for(int i=1;i<=3;i++){assert(mulib_audio_spsc_pop(&q,&item));assert(item==i);}assert(!mulib_audio_spsc_pop(&q,&item));
    for(int i=0;i<100;i++){assert(mulib_audio_spsc_push(&q,&i));assert(mulib_audio_spsc_pop(&q,&item)&&item==i);}
    unsigned char used[2];mulib_audio_pool pool;size_t id,id2;assert(mulib_audio_pool_init(&pool,a,used,2,4));assert(mulib_audio_pool_acquire(&pool,&id)==a);assert(mulib_audio_pool_acquire(&pool,&id2)==a+4);assert(!mulib_audio_pool_acquire(&pool,&id2));assert(mulib_audio_pool_release(&pool,id));assert(!mulib_audio_pool_release(&pool,id));
    unsigned char scratch[64];mulib_audio_arena arena={scratch,sizeof scratch,0};void *p=mulib_audio_arena_take(&arena,8,16);assert(p&&!( (uintptr_t)p &15));assert(!mulib_audio_arena_take(&arena,100,16));mulib_audio_arena_reset(&arena);assert(!arena.used);
    mulib_audio_event items[3],out[3],e={0};mulib_audio_eventqueue eq={items,0,3};e.frame=8;assert(mulib_audio_eventqueue_push(&eq,e));e.frame=4;assert(mulib_audio_eventqueue_push(&eq,e));assert(mulib_audio_eventqueue_take(&eq,8,out,3)==1&&out[0].frame==4);size_t off;assert(mulib_audio_event_offset(items,5,4,&off)&&off==3);
    mulib_audio_param param={1,20,20000,1000,MULIB_AUDIO_PARAM_LOG};assert(mulib_audio_param_valid(param));NEAR(mulib_audio_param_normalize(param,mulib_audio_param_value(param,.25)),.25,1e-12);
    mulib_audio_smoothing sm={0};mulib_audio_smoothing_set(&sm,1,4);for(int i=1;i<=4;i++)NEAR(mulib_audio_smoothing_tick(&sm),i*.25,0);
    assert(mulib_audio_denormal(FLT_TRUE_MIN)==0);mulib_audio_xrun xr={0};mulib_audio_xrun_update(&xr,12,10);assert(xr.missed==1&&xr.worst_ns==12);
}
static void oscillators(void){
    mulib_dsp_phase p={.75};NEAR(mulib_dsp_phase_tick(&p,.5),.75,0);NEAR(p.value,.25,0);
    mulib_dsp_oscillator a={{0},MULIB_DSP_SINE,.5};NEAR(mulib_dsp_oscillator_tick(&a,12000,48000),0,1e-12);NEAR(mulib_dsp_oscillator_tick(&a,12000,48000),1,1e-12);
    NEAR(mulib_dsp_polyblep(0,.1),-1,0);NEAR(mulib_dsp_polyblep(.5,.1),0,0);
    float table[16];double harmonics[]={1,.5};assert(mulib_dsp_wavetablebank_build(table,16,harmonics,2));NEAR(mulib_dsp_wavetable(table,16,.25,false),1,1e-6);
    mulib_dsp_wavetable_entry bank[]={{table,16,2},{table,16,1}};assert(mulib_dsp_wavetablebank_pick(bank,2,15000,48000)==bank+1);
    float residual[64],ring[16]={0};mulib_dsp_stft_complex scratch[64];assert(mulib_dsp_minblep_build(residual,scratch,64,4));NEAR(residual[63],0,0);mulib_dsp_minblep mb={ring,16,0};assert(mulib_dsp_minblep_insert(&mb,residual,64,4,.5,1));assert(isfinite(mulib_dsp_minblep_tick(&mb)));
    NEAR(mulib_dsp_blit(0,5),1,1e-10);
    mulib_dsp_noise noise={1,{0},0},noise2=noise;NEAR(mulib_dsp_noise_white(&noise),mulib_dsp_noise_white(&noise2),0);assert(isfinite(mulib_dsp_noise_pink(&noise)));assert(fabs(mulib_dsp_noise_brown(&noise))<=1);
    a.phase.value=.2;assert(mulib_dsp_pwm(&a,100,48000,.5)>.9);mulib_dsp_hardsync sync={{.9},{.1}};mulib_dsp_hardsync_tick(&sync,.2,.4);NEAR(sync.slave.value,.2,1e-12);
    mulib_dsp_oscillator saw[2]={0};assert(isfinite(mulib_dsp_supersaw(saw,2,440,48000,15)));double x=.5;NEAR(mulib_dsp_chaos_logistic(&x,4),1,0);mulib_dsp_chaos_henon hen={0,0};NEAR(mulib_dsp_chaos_henon_tick(&hen,1.4,.3),1,0);
}
static void modulation(void){
    mulib_dsp_adsr e={2,2,2,0,.5,0,0,0,MULIB_ADSR_IDLE};mulib_dsp_adsr_on(&e,true);NEAR(mulib_dsp_adsr_tick(&e),.5,0);NEAR(mulib_dsp_adsr_tick(&e),1,0);NEAR(mulib_dsp_adsr_tick(&e),.75,0);mulib_dsp_adsr_off(&e);NEAR(mulib_dsp_adsr_tick(&e),.375,0);NEAR(mulib_dsp_adsr_tick(&e),0,0);NEAR(mulib_dsp_adsr_tick(&e),0,0);
    mulib_dsp_dahdsr d={0};d.env.attack=1;d.env.sustain=.4;d.delay=2;d.hold=2;mulib_dsp_dahdsr_on(&d);NEAR(mulib_dsp_dahdsr_tick(&d),0,0);NEAR(mulib_dsp_dahdsr_tick(&d),0,0);NEAR(mulib_dsp_dahdsr_tick(&d),1,0);NEAR(mulib_dsp_dahdsr_tick(&d),1,0);NEAR(mulib_dsp_dahdsr_tick(&d),1,0);NEAR(mulib_dsp_dahdsr_tick(&d),.4,1e-12);
    mulib_dsp_mseg_segment seg[]={{2,1,1},{2,0,1}};mulib_dsp_mseg m={seg,2,0,0,0,0,0,true};NEAR(mulib_dsp_mseg_tick(&m),.5,0);NEAR(mulib_dsp_mseg_tick(&m),1,0);NEAR(mulib_dsp_mseg_tick(&m),1,0);m.gate=false;NEAR(mulib_dsp_mseg_tick(&m),.5,0);
    mulib_dsp_lfo l={{{0},MULIB_DSP_SINE,.5},1,1,true};NEAR(mulib_dsp_lfo_tick(&l,48000),.5,0);
    mulib_dsp_slew sl={0,.1,.2};NEAR(mulib_dsp_slew_tick(&sl,1),.1,1e-12);NEAR(mulib_dsp_slew_tick(&sl,-1),-.1,1e-12);
    mulib_dsp_samplehold sh={0};NEAR(mulib_dsp_samplehold_tick(&sh,.5,true),.5,0);NEAR(mulib_dsp_samplehold_tick(&sh,.1,true),.5,0);
    mulib_dsp_follower f={0};assert(mulib_dsp_follower_init(&f,48000,0,0));NEAR(mulib_dsp_follower_tick(&f,-.5),.5,0);
    mulib_dsp_modroute r={0,0,.5};double src=2,dst=1;assert(mulib_dsp_modmatrix(&r,1,&src,1,&dst,1));NEAR(dst,2,0);NEAR(mulib_dsp_modcurve(-.5,2,true),-.25,0);
    mulib_dsp_portamento port={{69,69,0,0}};mulib_dsp_portamento_to(&port,81,1);NEAR(mulib_dsp_portamento_hz(&port),880,1e-10);
}
static void filters(void){
    mulib_dsp_biquad_coeff b;for(int k=MULIB_DSP_LP;k<=MULIB_DSP_HIGH_SHELF;k++)assert(mulib_dsp_biquad_design(&b,(mulib_dsp_biquad_kind)k,48000,1000,.707,3));
    mulib_dsp_svf s={0};assert(mulib_dsp_svf_set(&s,48000,1000,.707));mulib_dsp_svf_output o={0};for(int i=0;i<1000;i++)o=mulib_dsp_svf_tick(&s,1);NEAR(o.low,1,1e-8);
    mulib_dsp_ladder lad={{0},.2,.5};assert(isfinite(mulib_dsp_ladder_tick(&lad,1)));
    mulib_dsp_onepole one={0};assert(mulib_dsp_onepole_set(&one,48000,1000));assert(mulib_dsp_onepole_low(&one,1)>0);
    mulib_dsp_allpass ap={0,.5};NEAR(mulib_dsp_allpass_tick(&ap,1),-.5,0);NEAR(mulib_dsp_allpass_tick(&ap,0),.75,0);
    float ring[3]={0};mulib_dsp_comb comb={ring,3,0,.5,true};NEAR(mulib_dsp_comb_tick(&comb,1),1,0);mulib_dsp_comb_tick(&comb,0);mulib_dsp_comb_tick(&comb,0);NEAR(mulib_dsp_comb_tick(&comb,0),.5,0);
    mulib_dsp_formant formant={s,1};assert(isfinite(mulib_dsp_formant_tick(&formant,1,.5)));
    mulib_dsp_dcblock dc={0,0,.99};NEAR(mulib_dsp_dcblock_tick(&dc,1),1,0);NEAR(mulib_dsp_dcblock_tick(&dc,1),.99,1e-12);
    float x[8]={1,1,1,1,1,1,1,1},up[16],down[8];NEAR(mulib_dsp_sinc_at(x,8,3.2,4,1),1,1e-12);assert(mulib_dsp_oversample_up(up,16,x,8,2,4));assert(mulib_dsp_oversample_down(down,8,up,16,2,4));for(size_t i=0;i<8;i++)NEAR(down[i],1,1e-6);
    float delay[4]={0};mulib_dsp_fractionaldelay fd={delay,4,0};NEAR(mulib_dsp_fractionaldelay_tick(&fd,1,1),0,0);NEAR(mulib_dsp_fractionaldelay_tick(&fd,0,1),1,0);
    float ir[]={1,.5f,-.25f,0,.125f},hist[5]={0},out[4],overlap[4],input[4]={1,0,0,0};
    mulib_dsp_convolution cv={ir,hist,5,0};NEAR(mulib_dsp_convolution_tick(&cv,1),1,0);NEAR(mulib_dsp_convolution_tick(&cv,0),.5,0);
    mulib_dsp_stft_complex h[16],xx[16],acc[8];mulib_dsp_partitioned_convolution pc={h,xx,acc,overlap,4,2,0};assert(mulib_dsp_partitioned_prepare(&pc,ir,5));assert(mulib_dsp_partitioned_process(&pc,input,out));for(size_t i=0;i<4;i++)NEAR(out[i],ir[i],1e-7);memset(input,0,sizeof input);assert(mulib_dsp_partitioned_process(&pc,input,out));NEAR(out[0],ir[4],1e-7);
}
static void instruments(void){
    mulib_musynth_subtractive s={0};s.osc[0].wave=MULIB_DSP_SAW;s.osc[1].wave=MULIB_DSP_SINE;s.mix=.5;s.amp.sustain=1;mulib_dsp_adsr_on(&s.amp,true);assert(mulib_dsp_svf_set(&s.filter,48000,2000,.7));double energy=0;for(int i=0;i<256;i++){double y=mulib_musynth_subtractive_tick(&s,440,48000);energy+=y*y;}assert(energy>1);
    mulib_musynth_partial partial={{0},1,1};mulib_musynth_additive(&partial,1,12000,48000);NEAR(mulib_musynth_additive(&partial,1,12000,48000),1,1e-12);
    mulib_dsp_phase p={.25};NEAR(mulib_musynth_fm(&p,440,0,48000),1,1e-12);
    mulib_musynth_pm pm={{0},0};NEAR(mulib_musynth_pm_tick(&pm,440,48000,MULIB_DSP_TAU/4,0),1,1e-12);NEAR(mulib_musynth_am(1,.5,.5,false),1.25,0);
    float a[]={0,1,0,-1},b[]={0,-1,0,1};const float *tables[]={a,b};mulib_musynth_wavetable wt={{.25},.25};NEAR(mulib_musynth_wavetable_tick(&wt,tables,2,4,440,48000),.5,1e-12);
    mulib_musynth_grain g[1]={0};assert(mulib_musynth_granular_spawn(g,1,1,0,1,1));NEAR(mulib_musynth_granular_tick(g,1,a,4),1,1e-12);
    mulib_musynth_sampler sampler={a,4,1,3,1,1,true,true};NEAR(mulib_musynth_sampler_tick(&sampler),1,0);NEAR(mulib_musynth_sampler_tick(&sampler),0,0);NEAR(mulib_musynth_sampler_tick(&sampler),1,0);
    float line[]={1,0,-1};mulib_musynth_karplus ks={line,3,0,.99};NEAR(mulib_musynth_karplus_tick(&ks),1,0);
    float l[4]={0},r[4]={0};mulib_musynth_waveguide wg={{l,4,0},{r,4,0},1,1,.9,.9};NEAR(mulib_musynth_waveguide_tick(&wg,1),0,0);NEAR(mulib_musynth_waveguide_tick(&wg,0),1,0);
    mulib_musynth_mode mode={0};assert(mulib_musynth_modal_set(&mode,440,48000,.5,1));NEAR(mulib_musynth_modal_tick(&mode,1,1),1,0);
    float y[4]={0};double mag[]={4,0,0},ph[]={0,0,0};assert(mulib_musynth_spectral(y,4,mag,ph,NULL));for(int i=0;i<4;i++)NEAR(y[i],1,0);
}
static void musical(void){
    NEAR(mulib_music_pitch_hz(69,440),440,0);NEAR(mulib_music_pitch_note(880,440),81,0);NEAR(mulib_music_pitch_cents(2),1200,0);
    double ratios[12]={0},period=0;size_t n=0;assert(mulib_music_scala_scl("!comment\nExample\n3\n100.0\n3/2\n2/1\n",ratios,12,&n,&period));assert(n==3);NEAR(period,2,0);NEAR(ratios[2],1.5,0);
    mulib_music_tuning t={ratios,n,period,440,69};NEAR(mulib_music_tuning_hz(&t,72),880,0);NEAR(mulib_music_tuning_hz(&t,66),220,0);
    int mapping[3];mulib_music_scala_kbm k={0,0,0,0,0,0,0,mapping,3};assert(mulib_music_scala_kbm_parse("3\n0\n127\n60\n69\n440.0\n3\n0\n1\nx\n",&k));int64_t deg;assert(mulib_music_scala_kbm_degree(&k,63,&deg)&&deg==3);assert(!mulib_music_scala_kbm_degree(&k,62,&deg));
    assert(mulib_music_scale_contains(MULIB_MUSIC_MAJOR,60));assert(!mulib_music_scale_contains(MULIB_MUSIC_MAJOR,61));int result;assert(mulib_music_quantize(MULIB_MUSIC_MAJOR,61,&result)&&result==60);
    int intervals[]={0,4,7},chord[3];assert(mulib_music_chord(chord,3,60,intervals,3,1)&&chord[0]==64&&chord[2]==72);assert(mulib_music_interval_distance(60,67)==7);assert(mulib_music_interval_class(7)==5);
    uint64_t ticks;assert(mulib_music_rhythm_ticks(480,1,3,&ticks)&&ticks==160);unsigned pulses=0;for(unsigned i=0;i<8;i++)pulses+=mulib_music_rhythm_euclidean(i,3,8);assert(pulses==3);
}
static void midi(void){
    mulib_midi_stream s={0};mulib_midi_message m;assert(!mulib_midi_stream_feed(&s,0x90,&m));assert(!mulib_midi_stream_feed(&s,60,&m));assert(mulib_midi_stream_feed(&s,0xf8,&m)&&m.status==0xf8);assert(mulib_midi_stream_feed(&s,100,&m)&&m.status==0x90&&m.data1==60);assert(!mulib_midi_stream_feed(&s,61,&m));assert(mulib_midi_stream_feed(&s,0,&m)&&mulib_midi_message_note_off(m));
    mulib_midi_ump ump;assert(mulib_midi_ump_from_midi1(&ump,2,m));assert(mulib_midi_ump_to_midi1(&ump,&m)&&m.data1==61);
    mulib_midi_mpe mpe={0};mpe.first=1;mpe.last=15;mpe.bend_range=48;m.status=0x91;m.data2=100;assert(mulib_midi_mpe_feed(&mpe,m)&&mpe.channel[1].active);
    mulib_midi_cc cc={0};mulib_midi_cc_feed(&cc,1,127);mulib_midi_cc_feed(&cc,33,127);assert(mulib_midi_cc_14(&cc,1)==16383);
    mulib_midi_clock clock={0};m.status=0xfa;m.length=1;mulib_midi_clock_feed(&clock,m,0);m.status=0xf8;mulib_midi_clock_feed(&clock,m,1000);mulib_midi_clock_feed(&clock,m,2000);NEAR(mulib_midi_clock_bpm(&clock,48000),120,1e-12);
    uint8_t bytes[1];mulib_midi_sysex sy={bytes,1,0,false,false};assert(!mulib_midi_sysex_feed(&sy,0xf0));assert(!mulib_midi_sysex_feed(&sy,1));assert(!mulib_midi_sysex_feed(&sy,2));assert(mulib_midi_sysex_feed(&sy,0xf7)==-1);
    mulib_musynth_voice v[2]={0};mulib_musynth_polyphony poly={v,2,0,0,false,MULIB_POLY_RELEASED};assert(mulib_musynth_polyphony_on(&poly,1,60,1)==0);assert(mulib_musynth_polyphony_on(&poly,2,64,1)==1);mulib_musynth_polyphony_off(&poly,2);assert(mulib_musynth_polyphony_on(&poly,3,67,1)==1);mulib_musynth_polyphony_pedal(&poly,true);mulib_musynth_polyphony_off(&poly,3);assert(v[1].state==MULIB_VOICE_SUSTAINED);mulib_musynth_polyphony_pedal(&poly,false);assert(v[1].state==MULIB_VOICE_RELEASED);
    double ratio,l,r;assert(mulib_musynth_unison(0,1,20,1,&ratio,&l,&r));NEAR(ratio,1,0);NEAR(l*l+r*r,1,1e-12);
    mulib_musynth_held_note notes[3]={{1,60,1},{2,64,1},{3,67,1}};mulib_musynth_notestack stack={notes,0,3};for(size_t i=0;i<3;i++)assert(mulib_musynth_notestack_on(&stack,notes[i]));assert(mulib_musynth_notestack_pick(&stack,-1)->pitch==60);float pitch;assert(mulib_musynth_arpeggiator(notes,3,3,2,1,&pitch)&&pitch==72);assert(mulib_musynth_notestack_off(&stack,2)&&stack.count==2);
}
static void effects(void){
    float line[16]={0};mulib_dsp_fractionaldelay fd={line,16,0};mulib_audio_chorus_tap t={0,0,2,1,1};NEAR(mulib_audio_chorus_tick(&fd,&t,1,1,0),1,0);
    mulib_audio_flanger fl={fd,{0},0,2,1,.1,.5};assert(isfinite(mulib_audio_flanger_tick(&fl,1)));
    mulib_dsp_allpass ap[2]={0};NEAR(mulib_audio_phaser(ap,2,1,.5,0),1,0);NEAR(mulib_audio_tremolo(1,-1,1),0,0);assert(isfinite(mulib_audio_vibrato(&fd,1,.5,2,1)));
    NEAR(mulib_audio_waveshaper_cubic(1),1,1e-6);NEAR(mulib_audio_saturation(0,4,.2),0,0);mulib_audio_bitcrusher bc={0,2,0,8};float q=mulib_audio_bitcrusher_tick(&bc,.5);NEAR(mulib_audio_bitcrusher_tick(&bc,-1),q,0);NEAR(mulib_audio_ringmod(1,-1,1),-1,0);
    float lines[4][8]={{0}};mulib_audio_fdn fdn={0};for(int i=0;i<4;i++){fdn.lines[i].ring=lines[i];fdn.lines[i].n=8;fdn.delays[i]=2;}fdn.feedback=.5;NEAR(mulib_audio_fdn_tick(&fdn,1),0,0);mulib_audio_fdn_tick(&fdn,0);NEAR(mulib_audio_fdn_tick(&fdn,0),1,0);
    mulib_audio_vocoder_band v={0};assert(mulib_dsp_svf_set(&v.mod,48000,1000,1));assert(mulib_dsp_svf_set(&v.carrier,48000,1000,1));assert(mulib_dsp_follower_init(&v.env,48000,.01,.1));assert(isfinite(mulib_audio_vocoder(&v,1,1,1)));
    mulib_audio_pitchshift ps={fd,{0},8,1.5};assert(isfinite(mulib_audio_pitchshift_tick(&ps,1)));
}
static int source(void *state,const mulib_audio_process_context *ctx){
    mulib_dsp_oscillator *o=(mulib_dsp_oscillator*)state;
    for(size_t i=0;i<ctx->frames;i++){float y=(float)mulib_dsp_oscillator_tick(o,440,ctx->sample_rate);for(size_t j=0;j<ctx->outputs[0].channels;j++)ctx->outputs[0].planes[j][i*ctx->outputs[0].stride]=y;}return 0;
}
static void offline(void){
    float buffer[64],capture[101],other[101],*planes[]={buffer};mulib_audio_block out={planes,1,64,1};mulib_audio_process_context ctx={0,48000,64,NULL,0,&out,1,NULL,0,NULL};
    mulib_audio_processor pr={MULIB_AUDIO_PROCESS_ABI,sizeof(pr),NULL,NULL,source,NULL,NULL};mulib_dsp_oscillator osc={{0},MULIB_DSP_SINE,.5};mulib_audio_bounce b={capture,1,101,0,0};
    assert(mulib_audio_offline_render(&pr,&osc,&ctx,101,64,NULL,0,mulib_audio_bounce_sink,&b)&&b.written==101);ctx.position=0;osc.phase.value=0;b.samples=other;b.written=0;assert(mulib_audio_offline_render(&pr,&osc,&ctx,101,17,NULL,0,mulib_audio_bounce_sink,&b));assert(!memcmp(capture,other,sizeof capture));
    mulib_audio_null sink={0};ctx.position=0;osc.phase.value=0;assert(mulib_audio_offline_render(&pr,&osc,&ctx,101,17,NULL,0,mulib_audio_null_sink,&sink));assert(sink.frames==101&&sink.blocks==6&&sink.squares>0);
    unsigned rates[]={44100,48000};mulib_audio_deviceinfo d={"id","test",2,2,rates,2,16,1024};assert(mulib_audio_deviceinfo_accept(&d,2,2,48000,128));assert(!mulib_audio_deviceinfo_accept(&d,2,2,96000,128));
    mulib_audio_freeze freeze={1,48000,1,101,capture,true};assert(mulib_audio_freeze_matches(&freeze,1,48000,1));out.frames=16;assert(mulib_audio_freeze_read(&freeze,1,out));NEAR(buffer[0],capture[1],0);mulib_audio_freeze_invalidate(&freeze);assert(!mulib_audio_freeze_matches(&freeze,1,48000,1));
}
static void time_and_edit(void){
    uint64_t frames;assert(mulib_music_time_frames(480,480,120,48000,&frames)&&frames==24000);
    mulib_music_tempo_point tempos[]={{0,120,false},{480,60,false}};double sec;assert(mulib_music_tempomap_seconds(tempos,2,480,960,&sec));NEAR(sec,1.5,1e-12);uint64_t t;assert(mulib_music_tempomap_tick(tempos,2,480,.5,960,&t)&&t==480);
    tempos[0].ramp=true;assert(mulib_music_tempomap_seconds(tempos,2,480,480,&sec));NEAR(sec,log(2),1e-12);
    mulib_music_meter_position pos;assert(mulib_music_meter(1920+480+4,480,4,4,&pos)&&pos.bar==1&&pos.beat==1&&pos.tick==4);
    assert(mulib_music_grid(241,480,0)==480);NEAR(mulib_music_groove_swing(1,100,.5),150,0);
    mulib_audio_transport transport={9,4,12,true,true};assert(mulib_audio_transport_span(&transport,10)==3);assert(mulib_audio_transport_advance(&transport,3)&&transport.position==4);
    mulib_audio_metronome metro={0,-1,3,0};mulib_audio_metronome_tick(&metro,48000,120,4);assert(metro.beat==0&&metro.remaining>0);
    mulib_midi_timed timed[]={{1,{0x90,60,100,3}},{4,{0x80,60,0,3}}};const mulib_midi_timed *first;assert(mulib_midi_sequencer(timed,2,0,4,&first)==1&&first==timed);
    mulib_midi_pattern_note notes[4];mulib_midi_pattern pattern={notes,0,4};mulib_midi_step steps[]={{60,100,0,.5,true},{64,100,0,1,true}};assert(mulib_midi_stepseq(steps,2,0,100,&pattern));assert(pattern.count==2&&notes[0].duration==50);assert(mulib_midi_pianoroll_hit(&pattern,1,60)==0);assert(mulib_midi_pianoroll_transpose(&pattern,2)&&notes[0].note==62);assert(mulib_midi_pattern_remove(&pattern,0)&&notes[0].note==66);
    mulib_audio_timecode tc={0,1,0,2},tc2;assert(mulib_audio_timecode_encode(tc,30,true,&frames)&&frames==1800);assert(mulib_audio_timecode_decode(frames,30,true,&tc2)&&tc2.minute==1&&tc2.frame==2);
    for(uint64_t i=0;i<2589408;i+=17){assert(mulib_audio_timecode_decode(i,30,true,&tc2));assert(mulib_audio_timecode_encode(tc2,30,true,&frames)&&frames==i);}
    mulib_audio_region region={1,100,20,40},left,right;assert(mulib_audio_region_split(region,120,&left,&right)&&left.length==20&&right.source==40);
    float a[]={1,1,1},b[]={0,0,0},o[3];mulib_audio_crossfade(o,a,b,3,1,false);NEAR(o[1],.5,0);
    mulib_audio_warp_marker warp[]={{0,1},{100,201}};assert(mulib_audio_warp(warp,2,25,&sec));NEAR(sec,51,0);
    mulib_audio_comp_slice comp[]={ {0,10,7,20},{10,5,9,50}};assert(mulib_audio_comping_validate(comp,2));uint64_t take,offset;assert(mulib_audio_comping_at(comp,2,12,&take,&offset)&&take==9&&offset==52);
    mulib_audio_transient tr={0,0,0,.99,4,0,10};assert(mulib_audio_transient_tick(&tr,1));assert(!mulib_audio_transient_tick(&tr,1));
    mulib_audio_automation_point points[4],p={0,0,MULIB_AUDIO_CURVE_LINEAR};mulib_audio_automation aut={points,0,4};assert(mulib_audio_automation_set(&aut,p));p.frame=10;p.value=1;assert(mulib_audio_automation_set(&aut,p));NEAR(mulib_audio_automation_at(&aut,5,0),.5,0);mulib_audio_autowrite wr={MULIB_AUTOTOUCH,false,false,0};mulib_audio_autowrite_touch(&wr,true,.3);assert(mulib_audio_autowrite_tick(&wr,&aut,5,&sec));NEAR(sec,.3,0);NEAR(mulib_audio_automation_at(&aut,5,0),.3,0);
}
static void graph(void){
    mulib_audio_port ports[]={{MULIB_AUDIO_PORT_SIGNAL,1,false},{MULIB_AUDIO_PORT_SIGNAL,1,true}};
    mulib_audio_node nodes[]={{1,NULL,NULL,ports,2,10},{2,NULL,NULL,ports,2,20},{3,NULL,NULL,ports,2,5}};
    mulib_audio_edge edges[4],a={0,1,2,0,0},b={1,1,2,0,0};mulib_audio_graph g={nodes,3,edges,0,4};assert(mulib_audio_graph_connect(&g,a));assert(mulib_audio_graph_connect(&g,b));assert(!mulib_audio_graph_connect(&g,b));
    size_t order[3],degrees[3],arrival[3],comp[4],pos[3],last[3],slot[3],end[3],slots,levels;
    assert(mulib_audio_toposort(&g,order,degrees)&&order[2]==2);assert(mulib_audio_pdc(&g,order,arrival,comp)&&arrival[2]==25&&comp[0]==10&&comp[1]==0);assert(mulib_audio_liveness(&g,order,pos,last,slot,end,&slots)&&slots==3);assert(mulib_audio_parallel_levels(&g,order,pos,&levels)&&levels==2);
    mulib_audio_edge cycle={2,1,0,0,0};assert(mulib_audio_graph_connect(&g,cycle));assert(!mulib_audio_toposort(&g,order,degrees));edges[2].delay=64;assert(mulib_audio_toposort(&g,order,degrees));
    float buf[4]={0},x[2]={1,2},y[2];mulib_audio_feedback feedback={buf,4,0};assert(mulib_audio_feedback_read(&feedback,y,2)&&y[0]==0);assert(mulib_audio_feedback_write(&feedback,x,2));assert(mulib_audio_feedback_write(&feedback,x,2));assert(mulib_audio_feedback_read(&feedback,y,2)&&y[1]==2);
    float *pi[]={x},*po[]={y};mulib_audio_block in={pi,1,2,1},out={po,1,2,1};mulib_audio_block_clear(out);mulib_audio_route r={0,0,.5};assert(mulib_audio_route_mix(out,in,&r,1)&&y[1]==1);
    mulib_audio_graphswap sw={NULL,NULL,&a};assert(mulib_audio_graphswap_publish(&sw,&b));assert(mulib_audio_graphswap_commit(&sw)==&b);assert(mulib_audio_graphswap_collect(&sw)==&a);
    mulib_audio_process_context ctx={0,48000,2,NULL,0,&out,1,NULL,0,NULL};mulib_audio_processor pr={1,sizeof(pr),NULL,NULL,source,NULL,NULL};mulib_dsp_oscillator osc={{0},MULIB_DSP_SINE,.5};mulib_audio_schedule_item item={&pr,&osc,&ctx};assert(!mulib_audio_schedule_run(&item,1,4,2)&&ctx.position==4);
}
static void recording(void){
    FILE *f=tmpfile();assert(f);mulib_audio_writer w;assert(mulib_audio_writer_wav_begin(&w,f,48000,1));float samples[]={0,.25f,-.5f,1},out[4];assert(mulib_audio_writer_write(&w,samples,4)==4);assert(mulib_audio_writer_wav_finish(&w,48000));rewind(f);mulib_audio_reader r;unsigned rate;assert(mulib_audio_reader_wav(&r,f,&rate)&&rate==48000&&r.left==4);assert(mulib_audio_reader_read(&r,out,4)==4);NEAR(out[2],-.5,0);NEAR(out[3],32767.0/32768,0);
    rewind(f);assert(mulib_audio_reader_wav(&r,f,&rate));float storage[3],scratch[4];mulib_audio_stream stream;assert(mulib_audio_stream_init(&stream,storage,3,1));mulib_audio_readahead rd={&r,&stream,scratch,4,0,0};assert(mulib_audio_readahead_fill(&rd)==2);assert(mulib_audio_stream_read(&stream,out,2)==2);assert(mulib_audio_readahead_fill(&rd)==2);assert(mulib_audio_stream_read(&stream,out+2,2)==2);NEAR(out[3],32767.0/32768,0);fclose(f);
    f=tmpfile();assert(f);assert(mulib_audio_writer_wav_begin(&w,f,48000,1));mulib_audio_record rec={&stream,0,0};assert(mulib_audio_record_push(&rec,samples,4)==2&&rec.lost==2);assert(mulib_audio_record_drain(&rec,&w,scratch,4)==2);fclose(f);
    mulib_audio_take_item takes[2],a={7,1,3,1};mulib_audio_take t={takes,0,2,0};assert(mulib_audio_take_add(&t,a));assert(!mulib_audio_take_add(&t,a));assert(mulib_audio_take_select(&t,7));
    size_t offset,count;assert(mulib_audio_punch(0,8,2,6,&offset,&count)&&offset==2&&count==4);
    mulib_audio_cache_entry entries[2]={0};mulib_audio_cache cache={entries,2,0};assert(mulib_audio_cache_replace(&cache,42));assert(mulib_audio_cache_find(&cache,42));assert(mulib_audio_cache_replace(&cache,43));
    mulib_audio_peak_pair peaks[2],coarse;assert(mulib_audio_peaks(peaks,2,samples,4,2)==2);assert(mulib_audio_peaks_merge(&coarse,1,peaks,2)==1);NEAR(coarse.min,-.5,0);NEAR(coarse.max,1,0);assert(mulib_audio_recovery_frames(10,2)==2);
}
static void *create(void){return NULL;}
static void plugins(void){
    mulib_audio_param a={1,0,1,.5,MULIB_AUDIO_PARAM_LINEAR};mulib_audio_processor pr={1,sizeof(pr),NULL,NULL,source,NULL,NULL};mulib_audio_plugin p={1,sizeof(p),"test","Test","MuLIB",create,&pr,1,&a};assert(mulib_audio_plugin_valid(&p));double v;assert(mulib_audio_pluginparam_value(&p,1,.25,&v));NEAR(v,.25,0);
    unsigned char state[64];size_t n;assert(mulib_audio_pluginstate_encode(state,sizeof state,3,"abc",3,&n));uint32_t version;const unsigned char *data;assert(mulib_audio_pluginstate_decode(state,n,&version,&data,&n)&&version==3&&n==3&&!memcmp(data,"abc",3));
    assert(mulib_audio_pluginscan_format("foo.clap")==MULIB_AUDIO_PLUGIN_CLAP&&mulib_audio_pluginscan_format("foo.vst3")==MULIB_AUDIO_PLUGIN_VST3);
    mulib_audio_pluginipc_message messages[3],m={0},out;mulib_audio_pluginipc ipc;assert(mulib_audio_spsc_init(&ipc.requests,messages,3,sizeof(m)));m.serial=42;m.bytes=1;m.payload[0]=13;assert(mulib_audio_pluginipc_send(&ipc.requests,&m));assert(mulib_audio_pluginipc_recv(&ipc.requests,&out)&&out.serial==42&&out.payload[0]==13);
}
static void analysis(void){
    NEAR(mulib_dsp_window(MULIB_DSP_HANN,0,8,0),0,0);NEAR(mulib_dsp_window(MULIB_DSP_HANN,4,9,0),1,1e-12);
    float x[256],y[256]={0};mulib_dsp_stft_complex bins[256];double spectrum[129],prev[129],phase[129];for(size_t i=0;i<256;i++)x[i]=(float)sin(MULIB_DSP_TAU*8*i/256);
    assert(mulib_dsp_stft_analyze(bins,x,NULL,256));assert(mulib_audio_spectrum(spectrum,129,bins,256,1,false));NEAR(spectrum[8],1,1e-6);mulib_dsp_phasevocoder(bins,129,prev,phase,256,64,64,true);assert(mulib_dsp_stft_synthesize(y,bins,NULL,256));for(size_t i=0;i<256;i++)NEAR(y[i],x[i],1e-6);
    double confidence;NEAR(mulib_audio_pitchdetect(x,256,48000,20,70,.8,&confidence),1500,2);assert(confidence>.99);
    float onset[200]={0};for(size_t i=0;i<200;i+=25)onset[i]=1;NEAR(mulib_audio_beatdetect(onset,200,50,100,140,&confidence),120,1e-8);
    double energies[]={.01,.01,1e-12};NEAR(mulib_audio_lufs_integrated(energies,3),-20.691,1e-8);mulib_audio_lufs_filter k={0};assert(isfinite(mulib_audio_lufs_weight(&k,1)));
    NEAR(mulib_audio_truepeak(x,256,4,8),1,.02);
    float delay[4]={0};mulib_audio_limiter lim={delay,4,0,.5,1,.99};for(int i=0;i<16;i++)assert(fabs(mulib_audio_limiter_tick(&lim,2))<=.500001);
    mulib_audio_dither d={{1,{0},0},0};for(int i=0;i<100;i++)assert(abs(mulib_audio_dither_quantize(&d,0,16,0))<=1);
}
int main(void){
    infrastructure();oscillators();modulation();filters();instruments();musical();midi();effects();offline();time_and_edit();graph();recording();plugins();analysis();
    puts("music synthesis and DAW kernel regressions passed");return 0;
}
