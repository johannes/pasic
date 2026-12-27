#include "runtime/audio_device.hpp"

#include <mutex>

#include "miniaudio.h"

namespace pasic::runtime {

namespace {

class DeviceSink : public AudioSink {
public:
    ~DeviceSink() override {
        if (started_) ma_device_uninit(&device_);
    }

    bool open(std::string& error) {
        ma_device_config config = ma_device_config_init(ma_device_type_playback);
        config.playback.format = ma_format_f32;
        config.playback.channels = 1;
        config.sampleRate = 0;  // the device's native rate
        config.dataCallback = &DeviceSink::callback;
        config.pUserData = this;
        if (ma_result r = ma_device_init(nullptr, &config, &device_); r != MA_SUCCESS) {
            error = ma_result_description(r);
            return false;
        }
        if (ma_result r = ma_device_start(&device_); r != MA_SUCCESS) {
            error = ma_result_description(r);
            ma_device_uninit(&device_);
            return false;
        }
        started_ = true;
        return true;
    }

    void play(const Tone& tone) override {
        std::lock_guard lock(mutex_);
        generator_.push(tone);
    }
    void stop() override {
        std::lock_guard lock(mutex_);
        generator_.clear();
    }
    double pending_seconds() override {
        std::lock_guard lock(mutex_);
        return generator_.pending_seconds();
    }
    std::size_t pending_notes() override {
        std::lock_guard lock(mutex_);
        return generator_.pending_notes();
    }
    bool realtime() const override { return true; }

private:
    // Runs on miniaudio's audio thread.
    static void callback(ma_device* device, void* output, const void*, ma_uint32 frames) {
        auto* self = static_cast<DeviceSink*>(device->pUserData);
        std::lock_guard lock(self->mutex_);
        self->generator_.render(static_cast<float*>(output), frames, device->sampleRate);
    }

    ma_device device_{};
    bool started_ = false;
    std::mutex mutex_;
    ToneGenerator generator_;
};

}  // namespace

std::string audio_library() { return std::string("miniaudio ") + ma_version_string(); }

std::unique_ptr<AudioSink> open_audio_device(std::string& error) {
    auto sink = std::make_unique<DeviceSink>();
    if (!sink->open(error)) return nullptr;
    return sink;
}

}  // namespace pasic::runtime
