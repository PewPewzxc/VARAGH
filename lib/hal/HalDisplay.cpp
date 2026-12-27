#include <BoardConfig.h>
#include <HalDisplay.h>
#include <HalGPIO.h>

#include <esp_attr.h>
#include <esp_timer.h>
#include <utility>

#include "HalSpiBus.h"

// Global HalDisplay instance
HalDisplay display;

uint32_t HalDisplay::panelTimeUs_ = 0;
uint32_t HalDisplay::refreshCounts_ = 0;

// Kept through deep sleep, so a wake knows whether the sleep screen left gray on the panel.
RTC_DATA_ATTR bool HalDisplay::lastPaintPlain_ = false;

void HalDisplay::countRefresh(const RefreshMode mode) {
  const unsigned shift = mode == FAST_REFRESH ? 0 : mode == HALF_REFRESH ? 8 : 16;
  refreshCounts_ += 1u << shift;
  framePending_ = false;  // every refresh sends the newest framebuffer
}

namespace {
// Adds the duration of one panel call (SPI transfer and/or waveform wait) to
// HalDisplay::panelTimeUs(). Only the render task talks to the panel.
class PanelTimer {
 public:
  explicit PanelTimer(uint32_t& total) : total_(total), startUs_(static_cast<uint32_t>(esp_timer_get_time())) {}
  ~PanelTimer() { total_ += static_cast<uint32_t>(esp_timer_get_time()) - startUs_; }
  PanelTimer(const PanelTimer&) = delete;
  PanelTimer& operator=(const PanelTimer&) = delete;

 private:
  uint32_t& total_;
  uint32_t startUs_;
};
}  // namespace

#define SD_SPI_MISO 7

HalDisplay::HalDisplay() : einkDisplay(EPD_SCLK, EPD_MOSI, EPD_CS, EPD_DC, EPD_RST, EPD_BUSY) {}

HalDisplay::~HalDisplay() {}

void HalDisplay::begin(bool seamless) {
  HalSpiBus::Lock spiLock;

  // Set X3-specific panel mode before initializing.
  if (gpio.deviceIsX3()) {
    einkDisplay.setDisplayX3();
  }

  einkDisplay.begin();
  baseSpiHz_ = einkDisplay.spiClockHz();

  if (seamless) {
    // Defuse the SDK's X3 _x3InitialFullSyncsRemaining counter (no-op on X4)
    // so the first paint isn't promoted to FULL (~770ms). Skips the wakeup-
    // gated requestResync() below for the same reason.
    einkDisplay.skipInitialResync();
    return;
  }
  // Request resync after specific wakeup events to ensure clean display state.
  const auto wakeupReason = gpio.getWakeupReason();
  if (wakeupReason == HalGPIO::WakeupReason::PowerButton || wakeupReason == HalGPIO::WakeupReason::AfterFlash ||
      wakeupReason == HalGPIO::WakeupReason::Other) {
    einkDisplay.requestResync();
  }
}

bool HalDisplay::supportsFastLink() const {
  return BoardConfig::ACTIVE.displayController == BoardConfig::DisplayController::SSD1677 && baseSpiHz_ > 0 &&
         baseSpiHz_ < FAST_LINK_SPI_HZ;
}

bool HalDisplay::fastLinkEnabled() const { return supportsFastLink() && einkDisplay.spiClockHz() >= FAST_LINK_SPI_HZ; }

void HalDisplay::setFastLink(const bool enabled) {
  if (!supportsFastLink()) return;
  HalSpiBus::Lock spiLock;
  einkDisplay.setSpiClockHz(enabled ? FAST_LINK_SPI_HZ : baseSpiHz_);
}

void HalDisplay::setPanelWaitHooks(void (*beginHook)(), void (*endHook)()) {
  einkDisplay.setBusyWaitHooks(beginHook, endHook);
}

void HalDisplay::clearScreen(uint8_t color) const { einkDisplay.clearScreen(color); }

void HalDisplay::drawImage(const uint8_t* imageData, uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                           bool fromProgmem) const {
  einkDisplay.drawImage(imageData, x, y, w, h, fromProgmem);
}

void HalDisplay::drawImageTransparent(const uint8_t* imageData, uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                                      bool fromProgmem) const {
  einkDisplay.drawImageTransparent(imageData, x, y, w, h, fromProgmem);
}

EInkDisplay::RefreshMode convertRefreshMode(HalDisplay::RefreshMode mode) {
  switch (mode) {
    case HalDisplay::FULL_REFRESH:
      return EInkDisplay::FULL_REFRESH;
    case HalDisplay::HALF_REFRESH:
      return EInkDisplay::HALF_REFRESH;
    case HalDisplay::FAST_REFRESH:
    default:
      return EInkDisplay::FAST_REFRESH;
  }
}

void HalDisplay::displayBuffer(HalDisplay::RefreshMode mode, bool turnOffScreen) {
  if (refreshHeld()) return;
  const PanelTimer timer(panelTimeUs_);
  if (fullRefreshNext_) {
    fullRefreshNext_ = false;
    mode = RefreshMode::FULL_REFRESH;
  }
  HalSpiBus::Lock spiLock;

  if (gpio.deviceIsX3() && mode == RefreshMode::HALF_REFRESH) {
    einkDisplay.requestResync(1);
  }

  countRefresh(mode);
  // Only the blocking path clears gray edges without a flash, so the first frame after gray takes it.
  if (deferRefresh_ && mode == RefreshMode::FAST_REFRESH && !turnOffScreen && !grayOnPanel_ &&
      einkDisplay.supportsAsyncRefresh()) {
    if (einkDisplay.refreshBusy()) {
      framePending_ = true;
    } else {
      einkDisplay.displayBufferAsync(EInkDisplay::FAST_REFRESH);
    }
  } else {
    einkDisplay.displayBuffer(convertRefreshMode(mode), turnOffScreen);
    grayOnPanel_ = false;
  }
  lastPaintPlain_ = !einkDisplay.isInverted();
}

void HalDisplay::setInverted(bool inverted) {
  HalSpiBus::Lock spiLock;
  einkDisplay.setInverted(inverted);
}

void HalDisplay::displayBufferAsync(HalDisplay::RefreshMode mode) {
  if (refreshHeld()) return;
  const PanelTimer timer(panelTimeUs_);
  if (fullRefreshNext_) {
    fullRefreshNext_ = false;
    mode = RefreshMode::FULL_REFRESH;
  }
  if (gpio.deviceIsX3() && mode == RefreshMode::HALF_REFRESH) {
    einkDisplay.requestResync(1);
  }

  countRefresh(mode);
  einkDisplay.displayBufferAsyncNoShadow(convertRefreshMode(mode));
}

bool HalDisplay::finishDeferredRefresh() {
  const PanelTimer timer(panelTimeUs_);
  einkDisplay.waitRefreshComplete();
  if (!framePending_) return false;
  framePending_ = false;
  einkDisplay.displayBufferAsync(EInkDisplay::FAST_REFRESH);
  return true;
}

void HalDisplay::waitRefreshComplete() {
  if (finishDeferredRefresh()) finishDeferredRefresh();
}

void HalDisplay::controllerIdle() {
  if (einkDisplay.hasPendingMaintenance()) return;
  einkDisplay.controllerIdle();
}

bool HalDisplay::supportsAsyncRefresh() const { return einkDisplay.supportsAsyncRefresh(); }

HalDisplay::GrayscaleCapabilities HalDisplay::grayscaleCapabilities(GrayscaleMode mode) const {
  return einkDisplay.grayscaleCapabilities(mode);
}

bool HalDisplay::supportsAsyncGrayscaleBase() const { return grayscaleCapabilities().asyncBase; }

bool HalDisplay::displayGrayscaleBase(GrayscaleMode mode, RefreshMode fallback, bool turnOffScreen) {
  if (refreshHeld()) return true;
  const PanelTimer timer(panelTimeUs_);
  HalSpiBus::Lock spiLock;
  if (fullRefreshNext_) {
    fullRefreshNext_ = false;
    fallback = RefreshMode::FULL_REFRESH;
  }
  if (gpio.deviceIsX3() && fallback != FAST_REFRESH) einkDisplay.requestResync(1);
  countGrayscale();
  return einkDisplay.displayGrayscaleBase(mode, convertRefreshMode(fallback), turnOffScreen);
}

void HalDisplay::refreshDisplay(HalDisplay::RefreshMode mode, bool turnOffScreen) {
  if (refreshHeld()) return;
  const PanelTimer timer(panelTimeUs_);
  HalSpiBus::Lock spiLock;

  if (gpio.deviceIsX3() && mode == RefreshMode::HALF_REFRESH) {
    einkDisplay.requestResync(1);
  }

  countRefresh(mode);
  einkDisplay.refreshDisplay(convertRefreshMode(mode), turnOffScreen);
}

bool HalDisplay::isInverted() const { return einkDisplay.isInverted(); }

bool HalDisplay::setReaderRefresh(const bool reading) {
  einkDisplay.setReaderRefresh(reading);
  return std::exchange(readerRefresh_, reading);
}

void HalDisplay::deepSleep() {
  HalSpiBus::Lock spiLock;
  einkDisplay.deepSleep();
}

uint8_t* HalDisplay::getFrameBuffer() const { return einkDisplay.getFrameBuffer(); }

uint8_t* HalDisplay::lendFrameBufferStorage(uint32_t* sizeOut) {
  waitRefreshComplete();
  return einkDisplay.lendBuildStorage(sizeOut);
}

void HalDisplay::returnFrameBufferStorage() { einkDisplay.returnBuildStorage(); }

void HalDisplay::copyGrayscaleBuffers(const uint8_t* lsbBuffer, const uint8_t* msbBuffer) {
  if (refreshHeld()) return;
  const PanelTimer timer(panelTimeUs_);
  einkDisplay.copyGrayscaleBuffers(lsbBuffer, msbBuffer);
}

void HalDisplay::displayGrayscaleBase(RefreshMode fallback, bool turnOffScreen) {
  if (refreshHeld()) return;
  const PanelTimer timer(panelTimeUs_);
  if (fullRefreshNext_) {
    fullRefreshNext_ = false;
    fallback = RefreshMode::FULL_REFRESH;
  }
  // X3: a HALF or FULL fallback means the caller wants a clean base (e.g. the
  // sleep cover, a full-screen swap from arbitrary prior content). Without
  // this, the X3 grayscale base takes its gentle differential happy path and
  // the prior home/reader frame ghosts through the soft aa_pre_bw_mid
  // waveform. Forcing a resync makes displayGrayscaleBase clear first,
  // matching displayBuffer(HALF)/displayBuffer(FULL).
  if (gpio.deviceIsX3() && fallback != RefreshMode::FAST_REFRESH) {
    einkDisplay.requestResync(1);
  }

  countGrayscale();
  einkDisplay.displayGrayscaleBase(convertRefreshMode(fallback), turnOffScreen);
}

void HalDisplay::preconditionGrayscale() {
  const PanelTimer timer(panelTimeUs_);
  einkDisplay.preconditionGrayscale();
}

void HalDisplay::preconditionGrayscale(uint16_t x, uint16_t y, uint16_t w, uint16_t h) {
  const PanelTimer timer(panelTimeUs_);
  einkDisplay.preconditionGrayscale(x, y, w, h);
}

void HalDisplay::copyGrayscaleLsbBuffers(const uint8_t* lsbBuffer) {
  if (refreshHeld()) return;
  const PanelTimer timer(panelTimeUs_);
  einkDisplay.copyGrayscaleLsbBuffers(lsbBuffer);
}

void HalDisplay::copyGrayscaleMsbBuffers(const uint8_t* msbBuffer) {
  if (refreshHeld()) return;
  const PanelTimer timer(panelTimeUs_);
  einkDisplay.copyGrayscaleMsbBuffers(msbBuffer);
}

void HalDisplay::cleanupGrayscaleBuffers(const uint8_t* bwBuffer) {
  if (refreshHeld()) return;
  const PanelTimer timer(panelTimeUs_);
  einkDisplay.cleanupGrayscaleBuffers(bwBuffer);
}

void HalDisplay::displayGrayBuffer(bool turnOffScreen) {
  if (refreshHeld()) return;
  const PanelTimer timer(panelTimeUs_);
  HalSpiBus::Lock spiLock;
  countGrayscale();
  einkDisplay.displayGrayBuffer(turnOffScreen);
}

void HalDisplay::writeGrayscalePlaneStrip(bool lsbPlane, const uint8_t* rows, uint16_t yStart, uint16_t numRows) {
  if (refreshHeld()) return;
  const PanelTimer timer(panelTimeUs_);
  HalSpiBus::Lock spiLock;
  einkDisplay.writeGrayscalePlaneStrip(lsbPlane ? EInkDisplay::GRAY_PLANE_LSB : EInkDisplay::GRAY_PLANE_MSB, rows,
                                       yStart, numRows);
}

bool HalDisplay::shouldSkipImageBlanking() const {
  // CrossInk's extra white-image pass is redundant on UC8179. Its driver
  // always supports async display; the existing query also excludes inverted
  // output, a pending inversion transition, and an uninitialized driver.
  // UC8279 (X4 Pro) has the same non-flashing transition once a grey page has
  // set it up; skipping the blank there saves one ~0.56 s settle pass.
  return (BoardConfig::ACTIVE.displayController == BoardConfig::DisplayController::UC8179 &&
          einkDisplay.supportsAsyncRefresh()) ||
         einkDisplay.canTransitionGrayscaleBase();
}

bool HalDisplay::supportsStripGrayscale() const { return einkDisplay.supportsStripGrayscale(); }

uint16_t HalDisplay::getDisplayWidth() const { return einkDisplay.getDisplayWidth(); }

uint16_t HalDisplay::getDisplayHeight() const { return einkDisplay.getDisplayHeight(); }

uint16_t HalDisplay::getDisplayWidthBytes() const { return einkDisplay.getDisplayWidthBytes(); }

uint32_t HalDisplay::getBufferSize() const { return einkDisplay.getBufferSize(); }
