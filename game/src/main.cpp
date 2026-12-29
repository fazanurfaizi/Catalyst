#include "game/KingdomRushGame.hpp"
#include <cstdio>
#include <string>

#ifdef DEBUG
#include <cstdint>
#include <string_view>
#endif // DEBUG

int main(int argc, char **argv) {
  std::string scene = "menu";

#ifdef DEBUG

  std::string screenshotPath;
  std::uint64_t screenshotFrame = 3;

  for (int i = 1; i < argc; ++i) {
    const std::string_view arg = argv[i];
    if (arg == "--scene" && i + 1 < argc) {
      scene = argv[++i];
    } else if (arg == "--screenshot" && i + 1 < argc) {
      screenshotPath = argv[++i];
    } else if (arg == "--frames" && i + 1 < argc) {
      screenshotFrame = std::strtoull(argv[++i], nullptr, 10);
    } else {
      std::fprintf(stderr,
                   "usage: Catalyst [--scene menu|playing|case_a|case_b|"
                   "case_c|case_d] [--screenshot <path>] [--frames <n>]\n");
      return 1;
    }
  }
#endif // DEBUG

  KingdomRushGame game(scene);

#ifdef DEBUG
  if (!screenshotPath.empty()) {
    game.RequestScreenshot(screenshotPath, screenshotFrame);
  }
#endif // DEBUG

  game.Run();
  return 0;
}
