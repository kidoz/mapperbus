#include "frontends/nodalkit/gui_presentation.hpp"

#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace mapperbus::frontend {
namespace {

std::string basename_for_display(std::string_view path) {
    if (path.empty()) {
        return "No ROM loaded";
    }

    const auto parsed = std::filesystem::path(path);
    if (parsed.filename().empty()) {
        return std::string(path);
    }
    return parsed.filename().string();
}

} // namespace

void style_welcome_button(const GuiHost& app) {
    const auto selection =
        nk::resolve_theme_selection(app.theme_selection(), app.system_preferences());
    if (selection.high_contrast || selection.color_scheme != nk::ColorScheme::Light)
        return;

    const auto theme = nk::Theme::active();
    const std::vector<std::string> classes{"button", "suggested", "welcome-open"};
    theme->add_rule({.selector = {.type_name = {}, .classes = classes},
                     .properties = {{"background", std::string("accent-soft")},
                                    {"text-color", std::string("text-primary")}}});
    // Hover and press still use the toolkit's solid suggested-button fills.
    for (auto state : {nk::StateFlags::Hovered, nk::StateFlags::Pressed}) {
        theme->add_rule({.selector = {.type_name = {}, .classes = classes, .pseudo_state = state},
                         .properties = {{"text-color", std::string("accent-contrast")}}});
    }
}

// localtime_r is POSIX; Windows exposes localtime_s with the arguments swapped.
int preview_scale_index(MapperBusGuiController::PreviewScaleOption option) {
    switch (option) {
    case MapperBusGuiController::PreviewScaleOption::Smooth:
        return 1;
    case MapperBusGuiController::PreviewScaleOption::Xbrz2x:
        return 2;
    case MapperBusGuiController::PreviewScaleOption::Fsr2x:
        return 3;
    case MapperBusGuiController::PreviewScaleOption::PixelPerfect:
    default:
        return 0;
    }
}

MapperBusGuiController::PreviewScaleOption preview_scale_for_index(int index) {
    switch (index) {
    case 1:
        return MapperBusGuiController::PreviewScaleOption::Smooth;
    case 2:
        return MapperBusGuiController::PreviewScaleOption::Xbrz2x;
    case 3:
        return MapperBusGuiController::PreviewScaleOption::Fsr2x;
    case 0:
    default:
        return MapperBusGuiController::PreviewScaleOption::PixelPerfect;
    }
}

int picture_fit_index(PreviewFit option) {
    switch (option) {
    case PreviewFit::Fill:
        return 1;
    case PreviewFit::Stretch:
        return 2;
    case PreviewFit::FourThree:
    default:
        return 0;
    }
}

PreviewFit picture_fit_for_index(int index) {
    switch (index) {
    case 1:
        return PreviewFit::Fill;
    case 2:
        return PreviewFit::Stretch;
    case 0:
    default:
        return PreviewFit::FourThree;
    }
}

nk::ThemeDensity density_for_index(int index) {
    switch (index) {
    case 1:
        return nk::ThemeDensity::Standard;
    case 2:
        return nk::ThemeDensity::Comfortable;
    case 3:
        return nk::ThemeDensity::Compact;
    case 0:
    default:
        return nk::ThemeDensity::SystemDefault;
    }
}

/// Build a GNOME boxed-list preference row: title on the left, an arbitrary
/// suffix control on the right. Replaces the flat labeled_row() for settings
/// that live inside a PreferencesGroup.
std::shared_ptr<nk::PreferencesRow> pref_row(std::string title,
                                             std::shared_ptr<nk::Widget> suffix,
                                             std::string subtitle) {
    auto row = nk::PreferencesRow::create(std::move(title), std::move(subtitle));
    if (suffix != nullptr) {
        // ComboBox uses its accessible name for the current selection.
        // Preserve that value and expose the row label as its description.
        if (dynamic_cast<nk::ComboBox*>(suffix.get()) != nullptr) {
            suffix->ensure_accessible().set_description(std::string(row->title()));
        } else {
            suffix->ensure_accessible().set_name(std::string(row->title()));
        }
        suffix->set_horizontal_size_policy(nk::SizePolicy::Preferred);
        row->set_suffix(std::move(suffix));
    }
    return row;
}

std::string title_for_display(std::string_view path) {
    if (path.empty()) {
        return "MapperBus";
    }

    const auto parsed = std::filesystem::path(path);
    auto title = parsed.stem().string();
    if (title.empty()) {
        title = basename_for_display(path);
    }

    std::string cleaned;
    cleaned.reserve(title.size());
    bool pending_space = false;
    for (const auto character : title) {
        if (character == '-' || character == '_' || character == ' ') {
            pending_space = !cleaned.empty();
            continue;
        }
        if (pending_space) {
            cleaned += ' ';
            pending_space = false;
        }
        cleaned += character;
    }
    return cleaned.empty() ? "MapperBus" : cleaned;
}

std::string region_name(core::Region region) {
    switch (region) {
    case core::Region::PAL:
        return "PAL";
    case core::Region::Dendy:
        return "Hybrid";
    case core::Region::Multi:
        return "Multi";
    default:
        return "NTSC";
    }
}

} // namespace mapperbus::frontend
