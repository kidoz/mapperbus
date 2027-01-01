#include <algorithm>
#include <array>
#include <chrono>
#include <nk/controllers/event_controller.h>
#include <nk/widgets/label.h>
#include <string>
#include <utility>
#include <vector>

#include "frontends/nodalkit/gui_controller.hpp"
#include "frontends/nodalkit/gui_presentation.hpp"

namespace mapperbus::frontend {
namespace {

struct KeyBindingOption {
    nk::KeyCode key = nk::KeyCode::Unknown;
    const char* label = "";
};

struct GamepadControlOption {
    platform::GamepadControl control{};
    const char* label = "";
};

constexpr std::array<KeyBindingOption, 18> kKeyBindingOptions = {{
    {nk::KeyCode::M, "M"},
    {nk::KeyCode::Up, "Up Arrow"},
    {nk::KeyCode::Down, "Down Arrow"},
    {nk::KeyCode::Left, "Left Arrow"},
    {nk::KeyCode::Right, "Right Arrow"},
    {nk::KeyCode::X, "X"},
    {nk::KeyCode::Z, "Z"},
    {nk::KeyCode::C, "C"},
    {nk::KeyCode::A, "A"},
    {nk::KeyCode::S, "S"},
    {nk::KeyCode::D, "D"},
    {nk::KeyCode::Q, "Q"},
    {nk::KeyCode::W, "W"},
    {nk::KeyCode::E, "E"},
    {nk::KeyCode::Space, "Space"},
    {nk::KeyCode::Return, "Enter"},
    {nk::KeyCode::RightShift, "Right Shift"},
    {nk::KeyCode::LeftShift, "Left Shift"},
}};

constexpr std::array<GamepadControlOption, 24> kGamepadControlOptions = {{
    {platform::gamepad_button_control(platform::GamepadButton::DpadUp), "D-pad Up"},
    {platform::gamepad_button_control(platform::GamepadButton::DpadDown), "D-pad Down"},
    {platform::gamepad_button_control(platform::GamepadButton::DpadLeft), "D-pad Left"},
    {platform::gamepad_button_control(platform::GamepadButton::DpadRight), "D-pad Right"},
    {platform::gamepad_button_control(platform::GamepadButton::East), "East · B"},
    {platform::gamepad_button_control(platform::GamepadButton::South), "South · A"},
    {platform::gamepad_button_control(platform::GamepadButton::West), "West · X"},
    {platform::gamepad_button_control(platform::GamepadButton::North), "North · Y"},
    {platform::gamepad_button_control(platform::GamepadButton::Start), "Start"},
    {platform::gamepad_button_control(platform::GamepadButton::Back), "Back"},
    {platform::gamepad_button_control(platform::GamepadButton::LeftShoulder), "L"},
    {platform::gamepad_button_control(platform::GamepadButton::RightShoulder), "R"},
    {platform::gamepad_axis_control(platform::GamepadAxis::LeftTrigger,
                                    platform::GamepadControlKind::AxisPositive),
     "Left Trigger"},
    {platform::gamepad_axis_control(platform::GamepadAxis::RightTrigger,
                                    platform::GamepadControlKind::AxisPositive),
     "Right Trigger"},
    {platform::gamepad_button_control(platform::GamepadButton::LeftStick), "L3"},
    {platform::gamepad_button_control(platform::GamepadButton::RightStick), "R3"},
    {platform::gamepad_axis_control(platform::GamepadAxis::LeftX,
                                    platform::GamepadControlKind::AxisNegative),
     "Left Stick Left"},
    {platform::gamepad_axis_control(platform::GamepadAxis::LeftX,
                                    platform::GamepadControlKind::AxisPositive),
     "Left Stick Right"},
    {platform::gamepad_axis_control(platform::GamepadAxis::LeftY,
                                    platform::GamepadControlKind::AxisNegative),
     "Left Stick Up"},
    {platform::gamepad_axis_control(platform::GamepadAxis::LeftY,
                                    platform::GamepadControlKind::AxisPositive),
     "Left Stick Down"},
    {platform::gamepad_axis_control(platform::GamepadAxis::RightX,
                                    platform::GamepadControlKind::AxisNegative),
     "Right Stick Left"},
    {platform::gamepad_axis_control(platform::GamepadAxis::RightX,
                                    platform::GamepadControlKind::AxisPositive),
     "Right Stick Right"},
    {platform::gamepad_axis_control(platform::GamepadAxis::RightY,
                                    platform::GamepadControlKind::AxisNegative),
     "Right Stick Up"},
    {platform::gamepad_axis_control(platform::GamepadAxis::RightY,
                                    platform::GamepadControlKind::AxisPositive),
     "Right Stick Down"},
}};

std::string reserved_key_message(nk::KeyCode key) {
    switch (key) {
    case nk::KeyCode::P:
        return "P pauses the game. Choose another key.";
    case nk::KeyCode::R:
        return "R resets the game. Choose another key.";
    case nk::KeyCode::F5:
        return "F5 saves a state. Choose another key.";
    case nk::KeyCode::F6:
        return "F6 controls FDS disk sides. Choose another key.";
    case nk::KeyCode::F8:
        return "F8 controls FDS write protection. Choose another key.";
    case nk::KeyCode::F7:
        return "F7 loads a state. Choose another key.";
    case nk::KeyCode::F11:
        return "F11 toggles fullscreen. Choose another key.";
    default:
        return "That key is reserved. Choose another key.";
    }
}

const std::array<platform::GamepadControl, kGamepadControlOptions.size()>&
gamepad_capture_controls() {
    static const auto controls = [] {
        std::array<platform::GamepadControl, kGamepadControlOptions.size()> values{};
        for (std::size_t index = 0; index < kGamepadControlOptions.size(); ++index) {
            values[index] = kGamepadControlOptions[index].control;
        }
        return values;
    }();
    return controls;
}

} // namespace

std::string button_name(platform::InputAction button) {
    switch (button) {
    case platform::InputAction::Rewind:
        return "Rewind";
    case platform::InputAction::Microphone:
        return "Microphone";
    case platform::InputAction::Up:
        return "Up";
    case platform::InputAction::Down:
        return "Down";
    case platform::InputAction::Left:
        return "Left";
    case platform::InputAction::Right:
        return "Right";
    case platform::InputAction::TurboA:
        return "Turbo A";
    case platform::InputAction::TurboB:
        return "Turbo B";
    case platform::InputAction::A:
        return "A";
    case platform::InputAction::B:
        return "B";
    case platform::InputAction::Start:
        return "Start";
    case platform::InputAction::Select:
        return "Select";
    }

    return "Unknown";
}

std::string key_label(nk::KeyCode key) {
    if (key == nk::KeyCode::Unknown)
        return "Unbound";
    if (key >= nk::KeyCode::A && key <= nk::KeyCode::Z) {
        return std::string(
            1, static_cast<char>('A' + static_cast<int>(key) - static_cast<int>(nk::KeyCode::A)));
    }
    for (const auto& option : kKeyBindingOptions) {
        if (option.key == key) {
            return option.label;
        }
    }
    switch (key) {
    case nk::KeyCode::Num1:
        return "1";
    case nk::KeyCode::Num2:
        return "2";
    case nk::KeyCode::Num3:
        return "3";
    case nk::KeyCode::Num4:
        return "4";
    case nk::KeyCode::Num5:
        return "5";
    case nk::KeyCode::Num6:
        return "6";
    case nk::KeyCode::Num7:
        return "7";
    case nk::KeyCode::Num8:
        return "8";
    case nk::KeyCode::Num9:
        return "9";
    case nk::KeyCode::Num0:
        return "0";
    case nk::KeyCode::Escape:
        return "Escape";
    case nk::KeyCode::Backspace:
        return "Backspace";
    case nk::KeyCode::Tab:
        return "Tab";
    case nk::KeyCode::Minus:
        return "-";
    case nk::KeyCode::Equals:
        return "=";
    case nk::KeyCode::LeftBracket:
        return "[";
    case nk::KeyCode::RightBracket:
        return "]";
    case nk::KeyCode::Backslash:
        return "\\";
    case nk::KeyCode::Semicolon:
        return ";";
    case nk::KeyCode::Apostrophe:
        return "'";
    case nk::KeyCode::Grave:
        return "`";
    case nk::KeyCode::Comma:
        return ",";
    case nk::KeyCode::Period:
        return ".";
    case nk::KeyCode::Slash:
        return "/";
    case nk::KeyCode::CapsLock:
        return "Caps Lock";
    case nk::KeyCode::F1:
        return "F1";
    case nk::KeyCode::F2:
        return "F2";
    case nk::KeyCode::F3:
        return "F3";
    case nk::KeyCode::F4:
        return "F4";
    case nk::KeyCode::F5:
        return "F5";
    case nk::KeyCode::F6:
        return "F6";
    case nk::KeyCode::F7:
        return "F7";
    case nk::KeyCode::F8:
        return "F8";
    case nk::KeyCode::F9:
        return "F9";
    case nk::KeyCode::F10:
        return "F10";
    case nk::KeyCode::F11:
        return "F11";
    case nk::KeyCode::F12:
        return "F12";
    case nk::KeyCode::PrintScreen:
        return "Print Screen";
    case nk::KeyCode::ScrollLock:
        return "Scroll Lock";
    case nk::KeyCode::Pause:
        return "Pause";
    case nk::KeyCode::Insert:
        return "Insert";
    case nk::KeyCode::Home:
        return "Home";
    case nk::KeyCode::PageUp:
        return "Page Up";
    case nk::KeyCode::Delete:
        return "Delete";
    case nk::KeyCode::End:
        return "End";
    case nk::KeyCode::PageDown:
        return "Page Down";
    case nk::KeyCode::NumpadDivide:
        return "Numpad /";
    case nk::KeyCode::NumpadMultiply:
        return "Numpad *";
    case nk::KeyCode::NumpadMinus:
        return "Numpad -";
    case nk::KeyCode::NumpadPlus:
        return "Numpad +";
    case nk::KeyCode::NumpadEnter:
        return "Numpad Enter";
    case nk::KeyCode::Numpad1:
        return "Numpad 1";
    case nk::KeyCode::Numpad2:
        return "Numpad 2";
    case nk::KeyCode::Numpad3:
        return "Numpad 3";
    case nk::KeyCode::Numpad4:
        return "Numpad 4";
    case nk::KeyCode::Numpad5:
        return "Numpad 5";
    case nk::KeyCode::Numpad6:
        return "Numpad 6";
    case nk::KeyCode::Numpad7:
        return "Numpad 7";
    case nk::KeyCode::Numpad8:
        return "Numpad 8";
    case nk::KeyCode::Numpad9:
        return "Numpad 9";
    case nk::KeyCode::Numpad0:
        return "Numpad 0";
    case nk::KeyCode::NumpadPeriod:
        return "Numpad .";
    case nk::KeyCode::LeftCtrl:
        return "Left Ctrl";
    case nk::KeyCode::LeftAlt:
        return "Left Alt";
    case nk::KeyCode::LeftSuper:
        return "Left Super";
    case nk::KeyCode::RightCtrl:
        return "Right Ctrl";
    case nk::KeyCode::RightAlt:
        return "Right Alt";
    case nk::KeyCode::RightSuper:
        return "Right Super";
    case nk::KeyCode::Unknown:
    default:
        break;
    }
    return "Unknown";
}

std::string gamepad_control_label(const platform::GamepadControl& control) {
    if (control.kind == platform::GamepadControlKind::BothStickClicks)
        return "L3 + R3";
    if (control.kind == platform::GamepadControlKind::None)
        return "Unbound";
    for (const auto& option : kGamepadControlOptions) {
        if (option.control == control) {
            return option.label;
        }
    }
    return platform::gamepad_control_token(control);
}

void MapperBusGuiController::save_controller_hardware_change(
    app::MapperBusConfiguration proposed,
    const app::ControllerHardwareSettings& settings,
    std::string success_message) {
    begin_configuration_change(
        std::move(proposed),
        [this, settings] { app::apply_controller_hardware(session_->emulator(), settings); },
        std::move(success_message));
}

void MapperBusGuiController::change_controller_hardware(
    const app::ControllerHardwareOverrides& change) {
    update_configuration_from_state();
    auto proposed = configuration_;
    const auto identity = session_->game_identity();
    auto saved = app::controller_hardware_for_game(proposed, identity, change);
    if (proposed.game_controllers.contains(identity))
        app::remember_controller_hardware(proposed, identity, saved);
    else
        app::set_controller_hardware(proposed.input, saved);
    // A state may have restored different hardware. Only the edited field changes
    // in the running machine; unrelated saved preferences remain intact too.
    auto active = app::controller_hardware(session_->emulator());
    change.apply_to(active);
    save_controller_hardware_change(std::move(proposed), active);
}

void MapperBusGuiController::remember_game_controller_hardware(bool remember) {
    const auto identity = session_->game_identity();
    if (identity.empty())
        return;
    update_configuration_from_state();
    auto proposed = configuration_;
    auto settings = app::controller_hardware(session_->emulator());
    if (remember)
        app::remember_controller_hardware(proposed, identity, settings);
    else {
        proposed.game_controllers.erase(identity);
        settings = app::controller_hardware(proposed.input);
    }
    save_controller_hardware_change(std::move(proposed),
                                    settings,
                                    remember ? "Controller hardware remembered for this game."
                                             : "Using global controller hardware defaults.");
}

void MapperBusGuiController::remember_game_assignments(bool remember) {
    const auto identity = session_->game_identity();
    if (identity.empty())
        return;
    update_configuration_from_state();
    auto proposed = configuration_;
    if (remember) {
        platform::GamepadAssignments assignments;
        for (int player = 0; player < platform::kInputProfileCount; ++player)
            assignments[player] =
                platform::gamepad_assignment(input_backend_->player_input(player).gamepad_config());
        proposed.game_gamepads[identity] = std::move(assignments);
    } else {
        proposed.game_gamepads.erase(identity);
    }
    begin_configuration_change(std::move(proposed), [this, identity] {
        input_backend_->set_gamepad_assignments(
            app::gamepad_assignments_for_game(configuration_, identity));
    });
}

void MapperBusGuiController::open_gamepad_assignment() {
#ifdef MAPPERBUS_HAVE_SDL3_GAMEPAD
    if (gamepad_assignment_dialog_ || rebind_dialog_ || input_monitor_dialog_)
        return;
    refresh_ui();
    update_configuration_from_state();
    const auto snapshot = actions_->snapshot();
    resume_after_gamepad_assignment_ = snapshot.has_cartridge && !snapshot.paused;
    if (resume_after_gamepad_assignment_)
        actions_->pause();
    input_backend_->set_assignment_capture(true);
    gamepad_assignment_profiles_ = NodalKitInput::gamepad_assignment_profiles(
        snapshot.controller_mode, snapshot.expansion_controllers);
    std::vector<std::string> roles;
    for (int player : gamepad_assignment_profiles_)
        roles.push_back(input_profile_name(player, snapshot.controller_mode));
    gamepad_assignment_ = std::make_unique<Sdl3GamepadAssignment>(std::move(roles));
    auto dialog = nk::Dialog::create("Assign Gamepads");
    gamepad_assignment_dialog_ = dialog;
    dialog->set_presentation_style(nk::DialogPresentationStyle::Sheet);
    dialog->set_minimum_panel_width(460.0F);
    dialog->set_default_response(nk::DialogResponse::Cancel);
    dialog->add_button("Cancel", nk::DialogResponse::Cancel);
    auto content = Box::vertical(10.0F);
    auto instructions =
        nk::Label::create("Press a button for each role below, in order. Bindings are kept.");
    instructions->set_wrapping(true);
    content->append(instructions);
    gamepad_assignment_status_ = nk::Label::create(gamepad_assignment_->status());
    gamepad_assignment_status_->set_wrapping(true);
    content->append(gamepad_assignment_status_);
    for (std::size_t player = 0; player < gamepad_assignment_profiles_.size(); ++player) {
        auto label = nk::Label::create(gamepad_assignment_->role_name(player) + ": Not assigned");
        label->set_wrapping(true);
        gamepad_assignment_labels_[player] = label;
        content->append(label);
    }
    auto finish_help =
        nk::Label::create("Changes are saved after all listed controllers are assigned and buttons "
                          "are released. Cancel keeps existing assignments.");
    finish_help->set_wrapping(true);
    content->append(finish_help);
    dialog->set_content(content);
    (void)dialog->on_response().connect(
        [this, weak_dialog = std::weak_ptr<nk::Dialog>(dialog)](nk::DialogResponse response) {
            const auto closed = weak_dialog.lock();
            if (!closed || gamepad_assignment_dialog_ != closed)
                return;
            gamepad_assignment_dialog_.reset();
            gamepad_assignment_.reset();
            gamepad_assignment_profiles_.clear();
            gamepad_assignment_status_.reset();
            gamepad_assignment_labels_.fill(nullptr);
            input_backend_->set_assignment_capture(false);
            if (response == nk::DialogResponse::Accept) {
                (void)input_backend_->consume_gamepad_assignment_changes();
                set_message("Gamepads assigned. Button bindings retained.");
            } else if (response == nk::DialogResponse::Custom) {
                set_message("Saving controller assignments…");
            } else {
                set_message("Gamepad assignment cancelled.");
            }
            if (resume_after_gamepad_assignment_)
                actions_->resume();
            resume_after_gamepad_assignment_ = false;
            refresh_ui();
            refresh_settings_dialog_sections();
            if (settings_tabs_)
                settings_tabs_->grab_focus();
        });
    gamepad_assignment_last_poll_ = std::chrono::steady_clock::now();
    dialog->present(settings_host_window());
#else
    set_message("Gamepad support is unavailable in this build.");
#endif
}

void MapperBusGuiController::cancel_gamepad_assignment() {
    if (gamepad_assignment_dialog_) {
        const auto dialog = gamepad_assignment_dialog_;
        dialog->close(nk::DialogResponse::Cancel);
    }
}

void MapperBusGuiController::poll_gamepad_assignment() {
#ifdef MAPPERBUS_HAVE_SDL3_GAMEPAD
    if (!gamepad_assignment_ || !gamepad_assignment_dialog_)
        return;
    const auto now = std::chrono::steady_clock::now();
    if (now - gamepad_assignment_last_poll_ < std::chrono::milliseconds(16))
        return;
    gamepad_assignment_last_poll_ = now;
    gamepad_assignment_->poll();
    const auto& status = gamepad_assignment_->status();
    if (gamepad_assignment_status_->text() != status)
        gamepad_assignment_status_->set_text(status);
    for (std::size_t player = 0; player < gamepad_assignment_profiles_.size(); ++player) {
        const auto text = gamepad_assignment_->role_name(player) + ": " +
                          gamepad_assignment_->device_name(player);
        if (gamepad_assignment_labels_[player]->text() != text)
            gamepad_assignment_labels_[player]->set_text(text);
    }
    if (!gamepad_assignment_->ready())
        return;
    if (configuration_change_)
        return;
    std::optional<app::MapperBusConfiguration> proposal;
    // Stage and validate devices using the existing atomic assignment seam,
    // but reject live commit until the owned configuration write succeeds.
    (void)input_backend_->assign_gamepads(
        gamepad_assignment_profiles_,
        gamepad_assignment_->assignments(),
        [this, &proposal](auto profiles) {
            auto updated = configuration_;
            for (std::size_t player = 0; player < gamepad_assignment_profiles_.size(); ++player)
                app::remember_gamepad_profile(updated,
                                              session_->game_identity(),
                                              gamepad_assignment_profiles_[player],
                                              profiles[player]);
            proposal = std::move(updated);
            return false;
        });
    const auto dialog = gamepad_assignment_dialog_;
    if (!proposal) {
        dialog->close(nk::DialogResponse::Cancel);
        set_message(
            "A controller changed before assignment. Existing assignments were kept; try again.");
        return;
    }
    const auto profiles = gamepad_assignment_profiles_;
    const auto chosen_span = gamepad_assignment_->assignments();
    const std::vector<SDL_JoystickID> chosen(chosen_span.begin(), chosen_span.end());
    dialog->close(nk::DialogResponse::Custom);
    begin_configuration_change(std::move(*proposal), [this, profiles, chosen] {
        if (input_backend_->assign_gamepads(profiles, chosen)) {
            (void)input_backend_->consume_gamepad_assignment_changes();
            set_message("Gamepads assigned. Button bindings retained.");
        } else {
            set_message("Settings saved, but a controller disconnected before assignment. "
                        "Reconnect it and run Assign Gamepads again.");
        }
    });
#endif
}

void MapperBusGuiController::open_rebind_dialog(RebindDevice device, platform::InputAction button) {
    pending_rebind_ = PendingInputRebind{
        .device = device,
        .button = button,
        .started_at = std::chrono::steady_clock::now(),
    };
    if (device == RebindDevice::Gamepad) {
        pending_rebind_->initially_pressed_gamepad_controls =
            input_backend_->player_input(settings_input_player_)
                .pressed_gamepad_controls(gamepad_capture_controls());
    }

    const std::string target =
        input_profile_name(settings_input_player_, actions_->snapshot().controller_mode) + " · " +
        button_name(button);
    const bool keyboard = device == RebindDevice::Keyboard;
    rebind_dialog_ = nk::Dialog::create("Rebind " + target);
    rebind_dialog_->set_presentation_style(nk::DialogPresentationStyle::Sheet);
    rebind_dialog_->set_minimum_panel_width(420.0F);
    rebind_dialog_->add_button("Cancel", nk::DialogResponse::Cancel);
    rebind_dialog_->add_button("Clear", nk::DialogResponse::Custom);

    auto content = Box::vertical(10.0F);
    content->set_focusable(true);
    content->append(SecondaryText::create(keyboard ? "Press a keyboard key. Escape cancels."
                                                   : "Press a gamepad button or move a stick."));
    content->append(SecondaryText::create("Conflicts are swapped with the previous binding."));

    if (!keyboard && button == platform::InputAction::Rewind) {
        auto chord = nk::Button::create("Use L3 + R3");
        (void)chord->on_clicked().connect([this, button] {
            apply_gamepad_rebind(button, {.kind = platform::GamepadControlKind::BothStickClicks});
        });
        content->append(chord);
    }

    if (keyboard) {
        auto keyboard_controller = std::make_shared<nk::KeyboardController>();
        (void)keyboard_controller->on_key_pressed().connect(
            [this](int key_code, int /*modifiers*/) {
                if (!pending_rebind_ || pending_rebind_->device != RebindDevice::Keyboard) {
                    return;
                }
                const auto key = static_cast<nk::KeyCode>(key_code);
                if (key == nk::KeyCode::Escape) {
                    cancel_rebind_dialog();
                    return;
                }
                if (key == nk::KeyCode::Unknown) {
                    return;
                }
                if (NodalKitInput::is_reserved_game_key(key)) {
                    pending_rebind_.reset();
                    if (rebind_dialog_) {
                        auto dialog = rebind_dialog_;
                        rebind_dialog_.reset();
                        dialog->close(nk::DialogResponse::Cancel);
                    }
                    set_message(reserved_key_message(key));
                    focus_game_surface();
                    return;
                }
                apply_keyboard_rebind(pending_rebind_->button, key);
            });
        // Capture at the dialog boundary so keys arrive from either its content
        // or the modal root during native focus restoration.
        rebind_dialog_->add_controller(std::move(keyboard_controller));
    }

    rebind_dialog_->set_content(content);
    const auto weak_dialog = std::weak_ptr{rebind_dialog_};
    (void)rebind_dialog_->on_response().connect([this, weak_dialog](nk::DialogResponse response) {
        const auto dialog = weak_dialog.lock();
        if (!dialog || rebind_dialog_ != dialog)
            return;
        if (pending_rebind_ && response == nk::DialogResponse::Custom) {
            const auto pending = *pending_rebind_;
            if (pending.device == RebindDevice::Keyboard) {
                apply_keyboard_rebind(pending.button, nk::KeyCode::Unknown);
            } else {
                apply_gamepad_rebind(pending.button, {.kind = platform::GamepadControlKind::None});
            }
            return;
        }
        if (pending_rebind_) {
            pending_rebind_.reset();
            set_message("Input rebinding cancelled.");
        }
        rebind_dialog_.reset();
        focus_game_surface();
    });
    rebind_dialog_->present(settings_host_window());
    app_.event_loop().post([content] { content->grab_focus(); }, "mapperbus.rebind-focus");
}

void MapperBusGuiController::close_rebind_dialog() {
    pending_rebind_.reset();
    if (rebind_dialog_) {
        auto dialog = rebind_dialog_;
        rebind_dialog_.reset();
        dialog->close(nk::DialogResponse::Accept);
    }
}

void MapperBusGuiController::cancel_rebind_dialog() {
    pending_rebind_.reset();
    if (rebind_dialog_) {
        auto dialog = rebind_dialog_;
        rebind_dialog_.reset();
        dialog->close(nk::DialogResponse::Cancel);
    }
    set_message("Input rebinding cancelled.");
}

void MapperBusGuiController::poll_pending_rebind() {
    if (!pending_rebind_ || pending_rebind_->device != RebindDevice::Gamepad) {
        return;
    }

    const auto elapsed = std::chrono::steady_clock::now() - pending_rebind_->started_at;
    if (elapsed < std::chrono::milliseconds(150)) {
        return;
    }

    const auto pressed = input_backend_->player_input(settings_input_player_)
                             .pressed_gamepad_controls(gamepad_capture_controls());
    auto& initially_pressed = pending_rebind_->initially_pressed_gamepad_controls;
    std::erase_if(initially_pressed, [&pressed](const platform::GamepadControl& control) {
        return std::none_of(
            pressed.begin(), pressed.end(), [&](const platform::GamepadControl& candidate) {
                return candidate == control;
            });
    });
    for (const auto& control : pressed) {
        const auto already_pressed = std::any_of(
            initially_pressed.begin(),
            initially_pressed.end(),
            [&](const platform::GamepadControl& candidate) { return candidate == control; });
        if (!already_pressed) {
            apply_gamepad_rebind(pending_rebind_->button, control);
            return;
        }
    }
}

void MapperBusGuiController::apply_keyboard_rebind(platform::InputAction button, nk::KeyCode key) {
    if (button == platform::InputAction::Rewind && key != nk::KeyCode::Unknown) {
        for (int player = 0; player < platform::kInputProfileCount; ++player) {
            if (player != settings_input_player_ &&
                input_backend_->player_input(player).has_gameplay_key(key)) {
                close_rebind_dialog();
                set_message(key_label(key) + " is used by " +
                            input_profile_name(player, actions_->snapshot().controller_mode) +
                            ". Choose another rewind key or change that binding first.");
                return;
            }
        }
    }
    const auto previous = input_backend_->player_input(settings_input_player_).binding(button);
    std::optional<platform::InputAction> conflict_button;
    for (const auto other : kBindingOrder) {
        if (key != nk::KeyCode::Unknown && other != button &&
            input_backend_->player_input(settings_input_player_).binding(other) == key) {
            conflict_button = other;
            break;
        }
    }

    const auto commit =
        [this, player = settings_input_player_, button, key, previous, conflict_button] {
            if (conflict_button) {
                input_backend_->player_input(player).set_binding(*conflict_button, previous);
            }
            input_backend_->player_input(player).set_binding(button, key);
            save_configuration_state();

            std::string message = button_name(button) + " mapped to " + key_label(key) + ".";
            if (conflict_button) {
                message += " Replaced " + button_name(*conflict_button) + ".";
            }
            set_message(std::move(message));
            refresh_settings_dialog_sections();
            refresh_ui();
        };

    if (conflict_button) {
        close_rebind_dialog();
        auto dialog = nk::Dialog::create(
            "Replace binding?",
            key_label(key) + " is already used by the " + button_name(*conflict_button) +
                " button. Replace swaps them: " + button_name(*conflict_button) + " moves to " +
                key_label(previous) + ".");
        dialog->add_button("Cancel", nk::DialogResponse::Cancel);
        dialog->add_button("Replace", nk::DialogResponse::Accept);
        (void)dialog->on_response().connect([this, commit](nk::DialogResponse response) {
            if (response == nk::DialogResponse::Accept) {
                commit();
            } else {
                set_message("Input rebinding cancelled.");
            }
            focus_game_surface();
        });
        dialog->present(settings_host_window());
        return;
    }

    commit();
    close_rebind_dialog();
}

void MapperBusGuiController::apply_gamepad_rebind(platform::InputAction button,
                                                  platform::GamepadControl control) {
    const auto previous =
        input_backend_->player_input(settings_input_player_).gamepad_binding(button);
    std::optional<platform::InputAction> conflict_button;
    for (const auto other : kBindingOrder) {
        if (control.kind != platform::GamepadControlKind::None && other != button &&
            input_backend_->player_input(settings_input_player_).gamepad_binding(other) ==
                control) {
            conflict_button = other;
            break;
        }
    }

    const auto commit =
        [this, player = settings_input_player_, button, control, previous, conflict_button] {
            if (conflict_button) {
                input_backend_->player_input(player).set_gamepad_binding(*conflict_button,
                                                                         previous);
            }
            input_backend_->player_input(player).set_gamepad_binding(button, control);
            save_configuration_state();

            std::string message = button_name(button) + " gamepad input mapped to " +
                                  gamepad_control_label(control) + ".";
            if (conflict_button) {
                message += " Replaced " + button_name(*conflict_button) + ".";
            }
            set_message(std::move(message));
            refresh_settings_dialog_sections();
            refresh_ui();
        };

    if (conflict_button) {
        close_rebind_dialog();
        auto dialog =
            nk::Dialog::create("Replace binding?",
                               gamepad_control_label(control) + " is already used by the " +
                                   button_name(*conflict_button) +
                                   " button. Replace swaps them: " + button_name(*conflict_button) +
                                   " moves to " + gamepad_control_label(previous) + ".");
        dialog->add_button("Cancel", nk::DialogResponse::Cancel);
        dialog->add_button("Replace", nk::DialogResponse::Accept);
        (void)dialog->on_response().connect([this, commit](nk::DialogResponse response) {
            if (response == nk::DialogResponse::Accept) {
                commit();
            } else {
                set_message("Input rebinding cancelled.");
            }
            focus_game_surface();
        });
        dialog->present(settings_host_window());
        return;
    }

    commit();
    close_rebind_dialog();
}

std::string MapperBusGuiController::input_status_text() const {
    for (int player = 0; player < platform::kInputProfileCount; ++player) {
        const auto& input = input_backend_->player_input(player);
        if (!input.uses_default_bindings() || !input.uses_default_gamepad_bindings()) {
            return "Input custom";
        }
    }
    return "Input default";
}

std::string MapperBusGuiController::input_test_status_text() const {
    std::vector<std::string> pressed;
    for (const auto button : kBindingOrder) {
        if (input_backend_->is_action_pressed(settings_input_player_, button) ||
            (settings_window_ && settings_window_->is_visible() && settings_window_->is_focused() &&
             settings_window_->is_key_pressed(
                 input_backend_->player_input(settings_input_player_).binding(button)))) {
            pressed.push_back(button_name(button));
        }
    }

    if (pressed.empty()) {
        return "Click a binding to change it. Hold a key to test.";
    }

    std::string text = "Holding: ";
    for (std::size_t index = 0; index < pressed.size(); ++index) {
        if (index > 0) {
            text += " + ";
        }
        text += pressed[index];
    }
    return text;
}

} // namespace mapperbus::frontend
