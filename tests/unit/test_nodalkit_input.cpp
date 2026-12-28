#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <filesystem>
#include <nk/platform/events.h>
#include <nk/platform/window.h>
#include <thread>

#include "../support/virtual_gamepads.hpp"
#include "app/configuration.hpp"
#include "frontends/nodalkit/nodalkit_input.hpp"
#include "platform/sdl3/gamepad_assignment.hpp"

namespace mapperbus::frontend {
namespace {

TEST_CASE("GUI hold-to-rewind respects typing, custom bindings and assignment capture",
          "[gui][input][rewind]") {
    tests::IdentityGamepads pads;
    pads.attach(0, 0);
    nk::Window window({.title = "Rewind controls", .width = 320, .height = 240});
    NodalKitInput input(window, platform::GamepadInputConfig{}, platform::GamepadInputConfig{});
    window.dispatch_key_event({.type = nk::KeyEvent::Type::Press, .key = nk::KeyCode::Backspace});
    CHECK(input.rewind_held());
    input.set_cartridge_keyboard_active(true);
    CHECK_FALSE(input.rewind_held());
    input.set_cartridge_keyboard_active(false);
    input.player_input(1).set_binding(platform::InputAction::Start, nk::KeyCode::Backspace);
    CHECK_FALSE(input.rewind_held());
    window.dispatch_key_event({.type = nk::KeyEvent::Type::Release, .key = nk::KeyCode::Backspace});
    REQUIRE(SDL_SetJoystickVirtualButton(pads.joysticks[0], SDL_GAMEPAD_BUTTON_LEFT_STICK, true));
    input.poll();
    CHECK_FALSE(input.rewind_held());
    REQUIRE(SDL_SetJoystickVirtualButton(pads.joysticks[0], SDL_GAMEPAD_BUTTON_RIGHT_STICK, true));
    input.poll();
    CHECK(input.rewind_held());
    input.set_assignment_capture(true);
    CHECK_FALSE(input.rewind_held());
}

TEST_CASE("GUI rewind uses a replacement gamepad binding until cleared or restored",
          "[gui][input][rewind]") {
    tests::IdentityGamepads pads;
    pads.attach(0, 0);
    nk::Window window({.title = "Rewind bindings", .width = 320, .height = 240});
    NodalKitInput input(window, platform::GamepadInputConfig(0), platform::GamepadInputConfig(1));
    auto& player = input.player_input(0);
    constexpr auto rewind = platform::InputAction::Rewind;
    player.set_gamepad_binding(
        rewind, platform::gamepad_button_control(platform::GamepadButton::LeftShoulder));
    REQUIRE(SDL_SetJoystickVirtualButton(pads.joysticks[0], SDL_GAMEPAD_BUTTON_LEFT_STICK, true));
    REQUIRE(SDL_SetJoystickVirtualButton(pads.joysticks[0], SDL_GAMEPAD_BUTTON_RIGHT_STICK, true));
    input.poll();
    CHECK_FALSE(input.rewind_held());
    REQUIRE(
        SDL_SetJoystickVirtualButton(pads.joysticks[0], SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, true));
    input.poll();
    CHECK(input.rewind_held());
    player.set_gamepad_binding(rewind, {.kind = platform::GamepadControlKind::None});
    CHECK_FALSE(input.rewind_held());
    player.reset_default_gamepad_bindings();
    input.poll();
    CHECK(input.rewind_held());
    REQUIRE(SDL_SetJoystickVirtualButton(pads.joysticks[0], SDL_GAMEPAD_BUTTON_RIGHT_STICK, false));
    input.poll();
    CHECK_FALSE(input.rewind_held());
}

TEST_CASE("Game-specific layouts switch devices without copying them into global assignments",
          "[gui][input][game-assignments]") {
    tests::IdentityGamepads pads;
    for (int pad = 0; pad < 4; ++pad)
        pads.attach(pad, pad);
    app::MapperBusConfiguration config;
    std::array<platform::GamepadInputConfig, 6> profiles;
    for (int player = 0; player < 6; ++player) {
        auto& profile = config.input.gamepad_profile(player);
        profile.enabled = player < 2;
        profile.axis_deadzone = 15000 + player;
        REQUIRE(platform::apply_gamepad_mapping(profile, "a=west,b=north"));
        profiles[player] = profile;
    }
    nk::Window window({.title = "Per-game device layouts", .width = 600, .height = 300});
    NodalKitInput input(window, profiles);
    input.poll();
    for (int player = 0; player < 6; ++player)
        app::remember_gamepad_profile(
            config, {}, player, input.player_input(player).gamepad_config());
    const auto globals = app::gamepad_assignments_for_game(config, {});
    const std::string hori(64, 'a'), standard(64, 'b');
    auto a = globals, b = globals;
    for (int player = 0; player < 6; ++player) {
        a[player].enabled = player >= 2;
        a[player].gamepad_index = player >= 2 ? 5 - player : player;
        a[player].identity = {};
        b[player].enabled = player < 3;
        b[player].gamepad_index = player == 0 ? 1 : player == 1 ? 0 : player;
        b[player].identity = {};
    }
    config.game_gamepads[hori] = a;
    config.game_gamepads[standard] = b;
    const auto apply = [&](const std::string& identity) {
        input.set_gamepad_assignments(app::gamepad_assignments_for_game(config, identity));
        input.poll();
        for (int player = 0; player < 6; ++player) {
            app::remember_gamepad_profile(
                config, identity, player, input.player_input(player).gamepad_config());
            CHECK(input.player_input(player).gamepad_config().bindings ==
                  profiles[player].bindings);
            CHECK(input.player_input(player).gamepad_config().axis_deadzone ==
                  profiles[player].axis_deadzone);
        }
        CHECK(app::gamepad_assignments_for_game(config, {}) == globals);
    };
    for (const auto& identity : {hori, standard, hori, standard}) {
        apply(identity);
        for (int pad = 0; pad < 4; ++pad)
            REQUIRE(SDL_SetJoystickVirtualButton(
                pads.joysticks[pad], SDL_GAMEPAD_BUTTON_WEST, pad == 0));
        input.poll();
        for (int player = 0; player < 6; ++player) {
            const bool expected = identity == hori ? player == 5 : player == 1;
            CHECK(input.is_button_pressed(player, core::Button::A) == expected);
        }
    }
    const auto untouched_hori = config.game_gamepads.at(hori);
    pads.detach(0);
    input.poll();
    CHECK_FALSE(input.is_button_pressed(1, core::Button::A));
    pads.attach(0, 0);
    input.poll();
    for (int player = 0; player < 6; ++player)
        app::remember_gamepad_profile(
            config, standard, player, input.player_input(player).gamepad_config());
    CHECK(config.game_gamepads.at(hori) == untouched_hori);
    CHECK(app::gamepad_assignments_for_game(config, {}) == globals);
    config.game_gamepads.erase(standard);
    input.set_gamepad_assignments(app::gamepad_assignments_for_game(config, standard));
    input.poll();
    CHECK(input.player_input(0).gamepad_config().identity == globals[0].identity);
    CHECK(input.player_input(1).gamepad_config().identity == globals[1].identity);
    for (int player = 2; player < 6; ++player)
        CHECK_FALSE(input.player_input(player).gamepad_config().enabled);
}

TEST_CASE("Input monitor shows active roles and live shared instances without changing profiles",
          "[gui][input][monitor]") {
    tests::IdentityGamepads pads;
    for (int pad = 0; pad < 4; ++pad)
        pads.attach(pad, pad); // Same name, different live IDs: names never imply sharing.
    std::array<platform::GamepadInputConfig, 6> configs;
    constexpr std::array kDevices = {0, 1, 0, 3, 2, 1};
    for (int player = 0; player < 6; ++player)
        configs[player].gamepad_index = kDevices[player];
    nk::Window window({.title = "Input monitor", .width = 600, .height = 300});
    NodalKitInput input(window, configs);
    input.poll();
    (void)input.consume_gamepad_assignment_changes();
    const auto baseline = input.monitor_profiles();
    pads.press(0, true);
    REQUIRE(SDL_SetJoystickVirtualButton(pads.joysticks[1], SDL_GAMEPAD_BUTTON_SOUTH, true));
    input.poll();
    const auto held = input.monitor_profiles();
    CHECK(held[0].held[platform::button_index(platform::InputAction::A)]);
    CHECK(held[2].held[platform::button_index(platform::InputAction::A)]);
    CHECK(held[1].held[platform::button_index(platform::InputAction::B)]);
    CHECK(held[0].device_id == held[2].device_id);
    CHECK(held[0].device_id != held[1].device_id);
    CHECK(held[0].device_name == held[1].device_name);
    using core::ControllerMode;
    auto rows = input_monitor_rows(ControllerMode::Standard, 0, held);
    REQUIRE(rows.size() == 2);
    CHECK_FALSE(rows[0].shared_device); // An inactive External 1 must not produce a notice.
    CHECK(rows[0].text.find("Holding: A") != std::string::npos);
    CHECK(rows[1].text.find("Holding: B") != std::string::npos);
    rows = input_monitor_rows(ControllerMode::Standard, 2, held);
    REQUIRE(rows.size() == 3);
    CHECK(rows[2].profile == 3);
    CHECK(rows[2].text.starts_with("External 2"));
    CHECK_FALSE(rows[0].shared_device);
    rows = input_monitor_rows(ControllerMode::FourScore, 0, held);
    REQUIRE(rows.size() == 4);
    CHECK(rows[0].shared_device);
    CHECK(rows[0].text.find("Shared gamepad with Player 3") != std::string::npos);
    CHECK(rows[2].text.find("Shared gamepad with Player 1") != std::string::npos);
    CHECK_FALSE(rows[1].shared_device);
    rows = input_monitor_rows(ControllerMode::HoriFourPlayer, 0, held);
    REQUIRE(rows.size() == 6);
    CHECK(rows[0].text.starts_with("Built-in 1"));
    CHECK(rows[0].text.find("Shared gamepad with Hori 1") != std::string::npos);
    CHECK(rows[5].text.starts_with("Hori 4"));
    CHECK(rows[5].text.find("Shared gamepad with Built-in 2") != std::string::npos);
    CHECK(input.monitor_profiles() == held); // Rendering is read-only, including held inputs.
    CHECK_FALSE(input.consume_gamepad_assignment_changes());
    input.player_input(2).set_gamepad_enabled(false);
    input.poll();
    rows = input_monitor_rows(ControllerMode::FourScore, 0, input.monitor_profiles());
    CHECK_FALSE(rows[0].shared_device);
    CHECK(rows[2].text.find("disabled") != std::string::npos);
    pads.detach(0);
    input.poll();
    auto disconnected = input.monitor_profiles();
    CHECK(disconnected[0].device_id == 0);
    CHECK(disconnected[0].connection == InputMonitorConnection::Disconnected);
    CHECK_FALSE(disconnected[0].held[platform::button_index(platform::InputAction::A)]);
    CHECK(disconnected[0].device_name == baseline[0].device_name);
    rows = input_monitor_rows(ControllerMode::FourScore, 3, disconnected);
    CHECK_FALSE(rows[0].shared_device);
    CHECK(rows[0].text.find("Disconnected") != std::string::npos);
    pads.attach(0, 0);
    input.poll();
    CHECK(input.monitor_profiles()[0].connection == InputMonitorConnection::Connected);
    input.set_assignment_capture(true);
    for (const auto& profile : input.monitor_profiles())
        CHECK(std::ranges::none_of(profile.held, [](bool active) { return active; }));
}

TEST_CASE("Monitor role lists, unavailable devices and ambiguous identities are explicit",
          "[gui][input][monitor]") {
    using core::ControllerMode;
    CHECK(active_controller_profiles(ControllerMode::Standard, 0) == std::vector<int>{0, 1});
    CHECK(active_controller_profiles(ControllerMode::Standard, 1) == std::vector<int>{0, 1, 2});
    CHECK(active_controller_profiles(ControllerMode::Standard, 2) == std::vector<int>{0, 1, 3});
    CHECK(active_controller_profiles(ControllerMode::Standard, 3) == std::vector<int>{0, 1, 2, 3});
    CHECK(active_controller_profiles(ControllerMode::FourScore, 3) == std::vector<int>{0, 1, 2, 3});
    CHECK(active_controller_profiles(ControllerMode::HoriFourPlayer, 0) ==
          std::vector<int>{0, 1, 2, 3, 4, 5});
    std::array<InputMonitorProfile, 6> profiles;
    profiles[0].connection = InputMonitorConnection::NeedsAssignment;
    profiles[0].device_name = "Saved identical controller";
    profiles[0].held[platform::button_index(platform::InputAction::TurboA)] = true;
    profiles[1].connection = InputMonitorConnection::Disabled;
    profiles[1].held[platform::button_index(platform::InputAction::Microphone)] = true;
    const auto before = profiles;
    auto rows = input_monitor_rows(ControllerMode::Standard, 3, profiles);
    REQUIRE(rows.size() == 4);
    CHECK(rows[0].text.find("Needs reassignment") != std::string::npos);
    CHECK(rows[0].text.find("Holding: Turbo A") != std::string::npos);
    CHECK(rows[1].text.find("Holding: Microphone") != std::string::npos);
    CHECK(rows[2].text.find("Gamepad support unavailable") != std::string::npos);
    CHECK(rows[3].text.find("Holding: None") != std::string::npos);
    for (const auto& row : rows)
        CHECK_FALSE(row.shared_device); // Zero IDs and inactive connections are never shared.
    CHECK(profiles == before);
}

TEST_CASE("Hori wizard cancels safely and commits all four assignments only after save succeeds",
          "[gui][input][assignment]") {
    tests::IdentityGamepads pads;
    for (int pad = 0; pad < 4; ++pad)
        pads.attach(pad, 0);
    app::MapperBusConfiguration configuration;
    configuration.input.configure_four_hori_gamepads();
    configuration.input.gamepad.enabled = false;
    configuration.input.player2_gamepad.enabled = false;
    std::array<platform::GamepadInputConfig, 6> profiles;
    for (int player = 0; player < 6; ++player) {
        auto& config = configuration.input.gamepad_profile(player);
        config.axis_deadzone = 15000 + player;
        REQUIRE(platform::apply_gamepad_mapping(config, "a=west,b=north,microphone=rightshoulder"));
        profiles[player] = config;
    }
    nk::Window window({.title = "Transactional gamepad assignment", .width = 600, .height = 300});
    NodalKitInput input(window, profiles);
    input.player_input(2).set_binding(platform::InputAction::A, nk::KeyCode::Z);
    input.poll();
    for (int player = 0; player < 6; ++player)
        profiles[player] = input.player_input(player).gamepad_config();
    const auto check_unchanged = [&] {
        for (int player = 0; player < 6; ++player) {
            const auto& actual = input.player_input(player).gamepad_config();
            CHECK(actual.gamepad_index == profiles[player].gamepad_index);
            CHECK(actual.identity == profiles[player].identity);
            CHECK(actual.enabled == profiles[player].enabled);
            CHECK(actual.axis_deadzone == profiles[player].axis_deadzone);
            CHECK(actual.bindings == profiles[player].bindings);
        }
    };
    REQUIRE(SDL_SetJoystickVirtualButton(pads.joysticks[0], SDL_GAMEPAD_BUTTON_WEST, true));
    input.poll();
    REQUIRE(input.is_button_pressed(2, core::Button::A));
    input.set_assignment_capture(true);
    CHECK_FALSE(input.is_button_pressed(2, core::Button::A));
    REQUIRE(SDL_SetJoystickVirtualButton(pads.joysticks[0], SDL_GAMEPAD_BUTTON_WEST, false));
    {
        Sdl3GamepadAssignment cancelled({"Hori 1", "Hori 2", "Hori 3", "Hori 4"});
        for (int pad : {0, 1}) {
            pads.press(pad, true);
            cancelled.poll();
            pads.press(pad, false);
            cancelled.poll();
        }
        REQUIRE(cancelled.assigned_count() == 2);
    }
    check_unchanged(); // Discarding partial capture has no config or handle side effects.
    constexpr std::array kProfiles = {2, 3, 4, 5};
    const std::array chosen = {pads.ids[3], pads.ids[1], pads.ids[0], pads.ids[2]};
    auto invalid = chosen;
    invalid[3] = invalid[0];
    bool save_called = false;
    const auto reject_save = [&](const auto&) {
        save_called = true;
        return false;
    };
    CHECK_FALSE(input.assign_gamepads(kProfiles, invalid, reject_save));
    CHECK_FALSE(save_called);
    CHECK_FALSE(input.assign_gamepads(kProfiles, chosen, reject_save));
    CHECK(save_called);
    check_unchanged(); // Save rejection rolls back the entire proposal.
    const auto path = std::filesystem::temp_directory_path() /
                      ("mapperbus-wizard-" + std::to_string(SDL_GetTicksNS()) + ".conf");
    const auto save = [&](std::span<const platform::GamepadInputConfig> proposed) {
        for (int pad = 0; pad < 4; ++pad)
            configuration.input.gamepad_profile(pad + 2) = proposed[pad];
        return app::save_mapperbus_configuration_to_file(configuration, path).has_value();
    };
    REQUIRE(input.assign_gamepads(kProfiles, chosen, save));
    input.set_assignment_capture(false);
    const auto restored = app::load_mapperbus_configuration_from_file(path);
    for (int player = 0; player < 6; ++player) {
        const auto& actual = input.player_input(player).gamepad_config();
        CHECK(actual.axis_deadzone == profiles[player].axis_deadzone);
        CHECK(actual.bindings == profiles[player].bindings);
        if (player >= 2) {
            CHECK(actual.enabled);
            CHECK(actual.identity.ambiguous);
            CHECK(restored.input.gamepad_profile(player).identity == actual.identity);
            CHECK(restored.input.gamepad_profile(player).gamepad_index == actual.gamepad_index);
        } else {
            CHECK(actual.identity == profiles[player].identity);
            CHECK(actual.gamepad_index == profiles[player].gamepad_index);
            CHECK(actual.enabled == profiles[player].enabled);
        }
    }
    CHECK(input.player_input(2).binding(platform::InputAction::A) == nk::KeyCode::Z);
    constexpr std::array kPadForPlayer = {3, 1, 0, 2};
    for (int active = 0; active < 4; ++active) {
        for (int pad = 0; pad < 4; ++pad)
            REQUIRE(SDL_SetJoystickVirtualButton(
                pads.joysticks[pad], SDL_GAMEPAD_BUTTON_WEST, pad == active));
        input.poll();
        for (int player = 0; player < 4; ++player)
            CHECK(input.is_button_pressed(player + 2, core::Button::A) ==
                  (kPadForPlayer[player] == active));
    }
    std::filesystem::remove(path);
}

TEST_CASE("Assignment targets active Standard, Four Score and Hori roles transactionally",
          "[gui][input][assignment]") {
    using core::ControllerMode;
    const auto [mode, attached, expected] =
        GENERATE(table<ControllerMode, core::Byte, std::vector<int>>({
            {ControllerMode::Standard, 0, {0, 1}},
            {ControllerMode::Standard, 1, {0, 1, 2}},
            {ControllerMode::Standard, 2, {0, 1, 3}},
            {ControllerMode::Standard, 3, {0, 1, 2, 3}},
            {ControllerMode::FourScore, 0, {0, 1, 2, 3}},
            {ControllerMode::FourScore, 3, {0, 1, 2, 3}},
            {ControllerMode::HoriFourPlayer, 0, {2, 3, 4, 5}},
            {ControllerMode::HoriFourPlayer, 3, {2, 3, 4, 5}},
        }));
    const auto roles = NodalKitInput::gamepad_assignment_profiles(mode, attached);
    REQUIRE(roles == expected);
    tests::IdentityGamepads pads;
    for (int pad = 0; pad < 4; ++pad)
        pads.attach(pad, pad);
    app::MapperBusConfiguration configuration;
    configuration.input.controller_mode = mode;
    configuration.input.expansion_controllers = attached;
    app::remember_controller_hardware(
        configuration, std::string(64, 'a'), {core::ControllerMode::HoriFourPlayer});
    const auto saved_hardware = app::controller_hardware(configuration.input);
    const auto saved_game_hardware = configuration.game_controllers;
    std::array<platform::GamepadInputConfig, 6> before;
    for (int player = 0; player < 6; ++player) {
        auto& config = configuration.input.gamepad_profile(player);
        config.enabled = false;
        config.gamepad_index = player;
        config.axis_deadzone = 16000 + player;
        REQUIRE(platform::apply_gamepad_mapping(config, "a=west,b=north"));
        before[player] = config;
    }
    const std::string identity(64, 'a');
    const auto global_assignments = app::gamepad_assignments_for_game(configuration, {});
    configuration.game_gamepads[identity] = global_assignments;
    const auto keyboard = configuration.input.keyboard_profile(0);
    nk::Window window({.title = "Controller assignment modes", .width = 600, .height = 300});
    NodalKitInput input(window, before);
    input.player_input(0).set_binding(platform::InputAction::A, nk::KeyCode::Z);
    input.set_assignment_capture(true);
    const auto unchanged = [&] {
        for (int player = 0; player < 6; ++player) {
            const auto& actual = input.player_input(player).gamepad_config();
            CHECK(actual.enabled == before[player].enabled);
            CHECK(actual.gamepad_index == before[player].gamepad_index);
            CHECK(actual.identity == before[player].identity);
            CHECK(actual.bindings == before[player].bindings);
            CHECK(actual.axis_deadzone == before[player].axis_deadzone);
        }
    };
    const auto count = roles.size();
    constexpr std::array kOrder = {3, 1, 0, 2};
    std::vector<SDL_JoystickID> chosen;
    for (std::size_t pad = 0; pad < count; ++pad)
        chosen.push_back(pads.ids[kOrder[pad]]);
    bool save_called = false;
    const auto reject_save = [&](auto) {
        save_called = true;
        return false;
    };
    auto bad_roles = roles;
    bad_roles[1] = bad_roles[0];
    CHECK_FALSE(input.assign_gamepads(bad_roles, chosen, reject_save));
    bad_roles[1] = -1;
    CHECK_FALSE(input.assign_gamepads(bad_roles, chosen, reject_save));
    bad_roles[1] = platform::kInputProfileCount;
    CHECK_FALSE(input.assign_gamepads(bad_roles, chosen, reject_save));
    CHECK_FALSE(input.assign_gamepads({}, {}, reject_save));
    CHECK_FALSE(input.assign_gamepads(roles, std::span(chosen).first(count - 1), reject_save));
    auto bad_ids = chosen;
    bad_ids.back() = chosen.front();
    CHECK_FALSE(input.assign_gamepads(roles, bad_ids, reject_save));
    bad_ids.back() = 0;
    CHECK_FALSE(input.assign_gamepads(roles, bad_ids, reject_save));
    pads.detach(kOrder[count - 1]);
    CHECK_FALSE(input.assign_gamepads(roles, chosen, reject_save));
    CHECK_FALSE(save_called);
    unchanged();
    pads.attach(kOrder[count - 1], kOrder[count - 1]);
    chosen.back() = pads.ids[kOrder[count - 1]];
    CHECK_FALSE(input.assign_gamepads(roles, chosen, reject_save));
    CHECK(save_called);
    unchanged();
    const auto path = std::filesystem::temp_directory_path() /
                      ("mapperbus-mode-assignment-" + std::to_string(SDL_GetTicksNS()) + ".conf");
    const auto save = [&](std::span<const platform::GamepadInputConfig> proposal) {
        auto updated = configuration;
        REQUIRE(proposal.size() == count);
        for (std::size_t pad = 0; pad < count; ++pad)
            app::remember_gamepad_profile(updated, identity, roles[pad], proposal[pad]);
        return app::save_mapperbus_configuration_to_file(updated, path).has_value();
    };
    REQUIRE(input.assign_gamepads(roles, chosen, save));
    const auto restored = app::load_mapperbus_configuration_from_file(path);
    CHECK(app::controller_hardware(restored.input) == saved_hardware);
    CHECK(restored.game_controllers == saved_game_hardware);
    CHECK(restored.input.keyboard_profile(0) == keyboard);
    CHECK(app::gamepad_assignments_for_game(restored, {}) == global_assignments);
    const auto saved_assignments = app::gamepad_assignments_for_game(restored, identity);
    CHECK(input.player_input(0).binding(platform::InputAction::A) == nk::KeyCode::Z);
    for (int player = 0; player < 6; ++player) {
        const auto& actual = input.player_input(player).gamepad_config();
        const bool targeted = std::ranges::find(roles, player) != roles.end();
        CHECK(actual.enabled == targeted);
        CHECK(actual.bindings == before[player].bindings);
        CHECK(actual.axis_deadzone == before[player].axis_deadzone);
        CHECK(saved_assignments[player] == platform::gamepad_assignment(actual));
        if (!targeted) {
            CHECK(actual.gamepad_index == before[player].gamepad_index);
            CHECK(actual.identity == before[player].identity);
        }
    }
    for (int active = 0; active < 4; ++active) {
        for (int pad = 0; pad < 4; ++pad)
            REQUIRE(SDL_SetJoystickVirtualButton(
                pads.joysticks[pad], SDL_GAMEPAD_BUTTON_WEST, pad == active));
        input.poll();
        for (int player = 0; player < 6; ++player)
            CHECK_FALSE(input.is_button_pressed(player, core::Button::A));
        input.set_assignment_capture(false);
        input.poll();
        for (std::size_t pad = 0; pad < count; ++pad)
            CHECK(input.is_button_pressed(roles[pad], core::Button::A) == (kOrder[pad] == active));
        input.set_assignment_capture(true);
    }
    std::filesystem::remove(path);
}

TEST_CASE(
    "NodalKit explains identical controllers and explicitly reassigns without resetting bindings",
    "[gui][input][identity]") {
    tests::IdentityGamepads pads;
    pads.attach(0, 0);
    pads.attach(1, 0);
    std::array<platform::GamepadInputConfig, 6> profiles;
    for (auto& profile : profiles)
        profile.enabled = false;
    profiles[0].enabled = true;
    REQUIRE(platform::apply_gamepad_mapping(profiles[0], "a=east,b=north"));
    nk::Window window({.title = "Identical gamepads", .width = 600, .height = 300});
    auto input = std::make_unique<NodalKitInput>(window, profiles);
    input->poll();
    REQUIRE(input->player_input(0).gamepad_connected());
    profiles[0] = input->player_input(0).gamepad_config();
    REQUIRE(profiles[0].identity.ambiguous);
    input.reset();
    input = std::make_unique<NodalKitInput>(window, profiles);
    input->poll();
    CHECK_FALSE(input->player_input(0).gamepad_connected());
    CHECK(input->player_input(0).gamepad_status_text().find("Identical") != std::string::npos);
    CHECK(input->player_input(0).gamepad_status_text().find("Use Selected Gamepad") !=
          std::string::npos);
    pads.press(1, true);
    input->player_input(0).set_gamepad_index(1);
    input->poll();
    CHECK(input->is_button_pressed(0, core::Button::A));
    CHECK(input->player_input(0).gamepad_config().bindings == profiles[0].bindings);
    pads.detach(1);
    input->poll();
    CHECK_FALSE(input->player_input(0).gamepad_connected());
    CHECK_FALSE(input->is_button_pressed(0, core::Button::A));
    input->player_input(0).set_gamepad_index(0);
    pads.press(0, true);
    input->poll();
    CHECK(input->is_button_pressed(0, core::Button::A));
}

TEST_CASE("GUI gamepad notifications identify unassigned devices without stealing a slot",
          "[gui][input][gamepad]") {
    tests::IdentityGamepads pads;
    nk::Window window({.title = "Unassigned gamepad", .width = 600, .height = 300});
    platform::GamepadInputConfig disabled(1);
    disabled.enabled = false;
    NodalKitInput input(window, platform::GamepadInputConfig(0), disabled);
    pads.attach(0, 0);
    input.poll();
    CHECK(input.take_gamepad_message().empty());
    pads.attach(1, 1);
    input.poll();
    CHECK(input.take_gamepad_message().ends_with("connected — unassigned"));
    CHECK(input.unassigned_gamepads(std::array{0, 1}).size() == 1);
    CHECK(input.monitor_profiles()[0].device_id == pads.ids[0]);
    CHECK_FALSE(input.player_input(1).gamepad_connected());
    pads.detach(1);
    input.poll();
    CHECK(input.take_gamepad_message().ends_with(" disconnected"));
    CHECK(input.unassigned_gamepads(std::array{0, 1}).empty());
}

TEST_CASE("GUI pumps SDL main-thread work during gameplay and controller assignment",
          "[gui][input][gamepad]") {
    nk::Window window({.title = "Gamepad event pump", .width = 320, .height = 240});
    NodalKitInput input(window, platform::GamepadInputConfig(0), platform::GamepadInputConfig(1));
    REQUIRE(SDL_WasInit(SDL_INIT_GAMEPAD));
    input.poll();
    Sdl3GamepadAssignment assignment({"Player 1"});
    const bool capture = GENERATE(false, true);
    input.set_assignment_capture(capture);
    // Virtual attachment alone bypasses the platform event pump. Queue work
    // that, like Linux device discovery, needs a main-thread SDL pump.
    static bool pumped;
    pumped = false;
    bool queued = false;
    std::thread worker(
        [&] { queued = SDL_RunOnMainThread([](void*) { pumped = true; }, nullptr, false); });
    worker.join();
    REQUIRE(queued);
    REQUIRE_FALSE(pumped);
    if (capture)
        assignment.poll();
    else
        input.poll();
    CHECK(pumped);
}

TEST_CASE("GUI gamepad discovery runs without advancing a frame and respects capture",
          "[gui][input][gamepad]") {
    tests::IdentityGamepads pads;
    nk::Window window({.title = "Gamepad hotplug", .width = 600, .height = 300});
    NodalKitInput input(window, platform::GamepadInputConfig(0), platform::GamepadInputConfig(1));
    input.update_gamepads();
    input.set_assignment_capture(true);
    pads.attach(0, 0);
    CHECK_FALSE(input.update_gamepads());
    CHECK(input.take_gamepad_message().empty());
    input.set_assignment_capture(false);
    REQUIRE(input.update_gamepads());
    CHECK(input.monitor_profiles()[0].device_id == pads.ids[0]);
    CHECK(input.take_gamepad_message().starts_with("Player 1"));
    CHECK_FALSE(input.update_gamepads());
    pads.attach(1, 0);
    REQUIRE(input.update_gamepads());
    CHECK(input.monitor_profiles()[1].device_id == pads.ids[1]);
    CHECK(input.take_gamepad_message().starts_with("Player 2"));
    pads.detach(1);
    REQUIRE(input.update_gamepads());
    CHECK(input.take_gamepad_message() == "Player 2 — controller disconnected");
    CHECK(input.monitor_profiles()[0].device_id == pads.ids[0]);
}

TEST_CASE("NodalKit retains identities when four pads restart in another order",
          "[gui][input][identity]") {
    tests::IdentityGamepads pads;
    for (int pad = 0; pad < 4; ++pad)
        pads.attach(pad, pad);
    app::MapperBusInputConfiguration configuration;
    configuration.gamepad.enabled = false;
    configuration.player2_gamepad.enabled = false;
    configuration.configure_four_hori_gamepads();
    std::array<platform::GamepadInputConfig, 6> profiles;
    for (int player = 0; player < 6; ++player)
        profiles[player] = configuration.gamepad_profile(player);
    nk::Window window({.title = "Stable four-pad identities", .width = 600, .height = 300});
    auto input = std::make_unique<NodalKitInput>(window, profiles);
    input->poll();
    REQUIRE(input->consume_gamepad_assignment_changes());
    for (int player = 0; player < 6; ++player)
        profiles[player] = input->player_input(player).gamepad_config();
    input.reset();
    for (int pad = 0; pad < 4; ++pad)
        pads.detach(pad);
    for (int pad : {3, 2, 0, 1})
        pads.attach(pad, pad);
    input = std::make_unique<NodalKitInput>(window, profiles);
    for (int active = 0; active < 4; ++active) {
        for (int pad = 0; pad < 4; ++pad)
            pads.press(pad, active == pad);
        input->poll();
        for (int pad = 0; pad < 4; ++pad)
            CHECK(input->is_button_pressed(pad + 2, core::Button::A) == (active == pad));
    }
    pads.detach(1);
    input->poll();
    CHECK_FALSE(input->player_input(3).gamepad_connected());
    pads.attach(1, 1);
    pads.press(1, true);
    input->poll();
    CHECK(input->player_input(3).gamepad_connected());
    CHECK(input->is_button_pressed(3, core::Button::A));
}

TEST_CASE("Four Hori gamepad preset applies live and handles unplug and reconnect",
          "[gui][input][hori][preset]") {
    struct VirtualPads {
        std::array<SDL_JoystickID, 4> ids{};
        std::array<SDL_Joystick*, 4> joysticks{};
        ~VirtualPads() {
            for (auto* joystick : joysticks)
                if (joystick)
                    SDL_CloseJoystick(joystick);
            for (auto id : ids)
                if (id)
                    SDL_DetachVirtualJoystick(id);
            SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
        }
    } pads;
    REQUIRE(SDL_InitSubSystem(SDL_INIT_GAMEPAD));
    int existing = 0;
    SDL_free(SDL_GetGamepads(&existing));
    if (existing != 0)
        SKIP("This preset test needs virtual gamepads in enumeration slots 0..3");
    SDL_VirtualJoystickDesc desc{};
    SDL_INIT_INTERFACE(&desc);
    desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
    desc.button_mask = (1U << SDL_GAMEPAD_BUTTON_COUNT) - 1;
    desc.name = "MapperBus four Hori preset";
    const auto attach = [&](int pad) {
        desc.vendor_id = 0x1234;
        desc.product_id = static_cast<Uint16>(pad + 1);
        pads.ids[pad] = SDL_AttachVirtualJoystick(&desc);
        REQUIRE(pads.ids[pad] != 0);
        pads.joysticks[pad] = SDL_OpenJoystick(pads.ids[pad]);
        REQUIRE(pads.joysticks[pad] != nullptr);
        REQUIRE(SDL_SetJoystickVirtualButton(pads.joysticks[pad], SDL_GAMEPAD_BUTTON_WEST, true));
    };
    const auto detach = [&](int pad) {
        SDL_CloseJoystick(pads.joysticks[pad]);
        pads.joysticks[pad] = nullptr;
        REQUIRE(SDL_DetachVirtualJoystick(pads.ids[pad]));
        pads.ids[pad] = 0;
    };
    for (int pad = 0; pad < 4; ++pad)
        attach(pad);
    app::MapperBusInputConfiguration configuration;
    std::array<platform::GamepadInputConfig, platform::kInputProfileCount> profiles;
    for (int player = 0; player < platform::kInputProfileCount; ++player) {
        auto& config = configuration.gamepad_profile(player);
        config.enabled = false;
        config.gamepad_index = 10 + player;
        REQUIRE(platform::apply_gamepad_mapping(config, "a=west"));
        profiles[player] = config;
    }
    nk::Window window({.title = "Four Hori gamepad preset", .width = 600, .height = 300});
    NodalKitInput input(window, profiles);
    configuration.configure_four_hori_gamepads();
    for (int player = 2; player < platform::kInputProfileCount; ++player) {
        input.player_input(player).set_gamepad_index(
            configuration.gamepad_profile(player).gamepad_index);
        input.player_input(player).set_gamepad_enabled(true);
    }
    input.poll();
    CHECK_FALSE(input.is_button_pressed(0, core::Button::A));
    CHECK_FALSE(input.is_button_pressed(1, core::Button::A));
    for (int player = 2; player < platform::kInputProfileCount; ++player) {
        CHECK(input.player_input(player).gamepad_connected());
        CHECK(input.is_button_pressed(player, core::Button::A));
        CHECK(input.player_input(player).gamepad_config().bindings == profiles[player].bindings);
    }
    detach(3);
    input.poll();
    CHECK_FALSE(input.is_button_pressed(5, core::Button::A));
    CHECK_FALSE(input.player_input(5).gamepad_connected());
    for (int player = 2; player < 5; ++player)
        CHECK(input.is_button_pressed(player, core::Button::A));
    attach(3);
    input.poll();
    for (int player = 2; player < platform::kInputProfileCount; ++player)
        CHECK(input.is_button_pressed(player, core::Button::A));
    // Removing a middle device must not transfer its held action to a peer
    // that occupied another slot before the enumeration compacted.
    detach(1);
    input.poll();
    CHECK_FALSE(input.is_button_pressed(3, core::Button::A));
    CHECK_FALSE(input.player_input(3).gamepad_connected());
    for (int player : {2, 4, 5})
        CHECK(input.is_button_pressed(player, core::Button::A));
}

TEST_CASE("NodalKit gamepads route independent mappings and release disconnected inputs",
          "[gui][input][gamepad]") {
    struct VirtualPads {
        std::array<SDL_JoystickID, 4> ids{};
        std::array<SDL_Joystick*, 4> joysticks{};
        ~VirtualPads() {
            for (auto* joystick : joysticks) {
                if (joystick)
                    SDL_CloseJoystick(joystick);
            }
            for (auto id : ids) {
                if (id)
                    SDL_DetachVirtualJoystick(id);
            }
            SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
        }
    } pads;
    REQUIRE(SDL_InitSubSystem(SDL_INIT_GAMEPAD));
    SDL_VirtualJoystickDesc desc{};
    SDL_INIT_INTERFACE(&desc);
    desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
    desc.button_mask = (1U << SDL_GAMEPAD_BUTTON_COUNT) - 1;
    desc.name = "MapperBus four profile test";
    std::array<platform::GamepadInputConfig, 4> configs;
    for (int player = 0; player < 4; ++player) {
        desc.vendor_id = 0x1234;
        desc.product_id = static_cast<Uint16>(player + 1);
        pads.ids[player] = SDL_AttachVirtualJoystick(&desc);
        REQUIRE(pads.ids[player] != 0);
        pads.joysticks[player] = SDL_OpenJoystick(pads.ids[player]);
        REQUIRE(pads.joysticks[player] != nullptr);
        int count = 0;
        auto* ids = SDL_GetGamepads(&count);
        REQUIRE(ids != nullptr);
        const auto* found = std::find(ids, ids + count, pads.ids[player]);
        const auto index = static_cast<int>(found - ids);
        SDL_free(ids);
        REQUIRE(index < count);
        configs[player].gamepad_index = index;
    }
    using platform::InputAction;
    REQUIRE(platform::apply_gamepad_mapping(configs[1], "a=west,turbo_b=north,microphone=north"));
    REQUIRE(platform::apply_gamepad_mapping(configs[2], "a=north,turbo_a=west"));
    REQUIRE(platform::apply_gamepad_mapping(configs[3], "a=leftshoulder"));
    nk::Window window({.title = "Four gamepad profiles", .width = 600, .height = 300});
    NodalKitInput input(window, configs);
    REQUIRE(SDL_SetJoystickVirtualButton(pads.joysticks[2], SDL_GAMEPAD_BUTTON_NORTH, true));
    REQUIRE(
        SDL_SetJoystickVirtualButton(pads.joysticks[3], SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, true));
    REQUIRE(SDL_SetJoystickVirtualButton(pads.joysticks[0], SDL_GAMEPAD_BUTTON_EAST, true));
    REQUIRE(SDL_SetJoystickVirtualButton(pads.joysticks[1], SDL_GAMEPAD_BUTTON_WEST, true));
    input.poll();
    CHECK(input.is_button_pressed(0, core::Button::A));
    CHECK(input.is_button_pressed(1, core::Button::A));
    CHECK(input.is_button_pressed(2, core::Button::A));
    CHECK(input.is_button_pressed(3, core::Button::A));
    // A complete unplug/replug between polls must accept the replacement ID.
    SDL_CloseJoystick(pads.joysticks[3]);
    pads.joysticks[3] = nullptr;
    REQUIRE(SDL_DetachVirtualJoystick(pads.ids[3]));
    pads.ids[3] = SDL_AttachVirtualJoystick(&desc);
    REQUIRE(pads.ids[3] != 0);
    pads.joysticks[3] = SDL_OpenJoystick(pads.ids[3]);
    REQUIRE(pads.joysticks[3] != nullptr);
    REQUIRE(
        SDL_SetJoystickVirtualButton(pads.joysticks[3], SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, true));
    input.poll();
    CHECK(input.player_input(3).gamepad_connected());
    CHECK(input.is_button_pressed(3, core::Button::A));
    input.player_input(2).reset_default_gamepad_bindings();
    CHECK(input.player_input(2).uses_default_gamepad_bindings());
    input.player_input(2).set_gamepad_index(configs[2].gamepad_index);
    input.poll();
    CHECK_FALSE(input.is_button_pressed(2, core::Button::A));
    CHECK(input.is_button_pressed(3, core::Button::A));
    CHECK_FALSE(input.is_action_pressed(1, InputAction::TurboA));
    CHECK_FALSE(input.is_button_pressed(0, core::Button::B));
    // Capture must read only the selected player's device.
    const std::array controls{platform::gamepad_button_control(platform::GamepadButton::West)};
    CHECK(input.player_input(0).pressed_gamepad_controls(controls).empty());
    REQUIRE(input.player_input(1).pressed_gamepad_controls(controls).size() == 1);
    input.player_input(0).set_gamepad_enabled(false);
    input.poll();
    CHECK_FALSE(input.is_button_pressed(0, core::Button::A));
    CHECK(input.is_button_pressed(1, core::Button::A));
    input.player_input(1).set_gamepad_binding(InputAction::A,
                                              {.kind = platform::GamepadControlKind::None});
    CHECK_FALSE(input.is_button_pressed(1, core::Button::A));
    REQUIRE(SDL_SetJoystickVirtualButton(pads.joysticks[1], SDL_GAMEPAD_BUTTON_NORTH, true));
    input.poll();
    CHECK(input.is_action_pressed(1, InputAction::TurboB));
    CHECK(input.is_action_pressed(1, InputAction::Microphone));
    CHECK_FALSE(input.is_action_pressed(0, InputAction::Microphone));
    SDL_CloseJoystick(pads.joysticks[1]);
    pads.joysticks[1] = nullptr;
    REQUIRE(SDL_DetachVirtualJoystick(pads.ids[1]));
    pads.ids[1] = 0;
    input.poll();
    CHECK_FALSE(input.is_action_pressed(1, InputAction::TurboB));
    CHECK_FALSE(input.is_action_pressed(1, InputAction::Microphone));
    CHECK_FALSE(input.player_input(1).gamepad_connected());
    CHECK(input.player_input(1).gamepad_status_text().find("disconnected") != std::string::npos);
    // Explicitly selecting the compacted index permits adopting its new device.
    input.player_input(1).set_gamepad_index(configs[1].gamepad_index);
    input.poll();
    CHECK(input.player_input(1).gamepad_connected());
    CHECK(input.is_action_pressed(1, InputAction::Microphone));
    input.player_input(1).set_gamepad_enabled(false);
    CHECK_FALSE(input.is_action_pressed(1, InputAction::Microphone));
    CHECK(input.is_button_pressed(3, core::Button::A));
    SDL_CloseJoystick(pads.joysticks[3]);
    pads.joysticks[3] = nullptr;
    REQUIRE(SDL_DetachVirtualJoystick(pads.ids[3]));
    pads.ids[3] = 0;
    input.poll();
    CHECK_FALSE(input.is_button_pressed(3, core::Button::A));
    CHECK_FALSE(input.player_input(3).gamepad_connected());
}

TEST_CASE("NodalKit owns six independent gamepad profiles for Hori mode", "[gui][input][hori]") {
    struct VirtualPads {
        std::array<SDL_JoystickID, 6> ids{};
        std::array<SDL_Joystick*, 6> joysticks{};
        ~VirtualPads() {
            for (auto* joystick : joysticks)
                if (joystick)
                    SDL_CloseJoystick(joystick);
            for (auto id : ids)
                if (id)
                    SDL_DetachVirtualJoystick(id);
            SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
        }
    } pads;
    REQUIRE(SDL_InitSubSystem(SDL_INIT_GAMEPAD));
    SDL_VirtualJoystickDesc desc{};
    SDL_INIT_INTERFACE(&desc);
    desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
    desc.button_mask = (1U << SDL_GAMEPAD_BUTTON_COUNT) - 1;
    desc.name = "MapperBus Hori profiles";
    std::array<platform::GamepadInputConfig, 6> profiles;
    for (int player = 0; player < 6; ++player) {
        pads.ids[player] = SDL_AttachVirtualJoystick(&desc);
        REQUIRE(pads.ids[player] != 0);
        pads.joysticks[player] = SDL_OpenJoystick(pads.ids[player]);
        REQUIRE(pads.joysticks[player] != nullptr);
        int count = 0;
        auto* ids = SDL_GetGamepads(&count);
        REQUIRE(ids != nullptr);
        const int index = static_cast<int>(std::find(ids, ids + count, pads.ids[player]) - ids);
        SDL_free(ids);
        REQUIRE(index < count);
        profiles[player].gamepad_index = index;
    }
    REQUIRE(platform::apply_gamepad_mapping(profiles[4], "a=back"));
    REQUIRE(platform::apply_gamepad_mapping(profiles[5], "a=start,microphone=leftshoulder"));
    nk::Window window({.title = "Six input profiles", .width = 600, .height = 300});
    NodalKitInput input(window, profiles);
    REQUIRE(SDL_SetJoystickVirtualButton(pads.joysticks[4], SDL_GAMEPAD_BUTTON_BACK, true));
    REQUIRE(SDL_SetJoystickVirtualButton(pads.joysticks[5], SDL_GAMEPAD_BUTTON_START, true));
    REQUIRE(
        SDL_SetJoystickVirtualButton(pads.joysticks[5], SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, true));
    input.poll();
    CHECK(input.is_button_pressed(4, core::Button::A));
    CHECK(input.is_button_pressed(5, core::Button::A));
    CHECK_FALSE(input.is_button_pressed(0, core::Button::A));
    CHECK(input.is_action_pressed(5, platform::InputAction::Microphone));
    CHECK(input.player_input(5).uses_default_bindings());
    input.player_input(5).reset_default_gamepad_bindings();
    CHECK(input.player_input(5).uses_default_gamepad_bindings());
    input.player_input(5).set_gamepad_index(profiles[5].gamepad_index);
    input.poll();
    CHECK_FALSE(input.is_button_pressed(5, core::Button::A));
    CHECK_FALSE(input.is_action_pressed(5, platform::InputAction::Microphone));
    CHECK(input.is_button_pressed(4, core::Button::A));
    SDL_CloseJoystick(pads.joysticks[5]);
    pads.joysticks[5] = nullptr;
    REQUIRE(SDL_DetachVirtualJoystick(pads.ids[5]));
    pads.ids[5] = 0;
    input.poll();
    CHECK_FALSE(input.player_input(5).gamepad_connected());
    CHECK(input.player_input(4).gamepad_connected());
}

} // namespace
} // namespace mapperbus::frontend
