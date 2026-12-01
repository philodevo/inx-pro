#include "PiccoDisplay.h"

#include <BoardConfig.h>
#include <HalGPIO.h>

extern HalGPIO gpio;

namespace {
constexpr unsigned long kDisplayIdlePowerOffMs = 1500;

EInkDisplay::RefreshMode convertRefreshMode(const uint8_t mode) {
  switch (mode) {
    case 0: return EInkDisplay::FULL_REFRESH;
    case 1: return EInkDisplay::HALF_REFRESH;
    default: return EInkDisplay::FAST_REFRESH;
  }
}





bool piccoBusyWaitSlice(const int8_t, const uint8_t) {
  gpio.updateDuringDisplay();
  delay(1);
  return true;
}
}

/** Marks one panel operation for the serviceIdle() power-off handshake (see PiccoDisplay.h). */
class PanelOp {
 public:
  explicit PanelOp(const PiccoDisplay& owner) : owner_(owner) {
    owner_.panelOps_.fetch_add(1);
    while (owner_.poweringOff_.load()) delay(1);
  }
  ~PanelOp() { owner_.panelOps_.fetch_sub(1); }
  PanelOp(const PanelOp&) = delete;
  PanelOp& operator=(const PanelOp&) = delete;

 private:
  const PiccoDisplay& owner_;
};

PiccoDisplay::PiccoDisplay()
    : display(BoardConfig::ACTIVE.display.sclk, BoardConfig::ACTIVE.display.mosi, BoardConfig::ACTIVE.display.cs,
              BoardConfig::ACTIVE.display.dc, BoardConfig::ACTIVE.display.rst, BoardConfig::ACTIVE.display.busy),
      windowedGray(display) {}

void PiccoDisplay::begin() {



  display.setBusyWaitSliceHook(piccoBusyWaitSlice);
  display.begin();

  // Replace only Picco's selected SSD2677 instance with the project-local
  // copy of the known-good driver. The vendored driver remains untouched.
  windowedGray.installDriver(copiedDriver);



  display.requestResync();
  INX_SERIAL.printf("[PICCO][DISPLAY] controller=%s variant=%u\n", display.getControllerName() ? display.getControllerName() : "UNKNOWN",
                    BoardConfig::ACTIVE.displayControllerVariant);
}

void PiccoDisplay::clearScreen(const uint8_t color) const {
  display.clearScreen(color);
  writeBufferDirty_ = true;
}

void PiccoDisplay::drawImage(const uint8_t* imageData, const uint16_t x, const uint16_t y, const uint16_t w,
                             const uint16_t h, const bool fromProgmem) const {
  display.drawImage(imageData, x, y, w, h, fromProgmem);
  writeBufferDirty_ = true;
}

void PiccoDisplay::displayBuffer(const RefreshMode mode) {
  const PanelOp op(*this);
  deferredDisplay_ = false;
  display.displayBuffer(convertRefreshMode(mode));
  lastDisplayMs_ = millis();
  writeBufferDirty_ = false;
}

void PiccoDisplay::manualRefresh() {
  const PanelOp op(*this);



  deferredDisplay_ = false;
  display.syncWriteBufferFromActive();
  writeBufferDirty_ = false;
  display.displayBuffer(EInkDisplay::HALF_REFRESH);
  lastDisplayMs_ = millis();
  writeBufferDirty_ = false;
}

void PiccoDisplay::displayWindow(const uint16_t x, const uint16_t y, const uint16_t w, const uint16_t h) {
  const PanelOp op(*this);
  deferredDisplay_ = false;
  display.displayWindow(x, y, w, h);
}

void PiccoDisplay::displayBufferAsync(const RefreshMode mode) {
  const PanelOp op(*this);
  if (display.isRefreshPending()) {
    deferredDisplay_ = true;
    deferredDisplayMode_ = mode;
    INX_SERIAL.printf("[%lu] [PICCO][DISPLAY-TIMING] async-coalesced mode=%d\n", millis(), static_cast<int>(mode));
    return;
  }
  const unsigned long requestedAt = millis();
  display.displayBufferAsync(convertRefreshMode(mode));
  const unsigned long submittedAt = millis();
  lastDisplayMs_ = submittedAt;
  asyncRefreshStartedAt_ = submittedAt;
  writeBufferDirty_ = false;
  INX_SERIAL.printf("[%lu] [PICCO][DISPLAY-TIMING] async-submit mode=%d pending=%d prior-wait=%lu ms\n", submittedAt,
                    static_cast<int>(mode), display.isRefreshPending() ? 1 : 0,
                    static_cast<unsigned long>(submittedAt - requestedAt));
}

void PiccoDisplay::serviceIdle() {
  if (display.isRefreshPending()) {
    const unsigned long age = millis() - asyncRefreshStartedAt_;
    if (age >= 30 && !display.refreshBusy()) {
      const unsigned long finishStartedAt = millis();
      display.waitRefreshComplete();
      INX_SERIAL.printf("[%lu] [PICCO][DISPLAY-TIMING] async-complete age=%lu ms finish=%lu ms total=%lu ms\n", millis(),
                        age, static_cast<unsigned long>(millis() - finishStartedAt),
                        static_cast<unsigned long>(millis() - asyncRefreshStartedAt_));
      if (deferredDisplay_) {
        const RefreshMode mode = deferredDisplayMode_;
        deferredDisplay_ = false;
        const unsigned long requestedAt = millis();
        display.displayBufferAsync(convertRefreshMode(mode));
        const unsigned long submittedAt = millis();
        lastDisplayMs_ = submittedAt;
        asyncRefreshStartedAt_ = submittedAt;
        INX_SERIAL.printf("[%lu] [PICCO][DISPLAY-TIMING] async-submit-coalesced mode=%d pending=%d prior-wait=%lu ms\n",
                          submittedAt, static_cast<int>(mode), display.isRefreshPending() ? 1 : 0,
                          static_cast<unsigned long>(submittedAt - requestedAt));
      }
    } else {
      return;
    }
  }
  if (lastDisplayMs_ == 0 || millis() - lastDisplayMs_ < kDisplayIdlePowerOffMs) return;
  // Claim the power-off, then back off if any panel operation (possibly on another
  // task) is under way: it refreshes the panel and restarts the idle timer anyway.
  poweringOff_.store(true);
  if (panelOps_.load() > 0) {
    poweringOff_.store(false);
    return;
  }
  display.powerOffBetweenFrames();
  lastDisplayMs_ = millis();
  poweringOff_.store(false);
}

bool PiccoDisplay::refreshBusy() { return display.refreshBusy(); }

void PiccoDisplay::refreshDisplay(const RefreshMode mode, const bool turnOffScreen) {
  const PanelOp op(*this);
  deferredDisplay_ = false;
  display.refreshDisplay(convertRefreshMode(mode), turnOffScreen);
  lastDisplayMs_ = millis();
}

void PiccoDisplay::syncWriteBufferFromActive() const {
  const PanelOp op(*this);
  const_cast<PiccoDisplay*>(this)->deferredDisplay_ = false;
  const_cast<EInkDisplay&>(display).waitRefreshComplete();
  display.syncWriteBufferFromActive();
  writeBufferDirty_ = false;
}

void PiccoDisplay::deepSleep() {
  const PanelOp op(*this);
  display.deepSleep();
}

uint8_t* PiccoDisplay::getFrameBuffer() const { return display.getFrameBuffer(); }

void PiccoDisplay::copyGrayscaleBuffers(const uint8_t* lsbBuffer, const uint8_t* msbBuffer) {
  const PanelOp op(*this);
  display.copyGrayscaleBuffers(lsbBuffer, msbBuffer);
}

void PiccoDisplay::copyGrayscaleLsbBuffers(const uint8_t* lsbBuffer) {
  const PanelOp op(*this);
  if (windowedGray.isArmed()) windowedGray.copyLsb(lsbBuffer);
  else display.copyGrayscaleLsbBuffers(lsbBuffer);
}

void PiccoDisplay::copyGrayscaleMsbBuffers(const uint8_t* msbBuffer) {
  const PanelOp op(*this);
  if (windowedGray.isArmed()) windowedGray.copyMsb(msbBuffer);
  else display.copyGrayscaleMsbBuffers(msbBuffer);
}

void PiccoDisplay::cleanupGrayscaleBuffers(const uint8_t* bwBuffer) {
  const PanelOp op(*this);
  display.cleanupGrayscaleBuffers(bwBuffer);
  if (windowedGray.takeCompletedWindow()) {
    windowedGray.syncDualBufferBaseline();
    writeBufferDirty_ = false;
  }
}

void PiccoDisplay::displayGrayBuffer(const bool quality) {
  const PanelOp op(*this);



  deferredDisplay_ = false;
  display.displayGrayBuffer(false, nullptr, quality);
  lastDisplayMs_ = millis();
}

void PiccoDisplay::displayGrayBufferFastQuality() {
  const PanelOp op(*this);
  deferredDisplay_ = false;
  display.displayGrayBuffer(false, nullptr, true);
  lastDisplayMs_ = millis();
}

void PiccoDisplay::displayGrayBufferWindow(const uint16_t x, const uint16_t y, const uint16_t w, const uint16_t h,
                                           const bool quality, const bool fastQuality) {
  const PanelOp op(*this);
  deferredDisplay_ = false;
  if (!quality || !windowedGray.displayWindow(x, y, w, h, fastQuality)) display.displayGrayBuffer(false, nullptr, quality);
  lastDisplayMs_ = millis();
}

bool PiccoDisplay::supportsWindowedGray() const { return windowedGray.supports(); }

void PiccoDisplay::displayGrayscaleBase(const RefreshMode mode, const bool turnOffScreen) {
  const PanelOp op(*this);
  deferredDisplay_ = false;
  display.displayGrayscaleBase(convertRefreshMode(mode), turnOffScreen);
  lastDisplayMs_ = millis();
}

void PiccoDisplay::prepareQualityGrayscale() {
  const PanelOp op(*this);
  const unsigned long startedAt = millis();
  unsigned long bwCommitMs = 0;

  deferredDisplay_ = false;





  if (writeBufferDirty_) {
    INX_SERIAL.printf("[PICCO][BUFFER] commit prepared B/W page before HQ\n");
    displayBuffer(EInkDisplay::FAST_REFRESH);
    writeBufferDirty_ = false;
    bwCommitMs = millis() - startedAt;
  }






  syncWriteBufferFromActive();
  writeBufferDirty_ = false;




  display.displayGrayscaleBase(freeink::GrayscaleMode::Absolute, EInkDisplay::HALF_REFRESH, false);
  lastDisplayMs_ = millis();
  const unsigned long grayscaleBaseMs = millis() - startedAt - bwCommitMs;
  INX_SERIAL.printf("[PICCO][HQ-TIMING] prepare bw_commit=%lu ms grayscale_base=%lu ms total=%lu ms\n", bwCommitMs,
                    grayscaleBaseMs, millis() - startedAt);
}

void PiccoDisplay::prepareGrayscaleWindow(const uint16_t x, const uint16_t y, const uint16_t w, const uint16_t h) {
  const PanelOp op(*this);
  prepareQualityGrayscale();
  windowedGray.prepare(x, y, w, h);
}

uint16_t PiccoDisplay::getDisplayWidth() const { return display.getDisplayWidth(); }
uint16_t PiccoDisplay::getDisplayHeight() const { return display.getDisplayHeight(); }
uint16_t PiccoDisplay::getDisplayWidthBytes() const { return display.getDisplayWidthBytes(); }
uint32_t PiccoDisplay::getBufferSize() const { return display.getBufferSize(); }
