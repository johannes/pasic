# miniaudio

Single-file audio playback library by David Reid, used by the PASIC runtime
for `PLAY`, `SOUND`, and `BEEP` (DESIGN.md §14.9). It opens the platform's
audio system at runtime (PipeWire/PulseAudio/ALSA/JACK on Linux, CoreAudio on
macOS, WASAPI on Windows), so PASIC needs no audio libraries at build time.

- Version: 0.11.26
- Source: https://github.com/mackron/miniaudio (`miniaudio.h`, unmodified)
- License: public domain (Unlicense) or MIT No Attribution, see LICENSE
