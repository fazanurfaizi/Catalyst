#pragma once

#include "engine/core/Game.hpp"
#include "engine/core/GameState.hpp"
#include "engine/platform/Window.hpp"

#include "game/states/MenuState.hpp"

#include <glad/gl.h>
#include <imgui.h>

#include <cmath>
#include <string>
#include <utility>

class KingdomRushGame final : public engine::core::Game {
public:
  KingdomRushGame(std::string startState = "menu")
      : engine::core::Game([] {
          engine::platform::WindowConfig cfg;
          cfg.title = "Kingdom Rush Frontiers";
          cfg.fullscreen = true;
          return cfg;
        }()),
        m_startState(std::move(startState)) {}

protected:
  void OnStart() override {
    if (m_startState == "playing")
      SetState(std::make_unique<PlayingState>());
    else
      SetState(std::make_unique<MenuState>());
  }

private:
  std::string m_startState;
};
