#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <functional>
#include <numbers>
#include <span>
#include <vector>

#include "core/apu/audio_settings.hpp"
#include "core/apu/blip_buffer.hpp"
#include "core/types.hpp"

namespace mapperbus::core {

// Length counter lookup table
inline constexpr std::array<uint8_t, 32> kLengthTable = {
    10, 254, 20, 2,  40, 4,  80, 6,  160, 8,  60, 10, 14, 12, 26, 14,
    12, 16,  24, 18, 48, 20, 96, 22, 192, 24, 72, 26, 16, 28, 32, 30,
};

// clang-format off
inline constexpr std::array<uint16_t, 16> kNoisePeriodNtsc = {
    4, 8, 16, 32, 64, 96, 128, 160, 202, 254, 380, 508, 762, 1016, 2034, 4068,
};
inline constexpr std::array<uint16_t, 16> kNoisePeriodPal = {
    4, 8, 14, 30, 60, 88, 118, 148, 188, 236, 354, 472, 708,  944, 1890, 3778,
};
inline constexpr std::array<uint16_t, 16> kDmcRateNtsc = {
    428, 380, 340, 320, 286, 254, 226, 214, 190, 160, 142, 128, 106, 84, 72, 54,
};
inline constexpr std::array<uint16_t, 16> kDmcRatePal = {
    398, 354, 316, 298, 276, 236, 210, 198, 176, 148, 132, 118,  98, 78, 66, 50,
};
// clang-format on

inline constexpr double kCpuClockNtsc = kNtscTiming.cpu_clock_hz();
inline constexpr double kCpuClockPal = kPalTiming.cpu_clock_hz();
inline constexpr double kCpuClockDendy = kDendyTiming.cpu_clock_hz();

struct FrameCounterTiming {
    uint32_t step1;
    uint32_t step2;
    uint32_t step3;
    uint32_t step4;
    uint32_t step5;
};

inline constexpr FrameCounterTiming kFrameCounterNtsc = {7457, 14913, 22371, 29829, 37281};
inline constexpr FrameCounterTiming kFrameCounterPal = {8313, 16627, 24939, 33253, 41565};

inline constexpr std::array<std::array<uint8_t, 8>, 4> kDutyTable = {{
    {0, 1, 0, 0, 0, 0, 0, 0},
    {0, 1, 1, 0, 0, 0, 0, 0},
    {0, 1, 1, 1, 1, 0, 0, 0},
    {1, 0, 0, 1, 1, 1, 1, 1},
}};

inline constexpr std::array<uint8_t, 32> kTriangleTable = {
    15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5,  4,  3,  2,  1,  0,
    0,  1,  2,  3,  4,  5,  6, 7, 8, 9, 10, 11, 12, 13, 14, 15,
};

struct Envelope {
    bool start = false;
    bool loop = false;
    bool constant_volume = false;
    uint8_t period = 0;
    uint8_t divider = 0;
    uint8_t decay_level = 0;

    void clock();
    uint8_t volume() const;
};

struct Sweep {
    bool enabled = false;
    bool negate = false;
    bool reload = false;
    uint8_t period = 0;
    uint8_t shift = 0;
    uint8_t divider = 0;
    bool is_pulse1 = false;

    void clock(uint16_t& timer_period);
    int32_t target_period(uint16_t current) const;
    bool muting(uint16_t timer_period) const;
};

struct PulseChannel {
    uint8_t duty = 0;
    uint8_t sequence_pos = 0;
    uint16_t timer_period = 0;
    uint16_t timer = 0;
    uint8_t length_counter = 0;
    bool enabled = false;
    bool halt_length = false;
    Envelope envelope;
    Sweep sweep;

    void clock_timer();
    uint8_t output() const;
};

struct TriangleChannel {
    uint16_t timer_period = 0;
    uint16_t timer = 0;
    // Start at the zero-output step (kTriangleTable[15] == 0): the DAC holds
    // the current sequence value even while the channel is gated, so a fresh
    // APU must begin on a silent step to avoid a power-on DC offset.
    uint8_t sequence_pos = 15;
    uint8_t length_counter = 0;
    uint8_t linear_counter = 0;
    uint8_t linear_counter_reload = 0;
    bool linear_counter_reload_flag = false;
    bool control_flag = false;
    bool enabled = false;

    void clock_timer();
    void clock_linear_counter();
    uint8_t output() const;
};

struct NoiseChannel {
    uint16_t timer_period = 0;
    uint16_t timer = 0;
    uint16_t shift_register = 1;
    bool mode = false;
    uint8_t length_counter = 0;
    bool enabled = false;
    bool halt_length = false;
    Envelope envelope;

    void clock_timer();
    uint8_t output() const;
};

struct DmcChannel {
    bool enabled = false;
    bool irq_enabled = false;
    bool loop_flag = false;
    bool irq_pending = false;

    uint16_t timer = 0;
    uint16_t timer_period = 428;
    uint8_t output_level = 0;

    Address sample_address = 0xC000;
    uint16_t sample_length = 1;
    Address current_address = 0xC000;
    uint16_t bytes_remaining = 0;

    Byte sample_buffer = 0;
    bool sample_buffer_empty = true;
    Byte shift_register = 0;
    uint8_t bits_remaining = 8;

    void clock_timer(bool& silence);
    uint8_t output() const {
        return output_level;
    }
};

// First-order IIR filter (high-pass or low-pass)
struct AudioFilter {
    float prev_input = 0.0f;
    float prev_output = 0.0f;
    float alpha = 0.0f;
    bool is_highpass = true;

    float apply(float input);
    void reset() {
        prev_input = 0.0f;
        prev_output = 0.0f;
    }

    static float hp_alpha(float cutoff_hz, float sample_rate) {
        float rc = 1.0f / (2.0f * std::numbers::pi_v<float> * cutoff_hz);
        float dt = 1.0f / sample_rate;
        return rc / (rc + dt);
    }

    static float lp_alpha(float cutoff_hz, float sample_rate) {
        float rc = 1.0f / (2.0f * std::numbers::pi_v<float> * cutoff_hz);
        float dt = 1.0f / sample_rate;
        return dt / (rc + dt);
    }
};

// Second-order IIR filter (biquad, Direct Form II Transposed)
struct BiquadFilter {
    float b0 = 0.0f, b1 = 0.0f, b2 = 0.0f;
    float a1 = 0.0f, a2 = 0.0f;
    float z1 = 0.0f, z2 = 0.0f;

    float apply(float input);
    void reset() {
        z1 = 0.0f;
        z2 = 0.0f;
    }

    static BiquadFilter butterworth_lowpass(float cutoff_hz, float sample_rate);
    static BiquadFilter butterworth_highpass(float cutoff_hz, float sample_rate);
};

// One complete output filter chain. Each output stream (mono/left, right)
// needs its own instance: IIR state shared across interleaved streams
// corrupts both (wrong effective cutoffs, cross-channel bleed).
struct FilterChain {
    // First-order chain (HardwareAccurate mode): LP -> HP1 -> HP2
    AudioFilter lp;
    AudioFilter hp1;
    AudioFilter hp2;

    // Second-order Butterworth chain (Enhanced mode)
    BiquadFilter biquad_lp;
    BiquadFilter biquad_hp1;
    BiquadFilter biquad_hp2;

    void reset() {
        lp.reset();
        hp1.reset();
        hp2.reset();
        biquad_lp.reset();
        biquad_hp1.reset();
        biquad_hp2.reset();
    }
};

// Pre-computed mixer lookup tables (NESdev wiki formulas)
struct MixerTables {
    std::array<float, 31> pulse{}; // pulse1 + pulse2 (0-30)
    std::array<float, 203> tnd{};  // 3*tri + 2*noise + dmc (0-202)

    void compute();
};

// Per-channel stereo panning weights
struct ChannelPan {
    float left;
    float right;
};

inline constexpr ChannelPan kPanPulse1 = {0.75f, 0.25f};
inline constexpr ChannelPan kPanPulse2 = {0.25f, 0.75f};
inline constexpr ChannelPan kPanTriangle = {0.5f, 0.5f};
inline constexpr ChannelPan kPanNoise = {0.6f, 0.4f};
inline constexpr ChannelPan kPanDmc = {0.5f, 0.5f};
inline constexpr ChannelPan kPanExpansion = {0.5f, 0.5f};

struct StereoSample {
    float left;
    float right;
};

// SPSC lock-free ring buffer for audio output
template <typename T> class RingBuffer {
  public:
    explicit RingBuffer(size_t capacity) {
        // Round up to next power of 2
        size_t n = 1;
        while (n < capacity)
            n <<= 1;
        buffer_.resize(n);
        mask_ = n - 1;
    }

    bool try_push(T value) {
        size_t w = write_pos_.load(std::memory_order_relaxed);
        const size_t capacity = buffer_.size();
        if (w - producer_read_cache_ >= capacity) {
            producer_read_cache_ = read_pos_.load(std::memory_order_acquire);
        }
        if (w - producer_read_cache_ >= capacity)
            return false;
        buffer_[w & mask_] = value;
        write_pos_.store(w + 1, std::memory_order_release);
        return true;
    }

    /// Push up to values.size() items; `granularity` rounds a partial
    /// accept down to whole frames so an overflow can never split an
    /// interleaved stereo pair (which would permanently swap L/R).
    size_t try_push(std::span<const T> values, size_t granularity = 1) {
        if (values.empty())
            return 0;

        const size_t w = write_pos_.load(std::memory_order_relaxed);
        const size_t capacity = buffer_.size();
        size_t used = w - producer_read_cache_;
        if (used >= capacity || values.size() > capacity - used) {
            producer_read_cache_ = read_pos_.load(std::memory_order_acquire);
            used = w - producer_read_cache_;
        }

        if (used >= capacity)
            return 0;

        size_t count = std::min(values.size(), capacity - used);
        if (granularity > 1)
            count -= count % granularity;
        for (size_t i = 0; i < count; ++i) {
            buffer_[(w + i) & mask_] = values[i];
        }
        write_pos_.store(w + count, std::memory_order_release);
        return count;
    }

    size_t read(T* dest, size_t max_count) {
        size_t r = read_pos_.load(std::memory_order_relaxed);
        size_t w = write_pos_.load(std::memory_order_acquire);
        size_t avail = w - r;
        size_t count = std::min(avail, max_count);
        for (size_t i = 0; i < count; ++i) {
            dest[i] = buffer_[(r + i) & mask_];
        }
        read_pos_.store(r + count, std::memory_order_release);
        return count;
    }

    size_t available() const {
        size_t w = write_pos_.load(std::memory_order_acquire);
        size_t r = read_pos_.load(std::memory_order_acquire);
        return w - r;
    }

    /// The producer and consumer must both be stopped before resetting.
    void reset() {
        producer_read_cache_ = 0;
        write_pos_.store(0, std::memory_order_relaxed);
        read_pos_.store(0, std::memory_order_relaxed);
    }

  private:
    std::vector<T> buffer_;
    size_t mask_ = 0;
    size_t producer_read_cache_ = 0;
    alignas(64) std::atomic<size_t> write_pos_{0};
    alignas(64) std::atomic<size_t> read_pos_{0};
};

using MemoryReader = std::function<Byte(Address)>;
using ExpansionAudioSource = std::function<float()>;

class StateWriter;
class StateReader;

class Apu {
  public:
    Apu();
    explicit Apu(const AudioSettings& settings);

    void reset();
    void step(uint32_t cpu_cycles);

    /// Serializes channel + frame-counter + DMC state. The audio output
    /// pipeline (filters, resampler, ring buffer) is intentionally not
    /// serialized; it re-primes within a frame after a load.
    void save_state(StateWriter& writer) const;
    void load_state(StateReader& reader,
                    bool has_dma_state = true,
                    uint64_t legacy_cycles = 0,
                    bool has_frame_state = true,
                    bool has_stop_state = true);

    // Machine imports defer dropping queued output until the entire state commits.
    void load_channels(StateReader& reader,
                       bool has_dma_state,
                       uint64_t legacy_cycles,
                       bool has_frame_state,
                       bool has_stop_state);
    void reset_output();

    Byte read_register(Address addr);
    void write_register(Address addr, Byte value);

    /// Read available samples from the ring buffer into dest.
    /// Returns number of samples read.
    size_t drain_samples(float* dest, size_t max_count);

    void set_region(Region region);
    void set_sample_rate(int sample_rate);
    void apply_settings(const AudioSettings& settings);
    /// Standalone audio synthesis only; the emulator services requests on the bus.
    void set_memory_reader(MemoryReader reader);
    void set_expansion_audio(ExpansionAudioSource source);

    const AudioSettings& settings() const {
        return settings_;
    }

    bool irq_pending() const {
        return frame_irq_pending_ || dmc_.irq_pending;
    }

    [[nodiscard]] uint64_t cpu_cycles() const {
        return cpu_cycles_;
    }
    /// Fixed deterministic power-on alignment: odd cycles are DMA gets.
    [[nodiscard]] bool dma_get_cycle() const {
        return (cpu_cycles_ & 1U) != 0;
    }
    [[nodiscard]] bool dmc_dma_ready() const {
        return dmc_dma_pending_ && dmc_dma_delay_ == 0;
    }
    [[nodiscard]] Address dmc_dma_address() const {
        return dmc_dma_active_ ? dmc_dma_active_address_
                               : (dmc_dma_pending_ ? dmc_dma_address_ : dmc_.current_address);
    }
    /// Accept a request at the first eligible read. True means a one-cycle abort.
    bool start_dmc_dma();
    void complete_dmc_dma(Byte value);

    /// Call from frontend with current audio buffer fill ratio (0.0-1.0)
    /// to enable dynamic rate control for audio-video sync.
    void update_rate_control(float buffer_fill_ratio);

    /// Flush BlipBuffer at end of frame (call after step_frame loop).
    void end_audio_frame();

  private:
    void init_filters();
    uint32_t frame_period() const {
        return (frame_counter_mode_ ? frame_timing_->step5 : frame_timing_->step4) + 1U;
    }
    void clock_frame_counter();
    void clock_quarter_frame();
    void clock_half_frame();
    void clock_dmc();
    float mix() const;
    StereoSample mix_stereo() const;
    float filter(float sample, size_t chain);
    void emit_sample();
    float tpdf_dither();
    /// Push a frame's worth of samples into the output ring. If the ring is
    /// near-full, drop the oldest unread samples (a small time skip) so the
    /// newest frame stays complete — truncating mid-frame would click.
    void push_output_dropping_oldest(std::span<const float> samples, size_t granularity = 1);
    /// Per-sample drop-oldest push for the cubic-Hermite path (emit_sample).
    /// Mirrors push_output_dropping_oldest: on a full ring, discards the oldest
    /// unread sample(s) and retries, so the newest sample is never dropped (a
    /// dropped newest sample is a vertical step = an audible click).
    void push_sample_dropping_oldest(float sample);
    void push_sample_dropping_oldest(float left, float right);

    AudioSettings settings_;

    PulseChannel pulse1_;
    PulseChannel pulse2_;
    TriangleChannel triangle_;
    NoiseChannel noise_;
    DmcChannel dmc_;

    const std::array<uint16_t, 16>* noise_period_table_ = &kNoisePeriodNtsc;
    const std::array<uint16_t, 16>* dmc_rate_table_ = &kDmcRateNtsc;
    const FrameCounterTiming* frame_timing_ = &kFrameCounterNtsc;
    double cpu_clock_ = kCpuClockNtsc;

    uint32_t frame_counter_cycles_ = 0;
    bool frame_counter_mode_ = false;
    Byte frame_reset_delay_ = 0;
    bool frame_irq_inhibit_ = false;
    bool frame_irq_pending_ = false;

    // Output filter chains: [0] = mono/left, [1] = right.
    std::array<FilterChain, 2> filters_;

    // Mixer lookup tables
    MixerTables mixer_;

    // Cubic Hermite interpolation state
    double cycle_accumulator_ = 0.0;
    double cycles_per_sample_ = kCpuClockNtsc / 48000.0;
    double base_cycles_per_sample_ = kCpuClockNtsc / 48000.0;
    int sample_rate_ = 48000;
    std::array<float, 4> sample_history_{};
    float current_mix_ = 0.0f;
    // Dirty flag: set when any channel output may have changed (timer edge,
    // frame-counter clock, register write, DMC level change). Most cycles
    // leave it clear, letting the per-cycle loop skip a full mix() recompute.
    bool mix_dirty_ = true;

    // BlipBuffer resampling state. PseudoStereo runs a second buffer fed
    // with per-cycle right-channel deltas; the mono buffer carries left.
    BlipBuffer blip_buffer_;
    BlipBuffer blip_buffer_r_;
    float prev_blip_mix_ = 0.0f;
    float prev_blip_mix_r_ = 0.0f;
    uint32_t blip_cycle_offset_ = 0;

    // Output ring buffer
    RingBuffer<float> output_ring_{16384};
    std::vector<float> blip_read_buffer_;
    std::vector<float> blip_read_buffer_r_;
    std::vector<float> frame_output_buffer_;
    std::vector<float> discard_buffer_;

    uint64_t cpu_cycles_ = 0;
    Byte dmc_dma_delay_ = 0;
    bool dmc_dma_pending_ = false;
    bool dmc_silence_ = true;
    // The reader's stop latch changes at the next get, after the byte clock.
    bool dmc_reader_active_ = false;
    Byte dmc_disable_delay_ = 0;
    bool dmc_dma_reload_ = false;
    Address dmc_dma_address_ = 0xC000;
    bool dmc_buffer_clock_ = false; // this cycle clocked an empty output-byte buffer
    // Active transfers finish before the instruction/snapshot boundary.
    bool dmc_dma_active_ = false;
    Address dmc_dma_active_address_ = 0xC000;
    bool dmc_stop_bugs_ = true;

    // Dynamic rate control
    double drc_rate_ = 1.0;

    // TPDF dithering PRNG state
    uint32_t dither_state_ = 1;
    float prev_dither_random_ = 0.0f;

    MemoryReader memory_reader_;
    ExpansionAudioSource expansion_audio_;
};

} // namespace mapperbus::core
