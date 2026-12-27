// Standalone App::run pacing experiment. See docs/explanation/input-lag.md.
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <random>
#include <string>
#include <string_view>

#include "../tests/support/test_rom.hpp"
#include "app/app.hpp"
#include "core/mappers/mapper_registry.hpp"
#include "frontends/sdl3/sdl3_video.hpp"
#include "platform/input/null_input.hpp"
#include "platform/sdl3/sdl3_audio.hpp"
#include "platform/video/null_video.hpp"

namespace mapperbus::frontend {
struct LatencyProbe {
    static SDL_Renderer* renderer(Sdl3Video& video) {
        return video.renderer_;
    }
    static SDL_AudioStream* stream(Sdl3Audio& audio) {
        return audio.stream_;
    }
};
} // namespace mapperbus::frontend

namespace {
using namespace mapperbus;
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
constexpr std::size_t kTransitions = 160;

// The test helper sends reset and every vblank NMI to $8000. Reset the stack
// each time. The background is black when released and white while A is down.
// clang-format off
constexpr core::Byte kProgram[] = {
    0x78, 0xA2, 0xFF, 0x9A,             // SEI, LDX #$FF, TXS
    0x2C, 0x02, 0x20,                   // BIT $2002
    0xA2, 0x01, 0x8E, 0x16, 0x40,       // LDX #1, STX $4016
    0xCA, 0x8E, 0x16, 0x40,             // DEX, STX $4016
    0xA9, 0x3F, 0x8D, 0x06, 0x20,       // LDA #$3F, STA $2006
    0x8E, 0x06, 0x20,                   // STX $2006
    0xAD, 0x16, 0x40, 0x29, 0x01,       // LDA $4016, AND #1
    0xF0, 0x02, 0xA9, 0x3F, 0x49, 0x0F, // BEQ +2, LDA #$3F, EOR #$0F
    0x8D, 0x07, 0x20,                   // STA $2007
    0x8E, 0x06, 0x20, 0x8E, 0x06, 0x20, // STX $2006 twice (leave palette space)
    0xA9, 0x80, 0x8D, 0x00, 0x20,       // LDA #$80, STA $2000
    0xD0, 0xFE,                         // BNE to self until NMI
};
// clang-format on

struct Audio : frontend::Sdl3Audio {
    std::array<float, 8192> silence{};
    std::atomic<int> reads{}, shortages{};
    static void SDLCALL observe(void* data, SDL_AudioStream*, int needed, int) {
        auto& self = *static_cast<Audio*>(data);
        ++self.reads;
        if (needed > 0)
            ++self.shortages;
    }
    void queue_samples(std::span<const float> samples) override {
        Sdl3Audio::queue_samples(std::span(silence).first(samples.size()));
    }
};

struct Input : platform::NullInput {
    std::array<Clock::time_point, kTransitions> schedule{};
    Clock::time_point sampled{};
    std::size_t count = 0;

    bool windowed = false;
    bool quit = false;
    bool should_quit() const override {
        return quit;
    }
    void poll() override {
        if (windowed) {
            SDL_Event event;
            while (SDL_PollEvent(&event))
                if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED)
                    quit = true;
        }
        sampled = Clock::now();
        while (count < schedule.size() && schedule[count] <= sampled)
            ++count;
    }
    bool is_button_pressed(int player, core::Button button) const override {
        return player == 0 && button == core::Button::A && count % 2 == 1;
    }
};

struct Video : platform::NullVideo {
    explicit Video(const Input& controls) : input(controls) {}
    const Input& input;
    std::array<double, kTransitions> wait{}, total{};
    std::unique_ptr<frontend::Sdl3Video> screen;
    core::FrameBuffer marker{};
    std::array<double, kTransitions> presented{};
    bool initialize(int width, int height) override {
        if (!input.windowed)
            return true;
        screen = std::make_unique<frontend::Sdl3Video>();
        marker.pixels.fill(0xFF202020U);
        return screen->initialize(width, height);
    }
    std::size_t seen = 0;
    int frames = 0;
    bool failed = false;

    void render(const core::FrameBuffer& frame) override {
        const auto now = Clock::now();
        const auto pixel = frame.pixels[120 * core::kScreenWidth + 128];
        if (screen) {
            // Avoid flashing the full window during the physical-device test.
            for (int y = 116; y < 124; ++y)
                std::fill_n(marker.pixels.begin() + y * core::kScreenWidth + 124,
                            8,
                            pixel == 0xFFFFFEFFU ? 0xFF606060U : 0xFF202020U);
            screen->render(marker);
        }
        const auto done = Clock::now();
        ++frames;
        if (frames <= 2)
            return;
        if (input.count > seen + 1 || pixel != (input.count % 2 ? 0xFFFFFEFFU : 0xFF000000U)) {
            failed = true;
            return;
        }
        if (seen < input.count) {
            using Milliseconds = std::chrono::duration<double, std::milli>;
            wait[seen] = Milliseconds(input.sampled - input.schedule[seen]).count();
            total[seen] = Milliseconds(now - input.schedule[seen]).count();
            presented[seen] = Milliseconds(done - input.schedule[seen]).count();
            ++seen;
        }
    }
};

void report(const char* label, std::array<double, kTransitions> values) {
    std::ranges::sort(values);
    std::printf("%s (ms) p50 %.3f p95 %.3f max %.3f\n",
                label,
                values[kTransitions / 2 - 1],
                values[kTransitions * 95 / 100 - 1],
                values.back());
}
} // namespace

int main(int argc, char** argv) {
    const std::string_view mode = argc == 4 ? argv[3] : "dummy";
    if ((argc != 3 && argc != 4) ||
        (mode != "dummy" && mode != "device" && mode != "vsync" && mode != "immediate") ||
        (std::string_view(argv[1]) != "48000" && std::string_view(argv[1]) != "96000") ||
        (std::string_view(argv[2]) != "512" && std::string_view(argv[2]) != "2048")) {
        std::fprintf(
            stderr, "Usage: probe-input-lag 48000|96000 512|2048 [dummy|device|vsync|immediate]\n");
        return 2;
    }
    core::register_builtin_mappers();
    if (mode == "dummy" &&
        !SDL_SetHintWithPriority(SDL_HINT_AUDIO_DRIVER, "dummy", SDL_HINT_OVERRIDE))
        return 1;
    core::AudioSettings settings;
    settings.sample_rate = std::string_view(argv[1]) == "48000" ? 48000 : 96000;
    settings.buffer_size_samples = std::string_view(argv[2]) == "512" ? 512 : 2048;
    auto input = std::make_unique<Input>();
    input->windowed = mode == "immediate" || mode == "vsync";
    auto video = std::make_unique<Video>(*input);
    auto audio = std::make_unique<Audio>();
    auto& controls = *input;
    auto& output = *video;
    auto& device = *audio;
    app::App runner(std::move(video), std::move(audio), std::move(input), settings);
    const auto path = tests::build_ines_rom(
        "input-lag-" + std::to_string(Clock::now().time_since_epoch().count()), 0, 1, 1, kProgram);
    const auto result = runner.initialize(path.string());
    std::filesystem::remove(path);
    if (!result) {
        std::fprintf(stderr, "%s\n", result.error().c_str());
        return 1;
    }
    std::printf("%s %d Hz, %d device frames\n",
                SDL_GetCurrentAudioDriver(),
                device.actual_sample_rate(),
                device.buffer_size_frames());
    if (mode == "dummy" && (device.actual_sample_rate() != settings.sample_rate ||
                            device.buffer_size_frames() != settings.buffer_size_samples))
        return 1;
    if (output.screen) {
        const int requested = mode == "vsync" ? 1 : 0;
        auto* renderer = frontend::LatencyProbe::renderer(*output.screen);
        int actual = -1;
        if (!SDL_SetRenderVSync(renderer, requested) || !SDL_GetRenderVSync(renderer, &actual) ||
            actual != requested) {
            std::fprintf(stderr, "VSync unavailable: %s\n", SDL_GetError());
            return 1;
        }
        std::printf("Renderer %s VSync %d\n", SDL_GetRendererName(renderer), actual);
    }
    auto* stream = frontend::LatencyProbe::stream(device);
    if (!SDL_SetAudioStreamGetCallback(stream, Audio::observe, &device))
        return 1;
    bool warmed = false;

    std::mt19937 random(42);
    auto next = Clock::now() + 1s;
    for (auto& time : controls.schedule) {
        next += std::chrono::microseconds(70000 + random() % 60001);
        time = next;
    }
    runner.run([&](app::EmulationSession& session) {
        if (!warmed && Clock::now() >= controls.schedule.front()) {
            device.reads = 0;
            device.shortages = 0;
            warmed = true;
        }
        if (output.failed || output.seen == kTransitions || Clock::now() > next + 1s)
            session.request_stop();
    });
    SDL_SetAudioStreamGetCallback(stream, nullptr, nullptr);
    std::printf(
        "%d/%d audio requests short after warm-up\n", device.shortages.load(), device.reads.load());
    std::printf(
        "%zu/%zu transitions matched, %d frames\n", output.seen, kTransitions, output.frames);
    if (output.failed || output.seen != kTransitions)
        return 1;
    if (output.screen)
        report("Scheduled edge to present return", output.presented);
    report("Scheduled edge to accepted poll", output.wait);
    report("Scheduled edge to framebuffer", output.total);
    for (std::size_t i = 0; i < kTransitions; ++i)
        output.total[i] -= output.wait[i];
    report("Accepted poll to framebuffer", output.total);
}
