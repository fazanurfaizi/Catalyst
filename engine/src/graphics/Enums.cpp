#include "engine/graphics/Enums.hpp"

namespace engine::graphics {

auto FormatIsDepth(Format format) -> bool {
  return format == Format::D24_Unorm_S8_Uint;
}

auto FormatHasStencil(Format format) -> bool {
  return format == Format::D24_Unorm_S8_Uint;
}

auto FormatByteSize(const Format format) -> std::uint32_t {
  switch (format) {
  case Format::Undefined:
    return 0;
  case Format::R8_Unorm:
    return 1;
  case Format::RGB8_Unorm:
    return 3;
  case Format::RGBA8_Unorm:
  case Format::RGBA8_Srgb:
    return 4;
  case Format::RGBA16_Float:
    return 8;
  case Format::R32_Float:
    return 4;
  case Format::RGBA32_Float:
    return 16;
  case Format::D24_Unorm_S8_Uint:
    return 4;
  }
  return 0;
}

} // namespace engine::graphics
