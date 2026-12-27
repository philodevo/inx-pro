/**
 * @file PowerLog.cpp
 * @brief Picco battery diagnostics written to /.system/power-log.txt.
 */

#include "system/PowerLog.h"

#if FREEINK_DEVICE_PICCO && !defined(SIMULATOR)

#include <Arduino.h>
#include <BatteryMonitor.h>
#include <FrontlightManager.h>
#include <HalGPIO.h>
#include <PowerManager.h>
#include <SDCardManager.h>
#include <esp_sleep.h>
#include <esp_system.h>

#include <algorithm>
#include <cstdarg>
#include <cstdio>

#include "state/SystemSetting.h"
#include "system/Bluetooth.h"
#include "util/SdIoMutex.h"

extern FrontlightManager frontlight;  // DeviceRuntime.cpp

namespace {
constexpr char kPath[] = "/.system/power-log.txt";
constexpr char kOldPath[] = "/.system/power-log.old.txt";
constexpr uint32_t kMaxBytes = 64u * 1024u;

void append(HalGPIO& gpio, const char* event, const char* format, ...) {
  HalGPIO::DateTime now{};
  const bool haveTime = gpio.readDateTime(now);
  const BatteryMonitor::Status battery = BatteryMonitor().readStatus();

  char details[200];
  va_list args;
  va_start(args, format);
  vsnprintf(details, sizeof(details), format, args);
  va_end(args);

  HalGPIO::DateTime t{};
  if (haveTime) t = now;
  const unsigned mv = battery.millivoltsKnown ? battery.millivolts : 0u;
  const unsigned pct = battery.percentageKnown ? battery.percentage : 0u;
  char line[320];
  const int n = snprintf(line, sizeof(line), "%04u-%02u-%02u %02u:%02u:%02u %s mv=%u pct=%u usb=%d %s\n",
                         static_cast<unsigned>(t.year), static_cast<unsigned>(t.month), static_cast<unsigned>(t.day),
                         static_cast<unsigned>(t.hour), static_cast<unsigned>(t.minute),
                         static_cast<unsigned>(t.second), event, mv, pct, gpio.isUsbConnected() ? 1 : 0, details);
  if (n <= 0) return;

  SdIoMutex::Lock lock;
  if (!SdMan.ready()) return;
  SdMan.ensureDirectoryExists("/.system");
  {
    FsFile existing = SdMan.open(kPath);
    const bool full = existing && existing.size() > kMaxBytes;
    if (existing) existing.close();
    if (full) SdMan.replaceFile(kPath, kOldPath);  // keep one previous log
  }
  FsFile file = SdMan.open(kPath, O_WRONLY | O_CREAT | O_APPEND);
  if (!file) return;
  file.write(reinterpret_cast<const uint8_t*>(line), static_cast<size_t>(std::min(n, int(sizeof(line) - 1))));
  file.close();
}
}  // namespace

namespace PowerLog {

void boot(HalGPIO& gpio) {
  const auto cause = esp_sleep_get_wakeup_cause();
  const unsigned long long ext1 =
      cause == ESP_SLEEP_WAKEUP_EXT1 ? static_cast<unsigned long long>(esp_sleep_get_ext1_wakeup_status()) : 0ULL;
  const auto aborted = freeink::PowerManager::takeAbortedSleepInfo();
  const auto rewakes = static_cast<unsigned>(HalGPIO::takeSliderRewakeCount());
  // prep: bit0 sleep prep ran, bit1 light in standby, bit2 touch acknowledged sleep, bit3 IMU powered down.
  const auto prep = static_cast<unsigned>(HalGPIO::takeLastSleepPrep());
  append(gpio, "BOOT", "reset=%d wake=%d ext1=0x%llx slider=%d aborted_sleep=%d slider_rewakes=%u prep=0x%x",
         static_cast<int>(esp_reset_reason()), static_cast<int>(cause), ext1, gpio.isToggleSwitchOn() ? 1 : 0,
         aborted.aborted ? 1 : 0, rewakes, prep);
  append(gpio, "TOUCH", "start ready=%d contacts=%u", gpio.hasTouch() ? 1 : 0,
         static_cast<unsigned>(gpio.maxTouchContacts()));
}

void touchRecalibrated(HalGPIO& gpio, const bool ready, const bool baselines, const unsigned stripsSeen) {
  append(gpio, "TOUCH", "recalibrated ready=%d baselines=%d strips_seen=0x%05x", ready ? 1 : 0, baselines ? 1 : 0,
         stripsSeen);
}

void sleep(HalGPIO& gpio, const char* activityName) {
  char strips[HalGPIO::TOUCH_STRIPS * 6 + 1] = {};
  int used = 0;
  for (int i = 0; i < HalGPIO::TOUCH_STRIPS; ++i) {
    used += snprintf(strips + used, sizeof(strips) - static_cast<size_t>(used), i ? ",%u" : "%u",
                     static_cast<unsigned>(gpio.touchStripCount(i)));
  }
  append(gpio, "TOUCH", "early=%u strips=%s", static_cast<unsigned>(gpio.earlyTouchCount()), strips);
  append(gpio, "SLEEP", "awake_s=%lu screen=%s toggle=%u slider=%d light=%u bt=%d flick=%u",
         static_cast<unsigned long>(millis() / 1000), activityName ? activityName : "-",
         static_cast<unsigned>(SETTINGS.piccoToggleMode), gpio.isToggleSwitchOn() ? 1 : 0,
         static_cast<unsigned>(frontlight.brightness()), bluetoothEnabled() ? 1 : 0,
         static_cast<unsigned>(SETTINGS.shakePageTurn));
}

}  // namespace PowerLog

#else

namespace PowerLog {
void boot(HalGPIO&) {}
void touchRecalibrated(HalGPIO&, bool, bool, unsigned) {}
void sleep(HalGPIO&, const char*) {}
}  // namespace PowerLog

#endif
