#include "ConfirmationActivity.h"

#include <I18n.h>

#include "components/UITheme.h"
#include "fontIds.h"

ConfirmationActivity::ConfirmationActivity(GfxRenderer& renderer, MappedInputManager& mappedInput,
                                           const std::string& heading, const std::string& body,
                                           bool ignoreInitialConfirmRelease, bool overrideDisabledReaderTouchscreen,
                                           uint32_t autoCancelMs)
    : Activity("Confirmation", renderer, mappedInput),
      popupTitle(heading.empty() ? body : heading),
      popupText(heading.empty() ? std::string() : body),
      ignoreConfirmRelease(ignoreInitialConfirmRelease),
      overrideDisabledReaderTouchscreen(overrideDisabledReaderTouchscreen),
      autoCancelMs(autoCancelMs) {
}

void ConfirmationActivity::onEnter() {
  Activity::onEnter();
  enteredAtMs = millis();
  if (overrideDisabledReaderTouchscreen) {
    mappedInput.setReaderTouchscreenOverride(true);
  }

  const char* options[] = {I18N.get(StrId::STR_CANCEL), I18N.get(StrId::STR_CONFIRM)};
  confirmPopup.show(
      popupTitle.c_str(), options, 2, 0,
      [this](int idx) {
        ActivityResult res;
        res.isCancelled = (idx != 1);
        setResult(std::move(res));
        finish();
      },
      popupText.empty() ? OptionPopup::Note{} : OptionPopup::Note{nullptr, popupText.c_str()});
  confirmPopup.setPrimaryOptionIndex(1);

  requestUpdate(true);
}

void ConfirmationActivity::onExit() {
  if (overrideDisabledReaderTouchscreen) {
    mappedInput.setReaderTouchscreenOverride(false);
  }
  Activity::onExit();
}

void ConfirmationActivity::render(RenderLock&&) {
  if (confirmPopup.processRender(renderer, mappedInput)) return;
}

void ConfirmationActivity::loop() {
  if (autoCancelMs != 0 && millis() - enteredAtMs >= autoCancelMs) {
    ActivityResult res;
    res.isCancelled = true;
    setResult(std::move(res));
    finish();
    return;
  }

  if (ignoreConfirmRelease) {
    const bool confirmReleased = mappedInput.wasReleased(MappedInputManager::Button::Confirm);
    if (confirmReleased || !mappedInput.isPressed(MappedInputManager::Button::Confirm)) {
      ignoreConfirmRelease = false;
      return;
    }
  }

  if (confirmPopup.handleInput(mappedInput, [this] { requestUpdate(); })) return;

  // Popup dismissed without a selection (Back button or tap outside): cancel.
  ActivityResult res;
  res.isCancelled = true;
  setResult(std::move(res));
  finish();
}
