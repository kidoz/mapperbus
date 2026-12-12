#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <vector>

#include "core/types.hpp"

namespace mapperbus::core {

class StateWriter;
class StateReader;

/// Famicom Disk System — disk drive + wavetable audio channel.
///
/// Models the RAM-adapter disk-drive register interface ($4020-$4026 write,
/// $4030-$4033 read), the down-counting timer IRQ, and the sequential
/// byte-transfer engine that streams a mounted disk side. Disk images are the
/// common headered/headerless `.fds` layout (65500-byte sides). Note: booting
/// commercial FDS titles additionally requires the FDS BIOS mapped at
/// $E000-$FFFF, which is a separate (non-distributable) asset.
class Fds {
  public:
    static constexpr std::size_t kSideSize = 65500;
    /// Commercial disks are one or two sides. Sixteen is far above that and
    /// still small enough to reject a multi-gigabyte image before allocation.
    static constexpr int kMaxSides = 16;
    static constexpr std::size_t kMaxDiskImageBytes =
        kSideSize * static_cast<std::size_t>(kMaxSides);

    Fds() = default;

    void reset();
    void step(uint32_t cpu_cycles);
    /// CPU bus address for one M2 cycle, including dummy accesses and DMA.
    /// Kept separate from drive/audio stepping and debugger reads.
    void clock_cpu_cycle(Address address);

    Byte read(Address addr);
    void write(Address addr, Byte value);

    void save_state(StateWriter& writer) const;
    // Emulator supplies version gates: v5 drive, v6 audio, v7 watchdog.
    void load_state(StateReader& reader,
                    bool extended = true,
                    bool timed_audio = true,
                    bool watchdog = true,
                    const Fds* mounted = nullptr);

    /// Mounts a `.fds` image (optionally prefixed with the 16-byte "FDS\x1a"
    /// fwNES header). Returns false when the image is empty or larger than
    /// `kMaxDiskImageBytes` (plus the optional header), or has incomplete sides
    /// or malformed file blocks. Side 0 is inserted
    /// on success.
    [[nodiscard]] bool load_disk(std::span<const Byte> image);
    void insert_side(int side);
    void eject();
    [[nodiscard]] MirrorMode mirror_mode() const {
        return horizontal_mirroring_ ? MirrorMode::Horizontal : MirrorMode::Vertical;
    }
    [[nodiscard]] bool write_protected() const {
        return write_protected_;
    }
    [[nodiscard]] bool disk_active() const {
        return transfer_active_;
    }
    [[nodiscard]] bool dirty() const {
        return dirty_;
    }
    void mark_clean() {
        dirty_ = false;
    }
    void synchronize_disk();
    [[nodiscard]] std::span<const Byte> disk_image() const {
        return disk_data_;
    }
    [[nodiscard]] bool apply_disk_changes(std::span<const Byte> image);
    void unload();

    /// Sets the write-protect tab state. Images load write-protected (the
    /// safe default for a mounted disk); clear this to allow write-mode
    /// transfers to modify the disk surface.
    void set_write_protected(bool write_protected) {
        write_protected_ = write_protected;
    }

    [[nodiscard]] bool is_loaded() const {
        return loaded_;
    }
    [[nodiscard]] int side_count() const {
        return num_sides_;
    }
    [[nodiscard]] int current_side() const {
        return current_side_;
    }

    [[nodiscard]] bool irq_pending() const {
        return irq_line_;
    }

    // Audio
    void clock_audio();
    float audio_output() const;

  private:
    void reset_audio();
    void hold_audio_reset();
    void clock_envelopes();
    void update_audio_output();
    void reset_drive();
    [[nodiscard]] Byte read_drive_register(Address reg);
    void write_drive_register(Address reg, Byte value);
    void step_timer(uint32_t cpu_cycles);
    void step_transfer(uint32_t cpu_cycles);
    /// Keeps side and head position inside `disk_data_`. Runs even when the
    /// reader has already failed, so a truncated blob cannot leave an index
    /// that `step_transfer` would apply.
    void sanitize_disk_geometry();
    bool rebuild_disk_stream();
    bool load_disk_image(std::span<const Byte> image);
    void transfer_byte();
    void update_irq();
    static uint16_t update_crc(uint16_t crc, Byte value);

    bool loaded_ = false;
    bool dirty_ = false;
    bool horizontal_mirroring_ = false;
    bool crc_enabled_ = false;
    bool read_gap_ = true;
    uint16_t crc_accumulator_ = 0;
    Byte byte_phase_ = 0;
    int32_t insertion_delay_ = 0;
    std::vector<Byte> disk_stream_;
    static constexpr std::size_t kMaxStreamBytes = 256 * 1024;

    // --- Disk image ---
    std::vector<Byte> disk_data_; // all sides concatenated, kSideSize each
    int num_sides_ = 0;
    int current_side_ = -1; // -1 when no disk is inserted
    bool write_protected_ = true;

    // --- Timer IRQ ($4020/$4021/$4022) ---
    uint16_t irq_reload_ = 0;
    uint16_t irq_timer_ = 0;
    bool irq_timer_enabled_ = false;
    bool irq_timer_repeat_ = false;

    // --- Master I/O enable ($4023) ---
    bool disk_io_enabled_ = false;
    bool sound_io_enabled_ = false;

    // --- Drive control ($4025) ---
    bool motor_on_ = false;
    bool transfer_reset_ = false;
    bool read_mode_ = true;
    bool crc_control_ = false;
    bool irq_on_transfer_ = false;

    // --- Transfer engine ---
    uint32_t disk_position_ = 0; // byte offset in the reconstructed physical track
    int32_t transfer_delay_ = 0; // CPU cycles until the next byte
    Byte read_data_ = 0;         // latched byte presented at $4031
    Byte write_data_ = 0;        // byte staged via $4024
    bool transfer_active_ = false;

    // --- Status flags ($4030) ---
    bool timer_irq_flag_ = false;
    bool byte_transfer_flag_ = false;
    bool crc_error_ = false;
    bool end_of_disk_ = false;
    bool irq_line_ = false; // combined timer + watchdog + transfer IRQ line

    uint16_t watchdog_timer_ = 0x0FFF;
    Byte refresh_row_ = 0;
    bool watchdog_enabled_ = false;
    bool watchdog_irq_flag_ = false;

    // --- Wavetable audio channel ---
    std::array<Byte, 64> wavetable_{}; // 64 x 6-bit samples
    bool wave_write_enabled_ = false;
    uint16_t wave_frequency_ = 0;   // 12-bit frequency
    uint32_t wave_accumulator_ = 0; // Low 18 bits of the 24-bit phase accumulator
    uint8_t wave_position_ = 0;     // Current sample index (0-63)
    uint8_t volume_envelope_ = 0;   // 6-bit volume (0-63)
    bool volume_enabled_ = true;
    uint8_t master_volume_ = 0; // 2-bit (0-3)
    bool sound_enabled_ = false;
    bool envelope_disabled_ = false;

    // Envelopes ($4080/$4084 bit 7 clear = auto ramp toward 0 or 32)
    uint8_t vol_env_speed_ = 0; // 6-bit speed E; period = 8*(E+1)*(master+1)
    bool vol_env_increase_ = false;
    uint32_t vol_env_timer_ = 0;      // CPU-cycle tick counter
    bool env_halt_ = false;           // $4083 bit 6 resets and holds both timers
    uint8_t master_env_speed_ = 0xE8; // $408A, 0xE8 at power-on

    // Modulation unit
    std::array<int8_t, 32> mod_table_{}; // Modulation table
    uint16_t mod_frequency_ = 0;         // 12-bit modulation frequency
    uint32_t mod_accumulator_ = 0;       // Low 12 bits; mod_position_ holds bits 12-17
    uint8_t mod_position_ = 0;
    int8_t mod_counter_ = 0;
    bool mod_enabled_ = false;
    uint8_t mod_depth_ = 0; // 6-bit depth
    bool mod_env_disabled_ = false;
    uint8_t mod_env_speed_ = 0;
    bool mod_env_increase_ = false;
    uint32_t mod_env_timer_ = 0;

    // v6 audio extension: shared 16-cycle unit tick / 32-cycle PWM phase,
    // held DAC sample, wave-zero volume latch, and $4087.D6 test control.
    uint8_t audio_phase_ = 0;
    Byte wave_sample_ = 0;
    uint8_t volume_gain_ = 0;
    bool mod_force_step_ = false;
};

} // namespace mapperbus::core
