# Commands and controls

Executable paths below assume a build directory named `buildDir`.

## SDL3 frontend

```text
./buildDir/src/frontends/sdl3/mapperbus-sdl3 [options] <rom-file>
```

Fresh-install defaults are listed below. Saved audio, gamepad settings, and
controller hardware defaults are loaded first. Saved per-game hardware settings
then apply by content identity. Command-line options override the corresponding
values for this process. See
[per-game hardware](configuration.md#remember-hardware-for-a-game). Scaling and
region use their own startup defaults.

| Option | Value | Default / behavior |
|---|---|---|
| `--scale N` | 2–6 | No upscaler selected at launch unless a valid factor is supplied |
| `--gpu` | Flag | Select GPU xBRZ; requires a scale factor |
| `--gpu-fsr` | Flag | Select GPU FSR 1; requires a scale factor |
| `--fsr` | Flag | Select CPU FSR 1; requires a scale factor |
| `--run-ahead` / `--no-run-ahead` | Flag | Override [one-frame video prediction](../explanation/input-lag.md#optional-run-ahead) for this process. Off on fresh installs. |
| `--sample-rate N` | Integer Hz | `96000` requested; device rate can differ |
| `--resampling MODE` | `blip`, `cubic` | `blip` |
| `--filter-mode MODE` | `accurate`, `enhanced`, `unfiltered` | `accurate` |
| `--filter-profile P` | `nes`, `famicom` | `nes` |
| `--controller-mode M` | `standard`, `four-score`, `hori-4-player` | Saved preference, fresh default Standard |
| `--controller-wiring W` | `nes`, `rf-famicom` | Saved preference, fresh default NES |
| `--expansion-controllers P` | `none`, `1`, `2`, `both` | Attach external Famicom pads; fresh default `none` |
| `--controller-timing T` | `nes-av-famicom`, `rf-famicom` | Saved preference, fresh default NES/AV Famicom |
| `--region R` | `ntsc`, `pal`, `hybrid` | Automatic detection when omitted |
| `--stereo` | Flag | Enable pseudo-stereo; fresh default is mono |
| `--dither` | Flag | Enable dithering; fresh default is disabled |
| `--expansion-mixing M` | `simple`, `resistance` | `simple` |
| `--fds-bios PATH` | 8 KiB BIOS file | Saved `[fds] bios_path`, then application data `bios/disksys.rom` |
| `--dcs-option PATH` | 16–128 KiB option PRG | Attach to a NES 2.0 mapper 68 submapper 1 base; [DCS loading](../how-to/play-dcs-games.md) |
| `--gamepad N` | Nonnegative SDL gamepad index | `0` for player 1 |
| `--gamepad-deadzone N` | 1–32767 | `12000`; command-line value is clamped |
| `--gamepad-map MAP` | Comma-separated `NES=SDL` pairs | Override named player 1 bindings |
| `--gamepad2 N` | Nonnegative SDL gamepad index | Override player 2 device; default index is 1 |
| `--gamepad2-map MAP` | Same mapping format | Override named player 2 bindings |
| `--gamepad3 N`, `--gamepad4 N` | Nonnegative SDL gamepad index | Profiles 3/4 (external pads or Four Score); default indices 2/3 |
| `--gamepad3-map MAP`, `--gamepad4-map MAP` | Same mapping format | Override profile 3/4 bindings |
| `--gamepad5 N`, `--gamepad6 N` | Nonnegative SDL gamepad index | Hori 3/4; default device indices 4/5 |
| `--gamepad5-map MAP`, `--gamepad6-map MAP` | Same mapping format | Override profile 5/6 bindings |

CPU xBRZ is selected when `--scale` is supplied without a mode flag. If multiple
mode flags are supplied, precedence is `--gpu-fsr`, then `--fsr`, then `--gpu`.
Use one mode flag to make the intended selection clear.

There is no dedicated `--help` option. Launching without arguments prints usage
and exits with failure. The parser does not consistently reject unknown flags
or invalid values; use the documented spellings.

Source: [SDL3 composition root](../../src/frontends/sdl3/main.cpp).

Hybrid reproduces UA6527P/UA6538 timing, commonly called Dendy timing. The legacy
`--region dendy` spelling remains accepted. Both region parsers reject missing
or invalid values. See [Hybrid timing and color](dendy-research.md).

### Four Score

Select `--controller-mode four-score` in SDL3/CLI or **Four Score** in GUI
Settings → General → Hardware → Controller mode. Input settings show Players
1–4. SDL3 `--gamepad3`/`--gamepad4` and their mapping options select the two
additional host devices. Famicom D1 attachments resume when returning to Standard.
See [controller mode](configuration.md#controller-mode) for persistence and limits.

### Hori adapter

Select `--controller-mode hori-4-player` in SDL3/CLI or **Hori 4 Players** in
GUI General → Hardware → Controller mode. Input exposes Built-in 1/2 and Hori
1–4. The last two use profile 5/6 bindings and gamepad options; existing profiles
3/4 become Hori 1/2. All six profiles are saved independently. See
[Hori configuration](configuration.md#hori-4-players-adapter).

Explicit `--gamepad`/`--gamepad2`/`--gamepad3` through `--gamepad6` device indices
override that profile's remembered controller identity for the current run.
Saved assignments remain unchanged. Per-game device choices apply after global
defaults, before explicit index overrides; enabled flags still follow the saved
layout. Without an index override, both graphical frontends restore saved
controller identities; see [configuration](configuration.md).

### Gamepad mapping tokens

Input action names are `a`, `b`, `start`, `select`, `up`, `down`, `left`, `right`,
`turbo_a`, `turbo_b`, `microphone` (alias `mic`), and `rewind`. Use `none` to clear a
binding. The control token `l3+r3` requires holding both stick clicks.
SDL controls include physical face positions `south`, `east`, `west`, `north`,
aliases `a`, `b`, `x`, `y`, D-pad tokens `dpup`, `dpdown`, `dpleft`, `dpright`,
and buttons such as `start`, `back`, `leftshoulder`, and `rightshoulder`.
Axis directions use a sign suffix, for example `leftx-`, `leftx+`, `lefty-`,
and `lefty+`.

Defaults use D-pad directions, A on `east`, B on `south`, Start on `start`,
Select on `back`, Turbo A on `north`, and Turbo B on `west`. Each player combines
their keyboard and gamepad state. Player 2 defaults to the second gamepad and
unbound keyboard controls. External pads use profiles 3/4, default gamepad
indices 2/3, and unbound keys. Attach them separately with
`--expansion-controllers` or General → Hardware; games must support D1 input.

Source: [Gamepad configuration](../../src/platform/input/gamepad_config.hpp).

For a standard Vs. Unisystem cabinet, the microphone binding (default M)
inserts a coin. Start and Select operate the cabinet buttons. Hold **F10** for
the service switch in SDL3 or NodalKit. Set the eight DIP switches at launch
with `--vs-dips BYTE`, using a decimal or `0x` hexadecimal mask. Bit 0 sets DIP
switch 1. The headless CLI also accepts the DIP mask.

### Default keyboard bindings

| NES button | Key |
|---|---|
| A | X |
| B | Z |
| Turbo A | S |
| Turbo B | A |
| Select | Right Shift |
| Start | Enter / Return |
| D-pad | Arrow keys |
| Rewind | Backspace |

These are player 1 defaults, overridden by `[input.keyboard]`. Player 2 uses
`[input.player2.keyboard]` and starts unbound. Code `0` means unbound. Configure
the player profile with the selector in GUI Settings → Input.

Hold Turbo A or Turbo B to repeat that button; release to stop. Ordinary A/B
remain continuous holds, including when their turbo action is also held.
Settings → Input → Turbo → Speed selects Slow (3 frames pressed, 3 released),
Normal (2 + 2, default), or Fast (1 + 1). Rates at 60 fps are 10, 15, and 30
presses per second; PAL/Hybrid rates are approximately 8.3, 12.5, and 25. Use Slow if a
game misses presses. The shared `[input.turbo]` setting is `period_frames=6`,
`4`, or `2`, respectively.

Turbo advances with emulated frames, including manual frame stepping. Pausing
and audio backpressure freeze its phase. Release, ROM changes, reset, successful
state loading, and speed changes restart the pulse with a press. Turbo phase is
session input state and is not stored in emulator save-state blobs.

In Input Settings, click a binding to capture a replacement or choose Clear to
unbind it. Conflicts use the existing swap confirmation. When reading an older
configuration, a new turbo default that conflicts with another binding starts
unbound; existing custom controls keep their values.

### Rewind gameplay

In SDL3 and NodalKit, hold **Backspace** or press and hold **both stick clicks
(L3 + R3) on Player 1’s gamepad**. Release when you see the moment you
want to play from. Rewind works during running play. At the earliest available
frame, the NodalKit status bar and SDL3 window title show **Oldest frame ·
Release to play**. The frame stays on screen until you release the control, then
gameplay and audio resume.

The session keeps up to about ten seconds in memory, in steps of about a tenth
of a second. Games with large machine states can have a shorter history. A ROM
change, reset, power cycle, or successful manual state load starts fresh.
Rewinding leaves the ten manual save slots available for longer-term saves.

To change either default, open **Settings → Input**, select the player, and find
**Rewind** under **Bindings**. Click the keyboard or gamepad cell and press the
new control. Choose **Clear** to disable that binding, or **Use L3 + R3** to
restore the gamepad chord. Both frontends read these saved settings.

In `mapperbus.conf`, for example, set `rewind=13` under `[input.keyboard]`
for the J key and `rewind=leftshoulder` under `[input.gamepad]` for the left
shoulder button. SDL3 also accepts `--gamepad-map rewind=leftshoulder`.

A gameplay binding on the same key takes priority during normal play. With
keyboard cartridges, use the configured gamepad control in either frontend or
hold Command/Super with the configured rewind key in SDL3.

### SDL3 runtime shortcuts

For keyboard cartridges 329, 365, 371, 440, 442 and 531, hold Command on macOS
or Super/Windows on other desktops in addition to the shortcut below. Ordinary typing goes to the
cartridge. Connected gamepads continue to drive the emulated controllers.
In the NodalKit GUI, use the menus for pause, reset and save states while typing.

| Key | Action |
|---|---|
| `0`, `1` | Native scale |
| `2`–`6` | Select that upscale factor |
| `F9` | Cycle CPU xBRZ → CPU FSR → GPU xBRZ → GPU FSR |
| `Ctrl+1`–`Ctrl+9`, `Ctrl+0` | Select slots 1–9, or slot 10; remembered per game |
| `F5`, `F7` | Save / load the selected slot |
| `Shift+F5`, `Shift+F7` | Save / load slot 2 directly; select it on success |
| `F6` | Next FDS side |
| `Shift+F6` | Eject or reinsert FDS side A |
| `F8` | Toggle FDS write protection |
| `F11` | Toggle fullscreen |
| `V` | Toggle vsync |

`--state-dir PATH` sets an absolute save-state root for the run.
`--portable-states` uses a `mapperbus-states` folder beside the ROM.
Both override the saved storage preference without persisting that override.

Source: [SDL3 input](../../src/frontends/sdl3/sdl3_input.cpp).

## Famicom microphone

With RF Famicom controller wiring selected, hold **M** to simulate microphone
activity. GUI Settings → Input → Microphone changes the keyboard or gamepad
binding for either profile; both activate the same device. Defaults are M in
player one, unbound in player two, and no gamepad assignment. Older custom
bindings take precedence over a new conflicting default. SDL3 also accepts
`--gamepad-map mic=rightshoulder` or `--gamepad2-map microphone=rightshoulder`.
The signal is independent of controller strobing and works only through RF
wiring.

Optional live capture is off by default. In GUI Settings → Input → Live
microphone, enable Capture input, choose an input device, and raise Sensitivity
for quieter sounds. Capture runs during unpaused RF Famicom play or with a
supported cartridge microphone (515 and 517). Pause and
snapshot loads discard capture buffers; device failures release live activity
and show an error until Retry / Refresh Devices or a setting change. Keyboard
and gamepad simulation remain available. Microphone audio optionally adds captured
sound to playback with an independent 0–100 volume control (default 25). It starts
off and requires Capture input. Sensitivity controls the RF activity threshold.
Cartridge ADCs receive a six-bit level from the current capture packet.
Master audio volume/mute affect the combined sound. Use headphones to avoid
feedback. No raw microphone sound is saved.

On macOS, answer the first-use microphone prompt and select Retry / Refresh
Devices. Denial messages show the privacy-settings path; follow macOS's Quit &
Reopen request when changing access, then Retry. Restricted access needs policy
administrator help. Bound input remains available. See
[permission behavior](configuration.md#macos-microphone-permission).

The SDL3 executable accepts these process-local overrides:

```text
--live-microphone
--no-live-microphone
--microphone-device NAME
--microphone-sensitivity N
--microphone-audio
--no-microphone-audio
--microphone-volume N
```

Use `default` for the system input and an integer from 1 to 100 for sensitivity.
`--microphone-audio` requires `--live-microphone` (or saved capture enabled),
and volume accepts 0–100. The headless CLI does not open capture. See
[capture preferences](configuration.md#live-microphone-capture).

## Headless CLI

```text
./buildDir/src/frontends/cli/mapperbus-cli <rom-file|archive> [--entry NAME] [--fds-bios PATH] [--dcs-option PATH] [--game-doctor-bios PATH] [--vs-dips BYTE] [--board-profile NAME] [--frames N] [--region ntsc|pal|hybrid] [--controller-timing T] [--controller-wiring W] [--controller-mode standard|four-score|hori-4-player] [--expansion-controllers none|1|2|both] [--barcode DIGITS] [--barcode-frame N] [--barcode-cycles N] [--datach-save PATH]
```

Loads NES/FDS media, resets the emulator, executes 60 frames by default, and
exits. `--frames` accepts 1–1000000. `--controller-timing` accepts
`nes-av-famicom` or `rf-famicom` and overrides the shared preference for this run.
`--controller-wiring` accepts `nes` or `rf-famicom` independently of timing.
Select `rf-famicom` for both options to use RF Famicom timing and wiring.
`--region ntsc|pal|hybrid` overrides cartridge detection for this run; `dendy`
remains an alias for `hybrid`. Without an override, cartridge detection applies;
the headless CLI does not use the GUI's saved region preference.
The CLI reads the shared FDS BIOS path;
`--fds-bios` overrides it. It presents no video, audio device, or interactive
input. Invalid arguments and load/save failures return failure.

For Turbo Game Doctor cartridges (562), `--game-doctor-bios PATH` supplies an
optional 8 KiB raw firmware image for the BIOS window at $4800–$4FFF. Pass the
same option when launching SDL3 or NodalKit with the cartridge path. Disk
extracts that omit the memory configuration can select `sgd-2m` or `sgd-4m`
for mapper 561, or `tgd-4plus`, `tgd-6plus` or `tgd-6m` for mapper 562
with `--board-profile`.

For mapper 250, `--board-profile nitra-queen-bee-v` selects Queen Bee V's extra
PRG wiring. The default is `nitra-l401`, which can also be selected explicitly.
This works with raw ROMs and archive members; Nitra profiles are rejected for
other mappers and FDS disks. The choice applies to this run, and snapshots require
the same PCB profile. For example:

```sh
./buildDir/src/frontends/cli/mapperbus-cli QueenBeeV.nes --board-profile nitra-queen-bee-v --frames 120
```

See [Nitra coverage and limits](mapper-implementation.md#nitra-mapper-250-follow-up-address-data-and-queen-bee-v-wiring).

For mapper 205, `--board-profile jc-016-2-force-block3` selects the solder pad
that redirects block 1 to block 3. The default is `jc-016-2`, also accepted
explicitly. Snapshots require the same solder-pad profile. Unknown profile
names and profiles belonging to a different mapper are rejected.
See [JC-016-2 coverage and limits](mapper-implementation.md#mapper-205-follow-up-jc-016-2-block-pins-and-solder-pad).

For mapper 241, `--board-profile lpc` enables the optional LPC-PE speech chip.
The default, also selectable as `standard`, leaves speech registers unmapped.
The choice works for raw ROMs and archive members and must match when restoring
a snapshot. Speech timing follows `--region`; analog gain and exact clone
microsequencing are unverified. See [speech coverage and limits](mapper-implementation.md#mapper-241-lpc-follow-up-optional-speech-profile).

For mapper 242, `--board-profile menu-0` through `menu-31` select the five
menu solder pads (default zero). ROM size and battery metadata select the
43272 multicart, Waixing RPG or ET-113 population. The pads survive reset and
must match when restoring a snapshot. See [mapper-242 coverage and limits](mapper-implementation.md#mapper-242-follow-up-43272-waixing-rpg-and-et-113).

For Datach (mapper 157), `--barcode` accepts 8 EAN-8, 12 UPC-A or 13 EAN-13
digits including the check digit. `--barcode-frame` schedules a scan before the
specified zero-based frame (default 0, less than `--frames`); `--barcode-cycles`
sets M2 cycles per barcode module (1–1000000, default 1000). For example:

```sh
./buildDir/src/frontends/cli/mapperbus-cli game.nes --barcode 4006381333931 --barcode-frame 120 --frames 180
```

`--datach-save PATH` chooses the reader's shared 256-byte EEPROM file, independent
of the cartridge's optional 128-byte `.sav`. By default, all app loaders use
`devices/datach.sav` under the application data directory. These options require
mapper 157; barcode timing options also require `--barcode`. Optical swipe timing
is synthetic; see [Datach coverage and limits](mapper-implementation.md).

Source: [CLI entry point](../../src/frontends/cli/main.cpp).

## NodalKit GUI

```text
# macOS
./buildDir/src/frontends/nodalkit/mapperbus [rom-file]
# Linux
./buildDir/src/frontends/nodalkit/mapperbus-gui [rom-file]
```

The first optional argument opens an initial ROM. With no argument, the GUI
opens without a cartridge. Settings and session actions are available in the
GUI; SDL3 command-line flags are not parsed by this entry point.

Loading a ROM resizes the window once so the picture fills the content area,
leaving only the toolbar and status strips. With the Pixel Perfect scale the
window is sized to a whole multiple of the picture instead, so the integer
scaled image fills it exactly. "Fit Window to Game" in the window
menu (toolbar on macOS) re-applies that sizing after you resize the window by
hand; maximized and fullscreen windows are never resized. Fullscreen always
presents the picture at the 4:3 aspect with pillarbox bars on wide monitors —
the fill and stretch modes apply only to the windowed picture.

Source: [GUI entry point](../../src/frontends/nodalkit/main.cpp).
