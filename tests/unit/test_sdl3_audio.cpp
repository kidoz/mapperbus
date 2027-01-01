#include <catch2/catch_test_macros.hpp>
#include <memory>

#include "app/emulation_session.hpp"
#include "platform/input/null_input.hpp"
#include "platform/sdl3/sdl3_audio.hpp"
#include "platform/video/null_video.hpp"

namespace mapperbus::frontend {
struct LatencyProbe {
    static SDL_AudioStream* stream(Sdl3Audio& backend) {
        return backend.stream_;
    }
};

TEST_CASE("Producer and SDL input agree across device negotiation", "[sdl3][audio][transition]") {
    Sdl3Audio anchor;
    REQUIRE(anchor.initialize(48000, 512, 2));
    auto audio = std::make_unique<Sdl3Audio>();
    auto* device = audio.get();
    app::EmulationSession session(std::make_unique<platform::NullVideo>(),
                                  std::move(audio),
                                  std::make_unique<platform::NullInput>());
    REQUIRE(session.initialize());
    const auto check_formats = [&] {
        SDL_AudioSpec input{}, output{};
        auto* stream = LatencyProbe::stream(*device);
        REQUIRE(SDL_GetAudioStreamFormat(stream, &input, &output));
        CHECK(input.freq == session.emulator().audio_settings().sample_rate);
        CHECK(input.freq == output.freq);
        CHECK(input.channels == 1);
        CHECK(input.format == SDL_AUDIO_F32);
        CHECK(SDL_AudioStreamDevicePaused(stream) == session.paused());
    };
    check_formats();
    session.set_paused(true);
    auto settings = session.audio_settings();
    settings.sample_rate = 44100;
    REQUIRE(session.apply_audio_settings(settings));
    check_formats();
}
} // namespace mapperbus::frontend
