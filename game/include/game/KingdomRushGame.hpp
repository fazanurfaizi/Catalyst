#pragma once

#include "engine/core/Game.hpp"
#include "engine/core/GameState.hpp"
#include "engine/platform/Window.hpp"

#include "game/states/GoldenState.hpp"
#include "game/states/MenuState.hpp"

#include <imgui.h>

#include <cmath>
#include <string>
#include <utility>

class KingdomRushGame final : public engine::core::Game {
public:
  KingdomRushGame(std::string startState = "menu",
                  const engine::core::DebugConfig &debug = {})
      : engine::core::Game(
            [&startState] {
              engine::platform::WindowConfig cfg;
              cfg.title = "Kingdom Rush Frontiers";
              if (startState == "case_a" || startState == "case_b" || startState == "case_c" ||
                  startState == "case_d") {
                cfg.width = 320;
                cfg.height = 180;
                cfg.fullscreen = false;
                cfg.resizable = false;
                cfg.vsync = false;
              } else {
                cfg.fullscreen = true;
              }
              return cfg;
            }(),
            debug),
        m_startState(std::move(startState)) {}

protected:
  void OnStart() override {
    if (m_startState == "playing")
      SetState(std::make_unique<PlayingState>());
    else if (m_startState == "case_a")
      SetState(std::make_unique<GoldenState>(GoldenState::Case::A));
    else if (m_startState == "case_b")
      SetState(std::make_unique<GoldenState>(GoldenState::Case::B));
    else if (m_startState == "case_c")
      SetState(std::make_unique<GoldenState>(GoldenState::Case::C));
    else if (m_startState == "case_d")
      SetState(std::make_unique<GoldenState>(GoldenState::Case::D));
    else
      SetState(std::make_unique<MenuState>());
  }

private:
  std::string m_startState;
};
