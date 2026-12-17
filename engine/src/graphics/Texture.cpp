#include "engine/graphics/Texture.hpp"

#if defined(CATALYST_RHI_GL)
#include "engine/graphics/gl/gl_texture.hpp"
#elif defined(CATALYST_RHI_VK)
#include "engine/graphics/vk/vk_texture.hpp"
#else
#error "No RHI backend selected"
#endif // defined (CATALYST_RHI_GL)

#include "engine/graphics/Device.hpp"

namespace engine::graphics {

Texture::Texture(Device &device, const TextureCreateInfo &createInfo)
    : m_impl{std::make_unique<TextureImpl>(device, createInfo)} {}

Texture::~Texture() = default;

void Texture::SetData(const void *data, std::uint32_t size, std::uint32_t level) {
  m_impl->SetData(data, size, level);
}

void Texture::GenerateMipmaps() { m_impl->GenerateMipmaps(); }

std::uint32_t Texture::Width() const { return m_impl->Width(); }

std::uint32_t Texture::Height() const { return m_impl->Height(); }

Format Texture::GetFormat() const { return m_impl->GetFormat(); }

TextureImpl &Texture::GetImpl() { return *m_impl; }

} // namespace engine::graphics
