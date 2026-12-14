Yes — you can absolutely build an “Audacity‑like” DAW/voice‑editor around existing DSP libraries, though there’s no single drop‑in *“Audacity core”* in C.  
Instead, you stitch together a few well‑established audio libraries:  

---

## 🛠 Core Audio Processing & Editing Libraries in C

### 1. **libsndfile**
- **Purpose:** Read/write WAV, AIFF, FLAC, OGG, etc.  
- **URL:** https://libsndfile.github.io/libsndfile/  
- **Bindings:** C, C++, Python (`pysoundfile`), Rust (`hound`/`sndfile-sys`), etc.  
- *In Audacity:* Similar role — handles file I/O for waveform data.

---

### 2. **SoX / libsox**
- **Purpose:** General audio processing — filtering, EQ, reverb, resampling, compression.  
- **URL:** http://sox.sourceforge.net/  
- **Bindings:** C API, bindings for Python, Ruby, etc.  
- Essentially a DSP Swiss Army knife; can be embedded as a library to run effects.

---

### 3. **FFmpeg (libavcodec, libavformat, libswresample)**
- **Purpose:** Decoding, encoding, resampling all sorts of audio formats/codecs (MP3, AAC, Opus…).  
- **URL:** https://ffmpeg.org/  
- **Bindings:** Widely available — Python (`ffmpeg-python`), Rust (`ffmpeg-sys`), Go, Node.js, etc.  
- Gives you format breadth Audacity supports.

---

### 4. **PortAudio**
- **Purpose:** Real‑time recording and playback across platforms.  
- **URL:** http://www.portaudio.com/  
- **Bindings:** Python (`pyaudio`), Rust (`portaudio-rs`), etc.  
- Used by Audacity itself for cross‑platform sound I/O.

---

### 5. **BS2B, LADSPA, LV2 plugins**
- **Purpose:** Modular plugins for EQ, compression, filters.  
- **LADSPA:** http://www.ladspa.org/  
- **LV2:** https://lv2plug.in/  
- Both support C and multiple language bindings; you can embed a plugin host in your app.

---

### 6. **Rubber Band Library**
- **Purpose:** High‑quality time‑stretch / pitch‑shift (used by Audacity).  
- **URL:** https://breakfastquay.com/rubberband/  
- **Bindings:** C++, available bindings in Python, etc.

---

## 🏗 Bringing It Together
If you wanted to build a minimal “MyAudacity” in C:
- **PortAudio** → capture mic input / play back audio.  
- **libsndfile** → save/load project audio files.  
- **FFmpeg** → support all common media formats.  
- **SoX/libsox** + **LADSPA/LV2** → run editing effects.  
- **Rubber Band** → time‑stretch without pitch shift (or vice versa).  
- **GUI layer**: e.g., GTK, Qt, or Dear ImGui.  
- **Project state** → your own C structs / JSON storage.

---

## 💡 Reality check
Audacity itself **is open source and written in C++**, using many of these exact libraries (libsndfile, PortAudio, etc.).  
You could:
- Fork Audacity: https://github.com/audacity/audacity  
- Strip it to the core processing + load/save logic.  
- Bind its internals into Python, Rust, Go, etc., via C wrappers.

That’s effectively “taking Audacity’s brain” without its UI bloat.

---

If you’d like, I can map out a **dependency diagram showing exactly which Audacity subsystems call which libraries** so you know what minimal set you’d need to replicate its audio engine. That would save you weeks of reading its source.  

Do you want me to prepare that dependency map?