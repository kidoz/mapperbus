# Input lag in MapperBus

A button press can affect the first frame that samples it. On the test Mac
with 48 kHz audio and 2,048-frame reads, pacing SDL3 to the console clock
reduced the 95th percentile from about 39 ms to 22 ms with VSync enabled.
That measures a synthetic button change through the return of SDL's present
call. Physical button-to-screen latency remains unmeasured.

## Where the time goes

1. **Host input.** The controller or keyboard reports a change to the OS.
   [SDL3 input](../../src/frontends/sdl3/sdl3_input.cpp) drains events and reads
   held states. [NodalKit input](../../src/frontends/nodalkit/nodalkit_input.hpp)
   reads the window's key state and updates SDL gamepads when available.
   A press and release between samples can disappear entirely. SDL describes
   this limitation in [its keyboard state documentation](https://wiki.libsdl.org/SDL3/SDL_GetKeyboardState).
2. **Waiting for a frame.** [EmulationSession](../../src/app/emulation_session.cpp)
   polls input even when the audio queue is too full to advance. Only an
   advancing tick calls `sync_input()` and then `step_frame()`. At perfectly
   regular intervals, uniformly timed presses wait half a frame on average
   for the next sample. That gives 8.32 ms for NTSC and 10.00 ms for PAL or
   Hybrid, from the [region clocks](../../src/core/types.hpp). Bursts of frames
   separated by longer gaps invalidate this estimate.
3. **Game logic.** The game typically strobes `$4016` and reads the latched
   buttons serially, as described by [NESdev](https://www.nesdev.org/wiki/Standard_controller).
   [Frame advancement](../../src/core/emulator.cpp) stops when the
   [PPU](../../src/core/ppu/ppu.cpp) signals vblank. A game can read the new
   state during the ensuing vblank and change the next picture. A game that
   prepares graphics earlier or polls less often can take additional frames.
   [Controller timing and wiring](../reference/dma-timing.md) model hardware
   behavior and should stay matched to the game.
4. **Presentation.** [SDL3 video](../../src/frontends/sdl3/sdl3_video.cpp)
   scales and presents the frame. The [NodalKit GUI](../../src/frontends/nodalkit/gui_controller.cpp)
   requests a 1 ms timer, accumulates elapsed time and can advance up to four
   frames for catch-up or audio refill before refreshing the preview once.
   The timer interval does not guarantee a fresh picture every millisecond.
   GPU work, composition, scanout and panel response can all affect when a
   pixel becomes visible.

## Why audio affects input

Previously the SDL3 frontend could advance as fast as the audio queue allowed.
When the device took a large chunk, several frames could run close together.
A press just after that burst could wait for the next chunk.

[The SDL3 app loop](../../src/app/app.cpp) now waits for
[region-based deadlines](../../src/app/frame_pacer.hpp) before the next input
poll. Time spent emulating and presenting counts toward each deadline. A stall
of a full period beyond the deadline resets the schedule. The session queues
sound before presenting so a blocking present does not hold up that audio.

Both frontends reserve the larger of 25 ms of samples and one device buffer.
SDL3 skips the wait if playback needs a refill and retries every millisecond
above twice the reserve. NodalKit already has a wall-clock accumulator and
uses its own timer for refills. The core's timing rules stay the same.

For example, at 48 kHz a 2,048-frame read spans 42.67 ms and the upper threshold
is 85.33 ms. With 512 frames those numbers are 10.67 ms and 50 ms. The queue
holds audio, so adding its duration to the visual delay would overstate the
wait. [SDL reports queued input bytes](https://wiki.libsdl.org/SDL3/SDL_GetAudioStreamQueued).
The [audio backend](../../src/platform/sdl3/sdl3_audio.cpp) converts those to
sample frames and queries the [opened device](https://wiki.libsdl.org/SDL3/SDL_GetAudioDeviceFormat).
A real device may change the [requested buffer size](https://wiki.libsdl.org/SDL3/SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES)
or sample rate.

## Optional run-ahead

For games that take an extra frame to react, start SDL3 with `--run-ahead`.
Use `--no-run-ahead` to override a saved preference. To opt in for both SDL3
and NodalKit, set `run_ahead=true` under `[frontend]` in the
[configuration file](../reference/configuration.md) before launch. The
default is off. This setting applies to all supported games, so a process
override is useful when only one game needs it.

After each normal frame a second emulator loads the primary machine's state
and simulates the next frame with the same button levels. Only that picture is
shown. The primary machine still supplies audio, save data, rewind checkpoints
and manual frame steps. Prediction costs another ROM copy, a state transfer
and an extra frame of CPU work. Rapid reversals and turbo can expose a wrong
prediction. Turn it off if movement jumps or playback falls behind.

The loader enables prediction for standard cartridges on mappers 0, 1, 2, 3,
4, 7 and 66, including archive members. Vs. cabinets, explicit board profiles,
DCS pairs, FDS and other boards continue normally without prediction. A failed
state restore disables prediction for the current load.

## Baseline before pacing

[The probe](../../tools/probe_input_lag.cpp) runs the production app loop,
session, core and SDL3 audio backend with SDL's dummy driver. A synthetic NTSC
NROM reads player one's A button each vblank and changes the backdrop between
black and white. After one second of warm-up, a fixed schedule alternates 80
presses and 80 releases at intervals of 70–130 ms. The probe checks the center
pixel at video backend entry. It fails on a mismatched frame, skipped transition,
timeout or unexpected audio format.

The start time is the scheduled transition, independent of polling. The
**accepted poll** is the poll on the tick that advances the frame. Each row
reports nearest-rank percentiles in milliseconds from a separate process.
The last two columns split the delay at that poll. Percentiles of the parts
cannot be added to recover the total.

Results on 2026-12-27 with MapperBus 0.7.2 (`dede392` plus the probe),
Apple M4 Max, macOS 27.3, Apple Clang 21, release with LTO and SDL 3.4.22.
All 960 transitions matched on the first frame that accepted them.

| Run | Rate | Buffer frames | Total p50 | Total p95 | Total max | Wait for poll p95 | Poll to frame p95 |
|---|---:|---:|---:|---:|---:|---:|---:|
| 1 | 96 kHz | 2,048 | 14.94 | 24.46 | 29.34 | 20.16 | 6.97 |
| 2 | 48 kHz | 2,048 | 18.74 | 37.85 | 43.19 | 31.97 | 6.91 |
| 3 | 48 kHz | 512 | 13.18 | 24.81 | 26.96 | 20.49 | 7.01 |
| 4 | 48 kHz | 512 | 14.17 | 24.45 | 28.23 | 20.00 | 6.88 |
| 5 | 48 kHz | 2,048 | 17.13 | 38.33 | 43.85 | 32.62 | 6.90 |
| 6 | 96 kHz | 2,048 | 15.68 | 25.08 | 28.81 | 20.00 | 6.94 |

At 48 kHz, the smaller buffer reduced the 95th percentile by about 13–14 ms
in these runs. The wait for a frame accounted for most of the difference.
Once the frame started, the 95th percentile stayed near 7 ms in every run.
At the default request of 96 kHz and 2,048 frames, each read spans 21.33 ms,
and results were close to the 48 kHz, 512-frame runs.

The dummy driver consumes buffers on a timer. Its scheduling, the simple
ROM and the absence of real input, scaling and display work limit the result
to this workload. The experiment cannot establish the best default, an audio
underrun rate, or NodalKit's latency.

## Device and presentation measurements

On the same Mac, the probe used CoreAudio at 48 kHz and the SDL GPU renderer.
The baseline used the original loop at `dede392` with measurement hooks.
The paced build used the loop in `4075ff4` with the same probe. Each cell below
shows median / 95th percentile in milliseconds, with 160 transitions per run.
Each build ran the six rows in order. All 1,920 transitions matched.

| Endpoint | Device frames | Baseline | Paced |
|---|---:|---:|---:|
| Framebuffer, no window | 2,048 | 18.06 / 41.64 | 13.29 / 20.84 |
| Framebuffer, no window | 512 | 10.44 / 22.86 | 13.39 / 20.86 |
| Present return, VSync off | 2,048 | 16.36 / 38.49 | 12.94 / 21.67 |
| Present return, VSync off | 512 | 10.65 / 24.14 | 13.91 / 21.56 |
| Present return, VSync on | 2,048 | 16.10 / 39.15 | 13.12 / 21.45 |
| Present return, VSync on | 512 | 13.47 / 28.62 | 15.21 / 22.81 |

The large-buffer tail improved in every mode. At 512 frames the median rose
by 1.7–3.3 ms even as the 95th percentile fell. Keep the existing buffer
and VSync defaults. The paced runs give little evidence for a universal
advantage to smaller buffers or either VSync setting.

The probe sends silence with the same sample counts as gameplay. After warm-up
the [SDL audio callback](https://wiki.libsdl.org/SDL3/SDL_SetAudioStreamGetCallback)
requested additional bytes on zero of 5,565 baseline reads and zero of 5,563
paced reads. This checks stream supply. It cannot detect downstream audio
glitches. The window shows a small gray marker and the probe checks the
renderer VSync setting. No physical input device or optical sensor was involved.

A follow-up release run on the combined build used a test ROM with one frame
of intentional input delay. With run-ahead enabled, all 160 transitions appeared
on the first advancing tick, with a 22.12 ms 95th percentile to present return
at 48 kHz, 2,048 frames and VSync on. The unmodified game timeline still
showed the extra frame in the session test. This verifies the synthetic case
only. Commercial games and the NodalKit display path were not benchmarked.

### Reproduce

From the repository root with a release build configured with SDL3 and tests
enabled, substitute your build directory below. The probe is an optional
Ninja target. It generates and removes its own ROM and takes about two minutes
for the six device runs. The current build measures the paced loop.

```sh
ninja -C buildDir-release-gui tests/probe-input-lag
probe=buildDir-release-gui/tests/probe-input-lag
for mode in device immediate vsync; do
    "$probe" 48000 2048 "$mode"
    "$probe" 48000 512 "$mode"
done
"$probe" 48000 2048 vsync run-ahead
```

Omit the mode for the headless dummy driver. The combined build's dummy
95th percentiles were 18.01 ms at 96 kHz / 2,048, 17.90 ms at 48 kHz / 2,048
and 18.40 ms at 48 kHz / 512 in one run each. These are diagnostic results,
not timing guarantees.

## How to isolate lag during play

- **Check the game first.** In NodalKit pause, hold a direction in a repeatable
  scene and choose **Emulation → Step Frame** until movement appears. Compare
  with the same scene without the input. If movement starts on step three,
  two extra emulated frames elapsed for that action. This follows
  [Libretro's frame-step method](https://docs.libretro.com/guides/runahead/).
  A game that already reacts on step one has no extra frame to remove.
- **Test pacing separately.** Keep the same controller, scene, display mode
  and scaler. Compare [audio buffer settings](../reference/configuration.md)
  at the same actual rate. Record the negotiated size, intervals between
  advancing ticks, audio dropouts and missed frames. In SDL3, test
  [VSync with V](../reference/commands-and-controls.md#sdl3-runtime-shortcuts)
  separately and check for tearing. [Driver support varies](https://wiki.libsdl.org/SDL3/SDL_SetRenderVSync).
- **Verify the visible result.** Record a button-linked LED and the same
  screen location with a high-speed camera, or time the switch and a photodiode
  together, as in [Hogge's controller-to-display method](https://media.gdcvault.com/gdc2019/presentations/Hogge_Akimitsu_Controller_to_display.pdf).
  Vary the press phase, compare median and 95th percentile across repeated
  runs, and count missed presses. A software present timestamp alone cannot
  establish when light reached the player.
