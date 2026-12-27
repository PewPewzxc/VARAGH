#pragma once

#include <string>

#include "activities/Activity.h"
#include "components/OptionPopup.h"

// The sheet that picks a dictionary: for the open book (reader menu), or only for the word that is
// being looked up (temporarySelection; also offers the online dictionary).
class DictionarySelectActivity final : public Activity {
 public:
  DictionarySelectActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, std::string bookCachePath,
                           bool disableCurrentSelection = false, bool temporarySelection = false);

  void onEnter() override;
  void onExit() override;
  void loop() override;
  void render(RenderLock&&) override;

 private:
  void finishSelection(const std::string& path, bool isCurrent);

  std::string bookCachePath;
  bool temporarySelection;
  OptionPopup optionPopup;
  bool selectionMade = false;
};
