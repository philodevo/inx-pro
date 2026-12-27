#pragma once

/**
 * @file PowerLog.h
 * @brief Picco battery diagnostics: one line per boot and per deep sleep in /.system/power-log.txt.
 *
 * Comparing the battery voltage at sleep with the voltage at the next boot separates
 * drain while asleep from drain while awake, and the boot lines show how often the
 * device woke and why. TOUCH lines count the touches seen per horizontal screen strip,
 * for diagnosing a dead strip. No-op on other boards.
 */

class HalGPIO;

namespace PowerLog {

/** Records the reset reason, wake source, battery and clock. Call once the SD card is up. */
void boot(HalGPIO& gpio);

/** Records a finished touch recalibration and which strips answered in the test after it (bit 0 = top). */
void touchRecalibrated(HalGPIO& gpio, bool ready, bool baselines, unsigned stripsSeen);

/** Records the battery, awake time and the state that matters for sleep current. */
void sleep(HalGPIO& gpio, const char* activityName);

}  // namespace PowerLog
