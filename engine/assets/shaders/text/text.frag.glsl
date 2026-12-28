#version 450 core

layout(location = 0) in vec2 vUV;
layout(location = 1) in vec4 vColor;

layout(binding = 0) uniform sampler2D uText;

layout(location = 0) out vec4 FragColor;

void main() {
  float alpha = texture(uText, vUV).r;
  FragColor = vec4(vColor.rgb, vColor.a * alpha);
}
