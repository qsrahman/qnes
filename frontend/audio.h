#ifndef QNES_FRONTEND_AUDIO_H
#define QNES_FRONTEND_AUDIO_H

#include <atomic>
#include <memory>
#include <vector>

namespace qnes {

/*
 * Plays mono float samples through the default output device with miniaudio. The device's callback
 * only drains a lock-free ring (ma_pcm_rb) and never touches the emulation; the emulation thread
 * fills the ring with `push`. Until the ring holds about two frames of sound the callback plays
 * silence, and after running dry it does so again, so a stall costs a short gap and not a stutter.
 */
class AudioOutput {
public:
    static constexpr unsigned sample_rate = 48000;

    AudioOutput();
    ~AudioOutput();
    AudioOutput(const AudioOutput&) = delete;
    AudioOutput& operator=(const AudioOutput&) = delete;

    /* False if no device could be opened: then `push` does nothing. */
    bool ok() const { return impl_ != nullptr; }

    /* Queues samples at `sample_rate`; the ones that do not fit are dropped and counted. */
    void push(const std::vector<float>& samples);

    /* Samples queued and not yet played: the emulation is paced by keeping this near a target, so
     * the device's clock, not the timer's, sets the speed. */
    unsigned queued() const;

    /* Times the callback ran out of samples after it had started playing, and samples dropped by
     * `push` for want of room, since the start. */
    unsigned underruns() const;
    unsigned dropped_samples() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace qnes

#endif
