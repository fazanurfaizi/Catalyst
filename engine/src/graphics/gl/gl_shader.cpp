#include "engine/graphics/gl/gl_shader.hpp"

#include "engine/utils/Logger.hpp"

#include "glad/gl.h"

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace engine::graphics {

namespace {

[[nodiscard]] std::string ReadSource(const std::string &path) {
  std::ifstream file(path, std::ios::binary);
  if (!file) {
    Logger::Error("[gl/Shader] could not open shader source '%s'",
                  path.c_str());
    std::abort();
  }
  std::ostringstream buffer;
  buffer << file.rdbuf();
  return buffer.str();
}

[[nodiscard]] std::string
InjectDefines(std::string source,
              const std::vector<std::pair<std::string, std::string>> &defines) {
  if (defines.empty()) {
    return source;
  }

  std::string block;
  for (const auto &[name, value] : defines) {
    block += "#define " + name + " " + value + "\n";
  }

  // #version must stay the first non-whitespace token.
  const std::size_t firstLineEnd = source.find('\n');
  const std::size_t firstToken = source.find_first_not_of(" \t\r\n");
  if (firstToken != std::string::npos &&
      source.compare(firstToken, 8, "#version") == 0 &&
      firstLineEnd != std::string::npos) {
    source.insert(firstLineEnd + 1, block);
  } else {
    source.insert(0, block);
  }
  return source;
}

[[nodiscard]] GLuint CompileStage(const ShaderStagesCreateInfo &createInfo,
                                  const ShaderStageSource &stage) {
  const std::string rawSource =
      stage.source.empty() ? ReadSource(stage.path) : stage.source;
  const std::string source = InjectDefines(rawSource, createInfo.defines);
  const GLenum type = stage.stage == ShaderStage::Vertex ? GL_VERTEX_SHADER
                                                         : GL_FRAGMENT_SHADER;
  const char *label =
      stage.stage == ShaderStage::Vertex ? "vertex" : "fragment";

  const GLuint shader = glCreateShader(type);
  const char *sourcePtr = source.c_str();
  glShaderSource(shader, 1, &sourcePtr, nullptr);
  glCompileShader(shader);

  GLint status = GL_FALSE;
  glGetShaderiv(shader, GL_COMPILE_STATUS, &status);
  if (status != GL_TRUE) {
    GLint logLength = 0;
    glGetShaderiv(shader, GL_INFO_LOG_LENGTH, &logLength);
    std::string log(static_cast<std::size_t>(logLength > 1 ? logLength : 1),
                    '\0');
    glGetShaderInfoLog(shader, logLength, nullptr, log.data());
    Logger::Error("[gl/Shader] %s shader '%s' (%s) failed to compile:\n%s",
                  label, createInfo.name.c_str(), stage.path.c_str(),
                  log.c_str());
    glDeleteShader(shader);
    std::abort();
  }

  return shader;
}
} // namespace

std::uint32_t CompileGlProgram(const ShaderStagesCreateInfo &createInfo) {
  if (createInfo.stages.empty()) {
    Logger::Error("[gl/Shader] shader stages '%s' has no stages",
                  createInfo.name.c_str());
    std::abort();
  }

  const GLuint program = glCreateProgram();
  if (program == 0) {
    Logger::Error("[gl/Shader] glCreateProgram failed for '%s'",
                  createInfo.name.c_str());
    std::abort();
  }

  std::vector<GLuint> shaders;
  shaders.reserve(createInfo.stages.size());
  for (const ShaderStageSource &stage : createInfo.stages) {
    const GLuint shader = CompileStage(createInfo, stage);
    glAttachShader(program, shader);
    shaders.push_back(shader);
  }

  glLinkProgram(program);

  for (const GLuint shader : shaders) {
    glDetachShader(program, shader);
    glDeleteShader(shader);
  }

  GLint status = GL_FALSE;
  glGetProgramiv(program, GL_LINK_STATUS, &status);
  if (status != GL_TRUE) {
    GLint logLength = 0;
    glGetProgramiv(program, GL_INFO_LOG_LENGTH, &logLength);
    std::string log(static_cast<std::size_t>(logLength > 1 ? logLength : 1),
                    '\0');
    glGetProgramInfoLog(program, logLength, nullptr, log.data());
    Logger::Error("[gl/Shader] program '%s' failed to link:\n%s",
                  createInfo.name.c_str(), log.c_str());
    glDeleteProgram(program);
    std::abort();
  }

  return program;
}

} // namespace engine::graphics
