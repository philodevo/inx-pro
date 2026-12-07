#pragma once

/**
 * @file AirDropActivity.h
 * @brief Receives files from an iPhone or Mac over AirDrop (experimental).
 *
 * The receiver comes from vendor/esp32drop (ESP32Drop, by way of the CrossPoint
 * Reader port). It speaks Apple Wireless Direct Link on the ESP32-S3 radio, so
 * Wi-Fi and Bluetooth are off while this screen is open. Files go to /AirDrop or
 * to the folder chosen with the Folder button, kept in /.system/airdrop-folder.txt.
 */

#if INX_HAS_AIRDROP

#include <ESP32Drop.h>
#include <SDCardManager.h>
#include <airdrop/core/ad_cpio_stream.h>

#include <functional>
#include <string>
#include <vector>

#include "activity/Activity.h"
#include "activity/page/components/global/Button.h"

class AirDropActivity final : public Activity {
 public:
  AirDropActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, const std::function<void()>& onBack)
      : Activity("AirDrop", renderer, mappedInput), onBack(onBack) {}

  void onEnter() override;
  void onExit() override;
  void loop() override;
  bool preventAutoSleep() override { return true; }
  bool skipLoopDelay() override { return true; }

 private:
  enum class State { Starting, Waiting, Asking, Receiving, Saved, TooLarge, Error };

  /** Decoded-archive limit, including all files and archive metadata. */
  static constexpr uint32_t kReceiveLimit = 30u * 1024u * 1024u;

  const std::function<void()> onBack;
  State state = State::Starting;
  bool radioStarted = false;
  bool receiverStarted = false;
  bool needsRender = false;
  bool stopped = false;
  uint32_t lastChangeAt = 0;  // last state change or received bytes, for the idle timeout
  uint32_t lastRxBytes = 0;
  uint32_t lastStats = 0;
  uint32_t lastProgressDraw = 0;
  uint32_t observedErrors = 0;
  uint32_t observedLimitRejections = 0;
  uint32_t receivedFiles = 0;
  AdStatus stats{};
  char errorDetail[64]{};

  // Storage, touched only from the main task (inside ad_poll()).
  AdCpioStream archive;
  FsFile output;
  bool temporaryOwned = false;
  uint32_t expectedSize = 0;
  uint32_t writtenSize = 0;
  uint32_t maxWriteMs = 0;
  std::string savedPath;
  std::string temporaryPath;

  // Destination folder, chosen on the waiting screen.
  std::string destination;
  std::vector<std::string> folderChoices;
  bool folderPopup = false;
  int folderSelected = 0;
  int folderScroll = 0;

  // Optional log in /AirDrop for diagnosing failed transfers on the device.
  FsFile diagnostics;
  bool diagnosticsFailed = false;
  uint32_t diagnosticBytes = 0;
  uint32_t lastDiagnostic = 0;

  void fail(const char* detail);
  void stop();
  void leave();
  bool answerRequest(bool accept);
  void returnToWaiting();
  /** Runs the button's action; returns true if it left, which deletes this activity. */
  bool primaryAction();
  bool secondaryAction();
  const char* primaryLabel() const;
  const char* secondaryLabel() const;
  ButtonBounds primaryButton() const;
  ButtonBounds secondaryButton() const;
  void render();
  void loadDestination();
  void saveDestination();
  void openFolderPopup();
  void chooseFolder(int index);
  void renderFolderPopup();
  void handleFolderPopupInput();

  static bool receiveStream(void* ctx, AdStreamEvent event, const uint8_t* data, uint32_t len);
  bool beginFile(const char* name, uint32_t len);
  bool writeFile(const uint8_t* data, uint32_t len);
  bool endFile();
  void abortFile();
  void recordDiagnostics(bool force);
};

#endif
