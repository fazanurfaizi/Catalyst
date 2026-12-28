#version 450 core

layout(location = 0) in vec2 aCorner;
layout(location = 1) in vec2 iPosition;
layout(location = 2) in vec2 iScale;
layout(location = 3) in float iRotation;
layout(location = 4) in vec4 iColor;
layout(location = 5) in vec4 iUVRect;

layout(std140, binding = 0) uniform TextFrameBlock {
  mat4 uProjection;
};

layout(location = 0) out vec2 vUV;
layout(location = 1) out vec4 vColor;

void main() {
  float c = cos(iRotation);
  float s = sin(iRotation);

  vec2 local = aCorner * iScale;
  vec2 rotated = vec2(local.x * c - local.y * s, local.x * s + local.y * c);

  vec2 world = rotated + iPosition;

  vec2 uvT = aCorner + 0.5;

  vUV = mix(iUVRect.xy, iUVRect.zw, uvT);
  vColor = iColor;

  gl_Position = uProjection * vec4(world, 0.0, 1.0);
}
