# Input lag in MapperBus

A button press can affect the first frame that samples it. In a headless
experiment with the SDL3 frontend's main loop, the longest waits usually
occurred **before** that sample. The audio device's buffer size affected how
often the emulator could start a frame. The experiment ends when the session
hands off a framebuffer. Physical button-to-screen latency remains unmeasured.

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

The session reserves the larger of 25 ms of samples and one device buffer.
Above twice that reserve, [the SDL3 app loop](../../src/app/app.cpp) sleeps
for 1 ms and retries. When the device takes a large chunk, several frames can
then run close together. A press just after that burst may wait for the next
chunk. The GUI also uses the lower threshold to refill active audio early.

For example, at 48 kHz a 2,048-frame read spans 42.67 ms and the upper threshold
is 85.33 ms. With 512 frames those numbers are 10.67 ms and 50 ms. The queue
holds audio, so adding its duration to the visual delay would overstate the
wait. [SDL reports queued input bytes](https://wiki.libsdl.org/SDL3/SDL_GetAudioStreamQueued).
The [audio backend](../../src/platform/sdl3/sdl3_audio.cpp) converts those to
sample frames and queries the [opened device](https://wiki.libsdl.org/SDL3/SDL_GetAudioDeviceFormat).
A real device may change the [requested buffer size](https://wiki.libsdl.org/SDL3/SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES)
or sample rate.

## Headless experiment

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

### Reproduce

From the repository root with a release build configured with SDL3 and tests
enabled, substitute your build directory below. The probe is an optional
Ninja target. It generates and removes its own ROM and takes about two minutes
for six runs.

```sh
ninja -C buildDir-release-gui tests/probe-input-lag
probe=buildDir-release-gui/tests/probe-input-lag
"$probe" 96000 2048 && "$probe" 48000 2048 && "$probe" 48000 512 &&
"$probe" 48000 512 && "$probe" 48000 2048 && "$probe" 96000 2048
```

## How to isolate lag during play

- **Check the game first.** In NodalKit pause, hold a direction in a repeatable
  scene and choose **Emulation → Step Frame** until movement appears. Compare
  with the same scene without the input. If movement starts on step three,
  two extra emulated frames elapsed for that action. This follows
  [Libretro's frame-step method](https://docs.libretro.com/guides/runahead/).
  Run-ahead would require extra emulation and reliable state restoration. It
  addresses game delay and would have no extra frame to remove in the probe.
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
