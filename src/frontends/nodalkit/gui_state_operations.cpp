#include <chrono>
#include <format>
#include <nk/widgets/label.h>
#include <nk/widgets/spinner.h>
#include <utility>

#include "core/logger.hpp"
#include "frontends/nodalkit/gui_controller.hpp"

namespace mapperbus::frontend {

bool MapperBusGuiController::machine_worker_active() const {
    return close_saving_ || rom_loader_.phase() == app::AsyncRomLoader::Phase::Saving ||
           state_io_.phase() == app::AsyncStateIO::Phase::Saving;
}

void MapperBusGuiController::begin_state_operation(int slot, bool save) {
    if (modal_dialog_presented())
        return;
    if (!session_->has_cartridge()) {
        set_message(save ? "No ROM loaded to save state from."
                         : "No ROM loaded to load state into.");
        return;
    }
    if (slot < 0 || slot >= app::kSaveStateSlotCount) {
        set_message("Choose a state slot between 1 and 10.");
        return;
    }
    update_configuration_from_state();
    close_settings();
    pending_state_operation_ =
        PendingStateOperation{slot, save, session_->paused(), session_->state_path_for_slot(slot)};
    session_->set_paused(true);

    auto content = Box::vertical(12.0F);
    auto spinner = nk::Spinner::create();
    spinner->set_spinning(true);
    content->append(spinner);
    auto label = nk::Label::create(save ? "Saving the paused game. Please wait…"
                                        : "Reading the selected save-state…");
    label->set_wrapping(true);
    content->append(label);
    content->append(nk::Label::create("Slot " + std::to_string(slot + 1)));
    state_operation_dialog_ =
        std::make_shared<FileOperationDialog>(save ? "Saving State" : "Loading State", !save);
    state_operation_dialog_->set_content(FixedWidthSlot::create(440.0F, content));
    if (!save)
        state_operation_dialog_->add_button("Cancel", nk::DialogResponse::Cancel);
    (void)state_operation_dialog_->on_response().connect([this](nk::DialogResponse) {
        if (!state_operation_dialog_ || !state_io_.cancel())
            return;
        auto dialog = state_operation_dialog_;
        app_.event_loop().post(
            [this, dialog] {
                if (state_operation_dialog_ == dialog)
                    finish_state_operation("Loading state cancelled.", false);
            },
            "mapperbus.state-cancel");
    });
    state_operation_dialog_->present(window_);
    // Publish Paused before the writer takes exclusive machine access.
    refresh_ui();

    core::Result<void> started;
    if (save) {
        auto fence = session_->begin_background_persistence();
        started = state_io_.save(
            session_->emulator_handle(), pending_state_operation_->path, std::move(fence));
        if (!started)
            session_->cancel_background_persistence();
    } else {
        app::StateLoadRequest request{
            pending_state_operation_->path, {}, session_->emulator().state_size_limit()};
        if (session_->current_rom_member().empty() && !session_->emulator().is_fds())
            request.legacy = app::legacy_state_path(session_->current_rom_path(), slot);
        started = state_io_.load(std::move(request));
    }
    if (!started)
        finish_state_operation(started.error(), false);
}

void MapperBusGuiController::dismiss_state_operation() {
    auto dialog = std::exchange(state_operation_dialog_, {});
    if (dialog && dialog->is_presented())
        dialog->close();
}

void MapperBusGuiController::finish_state_operation(std::string message, bool success) {
    const auto operation = std::move(*pending_state_operation_);
    pending_state_operation_.reset();
    dismiss_state_operation();
    session_->set_paused(operation.previously_paused);
    frame_accumulator_ = std::chrono::nanoseconds{0};
    last_tick_time_ = std::chrono::steady_clock::now();
    if (success) {
        select_state_slot(operation.slot);
        if (!operation.save) {
            refresh_preview();
            refresh_settings_dialog_sections();
        }
    }
    set_message(std::move(message));
    refresh_ui();
    focus_game_surface();
}

void MapperBusGuiController::poll_state_operation() {
    auto completed = state_io_.poll();
    if (!completed)
        return;
    if (pending_state_operation_->save) {
        core::Result<void> saved;
        if (!*completed)
            saved = std::unexpected(completed->error());
        session_->finish_background_persistence(saved);
    }
    if (!*completed) {
        const bool cancelled_close = pending_state_operation_->save && close_intent_.has_value();
        if (cancelled_close) {
            close_intent_.reset();
            close_ready_ = false;
            close_captured_ = false;
        }
        finish_state_operation(
            "Failed to " + std::string(pending_state_operation_->save ? "save" : "load") +
                " state: " + completed->error() + (cancelled_close ? ". Closing cancelled." : ""),
            false);
        return;
    }
    auto& loaded = **completed;
    if (!pending_state_operation_->save) {
        if (loaded.legacy)
            core::logger::warn(
                "Importing a legacy sibling state; old versions cannot verify ROM identity: {}",
                loaded.path);
        if (auto applied = session_->load_state_data(loaded.data, loaded.legacy); !applied) {
            finish_state_operation("Failed to load state: " + applied.error(), false);
            return;
        }
    }
    const auto& operation = *pending_state_operation_;
    finish_state_operation(std::format("{} Slot {}.",
                                       operation.save ? "Saved state to" : "Loaded state from",
                                       operation.slot + 1),
                           true);
}

void MapperBusGuiController::save_session_state(int slot) {
    begin_state_operation(slot, true);
}

void MapperBusGuiController::load_session_state(int slot) {
    begin_state_operation(slot, false);
}

} // namespace mapperbus::frontend
