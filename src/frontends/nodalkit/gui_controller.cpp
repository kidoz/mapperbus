#include "frontends/nodalkit/gui_controller.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <functional>
#include <nk/widgets/spinner.h>

#if __has_include(<nk/actions/shortcut_registry.h>)
#include <nk/actions/shortcut_registry.h>
#define MAPPERBUS_HAVE_NODALKIT_SHORTCUTS 1
#endif
#include <nk/controllers/event_controller.h>
#include <nk/platform/drag_drop.h>
#include <nk/widgets/headerbar.h>
#include <nk/widgets/label.h>
#include <nk/widgets/preferences.h>
#include <nk/widgets/scroll_area.h>
#include <nk/widgets/slider.h>
#include <nk/widgets/switch_widget.h>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "app/rom_source.hpp"
#include "core/binary_file.hpp"
#include "core/logger.hpp"
#include "core/mappers/mapper_registry.hpp"
#include "frontends/nodalkit/gui_close_policy.hpp"
#include "frontends/nodalkit/gui_presentation.hpp"
#include "frontends/nodalkit/rom_load_error_dialog.hpp"
#include "platform/audio/null_audio.hpp"
#include "platform/input/null_input.hpp"
#include "platform/video/fsr1.hpp"
#include "platform/video/null_video.hpp"
#include "platform/video/xbrz.hpp"
#if defined(MAPPERBUS_HAVE_SDL3_AUDIO)
#include "platform/sdl3/sdl3_microphone.hpp"
#endif

#ifndef MAPPERBUS_VERSION
#define MAPPERBUS_VERSION "dev"
#endif

namespace mapperbus::frontend {
namespace {

bool local_time(std::time_t value, std::tm& out) {
#if defined(_WIN32)
    return localtime_s(&out, &value) == 0;
#else
    return localtime_r(&value, &out) != nullptr;
#endif
}

// NodalKit 0.2.0 lacks the dismissal signal proposed in NK-03. Connect it
// when available without requiring a locally patched toolkit checkout.
template <typename Menu> void connect_menu_dismissed(Menu& menu, std::function<void()> callback) {
    if constexpr (requires { menu.on_dismissed(); }) {
        (void)menu.on_dismissed().connect(std::move(callback));
    }
}

nk::NativeMenuShortcut command_shortcut(nk::KeyCode key) {
    // macOS menus use Command. Other desktops spell the same chords with Ctrl.
#if defined(__APPLE__)
    const auto modifier = nk::NativeMenuModifier::Super;
#else
    const auto modifier = nk::NativeMenuModifier::Ctrl;
#endif
    return nk::NativeMenuShortcut{
        .key = key,
        .modifiers = modifier,
    };
}

std::vector<nk::NativeMenu> build_native_menus(std::string_view app_name,
                                               int active_slot,
                                               bool cartridge_keyboard) {
    const auto session_shortcut =
        [cartridge_keyboard](nk::KeyCode key) -> std::optional<nk::NativeMenuShortcut> {
        if (cartridge_keyboard)
            return std::nullopt;
        return nk::NativeMenuShortcut{.key = key};
    };
    std::vector<nk::NativeMenuItem> slots;
    slots.reserve(app::kSaveStateSlotCount + 3);
    for (int slot = 0; slot < app::kSaveStateSlotCount; ++slot) {
        slots.push_back(nk::NativeMenuItem::action("Slot " + std::to_string(slot + 1) +
                                                       (slot == active_slot ? " (selected)" : ""),
                                                   "emu.slot-" + std::to_string(slot)));
    }
    slots.push_back(nk::NativeMenuItem::make_separator());
    slots.push_back(nk::NativeMenuItem::action("Choose State Slot…", "emu.choose-slot"));
    slots.push_back(nk::NativeMenuItem::action("Open States Folder", "emu.open-states-folder"));
    const std::string resolved_app_name = app_name.empty() ? "mapperbus" : std::string(app_name);
    return {
        {resolved_app_name,
         {
             nk::NativeMenuItem::action("About " + resolved_app_name, "help.about"),
             nk::NativeMenuItem::make_separator(),
#if defined(__APPLE__)
             nk::NativeMenuItem::action(
                 "Settings…", "settings.open", command_shortcut(nk::KeyCode::Comma)),
             nk::NativeMenuItem::make_separator(),
#endif
             nk::NativeMenuItem::action(
                 "Quit " + resolved_app_name, "file.quit", command_shortcut(nk::KeyCode::Q)),
         }},
        {"File",
         {
             nk::NativeMenuItem::action("Open ROM…", "file.open", command_shortcut(nk::KeyCode::O)),
             nk::NativeMenuItem::action("Close ROM", "file.close"),
         }},
        {"Emulation",
         {
             nk::NativeMenuItem::action(
                 "Pause or Resume", "emu.pause", session_shortcut(nk::KeyCode::P)),
             nk::NativeMenuItem::action("Reset", "emu.reset", session_shortcut(nk::KeyCode::R)),
             nk::NativeMenuItem::make_separator(),
             nk::NativeMenuItem::action("Save State — Slot " + std::to_string(active_slot + 1),
                                        "emu.save-state",
                                        session_shortcut(nk::KeyCode::F5)),
             nk::NativeMenuItem::action("Load State — Slot " + std::to_string(active_slot + 1),
                                        "emu.load-state",
                                        session_shortcut(nk::KeyCode::F7)),
             nk::NativeMenuItem::submenu("State Slot", std::move(slots)),
             nk::NativeMenuItem::make_separator(),
             nk::NativeMenuItem::action("Step Frame", "emu.step"),
             nk::NativeMenuItem::action("Power Cycle", "emu.power"),
             nk::NativeMenuItem::make_separator(),
             nk::NativeMenuItem::action("Disk Controls…", "fds.controls"),
             nk::NativeMenuItem::action(
                 "Next Disk Side", "fds.next", session_shortcut(nk::KeyCode::F6)),
             nk::NativeMenuItem::action("Eject or Insert Disk", "fds.eject"),
             nk::NativeMenuItem::action(
                 "Toggle Disk Write Protection", "fds.protect", session_shortcut(nk::KeyCode::F8)),
         }},
#if !defined(__APPLE__)
        {"Settings",
         {
             nk::NativeMenuItem::action(
                 "Settings…", "settings.open", command_shortcut(nk::KeyCode::Comma)),
         }},
#endif
        {"Help",
         {
             nk::NativeMenuItem::action("About " + resolved_app_name, "help.about"),
         }},
    };
}

std::string renderer_backend_label(nk::RendererBackend backend) {
    switch (backend) {
    case nk::RendererBackend::D3D11:
        return "Direct3D 11";
    case nk::RendererBackend::D3D12:
        return "Direct3D 12";
    case nk::RendererBackend::Metal:
        return "Metal";
    case nk::RendererBackend::OpenGL:
        return "OpenGL";
    case nk::RendererBackend::Vulkan:
        return "Vulkan";
    case nk::RendererBackend::Software:
    default:
        return "Software";
    }
}

std::string recent_media_type(const std::filesystem::path& path) {
    std::string ext = path.extension().string();
    for (auto& c : ext) {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    if (ext == ".NES") {
        return "NES";
    }
    if (ext == ".FDS") {
        return "Famicom Disk System";
    }
    return ext.empty() ? "ROM" : ext.substr(1);
}

std::string recent_opened_date(std::int64_t unix_seconds) {
    const auto opened = static_cast<std::time_t>(unix_seconds);
    std::tm opened_local{};
    if (!local_time(opened, opened_local)) {
        return "earlier";
    }

    const auto now = std::time(nullptr);
    std::tm today{};
    if (!local_time(now, today)) {
        return "earlier";
    }
    if (opened_local.tm_year == today.tm_year && opened_local.tm_yday == today.tm_yday) {
        return "today";
    }

    std::tm yesterday = today;
    yesterday.tm_mday -= 1;
    if (std::mktime(&yesterday) != static_cast<std::time_t>(-1) &&
        opened_local.tm_year == yesterday.tm_year && opened_local.tm_yday == yesterday.tm_yday) {
        return "yesterday";
    }

    static constexpr std::array<const char*, 12> kMonths = {
        "Jan",
        "Feb",
        "Mar",
        "Apr",
        "May",
        "Jun",
        "Jul",
        "Aug",
        "Sep",
        "Oct",
        "Nov",
        "Dec",
    };
    const int month = std::clamp(opened_local.tm_mon, 0, 11);
    char buffer[24] = {};
    std::snprintf(buffer,
                  sizeof(buffer),
                  "%d %s %04d",
                  opened_local.tm_mday,
                  kMonths[static_cast<std::size_t>(month)],
                  opened_local.tm_year + 1900);
    return buffer;
}

std::string nominal_fps_label(core::Region region) {
    // The number is the region's fixed frame rate, not a measured pace.
    switch (region) {
    case core::Region::PAL:
        return "Target 50.01 FPS";
    case core::Region::Dendy:
        return "Target 50.01 FPS";
    case core::Region::Multi:
    case core::Region::NTSC:
    default:
        return "Target 60.10 FPS";
    }
}

bool is_rom_path(const std::filesystem::path& path) {
    auto extension = path.extension().string();
    for (auto& character : extension) {
        character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
    }
    return extension == ".nes" || extension == ".fds" || app::is_rom_archive(path);
}

std::string menu_label(std::string_view name, std::string_view shortcut) {
    if (shortcut.empty()) {
        return std::string(name);
    }
    return std::string(name) + " (" + std::string(shortcut) + ")";
}

core::Region region_for_preference(app::RegionPreference preference, core::Region detected) {
    switch (preference) {
    case app::RegionPreference::Ntsc:
        return core::Region::NTSC;
    case app::RegionPreference::Pal:
        return core::Region::PAL;
    case app::RegionPreference::Dendy:
        return core::Region::Dendy;
    case app::RegionPreference::Automatic:
        break;
    }
    return detected;
}

std::string mapper_detail(std::optional<std::uint16_t> mapper_number) {
    if (!mapper_number.has_value()) {
        return "No ROM";
    }

    std::string_view name;
    switch (*mapper_number) {
    case 0:
        name = "NROM";
        break;
    case 1:
        name = "MMC1";
        break;
    case 2:
        name = "UxROM";
        break;
    case 3:
        name = "CNROM";
        break;
    case 4:
        name = "MMC3";
        break;
    case 5:
        name = "MMC5";
        break;
    case 7:
        name = "AxROM";
        break;
    case 9:
        name = "MMC2";
        break;
    case 11:
        name = "Color Dreams";
        break;
    case 19:
        name = "Namco 163";
        break;
    case 24:
    case 26:
        name = "VRC6";
        break;
    case 69:
        name = "Sunsoft 5B";
        break;
    case 85:
        name = "VRC7";
        break;
    default:
        break;
    }

    auto detail = "Mapper " + std::to_string(*mapper_number);
    if (!name.empty()) {
        detail += " · ";
        detail += name;
    }
    return detail;
}

} // namespace

MapperBusGuiController::MapperBusGuiController(
    nk::Application& app,
    nk::Window& window,
    app::AsyncDiskExport::Write disk_export_write,
    app::AsyncConfigurationSave::Write configuration_write,
    app::AsyncConfigurationLoad::Read configuration_read,
    app::AsyncRomLoader::CancellablePrepare rom_prepare,
    app::FdsBiosRead bios_read)
    : MapperBusGuiController(GuiHost(app),
                             window,
                             std::move(disk_export_write),
                             std::move(configuration_write),
                             std::move(configuration_read),
                             std::move(rom_prepare),
                             std::move(bios_read)) {}

MapperBusGuiController::MapperBusGuiController(
    GuiHost host,
    nk::Window& window,
    app::AsyncDiskExport::Write disk_export_write,
    app::AsyncConfigurationSave::Write configuration_write,
    app::AsyncConfigurationLoad::Read configuration_read,
    app::AsyncRomLoader::CancellablePrepare rom_prepare,
    app::FdsBiosRead bios_read)
    : app_(std::move(host)), window_(window), configuration_loader_(std::move(configuration_read)),
      configuration_saver_(app::mapperbus_configuration_path(), std::move(configuration_write)),
      rom_loader_(std::move(rom_prepare)), bios_validation_(bios_read),
      settings_bios_validation_(std::move(bios_read)), disk_export_(std::move(disk_export_write)) {
    // Loading has no live host devices or media. Install configured backends
    // only after the owned settings result is adopted on the UI thread.
    session_ = std::make_unique<app::EmulationSession>(std::make_unique<platform::NullVideo>(),
                                                       std::make_unique<platform::NullAudio>(),
                                                       std::make_unique<platform::NullInput>());
    actions_ = std::make_unique<app::SessionActions>(*session_);

    build_ui();
    wire_ui();
    start_configuration_load();

    last_tick_time_ = std::chrono::steady_clock::now();
    tick_handle_ = app_.event_loop().set_interval(std::chrono::milliseconds(1), [this] {
        if (!startup_ready_) {
            poll_configuration_load();
            return;
        }
        poll_rom_load();
        poll_recovery_bios();
        poll_settings_bios();
        poll_state_operation();
        poll_disk_export();
        if (!machine_worker_active())
            poll_configuration_saves();
        poll_session_close();
        if (!machine_worker_active()) {
            session_->poll_disk_saves();
            const auto& error = session_->disk_save_error();
            if (error != announced_disk_save_error_) {
                announced_disk_save_error_ = error;
                if (!error.empty())
                    set_message("Failed to save disk progress: " + error +
                                ". Open Disk Controls to retry.");
            }
        }
        if (close_intent_ || loading_request_ || pending_state_operation_) {
            last_tick_time_ = std::chrono::steady_clock::now();
            frame_accumulator_ = std::chrono::nanoseconds{0};
            return;
        }
        poll_state_storage();
        poll_gamepad_assignment();
        const auto now = std::chrono::steady_clock::now();
        auto elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(now - last_tick_time_);
        last_tick_time_ = now;

        const auto snapshot = actions_->snapshot();
        input_backend_->set_controller_layout(snapshot.controller_mode,
                                              snapshot.expansion_controllers);
        if ((!snapshot.has_cartridge || snapshot.paused) && now >= next_gamepad_poll_) {
            next_gamepad_poll_ = now + std::chrono::milliseconds(16);
            if (input_backend_->update_gamepads())
                refresh_ui();
        }
        poll_pending_rebind();
        update_input_test_status();
        update_input_monitor();

        const auto target_frame_duration =
            std::chrono::nanoseconds(core::timing_for_region(snapshot.region).frame_duration_ns());
        const auto max_accumulated = target_frame_duration * 4;
        if (elapsed > max_accumulated) {
            elapsed = max_accumulated;
        }
        frame_accumulator_ = std::min(frame_accumulator_ + elapsed, max_accumulated);

        if (!snapshot.has_cartridge) {
            frame_accumulator_ = std::chrono::nanoseconds{0};
            return;
        }

        const auto needs_audio_preroll = [this, &snapshot]() {
            return snapshot.running && !snapshot.paused && !session_->rewinding() &&
                   audio_backend_->uses_realtime_output() &&
                   actions_->audio_queued_samples() < actions_->audio_low_watermark_samples();
        };

        int steps = 0;
        bool preview_changed = false;
        bool state_changed = false;
        while ((frame_accumulator_ >= target_frame_duration || needs_audio_preroll()) &&
               steps < 4) {
            const auto result =
                actions_->tick(window_.is_focused() &&
                               nk::has_flag(preview_->state_flags(), nk::StateFlags::Focused) &&
                               !modal_dialog_presented());
            if (result == app::TickResult::FrameAdvanced ||
                result == app::TickResult::RewindPreview) {
                preview_changed = true;
                state_changed = true;
            }

            if (result == app::TickResult::Paused || result == app::TickResult::NoCartridge) {
                state_changed = true;
            }

            if (result == app::TickResult::AudioBackpressure) {
                frame_accumulator_ = std::min(frame_accumulator_, target_frame_duration);
                break;
            }
            if (result == app::TickResult::Stopped) {
                frame_accumulator_ = std::chrono::nanoseconds{0};
                break;
            }

            // Audio preroll can advance frames ahead of the wall clock. Do not
            // carry negative debt into frame_accumulator_, or wall-clock pacing
            // stalls until the queue drains back down to the low watermark.
            frame_accumulator_ =
                std::max(frame_accumulator_ - target_frame_duration, std::chrono::nanoseconds{0});
            ++steps;
        }
        // Catch-up/preroll may advance several frames before the event loop
        // can paint. Scale and upload only the final frame that can be shown.
        if (preview_changed) {
            refresh_preview();
        }
        if (state_changed) {
            refresh_ui();
        }
    });
}

void MapperBusGuiController::start_configuration_load() {
    if (startup_ready_ || startup_loading_ || close_authorized_)
        return;
    const auto primary = app::mapperbus_configuration_path();
    startup_error_.clear();
    if (auto started = configuration_loader_.start({primary, primary.parent_path() / "config.ini"});
        !started) {
        startup_error_ = started.error();
    } else {
        startup_loading_ = true;
    }
    show_startup_view();
}

void MapperBusGuiController::poll_configuration_load() {
    auto loaded = configuration_loader_.poll();
    if (!loaded)
        return;
    startup_loading_ = false;
    if (!*loaded) {
        startup_error_ = loaded->error();
        show_startup_view();
        return;
    }
    finish_startup(std::move(**loaded), true);
}

void MapperBusGuiController::show_startup_view() {
    auto content = Box::vertical(14.0F);
    content->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    content->set_vertical_size_policy(nk::SizePolicy::Expanding);
    auto top = Spacer::create();
    top->set_vertical_size_policy(nk::SizePolicy::Expanding);
    top->set_vertical_stretch(1);
    content->append(top);
    auto column = Box::vertical(14.0F);
    std::shared_ptr<nk::Button> initial_focus;
    if (startup_error_.empty()) {
        auto spinner = nk::Spinner::create();
        spinner->set_spinning(true);
        column->append(spinner);
        auto title = nk::Label::create("Loading settings…");
        title->add_style_class("heading");
        column->append(title);
        auto explanation = nk::Label::create(
            initial_rom_request_ ? "Your game will open when settings are ready."
                                 : "Please wait while your saved preferences are loaded.");
        explanation->add_style_class("muted");
        explanation->set_wrapping(true);
        column->append(explanation);
    } else {
        auto title = nk::Label::create("Could Not Load Settings");
        title->add_style_class("heading");
        column->append(title);
        auto error = nk::Label::create(startup_error_);
        error->set_wrapping(true);
        column->append(error);
        auto help = nk::Label::create("Retry, or continue with defaults without saving settings "
                                      "for this session. Your saved settings will be preserved.");
        help->set_wrapping(true);
        column->append(help);
        auto retry = nk::Button::create("Retry");
        initial_focus = retry;
        (void)retry->on_clicked().connect([this] {
            app_.event_loop().post([this] { start_configuration_load(); },
                                   "mapperbus.startup-retry");
        });
        column->append(retry);
        auto defaults = nk::Button::create("Continue Without Saving");
        (void)defaults->on_clicked().connect([this] {
            app_.event_loop().post([this] { finish_startup({}, false); },
                                   "mapperbus.startup-defaults");
        });
        column->append(defaults);
    }
    auto quit = nk::Button::create("Quit");
    (void)quit->on_clicked().connect([this] {
        app_.event_loop().post([this] { request_session_close(true); }, "mapperbus.startup-quit");
    });
    column->append(quit);
    auto row = Box::horizontal(0.0F);
    row->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    row->append(Spacer::create());
    row->append(FixedWidthSlot::create(480.0F, column));
    row->append(Spacer::create());
    content->append(row);
    auto bottom = Spacer::create();
    bottom->set_vertical_size_policy(nk::SizePolicy::Expanding);
    bottom->set_vertical_stretch(1);
    content->append(bottom);
    main_slot_->set_child(content);
    status_bar_->set_segments(
        {startup_error_.empty() ? "Loading settings…" : "Settings unavailable"});
    update_native_toolbar();
    (initial_focus ? initial_focus : quit)->grab_focus();
}

void MapperBusGuiController::finish_startup(app::LoadedConfiguration loaded, bool allow_saving) {
    if (startup_ready_ || close_authorized_)
        return;
    (void)configuration_loader_.cancel();
    startup_loading_ = false;
    configuration_ = std::move(loaded.configuration);
    configuration_saves_enabled_ = allow_saving;
    settings_page_ = static_cast<SettingsPage>(configuration_.frontend.settings_page_index);
    preview_scale_option_ = preview_scale_for_index(configuration_.frontend.preview_scale_index);
    picture_fit_option_ = picture_fit_for_index(configuration_.frontend.picture_fit_index);
    auto theme_selection = app_.theme_selection();
    theme_selection.density = density_for_index(configuration_.frontend.ui_density_index);
    app_.set_theme_selection(theme_selection);
    style_welcome_button(app_);
    const bool replaced_reserved_binding = configure_session();
    preview_upscaler_.reset();
    if (preview_scale_option_ == PreviewScaleOption::Xbrz2x)
        preview_upscaler_ = std::make_unique<platform::XbrzUpscaler>(2);
    else if (preview_scale_option_ == PreviewScaleOption::Fsr2x)
        preview_upscaler_ = std::make_unique<platform::Fsr1Upscaler>(2);
    preview_->set_integer_scaling(preview_scale_option_ == PreviewScaleOption::PixelPerfect);
    preview_->set_picture_fit(picture_fit_option_);
    startup_ready_ = true;
    header_open_button_->set_sensitive(true);
    refresh_welcome_view();
    clear_preview();
    refresh_ui();
    refresh_configuration_save_status();
    if (replaced_reserved_binding)
        save_configuration_state();
    if (!allow_saving)
        set_message("Using defaults. Settings changes will not be saved in this session.");
    else if (loaded.missing)
        set_message("No saved settings found. Using defaults.");
    focus_game_surface();
    if (auto request = std::exchange(initial_rom_request_, {}))
        attempt_open(std::move(request->path),
                     std::move(request->member),
                     std::move(request->dcs_option_path),
                     std::move(request->cartridge_options));
}

bool MapperBusGuiController::configure_session() {
    actions_.reset();
    session_.reset();
    auto audio = std::make_unique<GuiAudioBackend>();
    audio_backend_ = audio.get();
    audio_backend_->set_muted(configuration_.frontend.audio_muted);
    audio_backend_->set_volume(static_cast<float>(configuration_.frontend.audio_volume_percent) /
                               100.0F);

    auto input =
        std::make_unique<NodalKitInput>(window_,
                                        std::array{configuration_.input.gamepad_profile(0),
                                                   configuration_.input.gamepad_profile(1),
                                                   configuration_.input.gamepad_profile(2),
                                                   configuration_.input.gamepad_profile(3),
                                                   configuration_.input.gamepad_profile(4),
                                                   configuration_.input.gamepad_profile(5)});
    input_backend_ = input.get();
    const app::MapperBusInputConfiguration default_input;
    bool replaced_reserved_binding = false;
    for (int player = 0; player < platform::kInputProfileCount; ++player) {
        auto& bindings = configuration_.input.keyboard_profile(player);
        const auto& defaults = default_input.keyboard_profile(player);
        for (const auto button : kBindingOrder) {
            const auto index = platform::button_index(button);
            auto key = static_cast<nk::KeyCode>(bindings[index]);
            if (NodalKitInput::is_reserved_game_key(key)) {
                key = static_cast<nk::KeyCode>(defaults[index]);
                bindings[index] = static_cast<int>(key);
                replaced_reserved_binding = true;
            }
            input_backend_->player_input(player).set_binding(button, key);
        }
    }

    session_ = std::make_unique<app::EmulationSession>(std::make_unique<platform::NullVideo>(),
                                                       std::move(audio),
                                                       std::move(input),
                                                       configuration_.audio);
    session_->enable_background_disk_saves();
    actions_ = std::make_unique<app::SessionActions>(*session_);
    session_->set_turbo_period(configuration_.input.turbo_period_frames);
    session_->set_state_storage(configuration_.save_states);
    session_->set_fds_bios_path(configuration_.fds_bios_path);
    session_->set_controller_timing(configuration_.input.controller_timing);
    session_->set_controller_wiring(configuration_.input.controller_wiring);
    session_->set_expansion_controllers(configuration_.input.expansion_controllers);
    session_->set_controller_mode(configuration_.input.controller_mode);
#if defined(MAPPERBUS_HAVE_SDL3_AUDIO)
    session_->set_microphone_backend(std::make_unique<Sdl3Microphone>());
#endif
    session_->configure_live_microphone(configuration_.microphone);
    return replaced_reserved_binding;
}

void MapperBusGuiController::open_initial_rom(std::string_view rom_path,
                                              std::string_view dcs_option_path,
                                              app::CartridgeLaunchOptions cartridge_options) {
    if (!rom_path.empty()) {
        attempt_open(
            std::string(rom_path), {}, std::string(dcs_option_path), std::move(cartridge_options));
    }
}

void MapperBusGuiController::build_ui() {
    root_ = Box::vertical(0.0F);
    root_->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    root_->set_vertical_size_policy(nk::SizePolicy::Expanding);
    root_->set_vertical_stretch(1);

    // Client-side headerbar: GNOME-native titlebar with window controls.
    // Unified style makes the Wayland surface negotiate CSD and reserve the
    // top inset the headerbar paints into.
    headerbar_ = nk::Headerbar::create("MapperBus");
    headerbar_->set_centering_policy(nk::HeaderbarCenteringPolicy::Strict);
    headerbar_->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    window_.set_titlebar_style(nk::TitlebarStyle::Unified);

    // GNOME-style headerbar: keep the primary Open action visible and collect
    // secondary commands in one compact menu instead of duplicating them in an
    // in-window menu bar.
    auto open_button = nk::Button::create("Open…");
    header_open_button_ = open_button;
    open_button->set_sensitive(startup_ready_);
    open_button->add_style_class("flat");
    (void)open_button->on_clicked().connect([this] { browse_for_rom(); });
    headerbar_->add_leading(open_button);

    pause_button_ = SessionIconButton::create(SessionIcon::Pause, "Pause");
    pause_button_->set_visible(false);
    (void)pause_button_->on_clicked().connect([this] { toggle_pause(); });

    fullscreen_button_ = SessionIconButton::create(SessionIcon::Fullscreen, "Fullscreen");
    fullscreen_button_->set_visible(false);
    (void)fullscreen_button_->on_clicked().connect([this] { toggle_fullscreen(); });

    auto session_actions = Box::horizontal(4.0F);
    session_actions->append(pause_button_);
    session_actions->append(fullscreen_button_);
    headerbar_->add_trailing(session_actions);

    if (!app_.supports_native_app_menu()) {
        header_menu_button_ = nk::Button::create("☰");
        header_menu_button_->add_style_class("flat");
        header_menu_button_->add_style_class("primary-menu-button");
        header_menu_button_->ensure_accessible().set_name("Main menu");
        header_menu_button_->ensure_accessible().set_description("Open the application menu");
        headerbar_->add_trailing(FixedWidthSlot::create(40.0F, header_menu_button_));

        header_menu_ = nk::ContextMenu::create();
        header_menu_->ensure_accessible().set_name("Application menu");
    }

    if (app_.system_preferences().platform_family == nk::PlatformFamily::MacOS) {
        // Headerbar is client-side chrome and collapses under AppKit. Keep
        // its invisible controls out of the macOS focus/accessibility tree.
        headerbar_->set_visible(false);
    } else {
        root_->append(headerbar_);
    }

    update_native_menu();

    preview_ = PreviewCanvas::create();
    preview_->set_scale_mode(nk::ScaleMode::NearestNeighbor);
    preview_->set_focusable(true);
    preview_->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    preview_->set_vertical_size_policy(nk::SizePolicy::Expanding);
    preview_->set_horizontal_stretch(1);
    preview_->set_vertical_stretch(1);
    preview_->set_display_scale(window_.scale_factor());
    (void)window_.on_scale_factor_changed().connect(
        [this](float scale) { preview_->set_display_scale(scale); });
    preview_->set_integer_scaling(preview_scale_option_ == PreviewScaleOption::PixelPerfect);
    preview_->set_picture_fit(picture_fit_option_);

    welcome_view_ = build_welcome_view();
    main_slot_ = ContentSlot::create();
    main_slot_->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    main_slot_->set_vertical_size_policy(nk::SizePolicy::Expanding);
    main_slot_->set_horizontal_stretch(1);
    main_slot_->set_vertical_stretch(1);
    main_slot_->set_child(welcome_view_);

    toast_overlay_ = nk::ToastOverlay::create();
    toast_overlay_->set_child(main_slot_);
    toast_overlay_->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    toast_overlay_->set_vertical_size_policy(nk::SizePolicy::Expanding);
    toast_overlay_->set_horizontal_stretch(1);
    toast_overlay_->set_vertical_stretch(1);

    status_bar_ = nk::StatusBar::create();
    status_bar_->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    status_bar_->set_segments({"Ready"});
    if constexpr (requires { status_bar_->set_trailing(std::string{}); }) {
        status_bar_->set_trailing("");
    }

    root_->append(toast_overlay_);
    root_->append(status_bar_);
    if (header_menu_) {
        root_->append(header_menu_);
    }

    // F11 as a declared shortcut when the toolkit provides the registry;
    // the key-controller fallback keeps older NodalKit revisions working.
#if defined(MAPPERBUS_HAVE_NODALKIT_SHORTCUTS)
    auto& shortcuts = window_.shortcuts();
    shortcuts.add_action("win.toggle-fullscreen", [this] {
        if (!cartridge_keyboard_active())
            toggle_fullscreen();
    });
    shortcuts.add_shortcut({nk::Shortcut{static_cast<int>(nk::KeyCode::F11), nk::Modifiers::None},
                            "win.toggle-fullscreen"});

    // Session hotkeys match the SDL frontend: F5/F7 for the selected slot, Shift+F5
    // and Shift+F7 for slot 2. P, R, and F11 stay with the game commands.
    // They stay inert while a modal sheet is presented — most importantly
    // the rebind sheet, which captures keys and must not also pause or reset.
    const auto bind_session_key =
        [this, &shortcuts](nk::KeyCode key, nk::Modifiers modifiers, std::string_view action) {
            shortcuts.add_action(std::string(action), [this, modifiers, a = std::string(action)] {
                if (cartridge_keyboard_active() &&
                    (modifiers == nk::Modifiers::None || modifiers == nk::Modifiers::Shift))
                    return;
                if (modal_dialog_presented() && a != "file.quit") {
                    return;
                }
                handle_menu_action(a);
            });
            shortcuts.add_shortcut(
                {nk::Shortcut{static_cast<int>(key), modifiers}, std::string(action)});
        };
    bind_session_key(nk::KeyCode::P, nk::Modifiers::None, "emu.pause");
    bind_session_key(nk::KeyCode::R, nk::Modifiers::None, "emu.reset");
    bind_session_key(nk::KeyCode::F5, nk::Modifiers::None, "emu.save-state");
    bind_session_key(nk::KeyCode::F7, nk::Modifiers::None, "emu.load-state");
    bind_session_key(nk::KeyCode::F6, nk::Modifiers::None, "fds.next");
    bind_session_key(nk::KeyCode::F6, nk::Modifiers::Shift, "fds.eject");
    bind_session_key(nk::KeyCode::F8, nk::Modifiers::None, "fds.protect");
    bind_session_key(nk::KeyCode::F5, nk::Modifiers::Shift, "emu.save-state-1");
    bind_session_key(nk::KeyCode::F7, nk::Modifiers::Shift, "emu.load-state-1");
    // macOS menu equivalents already bind Ctrl/Command chords. Register
    // them here for desktops whose native menu does not consume the key.
#if !defined(__APPLE__)
    bind_session_key(nk::KeyCode::O, nk::Modifiers::Ctrl, "file.open");
    bind_session_key(nk::KeyCode::Q, nk::Modifiers::Ctrl, "file.quit");
    bind_session_key(nk::KeyCode::Comma, nk::Modifiers::Ctrl, "settings.open");
#endif
#else
    {
        auto root_keys = std::make_shared<nk::KeyboardController>();
        (void)root_keys->on_key_pressed().connect([this](int key_code, int modifiers) {
            const auto key = static_cast<nk::KeyCode>(key_code);
            const auto mods = static_cast<nk::Modifiers>(modifiers);
            if (modal_dialog_presented() &&
                !(key == nk::KeyCode::Q && mods == nk::Modifiers::Ctrl)) {
                return;
            }
            if (cartridge_keyboard_active() &&
                (mods == nk::Modifiers::None || mods == nk::Modifiers::Shift))
                return;
            if (key == nk::KeyCode::F11 && mods == nk::Modifiers::None) {
                toggle_fullscreen();
            } else if (key == nk::KeyCode::P && mods == nk::Modifiers::None) {
                handle_menu_action("emu.pause");
            } else if (key == nk::KeyCode::R && mods == nk::Modifiers::None) {
                handle_menu_action("emu.reset");
            } else if (key == nk::KeyCode::F6) {
                handle_menu_action(mods == nk::Modifiers::Shift ? "fds.eject" : "fds.next");
            } else if (key == nk::KeyCode::F8 && mods == nk::Modifiers::None) {
                handle_menu_action("fds.protect");
            } else if (key == nk::KeyCode::F5 && mods == nk::Modifiers::None) {
                handle_menu_action("emu.save-state");
            } else if (key == nk::KeyCode::F7 && mods == nk::Modifiers::None) {
                handle_menu_action("emu.load-state");
            } else if (key == nk::KeyCode::F5 && mods == nk::Modifiers::Shift) {
                handle_menu_action("emu.save-state-1");
            } else if (key == nk::KeyCode::F7 && mods == nk::Modifiers::Shift) {
                handle_menu_action("emu.load-state-1");
            } else if (key == nk::KeyCode::O && mods == nk::Modifiers::Ctrl) {
                handle_menu_action("file.open");
            } else if (key == nk::KeyCode::Q && mods == nk::Modifiers::Ctrl) {
                handle_menu_action("file.quit");
            } else if (key == nk::KeyCode::Comma && mods == nk::Modifiers::Ctrl) {
                handle_menu_action("settings.open");
            }
        });
        root_->add_controller(std::move(root_keys));
    }
#endif

    window_.set_child(root_);
}

void MapperBusGuiController::wire_ui() {
    (void)app_.on_system_preferences_changed().connect([this](const nk::SystemPreferences&) {
        style_welcome_button(app_);
        app_.event_loop().post([this] { refresh_settings_dialog_sections(); },
                               "mapperbus.settings-theme");
    });
    guard_async_window_close(
        window_, [this] { return close_authorized_; }, [this] { request_session_close(true); });
    (void)window_.on_close_requested().connect([this] { app_.quit(0); });
    (void)root_->on_drop().connect([this](nk::DragDropEvent& event) {
        if (event.payload == nullptr || !event.payload->has_files()) {
            return;
        }
        event.accept(nk::DragOperation::Copy);
        open_dropped_files(event.payload->files);
    });
    (void)window_.on_window_state_changed().connect([this] { update_fullscreen_chrome(); });
    (void)app_.on_native_app_menu_action().connect([this](std::string_view action) {
        // AppKit must finish dispatching before a slot change rebuilds its menu.
        app_.event_loop().post([this, action = std::string(action)] { handle_menu_action(action); },
                               "mapperbus.native-menu-action");
    });
    if (header_menu_button_ && header_menu_) {
        (void)header_menu_button_->on_clicked().connect([this] {
            if (header_menu_->is_open()) {
                header_menu_->dismiss();
                focus_game_surface();
                return;
            }
            rebuild_header_menu();
            const auto& button = header_menu_button_->allocation();
            // Labels include shortcut hints, so the menu is wider than the button.
            constexpr float menu_width = 280.0F;
            header_menu_->show_at(
                {std::max(8.0F, button.right() - menu_width), button.bottom() + 4.0F});
            header_menu_->grab_focus();
        });
        connect_menu_dismissed(*header_menu_, [this] { focus_game_surface(); });
        (void)header_menu_->on_item_activated().connect([this](int index) {
            if (index < 0 || index >= static_cast<int>(header_menu_actions_.size())) {
                return;
            }
            const auto& action = header_menu_actions_[static_cast<std::size_t>(index)];
            if (!action.empty()) {
                handle_menu_action(action);
            }
        });
    }
}

void MapperBusGuiController::clear_preview() {
    update_preview_surface(
        blank_frame_.pixels.data(), mapperbus::core::kScreenWidth, mapperbus::core::kScreenHeight);
}

void MapperBusGuiController::refresh_preview() {
    if (machine_worker_active())
        return;
    const auto& frame = session_->display_frame();
    update_preview_surface(
        frame.pixels.data(), mapperbus::core::kScreenWidth, mapperbus::core::kScreenHeight);
}

std::shared_ptr<nk::Widget> MapperBusGuiController::build_welcome_view() {
    auto welcome = Box::vertical(0.0F);
    welcome->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    welcome->set_vertical_size_policy(nk::SizePolicy::Expanding);
    welcome->set_horizontal_stretch(1);
    welcome->set_vertical_stretch(1);

    auto column = Box::vertical(14.0F);
    column->append(TitleText::create("Open a game"));
    column->append(SecondaryText::create(
        "Choose a .nes, .fds, .zip, or .7z file, or drop one on this window."));

    auto open_button = nk::Button::create("Open ROM…");
    open_button->add_style_class("suggested");
    open_button->add_style_class("welcome-open");
    (void)open_button->on_clicked().connect([this] { browse_for_rom(); });
    welcome_open_button_ = open_button;
    column->append(open_button);

    column->append(SectionTitle::create("Recent"));
    if (configuration_.recent_roms.empty()) {
        column->append(SecondaryText::create("Your recently opened games will appear here."));
    } else {
        auto recents = nk::PreferencesGroup::create();
        recents->set_horizontal_size_policy(nk::SizePolicy::Expanding);
        for (const auto& entry : configuration_.recent_roms) {
            auto row = nk::PreferencesRow::create(title_for_display(
                entry.archive_member.empty() ? entry.path.string() : entry.archive_member));
            row->set_subtitle((entry.archive_member.empty() ? recent_media_type(entry.path)
                                                            : entry.path.filename().string()) +
                              " · last opened " + recent_opened_date(entry.last_opened_unix));
            row->set_suffix(SecondaryText::create("\u203A"));
            row->set_activatable(true);
            (void)row->on_activated().connect(
                [this, entry] { attempt_open(entry.path.string(), entry.archive_member); });
            recents->add(std::move(row));
        }
        column->append(recents);

        auto clear_button = nk::Button::create("Clear Recents");
        clear_button->add_style_class("flat");
        (void)clear_button->on_clicked().connect([this] { confirm_clear_recents(); });
        column->append(clear_button);
    }

    auto center_row = Box::horizontal(0.0F);
    center_row->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    auto left = Spacer::create();
    auto right = Spacer::create();
    center_row->append(left);
    center_row->append(column);
    center_row->append(right);

    auto top = Spacer::create();
    auto bottom = Spacer::create();
    top->set_vertical_size_policy(nk::SizePolicy::Expanding);
    top->set_vertical_stretch(1);
    bottom->set_vertical_size_policy(nk::SizePolicy::Expanding);
    bottom->set_vertical_stretch(1);
    welcome->append(top);
    welcome->append(center_row);
    welcome->append(bottom);
    return welcome;
}

void MapperBusGuiController::refresh_welcome_view() {
    welcome_view_ = build_welcome_view();
    if (welcome_active_ && main_slot_) {
        main_slot_->set_child(welcome_view_);
    }
}

void MapperBusGuiController::refresh_ui() {
    if (!startup_ready_) {
        update_native_toolbar();
        return;
    }
    if (machine_worker_active())
        return;
    const bool assignments_changed = input_backend_->consume_gamepad_assignment_changes();
    const bool devices_changed = input_backend_->consume_gamepad_inventory_changes();
    if (auto notice = input_backend_->take_gamepad_message(); !notice.empty())
        set_message(std::move(notice));
    if (assignments_changed)
        save_configuration_state();
    if ((assignments_changed || devices_changed) && settings_page_ == SettingsPage::Input)
        refresh_settings_dialog_sections();
    const app::SessionSnapshot snapshot = actions_->snapshot();
    const bool loaded = snapshot.has_cartridge;
    const bool paused = loaded && snapshot.paused;
#if !defined(MAPPERBUS_HAVE_NODALKIT_SHORTCUTS)
    // NodalKit traverses focus on Tab before widgets receive the event. Scope
    // these bindings to the game surface so menus and dialogs keep traversal.
    if (const bool typing = cartridge_keyboard_active(); typing != capture_preview_tab_) {
        capture_preview_tab_ = typing;
        window_.clear_shortcuts();
        if (typing) {
            for (auto mods : {nk::Modifiers::None, nk::Modifiers::Shift}) {
                window_.add_shortcut({.shortcut = {.key_code = static_cast<int>(nk::KeyCode::Tab),
                                                   .modifiers = mods},
                                      .action_name = "cartridge.tab"},
                                     preview_);
            }
        }
    }
#endif
    std::string state_text = loaded ? (paused ? "Paused" : "Running") : "Ready";
    const auto rewind = session_->rewind_status();
    if (!rewind.empty())
        state_text = rewind;
    const std::string display_title =
        title_for_display(snapshot.rom_member.empty() ? snapshot.rom_path : snapshot.rom_member);
    if (loaded == welcome_active_) {
        welcome_active_ = !loaded;
        if (welcome_active_) {
            refresh_welcome_view();
            main_slot_->set_child(welcome_view_);
        } else {
            main_slot_->set_child(preview_);
        }
        if (welcome_active_ && welcome_open_button_) {
            welcome_open_button_->grab_focus();
        } else {
            focus_game_surface();
        }
    }
    std::vector<std::string> segments;
    if (loaded && rewind.empty()) {
        segments = {state_text,
                    region_name(snapshot.region),
                    nominal_fps_label(snapshot.region),
                    "Slot " + std::to_string(active_state_slot_ + 1)};
    } else {
        segments = {state_text};
    }
    if (snapshot.is_fds) {
        segments.push_back(snapshot.disk_side < 0
                               ? "Disk ejected"
                               : "Disk " + std::to_string(snapshot.disk_side / 2 + 1) + " " +
                                     (snapshot.disk_side % 2 == 0 ? "A" : "B"));
        segments.push_back(snapshot.disk_active ? "Disk active" : "Disk idle");
        if (snapshot.disk_write_protected)
            segments.push_back("Write protected");
        if (session_->disk_save_pending())
            segments.push_back("Saving disk changes");
        else if (snapshot.disk_dirty)
            segments.push_back("Unsaved disk changes");
        if (auto status = disk_save_status_.lock())
            status->set_text(!session_->disk_save_error().empty() ? session_->disk_save_error()
                             : session_->disk_save_pending()      ? "Saving disk changes…"
                             : snapshot.disk_dirty ? "Unsaved disk changes remain in memory."
                                                   : "Disk persistence is up to date.");
        if (auto retry = disk_save_retry_.lock())
            retry->set_sensitive(!session_->disk_save_pending());
        if (!session_->disk_save_error().empty())
            segments.push_back("Disk save failed");
    }
    status_bar_->set_segments(std::move(segments));
    // Handoff composition: session state leads, mapper identification trails
    // right-aligned in the secondary text color. The capability probe keeps
    // the frontend buildable against NodalKit revisions without the slot.
    if constexpr (requires { status_bar_->set_trailing(std::string{}); }) {
        status_bar_->set_trailing(loaded && rewind.empty() ? mapper_detail(snapshot.mapper_number)
                                                           : "");
    } else if (loaded && rewind.empty()) {
        status_bar_->set_segments({state_text,
                                   region_name(snapshot.region),
                                   nominal_fps_label(snapshot.region),
                                   mapper_detail(snapshot.mapper_number),
                                   "Slot " + std::to_string(active_state_slot_ + 1)});
    }
    if (pause_button_) {
        const bool show_session_actions = loaded;
        pause_button_->set_visible(show_session_actions);
        fullscreen_button_->set_visible(show_session_actions);
        pause_button_->set_icon(paused ? SessionIcon::Play : SessionIcon::Pause);
        pause_button_->set_accessible_name(paused ? "Resume" : "Pause");
        fullscreen_button_->set_accessible_name(window_.is_fullscreen() ? "Leave fullscreen"
                                                                        : "Fullscreen");
    }

    // Keep the native task-switcher title identifiable while the visible
    // headerbar presents a clean media title without the file extension.
    const std::string window_title = loaded ? (display_title + " — MapperBus") : "MapperBus";
    window_.set_title(window_title);
    if (headerbar_) {
        headerbar_->set_title(display_title);
        headerbar_->set_subtitle(loaded ? "MapperBus" : "");
    }
    update_native_menu();
    update_native_toolbar();
}

bool MapperBusGuiController::cartridge_keyboard_active() const {
    return input_backend_ && input_backend_->cartridge_keyboard_active();
}

void MapperBusGuiController::update_native_menu() {
    if (machine_worker_active())
        return;
    const auto state = std::pair{active_state_slot_, cartridge_keyboard_active()};
    if (!app_.supports_native_app_menu() || native_menu_state_ == state) {
        return;
    }
    // Replacing AppKit's menu bar interrupts an open menu. Frame refreshes must
    // preserve it unless a displayed slot or keyboard equivalent has changed.
    app_.set_native_app_menu(build_native_menus(app_.app_name(), state.first, state.second));
    native_menu_state_ = state;
}

void MapperBusGuiController::update_native_toolbar() {
    if (machine_worker_active())
        return;
    if (app_.system_preferences().platform_family != nk::PlatformFamily::MacOS) {
        return;
    }
    const auto snapshot = actions_->snapshot();
    const bool loaded = snapshot.has_cartridge;
    const bool paused = snapshot.paused;
    const bool fullscreen = window_.is_fullscreen();
    const bool modal = modal_dialog_presented();
    const int state = (loaded ? 1 : 0) | (paused ? 2 : 0) | (fullscreen ? 4 : 0) | (modal ? 8 : 0);
    if (native_toolbar_state_ == state) {
        return;
    }
    native_toolbar_state_ = state;
    nk::NativeToolbarConfig toolbar;
    toolbar.identifier = "dev.mapperbus.main-toolbar";
    toolbar.allows_user_customization = false;
    const auto add = [&](std::string id,
                         std::string label,
                         std::string symbol,
                         std::string action,
                         bool enabled) {
        // NodalKit 0.3.0 has no disabled state for native toolbar items.
        if (!enabled) {
            return;
        }
        toolbar.items.push_back({
            .identifier = std::move(id),
            .label = label,
            .tooltip = std::move(label),
            .symbol_name = std::move(symbol),
            .on_activate =
                [this, action = std::move(action)] {
                    // Mutating AppKit's toolbar or presenting a sheet must happen
                    // after the native action finishes dispatching.
                    app_.event_loop().post([this, action] { handle_menu_action(action); },
                                           "mapperbus.native-toolbar-action");
                },
            .on_search_submit = {},
        });
    };
    add("open", "Open ROM…", "folder", "file.open", !modal);
    add("pause",
        paused ? "Resume" : "Pause",
        paused ? "play.fill" : "pause.fill",
        "emu.pause",
        loaded && !modal);
    add("fullscreen",
        fullscreen ? "Leave fullscreen" : "Fullscreen",
        fullscreen ? "arrow.down.right.and.arrow.up.left" : "arrow.up.left.and.arrow.down.right",
        "win.toggle-fullscreen",
        !modal);
    add("fit-window", "Fit Window to Game", "viewfinder", "win.fit-window", !modal);
    window_.set_native_toolbar(std::move(toolbar));
}

void MapperBusGuiController::set_message(std::string message) {
    if (toast_overlay_ && !message.empty()) {
        const bool high_priority = message.starts_with("Failed") || message.starts_with("Unable");
        toast_overlay_->add_toast({
            .title = std::move(message),
            .action_label = {},
            .priority = high_priority ? nk::ToastPriority::High : nk::ToastPriority::Normal,
            .timeout =
                high_priority ? std::chrono::milliseconds(8000) : std::chrono::milliseconds(5000),
        });
    }
}

void MapperBusGuiController::rebuild_header_menu() {
    if (machine_worker_active())
        return;
    if (!header_menu_) {
        return;
    }

    header_menu_->clear();
    header_menu_actions_.clear();
    const auto add_action = [this](std::string label, std::string action) {
        header_menu_->add_item(std::move(label));
        header_menu_actions_.push_back(std::move(action));
    };
    const auto add_separator = [this] {
        header_menu_->add_separator();
        header_menu_actions_.emplace_back();
    };

    const auto session_label = [typing = cartridge_keyboard_active()](std::string_view name,
                                                                      std::string_view shortcut) {
        return menu_label(name, typing ? std::string_view{} : shortcut);
    };
    const auto snapshot = actions_->snapshot();
    if (snapshot.has_cartridge) {
        add_action(session_label(snapshot.paused ? "Resume" : "Pause", "P"), "emu.pause");
        add_action(session_label("Reset", "R"), "emu.reset");
        add_separator();
        add_action(
            session_label("Save State — Slot " + std::to_string(active_state_slot_ + 1), "F5"),
            "emu.save-state");
        add_action(
            session_label("Load State — Slot " + std::to_string(active_state_slot_ + 1), "F7"),
            "emu.load-state");
        add_action("Choose State Slot…", "emu.choose-slot");
        add_action("Open States Folder", "emu.open-states-folder");
        add_separator();
        add_action("Step Frame", "emu.step");
        add_action("Power Cycle", "emu.power");
        if (snapshot.is_fds) {
            add_action("Disk Controls…", "fds.controls");
            add_action("Next Disk Side (F6)", "fds.next");
            add_action("Eject or Insert Disk", "fds.eject");
            add_action("Toggle Write Protection (F8)", "fds.protect");
        }
        add_separator();
        add_action("Close ROM", "file.close");
    }
    add_action(session_label(window_.is_fullscreen() ? "Leave Fullscreen" : "Fullscreen", "F11"),
               "win.toggle-fullscreen");
    add_action("Fit Window to Game", "win.fit-window");
    add_action(menu_label("Settings…", "Ctrl+,"), "settings.open");
    add_action("About MapperBus", "help.about");
    add_separator();
    add_action(menu_label("Quit", "Ctrl+Q"), "file.quit");
}

void MapperBusGuiController::focus_game_surface() {
    if (settings_window_ && settings_window_->is_visible() && settings_window_->is_focused()) {
        return;
    }
    if (preview_) {
        preview_->grab_focus();
    }
}

void MapperBusGuiController::toggle_fullscreen() {
    window_.set_fullscreen(!window_.is_fullscreen());
    // Chrome and the OSD notice follow the window-state signal, so this path
    // and compositor-initiated changes (window menu, Super-based shortcuts)
    // behave identically.
}

void MapperBusGuiController::update_fullscreen_chrome() {
    const bool fullscreen = window_.is_fullscreen();
    if (headerbar_) {
        headerbar_->set_visible(!fullscreen && app_.system_preferences().platform_family !=
                                                   nk::PlatformFamily::MacOS);
    }
    if (status_bar_) {
        status_bar_->set_visible(!fullscreen);
    }
    if (preview_) {
        // Fullscreen keeps the aspect: the windowed fill/stretch modes would
        // crop or distort the picture on a widescreen monitor, so present at
        // 4:3 with pillarbox bars instead.
        preview_->set_picture_fit(fullscreen ? PreviewFit::FourThree : picture_fit_option_);
    }
    if (fullscreen != announced_fullscreen_) {
        announced_fullscreen_ = fullscreen;
        set_message(fullscreen ? "Fullscreen — press F11 to leave." : "Left fullscreen.");
    }
    focus_game_surface();
    update_native_toolbar();
}

void MapperBusGuiController::fit_window_to_picture() {
    if (!startup_ready_ || window_.is_fullscreen() || window_.is_maximized()) {
        return;
    }

    const auto size = window_.size();
    float chrome = 0.0F;
    if (headerbar_ && headerbar_->is_visible()) {
        chrome += headerbar_->allocation().height;
    }
    if (status_bar_ && status_bar_->is_visible()) {
        chrome += status_bar_->allocation().height;
    }
    const float canvas_width = size.width;
    const float canvas_height = size.height - chrome;
    if (canvas_height <= 0.0F) {
        return;
    }

    float ideal_width = canvas_width;
    float ideal_height = canvas_height;
    if (picture_fit_option_ == PreviewFit::FourThree &&
        preview_scale_option_ == PreviewScaleOption::PixelPerfect) {
        // Whole-pixel scaling: size the canvas to the largest exact multiple
        // of the picture that fits, so the integer path fills it border-free.
        const double dpr =
            window_.scale_factor() > 0.0F ? static_cast<double>(window_.scale_factor()) : 1.0;
        const double whole_scale =
            std::floor(std::min(static_cast<double>(canvas_width) * dpr / core::kScreenWidth,
                                static_cast<double>(canvas_height) * dpr / core::kScreenHeight));
        const int whole = std::max(1, static_cast<int>(whole_scale));
        ideal_width = static_cast<float>(core::kScreenWidth * whole / dpr);
        ideal_height = static_cast<float>(core::kScreenHeight * whole / dpr);
    } else {
        const double aspect = picture_fit_option_ == PreviewFit::FourThree
                                  ? 4.0 / 3.0
                                  : double{core::kScreenWidth} / double{core::kScreenHeight};
        ideal_height = std::max(
            200.0F, std::round(static_cast<float>(static_cast<double>(canvas_width) / aspect)));
    }

    const int width = std::max(1, static_cast<int>(std::lround(ideal_width)));
    const int height = std::max(1, static_cast<int>(std::lround(ideal_height + chrome)));
    if (width == static_cast<int>(size.width) && height == static_cast<int>(size.height)) {
        return;
    }
    window_.resize(width, height);
}

void MapperBusGuiController::toggle_pause() {
    actions_->toggle_pause();
    refresh_ui();
    focus_game_surface();
}

void MapperBusGuiController::step_frame() {
    if (!actions_->snapshot().has_cartridge) {
        return;
    }

    const auto result = actions_->step_frame();
    refresh_preview();
    set_message(result == app::TickResult::FrameAdvanced ? "Stepped one frame."
                                                         : "Could not step a frame.");
    refresh_ui();
    focus_game_surface();
}

void MapperBusGuiController::reset_session() {
    actions_->reset();
    refresh_preview();
    set_message("Reset current ROM.");
    refresh_ui();
    focus_game_surface();
}

void MapperBusGuiController::power_cycle_session() {
    actions_->power_cycle();
    refresh_preview();
    set_message("Power-cycled current ROM.");
    refresh_ui();
    focus_game_surface();
}

void MapperBusGuiController::select_state_slot(int slot) {
    if (!actions_->snapshot().has_cartridge || slot < 0 || slot >= app::kSaveStateSlotCount ||
        slot == active_state_slot_) {
        return;
    }
    active_state_slot_ = slot;
    if (auto control = state_slot_control_.lock(); control && control->selected_index() != slot) {
        control->set_selected_index(slot);
    }
    app::remember_state_slot(configuration_, session_->game_identity(), slot);
    save_configuration_state();
    refresh_ui();
}

void MapperBusGuiController::choose_state_slot() {
    if (!actions_->snapshot().has_cartridge || state_slot_dialog_) {
        return;
    }
    auto combo = nk::ComboBox::create();
    state_slot_control_ = combo;
    (void)combo->on_selection_changed().connect([this](int slot) { select_state_slot(slot); });
    auto group = SettingsGroup::create("Save states");
    group->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    group->add(pref_row("Slot", combo));
    auto content = Box::vertical(12.0F);
    content->append(group);
    auto scan_row = Box::horizontal(12.0F);
    auto spinner = nk::Spinner::create();
    state_storage_spinner_ = spinner;
    scan_row->append(spinner);
    auto slots_status = nk::Label::create("Checking slots…");
    slots_status->set_wrapping(true);
    state_slots_status_ = slots_status;
    scan_row->append(slots_status);
    content->append(scan_row);
    content->append(SecondaryText::create("Remembered for this game. F5 saves; F7 loads."));
    auto storage_group = SettingsGroup::create("Storage");
    storage_group->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    auto mode = nk::ComboBox::create();
    mode->set_items({"User data directory", "Portable (beside ROM)"});
    mode->set_selected_index(
        configuration_.save_states.mode == app::StateStorageMode::Portable ? 1 : 0);
    storage_group->add(pref_row("Location", mode));
    state_storage_mode_ = mode;
    content->append(storage_group);
    auto directory = nk::TextField::create(configuration_.save_states.directory.string());
    directory->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    directory->set_placeholder("Optional absolute folder override");
    directory->ensure_accessible().set_name("Save-state folder override");
    content->append(directory);
    state_storage_directory_ = directory;
    content->append(SecondaryText::create("Folder overrides take priority over Location."));
    auto location_status =
        nk::Label::create("Current location is unchanged until validation and saving succeed.");
    location_status->set_wrapping(true);
    state_location_status_ = location_status;
    content->append(location_status);
    auto apply = nk::Button::create("Apply Storage Location");
    state_storage_apply_ = apply;
    const auto apply_storage = [this] {
        const auto mode_control = state_storage_mode_.lock();
        const auto directory_control = state_storage_directory_.lock();
        if (!mode_control || !directory_control || storage_tasks_.preparing() ||
            configuration_change_)
            return;
        app::StateStorageSettings settings;
        settings.mode = mode_control->selected_index() == 1 ? app::StateStorageMode::Portable
                                                            : app::StateStorageMode::UserData;
        settings.directory = std::filesystem::path(directory_control->text());
        auto started = storage_tasks_.prepare(
            std::move(settings), session_->current_rom_path(), session_->game_identity());
        if (auto status = state_location_status_.lock())
            status->set_text(started ? "Checking storage location…" : started.error());
        update_state_storage_controls();
    };
    (void)apply->on_clicked().connect(apply_storage);
    (void)directory->on_activate().connect(apply_storage);
    auto open_folder = nk::Button::create("Open States Folder");
    state_storage_open_ = open_folder;
    (void)open_folder->on_clicked().connect([this] { open_states_folder(); });
    auto storage_actions = Box::horizontal(12.0F);
    storage_actions->append(apply);
    storage_actions->append(open_folder);
    content->append(storage_actions);
    state_slot_dialog_ = nk::Dialog::create("Choose State Slot");
    state_slot_dialog_->set_content(FixedWidthSlot::create(440.0F, content));
    state_slot_dialog_->add_button("Done", nk::DialogResponse::Close);
    (void)state_slot_dialog_->on_response().connect([this](nk::DialogResponse) {
        // Invalidate results immediately; widget retirement waits for dispatch.
        storage_tasks_.cancel_chooser();
        auto dialog = state_slot_dialog_;
        app_.event_loop().post(
            [this, dialog] {
                if (state_slot_dialog_ == dialog) {
                    state_slot_dialog_.reset();
                    state_slot_control_.reset();
                    state_slots_status_.reset();
                    state_location_status_.reset();
                    state_storage_spinner_.reset();
                    state_storage_mode_.reset();
                    state_storage_directory_.reset();
                    state_storage_apply_.reset();
                    state_storage_open_.reset();
                }
                focus_game_surface();
                update_native_toolbar();
            },
            "mapperbus.state-slot-close");
    });
    state_slot_dialog_->present(window_);
    request_state_slot_scan();
    update_state_storage_controls();
    combo->grab_focus();
    update_native_toolbar();
}

void MapperBusGuiController::request_state_slot_scan() {
    auto control = state_slot_control_.lock();
    if (!control)
        return;
    auto started = storage_tasks_.scan({session_->state_directory(),
                                        session_->current_rom_path(),
                                        session_->allows_legacy_state()});
    std::vector<std::string> labels;
    for (int slot = 0; slot < app::kSaveStateSlotCount; ++slot)
        labels.push_back("Slot " + std::to_string(slot + 1) +
                         (started ? " — Checking…" : " — Unavailable"));
    control->set_items(std::move(labels));
    control->set_selected_index(active_state_slot_);
    if (auto status = state_slots_status_.lock())
        status->set_text(started ? "Checking slots…" : started.error());
    update_state_storage_controls();
}

void MapperBusGuiController::update_state_storage_controls() {
    const bool checking = storage_tasks_.preparing() || configuration_change_.has_value();
    if (auto mode = state_storage_mode_.lock())
        mode->set_sensitive(!checking);
    if (auto directory = state_storage_directory_.lock())
        directory->set_sensitive(!checking);
    if (auto apply = state_storage_apply_.lock())
        apply->set_sensitive(!checking);
    if (auto open = state_storage_open_.lock())
        open->set_sensitive(!checking && !storage_tasks_.opening());
    if (auto spinner = state_storage_spinner_.lock()) {
        const bool busy = storage_tasks_.scanning() || checking;
        spinner->set_spinning(busy);
        spinner->set_visible(busy);
    }
}

void MapperBusGuiController::poll_state_storage() {
    if (auto completed = storage_tasks_.poll_slots()) {
        if (auto control = state_slot_control_.lock()) {
            std::vector<std::string> labels;
            for (int slot = 0; slot < app::kSaveStateSlotCount; ++slot) {
                const auto status = *completed ? (**completed)[static_cast<std::size_t>(slot)]
                                               : app::StateSlotStatus::Unavailable;
                labels.push_back("Slot " + std::to_string(slot + 1) +
                                 (status == app::StateSlotStatus::Saved   ? " — Saved"
                                  : status == app::StateSlotStatus::Empty ? " — Empty"
                                                                          : " — Unavailable"));
            }
            control->set_items(std::move(labels));
            control->set_selected_index(active_state_slot_);
        }
        if (auto status = state_slots_status_.lock())
            status->set_text(*completed ? "Slots checked." : completed->error());
        update_state_storage_controls();
    }
    if (auto completed = storage_tasks_.poll_location()) {
        auto status = state_location_status_.lock();
        if (!*completed) {
            if (status)
                status->set_text(completed->error());
        } else if (state_slot_dialog_ && state_slot_dialog_->is_presented()) {
            update_configuration_from_state();
            auto proposed = configuration_;
            proposed.save_states = (**completed).settings;
            auto prepared = std::move(**completed);
            // Validation is complete; the noncancellable save owns this proposal.
            state_slot_dialog_->close();
            begin_configuration_change(
                std::move(proposed),
                [this, prepared = std::move(prepared)] {
                    session_->set_prepared_state_storage(prepared.settings, prepared.directory);
                },
                "Storage location updated. Existing files stay in their current folders.");
        }
        update_state_storage_controls();
    }
    if (auto completed = storage_tasks_.poll_open()) {
        set_message(*completed ? "States folder opened." : completed->error());
        update_state_storage_controls();
    }
}

void MapperBusGuiController::open_states_folder() {
    if (!session_->has_cartridge()) {
        set_message("Open a ROM to view its save-state folder.");
        return;
    }
    if (storage_tasks_.preparing())
        return;
    auto started = storage_tasks_.open(session_->state_directory());
    set_message(started ? "Opening states folder…" : started.error());
    update_state_storage_controls();
}

void MapperBusGuiController::apply_region_preference() {
    if (!actions_->snapshot().has_cartridge || !detected_region_) {
        return;
    }
    actions_->set_region(region_for_preference(configuration_.frontend.region, *detected_region_));
}

void MapperBusGuiController::confirm_clear_recents() {
    auto dialog = nk::Dialog::create(
        "Clear recents?",
        "This removes the list of recently opened games. It does not delete any ROM files.");
    dialog->add_button("Cancel", nk::DialogResponse::Cancel);
    dialog->add_button("Clear", nk::DialogResponse::Accept);
    (void)dialog->on_response().connect([this](nk::DialogResponse response) {
        if (response == nk::DialogResponse::Accept) {
            clear_recent_roms(configuration_);
            save_configuration_state();
            set_message("Cleared recent games.");
            refresh_welcome_view();
        }
        focus_game_surface();
    });
    dialog->present(window_);
}

void MapperBusGuiController::open_dropped_files(const std::vector<std::filesystem::path>& files) {
    for (const auto& file : files) {
        if (!is_rom_path(file)) {
            continue;
        }
        attempt_open(file.string());
        return;
    }
    set_message("Drop a .nes, .fds, .zip, or .7z file.");
    focus_game_surface();
}

void MapperBusGuiController::set_preview_scale_option(PreviewScaleOption option) {
    if (preview_scale_option_ == option) {
        return;
    }

    preview_scale_option_ = option;
    // R03: whole physical-pixel scaling applies to the unfiltered picture.
    preview_->set_integer_scaling(option == PreviewScaleOption::PixelPerfect);
    switch (preview_scale_option_) {
    case PreviewScaleOption::Xbrz2x:
        preview_upscaler_ = std::make_unique<platform::XbrzUpscaler>(2);
        break;
    case PreviewScaleOption::Fsr2x:
        preview_upscaler_ = std::make_unique<platform::Fsr1Upscaler>(2);
        break;
    case PreviewScaleOption::PixelPerfect:
    case PreviewScaleOption::Smooth:
    default:
        preview_upscaler_.reset();
        break;
    }

    if (actions_->snapshot().has_cartridge) {
        refresh_preview();
    } else {
        clear_preview();
    }
}

void MapperBusGuiController::set_picture_fit_option(PreviewFit option) {
    if (picture_fit_option_ == option) {
        return;
    }

    picture_fit_option_ = option;
    preview_->set_picture_fit(option);
}

void MapperBusGuiController::update_preview_surface(const std::uint32_t* data,
                                                    int width,
                                                    int height) {
    if (!preview_ || data == nullptr || width <= 0 || height <= 0) {
        return;
    }

    if (preview_scale_option_ == PreviewScaleOption::PixelPerfect) {
        preview_->set_scale_mode(nk::ScaleMode::NearestNeighbor);
        preview_->update_pixel_buffer(data, width, height);
        return;
    }
    if (preview_scale_option_ == PreviewScaleOption::Smooth) {
        preview_->set_scale_mode(nk::ScaleMode::Bilinear);
        preview_->update_pixel_buffer(data, width, height);
        return;
    }

    if (!preview_upscaler_) {
        preview_->set_scale_mode(nk::ScaleMode::NearestNeighbor);
        preview_->update_pixel_buffer(data, width, height);
        return;
    }

    const auto factor = preview_upscaler_->scale_factor();
    const auto source_size = static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
    const auto scaled_width = width * factor;
    const auto scaled_height = height * factor;
    preview_staging_pixels_.resize(static_cast<std::size_t>(scaled_width) *
                                   static_cast<std::size_t>(scaled_height));
    preview_upscaler_->scale(std::span<const std::uint32_t>(data, source_size),
                             width,
                             height,
                             std::span<std::uint32_t>(preview_staging_pixels_));
    preview_->set_scale_mode(nk::ScaleMode::NearestNeighbor);
    preview_->update_pixel_buffer(preview_staging_pixels_.data(), scaled_width, scaled_height);
}

bool MapperBusGuiController::modal_dialog_presented() const {
    return !startup_ready_ || configuration_change_.has_value() || close_intent_.has_value() ||
           loading_request_.has_value() || failed_rom_load_ || settings_bios_selection_ ||
           choosing_disk_export_ || disk_export_.busy() ||
           (disk_export_dialog_ && disk_export_dialog_->is_presented()) ||
           pending_state_operation_.has_value() ||
           (input_monitor_dialog_ && input_monitor_dialog_->is_presented()) ||
           (gamepad_assignment_dialog_ && gamepad_assignment_dialog_->is_presented()) ||
           (settings_dialog_ && settings_dialog_->is_presented()) ||
           (rebind_dialog_ && rebind_dialog_->is_presented()) ||
           (state_slot_dialog_ && state_slot_dialog_->is_presented()) ||
           (archive_dialog_ && archive_dialog_->is_presented()) ||
           (fds_dialog_ && fds_dialog_->is_presented());
}

void MapperBusGuiController::handle_menu_action(std::string_view action) {
    if (!startup_ready_ && action != "file.quit")
        return;
    if ((configuration_change_ || close_intent_ || loading_request_ || failed_rom_load_ ||
         settings_bios_selection_ || pending_state_operation_ || choosing_disk_export_ ||
         disk_export_.busy() || (disk_export_dialog_ && disk_export_dialog_->is_presented())) &&
        action != "file.quit")
        return;
    if ((gamepad_assignment_dialog_ || input_monitor_dialog_) && action != "file.quit")
        return;
    if (((archive_dialog_ && archive_dialog_->is_presented()) ||
         (fds_dialog_ && fds_dialog_->is_presented())) &&
        action != "file.quit") {
        return;
    }
    if (state_slot_dialog_ && state_slot_dialog_->is_presented() &&
        (action == "file.open" || action == "file.close" || action == "settings.open")) {
        return;
    }
    // The menu and chooser edit the same selection. Allow that action while
    // the chooser is open, but keep emulation commands and other dialogs guarded.
    const bool choosing_slot =
        action.starts_with("emu.slot-") && state_slot_dialog_ && state_slot_dialog_->is_presented();
    const bool other_modal = (settings_dialog_ && settings_dialog_->is_presented()) ||
                             (rebind_dialog_ && rebind_dialog_->is_presented());
    if (action.starts_with("emu.") && modal_dialog_presented() && (!choosing_slot || other_modal)) {
        return;
    }
    if (action == "fds.controls") {
        open_disk_controls();
        return;
    }
    if (action.starts_with("fds.")) {
        perform_disk_action(action);
        return;
    }
    if (action == "file.open") {
        browse_for_rom();
        return;
    }
    if (action == "file.close") {
        close_current_rom();
        return;
    }
    if (action == "file.quit") {
        request_session_close(true);
        return;
    }
    if (action == "emu.pause") {
        toggle_pause();
        return;
    }
    if (action == "emu.step") {
        step_frame();
        return;
    }
    if (action == "emu.reset") {
        reset_session();
        return;
    }
    if (action == "emu.power") {
        power_cycle_session();
        return;
    }
    if (action == "emu.open-states-folder") {
        open_states_folder();
        return;
    }
    if (action == "emu.choose-slot") {
        choose_state_slot();
        return;
    }
    for (int slot = 0; slot < app::kSaveStateSlotCount; ++slot) {
        if (action == "emu.slot-" + std::to_string(slot)) {
            select_state_slot(slot);
            set_message("Selected state slot " + std::to_string(slot + 1) +
                        ". F5 saves; F7 loads.");
            if (!choosing_slot) {
                focus_game_surface();
            }
            return;
        }
    }
    if (action == "emu.save-state") {
        save_session_state(active_state_slot_);
        return;
    }
    if (action == "emu.load-state") {
        load_session_state(active_state_slot_);
        return;
    }
    if (action == "emu.save-state-1") {
        save_session_state(1);
        return;
    }
    if (action == "emu.load-state-1") {
        load_session_state(1);
        return;
    }
    if (action == "win.toggle-fullscreen") {
        toggle_fullscreen();
        return;
    }
    if (action == "win.fit-window") {
        fit_window_to_picture();
        return;
    }
    if (action == "settings.open") {
        open_settings_dialog();
        return;
    }
    if (action == "help.about") {
        auto dialog =
            nk::Dialog::create("About MapperBus",
                               "Version " MAPPERBUS_VERSION
                               " · © 2026 Aleksandr Pavlov. A NES, Famicom, and FDS emulator.");
        dialog->add_button("OK", nk::DialogResponse::Accept);
        (void)dialog->on_response().connect(
            [this](nk::DialogResponse /*response*/) { focus_game_surface(); });
        dialog->present(window_);
    }
}

std::string MapperBusGuiController::video_features_text() const {
    return renderer_backend_label(window_.renderer_backend());
}

} // namespace mapperbus::frontend
