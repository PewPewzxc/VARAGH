#include "DictionarySelectActivity.h"

#include <HalStorage.h>
#include <I18n.h>
#include <Logging.h>

#include <utility>
#include <vector>

#include "MappedInputManager.h"
#include "network/OnlineDictionary.h"
#include "util/Dictionary.h"
#include "util/DictionaryRegistry.h"

DictionarySelectActivity::DictionarySelectActivity(GfxRenderer& renderer, MappedInputManager& mappedInput,
                                                   std::string bookCachePath, bool /*disableCurrentSelection*/,
                                                   const bool temporarySelection)
    : Activity("DictionarySelect", renderer, mappedInput),
      bookCachePath(std::move(bookCachePath)),
      temporarySelection(temporarySelection) {}

void DictionarySelectActivity::onEnter() {
  Activity::onEnter();
  dictionaryRegistry.discover();
  const auto& entries = dictionaryRegistry.getEntries();
  const std::string globalPath = Dictionary::readConfiguredDictPath();

  std::string globalName = tr(STR_DICT_NONE);
  for (const auto& entry : entries) {
    if (entry.basePath == globalPath) globalName = entry.name;
  }

  // Row 0 = the general dictionary. Its path is empty when saved for a book.
  std::vector<std::string> options{std::string(tr(STR_DICT_USE_GLOBAL)) + " (" + globalName + ")"};
  std::vector<std::string> paths{temporarySelection ? globalPath : std::string()};
  for (const auto& entry : entries) {
    options.push_back(entry.name);
    paths.push_back(entry.basePath);
  }
  if (temporarySelection) {
    options.emplace_back(tr(STR_DICT_ONLINE));
    paths.emplace_back(OnlineDictionary::kSwitchPath);
  }

  std::string current;
  if (temporarySelection) {
    current = Dictionary::readDictPath(bookCachePath.empty() ? nullptr : bookCachePath.c_str());
  } else {
    HalFile f;
    if (Storage.openFileForRead("DSEL", bookCachePath + "/dictionary.bin", f)) {
      char buffer[512];
      const int n = f.read(buffer, sizeof(buffer));
      if (n > 0) current.assign(buffer, n);
    }
  }
  int selected = 0;
  for (size_t i = 0; i < paths.size(); ++i) {
    if (paths[i] == current) selected = static_cast<int>(i);
  }

  optionPopup.show(temporarySelection ? StrId::STR_DICTIONARY : StrId::STR_BOOK_DICTIONARY, options, selected,
                   [this, paths = std::move(paths), selected](const int index) {
                     finishSelection(paths[index], index == selected);
                   });
  requestUpdate();
}

void DictionarySelectActivity::onExit() {
  dictionaryRegistry.clear();
  Activity::onExit();
}

void DictionarySelectActivity::finishSelection(const std::string& path, const bool isCurrent) {
  selectionMade = true;
  ActivityResult result;
  result.isCancelled = isCurrent;
  if (temporarySelection) {
    if (!isCurrent) result = ActivityResult{FilePathResult{path}};
  } else if (!isCurrent) {
    HalFile f;
    if (!Storage.openFileForWrite("DSEL", bookCachePath + "/dictionary.bin", f) ||
        f.write(reinterpret_cast<const uint8_t*>(path.c_str()), path.size()) != path.size()) {
      LOG_ERR("DSEL", "Could not save per-book dictionary");
    }
  }
  setResult(std::move(result));
  finish();
}

void DictionarySelectActivity::loop() {
  optionPopup.handleInput(mappedInput, [this] { requestUpdate(); });
  if (optionPopup.isActive() || selectionMade) return;
  ActivityResult result;
  result.isCancelled = true;
  setResult(std::move(result));
  finish();
}

void DictionarySelectActivity::render(RenderLock&&) { optionPopup.processRender(renderer, mappedInput); }
