#pragma once

#include <Epub.h>
#include <Epub/BookText.h>

#include <memory>
#include <string>
#include <vector>

#include "../Activity.h"

// Looks for a phrase in the whole book, one chapter per loop() so Back or a tap can stop it, then lists what it
// found. Finishes with a TextPositionResult for the chosen match.
class BookSearchActivity final : public Activity {
 public:
  BookSearchActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, std::shared_ptr<Epub> epub,
                     std::string query)
      : Activity("BookSearch", renderer, mappedInput), epub_(std::move(epub)), query_(std::move(query)) {}

  void loop() override;
  void render(RenderLock&&) override {}
  void onEnter() override;
  bool isReaderActivity() const override { return true; }
  bool preventAutoSleep() override { return true; }
  bool skipLoopDelay() override { return !finished_; }

 private:
  void searchNextChapter();
  void showMatches();

  std::shared_ptr<Epub> epub_;
  std::string query_;
  std::vector<BookTextMatch> matches_;
  int nextSpine_ = 0;
  bool finished_ = false;
};
