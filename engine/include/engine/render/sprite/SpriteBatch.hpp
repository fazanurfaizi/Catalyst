#pragma once

#include "engine/render/texture/Texture.hpp"

#include <cstddef>
#include <cstdint>
#include <glm/glm.hpp>
#include <memory>
#include <span>
#include <unordered_map>
#include <vector>

namespace engine::graphics {
class BindGroup;
class BindGroupLayout;
class Buffer;
class CommandList;
class Device;
class Pipeline;
class RingBuffer;
} // namespace engine::graphics

namespace engine::render {

struct SpriteInstance;
struct SpriteCommand;

class SpriteBatch {
public:
  static constexpr std::size_t kDefaultMaxInstances = 4096;

  SpriteBatch();
  ~SpriteBatch();

  SpriteBatch(const SpriteBatch &) = delete;
  SpriteBatch &operator=(const SpriteBatch &) = delete;

  void Init(graphics::Device &device, const graphics::BindGroupLayout &textureLayout,
            const Texture *defaultTexture, std::size_t maxInstances = kDefaultMaxInstances);

  void Release();

  void Begin(const glm::mat4 &viewProjection);
  void Reset();

  void DrawInstances(const SpriteInstance *data, std::size_t count, const Texture *texture);

  void Submit(graphics::CommandList &cmd, const graphics::Pipeline &pipeline,
              const graphics::BindGroup &frameGroup, std::uint32_t frameOffset);

  void InvalidateTextureGroups();

  void OnFrameCompleted(std::uint64_t frameIndex);

  std::uint32_t LastDrawCalls() const { return m_lastDrawCalls; }
  std::uint32_t LastInstanceCount() const { return m_lastInstanceCount; }

private:
  struct Group {
    std::uint32_t firstInstance{0};
    std::uint32_t count{0};
    const Texture *texture;
  };

  [[nodiscard]] graphics::BindGroup *GetOrCreateTextureGroup(const Texture *texture);

  graphics::Device *m_device = nullptr;
  const graphics::BindGroupLayout *m_textureLayout = nullptr;
  const Texture *m_defaultTexture = nullptr;

  std::unique_ptr<graphics::Buffer> m_cornerVbo;
  std::unique_ptr<graphics::Buffer> m_indexIbo;
  std::unique_ptr<graphics::RingBuffer> m_instanceRing;

  std::span<std::byte> m_instanceSpan;
  std::uint32_t m_sliceOffset = 0;

  std::unordered_map<const Texture *, std::unique_ptr<graphics::BindGroup>> m_textureGroups;
  std::vector<Group> m_groups;

  std::size_t m_maxInstances = 0;
  std::uint32_t m_instanceCount = 0;
  std::uint32_t m_lastDrawCalls = 0;
  std::uint32_t m_lastInstanceCount = 0;
};

} // namespace engine::render
