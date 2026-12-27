#pragma once
// PLAY, SOUND, and BEEP (console capability, DESIGN.md section 14.9).
//
// The runtime turns statements into a sequence of square-wave tones, as the
// PC speaker produced them, and hands them to an AudioSink supplied by the
// host: a real audio device (audio_device.hpp), a WAV file, or nothing.
// Timing semantics (foreground music waits, MB music plays in the
// background, PLAY(n)) live in Speaker, so they are the same for every sink.

#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace pasic::runtime {

// One note: `frequency` Hz for `sound` seconds, then `silence` seconds
// (articulation). frequency 0 is a rest.
struct Tone {
    double frequency = 0;
    double sound = 0;
    double silence = 0;

    double seconds() const { return sound + silence; }
    bool operator==(const Tone&) const = default;
};

// The PLAY macro language. Settings persist between PLAY statements, as in
// QuickBASIC.
class MusicParser {
public:
    // Appends the notes of `music` to `out`; raises error 5 (Illegal
    // function call) on invalid commands, and for X and "=" + VARPTR$, which
    // are not supported.
    void parse(std::string_view music, std::vector<Tone>& out);
    // MB (true) or MF (false), as last set.
    bool background() const { return background_; }

    // Frequency of note n (1..84; 1 = C in octave 0, 37 = middle C).
    static double note_frequency(int n);

private:
    void note(int n, double length, int dots, std::vector<Tone>& out) const;

    int octave_ = 4;
    int length_ = 4;    // L: 1 whole, 4 quarter, ...
    int tempo_ = 120;   // T: quarter notes per minute
    double articulation_ = 7.0 / 8.0;  // MN 7/8, ML 1, MS 3/4
    bool background_ = false;
};

// SOUND frequency, duration (clock ticks, 18.2 per second).
Tone sound_tone(double frequency, double ticks);

// Renders tones as a square wave. Not thread-safe by itself.
class ToneGenerator {
public:
    void push(const Tone& tone) { queue_.push_back(tone); }
    void clear();
    // Fills `out` with `count` samples in [-1, 1] at `rate` Hz; silence when
    // the queue is empty.
    void render(float* out, std::size_t count, double rate);
    double pending_seconds() const;
    std::size_t pending_notes() const { return queue_.size(); }

private:
    std::deque<Tone> queue_;
    double elapsed_ = 0;  // seconds into queue_.front()
    double phase_ = 0;    // 0..1 within the square wave period
};

// Where tones go. Implementations must be safe to call from the PHP thread
// while an audio thread consumes them.
class AudioSink {
public:
    virtual ~AudioSink() = default;
    virtual void play(const Tone& tone) = 0;
    // Stops whatever is playing (SOUND f, 0 / end of program).
    virtual void stop() = 0;
    // Queued but not yet played.
    virtual double pending_seconds() = 0;
    virtual std::size_t pending_notes() = 0;
    // A realtime sink takes as long as the music; Speaker waits for it.
    virtual bool realtime() const = 0;
};

// No sound. With `realtime`, notes still take their time (for programs
// that use music for pacing); otherwise they finish instantly.
std::unique_ptr<AudioSink> make_silent_sink(bool realtime);

// Writes 16-bit mono PCM at 22050 Hz to a WAV file at the end, through
// `write` (the host's file API). Not realtime.
std::unique_ptr<AudioSink> make_wav_sink(std::function<void(std::string_view)> write);

class Speaker {
public:
    // `sleep(seconds)` lets the host flush the screen and wait.
    Speaker(std::unique_ptr<AudioSink> sink, std::function<void(double)> sleep)
        : sink_(std::move(sink)), sleep_(std::move(sleep)) {}

    void play(std::string_view music);
    void sound(double frequency, double ticks);
    void beep();
    // PLAY(n): notes in the background queue.
    std::int64_t queued_notes();
    void stop() { sink_->stop(); }

private:
    void enqueue(const Tone& tone, bool background);
    void wait_until_pending(double seconds);

    static constexpr std::size_t background_limit = 32;  // QuickBASIC's music buffer
    std::unique_ptr<AudioSink> sink_;
    std::function<void(double)> sleep_;
    MusicParser parser_;
};

}  // namespace pasic::runtime
