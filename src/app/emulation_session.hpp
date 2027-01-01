#pragma once

#include <array>
#include <deque>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "app/async_disk_save.hpp"
#include "app/live_microphone.hpp"
#include "app/rewind_history.hpp"
#include "app/rom_source.hpp"
#include "app/state_storage.hpp"
#include "app/turbo_input.hpp"
#include "core/apu/audio_settings.hpp"
#include "core/emulator.hpp"
#include "platform/audio/audio_backend.hpp"
#include "platform/input/input_backend.hpp"
#include "platform/video/upscaler.hpp"
#include "platform/video/video_backend.hpp"

namespace mapperbus::app {

struct ControllerHardwareSettings;
struct PreparedRom;
class AsyncStateIO;
class AsyncRomLoader;

enum class TickResult {
    FrameAdvanced,
    AudioBackpressure,
    Paused,
    Stopped,
    NoCartridge,
    RewindPreview,
    RewindWaiting,
};

class EmulationSession {
  public:
    EmulationSession(std::unique_ptr<platform::VideoBackend> video,
                     std::unique_ptr<platform::AudioBackend> audio,
                     std::unique_ptr<platform::InputBackend> input,
                     const core::AudioSettings& audio_settings = {},
                     AsyncDiskSave::Write disk_write = AsyncDiskSave::write_snapshot);
    ~EmulationSession();

    core::Result<void> initialize();
    core::Result<void> open_rom(const std::string& rom_path,
                                std::string_view member = {},
                                const std::string& dcs_option_path = {},
                                std::string_view board_profile = {},
                                const CartridgeLaunchOptions& cartridge_options = {});
    core::Result<void> load_rom(const std::string& rom_path);
    /// Adopt media prepared off-thread after the paused outgoing machine has been saved.
    void adopt_rom(PreparedRom media);
    core::Result<void> close_rom();
    [[nodiscard]] core::Result<std::vector<core::Byte>> disk_export_data();
    [[nodiscard]] ControllerHardwareSettings active_controller_hardware() const;
    [[nodiscard]] bool allows_legacy_state() const {
        return current_rom_member_.empty() && !emulator_->is_fds();
    }
    [[nodiscard]] std::size_t state_size_limit() const {
        return emulator_->state_size_limit();
    }
    [[nodiscard]] core::Result<void> flush_disk_changes();
    /// GUI opts in; synchronous consumers retain their existing save semantics.
    void enable_background_disk_saves() {
        background_disk_saves_ = true;
    }
    void poll_disk_saves();
    [[nodiscard]] core::Result<void> retry_disk_save();
    [[nodiscard]] bool disk_save_pending() const {
        return disk_saver_.busy();
    }
    /// Hand off a paused machine to one exclusive writer. Poll its completion
    /// before calling finish_background_persistence on the session thread.
    [[nodiscard]] core::Result<void> start_state_save(AsyncStateIO& io, std::string path);
    [[nodiscard]] core::Result<void> start_rom_save(AsyncRomLoader& loader);
    /// A successful close save freezes the game until settings have drained.
    /// The caller can then commit the close or keep the saved game open.
    [[nodiscard]] core::Result<void> start_close_save();
    [[nodiscard]] bool closing() const {
        return close_task_.busy();
    }
    [[nodiscard]] std::optional<core::Result<void>> poll_close_save();
    [[nodiscard]] bool ready_to_close() const {
        return close_saved_;
    }
    void keep_open() {
        close_saved_ = false;
    }
    [[nodiscard]] core::Result<void> commit_close();
    [[nodiscard]] bool persistence_active() const {
        return disk_saver_.handed_off() || close_saved_;
    }
    void finish_background_persistence(const core::Result<void>& result);
    [[nodiscard]] const std::string& disk_save_error() const {
        return disk_save_error_;
    }
    void set_fds_bios_path(std::string path) {
        fds_bios_path_ = std::move(path);
    }
    [[nodiscard]] core::Result<void> insert_disk_side(int side);
    [[nodiscard]] core::Result<void> eject_disk();
    [[nodiscard]] core::Result<void> set_disk_write_protected(bool protected_disk);
    [[nodiscard]] core::Result<void> export_disk(const std::string& path);

    TickResult tick(bool allow_rewind = true);
    [[nodiscard]] bool rewinding() const {
        return rewind_.browsing();
    }
    /// Text for the displayed checkpoint, empty during normal gameplay.
    [[nodiscard]] std::string_view rewind_status() const {
        if (!rewinding())
            return {};
        return rewind_.at_oldest() ? "Oldest frame · Release to play" : "Rewinding";
    }
    [[nodiscard]] const core::FrameBuffer& display_frame() const;
    TickResult step_frame();

    void reset();
    void power_cycle();
    void request_stop();
    void set_paused(bool paused);
    void set_region(core::Region region);
    void apply_controller_hardware(const ControllerHardwareSettings& settings);
    void set_controller_timing(core::ControllerTiming timing) {
        if (persistence_active())
            return;
        if (emulator_->controller_timing() != timing)
            clear_rewind();
        emulator_->set_controller_timing(timing);
    }
    void set_expansion_controllers(core::Byte ports) {
        if (persistence_active())
            return;
        if (emulator_->expansion_controllers() != ports)
            clear_rewind();
        emulator_->set_expansion_controllers(ports);
    }
    void set_controller_mode(core::ControllerMode mode) {
        if (persistence_active())
            return;
        if (emulator_->controller_mode() != mode)
            clear_rewind();
        emulator_->set_controller_mode(mode);
    }
    void set_controller_wiring(core::ControllerWiring wiring) {
        if (persistence_active())
            return;
        if (emulator_->controller_wiring() != wiring)
            clear_rewind();
        emulator_->set_controller_wiring(wiring);
        if (wiring != core::ControllerWiring::RfFamicom)
            suspend_live_microphone();
    }
    void set_microphone_backend(std::unique_ptr<platform::MicrophoneBackend> backend) {
        clear_microphone_playback();
        live_microphone_.set_backend(std::move(backend));
    }
    void configure_live_microphone(LiveMicrophoneSettings settings);
    void retry_live_microphone() {
        clear_microphone_playback();
        live_microphone_.retry();
    }
    [[nodiscard]] LiveMicrophone& live_microphone() {
        return live_microphone_;
    }
    [[nodiscard]] const LiveMicrophone& live_microphone() const {
        return live_microphone_;
    }
    void set_turbo_period(int frames) {
        turbo_input_.set_period(frames);
    }
    core::Result<void> apply_audio_settings(const core::AudioSettings& settings);
    core::Result<void> set_upscaler(std::unique_ptr<platform::Upscaler> upscaler);

    /// Forwards fullscreen/vsync toggles to the video backend.
    void toggle_fullscreen() {
        if (video_) {
            video_->toggle_fullscreen();
        }
    }
    void set_vsync(bool on) {
        if (video_) {
            video_->set_vsync(on);
        }
    }

    /// Ten content-identified state files (indices 0–9), centralized by default.
    void set_state_storage(const StateStorageSettings& settings);
    /// Installs a location already resolved/validated off-thread; performs no I/O.
    void set_prepared_state_storage(StateStorageSettings settings,
                                    std::filesystem::path directory) {
        state_storage_ = std::move(settings);
        state_directory_ = std::move(directory);
    }
    [[nodiscard]] const std::filesystem::path& state_directory() const {
        return state_directory_;
    }
    [[nodiscard]] std::string game_identity() const;
    core::Result<void> save_state(int slot = 0);
    core::Result<void> load_state(int slot = 0);
    /// Applies already-read bytes transactionally, with no filesystem access.
    core::Result<void> load_state_data(std::span<const core::Byte> data, bool allow_legacy = false);
    [[nodiscard]] std::string state_path_for_slot(int slot = 0) const;
    /// Prefer the configured directory; only a missing file falls back to the legacy sibling.
    [[nodiscard]] core::Result<std::string> state_load_path_for_slot(int slot = 0) const;

    [[nodiscard]] bool run_ahead_enabled() const {
        return prediction_ != nullptr;
    }
    [[nodiscard]] bool initialized() const {
        return initialized_;
    }
    [[nodiscard]] bool running() const {
        return running_;
    }
    [[nodiscard]] bool paused() const {
        return paused_;
    }
    [[nodiscard]] bool has_cartridge() const {
        return rom_loaded_;
    }
    [[nodiscard]] const core::AudioSettings& audio_settings() const {
        return audio_settings_;
    }
    [[nodiscard]] const std::string& current_rom_path() const {
        return current_rom_path_;
    }
    [[nodiscard]] const std::string& current_rom_member() const {
        return current_rom_member_;
    }
    [[nodiscard]] bool needs_audio_preroll() const;
    [[nodiscard]] int audio_queued_samples() const;
    [[nodiscard]] int audio_low_watermark_samples() const;
    [[nodiscard]] int audio_high_watermark_samples() const;

    /// Session-thread access only, valid until the next media change or
    /// persistence handoff. Do not retain references across either operation.
    core::Emulator& emulator() {
        return *emulator_;
    }
    const core::Emulator& emulator() const {
        return *emulator_;
    }

  private:
    template <class Start> core::Result<void> start_persistence(Start start);
    void finish_rewind();
    void clear_rewind();
    void after_state_restore();
    RewindHistory rewind_;
    void sync_input();
    enum class CartridgeKeyboard { None, Transformer, Subor, Pec, Golden };
    void configure_cartridge_keyboard();
    void sync_cartridge_keyboard();
    CartridgeKeyboard cartridge_keyboard_ = CartridgeKeyboard::None;
    void sync_transformer_keyboard();
    std::array<bool, 256> sampled_keys_{};
    std::deque<core::Byte> pending_scancodes_;
    core::Result<void> request_disk_save();
    void submit_current_frame(bool predict);
    void suspend_live_microphone();
    void clear_microphone_playback();
    [[nodiscard]] float smooth_audio_fill_ratio(float fill_ratio);
    void reset_audio_fill_ratio_history();
    [[nodiscard]] int max_queued_samples() const;
    /// After the audio backend opens, align the APU's sample rate with the
    /// device's actual rate (which may differ from the configured rate when the
    /// platform audio server silently resamples). Updates audio_settings_ and
    /// re-applies settings to the emulator so the DRC watermark/cap and the APU
    /// output rate match the real device.
    void reconcile_audio_sample_rate();
    [[nodiscard]] core::Result<void> initialize_audio_backend();
    core::Result<void> reinitialize_audio_backend();
    core::Result<void> reinitialize_video_backend();

    core::AudioSettings audio_settings_;
    std::shared_ptr<core::Emulator> emulator_;
    std::unique_ptr<core::Emulator> prediction_;
    bool showing_prediction_ = false;
    bool waiting_for_picture_ = false;
    std::unique_ptr<platform::VideoBackend> video_;
    std::unique_ptr<platform::AudioBackend> audio_;
    std::unique_ptr<platform::InputBackend> input_;
    TurboInput turbo_input_;
    LiveMicrophone live_microphone_;
    bool initialized_ = false;
    bool running_ = false;
    bool paused_ = false;
    bool rom_loaded_ = false;
    std::string current_rom_path_;
    std::string current_rom_member_;
    std::string fds_bios_path_;
    std::string disk_save_error_;
    AsyncDiskSave disk_saver_;
    BackgroundTask<void> close_task_;
    bool close_saved_ = false;
    bool background_disk_saves_ = false;
    int disk_save_frames_ = 0;
    StateStorageSettings state_storage_;
    std::filesystem::path state_directory_;
    std::vector<float> audio_staging_;
    std::array<float, 16> audio_fill_ratio_history_{};
    std::size_t audio_fill_ratio_index_ = 0;
    std::size_t audio_fill_ratio_count_ = 0;
    float audio_fill_ratio_sum_ = 0.0f;
};

} // namespace mapperbus::app
