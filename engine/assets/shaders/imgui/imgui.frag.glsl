#version 450 core

layout(location = 0) in vec2 vUV;
layout(location = 1) in vec4 vColor;

layout(binding = 0) uniform sampler2D uFont;

layout(location = 0) out vec4 FragColor;

void main(void) {
  FragColor = vColor * texture(uFont, vUV);
}
