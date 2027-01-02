# Changelog

All notable changes to MapperBus are documented in this file.

The format is based on Keep a Changelog, and this project adheres to Semantic
Versioning.

## [Unreleased]

### Changed

- Require NodalKit 0.11.0 or later for the GUI and update the bundled and
  Arch Linux builds to 0.11.0.

## [0.7.5] - 2027-01-01

### Changed

- Require NodalKit 0.10.0 or later for the GUI and update the bundled and
  Arch Linux builds to 0.10.0.
- Keep the game paused while Close or Quit finishes saving progress and
  settings. A failed save keeps the game available for retry.
- Preserve the version 23 snapshot layout and write deterministic values
  for unused audio channel bytes.

### Fixed

- Make snapshots immediately reloadable after switching between NTSC, PAL
  and Hybrid timing. A paused restore clears the previous picture until a
  frame is rendered.
- Match the SDL playback stream to the negotiated sample rate. Frame steps
  discard audio while paused, and changing audio settings preserves pause.
- Retire incompatible rewind history when a controller change commits.
  Failed and unchanged preferences keep the existing history.

## [0.7.4] - 2026-12-28

### Added

- Detect controllers connected while playing in SDL3 and NodalKit without
  restarting the game. The GUI shows a notification and lists connected
  players under **Settings → Input**; the SDL3 frontend briefly shows the
  assignment in the window title and logs the change.

- Keep a saved controller in its player slot while disconnected. A different
  pad can use a free enabled slot with a default device choice, while explicit
  device indices take priority. If identical controllers cannot be
  distinguished after reconnecting, use **Settings → Input → Assign by
  Button…** to restore player order. Unassigned devices are listed under
  **Settings → Input**.

### Fixed

- Pump SDL events on the main thread during NodalKit gameplay and controller
  assignment, so Linux udev discovers receivers that change USB identity when
  a controller wakes up.

## [0.7.3] - 2026-12-27

### Added

- Add optional one-frame run-ahead for supported cartridges in SDL3 and
  NodalKit. It defaults to off. Set `run_ahead=true` under `[frontend]` in
  `mapperbus.conf` or use `--run-ahead` or `--no-run-ahead` for one SDL3 session.

- Add a headless `probe-input-lag` tool and document how to
  [measure input lag](docs/explanation/input-lag.md) with and without run-ahead.

### Changed

- Lighten the “Open ROM…” button background on the NodalKit welcome screen
  in light mode. Dark and high-contrast themes keep their existing colors.

- Pace SDL3 frames to the emulated region’s clock to reduce input delays
  when the audio device requests large buffers.

## [0.7.2] - 2026-12-27

### Changed

- Require NodalKit 0.9.0 or later for the GUI and update the bundled and
  Arch Linux builds to 0.9.0.

- Update the bundled dependency fallbacks to SDL3 3.4.22, libarchive 3.8.12,
  zlib 1.4, and liblzma 5.8.5. liblzma 5.8.5 includes security fixes and uses
  a project-maintained Meson port because WrapDB still ships 5.2.12.

### Fixed

- Fix colored stripes behind the status bar in Cliffhanger and other
  sprite-only areas. Apply uniform dimming once when all three NES color
  emphasis bits are set.

## [0.7.1] - 2026-12-13

### Changed

- Require NodalKit 0.7.3 or later for the GUI and update the bundled and
  Arch Linux builds to 0.7.3. NodalKit 0.7.2 hardens focus and pointer input
  ownership and callback lifetimes, and 0.7.3 fixes macOS event-loop wake
  handling that could delay input while the GUI redraws continuously.

- Save-state storage, settings, and shared device saves now reject symbolic
  links at the state root, game folder, slot files (including legacy states),
  the settings file, and Datach and FDS save paths. Use real directories for
  the state root and game folder; a linked slot also blocks legacy fallback.

- Background state saves, media replacement, close, and disk export now hand
  the paused machine to one exclusive writer through the session. Frame
  stepping, reset, disk changes, audio setting changes, and new saves are
  blocked until the write completes.

### Fixed

- Audio preroll in the NodalKit GUI no longer carries negative frame debt into
  wall-clock pacing, so playback is not stalled until the queue drains after
  preroll advances frames ahead of the clock.

- Exporting an FDS disk now refuses a destination that resolves to the loaded
  ROM or containing archive, preserving the original media.

- Failed save-state loads no longer mutate the machine. Mapper records,
  versioned controller suffixes, FDS geometry, and restored disk contents are
  validated before commit, so invalid, truncated, or trailing data leaves
  queued audio and pending disk writes untouched.

- Changing the emulated region keeps the APU frame sequencer within the new
  period, so a late PAL phase no longer skips the next NTSC or Dendy frame
  interrupt.

- Cold power now clears internal CPU RAM and bus latches, while a soft reset
  still preserves RAM.

## [0.7.0] - 2026-11-24

### Added

- Hold Backspace or both stick clicks on Player 1’s gamepad to rewind up to
  ten seconds in SDL3 and NodalKit. Release to continue from the displayed
  frame. Both controls can be remapped or cleared in Settings → Input →
  Bindings.

- While rewinding, the NodalKit status bar and the SDL3 window title show
  "Rewinding"; at the earliest available frame they show "Oldest frame ·
  Release to play" until the control is released.

### Fixed

- The GUI keeps at least one complete device audio read queued, or 25 ms of
  audio if that is larger, and applies backpressure above twice that reserve;
  large device reads no longer starve playback at lower sample rates.

## [0.6.1] - 2026-11-22

### Added

- GUI "Picture fit" display setting in Settings → Video: 4:3 letterbox (default),
  fill with a center crop, or stretch to the window; persisted as
  `frontend.picture_fit`.

- Loading a ROM in the GUI resizes the window to hug the picture (a whole
  multiple of it with the Pixel Perfect scale), leaving only the toolbar and
  status strips; "Fit Window to Game" re-applies the sizing on demand.
  Fullscreen always presents at the 4:3 aspect with pillarbox bars, never
  stretched.

### Changed

- Require NodalKit 0.7.1 for the GUI and pin the bundled wrap fallback to the
  v0.7.1 revision, fixing overlay hit testing so a combo box dropdown opened
  inside a dialog selects the clicked item instead of activating the control
  painted beneath the popup row.

- The NodalKit GUI links as a Windows GUI application, so Explorer launches
  show only the emulator window instead of a console with the log stream;
  terminal launches still inherit the terminal's console.

### Fixed

- iNES headers signed with the old "DiskDude!" dumper tag are repaired during
  parsing: the tag's text no longer masquerades as the extended mapper nibble
  (Jackal (U) now loads as its true UNROM board instead of GNROM), and the
  byte-7 tag variant drops its clobbered PRG-RAM and PAL fields; region falls
  back to the content database or the ROM filename.

## [0.6.0] - 2026-11-22

### Changed

- ROM archive loading uses a project-maintained libarchive 3.8.11 Meson port
  with pinned zlib 1.3.2 and liblzma 5.2.12 wraps, so the bundled fallback
  needs only a C compiler and still prefers installed codec libraries.

### Fixed

- MMC5 `$5105` decodes both CIRAM page bits per nametable quadrant instead of
  only the low bits, restoring correct mirroring in Castlevania III.

- MMC5 background CHR fetches use the `$5128`-`$512B` register set and sprite
  fetches the `$5120`-`$5127` set, fixing garbled status bars and wrong tiles
  in Castlevania III; PPUDATA reads use whichever set was written last.
  Snapshots gain state version 23 with an older-version reconstruction path.

- The NodalKit GUI builds on Windows, using `localtime_s` instead of
  `localtime_r`, avoiding the Windows `small` macro, and defining `NOMINMAX`
  so `std::min`/`std::max` survive dependency headers.

## [0.5.2] - 2026-11-21

### Changed

- Require NodalKit 0.6.0 for the GUI and pin the bundled wrap fallback to the
  v0.6.0 revision, bringing compositor-paced Wayland repaints, atomic toolkit
  settings writes, and widget ownership safeguards.

## [0.5.1] - 2026-11-20

### Changed

- PPU pin observation is cached for mappers with fixed wiring, avoiding
  per-dot virtual dispatch while retaining live observation for
  register-switchable boards.

- CPU reads skip open-bus mask queries when the mapper drives all data bits.

### Fixed

- GUI state confirmations report the displayed slot number instead of the
  internal zero-based slot index.

## [0.5.0] - 2026-11-20

### Added

- MMC5 multiplier registers at `$5205`/`$5206`, with power-on clearing,
  soft-reset retention and snapshot persistence at machine state version 22.

- CPU JAM state in machine snapshots at version 21; older snapshots restore
  with the latch clear.

- Checked GUI close handling that reports persistence failures and keeps the
  ROM open, using a noncancellable file-operation sheet.

- Exception guards at the SDL3 and headless CLI entry points.

- A project-maintained SDL3 3.4.20 Meson port for the wrap fallback, including
  the dummy audio driver for headless tests.

- Windows MinGW smoke tests, macOS app-bundle verification and expanded GUI,
  sanitizer and lint coverage in CI.

### Changed

- SDL3 playback, microphone, gamepad-selection and native-permission adapters
  moved into the platform layer and shared by the SDL3 and NodalKit frontends.
  The SDL3 composition root moved to `src/frontends/sdl3/main.cpp`.

- GUI session-close orchestration moved from the controller into
  `gui_session_close.cpp`.

- Warnings-as-errors is now a CI gate configured with `-Dwerror=true` instead
  of a default build option.

- Persistent writes sync their data and use owner-only permissions. Save-state
  storage rejects symlinked directories and invalid game identities, and state
  loads enforce the cartridge's size limit.

- Mapper tests 403, 405, 407 and 497 receive longer timeouts.

### Fixed

- High-rate audio output drains complete frames up to 192 kHz, including PAL.

- GPU xBRZ and FSR1 upscalers release a borrowed device, fall back to CPU
  readback after detach, and report streaming upload failures instead of
  presenting a stale frame.

- PPU background tile caching is invalidated by CHR writes.

- CPU interrupt sampling fails explicitly when its sample capacity is
  exhausted instead of silently overrunning release builds.

- Cartridge unload failures are returned and checked by frontends and tests.

- Native save-state records reject invalid boolean fields before restoring,
  and serial EEPROM word-address staging is named consistently.

## [0.4.0] - 2026-11-19

### Added

- Cartridge coverage for 508 registered IDs, up from 140, spanning Nintendo,
  Konami VRC, Irem, Taito, Jaleco, Sunsoft, Namco, Bandai, Tengen, Sachen/TXC,
  Waixing, Kasheng, Nitra, Rex Soft, J.Y. Company, Subor, and multicart and
  flash boards, with per-board ledger entries and synthetic tests.

- Vs. Unisystem cabinet support for mappers 75, 99 and 151, including coin,
  service and DIP inputs, shared RAM, VRC1 four-screen mirroring, and RGB PPU
  palettes for the 2C03, 2C04 and 2C05 revisions.

- Educational keyboard cartridges 329, 365, 371, 440, 442 and 531, with
  desktop keyboard typing, PEC and Subor matrix scanners, and Transformer
  PC/AT set-1 scancode delivery.

- Live microphone capture feeds the cartridge ADC models on mappers 515 and
  517 with a six-bit level derived from each capture packet.

- NES 2.0 miscellaneous ROM media support for the Supervision menu, mapper 355
  PIC firmware, mapper 413 serial samples and the mapper 532 font ROM.

- Cartridge identity matching for conflicting historical assignments, including
  39, 54, 179, 181, 220, 223, 248 and 251, plus historical aliases 102, 109,
  110, 129, 130, 131 and 161.

- iNES trainer RAM seeding and execution, including the NESticle trainer entry.

- OneBus VT02 profiles for mappers 256, 270 and 436, with native CPU and PPU
  register transactions, CIRAM and IRQs.

- Game Doctor 561 and 562 with RAM-loaded cartridge images, per-model bank
  switching and an optional 8 KiB Turbo Game Doctor BIOS.

- Rainbow 682 offline FPGA support with persistent flash, extended tiles and
  sprites, independent IRQs and expansion audio.

- Render-context hooks for cartridge-selected background planes, sprites,
  per-tile palettes and redirected vectors, used by SAN2, Rainbow, QTa and
  related boards.

- Vs. cabinet service on F10 and a `--vs-dips` launch mask for SDL3, NodalKit
  and the headless CLI.

- Game Doctor BIOS startup option in SDL3 and NodalKit.

- 128 MiB cartridge and archive payload limit, including libarchive member and
  decompression checks.

- New mapper families including Subor karaoke and microphone boards, FDS
  conversions, 51/53 and other multicarts, Sachen/TXC/J.Y./Waixing variants,
  Ka Sheng and Kaiser boards, COOLGIRL, BlazePro, SAN2, QTa, CoolX, Talkman,
  and a broad range of MMC1/MMC3/VRC/Namco/latch boards.

### Changed

- Cartridge and archive payload limits increased from 16 MiB to 128 MiB, with
  pre-allocation and decompression checks.

- Save-state identity includes the complete supplied cartridge image. The
  default state cap remains 4 MiB; Rainbow accepts up to 32 MiB for two fully
  rewritten 8 MiB flash chips.

- Flash persistence errors describe the cartridge's storage instead of a fixed
  chip size.

- Live capture now also starts for cartridge microphone ADCs, and GUI hotkeys
  yield to cartridge keyboard typing.

- Vs. System images are rejected when the mapper does not provide a cabinet.

- Board-profile and Game Doctor BIOS validation is shared by CLI, SDL3 and
  NodalKit startup paths.

### Fixed

- Rainbow redirected vectors are readable even when the underlying work-RAM
  bank is absent.

- Mapper corrections including mapper 012 mirroring, mapper 045 register
  decoding, mapper 268 mirroring, mapper 342's native COOLGIRL loader, Super
  Game Mega Type III CHR banking, mapper 355 firmware loading, and CTC-31
  submapper handling.

- Mapper test timeouts account for unoptimized builds as well as sanitizers.

## [0.3.0] - 2026-11-12

### Added

- Per-game controller device assignments and player order in GUI and SDL3,
  preserving shared bindings/deadzones and global defaults across game switches.

- Multiplayer input monitor with all active roles, live held bindings and
  device status, shared-gamepad notices, local keyboard capture and pause recovery.

- Button-based gamepad assignment for Standard and Four Score, including only
  attached Standard expansion pads, with ordered roles and atomic save/application.

- Per-game controller hardware preferences shared by GUI, SDL3 and CLI, matched
  by content across raw/archive ROMs, with a Remember for this game switch,
  global fallback, CLI precedence and recoverable save errors.

- Hori four-controller assignment wizard using fresh button presses, duplicate
  detection, disconnect recovery, and atomic save/application with safe Cancel.

- Saved controller identities across reconnects and reordered startup in SDL3
  and GUI, with explicit reassignment for indistinguishable controllers.

- Hori Input settings preset to enable and assign four gamepads while retaining
  keyboard/button bindings and deadzones, with persistence and hotplug coverage.

- Opt-in Japanese Wit's ZIP regression for Hori signature detection, four
  independent player controls, built-in aliases, and multiplayer snapshot replay.

- Opt-in Japanese Bomberman II ZIP regression for independent three-player
  controls and snapshot replay in Standard and Hori modes.

- Hori 4 Players Adapter mode with independent built-in controllers, six host
  profiles, GUI/CLI/configuration support, shared serial/DMA timing, and
  version-19 snapshots with legacy import.

- Hash-pinned allpads controller detection and snapshot diagnostics for Standard
  and Four Score modes, using the author's unmodified public ROM.

- Four Score four-player mode with 24-bit reports and signatures, GUI/CLI/shared
  configuration selection, existing four-profile bindings, DMA timing, and
  version-18 snapshots with legacy import.

- Two independently attached standard Famicom expansion controllers with four
  keyboard/gamepad profiles, GUI attachment switches, SDL3/CLI overrides, shared
  serial/DMA timing, and version-17 snapshots with legacy import.

- Asynchronous macOS microphone permission requests, denied/restricted guidance,
  Retry/reopen recovery, and permission-loss checks before capture reads. Native
  prompts stay outside the core; status messages wrap and expose accessible text.

- Optional microphone audio playback with independent volume, SDL3 overrides,
  bounded host-only PCM mixing, and queue clearing across pause, snapshots,
  device failures, and settings changes. Playback starts off and leaves input
  detection and save-state format unchanged.

- Optional live Famicom microphone capture with device selection, sensitivity,
  retry/status controls, shared preferences, SDL3 overrides, and macOS purpose
  metadata. Pause and snapshot loads discard capture buffers; bound simulation
  remains available. Captured sound is neither saved nor mixed into audio.

- Six pinned AccuracyCoin DMA register/controller checks with synthetic
  decoder, continuous-read, strobe-phase, and snapshot regressions.

- Targeted hash-pinned AccuracyCoin explicit/implicit DMC abort diagnostics,
  with synthetic stop, duplicate-read, regional, and snapshot regressions.

- Ten optional hash-pinned NTSC PPU diagnostics, with synthetic race, frame-length,
  region, and snapshot regressions around the skipped dot.
- CPU interrupt regressions for I-flag latency, branch polling, NMI takeover of
  IRQ/BRK, interrupts during DMA, and five optional hash-pinned Blargg diagnostics.
- CPU/DMC/OAM timing regressions, including optional hash-pinned public Blargg
  DMA diagnostics, overlap at the last OAM transfers, and delayed-request snapshots.
- Independent FDS BIOS disk-write checks for fast/slow dumps, physical block
  CRCs, write protection, CRC-error retry, and snapshots during writes, using
  the pinned public BIOS dumper and fixed CRC vectors from FDSKey.
- End-to-end FDS game regressions through raw, ZIP, and 7z loading, including
  shared snapshots, cross-source progress reloads, and mixed-archive failure paths.
- FDS DRAM refresh watchdog with CPU/dummy/DMA address accounting, shared IRQ
  acknowledgement, and regression coverage against the public hardware diagnostic.
- Original FDS audio capture probe with 16 pages for multiplier, counter, reset,
  and envelope research; generated without BIOS/game data or an assembler.
- FDS BIOS boot with the RAM adapter, raw/archived disk loading, side and
  write-protection controls, persistent disk changes, and disk-image export.
- Shared FDS BIOS configuration and CLI `--fds-bios` / `--frames` options.
- Selectable NES/AV Famicom or original RF Famicom controller timing, with
  shared configuration, CLI/SDL3 overrides, and GUI hardware settings.
- Selectable RF Famicom controller-port wiring, including floating data bits and
  the six-button second controller, with shared settings and frontend overrides.
- Bindable digital Famicom microphone activity with M as the keyboard default,
  gamepad mappings, deterministic CPU-cycle pulses, and snapshot persistence.

### Fixed

- Four Score identification bit order, verified against raw serial positions
  and the independent allpads detection routine.

- Gamepad disconnects no longer adopt another connected device after SDL
  renumbers its device list; explicit device selection permits reassignment.

- NTSC APU register activation during DMA, `$4015` external-bus isolation,
  controller read-enable edges, and strobe sampling for NES/AV Famicom timing.
- Standard controllers shift in ones after eight bits. PPU I/O now uses its own
  latch, with palette read high bits and OAM attribute read masking.

- NTSC DMC stop-latch timing, one-cycle aborted DMA suppressed by CPU writes,
  and the late-2A03G/2A03H duplicate fetch when a load meets the byte clock.

- PAL CPU/PPU scheduling now advances 16 dots every five CPU cycles, including
  OAM/DMC DMA, with an integer divider phase around register accesses.

- Omit one dot on rendered odd NTSC frames, retaining the pre-render skip
  decision through late PPUMASK writes. PAL/Dendy retain full-length frames.
- Poll IRQ/NMI detector outputs at instruction-specific cycles, retain accepted
  interrupts through source acknowledgements and I-flag changes, and latch NMI
  during DMA. Clock the PPU around CPU accesses and delay APU frame-counter resets.
- DMC DMA now waits for eligible CPU reads, uses three/four-cycle get/put
  alignment, and overlaps setup with OAM DMA. APU/expansion audio advance once
  per bus cycle; the DMC output unit continues after the reader is disabled.
- FDS register acknowledgements on CPU dummy reads and DMA, with per-bus-cycle
  disk/timer clocks and bytes arriving during OAM/DMC stalls. Restore both NMOS
  read-modify-write writes, defer OAM DMA to the last page written, and preserve
  MMC1 consecutive-write filtering and reset handling.
- Keep the GUI window visible when FDS progress cannot be saved, using the
  toolkit's close-veto policy before its close notification.
- Resume the audio device when closing a paused game so the next game can
  advance instead of stalling behind an undrained audio queue.
- FDS audio phase advancement during wavetable writes, held output samples,
  volume-latch/envelope timing, fractional modulation pitch, and debug readback
  at `$4091` and `$4093–$4096` (with documented multiplier/counter approximations).
- FDS diagnostic boot bypasses that declare an absent final file, modulation-counter
  readback, and wavetable reads while playback is active.

- PPU NMI enable-edge handling and the vblank polling race used during FDS
  program reloads.

### Changed

- Save-state version 16 preserves microphone activity/phase, controller wiring
  and timing selections,
  line/strobe history, and PPU I/O latch, alongside DMC stop latches, regional
  clocks, interrupts, and FDS state. Versions 4–15 remain readable with
  reconstructed missing history;
  pre-v16 states import an inactive microphone; pre-v15 states select NES wiring;
  pre-v14 states select NES/AV Famicom timing;
  pre-v13 I/O latches start at zero and pre-v11 PAL states start with a fresh
  divider phase.

## [0.2.0] - 2026-11-04

### Added

- Turbo A and Turbo B input actions for keyboard and gamepad, with Slow, Normal,
  and Fast repeat speeds and explicit unbound bindings.
- Native macOS Settings window with a toolbar, persisted page selection, and
  accessible input controls; welcome screen with recent ROMs.
- NodalKit GUI frontend with a settings dialog, rebind flows, session actions,
  and a reusable input-binding table.
- MapperBus branding, application icons, and packaging for Linux, macOS, and
  Windows, including a macOS application-bundle target.
- Documentation organized around tutorials, how-to guides, reference, and
  explanation, with source-tree, authoring, and branding guides.
- Save-state slots with SDL3 hotkeys and GUI actions, and battery-backed `.sav`
  persistence.
- Two-player gamepad input, SDL3 window toggles, configurable keyboard and
  gamepad bindings, and gamepad command-line options.
- Mapper support for MMC2, MMC5 PRG/CHR banking with scanline IRQ, VRC6
  frequency control, VRC7 two-operator FM with ADSR, Sunsoft 5B noise and
  envelopes, and FDS disk-drive registers and audio.
- NES 2.0 header parsing with mapper extensions and submapper bits.
- CPU accuracy, mapper timing, APU regression, save-state, and GPU integration
  test coverage.
- Build and test CI workflows, Linux packaging checks, and embedded Vulkan
  shaders for the GPU upscalers.

### Changed

- Require NodalKit 0.3.1 and refresh the settings layout, input-binding table,
  and session shortcuts.
- Rework the APU output pipeline with per-stream filters, per-sample stereo,
  hardware-accurate filtering by default, a 96 kHz default sample rate, and
  dynamic rate control.
- Write save files atomically and validate save-state loads.

### Fixed

- Hold the triangle DAC output instead of gating it to zero.
- Correct CPU and APU timing for pulse timers, sweep, DMC, OAM DMA, and KIL.
- Fix MMC2 and MMC3 ROM indexing for non-power-of-two sizes and mask mapper
  fetch paths.
- Clear derived PPU state on reset and state load, and preserve NMI across
  `$2002` reads.
- Validate save states and FDS disk geometry, clamp battery loads, and flush
  battery RAM on cartridge switch and teardown.
- Restore fullscreen after SDL3 window recreation and keep fullscreen and vsync
  behavior consistent.
- Quote recent ROM paths in `mapperbus.conf` and prune entries that no longer
  open.

## [0.1.0] - 2026-03-30

### Added

- Initial release with the emulator core, SDL3 frontend, CPU and GPU FSR
  upscaling, and BlipBuffer-based audio output.

[Unreleased]: https://github.com/kidoz/mapperbus/compare/v0.7.5...HEAD
[0.7.5]: https://github.com/kidoz/mapperbus/compare/v0.7.4...v0.7.5
[0.7.4]: https://github.com/kidoz/mapperbus/compare/v0.7.3...v0.7.4
[0.7.3]: https://github.com/kidoz/mapperbus/compare/v0.7.2...v0.7.3
[0.7.2]: https://github.com/kidoz/mapperbus/compare/v0.7.1...v0.7.2
[0.7.1]: https://github.com/kidoz/mapperbus/compare/v0.7.0...v0.7.1
[0.7.0]: https://github.com/kidoz/mapperbus/compare/v0.6.1...v0.7.0
[0.6.1]: https://github.com/kidoz/mapperbus/compare/v0.6.0...v0.6.1
[0.6.0]: https://github.com/kidoz/mapperbus/compare/v0.5.2...v0.6.0
[0.5.2]: https://github.com/kidoz/mapperbus/compare/v0.5.1...v0.5.2
[0.5.1]: https://github.com/kidoz/mapperbus/compare/v0.5.0...v0.5.1
[0.5.0]: https://github.com/kidoz/mapperbus/compare/v0.4.0...v0.5.0
[0.4.0]: https://github.com/kidoz/mapperbus/compare/v0.3.0...v0.4.0
[0.3.0]: https://github.com/kidoz/mapperbus/compare/v0.2.0...v0.3.0
[0.2.0]: https://github.com/kidoz/mapperbus/compare/v0.1.0...v0.2.0
[0.1.0]: https://github.com/kidoz/mapperbus/releases/tag/v0.1.0
