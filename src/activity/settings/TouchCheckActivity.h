#pragma once

/**
 * @file TouchCheckActivity.h
 * @brief Restarts the Picco's touch controller with the glass clear, then shows which screen strips respond.
 */

#if FREEINK_DEVICE_PICCO

#include <HalGPIO.h>

#include <cstdint>
#include <functional>

#include "activity/Activity.h"

/** Usable with the buttons alone: power restarts it again, holding Up leaves. */
class TouchCheckActivity final : public Activity {
 public:
  TouchCheckActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, std::function<void()> onClose);

  void onEnter() override;
  void onExit() override;
  void loop() override;
  bool preventAutoSleep() override { return waiting_; }

 private:
  const std::function<void()> onClose_;
  bool ready_ = false;
  /** Waiting for the glass to be clear before the restart. */
  bool waiting_ = true;
  unsigned long waitStartedAt_ = 0;
  unsigned long clearSince_ = 0;
  uint32_t stripsSeen_ = 0;
  uint32_t stripsDrawn_ = 0;

  void startWaiting();
  void restartTouch();
  void logResult();
  /** Closes the screen, or restarts the device when touch never answered. */
  void close();
  void render();
};

#endif
