#include "game/KingdomRushGame.hpp"
#include <cstdio>
#include <string>

#ifdef DEBUG
#include <cstdint>
#include <cstdlib>
#include <string_view>
#endif // DEBUG

int main(int argc, char **argv) {
  std::string scene = "menu";

#ifdef DEBUG

  std::string screenshotPath;
  std::uint64_t screenshotFrame = 3;
  std::uint32_t framesInFlight = 2;

  for (int i = 1; i < argc; ++i) {
    const std::string_view arg = argv[i];
    if (arg == "--scene" && i + 1 < argc) {
      scene = argv[++i];
    } else if (arg == "--screenshot" && i + 1 < argc) {
      screenshotPath = argv[++i];
    } else if (arg == "--frames" && i + 1 < argc) {
      screenshotFrame = std::strtoull(argv[++i], nullptr, 10);
    } else if (arg == "--frames-in-flight" && i + 1 < argc) {
      framesInFlight =
          static_cast<std::uint32_t>(std::strtoul(argv[++i], nullptr, 10));
    } else {
      std::fprintf(stderr,
                   "usage: Catalyst [--scene menu|playing|case_a|case_b|"
                   "case_c|case_d] [--screenshot <path>] [--frames <n>]"
                   " [--frames-in-flight <1|2|3>]\n");
      return 1;
    }
  }
#endif // DEBUG

#ifdef DEBUG
  engine::core::DebugConfig debugConfig;
  debugConfig.framesInFlight = framesInFlight;
  KingdomRushGame game(scene, debugConfig);
#else
  KingdomRushGame game(scene);
#endif // DEBUG

#ifdef DEBUG
  if (!screenshotPath.empty()) {
    game.RequestScreenshot(screenshotPath, screenshotFrame);
  }
#endif // DEBUG

  game.Run();
  return 0;
}
