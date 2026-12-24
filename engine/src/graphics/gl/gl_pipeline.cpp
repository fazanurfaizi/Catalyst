#include "engine/graphics/gl/gl_pipeline.hpp"

#include "engine/graphics/gl/gl_shader_stages.hpp"
#include "engine/utils/Logger.hpp"

#include "glad/gl.h"

namespace engine::graphics {

namespace {

struct VertexGlFormat {
  GLint size;
  GLenum type;
  bool normalized;
};

[[nodiscard]] VertexGlFormat ToGlVertexFormat(const VertexFormat format) {
  switch (format) {
  case VertexFormat::Float:
    return {1, GL_FLOAT, false};
  case VertexFormat::Float2:
    return {2, GL_FLOAT, false};
  case VertexFormat::Float3:
    return {3, GL_FLOAT, false};
  case VertexFormat::Float4:
    return {4, GL_FLOAT, false};
  case VertexFormat::UByte4_Unorm:
    return {4, GL_UNSIGNED_BYTE, true};
  case VertexFormat::UShort2:
    return {2, GL_UNSIGNED_SHORT, false};
  case VertexFormat::UShort4:
    return {4, GL_UNSIGNED_SHORT, false};
  }
  return {1, GL_FLOAT, false};
}

[[nodiscard]] GLenum ToGlTopology(const PrimitiveTopology topology) {
  switch (topology) {
  case PrimitiveTopology::TriangleList:
    return GL_TRIANGLES;
  case PrimitiveTopology::TriangleStrip:
    return GL_TRIANGLE_STRIP;
  case PrimitiveTopology::LineList:
    return GL_LINES;
  }
  return GL_TRIANGLES;
}

[[nodiscard]] GLenum ToGlBlendFactor(const BlendFactor factor) {
  switch (factor) {
  case BlendFactor::Zero:
    return GL_ZERO;
  case BlendFactor::One:
    return GL_ONE;
  case BlendFactor::SrcAlpha:
    return GL_SRC_ALPHA;
  case BlendFactor::OneMinusSrcAlpha:
    return GL_ONE_MINUS_SRC_ALPHA;
  case BlendFactor::DstAlpha:
    return GL_DST_ALPHA;
  case BlendFactor::OneMinusDstAlpha:
    return GL_ONE_MINUS_DST_ALPHA;
  }
  return GL_ONE;
}

[[nodiscard]] GLenum ToGlBlendEquation(const BlendEquation equation) {
  switch (equation) {
  case BlendEquation::Add:
    return GL_FUNC_ADD;
  case BlendEquation::Subtract:
    return GL_FUNC_SUBTRACT;
  case BlendEquation::ReverseSubtract:
    return GL_FUNC_REVERSE_SUBTRACT;
  case BlendEquation::Min:
    return GL_MIN;
  case BlendEquation::Max:
    return GL_MAX;
  }
  return GL_FUNC_ADD;
}

[[nodiscard]] GLenum ToGlCompareOp(const CompareOp op) {
  switch (op) {
  case CompareOp::Never:
    return GL_NEVER;
  case CompareOp::Less:
    return GL_LESS;
  case CompareOp::Equal:
    return GL_EQUAL;
  case CompareOp::LessEqual:
    return GL_LEQUAL;
  case CompareOp::Greater:
    return GL_GREATER;
  case CompareOp::NotEqual:
    return GL_NOTEQUAL;
  case CompareOp::GreaterEqual:
    return GL_GEQUAL;
  case CompareOp::Always:
    return GL_ALWAYS;
  }
  return GL_LESS;
}

} // namespace

PipelineImpl::PipelineImpl(Device &device, const PipelineCreateInfo &createInfo)
    : m_device(device), m_createInfo(createInfo) {
  if (createInfo.shaderStages == nullptr) {
    Logger::Error("[gl/Pipeline] pipeline '%s' has no shader stages",
                  createInfo.name.c_str());
    std::abort();
  }

  m_program =
      const_cast<ShaderStages *>(createInfo.shaderStages)->GetImpl().Program();
  m_topology = ToGlTopology(createInfo.inputAssembly.topology);

  glCreateVertexArrays(1, &m_vao);
  if (m_vao == 0) {
    Logger::Error("[gl/pipeline] glCreateVertexArrays failed for pipeline '%s'",
                  createInfo.name.c_str());
    std::abort();
  }

  for (const VertexAttribute &attr : createInfo.vertexInput.attributes) {
    const VertexGlFormat format = ToGlVertexFormat(attr.format);
    glEnableVertexArrayAttrib(m_vao, attr.location);
    glVertexArrayAttribFormat(m_vao, attr.location, format.size, format.type,
                              format.normalized ? GL_TRUE : GL_FALSE,
                              attr.offset);
    glVertexArrayAttribBinding(m_vao, attr.location, attr.bufferBinding);
  }

  for (std::uint32_t binding = 0;
       binding < createInfo.vertexInput.strides.size(); ++binding) {
    glVertexArrayVertexBuffer(
        m_vao, binding, 0, 0,
        static_cast<GLsizei>(createInfo.vertexInput.strides[binding]));
  }

  for (const VertexAttribute &attr : createInfo.vertexInput.attributes) {
    if (attr.stepRate != 0) {
      glVertexArrayBindingDivisor(m_vao, attr.bufferBinding, attr.stepRate);
    }
  }
}

PipelineImpl::~PipelineImpl() {
  if (m_vao != 0) {
    glDeleteVertexArrays(1, &m_vao);
    m_vao = 0;
  }
}

void PipelineImpl::Apply(CommandList &) const {
  glUseProgram(static_cast<GLuint>(m_program));
  ApplyFixedState();
  glBindVertexArray(m_vao);
}

void PipelineImpl::ApplyFixedState() const {
  const auto &blend = m_createInfo.colorBlend;
  if (blend.enabled) {
    glEnable(GL_BLEND);
    glBlendEquationSeparate(ToGlBlendEquation(blend.rgb.equation),
                            ToGlBlendEquation(blend.alpha.equation));
    glBlendFuncSeparate(ToGlBlendFactor(blend.rgb.source),
                        ToGlBlendFactor(blend.rgb.destination),
                        ToGlBlendFactor(blend.alpha.source),
                        ToGlBlendFactor(blend.alpha.destination));
  } else {
    glDisable(GL_BLEND);
  }
  glColorMask(
      blend.writeR ? GL_TRUE : GL_FALSE, blend.writeG ? GL_TRUE : GL_FALSE,
      blend.writeB ? GL_TRUE : GL_FALSE, blend.writeA ? GL_TRUE : GL_FALSE);

  const auto &depth = m_createInfo.depthStencil;
  if (depth.depthTest) {
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(ToGlCompareOp(depth.depthCompare));
  } else {
    glDisable(GL_DEPTH_TEST);
  }
  glDepthMask(depth.depthWrite ? GL_TRUE : GL_FALSE);
  if (depth.stencilTest) {
    glEnable(GL_STENCIL_TEST);
  } else {
    glDisable(GL_STENCIL_TEST);
  }

  const auto &raster = m_createInfo.rasterization;
  if (raster.cullMode == CullMode::None) {
    glDisable(GL_CULL_FACE);
  } else {
    glEnable(GL_CULL_FACE);
    glCullFace(raster.cullMode == CullMode::Front ? GL_FRONT : GL_BACK);
  }
  glFrontFace(raster.frontFace == FrontFace::CounterClockwise ? GL_CCW : GL_CW);

  if (raster.scissorTest) {
    glEnable(GL_SCISSOR_TEST);
  } else {
    glDisable(GL_SCISSOR_TEST);
  }
}

} // namespace engine::graphics
