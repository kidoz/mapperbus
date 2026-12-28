#pragma once

#include <SDL3/SDL.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "platform/input/controller_profiles.hpp"
#include "platform/input/gamepad_config.hpp"

namespace mapperbus::frontend {

struct Sdl3GamepadCandidate {
    SDL_JoystickID id = 0;
    int index = 0;
    platform::GamepadIdentity identity;
};

inline bool gamepad_identity_matches(const platform::GamepadIdentity& saved,
                                     const platform::GamepadIdentity& candidate) {
    return !saved.guid.empty() && saved.guid == candidate.guid &&
           (saved.serial.empty() || saved.serial == candidate.serial);
}

inline std::optional<std::size_t> unique_gamepad_match(
    const platform::GamepadIdentity& saved, std::span<const Sdl3GamepadCandidate> candidates) {
    if (saved.ambiguous)
        return std::nullopt;
    std::optional<std::size_t> found;
    for (std::size_t i = 0; i < candidates.size(); ++i) {
        if (gamepad_identity_matches(saved, candidates[i].identity)) {
            if (found)
                return std::nullopt;
            found = i;
        }
    }
    return found;
}

struct Sdl3GamepadInventory {
    std::vector<SDL_JoystickID> ids;
    std::vector<Sdl3GamepadCandidate> candidates;
    bool changed = false;

    bool scan(bool force) {
        changed = false;
        int count = 0;
        auto* list = SDL_GetGamepads(&count);
        if (!list)
            return false;
        std::vector<SDL_JoystickID> current(list, list + count);
        SDL_free(list);
        if (force || current != ids || candidates.size() != current.size()) {
            changed = true;
            candidates.clear();
            for (int index = 0; index < static_cast<int>(current.size()); ++index) {
                if (auto* pad = SDL_OpenGamepad(current[index])) {
                    char guid[33]{};
                    SDL_GUIDToString(SDL_GetGamepadGUIDForID(current[index]), guid, sizeof(guid));
                    platform::GamepadIdentity identity;
                    if (std::string_view(guid) != "00000000000000000000000000000000")
                        identity.guid = guid;
                    if (const auto* serial = SDL_GetGamepadSerial(pad))
                        identity.serial = std::string(serial).substr(0, 256);
                    if (const auto* name = SDL_GetGamepadName(pad))
                        identity.name = std::string(name).substr(0, 256);
                    candidates.push_back({current[index], index, std::move(identity)});
                    SDL_CloseGamepad(pad);
                }
            }
        }
        ids = std::move(current);
        return true;
    }
};

// Shared SDL handle/identity policy for both frontends. Inventory metadata is
// refreshed only when instance IDs change; platform input config stays SDL-free.
class Sdl3GamepadSelection {
  public:
    Sdl3GamepadSelection() = default;
    Sdl3GamepadSelection(const Sdl3GamepadSelection&) = delete;
    Sdl3GamepadSelection& operator=(const Sdl3GamepadSelection&) = delete;
    ~Sdl3GamepadSelection() {
        close();
    }

    [[nodiscard]] SDL_Gamepad* gamepad() const {
        return gamepad_;
    }
    [[nodiscard]] bool both_stick_clicks_held() const {
        return gamepad_ && SDL_GetGamepadButton(gamepad_, SDL_GAMEPAD_BUTTON_LEFT_STICK) &&
               SDL_GetGamepadButton(gamepad_, SDL_GAMEPAD_BUTTON_RIGHT_STICK);
    }
    bool consume_changed() {
        return std::exchange(changed_, false);
    }
    bool consume_inventory_changed() {
        return std::exchange(inventory_changed_, false);
    }

    void close() {
        if (gamepad_)
            SDL_CloseGamepad(gamepad_);
        gamepad_ = nullptr;
    }
    void swap(Sdl3GamepadSelection& other) noexcept {
        std::swap(gamepad_, other.gamepad_);
        known_ids_.swap(other.known_ids_);
        blocked_ids_.swap(other.blocked_ids_);
        std::swap(changed_, other.changed_);
        std::swap(inventory_changed_, other.inventory_changed_);
    }

    void assign(platform::GamepadInputConfig& config, int index) {
        close();
        blocked_ids_.clear();
        config.gamepad_index = std::max(0, index);
        config.identity = {};
        poll(config);
    }

    void poll(platform::GamepadInputConfig& config) {
        Sdl3GamepadInventory inventory;
        if (inventory.scan(false))
            poll(config, inventory, config.gamepad_index);
    }

    void poll(platform::GamepadInputConfig& config,
              const Sdl3GamepadInventory& inventory,
              int preferred) {
        if (!config.enabled) {
            close();
            return;
        }
        if (gamepad_ && !SDL_GamepadConnected(gamepad_)) {
            blocked_ids_ = known_ids_;
            close();
        }
        const auto& candidates = inventory.candidates;
        if (known_ids_ != inventory.ids || inventory.changed)
            inventory_changed_ = true;
        known_ids_ = inventory.ids;
        if (!config.identity.guid.empty()) {
            const auto matches = std::ranges::count_if(candidates, [&](const auto& candidate) {
                return gamepad_identity_matches(config.identity, candidate.identity);
            });
            if (matches > 1 && !config.identity.ambiguous) {
                config.identity.ambiguous = true;
                changed_ = true;
            }
        }
        if (gamepad_) {
            for (const auto& candidate : candidates)
                if (candidate.id == SDL_GetGamepadID(gamepad_) &&
                    config.gamepad_index != candidate.index) {
                    config.gamepad_index = candidate.index;
                    changed_ = true;
                }
            return;
        }
        const Sdl3GamepadCandidate* target = nullptr;
        if (config.identity.guid.empty()) {
            for (const auto& candidate : candidates)
                if (candidate.index == preferred &&
                    std::ranges::find(blocked_ids_, candidate.id) == blocked_ids_.end())
                    target = &candidate;
        } else if (const auto match = unique_gamepad_match(config.identity, candidates)) {
            target = &candidates[*match];
        }
        if (!target)
            return;
        gamepad_ = SDL_OpenGamepad(target->id);
        if (!gamepad_)
            return;
        auto identity = target->identity;
        identity.ambiguous = std::ranges::count_if(candidates, [&](const auto& candidate) {
                                 return gamepad_identity_matches(identity, candidate.identity);
                             }) > 1;
        if (config.identity != identity || config.gamepad_index != target->index) {
            config.identity = std::move(identity);
            config.gamepad_index = target->index;
            changed_ = true;
        }
    }

  private:
    SDL_Gamepad* gamepad_ = nullptr;
    std::vector<SDL_JoystickID> known_ids_;
    std::vector<SDL_JoystickID> blocked_ids_;
    bool changed_ = false;
    bool inventory_changed_ = false;
};

struct GamepadSlot {
    Sdl3GamepadSelection* selection = nullptr;
    platform::GamepadInputConfig* config = nullptr;
    bool fixed_index = false;
};

class Sdl3GamepadMonitor {
  public:
    ~Sdl3GamepadMonitor() {
        stop();
    }
    void stop() {
        if (watching_)
            SDL_RemoveEventWatch(watch, this);
        watching_ = false;
    }

    void set_layout(core::ControllerMode mode, core::Byte attached) {
        if (mode_ == mode && attached_ == attached)
            return;
        mode_ = mode;
        attached_ = attached;
        active_ = active_controller_profiles(mode, attached);
        next_scan_ = 0;
    }

    std::span<const Sdl3GamepadCandidate> devices() const {
        return inventory_.candidates;
    }

    std::string take_message() {
        return std::exchange(message_, {});
    }

    bool update(std::span<GamepadSlot> slots, bool force = false, Uint64 now = SDL_GetTicks()) {
        if (!watching_)
            watching_ = SDL_AddEventWatch(watch, this);
        const bool event = dirty_.exchange(false);
        if (!force && !event && now < next_scan_)
            return false;
        next_scan_ = now + 1000;
        if (!inventory_.scan(event))
            return false;
        // Reserve remembered controllers before filling empty default slots.
        for (auto slot : slots)
            if (!slot.config->identity.guid.empty())
                slot.selection->poll(*slot.config, inventory_, slot.config->gamepad_index);
        for (std::size_t i = 0; i < slots.size(); ++i) {
            auto& [selection, config, override_index] = slots[i];
            if (!config->identity.guid.empty())
                continue;
            int index = config->gamepad_index;
            // Non-default configured indices may intentionally share a device.
            // A command-line override reserves its index ahead of automatic choices.
            const bool fixed = override_index || index != static_cast<int>(i);
            if (!fixed && !active(i))
                index = -1;
            else if (!fixed && config->enabled) {
                const auto available = [&](const Sdl3GamepadCandidate& pad) {
                    return std::ranges::none_of(slots, [&](const GamepadSlot& other) {
                        if (other.config == config || !other.config->enabled)
                            return false;
                        if (auto* handle = other.selection->gamepad())
                            return SDL_GetGamepadID(handle) == pad.id;
                        if (!other.config->identity.guid.empty())
                            return gamepad_identity_matches(other.config->identity, pad.identity);
                        return (other.fixed_index || index != pad.index) &&
                               other.config->gamepad_index == pad.index;
                    });
                };
                const auto& pads = inventory_.candidates;
                if (std::ranges::none_of(pads, [&](const auto& pad) {
                        return pad.index == index && available(pad);
                    })) {
                    const auto free = std::ranges::find_if(pads, available);
                    index = free == pads.end() ? -1 : free->index;
                }
            }
            selection->poll(*config, inventory_, index);
        }
        report_changes(slots);
        return inventory_.changed;
    }

  private:
    void append_message(std::string text) {
        if (!message_.empty())
            message_ += " · ";
        message_ += text;
    }

    void report_changes(std::span<GamepadSlot> slots) {
        std::array<SDL_JoystickID, platform::kInputProfileCount> current{};
        for (std::size_t i = 0; i < slots.size(); ++i)
            if (auto* pad = slots[i].selection->gamepad(); pad && active(i))
                current[i] = SDL_GetGamepadID(pad);

        // Compare physical instances, so remaps and manual changes stay silent.
        if (initialized_ && inventory_.changed) {
            for (const auto& device : previous_devices_)
                if (!std::ranges::contains(inventory_.ids, device.id))
                    announce(device, previous_, false);
            for (const auto& device : inventory_.candidates)
                if (std::ranges::find(previous_devices_, device.id, &Sdl3GamepadCandidate::id) ==
                    previous_devices_.end())
                    announce(device, current, true);
        }
        if (inventory_.changed)
            previous_devices_ = inventory_.candidates;
        previous_ = current;
        for (std::size_t i = 0; i < slots.size(); ++i)
            seen_[i] |= current[i] != 0;
        initialized_ = true;
    }

    void announce(const Sdl3GamepadCandidate& device,
                  std::span<const SDL_JoystickID> players,
                  bool connected) {
        const auto name = device.identity.name.empty() ? "Controller" : device.identity.name;
        bool assigned = false;
        for (std::size_t i = 0; i < players.size(); ++i) {
            if (players[i] != device.id)
                continue;
            assigned = true;
            const auto role = input_profile_name(static_cast<int>(i),
                                                 mode_.value_or(core::ControllerMode::Standard));
            append_message(role + " — " +
                           (connected ? name + (seen_[i] ? " reconnected" : " connected")
                                      : "controller disconnected"));
        }
        if (!assigned)
            append_message(name + (connected ? " connected — unassigned" : " disconnected"));
    }

    // SDL can invoke watches off the UI thread. Only signal work here.
    static bool SDLCALL watch(void* data, SDL_Event* event) {
        if (event->type == SDL_EVENT_GAMEPAD_ADDED || event->type == SDL_EVENT_GAMEPAD_REMOVED ||
            event->type == SDL_EVENT_GAMEPAD_REMAPPED)
            static_cast<Sdl3GamepadMonitor*>(data)->dirty_ = true;
        return true;
    }
    bool active(std::size_t player) const {
        return !mode_ || std::ranges::contains(active_, static_cast<int>(player));
    }
    std::optional<core::ControllerMode> mode_;
    core::Byte attached_ = 0;
    std::vector<int> active_;
    std::atomic<bool> dirty_{false};
    bool watching_ = false;
    bool initialized_ = false;
    Uint64 next_scan_ = 0;
    Sdl3GamepadInventory inventory_;
    std::vector<Sdl3GamepadCandidate> previous_devices_;
    std::array<SDL_JoystickID, platform::kInputProfileCount> previous_{};
    std::array<bool, platform::kInputProfileCount> seen_{};
    std::string message_;
};

} // namespace mapperbus::frontend
