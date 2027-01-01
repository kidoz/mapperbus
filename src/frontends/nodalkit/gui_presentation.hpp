#pragma once

#include <nk/widgets/preferences.h>

#include "frontends/nodalkit/gui_controller.hpp"

namespace mapperbus::frontend {

inline constexpr auto kBindingOrder = std::array{platform::InputAction::Up,
                                                 platform::InputAction::Down,
                                                 platform::InputAction::Left,
                                                 platform::InputAction::Right,
                                                 platform::InputAction::A,
                                                 platform::InputAction::B,
                                                 platform::InputAction::TurboA,
                                                 platform::InputAction::TurboB,
                                                 platform::InputAction::Start,
                                                 platform::InputAction::Select,
                                                 platform::InputAction::Microphone,
                                                 platform::InputAction::Rewind};

void style_welcome_button(const GuiHost& app);
int preview_scale_index(MapperBusGuiController::PreviewScaleOption option);
MapperBusGuiController::PreviewScaleOption preview_scale_for_index(int index);
int picture_fit_index(PreviewFit option);
PreviewFit picture_fit_for_index(int index);
nk::ThemeDensity density_for_index(int index);
std::shared_ptr<nk::PreferencesRow> pref_row(std::string title,
                                             std::shared_ptr<nk::Widget> suffix,
                                             std::string subtitle = {});
std::string title_for_display(std::string_view path);
std::string region_name(core::Region region);
std::string button_name(platform::InputAction button);
std::string key_label(nk::KeyCode key);
std::string gamepad_control_label(const platform::GamepadControl& control);

} // namespace mapperbus::frontend
