#include <algorithm>
#include <chrono>
#include <filesystem>
#include <format>
#include <nk/widgets/label.h>
#include <nk/widgets/spinner.h>
#include <string>
#include <utility>
#include <vector>

#include "app/rom_source.hpp"
#include "frontends/nodalkit/gui_controller.hpp"
#include "frontends/nodalkit/gui_presentation.hpp"
#include "frontends/nodalkit/rom_load_error_dialog.hpp"

namespace mapperbus::frontend {
namespace {

std::string file_dialog_error_text(nk::FileDialogError error) {
    switch (error) {
    case nk::FileDialogError::Cancelled:
        return "Open ROM cancelled.";
    case nk::FileDialogError::Unsupported:
        return "Native open-file dialog is unsupported on this backend.";
    case nk::FileDialogError::Unavailable:
        return "Native open-file dialog is unavailable.";
    case nk::FileDialogError::Failed:
    default:
        return "Failed to open the native file dialog.";
    }
}

std::shared_ptr<nk::Dialog> make_bios_validation_dialog() {
    auto content = Box::vertical(12.0F);
    auto spinner = nk::Spinner::create();
    spinner->set_spinning(true);
    content->append(spinner);
    auto label = nk::Label::create("Reading and checking the selected 8 KiB BIOS…");
    label->set_wrapping(true);
    content->append(label);
    auto dialog = std::make_shared<FileOperationDialog>("Checking BIOS", true);
    dialog->set_content(FixedWidthSlot::create(480.0F, content));
    dialog->add_button("Cancel", nk::DialogResponse::Cancel);
    return dialog;
}

} // namespace

void MapperBusGuiController::browse_for_rom(bool recovering) {
    if (!startup_ready_ || close_intent_ || close_authorized_)
        return;
    auto failure = recovering ? failed_rom_load_ : nullptr;
    if (recovering) {
        if (!failure || failure->choosing_file)
            return;
        failure->choosing_file = true;
    } else if (modal_dialog_presented()) {
        return;
    }
    app_.open_file_dialog_async(
        "Open ROM",
        {"*.nes", "*.fds", "*.zip", "*.7z"},
        [this, failure](nk::OpenFileDialogResult dialog_result) {
            if (failure) {
                if (failed_rom_load_ != failure || close_intent_ || close_authorized_)
                    return;
                failure->choosing_file = false;
                if (!dialog_result) {
                    if (dialog_result.error() != nk::FileDialogError::Cancelled)
                        failure->chooser_error = file_dialog_error_text(dialog_result.error());
                    present_rom_load_error();
                    return;
                }
                dismiss_rom_load_error();
            }
            if (dialog_result) {
                attempt_open(*dialog_result);
                return;
            }

            if (dialog_result.error() != nk::FileDialogError::Cancelled) {
                set_message(file_dialog_error_text(dialog_result.error()));
            }
            focus_game_surface();
        });
}

void MapperBusGuiController::attempt_open(std::string rom_path,
                                          std::string member,
                                          std::string dcs_option_path,
                                          app::CartridgeLaunchOptions cartridge_options) {
    if (close_authorized_)
        return;
    if (!startup_ready_) {
        if (!rom_path.empty()) {
            initial_rom_request_ =
                InitialRomRequest{.path = std::move(rom_path),
                                  .member = std::move(member),
                                  .dcs_option_path = std::move(dcs_option_path),
                                  .cartridge_options = std::move(cartridge_options)};
            show_startup_view();
        }
        return;
    }
    if (loading_request_ || modal_dialog_presented())
        return;
    if (rom_path.empty()) {
        set_message("Open a ROM to start playback.");
        focus_game_surface();
        return;
    }
    if (auto initialized = session_->initialize(); !initialized) {
        set_message(initialized.error());
        return;
    }
    // Capture the old game's assignment scope before the content identity changes.
    update_configuration_from_state();
    close_settings();
    paused_before_rom_load_ = session_->paused();
    session_->set_paused(true);
    cartridge_options.run_ahead = configuration_.frontend.run_ahead;
    loading_request_ = app::RomLoadRequest{
        .path = std::move(rom_path),
        .member = std::move(member),
        .fds_bios_path = configuration_.fds_bios_path,
        .audio_settings = session_->audio_settings(),
        .state_storage = configuration_.save_states,
        .persistence_directory = {},
        .dcs_option_path = std::move(dcs_option_path),
        .cartridge_options = std::move(cartridge_options),
    };
    if (session_->has_cartridge()) {
        // Save before reading replacement persistence, including reopening the same game.
        present_rom_loading(true);
        if (auto started = session_->start_rom_save(rom_loader_); !started) {
            show_rom_load_error(started.error());
        }
    } else {
        start_rom_read();
    }
}

void MapperBusGuiController::present_rom_loading(bool saving) {
    dismiss_rom_loading();
    auto content = Box::vertical(12.0F);
    auto spinner = nk::Spinner::create();
    spinner->set_spinning(true);
    content->append(spinner);
    auto explanation = nk::Label::create(saving ? "Saving progress before opening the next game…"
                                                : "Reading and checking the selected ROM…");
    explanation->set_wrapping(true);
    content->append(explanation);
    if (!saving) {
        loading_status_ = explanation;
        if (app::is_rom_archive(loading_request_->path))
            explanation->set_text("Opening archive…");
    }
    auto filename =
        nk::Label::create(std::filesystem::path(loading_request_->path).filename().string());
    filename->set_wrapping(true);
    content->append(filename);
    loading_dialog_ = std::make_shared<FileOperationDialog>(
        saving ? "Saving Current Game" : "Opening ROM", !saving);
    loading_dialog_->set_content(FixedWidthSlot::create(440.0F, content));
    if (!saving)
        loading_dialog_->add_button("Cancel", nk::DialogResponse::Cancel);
    (void)loading_dialog_->on_response().connect([this](nk::DialogResponse) {
        if (!loading_dialog_ || !rom_loader_.cancel())
            return;
        // Invalidate the result during dispatch, before a timer can adopt it.
        // Widget retirement still waits for dispatch to unwind.
        auto dialog = loading_dialog_;
        app_.event_loop().post(
            [this, dialog] {
                if (loading_dialog_ != dialog)
                    return;
                abandon_rom_load("Opening ROM cancelled.");
            },
            "mapperbus.rom-cancel");
    });
    loading_dialog_->present(window_);
}

void MapperBusGuiController::dismiss_rom_loading() {
    loading_status_.reset();
    auto dialog = std::exchange(loading_dialog_, {});
    if (dialog && dialog->is_presented())
        dialog->close();
}

void MapperBusGuiController::start_rom_read() {
    present_rom_loading(false);
    if (auto started = rom_loader_.start(*loading_request_); !started)
        show_rom_load_error(started.error());
}

void MapperBusGuiController::abandon_rom_load(std::string message) {
    loading_request_.reset();
    dismiss_rom_loading();
    session_->set_paused(paused_before_rom_load_);
    frame_accumulator_ = std::chrono::nanoseconds{0};
    last_tick_time_ = std::chrono::steady_clock::now();
    set_message(std::move(message));
    refresh_ui();
    focus_game_surface();
}

void MapperBusGuiController::show_rom_load_error(std::string error,
                                                 std::optional<std::string> bios_member) {
    if (close_intent_ || !loading_request_) {
        abandon_rom_load("Failed to open ROM: " + error);
        return;
    }
    failed_rom_load_ = std::make_shared<FailedRomLoad>(FailedRomLoad{
        .path = loading_request_->path,
        .member = bios_member.value_or(loading_request_->member),
        .dcs_option_path = loading_request_->dcs_option_path,
        .cartridge_options = loading_request_->cartridge_options,
        .error = std::move(error),
        .chooser_error = {},
        .needs_bios = bios_member.has_value(),
    });
    abandon_rom_load("Failed to open ROM: " + failed_rom_load_->error);
    present_rom_load_error();
}

void MapperBusGuiController::dismiss_rom_load_error(bool keep_request) {
    if (!keep_request) {
        (void)bios_validation_.cancel();
        failed_rom_load_.reset();
    }
    auto dialog = std::exchange(rom_error_dialog_, {});
    if (dialog && dialog->is_presented())
        dialog->close();
}

void MapperBusGuiController::present_rom_load_error() {
    if (!failed_rom_load_ || close_intent_ || close_authorized_)
        return;
    rom_error_dialog_ = make_rom_load_error_dialog(failed_rom_load_->path,
                                                   failed_rom_load_->member,
                                                   failed_rom_load_->error,
                                                   session_->has_cartridge(),
                                                   failed_rom_load_->chooser_error,
                                                   failed_rom_load_->needs_bios);
    const std::weak_ptr<nk::Dialog> weak_dialog = rom_error_dialog_;
    (void)rom_error_dialog_->on_response().connect(
        [this, weak_dialog](nk::DialogResponse response) {
            auto dialog = weak_dialog.lock();
            if (!dialog || rom_error_dialog_ != dialog || !failed_rom_load_)
                return;
            const int custom_id = dialog->custom_response_id();
            app_.event_loop().post(
                [this, dialog, response, custom_id] {
                    if (rom_error_dialog_ != dialog || !failed_rom_load_ || close_intent_ ||
                        close_authorized_)
                        return;
                    const auto failure = failed_rom_load_;
                    if (response == nk::DialogResponse::Custom && custom_id == kChooseAnotherRom) {
                        dismiss_rom_load_error(true);
                        browse_for_rom(true);
                    } else if (response == nk::DialogResponse::Custom &&
                               custom_id == kChooseRecoveryBios && failure->needs_bios) {
                        dismiss_rom_load_error(true);
                        choose_recovery_bios();
                    } else {
                        dismiss_rom_load_error();
                        if (response == nk::DialogResponse::Accept) {
                            // Recheck outgoing persistence and use current BIOS/settings.
                            attempt_open(failure->path,
                                         failure->member,
                                         failure->dcs_option_path,
                                         failure->cartridge_options);
                        } else {
                            set_message(session_->has_cartridge() ? "Kept current game."
                                                                  : "Opening ROM cancelled.");
                            refresh_ui();
                            focus_game_surface();
                        }
                    }
                },
                "mapperbus.rom-error-response");
        });
    rom_error_dialog_->present(window_);
    update_native_toolbar();
}

void MapperBusGuiController::choose_recovery_bios() {
    const auto failure = failed_rom_load_;
    if (!failure || !failure->needs_bios || failure->choosing_file || failure->checking_bios ||
        close_intent_ || close_authorized_)
        return;
    failure->choosing_file = true;
    app_.open_file_dialog_async(
        "Choose 8 KiB FDS BIOS",
        {"*.rom", "*.bin"},
        [this, failure](nk::OpenFileDialogResult result) {
            if (failed_rom_load_ != failure || close_intent_ || close_authorized_)
                return;
            failure->choosing_file = false;
            if (!result) {
                if (result.error() != nk::FileDialogError::Cancelled)
                    failure->chooser_error = file_dialog_error_text(result.error());
                present_rom_load_error();
                return;
            }
            auto started = bios_validation_.start(*result);
            if (!started) {
                failure->chooser_error = started.error();
                present_rom_load_error();
                return;
            }
            failure->checking_bios = true;
            rom_error_dialog_ = make_bios_validation_dialog();
            const std::weak_ptr<nk::Dialog> weak_dialog = rom_error_dialog_;
            (void)rom_error_dialog_->on_response().connect(
                [this, failure, weak_dialog](nk::DialogResponse) {
                    auto dialog = weak_dialog.lock();
                    if (!dialog || rom_error_dialog_ != dialog || failed_rom_load_ != failure ||
                        !bios_validation_.cancel())
                        return;
                    app_.event_loop().post(
                        [this, failure, dialog] {
                            if (failed_rom_load_ != failure || rom_error_dialog_ != dialog ||
                                close_intent_)
                                return;
                            dismiss_rom_load_error(true);
                            failure->checking_bios = false;
                            present_rom_load_error();
                        },
                        "mapperbus.bios-cancel");
                });
            rom_error_dialog_->present(window_);
        });
}

void MapperBusGuiController::poll_recovery_bios() {
    auto checked = bios_validation_.poll();
    if (!checked)
        return;
    const auto failure = failed_rom_load_;
    if (!failure || !failure->checking_bios || close_intent_ || close_authorized_)
        return;
    failure->checking_bios = false;
    dismiss_rom_load_error(true);
    if (!*checked) {
        failure->chooser_error = checked->error();
        present_rom_load_error();
        return;
    }
    update_configuration_from_state();
    auto proposed = configuration_;
    proposed.fds_bios_path = **checked;
    begin_configuration_change(
        std::move(proposed),
        [this, failure] {
            session_->set_fds_bios_path(configuration_.fds_bios_path);
            // Let configuration polling finish before a retry can take machine ownership.
            app_.event_loop().post(
                [this, failure] {
                    if (failed_rom_load_ != failure || close_intent_ || close_authorized_)
                        return;
                    dismiss_rom_load_error();
                    attempt_open(failure->path,
                                 failure->member,
                                 failure->dcs_option_path,
                                 failure->cartridge_options);
                },
                "mapperbus.bios-retry");
        },
        {},
        [this, failure] {
            if (failed_rom_load_ == failure && !close_intent_ && !close_authorized_) {
                failure->chooser_error =
                    "The BIOS setting was not saved. The previous BIOS remains selected.";
                present_rom_load_error();
            }
        });
}

void MapperBusGuiController::update_settings_bios_status(std::string text) {
    settings_bios_status_text_ = std::move(text);
    if (auto status = settings_bios_status_.lock()) {
        status->set_text(settings_bios_status_text_);
        status->set_visible(!settings_bios_status_text_.empty());
    }
}

void MapperBusGuiController::cancel_settings_bios() {
    (void)settings_bios_validation_.cancel();
    const bool changed = settings_bios_selection_ != nullptr;
    if (auto selection = std::exchange(settings_bios_selection_, {})) {
        if (auto row = selection->row.lock())
            row->suffix()->set_sensitive(true);
    }
    auto dialog = std::exchange(settings_bios_dialog_, {});
    if (dialog && dialog->is_presented())
        dialog->close();
    if (changed)
        update_native_toolbar();
}

void MapperBusGuiController::choose_settings_bios(std::weak_ptr<nk::PreferencesRow> weak_row) {
    if (settings_bios_selection_ || configuration_change_ || close_intent_ || close_authorized_ ||
        loading_request_ || failed_rom_load_ || settings_page_ != SettingsPage::General)
        return;
    const auto row = weak_row.lock();
    if (!row)
        return;
    auto selection = std::make_shared<SettingsBiosSelection>(SettingsBiosSelection{weak_row});
    settings_bios_selection_ = selection;
    row->suffix()->set_sensitive(false);
    update_settings_bios_status({});
    update_native_toolbar();
    app_.open_file_dialog_async(
        "Choose 8 KiB FDS BIOS",
        {"*.rom", "*.bin"},
        [this, selection](nk::OpenFileDialogResult result) {
            if (settings_bios_selection_ != selection || close_intent_ || close_authorized_)
                return;
            if (settings_window_ && settings_window_->is_visible())
                settings_window_->present();
            if (!result) {
                cancel_settings_bios();
                if (result.error() != nk::FileDialogError::Cancelled)
                    update_settings_bios_status(file_dialog_error_text(result.error()));
                update_native_toolbar();
                return;
            }
            if (auto started = settings_bios_validation_.start(*result); !started) {
                cancel_settings_bios();
                update_settings_bios_status(started.error());
                update_native_toolbar();
                return;
            }
            settings_bios_dialog_ = make_bios_validation_dialog();
            const std::weak_ptr<nk::Dialog> weak_dialog = settings_bios_dialog_;
            (void)settings_bios_dialog_->on_response().connect([this, selection, weak_dialog](
                                                                   nk::DialogResponse) {
                auto dialog = weak_dialog.lock();
                if (!dialog || settings_bios_dialog_ != dialog ||
                    settings_bios_selection_ != selection || !settings_bios_validation_.cancel())
                    return;
                app_.event_loop().post(
                    [this, selection, dialog] {
                        if (settings_bios_selection_ != selection ||
                            settings_bios_dialog_ != dialog)
                            return;
                        cancel_settings_bios();
                        update_settings_bios_status("BIOS check cancelled.");
                        update_native_toolbar();
                    },
                    "mapperbus.settings-bios-cancel");
            });
            settings_bios_dialog_->present(settings_host_window());
        });
}

void MapperBusGuiController::poll_settings_bios() {
    auto checked = settings_bios_validation_.poll();
    if (!checked)
        return;
    const bool visible = (settings_window_ && settings_window_->is_visible()) ||
                         (settings_dialog_ && settings_dialog_->is_presented());
    if (!settings_bios_selection_ || !visible || settings_page_ != SettingsPage::General ||
        close_intent_ || close_authorized_) {
        cancel_settings_bios();
        return;
    }
    cancel_settings_bios();
    if (!*checked) {
        update_settings_bios_status(checked->error());
        update_native_toolbar();
        return;
    }
    update_configuration_from_state();
    auto proposed = configuration_;
    proposed.fds_bios_path = **checked;
    begin_configuration_change(
        std::move(proposed),
        [this] { session_->set_fds_bios_path(configuration_.fds_bios_path); },
        "FDS BIOS selected for the next disk load.",
        [this] { update_settings_bios_status("The previous BIOS remains selected."); });
    update_native_toolbar();
}

void MapperBusGuiController::poll_rom_load() {
    if (auto status = loading_status_.lock()) {
        if (auto progress = rom_loader_.archive_progress()) {
            switch (progress->phase) {
            case app::ArchiveReadPhase::Open:
                status->set_text("Opening archive…");
                break;
            case app::ArchiveReadPhase::Header:
            case app::ArchiveReadPhase::Skip:
                status->set_text(
                    std::format("{}\n{} {} scanned",
                                progress->bytes == 0 ? "Scanning archive…" : "Checking archive…",
                                progress->entries,
                                progress->entries == 1 ? "entry" : "entries"));
                break;
            case app::ArchiveReadPhase::Data:
                status->set_text(std::format("Loading ROM…\n{} bytes decoded", progress->bytes));
                break;
            case app::ArchiveReadPhase::Close:
                status->set_text(progress->bytes == 0 ? "Checking archive…" : "Checking ROM…");
                break;
            }
        }
    }
    const auto phase = rom_loader_.phase();
    auto completed = rom_loader_.poll();
    if (!completed)
        return;
    if (phase == app::AsyncRomLoader::Phase::Saving) {
        core::Result<void> saved;
        if (!*completed)
            saved = std::unexpected(completed->error());
        session_->finish_background_persistence(saved);
    }
    if (!*completed) {
        show_rom_load_error(completed->error(),
                            phase == app::AsyncRomLoader::Phase::Loading
                                ? rom_loader_.fds_bios_error_member()
                                : std::nullopt);
        return;
    }
    if (phase == app::AsyncRomLoader::Phase::Saving) {
        if (close_intent_) {
            abandon_rom_load("Opening ROM cancelled.");
            return;
        }
        start_rom_read();
        return;
    }
    auto media = std::move(**completed);
    if (!media.members.empty()) {
        dismiss_rom_loading();
        choose_archive_rom(std::move(media.path), std::move(media.members));
        return;
    }
    auto path = media.path;
    auto member = media.member;
    const bool dcs_pair = loading_request_ && !loading_request_->dcs_option_path.empty();
    session_->adopt_rom(std::move(media));
    loading_request_.reset();
    dismiss_rom_loading();
    finish_rom_open(path, member, dcs_pair);
}

void MapperBusGuiController::finish_rom_open(const std::string& rom_path,
                                             const std::string& member,
                                             bool dcs_pair) {
    input_backend_->set_gamepad_assignments(
        app::gamepad_assignments_for_game(configuration_, session_->game_identity()));
    active_state_slot_ = app::selected_state_slot(configuration_, session_->game_identity());
    if (!dcs_pair)
        touch_recent_rom(configuration_, rom_path, session_->current_rom_member());
    save_configuration_state();
    detected_region_ = actions_->snapshot().region;
    app::apply_controller_hardware(
        session_->emulator(),
        app::controller_hardware_for_game(configuration_, session_->game_identity()));
    apply_region_preference();
    refresh_settings_dialog_sections();
    actions_->step_frame();
    frame_accumulator_ = std::chrono::nanoseconds{0};
    last_tick_time_ = std::chrono::steady_clock::now();
    refresh_preview();
    set_message("Loaded " + title_for_display(member.empty() ? rom_path : member) +
                (dcs_pair ? " with DCS option ROM." : ".") +
                (configuration_.frontend.run_ahead && !session_->run_ahead_enabled()
                     ? " Run-ahead unavailable for this cartridge."
                     : ""));
    refresh_ui();
    fit_window_to_picture();
    focus_game_surface();
}

void MapperBusGuiController::choose_archive_rom(std::string rom_path,
                                                std::vector<std::string> members) {
    auto combo = nk::ComboBox::create();
    combo->set_items(members);
    combo->set_selected_index(0);
    auto content = Box::vertical(12.0F);
    content->append(SecondaryText::create("Choose a ROM from " +
                                          std::filesystem::path(rom_path).filename().string()));
    content->append(combo);
    archive_dialog_ = nk::Dialog::create("Open Archived ROM");
    archive_dialog_->set_content(FixedWidthSlot::create(440.0F, content));
    archive_dialog_->add_button("Cancel", nk::DialogResponse::Cancel);
    archive_dialog_->add_button("Open", nk::DialogResponse::Accept);
    (void)archive_dialog_->on_response().connect(
        [this, combo, members = std::move(members)](nk::DialogResponse response) {
            auto dialog = archive_dialog_;
            const int index = combo->selected_index();
            // Release the dialog after its dispatch has unwound.
            app_.event_loop().post(
                [this, dialog, response, index, members] {
                    if (archive_dialog_ != dialog) {
                        return;
                    }
                    archive_dialog_.reset();
                    if (response == nk::DialogResponse::Accept && index >= 0 &&
                        static_cast<std::size_t>(index) < members.size()) {
                        loading_request_->member = members[static_cast<std::size_t>(index)];
                        start_rom_read();
                    } else {
                        abandon_rom_load("Opening ROM cancelled.");
                    }
                    focus_game_surface();
                    update_native_toolbar();
                },
                "mapperbus.archive-close");
        });
    archive_dialog_->present(window_);
    combo->grab_focus();
    update_native_toolbar();
}

void MapperBusGuiController::perform_disk_action(std::string_view action) {
    const auto snapshot = actions_->snapshot();
    core::Result<void> result;
    if (action == "fds.next") {
        result = session_->insert_disk_side((snapshot.disk_side + 1) %
                                            std::max(1, snapshot.disk_side_count));
    } else if (action == "fds.eject") {
        result = snapshot.disk_side < 0 ? session_->insert_disk_side(0) : session_->eject_disk();
    } else if (action == "fds.protect") {
        result = session_->set_disk_write_protected(!snapshot.disk_write_protected);
    }
    set_message(result ? "Disk control updated." : result.error());
    refresh_ui();
    focus_game_surface();
}

void MapperBusGuiController::open_disk_controls() {
    if (modal_dialog_presented())
        return;
    const auto snapshot = actions_->snapshot();
    auto content = Box::vertical(12.0F);
    if (snapshot.is_fds) {
        std::vector<std::string> labels;
        for (int side = 0; side < snapshot.disk_side_count; ++side) {
            labels.push_back("Disk " + std::to_string(side / 2 + 1) + " " +
                             (side % 2 == 0 ? "A" : "B"));
        }
        auto sides = nk::ComboBox::create();
        sides->set_items(std::move(labels));
        sides->set_selected_index(std::max(0, snapshot.disk_side));
        content->append(sides);
        auto insert = nk::Button::create("Insert Selected Side");
        (void)insert->on_clicked().connect([this, sides] {
            auto result = session_->insert_disk_side(sides->selected_index());
            set_message(result ? "Selected disk side inserted." : result.error());
            refresh_ui();
        });
        content->append(insert);
        auto eject = nk::Button::create("Eject Disk");
        (void)eject->on_clicked().connect([this] {
            auto result = session_->eject_disk();
            set_message(result ? "Disk ejected." : result.error());
            refresh_ui();
        });
        content->append(eject);
        auto protect = nk::Button::create(
            snapshot.disk_write_protected ? "Allow Disk Writes" : "Protect Disk Against Writes");
        (void)protect->on_clicked().connect([this, weak_button = std::weak_ptr{protect}] {
            const auto button = weak_button.lock();
            if (!button)
                return;
            const bool was_protected = actions_->snapshot().disk_write_protected;
            auto result = session_->set_disk_write_protected(!was_protected);
            if (result)
                button->set_label(was_protected ? "Protect Disk Against Writes"
                                                : "Allow Disk Writes");
            set_message(result ? "Disk write protection updated." : result.error());
            refresh_ui();
        });
        content->append(protect);
        auto save_status = nk::Label::create("");
        save_status->set_wrapping(true);
        disk_save_status_ = save_status;
        content->append(save_status);
        auto retry = nk::Button::create("Retry Disk Save");
        disk_save_retry_ = retry;
        (void)retry->on_clicked().connect([this] {
            auto saved = session_->retry_disk_save();
            set_message(saved ? "Disk save requested." : saved.error());
            refresh_ui();
        });
        content->append(retry);
        auto export_button = nk::Button::create("Export Modified Disk…");
        (void)export_button->on_clicked().connect([this] { choose_disk_export(); });
        content->append(export_button);
    } else
        content->append(SecondaryText::create("Open a .fds image to use disk controls."));
    fds_dialog_ = nk::Dialog::create("Disk Controls");
    fds_dialog_->set_content(FixedWidthSlot::create(480.0F, content));
    fds_dialog_->add_button("Done", nk::DialogResponse::Close);
    (void)fds_dialog_->on_response().connect([this](nk::DialogResponse) {
        auto dialog = fds_dialog_;
        app_.event_loop().post(
            [this, dialog] {
                if (fds_dialog_ == dialog)
                    fds_dialog_.reset();
                focus_game_surface();
                update_native_toolbar();
            },
            "mapperbus.fds-close");
    });
    fds_dialog_->present(window_);
    refresh_ui();
}

void MapperBusGuiController::choose_disk_export() {
    if (choosing_disk_export_ || disk_export_.busy() || close_intent_)
        return;
    choosing_disk_export_ = true;
    const std::weak_ptr<int> lifetime = disk_export_lifetime_;
    app_.save_file_dialog_async({.title = "Export FDS Disk",
                                 .suggested_filename = "modified-disk.fds",
                                 .filters = {"*.fds"}},
                                [this, lifetime](nk::SaveFileDialogResult result) {
                                    if (lifetime.expired())
                                        return;
                                    choosing_disk_export_ = false;
                                    if (close_intent_)
                                        return;
                                    if (!result) {
                                        if (result.error() != nk::FileDialogError::Cancelled)
                                            set_message(file_dialog_error_text(result.error()));
                                        return;
                                    }
                                    // Retire Disk Controls before presenting the progress sheet.
                                    if (fds_dialog_ && fds_dialog_->is_presented())
                                        fds_dialog_->close();
                                    choosing_disk_export_ = true;
                                    app_.event_loop().post(
                                        [this, path = std::move(*result)] {
                                            choosing_disk_export_ = false;
                                            if (!close_intent_)
                                                start_disk_export(path);
                                        },
                                        "mapperbus.export-start");
                                });
}

void MapperBusGuiController::dismiss_disk_export_dialog() {
    auto dialog = std::exchange(disk_export_dialog_, {});
    if (dialog && dialog->is_presented())
        dialog->close();
}

void MapperBusGuiController::start_disk_export(std::string path) {
    auto data = session_->disk_export_data();
    if (!data) {
        set_message(data.error());
        return;
    }
    disk_export_path_ = std::move(path);
    auto content = Box::vertical(12.0F);
    auto spinner = nk::Spinner::create();
    spinner->set_spinning(true);
    content->append(spinner);
    auto label = nk::Label::create("Exporting a copy of the current disk…");
    label->set_wrapping(true);
    disk_export_status_ = label;
    content->append(label);
    auto destination = nk::Label::create(disk_export_path_);
    destination->set_wrapping(true);
    content->append(destination);
    disk_export_dialog_ = std::make_shared<FileOperationDialog>("Exporting Disk", false);
    disk_export_dialog_->set_content(FixedWidthSlot::create(440.0F, content));
    disk_export_dialog_->present(window_);
    auto started =
        disk_export_.start({disk_export_path_, session_->current_rom_path(), std::move(*data)});
    if (!started) {
        dismiss_disk_export_dialog();
        set_message("Could not start disk export: " + started.error());
    }
    refresh_ui();
}

void MapperBusGuiController::poll_disk_export() {
    auto completed = disk_export_.poll();
    if (!completed)
        return;
    dismiss_disk_export_dialog();
    if (!*completed) {
        // Keep the failed export visible instead of hiding its error on exit.
        close_intent_.reset();
        close_ready_ = false;
        close_captured_ = false;
        auto content = Box::vertical(12.0F);
        auto error = nk::Label::create(completed->error());
        error->set_wrapping(true);
        content->append(error);
        auto destination = nk::Label::create(disk_export_path_);
        destination->set_wrapping(true);
        content->append(destination);
        auto help = nk::Label::create("Your game remains open. Choose Export Modified Disk "
                                      "again to retry or select another destination.");
        help->set_wrapping(true);
        content->append(help);
        disk_export_dialog_ = nk::Dialog::create("Could Not Export Disk");
        disk_export_dialog_->set_content(FixedWidthSlot::create(480.0F, content));
        disk_export_dialog_->add_button("Done", nk::DialogResponse::Close);
        (void)disk_export_dialog_->on_response().connect([this](nk::DialogResponse) {
            auto dialog = disk_export_dialog_;
            app_.event_loop().post(
                [this, dialog] {
                    if (disk_export_dialog_ == dialog) {
                        dismiss_disk_export_dialog();
                        refresh_ui();
                        focus_game_surface();
                    }
                },
                "mapperbus.export-error-close");
        });
        disk_export_dialog_->present(window_);
        set_message("Failed to export disk: " + completed->error());
    } else {
        set_message("Modified disk exported to " + **completed + ".");
        focus_game_surface();
    }
    refresh_ui();
}

} // namespace mapperbus::frontend
