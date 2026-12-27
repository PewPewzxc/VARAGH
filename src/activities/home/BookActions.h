#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "../ActivityResult.h"
#include "FileBrowserActionActivity.h"

class GfxRenderer;
class MappedInputManager;
class Activity;
struct RecentBook;

namespace BookActions {

std::vector<FileBrowserActionActivity::MenuItem> buildBookActionItems(const std::string& fullPath,
                                                                      bool includeRemoveFromRecents);
bool hasClearableBookCache(const std::string& path);
bool canSendNearby(const std::string& path);
void clearFileMetadata(const std::string& fullPath);
bool clearBookCache(const std::string& fullPath);
bool deleteBookStats(const std::string& fullPath);
std::unique_ptr<Activity> createReadingStatsActivity(GfxRenderer& renderer, MappedInputManager& mappedInput,
                                                     const std::string& fullPath, const std::string& title);
// VARAGH: the screen on which a book is given its rating.
std::unique_ptr<Activity> createRatingActivity(GfxRenderer& renderer, MappedInputManager& mappedInput,
                                               const std::string& fullPath, const std::string& title,
                                               const std::string& author = {});
bool resetBookReaderSettings(const std::string& fullPath);
std::vector<std::string> epubRenderModeOptions();
uint8_t epubRenderModeDisplayIndex(uint8_t renderMode);
uint8_t epubRenderModeForDisplayIndex(uint8_t displayIndex);
std::string confirmationHeading(StrId actionLabelId);
bool isBookCompleted(const std::string& fullPath);
bool isBookStatsTrackingEnabled(const std::string& fullPath);
bool toggleBookStatsTracking(const std::string& fullPath, bool& enabled);
bool toggleBookCompleted(const std::string& fullPath, const std::string& displayName, bool& completed);
void drawToast(const GfxRenderer& renderer, const char* msg);

// The screen a book is held on: how it opens a sheet over itself, and what it does when the book changed.
struct MenuHost {
  GfxRenderer& renderer;
  MappedInputManager& input;
  std::function<void(std::unique_ptr<Activity>&&, ActivityResultHandler)> open;
  std::function<void()> changed;
};

// The one hold menu of a book, the same wherever it is held.
void showMenu(const MenuHost& host, const RecentBook& book, bool includeRemoveFromRecents,
              bool ignoreInitialConfirmRelease);
void confirmDelete(const MenuHost& host, const RecentBook& book);
// One entry of that menu.
void perform(const MenuHost& host, const RecentBook& book, FileBrowserAction action);

}  // namespace BookActions
