#version 450 core

layout(location = 0) in vec2 vUV;

struct PointLight {
  vec4 position;
  vec4 ambient;
  vec4 diffuse;
  vec4 specular;
  vec4 attenuation;
};

struct DirectionalLight {
  vec4 direction;
  vec4 color;
};

struct SpotLight {
  vec4 position;
  vec4 direction;
  vec4 color;
  vec4 cone;
  vec4 attenuation;
};

layout(std140, binding = 0) uniform PointLightBlock {
  PointLight uPointLights[64];
};

layout(std140, binding = 1) uniform DirectionalLightBlock {
  DirectionalLight uDirectionalLights[4];
};

layout(std140, binding = 2) uniform SpotLightBlock {
  SpotLight uSpotLights[16];
};

layout(std430, binding = 3) readonly buffer TileOffsets {
  uint uTileOffsets[];
};

layout(std430, binding = 4) readonly buffer TileIndices {
  uint uTileIndices[];
};
layout(std140, binding = 5) uniform LightParams {
  mat4 uInViewProjection;
  vec4 uAmbientColor;
  ivec4 uLightCounts;
  uvec4 uTileCounts;
  vec4 uTileWorldSize;
  vec4 uWorldOrigin;
};

layout(location = 0) out vec4 FragColor;

vec2 ReconstructWorld(vec2 uv) {
  vec4 ndc = vec4(uv * 2.0 - 1.0, 0.0, 1.0);
  vec4 worldH = uInViewProjection * ndc;
  return worldH.xy / worldH.w;
}

void main() {
  // Reconstruct world position from NDC.
  vec2 world = ReconstructWorld(vUV);

  vec3 light = uAmbientColor.rgb;

  for (int i = 0; i < uLightCounts.y; ++i) {
    light += uDirectionalLights[i].color.rgb;
  }

  // Tile lookup for point lights
  ivec2 tile = ivec2(floor((world - uWorldOrigin.xy) / uTileWorldSize.xy));
  tile = clamp(tile, ivec2(0), ivec2(int(uTileCounts.x) - 1, int(uTileCounts.y) - 1));
  uint t = uint(tile.y) * uTileCounts.x + uint(tile.x);
  uint start = uTileOffsets[t];
  uint end = uTileOffsets[t + 1u];

  for (uint i = start; i < end; ++i) {
    uint li = uTileIndices[i];
    if (li >= uint(uLightCounts.x)) continue;
    PointLight L = uPointLights[li];
    float d = length(L.position.xy - world);
    float att = 1.0 / (L.attenuation.x + L.attenuation.y * d + L.attenuation.z * d * d);
    light += att * (L.ambient.rgb + L.diffuse.rgb);
    // light += att * L.diffuse.rgb;
  }

  for (int i = 0; i < uLightCounts.z; ++i) {
    vec2 toFrag = world - uSpotLights[i].position.xy;
    float d = max(length(toFrag), 1e-4);
    vec2 L = toFrag / d;
    float c = dot(L, normalize(uSpotLights[i].direction.xy));
    float t2 = clamp((c - uSpotLights[i].cone.y) / max(uSpotLights[i].cone.x - uSpotLights[i].cone.y, 1e-4), 0.0, 1.0);

    if (t2 <= 0.0) continue;

    float att = 1.0 / (uSpotLights[i].attenuation.x
          + uSpotLights[i].attenuation.y * d
          + uSpotLights[i].attenuation.z * d * d);

    light += t2 * att * uSpotLights[i].color.rgb;
  }

  FragColor = vec4(light, 1.0);
}
