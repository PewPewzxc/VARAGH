#include "FileBrowserActionActivity.h"

#include <I18n.h>

#include <algorithm>

#include "components/icons/varaghIcons.h"

namespace {
const freeink::Icon* actionIcon(const FileBrowserAction action) {
  switch (action) {
    case FileBrowserAction::Delete:
    case FileBrowserAction::DeleteBookmarks:
    case FileBrowserAction::DeleteClippings:
    case FileBrowserAction::DeleteStats:
      return &icon_v_trash_32;
    case FileBrowserAction::Rename:
      return &icon_v_rename_32;
    case FileBrowserAction::Rate:
      return &icon_v_star_32;
    case FileBrowserAction::PinFavorite:
    case FileBrowserAction::UnpinFavorite:
    case FileBrowserAction::PinBootFavorite:
    case FileBrowserAction::UnpinBootFavorite:
      return &icon_v_picture_32;
    case FileBrowserAction::SetSleepFolder:
    case FileBrowserAction::ClearSleepFolder:
      return &icon_v_folder_32;
    case FileBrowserAction::DeleteCache:
    case FileBrowserAction::ResetReaderSettings:
      return &icon_v_refresh_32;
    case FileBrowserAction::EpubRenderMode:
      return &icon_v_text_size_32;
    case FileBrowserAction::ReadingStats:
    case FileBrowserAction::ToggleBookStatsTracking:
      return &icon_v_stats_32;
    case FileBrowserAction::ToggleCompleted:
      return &icon_v_check_32;
    case FileBrowserAction::RemoveFromRecents:
      return &icon_v_history_32;
    case FileBrowserAction::ViewBookmarks:
      return &icon_v_bookmark_32;
    case FileBrowserAction::ViewClippings:
      return &icon_v_highlight_32;
    case FileBrowserAction::SendNearby:
      return &icon_v_transfer_32;
  }
  return nullptr;
}

// Entries that throw something away end in "…": a question follows.
bool removes(const FileBrowserAction action) {
  return action == FileBrowserAction::Delete || action == FileBrowserAction::DeleteBookmarks ||
         action == FileBrowserAction::DeleteClippings || action == FileBrowserAction::DeleteStats ||
         action == FileBrowserAction::DeleteCache;
}
}  // namespace

FileBrowserActionActivity::FileBrowserActionActivity(GfxRenderer& renderer, MappedInputManager& mappedInput,
                                                     std::string title, std::vector<MenuItem> items,
                                                     const bool ignoreInitialConfirmRelease,
                                                     const bool ignoreOpeningTouchRelease)
    : Activity("FileBrowserAction", renderer, mappedInput),
      title(std::move(title)),
      items(std::move(items)),
      ignoreConfirmRelease(ignoreInitialConfirmRelease),
      ignoreOpeningTouchRelease(ignoreOpeningTouchRelease) {}

void FileBrowserActionActivity::onEnter() {
  Activity::onEnter();
  // Context menus are modal overlays: a tap on the dimmed image/list area
  // should close the menu instead of requiring the Back button.
  optionPopup.setDismissOnOutsideTouchDown(true);
  // List long-presses open this activity while the finger is still down. The
  // image viewer instead opens it after consuming a completed photo tap, so
  // it must accept the first deliberate option tap.
  if (ignoreOpeningTouchRelease) {
    int touchX = 0;
    int touchY = 0;
    ignoreTouchRelease = mappedInput.isScreenTouchHeld(touchX, touchY);
  }
  optionLabels.resize(items.size());
  std::transform(items.begin(), items.end(), optionLabels.begin(), [](const MenuItem& item) {
    std::string label = I18N.get(item.labelId);
    if (!item.valueText.empty()) {
      label += ": ";
      label += item.valueText;
    } else if (item.valueId && *item.valueId != StrId::STR_STATE_ON && *item.valueId != StrId::STR_STATE_OFF) {
      label += ": ";
      label += I18N.get(*item.valueId);
    }
    if (removes(item.action)) label += "\u2026";
    return label;
  });
  optionPopup.show(title.c_str(), optionLabels, 0, [this](const int index) {
    if (index < 0 || index >= static_cast<int>(items.size())) return;
    selectionMade = true;
    setResult(FileBrowserActionResult{static_cast<int>(items[index].action)});
    finish();
  });
  std::vector<const freeink::Icon*> icons(items.size());
  std::transform(items.begin(), items.end(), icons.begin(),
                 [](const MenuItem& item) { return actionIcon(item.action); });
  optionPopup.setActions(std::move(icons));
  std::vector<int8_t> switches(items.size());
  std::transform(items.begin(), items.end(), switches.begin(), [](const MenuItem& item) -> int8_t {
    if (item.valueId == StrId::STR_STATE_ON) return 1;
    return item.valueId == StrId::STR_STATE_OFF ? 0 : -1;
  });
  optionPopup.setSwitches(std::move(switches));
  requestUpdate();
}

void FileBrowserActionActivity::finishCancelled() {
  ActivityResult result;
  result.isCancelled = true;
  setResult(std::move(result));
  finish();
}

void FileBrowserActionActivity::loop() {
  if (ignoreTouchRelease) {
    // The caller may suppress the long-press tap before opening us. Clear that
    // one-shot suppression while consuming the opening contact, so it cannot
    // discard the user's first deliberate option tap.
    int touchX = 0;
    int touchY = 0;
    (void)mappedInput.wasScreenTapped(touchX, touchY);
    if (mappedInput.wasScreenTouchReleased()) {
      ignoreTouchRelease = false;
    }
    return;
  }

  if (ignoreConfirmRelease) {
    const bool confirmReleased = mappedInput.wasReleased(MappedInputManager::Button::Confirm);
    if (confirmReleased || !mappedInput.isPressed(MappedInputManager::Button::Confirm)) {
      ignoreConfirmRelease = false;
      return;
    }
  }

  optionPopup.handleInput(mappedInput, [this] { requestUpdate(); });
  if (!optionPopup.isActive() && !selectionMade) finishCancelled();
}

void FileBrowserActionActivity::render(RenderLock&&) { optionPopup.processRender(renderer, mappedInput); }
