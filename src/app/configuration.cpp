#include "app/configuration.hpp"

#include <algorithm>
#include <charconv>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>

#include "core/binary_file.hpp"
#include "core/emulator.hpp"
#include "core/logger.hpp"

namespace mapperbus::app {
namespace {

[[nodiscard]] int default_keyboard_code_for_button(platform::InputAction button) {
    switch (button) {
    case platform::InputAction::Rewind:
        return 42; // Backspace
    case platform::InputAction::Microphone:
        return 16; // M
    case platform::InputAction::TurboA:
        return 22; // S
    case platform::InputAction::TurboB:
        return 4; // A
    case platform::InputAction::A:
        return 27; // NodalKit X / USB HID X
    case platform::InputAction::B:
        return 29; // NodalKit Z / USB HID Z
    case platform::InputAction::Select:
        return 229; // Right Shift
    case platform::InputAction::Start:
        return 40; // Return
    case platform::InputAction::Up:
        return 82;
    case platform::InputAction::Down:
        return 81;
    case platform::InputAction::Left:
        return 80;
    case platform::InputAction::Right:
        return 79;
    }

    return 0;
}

[[nodiscard]] bool parse_bool(std::string_view value, bool fallback) {
    const std::string normalized = platform::normalized_token(value);
    if (normalized == "1" || normalized == "true" || normalized == "yes" || normalized == "on") {
        return true;
    }
    if (normalized == "0" || normalized == "false" || normalized == "no" || normalized == "off") {
        return false;
    }
    return fallback;
}

[[nodiscard]] std::optional<int> parse_int_value(std::string_view value) {
    int parsed = 0;
    const auto* begin = value.data();
    const auto* end = value.data() + value.size();
    const auto [cursor, error] = std::from_chars(begin, end, parsed);
    if (error == std::errc{} && cursor == end) {
        return parsed;
    }
    return std::nullopt;
}

[[nodiscard]] std::optional<double> parse_double_value(std::string_view value) {
    double parsed = 0.0;
    const auto* begin = value.data();
    const auto* end = value.data() + value.size();
    const auto [cursor, error] = std::from_chars(begin, end, parsed);
    if (error == std::errc{} && cursor == end) {
        return parsed;
    }
    return std::nullopt;
}

[[nodiscard]] int parse_int(std::string_view value, int fallback, std::string_view key) {
    if (auto parsed = parse_int_value(value)) {
        return *parsed;
    }
    core::logger::warn("Invalid integer for configuration key '{}': '{}'", key, value);
    return fallback;
}

[[nodiscard]] double parse_double(std::string_view value, double fallback, std::string_view key) {
    if (auto parsed = parse_double_value(value)) {
        return *parsed;
    }
    core::logger::warn("Invalid decimal for configuration key '{}': '{}'", key, value);
    return fallback;
}

[[nodiscard]] bool parse_bool_setting(std::string_view value, bool fallback, std::string_view key) {
    const std::string normalized = platform::normalized_token(value);
    if (normalized == "1" || normalized == "true" || normalized == "yes" || normalized == "on" ||
        normalized == "0" || normalized == "false" || normalized == "no" || normalized == "off") {
        return parse_bool(value, fallback);
    }
    core::logger::warn("Invalid boolean for configuration key '{}': '{}'", key, value);
    return fallback;
}

[[nodiscard]] core::ResamplingMode parse_resampling_mode(std::string_view value,
                                                         core::ResamplingMode fallback,
                                                         std::string_view key) {
    const std::string normalized = platform::normalized_token(value);
    if (normalized == "blip" || normalized == "blipbuffer" || normalized == "blip-buffer") {
        return core::ResamplingMode::BlipBuffer;
    }
    if (normalized == "cubic" || normalized == "cubichermite" || normalized == "cubic-hermite") {
        return core::ResamplingMode::CubicHermite;
    }
    core::logger::warn("Invalid resampling mode for configuration key '{}': '{}'", key, value);
    return fallback;
}

[[nodiscard]] core::FilterMode parse_filter_mode(std::string_view value,
                                                 core::FilterMode fallback,
                                                 std::string_view key) {
    const std::string normalized = platform::normalized_token(value);
    if (normalized == "accurate" || normalized == "hardwareaccurate" ||
        normalized == "hardware-accurate") {
        return core::FilterMode::HardwareAccurate;
    }
    if (normalized == "enhanced") {
        return core::FilterMode::Enhanced;
    }
    if (normalized == "unfiltered" || normalized == "off") {
        return core::FilterMode::Unfiltered;
    }
    core::logger::warn("Invalid filter mode for configuration key '{}': '{}'", key, value);
    return fallback;
}

[[nodiscard]] core::FilterProfile parse_filter_profile(std::string_view value,
                                                       core::FilterProfile fallback,
                                                       std::string_view key) {
    const std::string normalized = platform::normalized_token(value);
    if (normalized == "nes") {
        return core::FilterProfile::NES;
    }
    if (normalized == "famicom") {
        return core::FilterProfile::Famicom;
    }
    core::logger::warn("Invalid filter profile for configuration key '{}': '{}'", key, value);
    return fallback;
}

[[nodiscard]] core::StereoMode parse_stereo_mode(std::string_view value,
                                                 core::StereoMode fallback,
                                                 std::string_view key) {
    const std::string normalized = platform::normalized_token(value);
    if (normalized == "mono") {
        return core::StereoMode::Mono;
    }
    if (normalized == "stereo" || normalized == "pseudostereo" || normalized == "pseudo-stereo") {
        return core::StereoMode::PseudoStereo;
    }
    core::logger::warn("Invalid stereo mode for configuration key '{}': '{}'", key, value);
    return fallback;
}

[[nodiscard]] core::ExpansionMixingMode parse_expansion_mixing_mode(
    std::string_view value, core::ExpansionMixingMode fallback, std::string_view key) {
    const std::string normalized = platform::normalized_token(value);
    if (normalized == "simple" || normalized == "simplesum" || normalized == "simple-sum") {
        return core::ExpansionMixingMode::SimpleSum;
    }
    if (normalized == "resistance" || normalized == "resistancemodeled" ||
        normalized == "resistance-modeled") {
        return core::ExpansionMixingMode::ResistanceModeled;
    }
    core::logger::warn(
        "Invalid expansion mixing mode for configuration key '{}': '{}'", key, value);
    return fallback;
}

[[nodiscard]] std::string resampling_mode_token(core::ResamplingMode mode) {
    return mode == core::ResamplingMode::CubicHermite ? "cubic" : "blip";
}

[[nodiscard]] std::string filter_mode_token(core::FilterMode mode) {
    switch (mode) {
    case core::FilterMode::HardwareAccurate:
        return "accurate";
    case core::FilterMode::Enhanced:
        return "enhanced";
    case core::FilterMode::Unfiltered:
    default:
        return "unfiltered";
    }
}

[[nodiscard]] std::string filter_profile_token(core::FilterProfile profile) {
    return profile == core::FilterProfile::Famicom ? "famicom" : "nes";
}

[[nodiscard]] std::string stereo_mode_token(core::StereoMode mode) {
    return mode == core::StereoMode::PseudoStereo ? "pseudo-stereo" : "mono";
}

[[nodiscard]] std::string expansion_mixing_token(core::ExpansionMixingMode mode) {
    return mode == core::ExpansionMixingMode::ResistanceModeled ? "resistance" : "simple";
}

[[nodiscard]] RegionPreference parse_region_preference(std::string_view value) {
    const std::string token = platform::normalized_token(value);
    if (token == "ntsc") {
        return RegionPreference::Ntsc;
    }
    if (token == "pal") {
        return RegionPreference::Pal;
    }
    if (token == "hybrid" || token == "dendy") {
        return RegionPreference::Dendy;
    }
    if (token != "auto" && token != "automatic" && !token.empty()) {
        core::logger::warn("Invalid region preference '{}'; using automatic", value);
    }
    return RegionPreference::Automatic;
}

[[nodiscard]] const char* region_preference_token(RegionPreference preference) {
    switch (preference) {
    case RegionPreference::Ntsc:
        return "ntsc";
    case RegionPreference::Pal:
        return "pal";
    case RegionPreference::Dendy:
        return "hybrid";
    case RegionPreference::Automatic:
        break;
    }
    return "auto";
}

[[nodiscard]] std::string scoped_key(std::string_view section, std::string_view key) {
    if (section.empty()) {
        return std::string(key);
    }
    return std::string(section) + "." + std::string(key);
}

bool apply_assignment_setting(platform::GamepadAssignment& assignment,
                              std::string_view key,
                              std::string_view value) {
    const auto token = platform::normalized_token(value);
    if (key == "enabled" || key == "ambiguous") {
        const bool valid = token == "true" || token == "false" || token == "1" || token == "0" ||
                           token == "yes" || token == "no" || token == "on" || token == "off";
        if (!valid)
            return false;
        (key == "enabled" ? assignment.enabled : assignment.identity.ambiguous) =
            parse_bool(value, false);
    } else if (key == "index") {
        const auto index = parse_int_value(value);
        if (!index || *index < 0)
            return false;
        assignment.gamepad_index = *index;
    } else if (key == "guid") {
        if (token.size() == 32 && token != "00000000000000000000000000000000" &&
            std::ranges::all_of(token, [](unsigned char ch) {
                return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f');
            }))
            assignment.identity.guid = token;
        else
            assignment.identity = {};
    } else if (key == "serial" || key == "device_name") {
        (key == "serial" ? assignment.identity.serial : assignment.identity.name) =
            value.substr(0, 256);
    } else {
        return false;
    }
    return true;
}

struct GamepadAssignmentRecord {
    std::string section;
    std::string key;
    std::string value;
};

void apply_gamepad_assignment_records(MapperBusConfiguration& configuration,
                                      const std::vector<GamepadAssignmentRecord>& records) {
    constexpr std::string_view kPrefix = "game_gamepads.";
    const auto globals = gamepad_assignments_for_game(configuration, {});
    for (const auto& record : records) {
        const std::string_view suffix = std::string_view(record.section).substr(kPrefix.size());
        if (suffix.size() != 72 || suffix.substr(64, 7) != ".player" ||
            !valid_game_identity(suffix.substr(0, 64)) || suffix.back() < '1' ||
            suffix.back() > '6')
            continue;
        const auto identity = std::string(suffix.substr(0, 64));
        const int player = suffix.back() - '1';
        const auto found = configuration.game_gamepads.find(identity);
        auto assignment =
            found == configuration.game_gamepads.end() ? globals[player] : found->second[player];
        if (!apply_assignment_setting(assignment, record.key, record.value))
            continue;
        auto [entry, inserted] = configuration.game_gamepads.try_emplace(identity, globals);
        (void)inserted;
        entry->second[player] = std::move(assignment);
    }
    for (auto& [identity, assignments] : configuration.game_gamepads) {
        (void)identity;
        for (auto& assignment : assignments)
            if (assignment.identity.guid.empty())
                assignment.identity = {};
    }
}

void apply_setting(MapperBusConfiguration& configuration,
                   std::string_view section,
                   std::string_view key,
                   std::string_view value) {
    constexpr std::string_view kGameControllersPrefix = "game_controllers.";
    if (section.starts_with(kGameControllersPrefix)) {
        const auto identity = section.substr(kGameControllersPrefix.size());
        if (!valid_game_identity(identity))
            return;
        ControllerHardwareOverrides parsed;
        if (key == "controller_mode")
            parsed.mode = parse_controller_mode(value);
        else if (key == "controller_wiring")
            parsed.wiring = parse_controller_wiring(value);
        else if (key == "controller_timing")
            parsed.timing = parse_controller_timing(value);
        else if (key == "expansion_controllers")
            parsed.expansion_controllers = parse_expansion_controllers(value);
        if (!parsed.empty()) {
            auto& target = configuration.game_controllers[std::string(identity)];
            if (parsed.mode)
                target.mode = parsed.mode;
            if (parsed.wiring)
                target.wiring = parsed.wiring;
            if (parsed.timing)
                target.timing = parsed.timing;
            if (parsed.expansion_controllers)
                target.expansion_controllers = parsed.expansion_controllers;
        }
        return;
    }
    if (section == "state_slots") {
        const auto slot = parse_int_value(value);
        if (valid_game_identity(key) && slot && *slot >= 0 && *slot < kSaveStateSlotCount) {
            remember_state_slot(configuration, key, *slot);
        }
        return;
    }
    if (section == "save_states") {
        if (key == "mode") {
            configuration.save_states.mode =
                value == "portable" ? StateStorageMode::Portable : StateStorageMode::UserData;
        } else if (key == "directory") {
            const std::filesystem::path directory(value);
            if (directory.empty() || directory.is_absolute()) {
                configuration.save_states.directory = directory;
            } else {
                core::logger::warn("Ignoring relative save-state directory: {}", value);
            }
        }
        return;
    }
    const std::string full_key = scoped_key(section, key);

    if (full_key == "mapperbus.format" || full_key == "format") {
        return;
    }
    if (full_key == "mapperbus.version" || full_key == "version") {
        configuration.version = parse_int(value, kMapperBusConfigurationVersion, full_key);
        return;
    }
    if (full_key == "frontend.preview_scale" || full_key == "video.preview_scale") {
        configuration.frontend.preview_scale_index =
            std::clamp(parse_int(value, 0, full_key), 0, 3);
        return;
    }
    if (full_key == "frontend.picture_fit") {
        configuration.frontend.picture_fit_index = std::clamp(parse_int(value, 0, full_key), 0, 2);
        return;
    }
    if (full_key == "frontend.ui_density" || full_key == "ui.density") {
        configuration.frontend.ui_density_index = std::clamp(parse_int(value, 0, full_key), 0, 3);
        return;
    }
    if (full_key == "frontend.audio_muted" || full_key == "audio.muted") {
        configuration.frontend.audio_muted = parse_bool_setting(value, false, full_key);
        return;
    }
    if (full_key == "frontend.settings_page") {
        const int page = parse_int(value, 0, full_key);
        configuration.frontend.settings_page_index = page >= 0 && page <= 3 ? page : 0;
        return;
    }
    if (full_key == "frontend.audio_volume") {
        configuration.frontend.audio_volume_percent =
            std::clamp(parse_int(value, 100, full_key), 0, 100);
        return;
    }
    if (full_key == "frontend.run_ahead") {
        configuration.frontend.run_ahead = parse_bool_setting(value, false, full_key);
        return;
    }
    if (full_key == "frontend.region") {
        configuration.frontend.region = parse_region_preference(value);
        return;
    }
    if (full_key == "fds.bios_path") {
        configuration.fds_bios_path = value;
        return;
    }
    if (full_key == "input.controller_timing") {
        const auto timing = parse_controller_timing(value);
        if (!timing)
            core::logger::warn("Invalid controller timing '{}'; using NES/AV Famicom", value);
        configuration.input.controller_timing =
            timing.value_or(core::ControllerTiming::NesAvFamicom);
        return;
    }
    if (full_key == "input.controller_mode") {
        const auto mode = parse_controller_mode(value);
        if (!mode)
            core::logger::warn("Invalid controller mode: {}", value);
        configuration.input.controller_mode = mode.value_or(core::ControllerMode::Standard);
        return;
    }
    if (full_key == "input.controller_wiring") {
        const auto wiring = parse_controller_wiring(value);
        if (!wiring)
            core::logger::warn("Invalid controller wiring '{}'; using NES", value);
        configuration.input.controller_wiring = wiring.value_or(core::ControllerWiring::Nes);
        return;
    }
    for (int port = 0; port < 2; ++port) {
        if (full_key == "input.expansion" + std::to_string(port + 1) + "_attached") {
            const auto mask = static_cast<core::Byte>(1U << port);
            if (parse_bool_setting(value, false, full_key))
                configuration.input.expansion_controllers |= mask;
            else
                configuration.input.expansion_controllers &= static_cast<core::Byte>(~mask);
            return;
        }
    }
    if (full_key == "microphone.enabled") {
        configuration.microphone.enabled = parse_bool_setting(value, false, full_key);
        return;
    }
    if (full_key == "microphone.device") {
        configuration.microphone.device = value;
        return;
    }
    if (full_key == "microphone.sensitivity") {
        configuration.microphone.sensitivity = std::clamp(parse_int(value, 50, full_key), 1, 100);
        return;
    }
    if (full_key == "microphone.audio_enabled") {
        configuration.microphone.audio_enabled = parse_bool_setting(value, false, full_key);
        return;
    }
    if (full_key == "microphone.volume") {
        configuration.microphone.volume_percent =
            std::clamp(parse_int(value, 25, full_key), 0, 100);
        return;
    }
    if (full_key.starts_with("recent.rom_")) {
        const std::string suffix(full_key.substr(std::strlen("recent.rom_")));
        const auto slot = parse_int_value(suffix);
        if (slot.has_value() && *slot >= 0 && *slot < 5) {
            auto& entries = configuration.recent_roms;
            if (entries.size() <= static_cast<std::size_t>(*slot)) {
                entries.resize(static_cast<std::size_t>(*slot) + 1);
            }
            entries[static_cast<std::size_t>(*slot)].path = std::filesystem::path(value);
        }
        return;
    }
    if (full_key.starts_with("recent.member_")) {
        const auto slot = parse_int_value(full_key.substr(std::strlen("recent.member_")));
        if (slot && *slot >= 0 && *slot < 5) {
            auto& entries = configuration.recent_roms;
            if (entries.size() <= static_cast<std::size_t>(*slot)) {
                entries.resize(static_cast<std::size_t>(*slot) + 1);
            }
            entries[static_cast<std::size_t>(*slot)].archive_member = value;
        }
        return;
    }
    if (full_key.starts_with("recent.opened_")) {
        const std::string suffix(full_key.substr(std::strlen("recent.opened_")));
        const auto slot = parse_int_value(suffix);
        const auto stamp = parse_int_value(value);
        if (slot.has_value() && stamp.has_value() && *slot >= 0 && *slot < 5) {
            auto& entries = configuration.recent_roms;
            if (entries.size() <= static_cast<std::size_t>(*slot)) {
                entries.resize(static_cast<std::size_t>(*slot) + 1);
            }
            entries[static_cast<std::size_t>(*slot)].last_opened_unix = *stamp;
        }
        return;
    }
    if (full_key == "audio.sample_rate") {
        configuration.audio.sample_rate =
            std::clamp(parse_int(value, 96000, full_key), 8000, 192000);
        return;
    }
    if (full_key == "audio.buffer_size") {
        configuration.audio.buffer_size_samples =
            std::clamp(parse_int(value, 2048, full_key), 128, 32768);
        return;
    }
    if (full_key == "audio.resampling") {
        configuration.audio.resampling =
            parse_resampling_mode(value, core::ResamplingMode::BlipBuffer, full_key);
        return;
    }
    if (full_key == "audio.filter_mode") {
        configuration.audio.filter_mode =
            parse_filter_mode(value, core::FilterMode::HardwareAccurate, full_key);
        return;
    }
    if (full_key == "audio.filter_profile") {
        configuration.audio.filter_profile =
            parse_filter_profile(value, core::FilterProfile::NES, full_key);
        return;
    }
    if (full_key == "audio.stereo") {
        configuration.audio.stereo_mode =
            parse_stereo_mode(value, core::StereoMode::Mono, full_key);
        return;
    }
    if (full_key == "audio.dithering") {
        configuration.audio.dithering_enabled = parse_bool_setting(value, false, full_key);
        return;
    }
    if (full_key == "audio.expansion_mixing") {
        configuration.audio.expansion_mixing =
            parse_expansion_mixing_mode(value, core::ExpansionMixingMode::SimpleSum, full_key);
        return;
    }
    if (full_key == "audio.drc_target_fill_ratio") {
        configuration.audio.drc_target_fill_ratio =
            static_cast<float>(std::clamp(parse_double(value, 0.5, full_key), 0.0, 1.0));
        return;
    }
    if (full_key == "audio.drc_deadzone") {
        configuration.audio.drc_deadzone =
            static_cast<float>(std::clamp(parse_double(value, 0.05, full_key), 0.0, 1.0));
        return;
    }
    if (full_key == "audio.drc_rate_adjustment" || full_key == "audio.drc_delta") {
        configuration.audio.drc_rate_adjustment =
            std::clamp(parse_double(value, 0.005, full_key), 0.0, 0.05);
        return;
    }
    if (full_key == "input.turbo.period_frames") {
        const int period = parse_int(value, 4, full_key);
        configuration.input.turbo_period_frames = period == 2 || period == 6 ? period : 4;
        return;
    }
    for (int player = 0; player < platform::kInputProfileCount; ++player) {
        auto& keyboard = configuration.input.keyboard_profile(player);
        auto& gamepad = configuration.input.gamepad_profile(player);
        const std::string prefix =
            player == 0 ? "input." : "input.player" + std::to_string(player + 1) + ".";
        if (full_key == prefix + "gamepad.enabled") {
            gamepad.enabled = parse_bool_setting(value, true, full_key);
            return;
        }
        if (full_key == prefix + "gamepad.index") {
            gamepad.gamepad_index = std::max(0, parse_int(value, player, full_key));
            return;
        }
        if (full_key == prefix + "gamepad.deadzone") {
            gamepad.axis_deadzone =
                static_cast<std::int16_t>(std::clamp(parse_int(value, 12000, full_key), 1, 32767));
            return;
        }
        if (full_key == prefix + "gamepad.guid") {
            const auto guid = platform::normalized_token(value);
            if (guid.size() == 32 &&
                std::ranges::all_of(guid,
                                    [](unsigned char ch) {
                                        return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f');
                                    }) &&
                guid != "00000000000000000000000000000000")
                gamepad.identity.guid = guid;
            else
                gamepad.identity.guid.clear();
            return;
        }
        if (full_key == prefix + "gamepad.serial" || full_key == prefix + "gamepad.device_name") {
            auto& field =
                full_key.ends_with(".serial") ? gamepad.identity.serial : gamepad.identity.name;
            field = value.substr(0, 256);
            return;
        }
        if (full_key == prefix + "gamepad.ambiguous") {
            gamepad.identity.ambiguous = parse_bool_setting(value, false, full_key);
            return;
        }

        const auto keyboard_prefix = prefix + "keyboard.";
        const auto gamepad_prefix = prefix + "gamepad.";
        for (const auto button : platform::input_actions()) {
            const std::string button_name = controller_button_name(button);
            if (full_key == keyboard_prefix + button_name) {
                keyboard[platform::button_index(button)] = parse_int(
                    value, player == 0 ? default_keyboard_code_for_button(button) : 0, full_key);
                return;
            }
            if (full_key == gamepad_prefix + button_name) {
                auto control = platform::parse_gamepad_control(value);
                if (control) {
                    gamepad.bindings[platform::button_index(button)] = *control;
                } else {
                    core::logger::warn("Invalid gamepad control for configuration key '{}': '{}'",
                                       full_key,
                                       value);
                }
                return;
            }
        }
    }
}

/// Recent ROM paths are user-controlled filenames. Quote them so a newline,
/// '#', or ';' cannot split the INI record or start a comment.
[[nodiscard]] std::string quote_config_value(std::string_view text) {
    std::string out;
    out.reserve(text.size() + 2);
    out.push_back('"');
    for (const char character : text) {
        switch (character) {
        case '\\':
            out += "\\\\";
            break;
        case '"':
            out += "\\\"";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\r':
            out += "\\r";
            break;
        default:
            out.push_back(character);
            break;
        }
    }
    out.push_back('"');
    return out;
}

/// Parses a quoted value and optional trailing comment. Returns nullopt when
/// the quotes or escapes are not closed.
[[nodiscard]] std::optional<std::string> parse_quoted_config_value(std::string_view text) {
    if (text.size() < 2 || text.front() != '"') {
        return std::nullopt;
    }

    std::string out;
    for (std::size_t index = 1; index < text.size(); ++index) {
        const char character = text[index];
        if (character == '\\') {
            if (index + 1 >= text.size()) {
                return std::nullopt;
            }
            const char escaped = text[++index];
            switch (escaped) {
            case '\\':
                out.push_back('\\');
                break;
            case '"':
                out.push_back('"');
                break;
            case 'n':
                out.push_back('\n');
                break;
            case 'r':
                out.push_back('\r');
                break;
            default:
                return std::nullopt;
            }
            continue;
        }
        if (character == '"') {
            const std::string rest = platform::trim_copy(text.substr(index + 1));
            if (rest.empty() || rest.front() == '#' || rest.front() == ';') {
                return out;
            }
            return std::nullopt;
        }
        out.push_back(character);
    }
    return std::nullopt;
}

[[nodiscard]] std::filesystem::path home_directory() {
    if (const char* home = std::getenv("HOME"); home != nullptr && home[0] != '\0') {
        return home;
    }
    if (const char* profile = std::getenv("USERPROFILE");
        profile != nullptr && profile[0] != '\0') {
        return profile;
    }
    return std::filesystem::current_path();
}

[[nodiscard]] std::filesystem::path configuration_directory() {
#if defined(_WIN32)
    if (const char* appdata = std::getenv("APPDATA"); appdata != nullptr && appdata[0] != '\0') {
        return std::filesystem::path(appdata) / "MapperBus";
    }
    return home_directory() / "AppData" / "Roaming" / "MapperBus";
#elif defined(__APPLE__)
    return home_directory() / "Library" / "Application Support" / "MapperBus";
#else
    if (const char* xdg = std::getenv("XDG_CONFIG_HOME"); xdg != nullptr && xdg[0] != '\0') {
        const std::filesystem::path base(xdg);
        if (base.is_absolute()) {
            return base / "mapperbus";
        }
    }
    return home_directory() / ".config" / "mapperbus";
#endif
}

} // namespace

std::optional<core::Region> parse_region_override(std::string_view value) {
    const auto token = platform::normalized_token(value);
    if (token == "ntsc")
        return core::Region::NTSC;
    if (token == "pal")
        return core::Region::PAL;
    if (token == "hybrid" || token == "dendy")
        return core::Region::Dendy;
    return std::nullopt;
}

std::optional<core::ControllerTiming> parse_controller_timing(std::string_view value) {
    if (value == "nes-av-famicom")
        return core::ControllerTiming::NesAvFamicom;
    if (value == "rf-famicom")
        return core::ControllerTiming::RfFamicom;
    return std::nullopt;
}

const char* controller_timing_token(core::ControllerTiming timing) {
    return timing == core::ControllerTiming::RfFamicom ? "rf-famicom" : "nes-av-famicom";
}

std::optional<core::ControllerWiring> parse_controller_wiring(std::string_view value) {
    if (value == "nes")
        return core::ControllerWiring::Nes;
    if (value == "rf-famicom")
        return core::ControllerWiring::RfFamicom;
    return std::nullopt;
}

const char* controller_wiring_token(core::ControllerWiring wiring) {
    return wiring == core::ControllerWiring::RfFamicom ? "rf-famicom" : "nes";
}

std::optional<core::ControllerMode> parse_controller_mode(std::string_view value) {
    if (value == "standard")
        return core::ControllerMode::Standard;
    if (value == "four-score")
        return core::ControllerMode::FourScore;
    if (value == "hori-4-player")
        return core::ControllerMode::HoriFourPlayer;
    return std::nullopt;
}

const char* controller_mode_token(core::ControllerMode mode) {
    if (mode == core::ControllerMode::HoriFourPlayer)
        return "hori-4-player";
    return mode == core::ControllerMode::FourScore ? "four-score" : "standard";
}

std::optional<core::Byte> parse_expansion_controllers(std::string_view value) {
    if (value == "none")
        return 0;
    if (value == "1")
        return 1;
    if (value == "2")
        return 2;
    if (value == "both")
        return 3;
    return std::nullopt;
}

void MapperBusInputConfiguration::configure_four_hori_gamepads() {
    for (int pad = 0; pad < 4; ++pad) {
        auto& profile = gamepad_profile(pad + 2);
        profile.gamepad_index = pad;
        profile.identity = {};
        profile.enabled = true;
    }
}

MapperBusInputConfiguration::MapperBusInputConfiguration() {
    for (int player = 1; player < platform::kInputProfileCount; ++player)
        gamepad_profile(player) = platform::GamepadInputConfig(player);
    for (const auto button : platform::input_actions()) {
        keyboard_bindings[platform::button_index(button)] =
            default_keyboard_code_for_button(button);
    }
}

std::string controller_button_name(platform::InputAction button) {
    switch (button) {
    case platform::InputAction::Rewind:
        return "rewind";
    case platform::InputAction::Microphone:
        return "microphone";
    case platform::InputAction::TurboA:
        return "turbo_a";
    case platform::InputAction::TurboB:
        return "turbo_b";
    case platform::InputAction::A:
        return "a";
    case platform::InputAction::B:
        return "b";
    case platform::InputAction::Select:
        return "select";
    case platform::InputAction::Start:
        return "start";
    case platform::InputAction::Up:
        return "up";
    case platform::InputAction::Down:
        return "down";
    case platform::InputAction::Left:
        return "left";
    case platform::InputAction::Right:
        return "right";
    }

    return "unknown";
}

std::filesystem::path mapperbus_configuration_path() {
    return configuration_directory() / "mapperbus.conf";
}

namespace {
core::Result<bool> settings_present(const std::filesystem::path& path) {
    // Check native reparse points before a dangling link can look like a missing file.
    if (auto checked = core::reject_link(path, "Settings file"); !checked)
        return std::unexpected(checked.error());
    std::error_code error;
    const auto status = std::filesystem::symlink_status(path, error);
    if (error == std::errc::no_such_file_or_directory)
        return false;
    if (error)
        return std::unexpected("Cannot check settings file: " + path.string() + ": " +
                               error.message());
    return std::filesystem::exists(status);
}
} // namespace

core::Result<LoadedConfiguration> read_startup_configuration(
    const ConfigurationLoadRequest& request) {
    if (request.primary.empty())
        return std::unexpected("No settings file path was provided");
    auto path = request.primary;
    auto primary_exists = settings_present(path);
    if (!primary_exists)
        return std::unexpected(primary_exists.error());
    bool legacy = false;
    if (!*primary_exists) {
        auto legacy_exists =
            request.legacy.empty() ? core::Result<bool>(false) : settings_present(request.legacy);
        if (!legacy_exists)
            return std::unexpected(legacy_exists.error());
        if (!*legacy_exists)
            return LoadedConfiguration{.configuration = {}, .missing = true};
        path = request.legacy;
        legacy = true;
    }
    auto data = core::read_binary_file_capped(
        path.string(), kMaxConfigurationBytes, "settings file", core::SymlinkPolicy::Reject);
    if (!data)
        return std::unexpected(data.error());
    const std::string text(data->begin(), data->end());
    return LoadedConfiguration{parse_mapperbus_configuration(text), false, legacy};
}

core::Result<MapperBusConfiguration> read_mapperbus_configuration() {
    const auto path = mapperbus_configuration_path();
    auto result = read_startup_configuration({path, path.parent_path() / "config.ini"});
    if (!result)
        return std::unexpected(result.error());
    return std::move(result->configuration);
}

MapperBusConfiguration load_mapperbus_configuration() {
    return read_mapperbus_configuration().value_or(MapperBusConfiguration{});
}

namespace {
MapperBusConfiguration parse_configuration(std::istream& file) {
    MapperBusConfiguration configuration;
    constexpr auto kExtraActions = std::array{platform::InputAction::TurboA,
                                              platform::InputAction::TurboB,
                                              platform::InputAction::Microphone,
                                              platform::InputAction::Rewind};
    std::array<std::array<bool, kExtraActions.size()>, platform::kInputProfileCount>
        explicit_extra_keyboard{};
    std::array<std::array<bool, kExtraActions.size()>, platform::kInputProfileCount>
        explicit_extra_gamepad{};

    std::string section;
    std::string line;
    std::vector<GamepadAssignmentRecord> assignment_records;
    while (std::getline(file, line)) {
        std::string trimmed = platform::trim_copy(line);
        if (trimmed.empty() || trimmed.front() == '#' || trimmed.front() == ';') {
            continue;
        }

        if (trimmed.size() >= 2 && trimmed.front() == '[' && trimmed.back() == ']') {
            section = platform::trim_copy(std::string_view(trimmed).substr(1, trimmed.size() - 2));
            continue;
        }

        const std::size_t separator = trimmed.find('=');
        if (separator == std::string::npos) {
            continue;
        }

        const std::string key = platform::trim_copy(std::string_view(trimmed).substr(0, separator));
        std::string raw_value =
            platform::trim_copy(std::string_view(trimmed).substr(separator + 1));
        std::string value;
        if (!raw_value.empty() && raw_value.front() == '"') {
            auto parsed = parse_quoted_config_value(raw_value);
            if (!parsed) {
                core::logger::warn("Skipping configuration value with broken quotes for key '{}'",
                                   key);
                continue;
            }
            value = std::move(*parsed);
        } else {
            // Unquoted values still treat '#' and ';' as comments, so older
            // files keep their previous meaning.
            const std::size_t comment = raw_value.find_first_of("#;");
            if (comment != std::string::npos) {
                raw_value = platform::trim_copy(std::string_view(raw_value).substr(0, comment));
            }
            value = std::move(raw_value);
        }

        if (section.starts_with("game_gamepads.")) {
            assignment_records.push_back({section, key, value});
            continue;
        }
        apply_setting(configuration, section, key, value);
        const auto full_key = scoped_key(section, key);
        for (int player = 0; player < platform::kInputProfileCount; ++player) {
            const std::string prefix =
                player == 0 ? "input." : "input.player" + std::to_string(player + 1) + ".";
            for (std::size_t index = 0; index < kExtraActions.size(); ++index) {
                const auto name = controller_button_name(kExtraActions[index]);
                if (full_key == prefix + "keyboard." + name)
                    explicit_extra_keyboard[player][index] = true;
                if (full_key == prefix + "gamepad." + name)
                    explicit_extra_gamepad[player][index] = true;
            }
        }
    }

    // New defaults must not make an older custom binding activate a second
    // action. Explicitly configured duplicates remain the user's choice.
    for (int player = 0; player < platform::kInputProfileCount; ++player) {
        auto& keyboard = configuration.input.keyboard_profile(player);
        auto& gamepad = configuration.input.gamepad_profile(player);
        for (std::size_t index = 0; index < kExtraActions.size(); ++index) {
            const auto action = kExtraActions[index];
            const auto target = platform::button_index(action);
            for (auto other : platform::input_actions()) {
                if (other == action)
                    continue;
                const auto source = platform::button_index(other);
                if (!explicit_extra_keyboard[player][index] && keyboard[target] != 0 &&
                    keyboard[target] == keyboard[source]) {
                    keyboard[target] = 0;
                }
                if (!explicit_extra_gamepad[player][index] &&
                    gamepad.bindings[target].kind != platform::GamepadControlKind::None &&
                    gamepad.bindings[target] == gamepad.bindings[source]) {
                    gamepad.bindings[target] = {.kind = platform::GamepadControlKind::None};
                }
            }
        }
    }
    for (int player = 0; player < platform::kInputProfileCount; ++player)
        if (configuration.input.gamepad_profile(player).identity.guid.empty())
            configuration.input.gamepad_profile(player).identity = {};
    // Shared keyboard actions also yield to older bindings in other profiles.
    for (std::size_t index = 0; index < kExtraActions.size(); ++index) {
        const auto action = kExtraActions[index];
        if (action != platform::InputAction::Microphone && action != platform::InputAction::Rewind)
            continue;
        for (int player = 0; player < platform::kInputProfileCount; ++player) {
            auto& key =
                configuration.input.keyboard_profile(player)[platform::button_index(action)];
            if (explicit_extra_keyboard[player][index] || key == 0)
                continue;
            for (int other = 0; other < platform::kInputProfileCount; ++other)
                for (auto binding : platform::input_actions())
                    if (binding != action && configuration.input.keyboard_profile(
                                                 other)[platform::button_index(binding)] == key)
                        key = 0;
        }
    }
    apply_gamepad_assignment_records(configuration, assignment_records);
    return configuration;
}

} // namespace

MapperBusConfiguration load_mapperbus_configuration_from_file(const std::filesystem::path& path) {
    auto loaded = read_startup_configuration({path, {}});
    return loaded ? std::move(loaded->configuration) : MapperBusConfiguration{};
}

MapperBusConfiguration parse_mapperbus_configuration(std::string_view text) {
    std::istringstream file{std::string(text)};
    return parse_configuration(file);
}

core::Result<void> save_mapperbus_configuration(const MapperBusConfiguration& configuration) {
    return save_mapperbus_configuration_to_file(configuration, mapperbus_configuration_path());
}

namespace {
void write_configuration(std::ostream& file, const MapperBusConfiguration& configuration) {
    file << "# MapperBus universal configuration\n";
    file << "# Format: mapperbus.conf v" << kMapperBusConfigurationVersion << "\n\n";
    file << "[mapperbus]\n";
    file << "format=mapperbus.conf\n";
    file << "version=" << kMapperBusConfigurationVersion << "\n\n";

    file << "[frontend]\n";
    file << "preview_scale=" << configuration.frontend.preview_scale_index << '\n';
    file << "picture_fit=" << configuration.frontend.picture_fit_index << '\n';
    file << "ui_density=" << configuration.frontend.ui_density_index << '\n';
    file << "settings_page=" << configuration.frontend.settings_page_index << '\n';
    file << "run_ahead=" << (configuration.frontend.run_ahead ? "true" : "false") << '\n';
    file << "audio_muted=" << (configuration.frontend.audio_muted ? "true" : "false") << '\n';
    file << "audio_volume=" << configuration.frontend.audio_volume_percent << '\n';
    file << "region=" << region_preference_token(configuration.frontend.region) << "\n\n";

    file << "[input]\n";
    file << "controller_mode=" << controller_mode_token(configuration.input.controller_mode)
         << '\n';
    file << "controller_timing=" << controller_timing_token(configuration.input.controller_timing)
         << '\n';
    file << "controller_wiring=" << controller_wiring_token(configuration.input.controller_wiring)
         << '\n';
    for (int port = 0; port < 2; ++port)
        file << "expansion" << port + 1 << "_attached="
             << ((configuration.input.expansion_controllers & (1U << port)) ? "true" : "false")
             << '\n';
    file << '\n';
    file << "[microphone]\n";
    file << "enabled=" << (configuration.microphone.enabled ? "true" : "false") << '\n';
    file << "device=" << quote_config_value(configuration.microphone.device) << '\n';
    file << "sensitivity=" << std::clamp(configuration.microphone.sensitivity, 1, 100) << '\n';
    file << "audio_enabled=" << (configuration.microphone.audio_enabled ? "true" : "false") << '\n';
    file << "volume=" << std::clamp(configuration.microphone.volume_percent, 0, 100) << "\n\n";

    file << "[audio]\n";
    file << "sample_rate=" << configuration.audio.sample_rate << '\n';
    file << "buffer_size=" << configuration.audio.buffer_size_samples << '\n';
    file << "resampling=" << resampling_mode_token(configuration.audio.resampling) << '\n';
    file << "filter_mode=" << filter_mode_token(configuration.audio.filter_mode) << '\n';
    file << "filter_profile=" << filter_profile_token(configuration.audio.filter_profile) << '\n';
    file << "stereo=" << stereo_mode_token(configuration.audio.stereo_mode) << '\n';
    file << "dithering=" << (configuration.audio.dithering_enabled ? "true" : "false") << '\n';
    file << "expansion_mixing=" << expansion_mixing_token(configuration.audio.expansion_mixing)
         << '\n';
    file << "drc_target_fill_ratio=" << configuration.audio.drc_target_fill_ratio << '\n';
    file << "drc_deadzone=" << configuration.audio.drc_deadzone << '\n';
    file << "drc_rate_adjustment=" << configuration.audio.drc_rate_adjustment << "\n\n";

    file << "[fds]\nbios_path=" << quote_config_value(configuration.fds_bios_path) << "\n\n";

    if (!configuration.recent_roms.empty()) {
        file << "[recent]\n";
        for (std::size_t index = 0; index < configuration.recent_roms.size(); ++index) {
            const auto& entry = configuration.recent_roms[index];
            file << "rom_" << index << "=" << quote_config_value(entry.path.string()) << '\n';
            if (!entry.archive_member.empty()) {
                file << "member_" << index << "=" << quote_config_value(entry.archive_member)
                     << '\n';
            }
            file << "opened_" << index << "=" << entry.last_opened_unix << '\n';
        }
        file << '\n';
    }

    file << "[save_states]\n";
    file << "mode="
         << (configuration.save_states.mode == StateStorageMode::Portable ? "portable"
                                                                          : "user-data")
         << '\n';
    file << "directory=" << quote_config_value(configuration.save_states.directory.string())
         << "\n\n";

    if (!configuration.state_slots.empty()) {
        file << "[state_slots]\n";
        for (const auto& [rom, slot] : configuration.state_slots) {
            if (valid_game_identity(rom) && slot >= 0 && slot < kSaveStateSlotCount) {
                file << rom << '=' << slot << '\n';
            }
        }
        file << '\n';
    }

    for (const auto& [identity, hardware] : configuration.game_controllers) {
        if (!valid_game_identity(identity) || hardware.empty())
            continue;
        file << "[game_controllers." << identity << "]\n";
        if (hardware.mode)
            file << "controller_mode=" << controller_mode_token(*hardware.mode) << '\n';
        if (hardware.wiring)
            file << "controller_wiring=" << controller_wiring_token(*hardware.wiring) << '\n';
        if (hardware.timing)
            file << "controller_timing=" << controller_timing_token(*hardware.timing) << '\n';
        if (hardware.expansion_controllers) {
            constexpr std::array kExpansionTokens = {"none", "1", "2", "both"};
            file << "expansion_controllers="
                 << kExpansionTokens[*hardware.expansion_controllers & 3] << '\n';
        }
        file << '\n';
    }

    for (const auto& [identity, assignments] : configuration.game_gamepads) {
        if (!valid_game_identity(identity))
            continue;
        for (int player = 0; player < platform::kInputProfileCount; ++player) {
            const auto& assignment = assignments[player];
            file << "[game_gamepads." << identity << ".player" << player + 1 << "]\n";
            file << "enabled=" << (assignment.enabled ? "true" : "false") << '\n';
            file << "index=" << std::max(0, assignment.gamepad_index) << '\n';
            file << "guid=" << quote_config_value(assignment.identity.guid) << '\n';
            file << "serial=" << quote_config_value(assignment.identity.serial) << '\n';
            file << "device_name=" << quote_config_value(assignment.identity.name) << '\n';
            file << "ambiguous=" << (assignment.identity.ambiguous ? "true" : "false") << "\n\n";
        }
    }

    file << "[input.turbo]\nperiod_frames=" << configuration.input.turbo_period_frames << "\n\n";
    for (int player = 0; player < platform::kInputProfileCount; ++player) {
        const auto& keyboard = configuration.input.keyboard_profile(player);
        const auto& gamepad = configuration.input.gamepad_profile(player);
        const std::string prefix =
            player == 0 ? "input." : "input.player" + std::to_string(player + 1) + ".";
        file << '[' << prefix << "keyboard]\n";
        for (const auto button : platform::input_actions()) {
            file << controller_button_name(button) << '='
                 << keyboard[platform::button_index(button)] << '\n';
        }
        file << '\n';

        file << '[' << prefix << "gamepad]\n";
        file << "enabled=" << (gamepad.enabled ? "true" : "false") << '\n';
        file << "index=" << gamepad.gamepad_index << '\n';
        file << "guid=" << quote_config_value(gamepad.identity.guid) << '\n';
        file << "serial=" << quote_config_value(gamepad.identity.serial) << '\n';
        file << "device_name=" << quote_config_value(gamepad.identity.name) << '\n';
        file << "ambiguous=" << (gamepad.identity.ambiguous ? "true" : "false") << '\n';
        file << "deadzone=" << gamepad.axis_deadzone << '\n';
        for (const auto button : platform::input_actions()) {
            file << controller_button_name(button) << '='
                 << platform::gamepad_control_token(
                        gamepad.bindings[platform::button_index(button)])
                 << '\n';
        }
        file << '\n';
    }
}
} // namespace

core::Result<void> save_mapperbus_configuration_to_file(const MapperBusConfiguration& configuration,
                                                        const std::filesystem::path& path) {
    std::error_code error;
    if (!path.parent_path().empty()) {
        std::filesystem::create_directories(path.parent_path(), error);
        if (error) {
            return std::unexpected("failed to create configuration directory: " + error.message());
        }
    }

    return core::write_file_atomic(path, "configuration file", [&](std::ostream& file) {
        write_configuration(file, configuration);
    });
}

platform::GamepadAssignments gamepad_assignments_for_game(
    const MapperBusConfiguration& configuration, std::string_view identity) {
    const auto entry = configuration.game_gamepads.find(std::string(identity));
    if (valid_game_identity(identity) && entry != configuration.game_gamepads.end())
        return entry->second;
    platform::GamepadAssignments assignments;
    for (int player = 0; player < platform::kInputProfileCount; ++player)
        assignments[player] =
            platform::gamepad_assignment(configuration.input.gamepad_profile(player));
    return assignments;
}

void remember_gamepad_assignment(MapperBusConfiguration& configuration,
                                 std::string_view identity,
                                 int player,
                                 const platform::GamepadAssignment& assignment) {
    if (player < 0 || player >= platform::kInputProfileCount)
        return;
    const auto entry = configuration.game_gamepads.find(std::string(identity));
    if (valid_game_identity(identity) && entry != configuration.game_gamepads.end())
        entry->second[player] = assignment;
    else
        platform::apply_gamepad_assignment(configuration.input.gamepad_profile(player), assignment);
}

void remember_gamepad_profile(MapperBusConfiguration& configuration,
                              std::string_view identity,
                              int player,
                              const platform::GamepadInputConfig& profile) {
    if (player < 0 || player >= platform::kInputProfileCount)
        return;
    // Preserve the global device choice while updating shared controls.
    auto& global = configuration.input.gamepad_profile(player);
    const auto global_assignment = platform::gamepad_assignment(global);
    global = profile;
    platform::apply_gamepad_assignment(global, global_assignment);
    remember_gamepad_assignment(
        configuration, identity, player, platform::gamepad_assignment(profile));
}

bool ControllerHardwareOverrides::empty() const {
    return !mode && !wiring && !timing && !expansion_controllers;
}

void ControllerHardwareOverrides::apply_to(ControllerHardwareSettings& settings) const {
    if (mode)
        settings.mode = *mode;
    if (wiring)
        settings.wiring = *wiring;
    if (timing)
        settings.timing = *timing;
    if (expansion_controllers)
        settings.expansion_controllers = *expansion_controllers & 3;
}

ControllerHardwareSettings controller_hardware(const MapperBusInputConfiguration& input) {
    return {input.controller_mode,
            input.controller_wiring,
            input.controller_timing,
            input.expansion_controllers};
}

ControllerHardwareSettings controller_hardware(const core::Emulator& emulator) {
    return {emulator.controller_mode(),
            emulator.controller_wiring(),
            emulator.controller_timing(),
            emulator.expansion_controllers()};
}

void set_controller_hardware(MapperBusInputConfiguration& input,
                             const ControllerHardwareSettings& settings) {
    input.controller_mode = settings.mode;
    input.controller_wiring = settings.wiring;
    input.controller_timing = settings.timing;
    input.expansion_controllers = settings.expansion_controllers & 3;
}

void apply_controller_hardware(core::Emulator& emulator,
                               const ControllerHardwareSettings& settings) {
    emulator.set_controller_timing(settings.timing);
    emulator.set_controller_wiring(settings.wiring);
    emulator.set_expansion_controllers(settings.expansion_controllers);
    emulator.set_controller_mode(settings.mode);
}

ControllerHardwareSettings controller_hardware_for_game(
    const MapperBusConfiguration& configuration,
    std::string_view identity,
    const ControllerHardwareOverrides& overrides) {
    auto settings = controller_hardware(configuration.input);
    const auto entry = configuration.game_controllers.find(std::string(identity));
    if (valid_game_identity(identity) && entry != configuration.game_controllers.end())
        entry->second.apply_to(settings);
    overrides.apply_to(settings);
    return settings;
}

void remember_controller_hardware(MapperBusConfiguration& configuration,
                                  std::string_view identity,
                                  const ControllerHardwareSettings& settings) {
    if (valid_game_identity(identity))
        configuration.game_controllers[std::string(identity)] = {
            settings.mode,
            settings.wiring,
            settings.timing,
            static_cast<core::Byte>(settings.expansion_controllers & 3)};
}

int selected_state_slot(const MapperBusConfiguration& configuration, std::string_view identity) {
    const auto entry = configuration.state_slots.find(std::string(identity));
    if (entry == configuration.state_slots.end() || entry->second < 0 ||
        entry->second >= kSaveStateSlotCount) {
        return 0;
    }
    return entry->second;
}

void remember_state_slot(MapperBusConfiguration& configuration,
                         std::string_view identity,
                         int slot) {
    if (valid_game_identity(identity) && slot >= 0 && slot < kSaveStateSlotCount) {
        configuration.state_slots[std::string(identity)] = slot;
    }
}

void touch_recent_rom(MapperBusConfiguration& configuration,
                      const std::filesystem::path& path,
                      std::string_view archive_member) {
    // Recents must remain usable even when a media volume stops responding.
    // Compare paths lexically instead of resolving symlinks or touching files.
    constexpr std::size_t kMaxRecentRoms = 5;
    auto normalized = std::filesystem::absolute(path).lexically_normal();
    if (normalized.empty()) {
        normalized = path.lexically_normal();
    }

    std::erase_if(
        configuration.recent_roms, [&normalized, archive_member](const RecentRomEntry& entry) {
            return entry.archive_member == archive_member &&
                   (std::filesystem::absolute(entry.path).lexically_normal() == normalized ||
                    entry.path.lexically_normal() == normalized);
        });
    RecentRomEntry entry;
    entry.path = path;
    entry.archive_member = archive_member;
    entry.last_opened_unix = static_cast<std::int64_t>(std::time(nullptr));
    configuration.recent_roms.insert(configuration.recent_roms.begin(), std::move(entry));
    if (configuration.recent_roms.size() > kMaxRecentRoms) {
        configuration.recent_roms.resize(kMaxRecentRoms);
    }
}

void remove_recent_rom(MapperBusConfiguration& configuration,
                       const std::filesystem::path& path,
                       std::string_view archive_member) {
    auto normalized = std::filesystem::absolute(path).lexically_normal();
    if (normalized.empty()) {
        normalized = path.lexically_normal();
    }

    std::erase_if(
        configuration.recent_roms, [&normalized, archive_member](const RecentRomEntry& entry) {
            return entry.archive_member == archive_member &&
                   (std::filesystem::absolute(entry.path).lexically_normal() == normalized ||
                    entry.path.lexically_normal() == normalized);
        });
}

void clear_recent_roms(MapperBusConfiguration& configuration) {
    configuration.recent_roms.clear();
}

} // namespace mapperbus::app
