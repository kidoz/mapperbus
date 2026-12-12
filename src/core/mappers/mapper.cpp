#include "core/mappers/mapper.hpp"

#include "core/ppu/ppu.hpp"

namespace mapperbus::core {

const FrameBuffer& Mapper::translated_frame(const Ppu& ppu,
                                            const std::array<Byte, kRamSize>&) const {
    return ppu.frame_buffer();
}

} // namespace mapperbus::core
