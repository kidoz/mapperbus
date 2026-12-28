#pragma once

#include <string>
#include <vector>

#include "core/types.hpp"

namespace mapperbus::frontend {

inline std::string input_profile_name(int player, core::ControllerMode mode) {
    if (mode == core::ControllerMode::HoriFourPlayer)
        return player < 2 ? "Built-in " + std::to_string(player + 1)
                          : "Hori " + std::to_string(player - 1);
    return player < 2 || mode == core::ControllerMode::FourScore
               ? "Player " + std::to_string(player + 1)
               : "External " + std::to_string(player - 1);
}

inline std::vector<int> active_controller_profiles(core::ControllerMode mode, core::Byte attached) {
    if (mode == core::ControllerMode::HoriFourPlayer)
        return {0, 1, 2, 3, 4, 5};
    if (mode == core::ControllerMode::FourScore)
        return {0, 1, 2, 3};
    std::vector<int> profiles{0, 1};
    for (int port = 0; port < 2; ++port)
        if (attached & (1U << port))
            profiles.push_back(port + 2);
    return profiles;
}

} // namespace mapperbus::frontend
