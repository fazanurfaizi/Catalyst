#include "engine/resources/TextureFormat.hpp"

namespace engine::resources {

auto ToGraphicsFormat(const ImageFormat format) -> engine::graphics::Format {
  switch (format) {
  case ImageFormat::None:
    return engine::graphics::Format::Undefined;
  case ImageFormat::R8:
    return engine::graphics::Format::R8_Unorm;
  case ImageFormat::RGB8:
    return engine::graphics::Format::RGB8_Unorm;
  case ImageFormat::RGBA8:
    return engine::graphics::Format::RGBA8_Unorm;
  case ImageFormat::RGBA32F:
    return engine::graphics::Format::RGBA32_Float;
  }
  return engine::graphics::Format::Undefined;
}

} // namespace engine::resources
