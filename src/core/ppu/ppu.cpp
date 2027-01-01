#include "core/ppu/ppu.hpp"

#include <algorithm>
#include <utility>

#include "core/cartridge/cartridge.hpp"
#include "core/input/vs_cabinet.hpp"
#include "core/ppu/loopy.hpp"
#include "core/ppu/vs_palettes.hpp"
#include "core/state/state.hpp"

namespace mapperbus::core {

void Ppu::connect_cartridge(Cartridge* cartridge) {
    cartridge_ = cartridge;
    render_context_ = cartridge && cartridge->uses_render_context();
    may_observe_pins_ = cartridge != nullptr && cartridge->may_observe_ppu_pins();
    const auto* cabinet = cartridge ? cartridge->vs_cabinet() : nullptr;
    rgb_ppu_ = cabinet ? cabinet->ppu_type() : kCompositePpu;
    const unsigned palette = (rgb_ppu_ >= 2U && rgb_ppu_ <= 5U) ? rgb_ppu_ - 1U : 0U;
    color_palette_ = cabinet ? &kVsPalettes[palette] : &kEmphasisPalette;
}

void Ppu::save_state(StateWriter& writer) const {
    writer.write(scanline_);
    writer.write(cycle_);
    writer.write(frame_ready_);
    writer.write_array(oam_);
    writer.write_array(vram_);
    writer.write_array(palette_);
    writer.write(ppuctrl_);
    writer.write(ppumask_);
    writer.write(ppumask_render_);
    writer.write(pending_ppumask_render_);
    writer.write(ppumask_render_delay_);
    writer.write(ppumask_render_pending_);
    writer.write(ppustatus_);
    writer.write(oam_addr_);
    writer.write(read_buffer_);
    writer.write(nmi_pending_);
    writer.write(reg_v_);
    writer.write(reg_t_);
    writer.write(fine_x_);
    writer.write(write_latch_);
    // Preserve the v23 byte order without serializing compiler padding.
    static_assert(sizeof(SpriteEntry) == sizeof(std::int32_t) + 4);
    for (const auto& sprite : visible_sprites_) {
        writer.write(static_cast<std::int32_t>(sprite.index));
        writer.write(sprite.y_pos);
        writer.write(sprite.tile);
        writer.write(sprite.attr);
        writer.write(sprite.x_pos);
    }
    writer.write(static_cast<std::int32_t>(visible_sprite_count_));
    writer.write(static_cast<Byte>(suppress_vblank_));
    writer.write(static_cast<Byte>(odd_frame_));
    writer.write(static_cast<Byte>(skip_dot_));
    writer.write(io_latch_);
}

void Ppu::load_state(StateReader& reader,
                     bool has_interrupt_state,
                     bool has_frame_parity,
                     uint64_t legacy_cpu_cycles,
                     bool has_io_state) {
    reader.read(scanline_);
    reader.read(cycle_);
    reader.read(frame_ready_);
    reader.read_array(oam_);
    reader.read_array(vram_);
    reader.read_array(palette_);
    reader.read(ppuctrl_);
    reader.read(ppumask_);
    reader.read(ppumask_render_);
    reader.read(pending_ppumask_render_);
    reader.read(ppumask_render_delay_);
    reader.read(ppumask_render_pending_);
    reader.read(ppustatus_);
    reader.read(oam_addr_);
    reader.read(read_buffer_);
    reader.read(nmi_pending_);
    reader.read(reg_v_);
    reader.read(reg_t_);
    reader.read(fine_x_);
    reader.read(write_latch_);
    for (auto& sprite : visible_sprites_) {
        sprite.index = reader.read<std::int32_t>();
        reader.read(sprite.y_pos);
        reader.read(sprite.tile);
        reader.read(sprite.attr);
        reader.read(sprite.x_pos);
    }
    visible_sprite_count_ = reader.read<std::int32_t>();
    const auto suppress = has_interrupt_state ? reader.read<Byte>() : Byte{0};
    suppress_vblank_ = suppress == 1;
    if (suppress > 1)
        reader.fail();
    const auto odd = has_frame_parity ? reader.read<Byte>() : Byte{0};
    const auto skip = has_frame_parity ? reader.read<Byte>() : Byte{0};
    io_latch_ = has_io_state ? reader.read<Byte>() : Byte{0};
    const auto full_frame = static_cast<uint64_t>(timing_->scanlines_per_frame) * 341U;
    // Older versions never skipped dots. Their elapsed CPU clocks therefore
    // recover parity exactly when CPU/PPU have kept their original alignment.
    const auto old_frames = (legacy_cpu_cycles % (2 * full_frame)) * 3 / full_frame;
    odd_frame_ = has_frame_parity ? odd == 1 : (old_frames & 1U) != 0;
    skip_dot_ = skip == 1;
    if (odd > 1 || skip > 1 ||
        (skip_dot_ && (!odd_frame_ || !timing_->odd_frame_skip || rgb_ppu_ != kCompositePpu ||
                       !std::cmp_equal(scanline_, timing_->pre_render_scanline) || cycle_ < 338 ||
                       cycle_ > 339)))
        reader.fail();
    // evaluate_sprites never stores more than the 8 hardware sprites. A blob
    // can, and render_pixel indexes the array with this count before the next
    // evaluation at dot 257.
    if (visible_sprite_count_ < 0 ||
        static_cast<std::size_t>(visible_sprite_count_) > visible_sprites_.size()) {
        visible_sprite_count_ = 0;
        reader.fail();
    }
    bool valid_sprites = true;
    for (int index = 0; index < visible_sprite_count_; ++index) {
        valid_sprites = valid_sprites && visible_sprites_[index].index >= 0 &&
                        visible_sprites_[index].index < 64;
    }
    if (!valid_sprites) {
        visible_sprites_.fill({});
        visible_sprite_count_ = 0;
        reader.fail();
    }
    if (scanline_ >= static_cast<std::uint16_t>(timing_->scanlines_per_frame) || cycle_ >= 341 ||
        reg_v_ > 0x7FFF || reg_t_ > 0x7FFF || fine_x_ > 0x07) {
        scanline_ = 0;
        cycle_ = 0;
        reg_v_ = 0;
        reg_t_ = 0;
        fine_x_ = 0;
        reader.fail();
    }
    // Re-derive the backdrop cache from the restored palette (no need to
    // serialize it separately — palette_[0] fully determines it).
    backdrop_color_ = palette_[0];
    // Drop the background fetch cache: it keys on loopy addresses whose
    // nametable/CHR contents may differ from the pre-save machine.
    bg_tile_cache_ = BgTileCache{};
}

namespace {

// Existing renderer delay retained for the Battletoads rendering-toggle model.
// Frame-length timing uses its own raw-mask gate, independently of this delay.
constexpr uint8_t kPpumaskRenderDelayDots = 16;

[[nodiscard]] std::uint16_t advance_coarse_x(std::uint16_t v) {
    if (loopy::coarse_x(v) == 31) {
        v &= ~loopy::kCoarseXMask;
        v ^= loopy::kNametableHMask;
    } else {
        ++v;
    }
    return v;
}

} // namespace

void Ppu::set_region(Region region) {
    const auto& next = timing_for_region(region);
    if (timing_ == &next)
        return;

    // Frame stops occur at vblank, which starts 50 lines later on Hybrid.
    // Keep the dot and phase within the corresponding part of the new frame
    // even if a paused caller saves before the next PPU clock.
    const int line = scanline_;
    if (line == timing_->pre_render_scanline) {
        scanline_ = static_cast<uint16_t>(next.pre_render_scanline);
    } else if (line >= timing_->vblank_scanline) {
        const int offset = line - timing_->vblank_scanline;
        scanline_ = static_cast<uint16_t>(
            std::min(next.vblank_scanline + offset, next.pre_render_scanline - 1));
    } else if (line >= next.vblank_scanline) {
        scanline_ = static_cast<uint16_t>(next.vblank_scanline - 1);
    }
    skip_dot_ = false;
    timing_ = &next;
}

void Ppu::reset() {
    scanline_ = 0;
    cycle_ = 0;
    frame_ready_ = false;
    ppuctrl_ = 0;
    ppumask_ = 0;
    ppumask_render_ = 0;
    pending_ppumask_render_ = 0;
    ppumask_render_delay_ = 0;
    ppumask_render_pending_ = false;
    ppustatus_ = 0;
    oam_addr_ = 0;
    read_buffer_ = 0;
    io_latch_ = 0;
    nmi_pending_ = false;
    suppress_vblank_ = false;
    odd_frame_ = false;
    skip_dot_ = false;
    reg_v_ = 0;
    reg_t_ = 0;
    fine_x_ = 0;
    write_latch_ = false;
    oam_.fill(0);
    vram_.fill(0);
    palette_.fill(0);
    frame_buffer_.pixels.fill(0xFF000000);
    visible_sprites_.fill({});
    visible_sprite_count_ = 0;
    backdrop_color_ = 0;
    bg_tile_cache_ = BgTileCache{};
}

// === Loopy register operations (per Mesen2/FCEUX/NESDev wiki) ===

void Ppu::increment_coarse_x() {
    if (loopy::coarse_x(reg_v_) == 31) {
        reg_v_ &= ~loopy::kCoarseXMask;
        reg_v_ ^= loopy::kNametableHMask; // toggle horizontal nametable
    } else {
        ++reg_v_;
    }
}

void Ppu::increment_fine_y() {
    if ((reg_v_ & loopy::kFineYMask) != loopy::kFineYMask) {
        reg_v_ += (1u << loopy::kFineYShift);
    } else {
        reg_v_ &= ~loopy::kFineYMask;
        int y = static_cast<int>(loopy::coarse_y(reg_v_));
        if (y == 29) {
            y = 0;
            reg_v_ ^= loopy::kNametableVMask; // toggle vertical nametable
        } else if (y == 31) {
            y = 0; // wrap without nametable toggle
        } else {
            ++y;
        }
        reg_v_ = static_cast<uint16_t>((reg_v_ & ~loopy::kCoarseYMask) |
                                       (static_cast<uint16_t>(y) << loopy::kCoarseYShift));
    }
}

void Ppu::copy_horizontal_from_t() {
    reg_v_ = (reg_v_ & ~loopy::kHorizontalMask) | (reg_t_ & loopy::kHorizontalMask);
}

void Ppu::copy_vertical_from_t() {
    reg_v_ = (reg_v_ & ~loopy::kVerticalMask) | (reg_t_ & loopy::kVerticalMask);
}

void Ppu::tick_delayed_registers() {
    if (!ppumask_render_pending_) {
        return;
    }
    if (ppumask_render_delay_ > 0) {
        --ppumask_render_delay_;
    }
    if (ppumask_render_delay_ == 0) {
        ppumask_render_ = pending_ppumask_render_;
        ppumask_render_pending_ = false;
    }
}

// === PPU step ===

void Ppu::step(uint32_t cpu_cycles) {
    step_dots(cpu_cycles * 3);
}

void Ppu::step_dots(uint32_t ppu_dots) {
    const bool observe_pins = may_observe_pins_ && (cartridge_->observes_ppu_a12() ||
                                                    cartridge_->observes_ppu_address() ||
                                                    cartridge_->observes_ppu_reads());
    for (uint32_t i = 0; i < ppu_dots; ++i) {
        if (skip_dot_ && cycle_ == 339) {
            // Replace the final pre-render dot with the first visible-line idle dot.
            cycle_ = 0;
            scanline_ = 0;
            odd_frame_ = !odd_frame_;
            skip_dot_ = false;
        } else {
            ++cycle_;
        }

        bool visible_line = scanline_ < 240;
        bool pre_render = scanline_ == timing_->pre_render_scanline;
        bool rendering = rendering_enabled();
        if (render_context_)
            cartridge_->on_render_dot(scanline_, cycle_, rendering);

        // The frame-length gate is independent of the renderer's delayed mask.
        // Latch before dot 339 so later writes cannot change this frame's length.
        if (pre_render && cycle_ == 338)
            skip_dot_ = rgb_ppu_ == kCompositePpu && timing_->odd_frame_skip && odd_frame_ &&
                        (ppumask_ & 0x18U) != 0;

        if (visible_line && cycle_ >= 1 && cycle_ <= 256) {
            render_pixel();
        }

        if (cycle_ == 257) {
            if (visible_line) {
                evaluate_sprites(scanline_ + 1);
            } else if (pre_render) {
                evaluate_sprites(0);
            }
        }

        if (observe_pins)
            drive_mapper_pins(rendering && (visible_line || pre_render) && cycle_ <= 340U &&
                              (cycle_ & 1U) != 0U);

        if (rendering) {
            if (visible_line || pre_render) {
                if (cycle_ >= 8 && cycle_ <= 256 && (cycle_ % 8 == 0)) {
                    increment_coarse_x();
                }
                if (cycle_ == 256) {
                    increment_fine_y();
                }
                if (cycle_ == 257) {
                    copy_horizontal_from_t();
                }
            }
            if (pre_render && cycle_ >= 280 && cycle_ <= 304) {
                copy_vertical_from_t();
            }
        }

        // VBlank start
        if (scanline_ == timing_->vblank_scanline && cycle_ == 1) {
            if (!suppress_vblank_)
                ppustatus_ = static_cast<Byte>(ppustatus_ | 0x80U);
            suppress_vblank_ = false;
            frame_ready_ = true;
            if (nmi_line()) {
                nmi_pending_ = true;
            }
        }

        // Pre-render scanline: clear flags
        if (pre_render && cycle_ == 1) {
            ppustatus_ &= ~0xE0;
            frame_ready_ = false;
            if (rendering && cartridge_ != nullptr) {
                cartridge_->on_ppu_frame_start();
            }
        }

        if (cycle_ == 256U && cartridge_ != nullptr)
            cartridge_->on_ppu_hblank();

        // Clock mapper IRQ counter (A12 rising edge, cycle 260)
        if (cycle_ == 260 && rendering && cartridge_ != nullptr) {
            if (visible_line || pre_render) {
                cartridge_->clock_irq_counter();
            }
        }

        if (cycle_ >= 341) {
            cycle_ = 0;
            ++scanline_;
            if (scanline_ >= timing_->scanlines_per_frame) {
                scanline_ = 0;
                odd_frame_ = !odd_frame_;
                skip_dot_ = false;
            }
        }

        tick_delayed_registers();
    }
}

void Ppu::drive_mapper_pins(bool read_strobe) {
    if (!may_observe_pins_)
        return;
    const bool reads = cartridge_->observes_ppu_reads();
    const bool full_address = cartridge_->observes_ppu_address() || reads;
    const bool a12 = cartridge_->observes_ppu_a12();
    if (!full_address && !a12)
        return;
    const bool fetch_line =
        scanline_ < 240U || std::cmp_equal(scanline_, timing_->pre_render_scanline);
    Address addr = reg_v_ & 0x3FFFU;
    if (rendering_enabled() && fetch_line) {
        // Dummy nametable fetches, including the final/idle interval, drive
        // A12 low. Do not add the real PPU's coarse-X prefetch increments.
        addr = loopy::tile_address(reg_v_);
        if (cycle_ != 0U && cycle_ < 336U) {
            const auto phase = cycle_ & 7U;
            if (phase >= 2U && phase < 4U) {
                addr = loopy::attribute_address(reg_v_);
            } else if (phase >= 4U) {
                unsigned tile = 0U;
                unsigned row = 0U;
                unsigned base = 0U;
                if (cycle_ <= 256U || cycle_ >= 321U) {
                    base = (ppuctrl_ & 0x10U) != 0U ? 0x1000U : 0U;
                    if (full_address) {
                        tile = read_vram(loopy::tile_address(reg_v_));
                        row = loopy::fine_y(reg_v_);
                    }
                } else {
                    const auto slot = (cycle_ - 257U) / 8U;
                    const bool occupied = std::cmp_less(slot, visible_sprite_count_);
                    tile = occupied ? visible_sprites_[slot].tile : 0xFFU;
                    const bool tall = (ppuctrl_ & 0x20U) != 0U;
                    base = tall ? (tile & 1U) * 0x1000U : ((ppuctrl_ & 8U) != 0U ? 0x1000U : 0U);
                    const unsigned height = tall ? 16U : 8U;
                    const unsigned y = std::cmp_equal(scanline_, timing_->pre_render_scanline)
                                           ? 0U
                                           : scanline_ + 1U;
                    const unsigned top = occupied ? visible_sprites_[slot].y_pos + 1U : 256U;
                    row = (y - top) & (height - 1U);
                    if (occupied && (visible_sprites_[slot].attr & 0x80U) != 0U)
                        row = height - 1U - row;
                    if (tall) {
                        tile = (tile & 0xFEU) | (row >> 3U);
                        row &= 7U;
                    }
                }
                addr = static_cast<Address>(base + tile * 16U + row + (phase >= 6U ? 8U : 0U));
            }
        }
    }
    // Pin cadence is independent of cached pixel reads. Only opt-in boards
    // observe it; no mutable PPU fields or existing IRQ callbacks change.
    if (a12)
        cartridge_->observe_ppu_a12((addr & 0x1000U) != 0U);
    if (cartridge_->observes_ppu_address())
        cartridge_->observe_ppu_address(addr);
    if (reads && read_strobe)
        cartridge_->observe_ppu_read(addr);
}

// === Register I/O (pure loopy model) ===

Byte Ppu::read_register(uint8_t reg) {
    reg &= 0x07;
    switch (reg) {
    case 0x02: { // PPUSTATUS
        Byte value = static_cast<Byte>((ppustatus_ & 0xE0U) | (io_latch_ & 0x1FU));
        if (rgb_ppu_ == 9U)
            value = static_cast<Byte>((ppustatus_ & 0xC0U) | 0x3DU);
        else if (rgb_ppu_ == 10U || rgb_ppu_ == 11U)
            value = static_cast<Byte>((ppustatus_ & 0xE0U) | (rgb_ppu_ == 10U ? 0x1CU : 0x1BU));
        // A status read one dot before vblank suppresses its flag and NMI.
        if (std::cmp_equal(scanline_, timing_->vblank_scanline) && cycle_ == 0)
            suppress_vblank_ = true;
        // Clear VBlank flag and reset w.
        ppustatus_ &= ~0x80;
        write_latch_ = false;
        // Retain the legacy PPU edge view for old snapshot imports. Current
        // CPU edge latching belongs to the bus and survives later status reads.
        if (scanline_ == timing_->vblank_scanline && cycle_ < 7) {
            nmi_pending_ = false;
        }
        io_latch_ = value;
        return value;
    }
    case 0x04: // OAMDATA: attribute bits 2-4 are not implemented in OAM.
        if (rgb_ppu_ != kCompositePpu)
            return io_latch_;
        io_latch_ = static_cast<Byte>(oam_[oam_addr_] & ((oam_addr_ & 3U) == 2 ? 0xE3U : 0xFFU));
        return io_latch_;
    case 0x07: { // PPUDATA
        Byte result = read_buffer_;
        if ((reg_v_ & 0x3FFFU) >= 0x3F00U) {
            if (rgb_ppu_ == kCompositePpu) {
                const Byte value = read_vram(reg_v_);
                result = static_cast<Byte>((io_latch_ & 0xC0U) |
                                           (value & ((ppumask_ & 1U) != 0 ? 0x30U : 0x3FU)));
            }
            read_buffer_ = read_vram(static_cast<Address>(reg_v_ - 0x1000));
        } else {
            read_buffer_ = read_vram(reg_v_);
        }
        if (may_observe_pins_ && cartridge_->observes_ppu_reads()) {
            // Palette RAM is internal; its hidden buffer refill is the single
            // external read. Debugger/renderer read_vram calls have no strobe.
            const Address addr = reg_v_ & 0x3FFFU;
            cartridge_->observe_ppu_read(addr >= 0x3F00U ? addr - 0x1000U : addr);
        }
        reg_v_ = (reg_v_ + ((ppuctrl_ & 0x04) != 0 ? 32 : 1)) & 0x7FFF;
        io_latch_ = result;
        drive_mapper_pins();
        return result;
    }
    default:
        break;
    }
    return io_latch_;
}

void Ppu::write_register(uint8_t reg, Byte value) {
    io_latch_ = value;
    reg &= 0x07;
    if (rgb_ppu_ >= 9U && rgb_ppu_ <= 11U && reg < 2U)
        reg ^= 1U;
    switch (reg) {
    case 0x00: { // PPUCTRL: only a rising NMI-enable edge can retrigger in vblank.
        const bool nmi_was_enabled = (ppuctrl_ & 0x80) != 0;
        ppuctrl_ = value;
        // t: ...GH.. ........ = d: ......GH
        reg_t_ = (reg_t_ & ~0x0C00) | ((static_cast<uint16_t>(value) & 0x03) << 10);
        if (!nmi_was_enabled && (ppuctrl_ & 0x80) != 0 && (ppustatus_ & 0x80) != 0) {
            nmi_pending_ = true;
        }
        break;
    }
    case 0x01: // PPUMASK
        ppumask_ = value;
        pending_ppumask_render_ = value;
        ppumask_render_delay_ = kPpumaskRenderDelayDots;
        ppumask_render_pending_ = true;
        break;
    case 0x03: // OAMADDR
        oam_addr_ = value;
        break;
    case 0x04: // OAMDATA
        oam_[oam_addr_++] = value;
        break;
    case 0x05: // PPUSCROLL
        if (!write_latch_) {
            // First write: t coarse X + fine X
            reg_t_ = (reg_t_ & ~0x001F) | (value >> 3);
            fine_x_ = value & 0x07;
        } else {
            // Second write: t fine Y + coarse Y
            reg_t_ = (reg_t_ & ~0x73E0) | ((static_cast<uint16_t>(value) & 0x07) << 12) |
                     ((static_cast<uint16_t>(value) & 0xF8) << 2);
        }
        write_latch_ = !write_latch_;
        break;
    case 0x06: // PPUADDR
        if (!write_latch_) {
            // First write: t high byte, clear bit 14
            reg_t_ = (reg_t_ & 0x00FF) | ((static_cast<uint16_t>(value) & 0x3F) << 8);
        } else {
            // Second write: t low byte, then v = t
            reg_t_ = (reg_t_ & 0xFF00) | value;
            reg_v_ = reg_t_;
        }
        write_latch_ = !write_latch_;
        break;
    case 0x07: // PPUDATA
        write_vram(reg_v_, value);
        reg_v_ = (reg_v_ + ((ppuctrl_ & 0x04) != 0 ? 32 : 1)) & 0x7FFF;
        break;
    default:
        break;
    }
    drive_mapper_pins();
}

bool Ppu::consume_nmi() {
    // Compatibility/debug edge view. The CPU uses the physical nmi_line()
    // through the bus detector rather than this helper's cached event.
    bool pending = nmi_pending_;
    nmi_pending_ = false;
    return pending;
}

void Ppu::write_oam_dma(Byte value) {
    io_latch_ = value;
    oam_[oam_addr_++] = value;
}

// === VRAM access ===

Byte Ppu::read_vram(Address addr) const {
    addr &= 0x3FFFU;
    if (addr < 0x3F00U && cartridge_ != nullptr)
        if (const auto mapped = cartridge_->ciram_address(addr))
            return vram_[*mapped & 0x7FFU];
    if (addr < 0x2000) {
        return cartridge_ != nullptr ? cartridge_->read_chr(addr) : 0;
    }
    if (addr < 0x3F00) {
        if (cartridge_ != nullptr) {
            // Unmapped external VRAM normally reads the low address byte:
            // those address and data signals share the same PPU pins.
            if (!cartridge_->maps_nametable(addr))
                return static_cast<Byte>(addr);
            if (const auto value = cartridge_->read_nametable(
                    cartridge_->unmirrored_nametables()
                        ? addr
                        : static_cast<Address>(0x2000U | (addr & 0x0FFFU))))
                return *value;
        }
        return vram_[mirror_nametable_address(addr)];
    }
    return read_palette(addr);
}

void Ppu::write_vram(Address addr, Byte value) {
    addr &= 0x3FFFU;
    if (addr < 0x3F00U && cartridge_ != nullptr)
        if (const auto mapped = cartridge_->ciram_address(addr)) {
            vram_[*mapped & 0x7FFU] = value;
            // Pattern and nametable aliases can change a cached tile's planes.
            bg_tile_cache_ = BgTileCache{};
            return;
        }
    if (addr < 0x2000) {
        if (cartridge_ != nullptr) {
            cartridge_->write_chr(addr, value);
            bg_tile_cache_ = BgTileCache{};
        }
        return;
    }
    if (addr < 0x3F00) {
        if (cartridge_ != nullptr && !cartridge_->maps_nametable(addr))
            return;
        if (cartridge_ != nullptr &&
            cartridge_->write_nametable(cartridge_->unmirrored_nametables()
                                            ? addr
                                            : static_cast<Address>(0x2000U | (addr & 0x0FFFU)),
                                        value))
            return;
        vram_[mirror_nametable_address(addr)] = value;
        return;
    }
    write_palette(addr, value);
}

Address Ppu::mirror_nametable_address(Address addr) const {
    if (cartridge_ != nullptr) {
        if (const auto mapped = cartridge_->nametable_address(addr))
            return static_cast<Address>(*mapped % vram_.size());
    }
    Address index = static_cast<Address>((addr - 0x2000) % 0x1000);
    Address table = index / 0x0400;
    Address offset = index % 0x0400;

    MirrorMode mirror_mode =
        cartridge_ != nullptr ? cartridge_->mirror_mode() : MirrorMode::Horizontal;
    Address physical_table = 0;

    switch (mirror_mode) {
    case MirrorMode::Horizontal:
        physical_table = (table < 2) ? 0 : 1;
        break;
    case MirrorMode::Vertical:
        physical_table = table & 0x01;
        break;
    case MirrorMode::SingleLower:
        physical_table = 0;
        break;
    case MirrorMode::SingleUpper:
        physical_table = 1;
        break;
    case MirrorMode::FourScreen:
        physical_table = table;
        break;
    }

    return static_cast<Address>((physical_table * 0x0400 + offset) % vram_.size());
}

Byte Ppu::read_palette(Address addr) const {
    Address index = static_cast<Address>((addr - 0x3F00) % 32);
    if (index == 0x10 || index == 0x14 || index == 0x18 || index == 0x1C) {
        index = static_cast<Address>(index - 0x10);
    }
    return palette_[index];
}

void Ppu::write_palette(Address addr, Byte value) {
    Address index = static_cast<Address>((addr - 0x3F00) % 32);
    if (index == 0x10 || index == 0x14 || index == 0x18 || index == 0x1C) {
        index = static_cast<Address>(index - 0x10);
    }
    palette_[index] = static_cast<Byte>(value & 0x3F);
    // Keep the backdrop cache in sync (palette_[0] is the universal color).
    if (index == 0) {
        backdrop_color_ = palette_[0];
    }
}

std::uint32_t Ppu::palette_color(Byte palette_value) const {
    const auto color = palette_value & ((ppumask_ & 1U) != 0 ? 0x30U : 0x3FU);
    auto emphasis = static_cast<unsigned>(ppumask_ >> 5);
    if (timing_->swap_color_emphasis)
        emphasis = (emphasis & 4U) | ((emphasis & 1U) << 1) | ((emphasis & 2U) >> 1);
    return (*color_palette_)[emphasis][color];
}

// === Scanline-based rendering ===

void Ppu::evaluate_sprites(int y) {
    visible_sprite_count_ = 0;
    if (y < 0 || y >= kScreenHeight)
        return;

    bool sprite_size_8x16 = (ppuctrl_ & 0x20) != 0;
    int sprite_height = sprite_size_8x16 ? 16 : 8;

    for (std::size_t i = 0; i < 64; ++i) {
        const std::size_t base = i * 4;
        Byte sy = oam_[base];
        int top = static_cast<int>(sy) + 1;
        if (y >= top && y < top + sprite_height) {
            if (visible_sprite_count_ < 8) {
                visible_sprites_[visible_sprite_count_] = {
                    .index = static_cast<int>(i),
                    .y_pos = sy,
                    .tile = oam_[base + 1],
                    .attr = oam_[base + 2],
                    .x_pos = oam_[base + 3],
                };
                ++visible_sprite_count_;
            } else {
                ppustatus_ |= 0x20;
                break;
            }
        }
    }
}

void Ppu::render_pixel() {
    int x = cycle_ - 1;
    int y = scanline_;
    if (x < 0 || x >= kScreenWidth || y < 0 || y >= kScreenHeight)
        return;

    bool show_bg = (ppumask_render_ & 0x08) != 0;
    bool show_sp = (ppumask_render_ & 0x10) != 0;
    bool clip_left_bg = (ppumask_render_ & 0x02) == 0;
    bool clip_left_sp = (ppumask_render_ & 0x04) == 0;

    Byte universal_bg = backdrop_color_;
    Byte bg_palette_value = universal_bg;
    bool bg_opaque = false;

    // 1. Render Background Pixel
    if (show_bg && !(clip_left_bg && x < 8)) {
        const int scrolled_pixel = (x & 0x07) + fine_x_;
        std::uint16_t bg_v = reg_v_;
        int pixel_in_tile = scrolled_pixel;
        if (pixel_in_tile >= 8) {
            bg_v = advance_coarse_x(bg_v);
            pixel_in_tile -= 8;
        }

        Address pattern_base = (ppuctrl_ & 0x10) != 0 ? 0x1000 : 0x0000;

        // Cache tile data per-tile: the fetch results are identical for all
        // 8 pixels sharing the same bg_v (nametable position + fine_y).
        // pattern_base from ppuctrl is part of the key because it selects the
        // pattern table. This avoids 7/8 of the nametable/CHR reads that a
        // pure per-pixel renderer performs.
        Byte attribute;
        Byte plane0;
        Byte plane1;

        if (bg_tile_cache_.addr == bg_v && bg_tile_cache_.pattern_addr == pattern_base) {
            attribute = bg_tile_cache_.attribute;
            plane0 = bg_tile_cache_.plane0;
            plane1 = bg_tile_cache_.plane1;
        } else {
            const Address tile_address = loopy::tile_address(bg_v);
            const Byte tile_index = read_vram(tile_address);
            const int fine_y = static_cast<int>(loopy::fine_y(bg_v));
            Address pattern_addr = static_cast<Address>(pattern_base + tile_index * 16 + fine_y);
            auto fetch = render_context_
                             ? cartridge_->background_fetch(
                                   tile_address, pattern_addr, ((x + fine_x_) >> 3) & 31U, y)
                             : std::nullopt;
            if (fetch)
                pattern_addr = fetch->pattern;
            const auto palette = fetch ? fetch->palette
                                 : cartridge_
                                     ? cartridge_->background_attribute_palette(tile_address)
                                     : std::nullopt;
            attribute = palette ? static_cast<Byte>(*palette * 0x55U)
                                : read_vram(loopy::attribute_address(bg_v));
            const auto planes = fetch ? fetch->planes
                                : cartridge_
                                    ? cartridge_->background_pattern(tile_address, pattern_addr)
                                    : std::nullopt;
            if (planes) {
                plane0 = (*planes)[0];
                plane1 = (*planes)[1];
            } else {
                plane0 = read_vram(pattern_addr);
                plane1 = read_vram(pattern_addr + 8);
            }

            bg_tile_cache_.addr = bg_v;
            bg_tile_cache_.pattern_addr = pattern_base;
            bg_tile_cache_.tile_index = tile_index;
            bg_tile_cache_.attribute = attribute;
            bg_tile_cache_.plane0 = plane0;
            bg_tile_cache_.plane1 = plane1;
        }

        int coarse_x = static_cast<int>(loopy::coarse_x(bg_v));
        int coarse_y = static_cast<int>(loopy::coarse_y(bg_v));
        int shift = ((coarse_y & 0x02) != 0 ? 4 : 0) | ((coarse_x & 0x02) != 0 ? 2 : 0);
        Byte palette_index = static_cast<Byte>((attribute >> shift) & 0x03);

        Byte bit = static_cast<Byte>(7 - pixel_in_tile);
        Byte color_index =
            static_cast<Byte>(((plane0 >> bit) & 0x01) | (((plane1 >> bit) & 0x01) << 1));

        if (color_index != 0) {
            bg_opaque = true;
            Address pal_addr = static_cast<Address>(0x3F00 + palette_index * 4 + color_index);
            bg_palette_value = read_palette(pal_addr);
        }
    } else if (!rendering_enabled() && (reg_v_ & 0x3FFF) >= 0x3F00) {
        // Only forced blank lets the VRAM address override the backdrop.
        bg_palette_value = read_palette(reg_v_);
    }

    // 2. Render Sprite Pixel
    Byte sp_palette_value = 0;
    bool sp_opaque = false;
    bool sp_behind_bg = false;
    int sp_index = 0;

    if (show_sp && !(clip_left_sp && x < 8)) {
        bool sprite_size_8x16 = (ppuctrl_ & 0x20) != 0;
        Address sprite_pattern_base = (ppuctrl_ & 0x08) != 0 ? 0x1000 : 0x0000;
        int sprite_height = sprite_size_8x16 ? 16 : 8;

        for (int i = visible_sprite_count_ - 1; i >= 0; --i) {
            auto& sp = visible_sprites_[i];
            int sp_x = static_cast<int>(sp.x_pos);
            if (x >= sp_x && x < sp_x + 8) {
                int col = x - sp_x;
                int top = static_cast<int>(sp.y_pos) + 1;
                int row = y - top;

                bool flip_h = (sp.attr & 0x40) != 0;
                bool flip_v = (sp.attr & 0x80) != 0;
                int pattern_row = flip_v ? (sprite_height - 1 - row) : row;

                Address pat_base = sprite_pattern_base;
                Byte tile = sp.tile;
                if (sprite_size_8x16) {
                    pat_base = static_cast<Address>((sp.tile & 0x01) * 0x1000);
                    tile = static_cast<Byte>(sp.tile & 0xFE);
                    if (pattern_row >= 8) {
                        ++tile;
                        pattern_row -= 8;
                    }
                }

                Address pat_addr = static_cast<Address>(pat_base + tile * 16 + pattern_row);
                auto sprite = render_context_
                                  ? cartridge_->sprite_pattern(sp.index, pat_addr, sprite_size_8x16)
                                  : std::nullopt;
                Byte plane0 = sprite ? (*sprite)[0] : read_vram(pat_addr);
                Byte plane1 = sprite ? (*sprite)[1] : read_vram(pat_addr + 8);

                int bit_index = flip_h ? col : (7 - col);
                Byte color_index = static_cast<Byte>(((plane0 >> bit_index) & 0x01) |
                                                     (((plane1 >> bit_index) & 0x01) << 1));

                if (color_index != 0) {
                    Byte palette_idx = static_cast<Byte>(sp.attr & 0x03);
                    Address pal_addr = static_cast<Address>(0x3F10 + palette_idx * 4 + color_index);
                    sp_palette_value = read_palette(pal_addr);
                    sp_opaque = true;
                    sp_behind_bg = (sp.attr & 0x20) != 0;
                    sp_index = sp.index;
                }
            }
        }
    }

    // 3. Combine and resolve Sprite 0 Hit
    Byte final_palette_value = universal_bg;

    // Sprite 0 Hit triggers ONLY if an opaque sprite pixel overlaps an opaque background pixel
    if (bg_opaque && sp_opaque) {
        if (sp_index == 0 && x != 255 && show_bg && show_sp) {
            ppustatus_ |= 0x40; // Sprite 0 hit
        }
        // NES priority quirk: The Sprite 0 hit still occurs, but the Sprite's priority dictates the
        // color
        final_palette_value = sp_behind_bg ? bg_palette_value : sp_palette_value;
    } else if (sp_opaque) {
        final_palette_value = sp_palette_value;
    } else if (bg_opaque || !show_bg) {
        final_palette_value = bg_palette_value;
    }

    frame_buffer_.pixels[static_cast<std::size_t>(y) * kScreenWidth + static_cast<std::size_t>(x)] =
        palette_color(final_palette_value);
}

} // namespace mapperbus::core
