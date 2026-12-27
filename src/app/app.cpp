#include "app/app.hpp"

#include <chrono>
#include <thread>

#include "app/frame_pacer.hpp"

namespace mapperbus::app {

App::App(std::unique_ptr<platform::VideoBackend> video,
         std::unique_ptr<platform::AudioBackend> audio,
         std::unique_ptr<platform::InputBackend> input,
         const core::AudioSettings& audio_settings)
    : session_(std::move(video), std::move(audio), std::move(input), audio_settings) {}

App::~App() = default;

core::Result<void> App::initialize(const std::string& rom_path,
                                   std::string_view member,
                                   const std::string& dcs_option_path,
                                   const CartridgeLaunchOptions& cartridge_options) {
    auto result = session_.initialize();
    if (!result) {
        return result;
    }

    return session_.open_rom(rom_path, member, dcs_option_path, {}, cartridge_options);
}

void App::run(const std::function<void(EmulationSession&)>& after_tick) {
    FramePacer pacer;
    while (session_.running()) {
        const auto start = FramePacer::Clock::now();
        const auto result = session_.tick();
        if (result == TickResult::Stopped)
            return;
        if (after_tick)
            after_tick(session_);
        if (!session_.running())
            return;
        switch (result) {
        case TickResult::AudioBackpressure:
        case TickResult::RewindWaiting:
        case TickResult::RewindPreview:
        case TickResult::Paused:
        case TickResult::NoCartridge:
            pacer.reset();
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            break;
        case TickResult::FrameAdvanced:
            if (session_.paused() || session_.persistence_active()) {
                pacer.reset();
                break;
            }
            std::this_thread::sleep_until(
                pacer.advance(start, session_.emulator().region(), session_.needs_audio_preroll()));
            break;
        case TickResult::Stopped:
            return;
        }
    }
}

} // namespace mapperbus::app
