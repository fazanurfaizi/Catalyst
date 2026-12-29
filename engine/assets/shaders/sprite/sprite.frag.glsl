#version 450 core

in vec2 vUV;
in vec4 vColor;

layout(binding = 0) uniform sampler2D uTexture;

out vec4 FragColor;

void main() {
  vec4 tex = texture(uTexture, vUV);
  FragColor = tex * vColor;
}
