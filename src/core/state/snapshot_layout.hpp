#pragma once

#include <cstdint>

namespace mapperbus::core {
// v23 adds the MMC5 background CHR register set, $5105 quadrant selects and
// the PPUDATA set selection.
// v22 adds the MMC5 multiplier operands.
// v21 stores the CPU JAM latch in the high bit of the interrupt byte.
// v20 adds the DCS licensing counter; v19 added Hori mode and two host pad states.
// v18 added Four Score mode and two 24-bit serial reports.
// v17 added external controller attachments and serial reports.
// v16 added digital microphone activity/phase. v15 added controller-port wiring.
// v14 added the selected controller timing.
// v13 added controller line/strobe
// state and the PPU I/O latch.
// v12 added DMC stop latches and queued reload state. v11 added the CPU/PPU
// clock remainder. v10 added PPU frame parity and the retained dot-skip decision.
// v9 added interrupt decisions/detectors and PPU/APU race state. v8 added DMC
// requests/cadence; v7 the FDS watchdog; v6 audio latches; v5 drive state; v4 SHA-256.
constexpr std::uint32_t kStateVersion = 23;

/// One validated header selects the layout of every machine component.
struct SnapshotLayout {
    std::uint32_t version = kStateVersion;

    [[nodiscard]] constexpr bool has_identity() const {
        return version >= 4;
    }
    [[nodiscard]] constexpr bool has_drive() const {
        return version >= 5;
    }
    [[nodiscard]] constexpr bool has_audio_latches() const {
        return version >= 6;
    }
    [[nodiscard]] constexpr bool has_watchdog() const {
        return version >= 7;
    }
    [[nodiscard]] constexpr bool has_dma() const {
        return version >= 8;
    }
    [[nodiscard]] constexpr bool has_interrupt_state() const {
        return version >= 9;
    }
    [[nodiscard]] constexpr bool has_frame_parity() const {
        return version >= 10;
    }
    [[nodiscard]] constexpr bool has_clock_phase() const {
        return version >= 11;
    }
    [[nodiscard]] constexpr bool has_dmc_latches() const {
        return version >= 12;
    }
    [[nodiscard]] constexpr bool has_io_state() const {
        return version >= 13;
    }
    [[nodiscard]] constexpr bool has_controller_timing() const {
        return version >= 14;
    }
    [[nodiscard]] constexpr bool has_controller_wiring() const {
        return version >= 15;
    }
    [[nodiscard]] constexpr bool has_microphone() const {
        return version >= 16;
    }
    [[nodiscard]] constexpr bool has_expansion_controllers() const {
        return version >= 17;
    }
    [[nodiscard]] constexpr bool has_four_score() const {
        return version >= 18;
    }
    [[nodiscard]] constexpr bool has_hori() const {
        return version >= 19;
    }
    [[nodiscard]] constexpr bool has_jam() const {
        return version >= 21;
    }
};
} // namespace mapperbus::core
