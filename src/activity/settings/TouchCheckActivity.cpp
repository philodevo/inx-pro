/**
 * @file TouchCheckActivity.cpp
 * @brief Definitions for TouchCheckActivity.
 */

#include "TouchCheckActivity.h"

#if FREEINK_DEVICE_PICCO

#include <GfxRenderer.h>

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
/** A stuck phantom touch must not block the recalibration that could clear it. */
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

void TouchCheckActivity::recalibrate() {
  result_ = gpio.recalibrateTouch();
  waiting_ = false;
  stripsSeen_ = 0;
  render();
}

void TouchCheckActivity::logResult() {
  if (!waiting_) PowerLog::touchRecalibrated(gpio, result_.ready, result_.baselines, stripsSeen_);
}

void TouchCheckActivity::loop() {
  if (SubPage::closeInput(renderer, mappedInput, onClose_)) return;

  if (waiting_) {
    const unsigned long now = millis();
    if (mappedInput.isTouchPressed()) clearSince_ = now;
    if (now - clearSince_ >= kClearMs || now - waitStartedAt_ >= kMaxWaitMs) recalibrate();
    return;
  }

  if (mappedInput.wasPressed(MappedInputManager::Button::Confirm)) {
    logResult();
    startWaiting();
    return;
  }

  // Only strips that really reported the finger count; nothing is filled in between them.
  float nx = 0.0f;
  float ny = 0.0f;
  if (mappedInput.isTouchHeldInScreen(renderer, nx, ny) || mappedInput.wasTouchPressedInScreen(renderer, nx, ny)) {
    const int strip = std::clamp(static_cast<int>(ny * HalGPIO::TOUCH_STRIPS), 0, HalGPIO::TOUCH_STRIPS - 1);
    stripsSeen_ |= 1u << strip;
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
    renderer.text.centered(font, middle, "Recalibrating in a few seconds.", true, EpdFontFamily::REGULAR);
  } else {
    const char* status = !result_.ready      ? "The touch controller did not answer."
                         : result_.baselines ? "Recalibrated. Slide a finger slowly down the screen."
                                             : "Restarted. Slide a finger slowly down the screen.";
    renderer.text.centered(smallFont, 80, status, true, EpdFontFamily::REGULAR);
    renderer.text.centered(smallFont, 104, "Bands that stay white did not respond.", true, EpdFontFamily::REGULAR);
    renderer.text.centered(smallFont, 128, "Power: again.  Hold Up: close.", true, EpdFontFamily::REGULAR);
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
