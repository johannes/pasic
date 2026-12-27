// PLAY macro language, SOUND, and the WAV sink (runtime/sound.hpp).

#include <cmath>
#include <cstdio>
#include <ctime>
#include <string>
#include <string_view>
#include <vector>

#include "runtime/runtime.hpp"
#include "runtime/sound.hpp"

namespace {

using namespace pasic::runtime;

int failures = 0;

void expect(bool ok, std::string_view what) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %.*s\n", static_cast<int>(what.size()), what.data());
        ++failures;
    }
}

bool near(double a, double b) { return std::fabs(a - b) < 1e-6; }

std::vector<Tone> play(MusicParser& p, std::string_view music) {
    std::vector<Tone> out;
    p.parse(music, out);
    return out;
}

int error_of(std::string_view music) {
    MusicParser p;
    try {
        play(p, music);
    } catch (const BasicError& e) {
        return e.code;
    }
    return 0;
}

}  // namespace

int main() {
    // Defaults: T120, L4, O4, MN (7/8 sound). A quarter note is 0.5 s.
    {
        MusicParser p;
        auto t = play(p, "C");
        expect(t.size() == 1 && near(t[0].frequency, 523.2511306011972), "O4 C is the C above middle C");
        expect(near(t[0].sound, 0.4375) && near(t[0].silence, 0.0625), "MN articulation");
    }
    {
        MusicParser p;
        auto t = play(p, "O3 L8 A ML B- MS C#2. P4 N0 N37");
        expect(t.size() == 6, "six notes");
        expect(near(t[0].frequency, 440.0), "O3 A is 440 Hz");
        expect(near(t[0].seconds(), 0.25), "L8 at T120");
        expect(near(t[1].frequency, 440.0 * std::pow(2.0, 1.0 / 12)) && near(t[1].silence, 0), "B- with ML");
        expect(near(t[2].seconds(), 1.5) && near(t[2].sound, 1.125), "half note, dotted, MS");
        expect(t[3].frequency == 0 && near(t[3].seconds(), 0.5), "P4 rest");
        expect(t[4].frequency == 0 && near(t[4].seconds(), 0.25), "N0 rest at L8");
        expect(near(t[5].frequency, 261.6255653005986), "N37 is middle C");
    }
    {
        MusicParser p;
        play(p, "T240 O6 > > MB");
        auto t = play(p, "C");
        expect(near(t[0].seconds(), 0.25), "tempo persists between PLAY strings");
        expect(near(t[0].frequency, MusicParser::note_frequency(73)), "> stops at octave 6");
        expect(p.background(), "MB persists");
        play(p, "mf");
        expect(!p.background(), "MF, lower case");
    }
    expect(error_of("H") == 5, "unknown command");
    expect(error_of("O7") == 5, "octave out of range");
    expect(error_of("T31") == 5, "tempo out of range");
    expect(error_of("L65") == 5, "length out of range");
    expect(error_of("X" ) == 5, "X substring not supported");
    expect(error_of("O0 C-") == 5, "below note 1");
    expect(error_of("C D E F G A B") == 0, "plain notes");

    // SOUND: 18.2 ticks per second; 32767 Hz is a silent pause.
    expect(near(sound_tone(440, 18.2065).sound, 1.0), "SOUND duration in ticks");
    expect(sound_tone(32767, 9.10325).frequency == 0, "SOUND 32767 is silent");
    try {
        sound_tone(10, 1);
        expect(false, "SOUND below 37 Hz");
    } catch (const BasicError& e) {
        expect(e.code == 5, "SOUND below 37 Hz raises 5");
    }

    // WAV sink: 16-bit mono 22050 Hz; one second of 441 Hz square wave.
    {
        std::string wav;
        {
            auto sink = make_wav_sink([&](std::string_view b) { wav = b; });
            Speaker speaker(std::move(sink), [](double) {});
            speaker.sound(441, 18.2065);
            speaker.play("MB T120 L4 P4");
            expect(speaker.queued_notes() == 0, "WAV sink is not realtime");
        }
        expect(wav.size() == 44 + 2 * (22050 + 11025), "WAV size: 1.5 s");
        expect(wav.substr(0, 4) == "RIFF" && wav.substr(8, 8) == "WAVEfmt ", "WAV header");
        int crossings = 0;
        auto sample = [&](std::size_t k) {
            auto lo = static_cast<unsigned char>(wav[44 + 2 * k]);
            auto hi = static_cast<unsigned char>(wav[45 + 2 * k]);
            return static_cast<short>(lo | (hi << 8));
        };
        for (std::size_t k = 1; k < 22050; ++k) crossings += (sample(k - 1) < 0) != (sample(k) < 0);
        expect(crossings >= 880 && crossings <= 884, "441 Hz square wave");
        bool silent = true;
        for (std::size_t k = 22050 + 100; k < 22050 + 11025; ++k) silent = silent && sample(k) == 0;
        expect(silent, "P4 is silence");
    }

    // A realtime sink makes foreground music wait for the notes to finish.
    {
        double slept = 0;
        Speaker speaker(make_silent_sink(true), [&](double s) {
            slept += s;
            struct timespec ts{0, static_cast<long>(s * 1e9)};
            nanosleep(&ts, nullptr);
        });
        speaker.play("T255 L64 CDEF");  // 4 x 0.0147 s
        expect(slept > 0.04 && slept < 0.2, "foreground PLAY waits");
        slept = 0;
        speaker.play("MB CDEF");
        expect(slept == 0, "MB returns immediately");
        expect(speaker.queued_notes() == 4, "PLAY(n) counts background notes");
    }

    if (failures == 0) std::puts("sound: all tests passed");
    return failures == 0 ? 0 : 1;
}
