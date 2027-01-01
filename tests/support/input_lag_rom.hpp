#pragma once

#include <vector>

#include "test_rom.hpp"

namespace mapperbus::tests {
inline std::filesystem::path input_lag_rom(std::string_view name, bool delayed) {
    // The test helper sends reset and every vblank NMI to $8000. Reset the stack
    // each time. The background is black when released and white while A is down.
    // clang-format off
constexpr core::Byte kRead[] = {
    0x78, 0xA2, 0xFF, 0x9A,             // SEI, LDX #$FF, TXS
    0x2C, 0x02, 0x20,                   // BIT $2002
    0xA2, 0x01, 0x8E, 0x16, 0x40,       // LDX #1, STX $4016
    0xCA, 0x8E, 0x16, 0x40,             // DEX, STX $4016
    0xA9, 0x3F, 0x8D, 0x06, 0x20,       // LDA #$3F, STA $2006
    0x8E, 0x06, 0x20,                   // STX $2006
    0xAD, 0x16, 0x40, 0x29, 0x01,       // LDA $4016, AND #1
};
constexpr core::Byte kDisplay[] = {
    0xF0, 0x02, 0xA9, 0x3F, 0x49, 0x0F, // BEQ +2, LDA #$3F, EOR #$0F
    0x8D, 0x07, 0x20,                   // STA $2007
    0x8E, 0x06, 0x20, 0x8E, 0x06, 0x20, // STX $2006 twice (leave palette space)
    0xA9, 0x80, 0x8D, 0x00, 0x20,       // LDA #$80, STA $2000
    0xD0, 0xFE,                         // BNE to self until NMI
};
    // clang-format on

    std::vector<core::Byte> program(std::begin(kRead), std::end(kRead));
    if (delayed) {
        // LDY $00, STA $00, TYA — show the previous vblank's A button.
        program.insert(program.end(), {0xA4, 0x00, 0x85, 0x00, 0x98});
    }
    program.insert(program.end(), std::begin(kDisplay), std::end(kDisplay));
    return build_ines_rom(name, 0, 1, 1, program);
}
} // namespace mapperbus::tests
