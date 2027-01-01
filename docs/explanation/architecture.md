# Architecture

MapperBus separates the emulated machine from the operating system and from
the interface used to control it. This lets the same core run in a desktop
window, inside the GUI, or under tests without a display or audio device.

## The machine and the host

`core::Emulator` owns the CPU, PPU, APU, memory bus, cartridge, emulated controller,
and FDS subsystem. It advances the machine and exposes a framebuffer, audio
samples, and state serialization. None of these responsibilities requires SDL3
or NodalKit.

The platform layer describes host capabilities through video, audio, and input
interfaces. The SDL3 and NodalKit frontends share the optional SDL3 playback
and microphone adapters. Null backends make sessions usable in headless tests.
Both desktop frontends can use the shared CPU upscalers to transform the output.

```mermaid
flowchart TD
    SDL[SDL3 entry point] --> App[App and EmulationSession]
    GUI[NodalKit GUI controller] --> App
    CLI[Headless CLI] --> Loader[ROM source loader / libarchive]
    App --> Loader
    Loader --> Core[Emulator core]
    App --> Core
    App --> Interfaces[Platform interfaces]
    SDL --> Backends[Concrete host backends]
    GUI --> Backends
    Backends -. implements .-> Interfaces
```

The core does not depend on the frontend layers or libarchive. All frontends
link the application library for ROM source loading; the CLI still advances the
core directly without initializing a session or host backends. The loader reads
ZIP and 7z members into bounded memory and passes a parsed cartridge and explicit
battery-save path to the core. Member names provide region hints and display
labels, while ROM content supplies identity. No archive entries are extracted.

## A session bridges machine and presentation

`app::EmulationSession` owns an emulator and receives video, audio, and input
backends through its constructor. It handles opening and closing cartridges,
pause and reset, frame advancement, input synchronization, audio queueing,
presentation, and save slots.

The session hands a paused machine to one background writer at a time for a
state save, media replacement, or shutdown. The writer waits for any earlier
disk write before accessing the machine. For state saves and media replacement
the frontend polls completion and calls `finish_background_persistence`.
For Close and Quit the session owns the worker. After `poll_close_save`
reports success the machine stays frozen while the GUI saves final settings.
Only `commit_close` retires the saved machine. Keep Open releases the pause
guard and restores the previous pause state. Clients release borrowed
emulator references before starting a writer.

The GUI reads session snapshots and submits hardware changes through
`apply_controller_hardware` after settings commit. Actual changes clear
incompatible rewind history. The session negotiates audio on open and
reconfiguration, reapplies pause, and drains stepped audio without queuing it.
`BackgroundTask` owns the pending result until a poll consumes it or a
cancellable task is abandoned.

Cold power initializes internal CPU RAM and bus latches. A soft reset preserves
RAM. Changing region keeps the APU frame sequencer within the new period.

This is the common behavior that both interactive frontends need. SDL3's
`App` supplies a run loop; the NodalKit GUI integrates the session into the
toolkit's event loop. Keeping these loops outside the core prevents toolkit
events and host pacing from becoming machine dependencies.

At startup, each frontend creates its concrete backends and passes them to the
application layer. This composition makes backend choices visible at the
boundary and avoids having a session silently choose a windowing toolkit.

## A cartridge supplies variable hardware

NES cartridges use different bank-switching and sometimes audio hardware.
The cartridge loader parses a header, and the mapper registry selects a factory
by mapper number. The rest of the machine talks to a mapper interface instead
of branching on individual game titles. Boards can override the default frame
output, power-on frame IRQ policy, and snapshot size limit through this interface.

Expansion audio follows the same boundary. Mappers can clock their own sound
hardware and expose an output that the APU mixes. Register routing and IRQ
polling remain coordinated through the bus and emulator timing.

CPU-clocked mapper devices also receive `clock_cpu()` independently of sound,
including during DMA stalls. Board read masks preserve CPU open-bus bits when a
device drives only part of the data bus. A separate optional nametable-address
hook handles board-specific CIRAM wiring without changing the renderer's scroll
model. See [mapper coverage](../reference/mapper-implementation.md) for the current
implementations and remaining hardware families.

CPU accesses, including dummy reads and both read-modify-write writes, pass through
the bus with their side effects. The bus advances FDS disk, timer, and watchdog
clocks before each CPU/DMA access, along with APU and expansion audio. PPU stepping
places each access between its second and third dots. Its per-pixel renderer and
scroll rules retain their existing design. OAM DMA runs after the instruction's
last write. CPU mapper
writes carry consecutive-cycle information so MMC1 can filter serial writes
without putting mapper-specific logic in the CPU. The APU schedules DMC loads
and reloads; the bus halts eligible CPU reads and arbitrates DMC/OAM gets. See
[DMA timing](../reference/dma-timing.md) for timing contracts and remaining limits.
IRQ/NMI detector outputs are recorded during bus cycles and polled at the
instruction's hardware polling points. Accepted decisions survive source
acknowledgements and I-flag changes; late NMI can redirect IRQ/BRK vectoring. See
[interrupt timing](../reference/interrupt-timing.md). CPU/PPU scheduling uses
integer master-clock dividers from `RegionTiming`: PAL carries its fractional
dot remainder across accesses and DMA, while NTSC/Hybrid retain three dots per
CPU cycle. Audio and disk clocks remain CPU-based.

## Persistence belongs at different boundaries

Machine snapshots serialize emulation state. Battery files persist cartridge
RAM. User configuration describes host preferences such as input mappings and
audio settings. Keeping these separate means a UI preference does not become
part of cartridge hardware state.

[SnapshotLayout](../../src/core/state/snapshot_layout.hpp) maps the header
version to the component fields a reader should expect. The version 23 writer
emits the PPU sprite entries and APU channels field by field. It writes zero
in both legacy channel padding bytes and accepts old files with any values
there. The format still uses host byte order and some mapper records retain
native layout.

On restore, the machine reserves the controller records appended in versions
17 and 19 and gives the mapper a reader bounded to its own bytes. Both the
mapper and the machine must consume their entire records. This keeps the
existing snapshot layout readable without requiring mappers to understand
controller versions.

The drive restores into a temporary object. Its geometry must match the mounted
disk, and changed sides must form a valid image. Only a successful machine
restore replaces the drive and clears queued audio in the APU and playback
backend. A failed import preserves pending disk writes and queued samples.

Version 22 saves both MMC5 multiplier operands. Older snapshots initialize them to zero.

Version 21 saves the CPU JAM latch. Restoring an older snapshot starts the CPU
with that latch clear.

Version 19 adds Hori routing onto D1 and a third two-pad Controller for host
profiles 5/6. Built-in pads stay independent; older states clear the new pair.

Version 18 adds Four Score routing and two 24-bit reports in the bus. It reads
the existing four host button bytes; standard Controller serialization is
unchanged. Older states select Standard mode.

Version 17 adds two external standard controller reports and their independent
D1 attachments. The bus shares strobe/read clocks with the built-in pads; host
profiles remain frontend state. Versions 3–16 import with external pads detached.

Snapshots are taken between instructions, after any OAM DMA. CPU bus-cycle and
active-DMA bookkeeping is transient. Version 13 preserves controller line and
strobe-request history plus the PPU I/O latch; older states import with idle
lines, the restored effective strobe, and a zero PPU I/O latch. Version 12 added
DMC reader-stop
latches and queued reloads; [DMA timing](../reference/dma-timing.md) describes
those fields and legacy reconstruction. Version 11 added the CPU/PPU clock
remainder, alongside frame parity and skipped-dot decisions added in version 10,
interrupt/source state added in version 9, and APU phase/DMC fields added in
version 8. Versions 4–12 remain readable; PAL snapshots predating version 11
resume with a fresh fractional phase at their retained PPU position. Exact replay across fractional
clock phases requires version 11. See [PPU timing](../reference/ppu-timing.md).

The core implements snapshot and battery operations. The session assigns save
slot filenames. The application configuration layer reads and writes
`mapperbus.conf`; frontends decide which preferences they support.

## Where to explore next

- [Source tree](../reference/source-tree.md) maps these responsibilities to files.
- [Audio and video](audio-and-video.md) follows the output path and pacing.
- [Build options](../reference/build-options.md) shows how to select layers for a build.
- [Emulator](../../src/core/emulator.hpp) and
  [EmulationSession](../../src/app/emulation_session.hpp) define the main APIs.
