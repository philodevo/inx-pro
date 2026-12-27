/**
 * @file ButtonFocus.cpp
 * @brief Definitions for ButtonFocus.
 */

#include "ButtonFocus.h"

#if INX_BUTTON_SELECT

#include <GfxRenderer.h>
#include <HalGPIO.h>

#include <algorithm>
#include <map>
#include <vector>

#include "MappedInputManager.h"

namespace {

std::vector<GfxRenderer::DisplayRegion> rows;
int currentList = ButtonFocus::None;
/** Focused row per list, so coming back to a list returns to the same line. */
std::map<int, int> focusedRow;
/** The highlight shows only while the buttons are in use; touching the screen hides it. */
bool visible = false;

int focused() {
  const auto it = focusedRow.find(currentList);
  const int row = it == focusedRow.end() ? 0 : it->second;
  return std::max(0, std::min(row, static_cast<int>(rows.size()) - 1));
}

}  // namespace

namespace ButtonFocus {

void clear() {
  rows.clear();
  currentList = None;
}

void begin(const int list) {
  rows.clear();
  currentList = list;
}

void add(const int x, const int y, const int width, const int height) { rows.push_back({x, y, width, height}); }

void draw(const GfxRenderer& renderer) {
  if (visible && !rows.empty()) renderer.invertRect(rows[static_cast<size_t>(focused())]);
}

bool handleInput(const MappedInputManager& input, const GfxRenderer& renderer) {
  if (input.wasTouchActivity()) visible = false;
  if (rows.empty()) return false;

  // Read the physical buttons: MappedInputManager also reports vertical swipes as Up/Down.
  const bool up = gpio.wasPressed(HalGPIO::BTN_UP);
  const bool down = gpio.wasPressed(HalGPIO::BTN_DOWN);
  const bool select = input.wasPressed(MappedInputManager::Button::Confirm);
  if (!up && !down && !select) return false;

  if (!visible) {
    // The first press only shows where the highlight is.
    visible = true;
    focusedRow[currentList] = focused();
    return true;
  }

  const int count = static_cast<int>(rows.size());
  if (up || down) {
    focusedRow[currentList] = (focused() + count + (down ? 1 : -1)) % count;
    return true;
  }

  // Left quarter of the row: clear of the toggles and steppers on the right.
  const auto& row = rows[static_cast<size_t>(focused())];
  const float nx = static_cast<float>(row.x + row.width / 4) / static_cast<float>(renderer.getScreenWidth());
  const float ny = static_cast<float>(row.y + row.height / 2) / static_cast<float>(renderer.getScreenHeight());
  input.restoreTouchTapInScreen(renderer, nx, ny);
  return false;
}

}  // namespace ButtonFocus

#endif
