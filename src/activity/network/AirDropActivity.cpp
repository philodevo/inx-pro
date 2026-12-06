/**
 * @file AirDropActivity.cpp
 * @brief Receives files from an iPhone or Mac over AirDrop (experimental).
 *
 * Adapted from the CrossPoint Reader port (crosspoint-reader/crosspoint-reader#4314)
 * for Inx's activities, storage and Picco display. Threading follows that port:
 * the TLS worker hands bounded chunks to the main task through a single-slot
 * mailbox, and ad_poll() (called from loop()) runs every storage callback, so SD
 * access stays on the main task.
 */

#include "AirDropActivity.h"

#if INX_HAS_AIRDROP

#include <Arduino.h>
#include <GfxRenderer.h>
#include <WiFi.h>
#include <esp_heap_caps.h>

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "activity/page/SubPage.h"
#include "system/Bluetooth.h"
#include "system/Fonts.h"
#include "system/LanguageManager.h"
#include "system/MappedInputManager.h"
#include "util/SdIoMutex.h"

namespace {
constexpr char kFolder[] = "/AirDrop";
constexpr char kLogPath[] = "/AirDrop/last-transfer.log";
constexpr uint32_t kIdleTimeoutMs = 10u * 60u * 1000u;  // stop after ten minutes without progress
constexpr uint32_t kProgressRedrawMs = 10000;           // e-ink redraws during a transfer
constexpr uint32_t kDiagnosticMaxBytes = 32768;
constexpr int kMargin = 20;
constexpr int kButtonGap = 16;

const char* tr(const char* text) { return LanguageManager::translateText(text); }

bool contains(const ButtonBounds& bounds, const int x, const int y) {
  return x >= bounds.x && x < bounds.x + bounds.width && y >= bounds.y && y < bounds.y + bounds.height;
}

void logHeap(const char* stage) {
  INX_SERIAL.printf("[AIRDROP] %s internal=%u largest=%u psram=%u\n", stage,
                    static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),
                    static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL)),
                    static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)));
}
}  // namespace

void AirDropActivity::onEnter() {
  Activity::onEnter();
  state = State::Starting;
  render();

  // AWDL needs the whole radio: ordinary Wi-Fi must be fully deinitialized and BLE stopped.
  stopBluetooth();
  WiFi.mode(WIFI_OFF);
  lastChangeAt = millis();
  logHeap("starting");

  bool folderReady;
  {
    SdIoMutex::Lock lock;
    folderReady = SdMan.ensureDirectoryExists(kFolder);
    if (folderReady) diagnosticsFailed = !SdMan.openFileForWrite("AIRDROP", kLogPath, diagnostics);
  }
  if (!folderReady) {
    fail("Cannot create /AirDrop");
    return;
  }
  recordDiagnostics(true);

  // TLS first: its setup needs internal heap that the radio is about to take.
  if (!ad_prepare_tls()) {
    ad_end();
    fail("Could not start TLS");
    return;
  }
  logHeap("tls ready");

  radioStarted = awdl_begin() == ESP_OK;
  if (!radioStarted) {
    // awdl_begin() can leave the Wi-Fi driver half-initialized; a restart is the only clean recovery.
    INX_SERIAL.println("[AIRDROP] radio startup failed; restarting");
    delay(50);
    esp_restart();
    return;
  }
  ad_on_stream(&AirDropActivity::receiveStream, this);
  receiverStarted = ad_begin(kReceiveLimit) == 0;
  if (!receiverStarted) {
    ad_end();
    fail("Could not start the receiver");
    return;
  }
  logHeap("receiver ready");
  ad_stats_read(&stats);
  observedErrors = stats.file_err;
  observedLimitRejections = stats.limit_rejections;
  state = State::Waiting;
  render();
}

void AirDropActivity::fail(const char* detail) {
  INX_SERIAL.printf("[AIRDROP] error: %s\n", detail);
  strlcpy(errorDetail, detail, sizeof(errorDetail));
  state = State::Error;
  needsRender = true;
  render();
}

void AirDropActivity::stop() {
  if (stopped) return;
  stopped = true;
  // A worker that will not stop may still call back into this object; restart instead.
  if (receiverStarted && !ad_end()) {
    INX_SERIAL.println("[AIRDROP] listener did not stop; restarting");
    delay(50);
    esp_restart();
  }
  receiverStarted = false;
  ad_stats_read(&stats);
  recordDiagnostics(true);
  if (radioStarted && awdl_end() != ESP_OK) {
    INX_SERIAL.println("[AIRDROP] radio did not stop; restarting");
    delay(50);
    esp_restart();
  }
  radioStarted = false;
  {
    SdIoMutex::Lock lock;
    if (diagnostics) diagnostics.close();
  }
  abortFile();
  logHeap("stopped");
}

void AirDropActivity::onExit() {
  stop();
  startBluetooth();  // only starts it again if the user has Bluetooth enabled
  Activity::onExit();
}

void AirDropActivity::leave() {
  stop();
  if (onBack) onBack();  // deletes this activity; callers return immediately
}

bool AirDropActivity::answerRequest(const bool accept) {
  if (state != State::Asking || !ad_request_pending()) return false;
  if (!ad_request_answer(accept)) return false;
  if (accept) {
    stats.rx_bytes = 0;
    writtenSize = 0;
    maxWriteMs = 0;
  }
  state = accept ? State::Receiving : State::Waiting;
  lastChangeAt = lastProgressDraw = millis();
  needsRender = true;
  return true;
}

void AirDropActivity::returnToWaiting() {
  if (!receiverStarted) return;
  state = State::Waiting;
  lastChangeAt = millis();
  needsRender = true;
}

const char* AirDropActivity::primaryLabel() const {
  switch (state) {
    case State::Asking:
      return "Accept";
    case State::Saved:
    case State::TooLarge:
      return "OK";
    case State::Error:
      return receiverStarted ? "OK" : "Close";
    case State::Receiving:
      return "Cancel";
    case State::Starting:
    case State::Waiting:
      return "Stop";
  }
  return "Stop";
}

const char* AirDropActivity::secondaryLabel() const {
  if (state == State::Asking) return "Decline";
  if (state == State::Saved || state == State::TooLarge || (state == State::Error && receiverStarted)) return "Stop";
  return nullptr;
}

ButtonBounds AirDropActivity::primaryButton() const {
  const char* label = tr(primaryLabel());
  const int width = Button::width(renderer, label, systemFontId());
  return {renderer.getScreenWidth() - kMargin - width, renderer.getScreenHeight() - kMargin - Button::height, width,
          Button::height};
}

ButtonBounds AirDropActivity::secondaryButton() const {
  const char* raw = secondaryLabel();
  if (!raw) return {0, 0, 0, 0};
  const char* label = tr(raw);
  const int width = Button::width(renderer, label, systemFontId());
  const ButtonBounds primary = primaryButton();
  return {primary.x - kButtonGap - width, primary.y, width, Button::height};
}

bool AirDropActivity::primaryAction() {
  switch (state) {
    case State::Asking:
      answerRequest(true);
      return false;
    case State::Saved:
    case State::TooLarge:
      returnToWaiting();
      return false;
    case State::Error:
      if (receiverStarted) {
        returnToWaiting();
        return false;
      }
      break;
    case State::Receiving:
    case State::Starting:
    case State::Waiting:
      break;
  }
  leave();
  return true;
}

bool AirDropActivity::secondaryAction() {
  if (state == State::Asking) {
    answerRequest(false);
    return false;
  }
  if (!secondaryLabel()) return false;
  leave();
  return true;
}

void AirDropActivity::render() {
  needsRender = false;
  renderer.clearScreen();
  const int contentTop = SubPage::header(renderer, "File Transfer", "AirDrop");
  const int screenWidth = renderer.getScreenWidth();
  const int font = systemFontId();
  const int smallFont = systemFontIdForPointSize(8);
  const int lineHeight = renderer.text.getLineHeight(font);
  const int smallLine = renderer.text.getLineHeight(smallFont);
  const int textWidth = screenWidth - 2 * kMargin;
  int y = contentTop + 40;

  const auto line = [&](const char* text, const bool small = false, const bool translate = true) {
    const int f = small ? smallFont : font;
    const std::string shown =
        translate ? renderer.text.truncate(f, text, textWidth) : renderer.text.truncateUntranslated(f, text, textWidth);
    const int width = renderer.text.getWidth(f, shown.c_str(), EpdFontFamily::REGULAR);
    renderer.text.renderUntranslated(f, (screenWidth - width) / 2, y, shown.c_str(), true);
    y += (small ? smallLine : lineHeight) + 10;
  };

  char buffer[320];
  switch (state) {
    case State::Starting:
      line("Starting AirDrop...");
      break;
    case State::Waiting:
      line("Ready to receive");
      snprintf(buffer, sizeof(buffer), "%s \"%s\"", tr("On your iPhone, share to"), ad_receiver_name());
      line(buffer, false, false);
      y += 10;
      line("Set AirDrop to Everyone for 10 Minutes", true);
      line("Wi-Fi and Bluetooth are off while receiving", true);
      line("Files are saved to /AirDrop", true);
      break;
    case State::Asking: {
      AdAskInfo request;
      line("Incoming AirDrop");
      if (ad_request_info(&request)) {
        line(request.filename, false, false);
        if (request.fileCount > 1) {
          snprintf(buffer, sizeof(buffer), "%s: %lu", tr("Files"), static_cast<unsigned long>(request.fileCount));
          line(buffer, true, false);
        }
        if (request.sizesKnown && request.totalBytes > 0) {
          snprintf(buffer, sizeof(buffer), "%lu KiB", static_cast<unsigned long>((request.totalBytes + 1023) / 1024));
          line(buffer, true, false);
        }
      }
      break;
    }
    case State::Receiving:
      line(stats.upload_pending || stats.rx_bytes ? "Receiving..." : "Waiting for the sender...");
      snprintf(buffer, sizeof(buffer), "%s %lu KiB, %s %lu KiB", tr("Received"),
               static_cast<unsigned long>(stats.rx_bytes / 1024), tr("saved"),
               static_cast<unsigned long>(writtenSize / 1024));
      line(buffer, true, false);
      line("Large books can take several minutes", true);
      break;
    case State::Saved:
      line("Saved");
      line(savedPath, false, false);
      if (receivedFiles > 1) {
        snprintf(buffer, sizeof(buffer), "%s: %lu", tr("Files"), static_cast<unsigned long>(receivedFiles));
        line(buffer, true, false);
      }
      break;
    case State::TooLarge:
      line("Transfer too large");
      line("The limit is 30 MiB", true);
      break;
    case State::Error:
      line("AirDrop failed");
      if (errorDetail[0]) line(errorDetail, true);
      if (stats.file_errmsg[0]) line(stats.file_errmsg, true, false);
      line(diagnosticsFailed ? "No log could be written" : "Details: /AirDrop/last-transfer.log", true);
      break;
  }

  if (state != State::Starting) {
    const ButtonBounds primary = primaryButton();
    Button::render(renderer, primary, tr(primaryLabel()), true, font);
    if (const char* secondary = secondaryLabel()) {
      Button::render(renderer, secondaryButton(), tr(secondary), false, font);
    }
  }
  renderer.displayBuffer(HalDisplay::FAST_REFRESH);
}

bool AirDropActivity::receiveStream(void* ctx, const AdStreamEvent event, const uint8_t* data, const uint32_t len) {
  auto* self = static_cast<AirDropActivity*>(ctx);
  switch (event) {
    case AdStreamEvent::Begin:
      self->abortFile();
      self->receivedFiles = 0;
      self->archive.reset({self,
                           [](void* p, const char* name, uint32_t size) {
                             return static_cast<AirDropActivity*>(p)->beginFile(name, size);
                           },
                           [](void* p, const uint8_t* bytes, uint32_t size) {
                             return static_cast<AirDropActivity*>(p)->writeFile(bytes, size);
                           },
                           [](void* p) { return static_cast<AirDropActivity*>(p)->endFile(); }},
                          kReceiveLimit);
      return true;
    case AdStreamEvent::Data: {
      const bool ok = self->archive.feed(data, len);
      if (!ok && self->archive.tooLarge()) ad_reject_too_large();
      return ok;
    }
    case AdStreamEvent::Finish:
      if (!self->archive.complete()) return false;
      self->state = State::Saved;
      self->needsRender = true;
      return true;
    case AdStreamEvent::Abort:
      self->abortFile();
      if (self->state != State::TooLarge) self->state = State::Error;
      self->needsRender = true;
      return true;
  }
  return false;
}

void AirDropActivity::abortFile() {
  SdIoMutex::Lock lock;
  if (output) output.close();
  if (temporaryOwned) SdMan.remove(temporaryPath);
  temporaryOwned = false;
  temporaryPath[0] = 0;
}

bool AirDropActivity::beginFile(const char* name, const uint32_t len) {
  INX_SERIAL.printf("[AIRDROP] begin file name=%s bytes=%lu\n", name ? name : "", static_cast<unsigned long>(len));
  if (!name || !*name || !strcmp(name, ".") || !strcmp(name, "..")) return false;
  for (const auto* p = reinterpret_cast<const unsigned char*>(name); *p; ++p) {
    if (*p < 32 || *p == '/' || *p == '\\' || *p == ':') return false;
  }
  SdIoMutex::Lock lock;
  if (!SdMan.ensureDirectoryExists(kFolder)) return false;
  snprintf(savedPath, sizeof(savedPath), "%s/%s", kFolder, name);
  // Never overwrite: a duplicate name goes into the first free numbered subfolder.
  unsigned collision = 0;
  while (SdMan.exists(savedPath)) {
    if (++collision > 9999) return false;
    snprintf(temporaryPath, sizeof(temporaryPath), "%s/%u", kFolder, collision);
    if (SdMan.exists(temporaryPath)) {
      snprintf(savedPath, sizeof(savedPath), "%s/%u/%s", kFolder, collision, name);
      continue;
    }
    if (!SdMan.mkdir(temporaryPath)) return false;
    snprintf(savedPath, sizeof(savedPath), "%s/%u/%s", kFolder, collision, name);
  }
  // A short staging name keeps the full filename length available for the final rename.
  unsigned staging = 0;
  do {
    if (++staging > 9999) return false;
    snprintf(temporaryPath, sizeof(temporaryPath), "%s/.incoming-%u.part", kFolder, staging);
  } while (SdMan.exists(temporaryPath));
  temporaryOwned = true;
  if (!SdMan.openFileForWrite("AIRDROP", temporaryPath, output)) return false;
  expectedSize = len;
  writtenSize = 0;
  return true;
}

bool AirDropActivity::writeFile(const uint8_t* data, const uint32_t len) {
  if (!output || len > expectedSize - writtenSize) return false;
  for (uint32_t offset = 0; offset < len;) {
    const size_t chunk = std::min<uint32_t>(4096, len - offset);
    const uint32_t writeStarted = millis();
    size_t saved;
    {
      SdIoMutex::Lock lock;
      saved = output.write(data + offset, chunk);
    }
    maxWriteMs = std::max<uint32_t>(maxWriteMs, millis() - writeStarted);
    if (saved != chunk) return false;
    offset += chunk;
    writtenSize += chunk;
    delay(1);  // let the radio and TLS tasks run between SD writes
  }
  return true;
}

bool AirDropActivity::endFile() {
  if (!output) return false;
  bool ok;
  {
    SdIoMutex::Lock lock;
    output.flush();
    ok = writtenSize == expectedSize && output.size() == expectedSize;
    ok = output.close() && ok;
    if (ok) ok = SdMan.rename(temporaryPath, savedPath);
  }
  if (!ok) {
    abortFile();
    return false;
  }
  temporaryPath[0] = 0;
  temporaryOwned = false;
  receivedFiles++;
  INX_SERIAL.printf("[AIRDROP] saved %s bytes=%lu\n", savedPath, static_cast<unsigned long>(expectedSize));
  return true;
}

void AirDropActivity::recordDiagnostics(const bool force) {
  if (!diagnostics || (!force && millis() - lastDiagnostic < 10000)) return;
  lastDiagnostic = millis();
  AwdlTransportStats radio{};
  if (radioStarted) awdl_transport_stats(&radio);
  char line[320];
  const int n = snprintf(
      line, sizeof(line),
      "%lu state=%u wait=%u upload=%u rx=%lu saved=%lu wire=%lu tcp=%lu tls=%lu fail=%lu/%d disc=%lu ask=%lu "
      "err=%lu q=%lu/%lu lock=%u mask=%04x drop=%lu txq=%u flight=%u ackskip=%lu txdrop=%lu internal=%u "
      "largest=%u sdms=%lu reason=%s\n",
      static_cast<unsigned long>(millis()), static_cast<unsigned>(state), stats.awaiting_upload, stats.upload_pending,
      static_cast<unsigned long>(stats.rx_bytes), static_cast<unsigned long>(writtenSize),
      static_cast<unsigned long>(stats.socket_rx_bytes), static_cast<unsigned long>(stats.tcp_accept),
      static_cast<unsigned long>(stats.tls_ok), static_cast<unsigned long>(stats.tls_failures), stats.last_tls_error,
      static_cast<unsigned long>(stats.discover_ok), static_cast<unsigned long>(stats.ask_ok),
      static_cast<unsigned long>(stats.file_err), static_cast<unsigned long>(stats.query_seen),
      static_cast<unsigned long>(stats.resp_tx), radio.locked, radio.channelMask,
      static_cast<unsigned long>(radio.ringDrops), radio.queued, radio.inflight,
      static_cast<unsigned long>(radio.acksSkipped), static_cast<unsigned long>(radio.txQueueDrops),
      static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),
      static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL)),
      static_cast<unsigned long>(maxWriteMs), stats.file_errmsg);
  if (n <= 0) return;
  size_t bytes = std::min<size_t>(static_cast<size_t>(n), sizeof(line) - 1);
  if (static_cast<size_t>(n) >= sizeof(line)) line[sizeof(line) - 2] = '\n';
  SdIoMutex::Lock lock;
  if (diagnosticBytes + bytes > kDiagnosticMaxBytes) {
    diagnostics.close();
    return;
  }
  if (diagnostics.write(reinterpret_cast<const uint8_t*>(line), bytes) != bytes) {
    diagnosticsFailed = true;
    diagnostics.close();
    return;
  }
  diagnosticBytes += bytes;
  diagnostics.flush();
}

void AirDropActivity::loop() {
  const State before = state;
  if (receiverStarted) {
    ad_poll();  // runs storage callbacks for the TLS worker
    if (ad_request_pending()) {
      state = State::Asking;
    } else if (state == State::Asking) {
      state = State::Waiting;  // the sender cancelled or the request expired
    }
    if (millis() - lastStats > 1000) {
      lastStats = millis();
      ad_stats_read(&stats);
      if (stats.file_err != observedErrors) {
        observedErrors = stats.file_err;
        if (state != State::TooLarge && state != State::Saved) state = State::Error;
      }
      if (stats.limit_rejections != observedLimitRejections) {
        observedLimitRejections = stats.limit_rejections;
        state = State::TooLarge;
      }
      recordDiagnostics(state != before);
      if (state == State::Receiving && millis() - lastProgressDraw >= kProgressRedrawMs) {
        lastProgressDraw = millis();
        needsRender = true;
      }
    }
  }
  if (state != before || (state == State::Receiving && stats.rx_bytes != lastRxBytes)) lastChangeAt = millis();
  lastRxBytes = stats.rx_bytes;
  if (state != before) needsRender = true;

  // Don't keep the radio on (and the device awake) forever on an unattended screen.
  // A pending request expires by itself after 90 seconds, and an active upload is left alone.
  if (state != State::Asking && millis() - lastChangeAt >= kIdleTimeoutMs && !ad_upload_pending()) {
    INX_SERIAL.println("[AIRDROP] idle timeout");
    leave();
    return;
  }

  // Back, the header close button or a swipe up: decline a pending request, otherwise stop.
  if (state == State::Asking && SubPage::closeInput(renderer, mappedInput, [this] { answerRequest(false); })) {
    return;
  }
  if (state != State::Asking) {
    bool closeRequested = false;
    SubPage::closeInput(renderer, mappedInput, [&closeRequested] { closeRequested = true; });
    if (closeRequested) {
      leave();
      return;
    }
  }

  // primaryAction() and secondaryAction() return true once the activity has been deleted.
  if (mappedInput.wasPressed(MappedInputManager::Button::Confirm) && state != State::Starting) {
    if (primaryAction()) return;
  } else if (mappedInput.hasTouch()) {
    float tapNx = 0.0f;
    float tapNy = 0.0f;
    if (mappedInput.wasTouchTapInScreen(renderer, tapNx, tapNy)) {
      const int x = static_cast<int>(tapNx * renderer.getScreenWidth());
      const int y = static_cast<int>(tapNy * renderer.getScreenHeight());
      if (state != State::Starting && contains(primaryButton(), x, y)) {
        if (primaryAction()) return;
      } else if (secondaryLabel() && contains(secondaryButton(), x, y)) {
        if (secondaryAction()) return;
      } else {
        mappedInput.restoreTouchTapInScreen(renderer, tapNx, tapNy);
      }
    }
  }

  if (needsRender) render();
}

#endif
