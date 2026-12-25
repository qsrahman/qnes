#define MINIAUDIO_IMPLEMENTATION
#define MA_NO_DECODING
#define MA_NO_ENCODING
#define MA_NO_GENERATION
#define MA_NO_RESOURCE_MANAGER
#define MA_NO_ENGINE
#include "audio.h"

#include <miniaudio.h>

#include <cstring>

namespace qnes {

namespace {

constexpr ma_uint32 ring_frames = 8192;   // about 170 ms
constexpr ma_uint32 prime_frames = 1600;  // two frames of the emulation: about 33 ms

}  // namespace

struct AudioOutput::Impl {
    ma_pcm_rb ring{};
    ma_device device{};
    bool ring_ready = false;
    bool device_ready = false;
    bool playing = false;  // touched by the callback only
    std::atomic<unsigned> underruns{0};
    std::atomic<unsigned> dropped{0};

    ~Impl() {
        if (device_ready) {
            ma_device_uninit(&device);  // stops the callback before the ring goes
        }
        if (ring_ready) {
            ma_pcm_rb_uninit(&ring);
        }
    }

    void play(float* out, ma_uint32 frames) {
        ma_uint32 done = 0;

        if (!playing) {
            if (ma_pcm_rb_available_read(&ring) < prime_frames) {
                std::memset(out, 0, frames * sizeof(float));
                return;
            }
            playing = true;
        }
        while (done < frames) {
            ma_uint32 n = frames - done;
            void* source = nullptr;

            if (ma_pcm_rb_acquire_read(&ring, &n, &source) != MA_SUCCESS || n == 0) {
                break;
            }
            std::memcpy(out + done, source, n * sizeof(float));
            ma_pcm_rb_commit_read(&ring, n);
            done += n;
        }
        if (done < frames) {
            std::memset(out + done, 0, (frames - done) * sizeof(float));
            playing = false;
            underruns.fetch_add(1, std::memory_order_relaxed);
        }
    }
};

AudioOutput::AudioOutput() {
    auto impl = std::make_unique<Impl>();

    if (ma_pcm_rb_init(ma_format_f32, 1, ring_frames, nullptr, nullptr, &impl->ring) !=
        MA_SUCCESS) {
        return;
    }
    impl->ring_ready = true;
    ma_device_config config = ma_device_config_init(ma_device_type_playback);

    config.playback.format = ma_format_f32;
    config.playback.channels = 1;
    config.sampleRate = sample_rate;
    config.pUserData = impl.get();
    config.dataCallback = [](ma_device* device, void* out, const void*, ma_uint32 frames) {
        static_cast<Impl*>(device->pUserData)->play(static_cast<float*>(out), frames);
    };
    if (ma_device_init(nullptr, &config, &impl->device) != MA_SUCCESS) {
        return;
    }
    impl->device_ready = true;
    if (ma_device_start(&impl->device) != MA_SUCCESS) {
        return;
    }
    impl_ = std::move(impl);
}

AudioOutput::~AudioOutput() = default;

void AudioOutput::push(const std::vector<float>& samples) {
    if (!impl_) {
        return;
    }
    std::size_t sent = 0;

    while (sent < samples.size()) {
        ma_uint32 n = static_cast<ma_uint32>(samples.size() - sent);
        void* target = nullptr;

        if (ma_pcm_rb_acquire_write(&impl_->ring, &n, &target) != MA_SUCCESS || n == 0) {
            break;
        }
        std::memcpy(target, samples.data() + sent, n * sizeof(float));
        ma_pcm_rb_commit_write(&impl_->ring, n);
        sent += n;
    }
    if (sent < samples.size()) {
        impl_->dropped.fetch_add(static_cast<unsigned>(samples.size() - sent),
                                 std::memory_order_relaxed);
    }
}

unsigned AudioOutput::queued() const {
    return impl_ ? ma_pcm_rb_available_read(&impl_->ring) : 0;
}

unsigned AudioOutput::underruns() const {
    return impl_ ? impl_->underruns.load() : 0;
}

unsigned AudioOutput::dropped_samples() const {
    return impl_ ? impl_->dropped.load() : 0;
}

}  // namespace qnes
