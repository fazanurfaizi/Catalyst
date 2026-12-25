#include "test_harness.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace {

struct Ppm {
  int width = 0;
  int height = 0;
  std::vector<std::uint8_t> rgb;
};

bool LoadPpm(const std::filesystem::path &path, Ppm &out) {
  std::ifstream in(path, std::ios::binary);
  if (!in) {
    return false;
  }

  std::string magic;
  int maxValue = 0;
  in >> magic >> out.width >> out.height >> maxValue;
  if (magic != "P6" || maxValue != 255 || out.width <= 0 || out.height <= 0) {
    return false;
  }
  in.get(); // one whitespace byte after the header

  const std::size_t bytes = static_cast<std::size_t>(out.width) *
                            static_cast<std::size_t>(out.height) * 3;
  out.rgb.resize(bytes);
  in.read(reinterpret_cast<char *>(out.rgb.data()),
          static_cast<std::streamsize>(bytes));
  return in.gcount() == static_cast<std::streamsize>(bytes);
}

int MaxChannelDelta(const Ppm &a, const Ppm &b) {
  if (a.width != b.width || a.height != b.height) {
    return 256;
  }
  int maxDelta = 0;
  for (std::size_t i = 0; i < a.rgb.size(); ++i) {
    maxDelta = std::max(maxDelta, std::abs(static_cast<int>(a.rgb[i]) -
                                           static_cast<int>(b.rgb[i])));
  }
  return maxDelta;
}

} // namespace

int main() {
  struct Case {
    const char *name;
    const char *scene;
    const char *golden;
  };

  const std::array<Case, 4> cases = {{
      {"A", "case_a", "case_a.ppm"},
      {"B", "case_b", "case_b.ppm"},
      {"C", "case_c", "case_c.ppm"},
      {"D", "case_d", "case_d.ppm"},
  }};

  const std::filesystem::path sourceDir = CATALYST_SOURCE_DIR;
  const std::filesystem::path gameExe = CATALYST_GAME_EXE;
  const std::filesystem::path tempDir =
      std::filesystem::temp_directory_path() / "catalyst_golden";

  std::filesystem::create_directories(tempDir);

  for (const Case &c : cases) {
    const std::filesystem::path actualPath = tempDir / c.golden;
    const std::string command = "cd \"" + sourceDir.string() + "\" && \"" +
                                gameExe.string() + "\" --scene " + c.scene +
                                " --screenshot \"" + actualPath.string() +
                                "\" --frames 3";

    CHECK(std::system(command.c_str()) == 0);

    Ppm actual;
    Ppm expected;
    CHECK(LoadPpm(actualPath, actual));
    CHECK(LoadPpm(sourceDir / "tests/golden" / c.golden, expected));
    CHECK(actual.width == expected.width);
    CHECK(actual.height == expected.height);

    const int delta = MaxChannelDelta(actual, expected);
    CHECK(delta <= 2);
    if (delta > 2) {
      std::printf("FAIL golden case %s: maxChannelDelta=%d (limit 2)\n", c.name,
                  delta);
    } else {
      std::printf("[golden] case %s: maxChannelDelta=%d\n", c.name, delta);
    }
  }

  return test::Summary("golden_tests");
}
