# Music synthesis and DAW kernels

The audio extension adds 160 public C11 headers. Each uses static-inline definitions and requires no MULIB_IMPL switch. The portable surface also compiles as C++17. Include only the kernels you use and link the math library where required. The existing interleaved PCM, MIDI file, filter, mixer, and codec kernels remain unchanged. The new `audio-block` view can wrap their existing interleaved PCM buffers with per-channel pointers and a stride equal to channel count.

## Ownership and execution

* Initialize mutable state and caller-backed buffers before playback, typically by zeroing state, supplying valid descriptors, and calling the relevant init/set/prepare functions.
* All sample counts are frames unless a function explicitly takes scalar samples. Planar channel buffers have stride 1; interleaved channel pointers refer to successive channels of frame zero.
* Unless a function documents aliasing, mutable and read-only spans must not partially overlap. All data and parameter values must be finite and in their documented domains. A tick primitive expects prepared state, valid indices and exclusively owned writable storage. It is not a general untrusted-input validator.
* DSP ticks, SPSC push/pop, and the compiled schedule do not allocate or call blocking APIs. Bound graph size, sample count, voice count, event capacity and filter length at preparation time. Runtime deadlines still require machine-specific benchmarks.
* File I/O, graph compilation, plugin discovery/activation and device negotiation belong on a control or worker thread. The offline sinc, FFT-based preparation and minimum-phase table construction may be expensive. Do not construct tables or allocate state in a device callback.
* `mulib_audio_process_context` carries absolute frame position, sample rate, borrowed input/output bus arrays and sorted absolute-frame events. `mulib_audio_event_offset` gives a block-relative offset. Prepare, reset and destroy with processing stopped. Processors must explicitly consume the events, clear unused outputs and propagate error codes.
* A ring of N slots holds N−1 elements. SPSC requires one producer and one consumer and lock-free GCC/Clang atomics. Publish a graph only from the control thread, commit at a block boundary on the render thread, and free only plans returned by collect. Retire the last active plan after stopping the audio thread.
* Audio blocks are binary32 floats and may exceed unit amplitude. Clamp or limit during final output. Smoothing and envelopes use sample counts or explicitly documented seconds. The clock and transport are sample-frame based.
* The graph kernels compute dependency order, liveness, feedback edges, latency and independent levels. The host binds each processor's buffers, mixes routes and allocates compensation/feedback delay lines before running the schedule. A delayed edge must have enough storage for the processing quantum when using the split-block feedback API.

## Portable build and regression suite

From the Millstone directory:

```sh
make build/test-musynth-kernels
./build/test-musynth-kernels
sh tests/check-musynth.sh
make build/mulib-musynth
./build/mulib-musynth note.wav 69
```

The example writes one isolated test note. The regression exercises waveform and envelope state, MIDI, musical time, graph planning, signal analysis, recording, and offline rendering. The separate SPSC test uses two POSIX threads. The Linux IPC test maps a relocatable shared queue at two addresses and verifies FIFO messages across processes.

## Optional native SDKs

Each SDK adapter is header-only and compiled only with its enable macro. SDK headers and native libraries must be installed by the consumer. Native dependencies are not vendored.

| Header | Enable macro | Link/include prerequisites |
|---|---|---|
| audio-jack | MULIB_AUDIO_ENABLE_JACK | JACK headers, libjack |
| audio-alsa, midi-alsa | MULIB_AUDIO_ENABLE_ALSA | ALSA headers, libasound |
| audio-pipewire | MULIB_AUDIO_ENABLE_PIPEWIRE | PipeWire and SPA headers, libpipewire-0.3 |
| audio-portaudio | MULIB_AUDIO_ENABLE_PORTAUDIO | portaudio.h, libportaudio |
| audio-clap | MULIB_AUDIO_ENABLE_CLAP | CLAP SDK |
| audio-lv2 | MULIB_AUDIO_ENABLE_LV2 | LV2 and Lilv headers, liblilv-0 |
| audio-ladspa | MULIB_AUDIO_ENABLE_LADSPA | ladspa.h and plugin descriptor |
| audio-vst3 | MULIB_AUDIO_ENABLE_VST3 | C++17, VST3 pluginterfaces/SDK and host support |
| audio-pluginscan | MULIB_AUDIO_ENABLE_POSIX | POSIX spawn and wait |

JACK creates and registers caller-selected ports, supplies planar buffers and short MIDI events, and starts a server-backed callback. A server must already be running. Reprepare on sample-rate or block-size changes before continuing with incompatible capacities. ALSA uses blocking interleaved float PCM calls intended for a worker, with recover/retry for underruns. ALSA sequencer MIDI is nonblocking. Native PipeWire playback requires the host's loop and initialization; PortAudio requires host initialization/termination and uses its default devices. SDK-specific thread and lifecycle constraints still apply. The offline and null backends run without an audio server.

Plugin helpers implement lifecycle and native processing entry points. The DAW must supply module loading, a host context, plugin-specific features, parameter-event translation, complete preset/session integration, native editor embedding and crash-recovery policy. For VST3, component/controller connection, native buses, parameter queues and host SDK linkage are the caller's responsibility. The scan helper enumerates candidates in a supplied directory, classifies formats, spawns an external scanner and offers POSIX module and symbol loading. Recursive search policy, timeout and worker termination belong to the host. The plugin IPC queue message is bounded to 240 payload bytes. The relocatable shared ring supports independently mapped addresses. Use a separate shared buffer protocol for PCM and large state transfers.

## Important scope and remaining engineering

These are composable kernels, with reference rather than production-specific DSP and host policies. Several advanced algorithms have deliberately bounded profiles: linear-interpolated fractional delays, dual-head time-domain pitch shifting, explicit nonlinear ladder, offline sinc resampling, direct/partitioned FIR, 48 kHz K weighting, oversampled peak estimation, PCM16 RIFF streaming, MIDI 1 short-message JACK/ALSA input and partial MIDI 2 UMP conversion. LUFS integrated calculation takes caller-prepared weighted 400 ms block energies with the appropriate channel weights and overlap. True peak estimation is not claimed to be a certified BS.1770 meter. Time signatures are constant per meter mapping; higher-level meter changes and mixed-meter editing need host integration. Plugin IPC transport is not a complete sandbox or plugin bridge, and the render scheduler dispatches independent groups through a caller-supplied barrier-aware worker interface. ALSA and PortAudio expose device enumeration; detailed connection policy and negotiated stream changes remain host responsibilities.

For release-quality systems, validate on real audio hardware and plugin collections, characterize oscillator aliasing, measure scheduling deadlines, test resampling and loudness against standardized vectors, measure device latency, and fuzz file and protocol parsers.

## Kernel reference

| Header | Purpose | Dependencies |
|---|---|---|
| `mulib-audio-alsa.h` | Optional ALSA interleaved float PCM provider, blocking worker-thread I/O. | None |
| `mulib-audio-arena.h` | Aligned, bounded scratch allocations with block reset. | None |
| `mulib-audio-automation.h` | Bounded sorted sample-frame automation lane with replace and interpolation. | audio-curve |
| `mulib-audio-autowrite.h` | Read/touch/latch/write automation mode state and bounded point recording. | audio-automation |
| `mulib-audio-beatdetect.h` | Tempo estimation from a nonnegative onset-strength series via normalized autocorrelation. | audio-pitchdetect |
| `mulib-audio-bitcrusher.h` | Bit-depth quantization and sample hold decimation. | None |
| `mulib-audio-block.h` | Borrowed planar or interleaved audio views. Stride is measured in floats. | None |
| `mulib-audio-bounce.h` | Offline processor output capture into caller-backed interleaved PCM. | audio-offline |
| `mulib-audio-bus.h` | Accumulate a gain-scaled multichannel block into a matching bus. | audio-block |
| `mulib-audio-cache.h` | Caller-backed keyed PCM cache with pinning and LRU replacement. | None |
| `mulib-audio-chorus.h` | Multi-tap chorus with independently phased modulated delay voices. | dsp-phase, dsp-fractionaldelay |
| `mulib-audio-clap.h` | Optional CLAP host plugin instantiation, lifecycle and native process forwarding. | None |
| `mulib-audio-comping.h` | Resolve nonoverlapping selected recording slices to their source take. | None |
| `mulib-audio-crossfade.h` | Linear or equal-power crossfade between matching PCM buffers. | dsp-phase |
| `mulib-audio-curve.h` | Hold, linear, smoothstep and exponential interpolation. | None |
| `mulib-audio-denormal.h` | Portable explicit subnormal suppression (no host floating-point mode changes). | None |
| `mulib-audio-deviceinfo.h` | Caller-backed device capability list and exact-rate/channel negotiation. | None |
| `mulib-audio-dither.h` | Deterministic TPDF dither with optional first-order error feedback and signed PCM quantization. | dsp-noise |
| `mulib-audio-event.h` | Absolute sample event with note, MIDI or parameter payload. | None |
| `mulib-audio-eventqueue.h` | Fixed-capacity stable time-ordered event queue. Single owner. | audio-event |
| `mulib-audio-fdn.h` | Four-line feedback-delay reverb with orthogonal Hadamard mixing. | dsp-fractionaldelay |
| `mulib-audio-feedback.h` | Explicit feedback ring with split block read/write; delay must cover one render block. | None |
| `mulib-audio-flanger.h` | Modulated short feedback delay. | dsp-fractionaldelay, dsp-phase |
| `mulib-audio-freeze.h` | Caller-backed frozen PCM cache keyed by track revision and render format. | audio-block |
| `mulib-audio-graph.h` | Caller-backed graph of node-indexed connections; delayed edges break instantaneous dependencies. | audio-node |
| `mulib-audio-graphswap.h` | Single producer/single render thread ownership exchange with deferred reclamation. | None |
| `mulib-audio-jack.h` | Optional JACK full-duplex planar callback adapter with MIDI input ports supplied by caller. | audio-process |
| `mulib-audio-ladspa.h` | Optional LADSPA descriptor instance, caller-provided port buffers and lifecycle. | None |
| `mulib-audio-limiter.h` | Lookahead peak limiter using preallocated delay, immediate gain reduction and smooth release. | None |
| `mulib-audio-liveness.h` | Compute last consumers and greedy reusable slot assignment in topological order. | audio-graph |
| `mulib-audio-lufs.h` | BS.1770 48 kHz K weighting and gated integrated loudness from 400 ms block energies. | None |
| `mulib-audio-lv2.h` | Optional Lilv LV2 instantiation and port binding (caller supplies world and host features). | None |
| `mulib-audio-metronome.h` | Sample-accurate beat click generation at constant tempo, accented downbeats. | dsp-phase |
| `mulib-audio-node.h` | Processor node descriptor and typed audio/event ports. | audio-process |
| `mulib-audio-null.h` | Deterministic hardware-free processing driver. | audio-offline |
| `mulib-audio-offline.h` | Deterministic block renderer and sink using a prepared processor. | audio-process |
| `mulib-audio-parallel.h` | Dependency levels for executing independent DAG nodes; caller supplies RT worker dispatch. | audio-graph |
| `mulib-audio-param.h` | Linear, logarithmic, integer, and switched parameter mapping. | None |
| `mulib-audio-pdc.h` | Longest-path latency propagation and per-edge compensation in instantaneous DAG. | audio-graph |
| `mulib-audio-peaks.h` | Min/max waveform cache building and merging to coarser levels. | None |
| `mulib-audio-phaser.h` | Allpass cascade and dry/wet blend. | dsp-allpass |
| `mulib-audio-pipewire.h` | Optional native PipeWire output-stream process callback using negotiated interleaved F32 buffers. | audio-process |
| `mulib-audio-pitchdetect.h` | Normalized autocorrelation pitch estimate with local-peak selection and interpolation. | None |
| `mulib-audio-pitchshift.h` | Dual-read-head delay pitch shifter with triangular crossfades (time-domain). | dsp-fractionaldelay, dsp-phase |
| `mulib-audio-plugin.h` | Native plugin descriptor, lifecycle and processor ABI. | audio-process, audio-param |
| `mulib-audio-plugingui.h` | Host/provider editor lifecycle and parent window handles with API negotiation. | None |
| `mulib-audio-pluginipc.h` | Bounded request/response queues and relocatable shared-memory SPSC channels. | audio-spsc |
| `mulib-audio-pluginparam.h` | Plugin parameter lookup by stable ID and normalized conversion. | audio-plugin |
| `mulib-audio-pluginscan.h` | Plugin candidate classification and isolated POSIX scan subprocess status (caller supplies scanner executable). | None |
| `mulib-audio-pluginstate.h` | Bounded little-endian plugin state blob framing with format magic, version and length. | None |
| `mulib-audio-pool.h` | Fixed-size caller-backed buffer leases, exclusive owner. | None |
| `mulib-audio-portaudio.h` | Optional PortAudio callback adapter for noninterleaved float buffers. | audio-process |
| `mulib-audio-process.h` | Versioned callback contract. Prepare/reset/destroy on control thread; process on exclusive render thread. | audio-block, audio-event, audio-arena |
| `mulib-audio-punch.h` | Intersect recording block with a configured sample-frame punch interval. | None |
| `mulib-audio-readahead.h` | Worker-side refill from PCM reader into a stream; preserves unqueued pending frames. | audio-reader, audio-stream |
| `mulib-audio-reader.h` | Incremental little-endian PCM16 data reader for a caller-positioned FILE stream. | None |
| `mulib-audio-record.h` | Audio-thread recording FIFO and worker-thread draining into PCM writer. | audio-stream, audio-writer |
| `mulib-audio-recovery.h` | Recover complete PCM frames from recorded byte length; compute RIFF PCM16 header. | None |
| `mulib-audio-region.h` | Non-destructive clip region with source offset and checked split. | None |
| `mulib-audio-ringmod.h` | Bipolar ring modulation. | None |
| `mulib-audio-route.h` | Apply explicit gain and channel mapping for sends and sidechain buses. | audio-block |
| `mulib-audio-saturation.h` | Symmetric and bias-adjusted hyperbolic tangent saturator. | None |
| `mulib-audio-schedule.h` | Execute a precompiled processor plan with per-node processing contexts. | audio-process |
| `mulib-audio-smoothing.h` | Sample-count linear parameter ramps with exact endpoint. | None |
| `mulib-audio-spectrum.h` | Compute one-sided amplitude and decibel spectrum from a real FFT. | dsp-stft |
| `mulib-audio-spsc.h` | Bounded, atomic single-producer/single-consumer ring. GCC/Clang lock-free size_t atomics required. | None |
| `mulib-audio-stream.h` | SPSC PCM frame FIFO transferring whole interleaved frames. | audio-spsc |
| `mulib-audio-take.h` | Bounded recording take registry and selected take. | None |
| `mulib-audio-timecode.h` | Non-drop and 29.97/59.94 drop-frame SMPTE conversion. | None |
| `mulib-audio-toposort.h` | Stable Kahn sorting of instantaneous dependencies; fails on cycle. | audio-graph |
| `mulib-audio-transient.h` | Energy-ratio onset detector with attack refractory period. | None |
| `mulib-audio-transport.h` | Sample-clock transport with loop-aware contiguous spans. | None |
| `mulib-audio-tremolo.h` | Bipolar modulation of gain with normalized depth. | None |
| `mulib-audio-truepeak.h` | Offline oversampled peak estimation using windowed-sinc interpolation. | dsp-sinc |
| `mulib-audio-vibrato.h` | Wet-only modulated fractional delay. | dsp-fractionaldelay |
| `mulib-audio-vocoder.h` | Filter-bank envelope-transfer vocoder. | dsp-svf, dsp-follower |
| `mulib-audio-vst3.h` | Optional C++ VST3 SDK component/processor bridge, caller owns module and component references. | None |
| `mulib-audio-warp.h` | Strictly increasing timeline warp markers and fractional source mapping. | None |
| `mulib-audio-waveshaper.h` | Transfer table waveshaping and polynomial soft clipping. | None |
| `mulib-audio-writer.h` | Incremental little-endian PCM16 writing, clipping finite input, frame count tracked. | audio-recovery |
| `mulib-audio-xrun.h` | Render-thread owned deadline telemetry using caller-supplied nanoseconds. | None |
| `mulib-dsp-adsr.h` | Sample-count ADSR with exact transitions, zero-duration stages and legato retrigger. | None |
| `mulib-dsp-allpass.h` | First-order and integer-delay allpass filters (absolute gain < 1). | None |
| `mulib-dsp-biquad-design.h` | RBJ biquad coefficients, independently computed from filter history. | dsp-phase |
| `mulib-dsp-blit.h` | Normalized band-limited impulse train via Dirichlet kernel. | dsp-phase |
| `mulib-dsp-chaos.h` | Logistic and Hénon chaotic maps. | None |
| `mulib-dsp-comb.h` | Feedforward or feedback integer-delay comb filters. | None |
| `mulib-dsp-convolution.h` | Streaming direct FIR convolution using caller-backed circular history. | dsp-stft |
| `mulib-dsp-dahdsr.h` | Delay/attack/hold/decay/sustain/release envelope. | dsp-adsr |
| `mulib-dsp-dcblock.h` | First-order high-pass DC blocker. | None |
| `mulib-dsp-follower.h` | Rectified attack/release envelope follower. | None |
| `mulib-dsp-formant.h` | Weighted bank of state-variable band-pass filters. | dsp-svf |
| `mulib-dsp-fractionaldelay.h` | Persistent fractional delay with linear interpolation; delay in [1,n-1]. | None |
| `mulib-dsp-hardsync.h` | Hard-reset slave at master wrap; caller handles discontinuity correction for nonsine waves. | dsp-phase |
| `mulib-dsp-ladder.h` | Four nonlinear one-pole stages with bounded resonance feedback (explicit discretization). | None |
| `mulib-dsp-lfo.h` | Free-running or retriggerable LFO with bipolar/unipolar output. | dsp-oscillator |
| `mulib-dsp-minblep.h` | Insert a caller-generated minimum-phase band-limited step residual into a correction ring. | dsp-stft |
| `mulib-dsp-modcurve.h` | Signed power, unipolar, bipolar and smoothstep modulation mapping. | None |
| `mulib-dsp-modmatrix.h` | Accumulate a bounded modulation routing matrix. | None |
| `mulib-dsp-mseg.h` | Caller-defined multi-segment envelope, adjustable curve and optional sustain segment. | None |
| `mulib-dsp-noise.h` | Deterministic white, filtered pink and bounded Brownian noise. | None |
| `mulib-dsp-onepole.h` | Single-pole low-pass/high-pass state. | dsp-phase |
| `mulib-dsp-oscillator.h` | Persistent sine, triangle, band-limited saw and pulse oscillators. | dsp-phase, dsp-polyblep |
| `mulib-dsp-oversample.h` | Offline integer-ratio band-limited up/downsampling. Separate input and output buffers. | dsp-sinc |
| `mulib-dsp-phase.h` | Persistent normalized phase and fractional advance, including negative frequencies. | None |
| `mulib-dsp-phasevocoder.h` | Per-bin phase unwrapping and synthesis phase propagation for arbitrary hop ratios. | dsp-stft |
| `mulib-dsp-polyblep.h` | Polynomial band-limited step correction for positive phase increment < .5. | None |
| `mulib-dsp-portamento.h` | Pitch glide in semitones with a linear sample ramp. | audio-smoothing |
| `mulib-dsp-pwm.h` | Pulse oscillator with per-sample duty cycle modulation. | dsp-oscillator |
| `mulib-dsp-samplehold.h` | Triggered sample-and-hold with rising-edge detection. | None |
| `mulib-dsp-sinc.h` | Windowed-sinc interpolation with caller-specified half width and cutoff. | dsp-phase |
| `mulib-dsp-slew.h` | Asymmetric bounded slew per sample. | None |
| `mulib-dsp-stft.h` | Radix-2 complex FFT and real-window analysis/synthesis; caller supplies scratch. | dsp-phase |
| `mulib-dsp-supersaw.h` | Caller-backed detuned band-limited saw ensemble. | dsp-oscillator |
| `mulib-dsp-svf.h` | Topology-preserving transform state-variable filter, simultaneous LP/BP/HP. | dsp-phase |
| `mulib-dsp-wavetable.h` | Periodic linear or cubic interpolation of caller-supplied samples. | dsp-phase |
| `mulib-dsp-wavetablebank.h` | Additive harmonic band-limited table generation and frequency-dependent table selection. | dsp-wavetable |
| `mulib-dsp-window.h` | Hann, Hamming, Blackman, Kaiser and rectangular windows. | dsp-phase |
| `mulib-midi-alsa.h` | Optional nonblocking ALSA sequencer input/output for short MIDI messages. | midi-message |
| `mulib-midi-cc.h` | Controller bank, paired 14-bit controls and RPN/NRPN data entry. | None |
| `mulib-midi-clock.h` | MIDI beat clock tracking with smoothed inter-pulse period and song position. | midi-message |
| `mulib-midi-message.h` | Fixed-size MIDI 1.0 short messages and channel voice validation. | None |
| `mulib-midi-mpe.h` | Per-member-channel MPE expression state for pitch bend, pressure, and CC74. | midi-message |
| `mulib-midi-pattern.h` | Editable bounded tick-based MIDI notes, stable start ordering. | None |
| `mulib-midi-pianoroll.h` | Note hit testing, transposition and grid snapping on a MIDI pattern. | midi-pattern, music-grid |
| `mulib-midi-sequencer.h` | Scan sorted absolute-frame MIDI events for the next processing interval. | midi-message |
| `mulib-midi-stepseq.h` | Step-to-note pattern expansion with per-step gate and velocity. | midi-pattern |
| `mulib-midi-stream.h` | Incremental short-message parser with running status, real-time interleaving and SysEx skipping. | midi-message |
| `mulib-midi-sysex.h` | Bounded SysEx parser, excludes delimiters, preserves real-time interleaving. | None |
| `mulib-midi-ump.h` | Universal MIDI Packet word framing and MIDI 1 channel-voice conversion. | midi-message |
| `mulib-music-chord.h` | Construct chords from supplied intervals and rotate inversions. | None |
| `mulib-music-grid.h` | Checked nearest, floor and ceiling tick snapping. | None |
| `mulib-music-groove.h` | Swing and groove templates applied to normalized grid positions. | None |
| `mulib-music-interval.h` | Signed semitone arithmetic, inverted pitch classes and ratio conversion. | None |
| `mulib-music-meter.h` | Convert ticks to bar, beat and sub-beat for a constant meter. | None |
| `mulib-music-pitch.h` | MIDI semitone, frequency and cents conversion. | None |
| `mulib-music-quantize.h` | Quantize to a nonempty twelve-tone pitch-class mask, lower tie wins. | music-scale |
| `mulib-music-rhythm.h` | Exact rational beat subdivisions and Euclidean rhythm distribution. | None |
| `mulib-music-scala.h` | Parse Scala SCL scales (cents or ratios) and KBM integer mapping entries. | None |
| `mulib-music-scale.h` | Pitch class masks, rotations and membership for twelve-tone scales. | None |
| `mulib-music-tempomap.h` | Piecewise constant or linearly ramped BPM in tick space; integrate reciprocal tempo. | None |
| `mulib-music-time.h` | Integral musical ticks and frames with checked constant-tempo conversion. | None |
| `mulib-music-tuning.h` | Arbitrary periodic tunings with reference degree and period ratio. | None |
| `mulib-musynth-additive.h` | Phase-continuous inharmonic or harmonic partial bank; skip partials at Nyquist. | dsp-phase |
| `mulib-musynth-am.h` | Conventional amplitude modulation and suppressed-carrier modulation. | None |
| `mulib-musynth-arpeggiator.h` | Ordered arpeggio note selection, octave cycling, up/down/up-down. | musynth-notestack |
| `mulib-musynth-fm.h` | Instantaneous-frequency modulation of a phase-continuous sine. | dsp-phase |
| `mulib-musynth-granular.h` | Bounded caller-backed grains with independent rate and Hann envelopes. | dsp-phase |
| `mulib-musynth-karplus.h` | Karplus–Strong plucked string with caller-excited delay ring. | None |
| `mulib-musynth-modal.h` | Damped resonator bank driven by excitation. | dsp-phase |
| `mulib-musynth-notestack.h` | Bounded held-note stack and last/lowest/highest priority. | None |
| `mulib-musynth-pm.h` | Phase modulation and feedback operator. | dsp-phase |
| `mulib-musynth-polyphony.h` | Deterministic bounded allocation, released-first/oldest/quietest/round-robin stealing. | musynth-voice |
| `mulib-musynth-sampler.h` | Fractional mono sample playhead, forward/reverse, optional loop region. | None |
| `mulib-musynth-spectral.h` | Inverse real-spectrum synthesis and overlap-add using supplied bin magnitudes/phases. | dsp-phase |
| `mulib-musynth-subtractive.h` | Two oscillator subtractive voice with resonant filter and amplitude ADSR. | dsp-oscillator, dsp-svf, dsp-adsr |
| `mulib-musynth-unison.h` | Symmetric cents spread and equal-power stereo pan for unison voices. | dsp-phase |
| `mulib-musynth-voice.h` | Voice identity, gate, release and age. | None |
| `mulib-musynth-waveguide.h` | Bidirectional digital waveguide with reflective ends and junction excitation. | dsp-fractionaldelay |
| `mulib-musynth-wavetable.h` | Continuous phase with morphing between adjacent periodic tables. | dsp-wavetable |
