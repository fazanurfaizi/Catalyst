#pragma once

#include "engine/components/Camera2D.hpp"
#include "engine/components/Light.hpp"
#include "engine/components/Transform.hpp"
#include "engine/core/Game.hpp"
#include "engine/core/GameState.hpp"
#include "engine/math/Color.hpp"
#include "engine/render/Renderer.hpp"
#include "engine/scene/Scene.hpp"

class GoldenState final : public engine::core::GameState {
public:
  enum class Case { A, B, C, D };

  explicit GoldenState(Case goldenCase) : m_case(goldenCase) {}

  void OnEnter(engine::core::Game &game) override {
    game.GetRenderer().SetAmbientLight({0.02f, 0.03f, 0.06f});

    if (m_case == Case::B || m_case == Case::C) {
      BuildLights(game);
    }
  }

  void OnUpdate(engine::core::Game &, double) override {}

  void OnRender(engine::core::Game &game) override {
    auto &renderer = game.GetRenderer();

    engine::components::Camera2D camera;
    camera.position = {0.0f, 0.0f};
    camera.orthoSize = 10.0f;
    const engine::math::Camera view =
        camera.View(renderer.AspectRatio());

    renderer.BeginFrame(view);

    if (m_case == Case::A || m_case == Case::C) {
      DrawSprites(renderer);
    }
    if (m_case == Case::B || m_case == Case::C) {
      renderer.RenderLights(m_scene);
    }

    renderer.EndFrame();
  }

private:
  void BuildLights(engine::core::Game &game) {
    static_cast<void>(game);
    auto &reg = m_scene.Registry();

    auto warm = m_scene.CreateEntity("GoldenWarmLight");
    reg.Emplace<engine::components::Transform>(warm).position = {-4.0f, 1.5f};
    auto &warmLight = reg.Emplace<engine::components::PointLight>(warm);
    warmLight.ambient = {0.06f, 0.03f, 0.01f};
    warmLight.diffuse = {1.0f, 0.62f, 0.22f};
    warmLight.constant = 1.0f;
    warmLight.linear = 0.20f;
    warmLight.quadratic = 0.02f;

    auto cool = m_scene.CreateEntity("GoldenCoolLight");
    reg.Emplace<engine::components::Transform>(cool).position = {5.0f, -2.0f};
    auto &coolLight = reg.Emplace<engine::components::PointLight>(cool);
    coolLight.ambient = {0.01f, 0.03f, 0.06f};
    coolLight.diffuse = {0.25f, 0.55f, 1.0f};
    coolLight.constant = 1.0f;
    coolLight.linear = 0.18f;
    coolLight.quadratic = 0.025f;
  }

  static void DrawSprites(engine::render::Renderer &renderer) {
    renderer.Draw({-5.0f, -1.5f}, {5.0f, 3.0f}, 0.0f,
                  engine::math::Color{0.85f, 0.25f, 0.20f, 1.0f}, nullptr);
    renderer.Draw({0.0f, 0.5f}, {4.0f, 4.0f}, 0.35f,
                  engine::math::Color{0.20f, 0.75f, 0.35f, 1.0f}, nullptr);
    renderer.Draw({5.0f, 2.0f}, {2.5f, 5.0f}, 0.0f,
                  engine::math::Color{0.25f, 0.45f, 0.90f, 1.0f}, nullptr);
    renderer.Draw({0.0f, -5.0f}, {12.0f, 1.0f}, 0.0f,
                  engine::math::Color{0.85f, 0.80f, 0.25f, 1.0f}, nullptr);
  }

  Case m_case;
  engine::scene::Scene m_scene;
};
