/**
 * @file TouchCheckActivity.cpp
 * @brief Definitions for TouchCheckActivity.
 */

#include "TouchCheckActivity.h"

#if FREEINK_DEVICE_PICCO

#include <GfxRenderer.h>
#include <esp_system.h>

#include <algorithm>
#include <utility>

#include "activity/page/SubPage.h"
#include "system/Fonts.h"
#include "system/LanguageManager.h"
#include "system/MappedInputManager.h"
#include "system/PowerLog.h"

namespace {
/** Time the glass must stay clear, so the finger that opened this screen is well away. */
constexpr unsigned long kClearMs = 3000;
/** A stuck phantom touch must not block the restart that could clear it. */
constexpr unsigned long kMaxWaitMs = 10000;
/** First strip below the title and instructions. */
constexpr int kFirstStrip = 4;
}  // namespace

TouchCheckActivity::TouchCheckActivity(GfxRenderer& renderer, MappedInputManager& mappedInput,
                                       std::function<void()> onClose)
    : Activity("TouchCheck", renderer, mappedInput), onClose_(std::move(onClose)) {}

void TouchCheckActivity::onEnter() {
  Activity::onEnter();
  startWaiting();
}

void TouchCheckActivity::onExit() {
  logResult();
  Activity::onExit();
}

void TouchCheckActivity::startWaiting() {
  waiting_ = true;
  render();
  waitStartedAt_ = clearSince_ = millis();
}

void TouchCheckActivity::restartTouch() {
  ready_ = gpio.restartTouch();
  waiting_ = false;
  stripsSeen_ = 0;
  render();
}

void TouchCheckActivity::logResult() {
  if (!waiting_) PowerLog::touchRestarted(gpio, ready_, stripsSeen_);
}

void TouchCheckActivity::close() {
  if (!waiting_ && stripsSeen_ == 0) {
    // Never leave the user with a touchscreen this screen may have switched off.
    logResult();
    esp_restart();
  }
  onClose_();
}

void TouchCheckActivity::loop() {
  // Only strips that really reported the finger count; nothing is filled in between them.
  float nx = 0.0f;
  float ny = 0.0f;
  if (!waiting_ &&
      (mappedInput.isTouchHeldInScreen(renderer, nx, ny) || mappedInput.wasTouchPressedInScreen(renderer, nx, ny))) {
    const int strip = std::clamp(static_cast<int>(ny * HalGPIO::TOUCH_STRIPS), 0, HalGPIO::TOUCH_STRIPS - 1);
    stripsSeen_ |= 1u << strip;
  }

  if (SubPage::closeInput(renderer, mappedInput, [this] { close(); })) return;

  if (waiting_) {
    const unsigned long now = millis();
    if (mappedInput.isTouchPressed()) clearSince_ = now;
    if (now - clearSince_ >= kClearMs || now - waitStartedAt_ >= kMaxWaitMs) restartTouch();
    return;
  }

  if (mappedInput.wasPressed(MappedInputManager::Button::Confirm)) {
    logResult();
    startWaiting();
    return;
  }

  // Drawing blocks for a refresh, so wait until the finger is up.
  if (stripsSeen_ != stripsDrawn_ && !mappedInput.isTouchPressed()) render();
}

void TouchCheckActivity::render() {
  const int font = systemFontId();
  const int smallFont = systemFontIdForPointSize(8);
  const int width = renderer.getScreenWidth();
  const int height = renderer.getScreenHeight();

  renderer.clearScreen();
  SubPage::header(renderer, "Recalibrate touch");

  if (waiting_) {
    const int middle = height / 2;
    renderer.text.centered(font, middle - 40, "Keep your hands off the screen", true, EpdFontFamily::BOLD);
    renderer.text.centered(font, middle, "Restarting touch in a few seconds.", true, EpdFontFamily::REGULAR);
  } else {
    renderer.text.centered(
        smallFont, 80,
        ready_ ? "Touch restarted. Slide a finger slowly down the screen." : "The touch controller did not answer.",
        true, EpdFontFamily::REGULAR);
    renderer.text.centered(smallFont, 104, "Bands that stay white did not respond.", true, EpdFontFamily::REGULAR);
    renderer.text.centered(
        smallFont, 128,
        stripsSeen_ == 0 ? "Nothing responds? Hold Up: restart the Picco." : "Power: again.  Hold Up: close.", true,
        EpdFontFamily::REGULAR);
    for (int strip = kFirstStrip; strip < HalGPIO::TOUCH_STRIPS; ++strip) {
      const int top = strip * height / HalGPIO::TOUCH_STRIPS;
      const int bottom = (strip + 1) * height / HalGPIO::TOUCH_STRIPS;
      if (stripsSeen_ & (1u << strip)) {
        renderer.rectangle.fill(20, top + 2, width - 40, bottom - top - 4, true);
      } else {
        renderer.rectangle.render(20, top + 2, width - 40, bottom - top - 4, true);
      }
    }
  }
  stripsDrawn_ = stripsSeen_;
  renderer.displayBuffer();
}

#endif
