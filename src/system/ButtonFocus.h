#pragma once

/**
 * @file ButtonFocus.h
 * @brief Button-driven highlight for list screens that otherwise only understand taps.
 *
 * Fork-only (INX_BUTTON_SELECT, Picco). While a page draws itself it registers its
 * tappable rows with begin() and add(). UiPage draws the highlight on the focused row,
 * Up/Down move it, and a select press replays a tap on it, so the screen's own tap code
 * does the work. That tap never goes through the touch panel, so it also reaches rows
 * under a dead strip of glass. Without the flag every call is an empty inline.
 */

class GfxRenderer;
class MappedInputManager;

namespace ButtonFocus {

/** Lists whose focused row is remembered while they are off screen. Settings groups use SettingsGroup + group. */
enum List : int {
  None = 0,
  Device,
  FileTransfer,
  SettingsSystem,
  SettingsReader,
  SettingsPresets,
  PresetActions,
  SettingsGroup = 100
};

#if INX_BUTTON_SELECT
/** Forgets the registered rows; called before a page draws. */
void clear();
/** Starts registering the rows of @p list, replacing any registered so far. */
void begin(int list);
/** Registers one tappable rectangle, in logical screen coordinates. */
void add(int x, int y, int width, int height);
/** Inverts the focused row in the frame being drawn. */
void draw(const GfxRenderer& renderer);
/**
 * Handles Up, Down and select for the registered rows. Returns true when the highlight
 * changed and the page must redraw. On select it leaves a tap on the focused row pending
 * for the caller's normal tap handling and returns false.
 */
bool handleInput(const MappedInputManager& input, const GfxRenderer& renderer);
#else
inline void clear() {}
inline void begin(int) {}
inline void add(int, int, int, int) {}
inline void draw(const GfxRenderer&) {}
inline bool handleInput(const MappedInputManager&, const GfxRenderer&) { return false; }
#endif

}  // namespace ButtonFocus
