#pragma once

/**
 * @file TouchCheckActivity.h
 * @brief Recalibrates the Picco's touch controller, then shows which screen strips respond.
 */

#if FREEINK_DEVICE_PICCO

#include <HalGPIO.h>

#include <cstdint>
#include <functional>

#include "activity/Activity.h"

/** Usable with the buttons alone: power recalibrates again, holding Up leaves. */
class TouchCheckActivity final : public Activity {
 public:
  TouchCheckActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, std::function<void()> onClose);

  void onEnter() override;
  void onExit() override;
  void loop() override;
  bool preventAutoSleep() override { return waiting_; }

 private:
  const std::function<void()> onClose_;
  InputManager::TouchRecalibration result_;
  /** Waiting for the glass to be clear before recalibrating. */
  bool waiting_ = true;
  unsigned long waitStartedAt_ = 0;
  unsigned long clearSince_ = 0;
  uint32_t stripsSeen_ = 0;
  uint32_t stripsDrawn_ = 0;

  void startWaiting();
  void recalibrate();
  void logResult();
  void render();
};

#endif
