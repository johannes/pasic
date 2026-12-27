#include "runtime/sound.hpp"

#include <algorithm>
#include <chrono>
#include <cctype>
#include <cmath>
#include <cstring>
#include <mutex>

#include "runtime/runtime.hpp"

namespace pasic::runtime {

// ------------------------------------------------------------ PLAY strings

double MusicParser::note_frequency(int n) { return 261.6255653005986 * std::pow(2.0, (n - 37) / 12.0); }

void MusicParser::note(int n, double length, int dots, std::vector<Tone>& out) const {
    double seconds = 60.0 / tempo_ * 4.0 / length;
    double extra = seconds;
    for (int i = 0; i < dots; ++i) {
        extra /= 2;
        seconds += extra;
    }
    if (n == 0) {
        out.push_back(Tone{0, 0, seconds});
        return;
    }
    out.push_back(Tone{note_frequency(n), seconds * articulation_, seconds * (1 - articulation_)});
}

void MusicParser::parse(std::string_view music, std::vector<Tone>& out) {
    std::size_t i = 0;
    auto skip_blanks = [&] {
        while (i < music.size() && (music[i] == ' ' || music[i] == '\t' || music[i] == ';')) ++i;
    };
    // Optional decimal number; -1 if absent.
    auto number = [&]() -> long {
        skip_blanks();
        if (i < music.size() && music[i] == '=') raise(5);  // "=" + VARPTR$(): not supported
        if (i >= music.size() || !std::isdigit(static_cast<unsigned char>(music[i]))) return -1;
        long n = 0;
        while (i < music.size() && std::isdigit(static_cast<unsigned char>(music[i]))) {
            n = std::min(n * 10 + (music[i] - '0'), 100000L);
            ++i;
        }
        return n;
    };
    auto required = [&](long lo, long hi) -> long {
        long n = number();
        if (n < lo || n > hi) raise(5);
        return n;
    };
    auto dots = [&] {
        int d = 0;
        skip_blanks();
        while (i < music.size() && music[i] == '.') {
            ++d;
            ++i;
            skip_blanks();
        }
        return d;
    };

    while (true) {
        skip_blanks();
        if (i >= music.size()) break;
        char c = static_cast<char>(std::toupper(static_cast<unsigned char>(music[i++])));
        switch (c) {
            case 'A': case 'B': case 'C': case 'D': case 'E': case 'F': case 'G': {
                static constexpr int offsets[] = {9, 11, 0, 2, 4, 5, 7};  // A..G from C
                int n = octave_ * 12 + offsets[c - 'A'] + 1;
                skip_blanks();
                if (i < music.size() && (music[i] == '#' || music[i] == '+')) {
                    ++n;
                    ++i;
                } else if (i < music.size() && music[i] == '-') {
                    --n;
                    ++i;
                }
                if (n < 1 || n > 84) raise(5);
                long length = number();
                if (length == 0 || length > 64) raise(5);
                note(n, length < 0 ? length_ : length, dots(), out);
                break;
            }
            case 'N': {
                int n = static_cast<int>(required(0, 84));
                note(n, length_, dots(), out);
                break;
            }
            case 'P': {
                long length = required(1, 64);
                note(0, static_cast<double>(length), dots(), out);
                break;
            }
            case 'O': octave_ = static_cast<int>(required(0, 6)); break;
            case '<': octave_ = std::max(octave_ - 1, 0); break;
            case '>': octave_ = std::min(octave_ + 1, 6); break;
            case 'L': length_ = static_cast<int>(required(1, 64)); break;
            case 'T': tempo_ = static_cast<int>(required(32, 255)); break;
            case 'M': {
                if (i >= music.size()) raise(5);
                char m = static_cast<char>(std::toupper(static_cast<unsigned char>(music[i++])));
                switch (m) {
                    case 'N': articulation_ = 7.0 / 8.0; break;
                    case 'L': articulation_ = 1.0; break;
                    case 'S': articulation_ = 3.0 / 4.0; break;
                    case 'F': background_ = false; break;
                    case 'B': background_ = true; break;
                    default: raise(5);
                }
                break;
            }
            default: raise(5);  // includes X (execute substring): not supported
        }
    }
}

Tone sound_tone(double frequency, double ticks) {
    if (ticks < 0 || ticks > 65535) raise(5);
    if (ticks > 0 && (frequency < 37 || frequency > 32767)) raise(5);
    double seconds = ticks / 18.2065;
    // QuickBASIC programs use SOUND 32767, n for silent pauses.
    if (frequency >= 20000) return Tone{0, 0, seconds};
    return Tone{frequency, seconds, 0};
}

// --------------------------------------------------------- tone generator

void ToneGenerator::clear() {
    queue_.clear();
    elapsed_ = 0;
}

double ToneGenerator::pending_seconds() const {
    double total = -elapsed_;
    for (const Tone& t : queue_) total += t.seconds();
    return std::max(total, 0.0);
}

void ToneGenerator::render(float* out, std::size_t count, double rate) {
    constexpr double amplitude = 0.2;
    constexpr double ramp = 0.002;  // seconds of fade in/out against clicks
    double step = 1.0 / rate;
    for (std::size_t k = 0; k < count; ++k) {
        while (!queue_.empty() && elapsed_ >= queue_.front().seconds()) {
            elapsed_ -= queue_.front().seconds();
            queue_.pop_front();
        }
        float sample = 0;
        if (!queue_.empty()) {
            const Tone& t = queue_.front();
            if (t.frequency > 0 && elapsed_ < t.sound) {
                double gain = std::min({1.0, elapsed_ / ramp, (t.sound - elapsed_) / ramp});
                sample = static_cast<float>((phase_ < 0.5 ? amplitude : -amplitude) * gain);
                phase_ += t.frequency * step;
                phase_ -= std::floor(phase_);
            }
            elapsed_ += step;
        }
        out[k] = sample;
    }
}

// ------------------------------------------------------------------ sinks

namespace {

class SilentSink : public AudioSink {
public:
    explicit SilentSink(bool realtime) : realtime_(realtime) {}

    void play(const Tone& tone) override {
        if (!realtime_) return;
        std::lock_guard lock(mutex_);
        expire();
        double start = notes_.empty() ? now() : notes_.back();
        notes_.push_back(start + tone.seconds());
    }
    void stop() override {
        std::lock_guard lock(mutex_);
        notes_.clear();
    }
    double pending_seconds() override {
        std::lock_guard lock(mutex_);
        expire();
        return notes_.empty() ? 0 : notes_.back() - now();
    }
    std::size_t pending_notes() override {
        std::lock_guard lock(mutex_);
        expire();
        return notes_.size();
    }
    bool realtime() const override { return realtime_; }

private:
    static double now() {
        return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    }
    void expire() {
        double t = now();
        while (!notes_.empty() && notes_.front() <= t) notes_.pop_front();
    }

    bool realtime_;
    std::mutex mutex_;
    std::deque<double> notes_;  // end times
};

class WavSink : public AudioSink {
public:
    explicit WavSink(std::function<void(std::string_view)> write) : write_(std::move(write)) {}
    ~WavSink() override {
        auto put16 = [&](std::string& s, std::uint32_t v) {
            s += static_cast<char>(v & 0xff);
            s += static_cast<char>((v >> 8) & 0xff);
        };
        auto put32 = [&](std::string& s, std::uint32_t v) {
            put16(s, v & 0xffff);
            put16(s, v >> 16);
        };
        std::string header = "RIFF";
        auto data_size = static_cast<std::uint32_t>(samples_.size() * 2);
        put32(header, 36 + data_size);
        header += "WAVEfmt ";
        put32(header, 16);
        put16(header, 1);  // PCM
        put16(header, 1);  // mono
        put32(header, rate);
        put32(header, rate * 2);
        put16(header, 2);
        put16(header, 16);
        header += "data";
        put32(header, data_size);
        std::string data(samples_.size() * 2, '\0');
        for (std::size_t k = 0; k < samples_.size(); ++k) {
            auto v = static_cast<std::uint16_t>(static_cast<std::int16_t>(std::lround(samples_[k] * 32767)));
            data[2 * k] = static_cast<char>(v & 0xff);
            data[2 * k + 1] = static_cast<char>(v >> 8);
        }
        try {
            write_(header + data);
        } catch (...) {
            // Shutdown path: nowhere left to report a failed write.
        }
    }

    void play(const Tone& tone) override {
        generator_.push(tone);
        auto count = static_cast<std::size_t>(std::llround(tone.seconds() * rate));
        std::size_t start = samples_.size();
        samples_.resize(start + count);
        generator_.render(samples_.data() + start, count, rate);
    }
    void stop() override { generator_.clear(); }
    double pending_seconds() override { return 0; }
    std::size_t pending_notes() override { return 0; }
    bool realtime() const override { return false; }

private:
    static constexpr std::uint32_t rate = 22050;
    std::function<void(std::string_view)> write_;
    ToneGenerator generator_;
    std::vector<float> samples_;
};

}  // namespace

std::unique_ptr<AudioSink> make_silent_sink(bool realtime) { return std::make_unique<SilentSink>(realtime); }

std::unique_ptr<AudioSink> make_wav_sink(std::function<void(std::string_view)> write) {
    return std::make_unique<WavSink>(std::move(write));
}

// ---------------------------------------------------------------- Speaker

void Speaker::wait_until_pending(double seconds) {
    if (!sink_->realtime()) return;
    while (true) {
        double left = sink_->pending_seconds() - seconds;
        if (left <= 0) return;
        sleep_(std::min(left, 0.05));
    }
}

void Speaker::enqueue(const Tone& tone, bool background) {
    if (background && sink_->realtime()) {
        while (sink_->pending_notes() >= background_limit) sleep_(0.01);
    }
    sink_->play(tone);
}

void Speaker::play(std::string_view music) {
    std::vector<Tone> tones;
    parser_.parse(music, tones);
    bool background = parser_.background();
    for (const Tone& t : tones) enqueue(t, background);
    if (!background) wait_until_pending(0);
}

void Speaker::sound(double frequency, double ticks) {
    Tone tone = sound_tone(frequency, ticks);
    if (ticks == 0) {
        sink_->stop();
        return;
    }
    // SOUND waits for the previous sound, then returns while it plays.
    wait_until_pending(0);
    sink_->play(tone);
}

void Speaker::beep() {
    wait_until_pending(0);
    sink_->play(Tone{800, 0.25, 0});
    wait_until_pending(0);
}

std::int64_t Speaker::queued_notes() { return static_cast<std::int64_t>(sink_->pending_notes()); }

}  // namespace pasic::runtime
