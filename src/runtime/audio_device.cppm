// Audio device output for PLAY/SOUND/BEEP through miniaudio
// (third_party/miniaudio), which picks the platform's audio system at
// runtime: PipeWire/PulseAudio/ALSA/JACK on Linux, CoreAudio on macOS,
// WASAPI/DirectSound on Windows. No audio library is needed at build time.

module;
export module pasic.audio;

import std;

export import pasic.runtime;

export namespace pasic::runtime {

// Opens the default playback device. On failure returns nullptr and sets
// `error` (no audio system, no device, ...).
std::unique_ptr<AudioSink> open_audio_device(std::string& error);

// "miniaudio <version>", for phpinfo().
std::string audio_library();

}  // namespace pasic::runtime
