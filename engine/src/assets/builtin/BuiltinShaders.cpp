#include "engine/assets/builtin/BuiltinShaders.hpp"

#include "engine/assets/importer/shader/ShaderImportResult.hpp"
#include "engine/utils/Logger.hpp"

#include <memory>
#include <string>

namespace engine::asset::builtin {

namespace {

struct EmbeddedFile {
  std::string_view path;
  std::string_view source;
};

// clang-format off
constexpr EmbeddedFile kEmbeddedFiles[] = {
#if __has_include("EmbedShaders.inc")
#include "EmbedShaders.inc"
#endif
};
// clang-format on

std::string_view FindSource(std::string_view path) {
  for (const auto &f : kEmbeddedFiles) {
    if (f.path == path)
      return f.source;
  }
  return {};
}

constexpr ShaderDef kShaderDefs[] = {
    {kSpriteShader, "sprite"},
    {kLightShader, "light"},
    {kCompositeShader, "composite"},
    {kTextShader, "text"},
    {kImGuiShader, "imgui"},
};

const ShaderDef *FindDef(std::string_view name) {
  for (const auto &def : kShaderDefs) {
    if (def.name == name)
      return &def;
  }
  return nullptr;
}

} // namespace

std::span<const ShaderDef> ShaderDefs() {
  return std::span<const ShaderDef>(kShaderDefs);
}

std::string PathOf(std::string_view name) {
  const ShaderDef *def = FindDef(name);
  if (!def)
    return {};
  return "@engine/shaders/" + std::string(def->key);
}

AssetHandle HandleOf(std::string_view name) {
  const std::string path = PathOf(name);
  return path.empty() ? AssetHandle::Null()
                      : AssetHandle::FromStableString(path);
}

std::shared_ptr<ImportedAssetData> CreateImportData(std::string_view name) {
  const ShaderDef *def = FindDef(name);
  if (!def) {
    Logger::Error("[BuiltinShaders] unknown shader '%s'",
                  std::string(name).c_str());
    return nullptr;
  }

  const std::string key(def->key);
  const std::string_view vert = FindSource(key + "/" + key + ".vert.glsl");
  const std::string_view frag = FindSource(key + "/" + key + ".frag.glsl");

  if (vert.empty() || frag.empty()) {
    Logger::Error("[BuiltinShaders] embedded source missing for '%s'",
                  key.c_str());
    return nullptr;
  }

  auto data = std::make_shared<ShaderImportResult>();
  data->vertexSource.assign(vert);
  data->fragmentSource.assign(frag);
  data->debugName = "builtin/" + key;
  return data;
}

} // namespace engine::asset::builtin
