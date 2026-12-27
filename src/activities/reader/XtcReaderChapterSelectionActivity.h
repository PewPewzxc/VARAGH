#pragma once
#include <FreeInkApp.h>
#include <FreeInkUIGfxRenderer.h>
#include <Xtc.h>

#include <array>
#include <atomic>
#include <functional>

#include "activities/Activity.h"
#include "util/ButtonNavigator.h"

// Chapter list of the XTC and TXT readers. Rows are read when they are shown, so a long list needs no memory.
class XtcReaderChapterSelectionActivity final : public Activity {
 public:
  // Fills up to `count` chapters from `first` on and returns how many it could read.
  using ChapterLoader = std::function<size_t(size_t first, xtc::ChapterInfo* out, size_t count)>;

 private:
  using UiApp = freeink::ui::FreeInkApp<20, 4>;

  ChapterLoader loadChapters;
  int chapterCount = 0;
  ButtonNavigator buttonNavigator;
  int selectorIndex = 0;
  freeink::ui::GfxRendererTarget uiTarget;
  UiApp app;
  std::atomic<bool> uiReady{false};
  int visibleRows = 1;
  int topIndex = 0;
  bool initialViewportPending = true;
  static constexpr size_t CHAPTER_WINDOW_SIZE = 20;
  std::array<xtc::ChapterInfo, CHAPTER_WINDOW_SIZE> chapterWindow{};
  std::array<freeink::ui::ListItem, CHAPTER_WINDOW_SIZE> itemWindow{};

  static void chapterScreen(UiApp::ScreenType& screen, void* user);
  static void onRowEvent(const freeink::ui::ActionEvent& event, void* user);
  void buildChapterScreen(UiApp::ScreenType& screen);
  void selectChapter();

 public:
  XtcReaderChapterSelectionActivity(GfxRenderer& renderer, MappedInputManager& mappedInput,
                                    ChapterLoader loadChapters, size_t chapterCount, size_t currentChapter);
  void onEnter() override;
  void onExit() override;
  void loop() override;
  void render(RenderLock&&) override;
  bool isReaderActivity() const override { return true; }
  bool allowPowerAsConfirmInReaderMode() const override { return true; }
};
