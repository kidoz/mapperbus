#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <nk/controllers/event_controller.h>
#include <nk/widgets/label.h>
#include <nk/widgets/slider.h>
#include <nk/widgets/spinner.h>
#include <nk/widgets/switch_widget.h>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "frontends/nodalkit/gui_controller.hpp"
#include "frontends/nodalkit/gui_presentation.hpp"
#include "frontends/nodalkit/input_binding_table.hpp"

namespace mapperbus::frontend {
namespace {

constexpr std::array<std::string_view, 4> kGamepadDeadzoneLabels = {
    "Low",
    "Standard",
    "High",
    "Firm",
};

constexpr std::array<int, 4> kGamepadDeadzoneValues = {
    8000,
    12000,
    16000,
    22000,
};

constexpr std::array<std::string_view, 4> kPreviewScaleLabels = {
    "Pixel Perfect",
    "Smooth",
    "xBRZ 2x",
    "FSR 2x",
};

constexpr std::array<std::string_view, 3> kPictureFitLabels = {
    "4:3 (fit)",
    "Fill (crop)",
    "Stretch",
};

constexpr std::array<std::string_view, 4> kDensityLabels = {
    "System Default",
    "Standard",
    "Comfortable",
    "Compact",
};

constexpr std::array<std::string_view, 3> kAudioSampleRateLabels = {
    "44.1 kHz",
    "48 kHz",
    "96 kHz",
};

constexpr std::array<int, 3> kAudioSampleRateValues = {
    44100,
    48000,
    96000,
};

constexpr std::array<std::string_view, 2> kAudioResamplingLabels = {
    "Blip",
    "Cubic",
};

constexpr std::array<std::string_view, 3> kAudioFilterModeLabels = {
    "Unfiltered",
    "Hardware Accurate",
    "Enhanced",
};

constexpr std::array<std::string_view, 2> kAudioFilterProfileLabels = {
    "NES",
    "Famicom",
};

constexpr std::array<std::string_view, 2> kAudioStereoLabels = {
    "Mono",
    "Pseudo Stereo",
};

constexpr std::array<std::string_view, 2> kAudioExpansionMixingLabels = {
    "Simple",
    "Resistance",
};

std::vector<std::string> owned_labels(std::span<const std::string_view> labels) {
    std::vector<std::string> items;
    items.reserve(labels.size());
    for (const auto label : labels) {
        items.emplace_back(label);
    }
    return items;
}

std::string preview_scale_description(MapperBusGuiController::PreviewScaleOption option) {
    switch (option) {
    case MapperBusGuiController::PreviewScaleOption::Smooth:
        return "Video scale set to smooth.";
    case MapperBusGuiController::PreviewScaleOption::Xbrz2x:
        return "Video scale set to xBRZ 2x.";
    case MapperBusGuiController::PreviewScaleOption::Fsr2x:
        return "Video scale set to FSR 2x.";
    case MapperBusGuiController::PreviewScaleOption::PixelPerfect:
    default:
        return "Video scale set to pixel perfect.";
    }
}

std::string picture_fit_description(PreviewFit option) {
    switch (option) {
    case PreviewFit::Fill:
        return "Picture fit set to fill; the picture is cropped to the window.";
    case PreviewFit::Stretch:
        return "Picture fit set to stretch; the picture fills the window.";
    case PreviewFit::FourThree:
    default:
        return "Picture fit set to 4:3 with borders.";
    }
}

int density_index(nk::ThemeDensity density) {
    switch (density) {
    case nk::ThemeDensity::Standard:
        return 1;
    case nk::ThemeDensity::Comfortable:
        return 2;
    case nk::ThemeDensity::Compact:
        return 3;
    case nk::ThemeDensity::SystemDefault:
    default:
        return 0;
    }
}

int audio_sample_rate_index(int sample_rate) {
    int best_index = 0;
    int best_distance = std::abs(sample_rate - kAudioSampleRateValues.front());
    for (std::size_t index = 1; index < kAudioSampleRateValues.size(); ++index) {
        const int distance = std::abs(sample_rate - kAudioSampleRateValues[index]);
        if (distance < best_distance) {
            best_index = static_cast<int>(index);
            best_distance = distance;
        }
    }
    return best_index;
}

int audio_sample_rate_for_index(int index) {
    if (index < 0 || index >= static_cast<int>(kAudioSampleRateValues.size())) {
        return kAudioSampleRateValues.back();
    }
    return kAudioSampleRateValues[static_cast<std::size_t>(index)];
}

int audio_resampling_index(core::ResamplingMode mode) {
    return mode == core::ResamplingMode::CubicHermite ? 1 : 0;
}

core::ResamplingMode audio_resampling_for_index(int index) {
    return index == 1 ? core::ResamplingMode::CubicHermite : core::ResamplingMode::BlipBuffer;
}

int audio_filter_mode_index(core::FilterMode mode) {
    switch (mode) {
    case core::FilterMode::HardwareAccurate:
        return 1;
    case core::FilterMode::Enhanced:
        return 2;
    case core::FilterMode::Unfiltered:
    default:
        return 0;
    }
}

core::FilterMode audio_filter_mode_for_index(int index) {
    switch (index) {
    case 1:
        return core::FilterMode::HardwareAccurate;
    case 2:
        return core::FilterMode::Enhanced;
    case 0:
    default:
        return core::FilterMode::Unfiltered;
    }
}

int audio_filter_profile_index(core::FilterProfile profile) {
    return profile == core::FilterProfile::Famicom ? 1 : 0;
}

core::FilterProfile audio_filter_profile_for_index(int index) {
    return index == 1 ? core::FilterProfile::Famicom : core::FilterProfile::NES;
}

int audio_stereo_index(core::StereoMode mode) {
    return mode == core::StereoMode::PseudoStereo ? 1 : 0;
}

core::StereoMode audio_stereo_for_index(int index) {
    return index == 1 ? core::StereoMode::PseudoStereo : core::StereoMode::Mono;
}

int audio_expansion_mixing_index(core::ExpansionMixingMode mode) {
    return mode == core::ExpansionMixingMode::ResistanceModeled ? 1 : 0;
}

core::ExpansionMixingMode audio_expansion_mixing_for_index(int index) {
    return index == 1 ? core::ExpansionMixingMode::ResistanceModeled
                      : core::ExpansionMixingMode::SimpleSum;
}

std::string platform_family_name(nk::PlatformFamily family) {
    switch (family) {
    case nk::PlatformFamily::MacOS:
        return "macOS";
    case nk::PlatformFamily::Windows:
        return "Windows";
    case nk::PlatformFamily::Linux:
        return "Linux";
    case nk::PlatformFamily::Unknown:
    default:
        return "Unknown";
    }
}

/// Read-only preference row showing a static value text as the suffix.
std::shared_ptr<nk::PreferencesRow> pref_value_row(std::string title, std::string value) {
    auto text = ValueText::create(std::move(value));
    text->set_dimmed(true);
    return pref_row(std::move(title), text);
}

int gamepad_deadzone_index(std::int16_t deadzone) {
    int best_index = 0;
    int best_distance = std::abs(static_cast<int>(deadzone) - kGamepadDeadzoneValues.front());
    for (std::size_t index = 1; index < kGamepadDeadzoneValues.size(); ++index) {
        const int distance = std::abs(static_cast<int>(deadzone) - kGamepadDeadzoneValues[index]);
        if (distance < best_distance) {
            best_index = static_cast<int>(index);
            best_distance = distance;
        }
    }
    return best_index;
}

std::int16_t gamepad_deadzone_for_index(int index) {
    if (index < 0 || index >= static_cast<int>(kGamepadDeadzoneValues.size())) {
        return static_cast<std::int16_t>(kGamepadDeadzoneValues[1]);
    }
    return static_cast<std::int16_t>(kGamepadDeadzoneValues[static_cast<std::size_t>(index)]);
}

} // namespace

void MapperBusGuiController::update_configuration_from_state() {
    if (!startup_ready_ || machine_worker_active())
        return;
    for (int player = 0; player < platform::kInputProfileCount; ++player) {
        const auto& input = input_backend_->player_input(player);
        auto& keyboard = configuration_.input.keyboard_profile(player);
        for (const auto button : kBindingOrder) {
            keyboard[platform::button_index(button)] = static_cast<int>(input.binding(button));
        }
        app::remember_gamepad_profile(
            configuration_, session_->game_identity(), player, input.gamepad_config());
    }
    configuration_.audio = actions_->snapshot().audio_settings;
    configuration_.frontend.preview_scale_index = preview_scale_index(preview_scale_option_);
    configuration_.frontend.picture_fit_index = picture_fit_index(picture_fit_option_);
    configuration_.frontend.ui_density_index = density_index(app_.theme_selection().density);
    configuration_.frontend.audio_muted = audio_backend_->is_muted();
}

void MapperBusGuiController::save_configuration_state() {
    if (!startup_ready_)
        return;
    update_configuration_from_state();
    if (configuration_change_)
        configuration_save_deferred_ = true;
    else if (configuration_saves_enabled_)
        (void)configuration_saver_.submit(configuration_);
    refresh_configuration_save_status();
}

void MapperBusGuiController::refresh_configuration_save_status() {
    if (!configuration_saves_enabled_) {
        update_settings_save_status("Changes are not saved in this session.");
        if (settings_save_retry_)
            settings_save_retry_->set_visible(false);
        return;
    }
    const auto& error = configuration_saver_.error();
    update_settings_save_status(!error.empty()                ? "Failed to save settings: " + error
                                : configuration_saver_.busy() ? "Saving settings…"
                                                              : "Saved automatically");
    if (settings_save_retry_) {
        settings_save_retry_->set_visible(!error.empty());
        settings_save_retry_->set_sensitive(!configuration_saver_.busy());
    }
}

void MapperBusGuiController::retry_configuration_save() {
    if (!startup_ready_ || !configuration_saves_enabled_)
        return;
    if (!configuration_change_) {
        update_configuration_from_state();
        (void)configuration_saver_.submit(configuration_);
    }
    configuration_saver_.retry();
    refresh_configuration_save_status();
    if (configuration_change_ && !close_intent_)
        show_configuration_change(false);
}

void MapperBusGuiController::dismiss_configuration_change() {
    auto dialog = std::exchange(configuration_change_dialog_, {});
    if (dialog && dialog->is_presented())
        dialog->close();
}

void MapperBusGuiController::show_configuration_change(bool failed) {
    dismiss_configuration_change();
    auto content = Box::vertical(12.0F);
    if (!failed) {
        auto spinner = nk::Spinner::create();
        spinner->set_spinning(true);
        content->append(spinner);
    }
    auto message = nk::Label::create(failed ? "Could not save the proposed settings: " +
                                                  configuration_saver_.error()
                                            : "Saving settings before applying this change…");
    message->set_wrapping(true);
    content->append(message);
    if (failed) {
        auto help = nk::Label::create("The previous settings remain active. Fix the save location "
                                      "and retry, or keep the current settings.");
        help->set_wrapping(true);
        content->append(help);
        configuration_change_dialog_ = nk::Dialog::create("Could Not Save Settings");
        configuration_change_dialog_->add_button("Keep Current Settings",
                                                 nk::DialogResponse::Cancel);
        configuration_change_dialog_->add_button("Retry", nk::DialogResponse::Accept);
        configuration_change_dialog_->set_default_response(nk::DialogResponse::Cancel);
        (void)configuration_change_dialog_->on_response().connect(
            [this](nk::DialogResponse response) {
                if (!configuration_change_dialog_)
                    return;
                auto dialog = configuration_change_dialog_;
                app_.event_loop().post(
                    [this, dialog, response] {
                        if (configuration_change_dialog_ != dialog)
                            return;
                        dismiss_configuration_change();
                        if (response == nk::DialogResponse::Accept)
                            retry_configuration_save();
                        else
                            discard_configuration_change();
                    },
                    "mapperbus.configuration-response");
            });
    } else {
        configuration_change_dialog_ =
            std::make_shared<FileOperationDialog>("Saving Settings", false);
    }
    configuration_change_dialog_->set_content(FixedWidthSlot::create(480.0F, content));
    configuration_change_dialog_->present(settings_host_window());
}

void MapperBusGuiController::begin_configuration_change(app::MapperBusConfiguration proposed,
                                                        std::function<void()> apply,
                                                        std::string success_message,
                                                        std::function<void()> discarded) {
    if (!startup_ready_ || configuration_change_ || close_intent_)
        return;
    const auto revision = configuration_saves_enabled_ ? configuration_saver_.submit(proposed) : 0;
    configuration_change_ = PendingConfigurationChange{revision,
                                                       std::move(proposed),
                                                       std::move(apply),
                                                       std::move(success_message),
                                                       std::move(discarded)};
    configuration_save_deferred_ = false;
    if (!configuration_saves_enabled_)
        return; // Applied on the next UI poll; no file writer is started.
    // An explicit new proposal is also an explicit retry of failed storage.
    configuration_saver_.retry();
    refresh_configuration_save_status();
    app_.event_loop().post(
        [this, revision] {
            // A fast failure may already have presented its dialog. Preserve
            // that dialog even after it closes while its response is queued.
            if (configuration_change_ && configuration_change_->revision == revision &&
                !close_intent_ && !configuration_change_dialog_)
                show_configuration_change(!configuration_saver_.error().empty());
        },
        "mapperbus.configuration-start");
}

void MapperBusGuiController::discard_configuration_change() {
    if (configuration_saver_.busy())
        return;
    dismiss_configuration_change();
    auto discarded = configuration_change_ ? std::move(configuration_change_->discarded)
                                           : std::function<void()>{};
    configuration_change_.reset();
    configuration_save_deferred_ = false;
    update_configuration_from_state();
    if (configuration_saves_enabled_)
        configuration_saver_.replace_failed(configuration_);
    refresh_configuration_save_status();
    refresh_settings_dialog_sections();
    refresh_ui();
    if (discarded)
        discarded();
}

void MapperBusGuiController::poll_configuration_saves() {
    auto completed = configuration_saver_.poll();
    if (!configuration_saves_enabled_ && configuration_change_)
        completed = app::ConfigurationSaveCompletion{0, {}};
    if (completed && configuration_change_ &&
        completed->revision == configuration_change_->revision && completed->result) {
        dismiss_configuration_change();
        auto change = std::move(*configuration_change_);
        configuration_change_.reset();
        configuration_ = std::move(change.proposed);
        change.apply();
        if (!change.success_message.empty())
            set_message(std::move(change.success_message));
        if (std::exchange(configuration_save_deferred_, false))
            save_configuration_state();
        refresh_ui();
        refresh_settings_dialog_sections();
    }
    if (configuration_change_ && !configuration_saver_.error().empty() && !close_intent_ &&
        (!configuration_change_dialog_ || !configuration_change_dialog_->is_presented() ||
         dynamic_cast<FileOperationDialog*>(configuration_change_dialog_.get())))
        show_configuration_change(true);
    if (completed && !completed->result)
        set_message("Could not save settings: " + completed->result.error());
    refresh_configuration_save_status();
}

void MapperBusGuiController::apply_audio_settings_change(std::string message) {
    auto result = actions_->apply_audio_settings(configuration_.audio);
    if (!result) {
        configuration_.audio = actions_->snapshot().audio_settings;
        set_message("Audio settings failed: " + result.error());
        refresh_settings_dialog_sections();
        refresh_ui();
        return;
    }

    save_configuration_state();
    set_message(std::move(message));
    refresh_ui();
}

void MapperBusGuiController::update_input_test_status() {
    if (!input_test_label_ || input_monitor_dialog_ ||
        (settings_window_ && !settings_window_->is_visible())) {
        return;
    }

    input_backend_->poll();
    input_test_label_->set_text(input_test_status_text());
    if (live_microphone_status_)
        live_microphone_status_->set_text(session_->live_microphone().status());
}

void MapperBusGuiController::open_input_monitor() {
    if (input_monitor_dialog_ || gamepad_assignment_dialog_ || rebind_dialog_)
        return;
    const auto snapshot = actions_->snapshot();
    resume_after_input_monitor_ = snapshot.has_cartridge && !snapshot.paused;
    if (resume_after_input_monitor_)
        actions_->pause();
    auto dialog = InputMonitorDialog::create();
    input_monitor_dialog_ = dialog;
    dialog->set_presentation_style(nk::DialogPresentationStyle::Sheet);
    dialog->set_minimum_panel_width(500.0F);
    dialog->set_default_response(nk::DialogResponse::Close);
    dialog->add_button("Done", nk::DialogResponse::Close);
    auto content = Box::vertical(10.0F);
    auto help =
        nk::Label::create("Test keyboard and gamepad bindings for every active controller. "
                          "Held bindings are shown before turbo pulses and hardware filtering. "
                          "A running game pauses until this panel closes.");
    help->set_wrapping(true);
    content->append(help);
    auto rows = Box::vertical(10.0F);
    for (auto& label : input_monitor_labels_) {
        label = nk::Label::create();
        label->set_wrapping(true);
        label->set_horizontal_size_policy(nk::SizePolicy::Expanding);
        label->set_visible(false);
        rows->append(label);
    }
    auto scroll = rectangular_scroll_area();
    scroll->set_h_scroll_policy(nk::ScrollPolicy::Never);
    scroll->set_v_scroll_policy(nk::ScrollPolicy::Automatic);
    scroll->set_content(rows);
    const auto count =
        active_controller_profiles(snapshot.controller_mode, snapshot.expansion_controllers).size();
    content->append(BoundedHeightSlot::create(
        400.0F, FixedHeightSlot::create(56.0F * static_cast<float>(count), scroll)));
    dialog->set_content(content);
    (void)dialog->on_response().connect(
        [this, weak_dialog = std::weak_ptr<nk::Dialog>(dialog)](nk::DialogResponse) {
            const auto closed = weak_dialog.lock();
            if (!closed || input_monitor_dialog_ != closed)
                return;
            input_monitor_dialog_.reset();
            input_monitor_labels_.fill(nullptr);
            if (resume_after_input_monitor_)
                actions_->resume();
            resume_after_input_monitor_ = false;
            refresh_ui();
            if (settings_tabs_)
                settings_tabs_->grab_focus();
        });
    input_monitor_last_poll_ = {};
    update_input_monitor();
    refresh_ui();
    dialog->present(settings_host_window());
    dialog->grab_focus();
}

void MapperBusGuiController::close_input_monitor() {
    if (input_monitor_dialog_) {
        const auto dialog = input_monitor_dialog_;
        dialog->close(nk::DialogResponse::Close);
    }
}

void MapperBusGuiController::update_input_monitor() {
    if (!input_monitor_dialog_)
        return;
    const auto now = std::chrono::steady_clock::now();
    if (now - input_monitor_last_poll_ < std::chrono::milliseconds(33))
        return;
    input_monitor_last_poll_ = now;
    if (!settings_host_window().is_focused())
        input_monitor_dialog_->clear_keys();
    input_backend_->poll();
    const auto snapshot = actions_->snapshot();
    auto profiles = input_backend_->monitor_profiles();
    for (int player = 0; player < platform::kInputProfileCount; ++player)
        for (auto action : platform::input_actions()) {
            const auto key = input_backend_->player_input(player).binding(action);
            if (!NodalKitInput::is_reserved_game_key(key) &&
                input_monitor_dialog_->key_pressed(key))
                profiles[player].held[platform::button_index(action)] = true;
        }
    const auto rows =
        input_monitor_rows(snapshot.controller_mode, snapshot.expansion_controllers, profiles);
    for (std::size_t index = 0; index < input_monitor_labels_.size(); ++index) {
        const auto& label = input_monitor_labels_[index];
        label->set_visible(index < rows.size());
        if (index < rows.size() && label->text() != rows[index].text)
            label->set_text(rows[index].text);
    }
}

void MapperBusGuiController::update_settings_save_status(std::string text) {
    settings_save_status_ = std::move(text);
    if (settings_save_label_ && settings_save_label_->text() != settings_save_status_)
        settings_save_label_->set_text(settings_save_status_);
}

std::shared_ptr<nk::Widget> MapperBusGuiController::build_settings_dialog_shell() {
    auto content = Box::vertical(16.0F);
    content->set_vertical_size_policy(nk::SizePolicy::Expanding);
    content->set_vertical_stretch(1);
    const auto page_index = [this]() {
        switch (settings_page_) {
        case SettingsPage::Video:
            return 1;
        case SettingsPage::Audio:
            return 2;
        case SettingsPage::General:
            return 3;
        case SettingsPage::Input:
        default:
            return 0;
        }
    };

    auto tabs_row = Box::horizontal(12.0F);
    settings_tabs_ = nk::SegmentedControl::create();
    settings_tabs_->ensure_accessible().set_name("Settings categories");
    settings_tabs_->set_segments({"Input", "Video", "Audio", "General"});
    settings_tabs_->set_selected_index(page_index());
    (void)settings_tabs_->on_selection_changed().connect([this](int index) {
        const auto next_page = [index]() {
            switch (index) {
            case 1:
                return SettingsPage::Video;
            case 2:
                return SettingsPage::Audio;
            case 3:
                return SettingsPage::General;
            case 0:
            default:
                return SettingsPage::Input;
            }
        }();
        if (settings_page_ == next_page) {
            return;
        }
        settings_page_ = next_page;
        configuration_.frontend.settings_page_index = index;
        save_configuration_state();
        refresh_settings_dialog_sections();
    });
    tabs_row->append(settings_tabs_);
    tabs_row->append(Spacer::create());
    content->append(tabs_row);

    settings_page_slot_ = ContentSlot::create();
    settings_page_slot_->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    settings_page_slot_->set_vertical_size_policy(nk::SizePolicy::Expanding);
    settings_page_slot_->set_vertical_stretch(1);
    content->append(settings_page_slot_);

    settings_footer_slot_ = ContentSlot::create();
    settings_footer_slot_->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    settings_footer_slot_->set_margin({4.0F, 0.0F, 0.0F, 0.0F});
    content->append(settings_footer_slot_);

    refresh_settings_dialog_sections();
    // A width constraint does not add an empty layout row or shift the
    // content column relative to the dialog's title and footer.
    return content;
}

std::shared_ptr<nk::Widget> MapperBusGuiController::build_settings_page_content() {
    live_microphone_status_.reset();
    auto page = Box::vertical(16.0F);
    page->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    if (settings_page_ == SettingsPage::General) {
        input_test_label_.reset();
        auto hardware_group = SettingsGroup::create("Hardware");
        hardware_group->set_horizontal_size_policy(nk::SizePolicy::Expanding);
        const auto identity = session_->game_identity();
        const bool remembered = configuration_.game_controllers.contains(identity);
        auto remember = nk::Switch::create();
        remember->set_active(remembered);
        remember->set_sensitive(!identity.empty());
        remember->ensure_accessible().set_name("Remember for this game");
        (void)remember->on_toggled().connect(
            [this](bool active) { remember_game_controller_hardware(active); });
        hardware_group->add(pref_row(
            "Remember for this game",
            remember,
            identity.empty() ? "Open a game to save its controller hardware settings."
            : remembered
                ? "Changes below apply only to this game. Turn off to use global defaults."
                : "Changes below update global defaults. Turn on to save only for this game."));
        const bool adapter = actions_->snapshot().controller_mode != core::ControllerMode::Standard;
        auto mode_combo = nk::ComboBox::create();
        mode_combo->set_items({"Standard", "Four Score", "Hori 4 Players"});
        mode_combo->set_selected_index(static_cast<int>(actions_->snapshot().controller_mode));
        mode_combo->ensure_accessible().set_name("Controller mode");
        (void)mode_combo->on_selection_changed().connect([this](int index) {
            app::ControllerHardwareOverrides change;
            change.mode = index == 2   ? core::ControllerMode::HoriFourPlayer
                          : index == 1 ? core::ControllerMode::FourScore
                                       : core::ControllerMode::Standard;
            change_controller_hardware(change);
        });
        hardware_group->add(
            pref_row("Controller mode", mode_combo, "NES Four Score or Famicom Hori adapter."));
        auto wiring_combo = nk::ComboBox::create();
        wiring_combo->set_items({"NES", "Original RF Famicom"});
        wiring_combo->set_selected_index(
            actions_->snapshot().controller_wiring == core::ControllerWiring::RfFamicom ? 1 : 0);
        wiring_combo->ensure_accessible().set_name("Controller wiring");
        (void)wiring_combo->on_selection_changed().connect([this](int index) {
            app::ControllerHardwareOverrides change;
            change.wiring =
                index == 1 ? core::ControllerWiring::RfFamicom : core::ControllerWiring::Nes;
            change_controller_hardware(change);
        });
        hardware_group->add(pref_row(
            "Controller wiring", wiring_combo, "RF built-in pad 2 has no Start or Select."));
        auto timing_combo = nk::ComboBox::create();
        timing_combo->set_items({"NES / AV Famicom", "Original RF Famicom"});
        timing_combo->set_selected_index(
            actions_->snapshot().controller_timing == core::ControllerTiming::RfFamicom ? 1 : 0);
        timing_combo->ensure_accessible().set_name("Controller timing");
        (void)timing_combo->on_selection_changed().connect([this](int index) {
            app::ControllerHardwareOverrides change;
            change.timing = index == 1 ? core::ControllerTiming::RfFamicom
                                       : core::ControllerTiming::NesAvFamicom;
            change_controller_hardware(change);
        });
        hardware_group->add(
            pref_row("Controller timing", timing_combo, "Controller ports in NTSC mode."));
        for (int port = 0; port < 2; ++port) {
            auto attached = nk::Switch::create();
            attached->set_sensitive(!adapter);
            attached->set_active((actions_->snapshot().expansion_controllers & (1U << port)) != 0);
            attached->ensure_accessible().set_name("External controller " +
                                                   std::to_string(port + 1));
            (void)attached->on_toggled().connect([this, port](bool active) {
                const auto mask = static_cast<core::Byte>(1U << port);
                auto ports = actions_->snapshot().expansion_controllers;
                ports = active ? static_cast<core::Byte>(ports | mask)
                               : static_cast<core::Byte>(ports & ~mask);
                change_controller_hardware({.expansion_controllers = ports});
            });
            hardware_group->add(
                pref_row("External controller " + std::to_string(port + 1),
                         attached,
                         adapter ? "Available in Standard controller mode."
                                 : "Famicom expansion pad; bindings are under Input > External " +
                                       std::to_string(port + 1) + "."));
        }
        page->append(hardware_group);
        auto bios_group = SettingsGroup::create("BIOS");
        bios_group->set_horizontal_size_policy(nk::SizePolicy::Expanding);
        const auto bios_path = configuration_.fds_bios_path.empty()
                                   ? app::mapperbus_data_directory() / "bios" / "disksys.rom"
                                   : std::filesystem::path(configuration_.fds_bios_path);
        auto bios_status = nk::Label::create(settings_bios_status_text_);
        bios_status->set_wrapping(true);
        bios_status->set_visible(!settings_bios_status_text_.empty());
        settings_bios_status_ = bios_status;
        auto browse = nk::Button::create("Choose BIOS…");
        auto bios_row = pref_row("Famicom Disk System", browse, bios_path.filename().string());
        bios_row->ensure_accessible().set_description(bios_path.string());
        browse->ensure_accessible().set_name("Choose FDS BIOS");
        browse->ensure_accessible().set_description(bios_path.string());
        const std::weak_ptr<nk::PreferencesRow> weak_bios_row = bios_row;
        (void)browse->on_clicked().connect(
            [this, weak_bios_row] { choose_settings_bios(weak_bios_row); });
        bios_group->add(bios_row);
        page->append(bios_group);
        page->append(bios_status);
    } else if (settings_page_ == SettingsPage::Input) {
        auto player_selector = nk::SegmentedControl::create();
        const auto mode = actions_->snapshot().controller_mode;
        const int profile_count =
            mode == core::ControllerMode::HoriFourPlayer ? platform::kInputProfileCount : 4;
        std::vector<std::string> profile_names;
        for (int player = 0; player < profile_count; ++player)
            profile_names.push_back(input_profile_name(player, mode));
        settings_input_player_ = std::clamp(settings_input_player_, 0, profile_count - 1);
        player_selector->set_segments(profile_names);
        player_selector->set_selected_index(settings_input_player_);
        player_selector->ensure_accessible().set_name("Input player");
        (void)player_selector->on_selection_changed().connect([this, profile_count](int player) {
            settings_input_player_ = std::clamp(player, 0, profile_count - 1);
            refresh_settings_dialog_sections();
        });
        page->append(player_selector);
        const bool gamepad_support =
            input_backend_->player_input(settings_input_player_).gamepad_support_available();
        const int gamepad_count =
            input_backend_->player_input(settings_input_player_).gamepad_device_count();
        const bool gamepad_plugged_in =
            input_backend_->player_input(settings_input_player_).gamepad_connected();
        const bool gamepad_enabled =
            input_backend_->player_input(settings_input_player_).gamepad_config().enabled;
        const bool gamepad_available = gamepad_support && gamepad_enabled && gamepad_plugged_in;
        const std::string gamepad_state = !gamepad_support      ? "Unavailable"
                                          : !gamepad_enabled    ? "Disabled"
                                          : !gamepad_plugged_in ? "Not connected"
                                                                : "";
        const std::string gamepad_help =
            input_backend_->player_input(settings_input_player_).gamepad_status_text();

        auto setup_group = SettingsGroup::create(
            mode == core::ControllerMode::Standard ? "Controller setup" : "Four-player setup");
        setup_group->set_horizontal_size_policy(nk::SizePolicy::Expanding);
        const auto identity = session_->game_identity();
        const bool remembered = configuration_.game_gamepads.contains(identity);
        auto remember = nk::Switch::create();
        remember->set_active(remembered);
        remember->set_sensitive(!identity.empty());
        (void)remember->on_toggled().connect(
            [this](bool active) { remember_game_assignments(active); });
        setup_group->add(pref_row(
            "Remember assignments for this game",
            remember,
            identity.empty() ? "Open a game to remember its player assignments."
            : remembered
                ? "Device choices and enabled switches are saved for this game. Bindings stay "
                  "shared."
                : "Device choices use global defaults. Turn on to keep this game's player order."));
        remember->ensure_accessible().set_name("Remember assignments for this game");
        if (mode == core::ControllerMode::HoriFourPlayer) {
            auto configure = nk::Button::create("Configure Four Gamepads");
            configure->set_sensitive(gamepad_support);
            (void)configure->on_clicked().connect([this] {
                update_configuration_from_state();
                for (int player = 2; player < platform::kInputProfileCount; ++player) {
                    auto& input = input_backend_->player_input(player);
                    input.set_gamepad_index(player - 2);
                    input.set_gamepad_enabled(true);
                }
                set_message("Hori 1–4 assigned to Gamepads 1–4. Button bindings retained.");
                save_configuration_state();
                refresh_ui();
                refresh_settings_dialog_sections();
            });
            auto setup_row =
                pref_row("Hori 1–4",
                         configure,
                         gamepad_support ? "Enable Gamepads 1–4."
                                         : "Gamepad support is unavailable in this build.");
            configure->ensure_accessible().set_name("Configure Four Hori Gamepads");
            configure->ensure_accessible().set_description(
                "Assign and enable Gamepads 1–4 for Hori 1–4. Keep bindings and deadzones.");
            setup_group->add(setup_row);
        }
        auto assign_by_button = nk::Button::create("Assign by Button…");
        assign_by_button->set_sensitive(gamepad_support);
        (void)assign_by_button->on_clicked().connect([this] { open_gamepad_assignment(); });
        const auto assignment_count = NodalKitInput::gamepad_assignment_profiles(
                                          mode, actions_->snapshot().expansion_controllers)
                                          .size();
        auto by_button_row = pref_row("Player order",
                                      assign_by_button,
                                      "Assign " + std::to_string(assignment_count) +
                                          " controllers in player order.");
        assign_by_button->ensure_accessible().set_name("Assign Gamepads by Button");
        setup_group->add(by_button_row);
        auto monitor = nk::Button::create("Test All Controllers…");
        (void)monitor->on_clicked().connect([this] { open_input_monitor(); });
        setup_group->add(
            pref_row("Input monitor", monitor, "See devices, held bindings and shared gamepads."));
        monitor->ensure_accessible().set_name("Test All Controllers");
        page->append(setup_group);
        const auto profiles = input_backend_->monitor_profiles();
        const auto active_players =
            active_controller_profiles(mode, actions_->snapshot().expansion_controllers);
        for (const int player : active_players) {
            const auto& profile = profiles[player];
            if (profile.connection == InputMonitorConnection::Connected)
                page->append(SecondaryText::create(
                    input_profile_name(player, mode) + " — " +
                    (profile.device_name.empty() ? "Gamepad" : profile.device_name)));
        }

        for (const auto& name : input_backend_->unassigned_gamepads(active_players))
            page->append(SecondaryText::create("Unassigned — " + name));

        auto bindings = Box::vertical(6.0F);
        bindings->set_horizontal_size_policy(nk::SizePolicy::Expanding);
        bindings->append(SectionTitle::create("Bindings", true));
        input_test_label_ = SecondaryText::create(input_test_status_text());
        bindings->append(input_test_label_);
        auto table = InputBindingTable::create(gamepad_state);
        for (const auto button : kBindingOrder) {
            table->add_binding(
                button_name(button),
                key_label(input_backend_->player_input(settings_input_player_).binding(button)),
                gamepad_control_label(
                    input_backend_->player_input(settings_input_player_).gamepad_binding(button)),
                [this, button] { open_rebind_dialog(RebindDevice::Keyboard, button); },
                [this, button] { open_rebind_dialog(RebindDevice::Gamepad, button); },
                gamepad_available,
                gamepad_help);
        }
        bindings->append(table);
        bindings->append(
            SecondaryText::create("Microphone: hold to simulate sound with RF Famicom wiring."));
        page->append(bindings);

        auto microphone_group = SettingsGroup::create("Live microphone");
        auto capture_switch = nk::Switch::create();
        capture_switch->set_active(configuration_.microphone.enabled);
        (void)capture_switch->on_toggled().connect([this](bool enabled) {
            configuration_.microphone.enabled = enabled;
            session_->configure_live_microphone(configuration_.microphone);
            save_configuration_state();
            refresh_settings_dialog_sections();
        });
        microphone_group->add(
            pref_row("Capture input",
                     capture_switch,
                     "Feeds host sound to the RF Famicom microphone or a supported cartridge."));
        std::vector<std::string> device_names{""};
        auto devices = session_->live_microphone().devices();
        if (devices)
            device_names.insert(device_names.end(), devices->begin(), devices->end());
        if (!configuration_.microphone.device.empty() &&
            std::ranges::find(device_names, configuration_.microphone.device) == device_names.end())
            device_names.push_back(configuration_.microphone.device);
        auto capture_device_labels = device_names;
        capture_device_labels[0] = "System default";
        auto device_combo = nk::ComboBox::create();
        device_combo->set_items(capture_device_labels);
        const auto selected = std::ranges::find(device_names, configuration_.microphone.device);
        device_combo->set_selected_index(static_cast<int>(selected - device_names.begin()));
        (void)device_combo->on_selection_changed().connect([this, device_names](int index) {
            if (index < 0 || static_cast<std::size_t>(index) >= device_names.size())
                return;
            configuration_.microphone.device = device_names[static_cast<std::size_t>(index)];
            session_->configure_live_microphone(configuration_.microphone);
            save_configuration_state();
            refresh_settings_dialog_sections();
        });
        microphone_group->add(pref_row("Input device", device_combo));
        auto sensitivity = nk::Slider::create();
        sensitivity->ensure_accessible().set_name("Microphone sensitivity");
        sensitivity->set_range(1.0, 100.0);
        sensitivity->set_step(1.0);
        sensitivity->set_value(configuration_.microphone.sensitivity);
        (void)sensitivity->on_value_changed().connect([this](double value) {
            configuration_.microphone.sensitivity =
                std::clamp(static_cast<int>(std::lround(value)), 1, 100);
            session_->configure_live_microphone(configuration_.microphone);
            save_configuration_state();
        });
        microphone_group->add(pref_row("Sensitivity",
                                       FixedWidthSlot::create(180.0F, sensitivity),
                                       "Raise to detect quieter sounds."));
        auto microphone_audio = nk::Switch::create();
        microphone_audio->set_active(configuration_.microphone.audio_enabled);
        (void)microphone_audio->on_toggled().connect([this](bool enabled) {
            configuration_.microphone.audio_enabled = enabled;
            session_->configure_live_microphone(configuration_.microphone);
            save_configuration_state();
        });
        microphone_group->add(pref_row("Microphone audio",
                                       microphone_audio,
                                       "Play captured sound. Headphones avoid feedback."));
        auto microphone_volume = nk::Slider::create();
        microphone_volume->ensure_accessible().set_name("Microphone volume");
        microphone_volume->set_range(0.0, 100.0);
        microphone_volume->set_step(1.0);
        microphone_volume->set_value(configuration_.microphone.volume_percent);
        (void)microphone_volume->on_value_changed().connect([this](double value) {
            configuration_.microphone.volume_percent =
                std::clamp(static_cast<int>(std::lround(value)), 0, 100);
            session_->configure_live_microphone(configuration_.microphone);
            save_configuration_state();
        });
        microphone_group->add(pref_row("Microphone volume",
                                       FixedWidthSlot::create(180.0F, microphone_volume),
                                       "Requires Capture input."));
        auto retry = nk::Button::create("Retry / Refresh Devices");
        (void)retry->on_clicked().connect([this] {
            session_->retry_live_microphone();
            refresh_settings_dialog_sections();
        });
        microphone_group->add(pref_row("Connection", retry));
        page->append(microphone_group);
        live_microphone_status_ = nk::Label::create(session_->live_microphone().status());
        live_microphone_status_->set_wrapping(true);
        live_microphone_status_->set_horizontal_size_policy(nk::SizePolicy::Expanding);
        page->append(live_microphone_status_);
        if (!devices)
            page->append(SecondaryText::create(devices.error()));

        auto turbo_group = SettingsGroup::create("Turbo");
        auto turbo_speed = nk::SegmentedControl::create();
        turbo_speed->set_segments({"Slow", "Normal", "Fast"});
        const int period = configuration_.input.turbo_period_frames;
        turbo_speed->set_selected_index(period == 6 ? 0 : period == 2 ? 2 : 1);
        (void)turbo_speed->on_selection_changed().connect([this](int index) {
            const int frames = index == 0 ? 6 : index == 2 ? 2 : 4;
            configuration_.input.turbo_period_frames = frames;
            session_->set_turbo_period(frames);
            save_configuration_state();
            set_message("Turbo speed updated.");
        });
        turbo_group->add(pref_row(
            "Speed",
            turbo_speed,
            "Hold Turbo A or Turbo B for repeated presses. Use Slow if a game misses presses."));
        page->append(turbo_group);

        if (gamepad_support) {
            auto controller_group = SettingsGroup::create("Controller");
            controller_group->set_horizontal_size_policy(nk::SizePolicy::Expanding);
            auto enabled_switch = nk::Switch::create();
            enabled_switch->set_active(gamepad_enabled);
            (void)enabled_switch->on_toggled().connect([this](bool active) {
                input_backend_->player_input(settings_input_player_).set_gamepad_enabled(active);
                save_configuration_state();
                set_message(active ? "Gamepad input enabled." : "Gamepad input disabled.");
                refresh_ui();
                refresh_settings_dialog_sections();
            });
            controller_group->add(
                pref_row("Gamepad input", enabled_switch, gamepad_available ? "" : gamepad_help));

            if (gamepad_enabled && gamepad_count > 0) {
                auto index_combo = nk::ComboBox::create();
                auto device_labels =
                    input_backend_->player_input(settings_input_player_).gamepad_device_labels();
                index_combo->set_items(device_labels);
                index_combo->set_selected_index(
                    std::clamp(input_backend_->player_input(settings_input_player_)
                                   .gamepad_config()
                                   .gamepad_index,
                               0,
                               std::max(0, static_cast<int>(device_labels.size()) - 1)));
                // Nothing to choose until a device is actually connected.
                index_combo->set_sensitive(gamepad_enabled);
                (void)index_combo->on_selection_changed().connect([this](int index) {
                    input_backend_->player_input(settings_input_player_).set_gamepad_index(index);
                    save_configuration_state();
                    set_message("Preferred gamepad updated.");
                    refresh_ui();
                    refresh_settings_dialog_sections();
                });
                controller_group->add(pref_row("Preferred device", index_combo));

                auto assign_device = nk::Button::create("Use Selected Gamepad");
                (void)assign_device->on_clicked().connect(
                    [this, weak_combo = std::weak_ptr<nk::ComboBox>(index_combo)] {
                        const auto combo = weak_combo.lock();
                        if (!combo)
                            return;
                        input_backend_->player_input(settings_input_player_)
                            .set_gamepad_index(combo->selected_index());
                        set_message("Selected gamepad assigned. Button bindings retained.");
                        save_configuration_state();
                        refresh_ui();
                        refresh_settings_dialog_sections();
                    });
                auto assignment_row =
                    pref_row("Assignment", assign_device, "Confirm this player's controller.");
                assign_device->ensure_accessible().set_name("Use Selected Gamepad");
                controller_group->add(assignment_row);

                auto deadzone_control = nk::SegmentedControl::create();
                deadzone_control->set_segments(owned_labels(kGamepadDeadzoneLabels));
                deadzone_control->set_selected_index(
                    gamepad_deadzone_index(input_backend_->player_input(settings_input_player_)
                                               .gamepad_config()
                                               .axis_deadzone));
                deadzone_control->set_sensitive(gamepad_enabled);
                (void)deadzone_control->on_selection_changed().connect([this](int index) {
                    input_backend_->player_input(settings_input_player_)
                        .set_gamepad_deadzone(gamepad_deadzone_for_index(index));
                    save_configuration_state();
                    set_message("Gamepad deadzone set to " +
                                std::string(kGamepadDeadzoneLabels[static_cast<std::size_t>(
                                    std::clamp(index, 0, 3))]) +
                                ".");
                    refresh_ui();
                });
                controller_group->add(pref_row("Deadzone", deadzone_control));
            }
            page->append(controller_group);
            if (gamepad_enabled && !gamepad_plugged_in &&
                !input_backend_->player_input(settings_input_player_)
                     .gamepad_config()
                     .identity.guid.empty()) {
                auto assignment_status = nk::Label::create(gamepad_help);
                assignment_status->set_wrapping(true);
                assignment_status->set_horizontal_size_policy(nk::SizePolicy::Expanding);
                page->append(assignment_status);
            }
        }
    } else if (settings_page_ == SettingsPage::Video) {
        input_test_label_.reset();
        page->append(SecondaryText::create("Choose how the picture and the window look."));

        auto display_group = SettingsGroup::create("Display");
        display_group->set_horizontal_size_policy(nk::SizePolicy::Expanding);

        auto scale_combo = nk::ComboBox::create();
        scale_combo->set_items(owned_labels(kPreviewScaleLabels));
        scale_combo->set_selected_index(preview_scale_index(preview_scale_option_));
        (void)scale_combo->on_selection_changed().connect([this](int index) {
            const auto option = preview_scale_for_index(index);
            set_preview_scale_option(option);
            save_configuration_state();
            set_message(preview_scale_description(option));
        });
        display_group->add(pref_row("Scale", scale_combo));

        auto fit_combo = nk::ComboBox::create();
        fit_combo->set_items(owned_labels(kPictureFitLabels));
        fit_combo->set_selected_index(picture_fit_index(picture_fit_option_));
        (void)fit_combo->on_selection_changed().connect([this](int index) {
            const auto option = picture_fit_for_index(index);
            set_picture_fit_option(option);
            save_configuration_state();
            set_message(picture_fit_description(option));
        });
        display_group->add(pref_row("Picture fit", fit_combo));

        auto density_combo = nk::ComboBox::create();
        density_combo->set_items(owned_labels(kDensityLabels));
        density_combo->set_selected_index(density_index(app_.theme_selection().density));
        (void)density_combo->on_selection_changed().connect([this](int index) {
            auto selection = app_.theme_selection();
            selection.density = density_for_index(index);
            app_.set_theme_selection(selection);
            style_welcome_button(app_);
            save_configuration_state();
            set_message("Interface density updated.");
            app_.event_loop().post([this] { refresh_settings_dialog_sections(); },
                                   "mapperbus.settings-density");
        });
        display_group->add(pref_row("Density", density_combo));

        auto region_combo = nk::ComboBox::create();
        region_combo->set_items({"Automatic", "NTSC", "PAL", "Hybrid"});
        const auto region_index = [this] {
            switch (configuration_.frontend.region) {
            case app::RegionPreference::Ntsc:
                return 1;
            case app::RegionPreference::Pal:
                return 2;
            case app::RegionPreference::Dendy:
                return 3;
            case app::RegionPreference::Automatic:
                break;
            }
            return 0;
        }();
        region_combo->set_selected_index(region_index);
        (void)region_combo->on_selection_changed().connect([this](int index) {
            switch (index) {
            case 1:
                configuration_.frontend.region = app::RegionPreference::Ntsc;
                break;
            case 2:
                configuration_.frontend.region = app::RegionPreference::Pal;
                break;
            case 3:
                configuration_.frontend.region = app::RegionPreference::Dendy;
                break;
            case 0:
            default:
                configuration_.frontend.region = app::RegionPreference::Automatic;
                break;
            }
            apply_region_preference();
            save_configuration_state();
            set_message(configuration_.frontend.region == app::RegionPreference::Automatic
                            ? "Region follows the cartridge."
                            : "Region set to " + region_name(actions_->snapshot().region) + ".");
            refresh_ui();
        });
        display_group->add(pref_row("Region", region_combo, "Automatic follows the cartridge."));

        display_group->add(pref_value_row(
            "Platform Theme", platform_family_name(app_.system_preferences().platform_family)));
        display_group->add(pref_value_row("Renderer", video_features_text()));
        page->append(display_group);
    } else {
        input_test_label_.reset();
        page->append(SecondaryText::create("Set the volume and the sound."));

        auto audio_group = SettingsGroup::create("Audio Output");
        audio_group->set_horizontal_size_policy(nk::SizePolicy::Expanding);

        auto mute_switch = nk::Switch::create();
        mute_switch->set_active(audio_backend_->is_muted());
        (void)mute_switch->on_toggled().connect([this](bool active) {
            audio_backend_->set_muted(active);
            save_configuration_state();
            set_message(active ? "Audio muted." : "Audio output restored.");
            refresh_ui();
        });
        audio_group->add(pref_row("Mute", mute_switch));

        auto volume_slider = nk::Slider::create();
        volume_slider->ensure_accessible().set_name("Volume");
        volume_slider->set_range(0.0, 100.0);
        volume_slider->set_step(5.0);
        volume_slider->set_value(static_cast<double>(configuration_.frontend.audio_volume_percent));
        volume_slider->set_horizontal_size_policy(nk::SizePolicy::Expanding);
        (void)volume_slider->on_value_changed().connect([this](double value) {
            const int percent = std::clamp(static_cast<int>(std::lround(value)), 0, 100);
            if (percent == configuration_.frontend.audio_volume_percent) {
                return;
            }
            configuration_.frontend.audio_volume_percent = percent;
            audio_backend_->set_volume(static_cast<float>(percent) / 100.0F);
            save_configuration_state();
        });
        audio_group->add(pref_row("Volume", FixedWidthSlot::create(180.0F, volume_slider)));

        auto sample_rate_combo = nk::ComboBox::create();
        sample_rate_combo->set_items(owned_labels(kAudioSampleRateLabels));
        sample_rate_combo->set_selected_index(
            audio_sample_rate_index(configuration_.audio.sample_rate));
        (void)sample_rate_combo->on_selection_changed().connect([this](int index) {
            configuration_.audio.sample_rate = audio_sample_rate_for_index(index);
            apply_audio_settings_change("Audio sample rate updated.");
        });
        audio_group->add(pref_row("Sample rate", sample_rate_combo));

        auto resampling_control = nk::SegmentedControl::create();
        resampling_control->set_segments(owned_labels(kAudioResamplingLabels));
        resampling_control->set_selected_index(
            audio_resampling_index(configuration_.audio.resampling));
        (void)resampling_control->on_selection_changed().connect([this](int index) {
            configuration_.audio.resampling = audio_resampling_for_index(index);
            apply_audio_settings_change("Audio resampling updated.");
        });
        audio_group->add(pref_row("Resampling", resampling_control));

        auto filter_mode_combo = nk::ComboBox::create();
        filter_mode_combo->set_items(owned_labels(kAudioFilterModeLabels));
        filter_mode_combo->set_selected_index(
            audio_filter_mode_index(configuration_.audio.filter_mode));
        (void)filter_mode_combo->on_selection_changed().connect([this](int index) {
            configuration_.audio.filter_mode = audio_filter_mode_for_index(index);
            apply_audio_settings_change("Audio filter mode updated.");
        });
        audio_group->add(pref_row("Filter", filter_mode_combo));

        auto filter_profile_control = nk::SegmentedControl::create();
        filter_profile_control->set_segments(owned_labels(kAudioFilterProfileLabels));
        filter_profile_control->set_selected_index(
            audio_filter_profile_index(configuration_.audio.filter_profile));
        (void)filter_profile_control->on_selection_changed().connect([this](int index) {
            configuration_.audio.filter_profile = audio_filter_profile_for_index(index);
            apply_audio_settings_change("Audio filter profile updated.");
        });
        audio_group->add(pref_row("Console", filter_profile_control));

        auto stereo_control = nk::SegmentedControl::create();
        stereo_control->set_segments(owned_labels(kAudioStereoLabels));
        stereo_control->set_selected_index(audio_stereo_index(configuration_.audio.stereo_mode));
        (void)stereo_control->on_selection_changed().connect([this](int index) {
            configuration_.audio.stereo_mode = audio_stereo_for_index(index);
            apply_audio_settings_change("Audio channel mode updated.");
        });
        audio_group->add(pref_row("Channels", stereo_control));

        auto dither_switch = nk::Switch::create();
        dither_switch->set_active(configuration_.audio.dithering_enabled);
        (void)dither_switch->on_toggled().connect([this](bool active) {
            configuration_.audio.dithering_enabled = active;
            apply_audio_settings_change(active ? "Audio dithering enabled."
                                               : "Audio dithering disabled.");
        });
        audio_group->add(pref_row("Dithering", dither_switch));

        auto mixing_control = nk::SegmentedControl::create();
        mixing_control->set_segments(owned_labels(kAudioExpansionMixingLabels));
        mixing_control->set_selected_index(
            audio_expansion_mixing_index(configuration_.audio.expansion_mixing));
        (void)mixing_control->on_selection_changed().connect([this](int index) {
            configuration_.audio.expansion_mixing = audio_expansion_mixing_for_index(index);
            apply_audio_settings_change("Expansion audio mixing updated.");
        });
        audio_group->add(pref_row("Extra audio", mixing_control));

        std::string backend_text = std::string(audio_backend_->status_text());
        if (backend_text.starts_with("Audio: ")) {
            backend_text = backend_text.substr(7);
        }
        audio_group->add(pref_value_row("Backend", std::move(backend_text)));
        page->append(audio_group);
    }

    return page;
}

std::shared_ptr<nk::Widget> MapperBusGuiController::build_settings_footer_content() {
    auto container = Box::vertical(6.0F);
    container->set_horizontal_size_policy(nk::SizePolicy::Expanding);

    settings_save_label_ = nk::Label::create(settings_save_status_);
    settings_save_label_->set_wrapping(true);
    settings_save_label_->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    container->append(settings_save_label_);
    settings_save_retry_ = nk::Button::create("Retry Settings Save");
    settings_save_retry_->set_visible(configuration_saves_enabled_ &&
                                      !configuration_saver_.error().empty());
    settings_save_retry_->set_sensitive(!configuration_saver_.busy());
    (void)settings_save_retry_->on_clicked().connect([this] { retry_configuration_save(); });
    container->append(settings_save_retry_);

    auto footer = Box::horizontal(12.0F);
    footer->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    if (settings_page_ == SettingsPage::Input) {
        auto restore_keyboard = nk::Button::create("Keyboard Defaults");
        restore_keyboard->add_style_class("flat");
        restore_keyboard->ensure_accessible().set_name("Restore Keyboard Defaults");
        (void)restore_keyboard->on_clicked().connect([this] {
            input_backend_->player_input(settings_input_player_).reset_default_bindings();
            save_configuration_state();
            set_message("Restored default keyboard bindings.");
            refresh_ui();
            refresh_settings_dialog_sections();
        });
        footer->append(restore_keyboard);

        auto restore_gamepad = nk::Button::create("Gamepad Defaults");
        restore_gamepad->add_style_class("flat");
        restore_gamepad->ensure_accessible().set_name("Restore Gamepad Defaults");
        restore_gamepad->set_sensitive(
            input_backend_->player_input(settings_input_player_).gamepad_support_available());
        (void)restore_gamepad->on_clicked().connect([this] {
            input_backend_->player_input(settings_input_player_).reset_default_gamepad_bindings();
            save_configuration_state();
            set_message("Restored default gamepad bindings.");
            refresh_ui();
            refresh_settings_dialog_sections();
        });
        footer->append(restore_gamepad);
    }
    footer->append(Spacer::create());
    auto close_button = nk::Button::create("Close");
    (void)close_button->on_clicked().connect([this] { close_settings(); });
    footer->append(close_button);
    container->append(footer);

    return container;
}

void MapperBusGuiController::refresh_settings_dialog_sections() {
    if (machine_worker_active())
        return;
    if (!settings_dialog_ && !settings_window_) {
        return;
    }
    cancel_settings_bios();

    const auto page_index = [this]() {
        switch (settings_page_) {
        case SettingsPage::Video:
            return 1;
        case SettingsPage::Audio:
            return 2;
        case SettingsPage::General:
            return 3;
        case SettingsPage::Input:
        default:
            return 0;
        }
    };

    if (settings_tabs_) {
        settings_tabs_->set_selected_index(page_index());
    }
    if (settings_window_) {
        const std::array<std::string_view, 4> names{"Input", "Video", "Audio", "General"};
        settings_window_->set_title(std::string(names[page_index()]) + " — Settings");
    }
    if (settings_page_slot_) {
        constexpr float kSettingsPageMaxHeight = 520.0F;
        // Keep the reading position within a page, but start a freshly
        // switched page at the top instead of inheriting the old offset.
        const bool same_page_as_before = settings_built_page_ == settings_page_;
        settings_built_page_ = settings_page_;
        const float previous_h_offset =
            same_page_as_before && settings_scroll_area_ ? settings_scroll_area_->h_offset() : 0.0F;
        const float previous_v_offset =
            same_page_as_before && settings_scroll_area_ ? settings_scroll_area_->v_offset() : 0.0F;
        auto page = build_settings_page_content();
        page->set_horizontal_size_policy(nk::SizePolicy::Expanding);
        page->set_horizontal_stretch(1);
        page->set_vertical_size_policy(nk::SizePolicy::Preferred);
        page->set_vertical_stretch(0);

        // Keep the scrollbar lane outside the content column. The matching
        // bleed below cancels this inset so cards retain equal outer margins.
        auto padded = PaddingSlot::create({0.0F, 24.0F, 4.0F, 0.0F}, std::move(page));
        padded->set_horizontal_size_policy(nk::SizePolicy::Expanding);
        padded->set_vertical_size_policy(nk::SizePolicy::Preferred);
        padded->set_vertical_stretch(0);

        auto scroll = rectangular_scroll_area();
        scroll->set_h_scroll_policy(nk::ScrollPolicy::Never);
        scroll->set_v_scroll_policy(nk::ScrollPolicy::Automatic);
        scroll->set_horizontal_size_policy(nk::SizePolicy::Expanding);
        scroll->set_vertical_size_policy(nk::SizePolicy::Expanding);
        scroll->set_vertical_stretch(1);
        scroll->set_content(std::move(padded));
        settings_scroll_area_ = scroll;
        settings_page_slot_->set_child(BoundedHeightSlot::create(
            kSettingsPageMaxHeight, RightBleedSlot::create(24.0F, scroll)));
        settings_scroll_area_->scroll_to(previous_h_offset, previous_v_offset);
        app_.event_loop().post(
            [scroll, previous_h_offset, previous_v_offset] {
                scroll->scroll_to(previous_h_offset, previous_v_offset);
            },
            "mapperbus.settings-scroll-restore");
    }
    if (settings_footer_slot_) {
        settings_footer_slot_->set_child(build_settings_footer_content());
    }
    if (settings_dialog_ && settings_dialog_->is_presented()) {
        settings_dialog_->queue_layout();
        settings_dialog_->queue_redraw();
    }
}

void MapperBusGuiController::open_settings_dialog() {
    if (app_.system_preferences().platform_family == nk::PlatformFamily::MacOS) {
        if (!settings_window_) {
            settings_window_ = std::make_unique<nk::Window>(nk::WindowConfig{
                .title = "Settings",
                .width = 640,
                .height = 660,
            });
            auto content = build_settings_dialog_shell();
            auto root =
                PaddingSlot::create({.top = 20, .right = 20, .bottom = 20, .left = 20}, content);
            settings_window_->set_child(root);
            auto actions = std::make_shared<nk::ActionGroup>();
            auto close = std::make_shared<nk::Action>("settings.close");
            (void)close->on_activated().connect([this] { close_settings(); });
            actions->add(close);
            settings_window_->set_action_group(actions);
            // Let controls consume Escape (for example, to dismiss a dropdown)
            // before treating it as a request to close the Settings window.
            auto keys = std::make_shared<nk::KeyboardController>();
            (void)keys->on_key_pressed().connect([this](int key, int modifiers) {
                if (static_cast<nk::KeyCode>(key) == nk::KeyCode::Escape &&
                    static_cast<nk::Modifiers>(modifiers) == nk::Modifiers::None) {
                    close_settings();
                }
            });
            root->add_controller(std::move(keys));
            settings_window_->add_shortcut({
                .shortcut = {.key_code = static_cast<int>(nk::KeyCode::W),
                             .modifiers = nk::Modifiers::Super},
                .action_name = "settings.close",
            });
            (void)settings_window_->on_close_requested().connect([this] {
                cancel_settings_bios();
                cancel_gamepad_assignment();
                close_input_monitor();
                if (rebind_dialog_) {
                    cancel_rebind_dialog();
                }
            });
        }
        settings_window_->present();
        settings_tabs_->grab_focus();
        return;
    }
    if (settings_dialog_ && settings_dialog_->is_presented()) {
        refresh_settings_dialog_sections();
        return;
    }

    settings_dialog_ = nk::Dialog::create("Settings");
    settings_dialog_->set_content(FixedWidthSlot::create(600.0F, build_settings_dialog_shell()));
    settings_dialog_->set_presentation_style(nk::DialogPresentationStyle::Sheet);
    settings_dialog_->set_minimum_panel_width(640.0F);
    const auto weak_dialog = std::weak_ptr{settings_dialog_};
    (void)settings_dialog_->on_response().connect([this, weak_dialog](nk::DialogResponse) {
        if (const auto dialog = weak_dialog.lock(); !dialog || settings_dialog_ != dialog)
            return;
        cancel_settings_bios();
        app_.event_loop().post(
            [this, weak_dialog] {
                // Reopening Settings before this deferred task runs replaces
                // settings_dialog_; a stale task must not tear down the new
                // dialog's widgets.
                if (const auto dialog = weak_dialog.lock(); !dialog || settings_dialog_ != dialog) {
                    return;
                }
                cancel_gamepad_assignment();
                close_input_monitor();
                settings_tabs_.reset();
                settings_page_slot_.reset();
                settings_footer_slot_.reset();
                settings_scroll_area_.reset();
                input_test_label_.reset();
                settings_save_label_.reset();
                settings_save_retry_.reset();
                settings_dialog_.reset();
                refresh_ui();
                focus_game_surface();
            },
            "mapperbus.settings-dialog-close");
    });
    settings_dialog_->present(window_);
    update_native_toolbar();
}

void MapperBusGuiController::close_settings() {
    cancel_settings_bios();
    if (input_monitor_dialog_) {
        close_input_monitor();
        return;
    }
    if (gamepad_assignment_dialog_) {
        cancel_gamepad_assignment();
        return;
    }
    if (settings_window_) {
        settings_window_->request_close();
    } else if (settings_dialog_) {
        settings_dialog_->close(nk::DialogResponse::Close);
    }
}

nk::Window& MapperBusGuiController::settings_host_window() {
    return settings_window_ && settings_window_->is_visible() ? *settings_window_ : window_;
}

} // namespace mapperbus::frontend
