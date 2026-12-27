#include <gtest/gtest.h>

#include <algorithm>
#include <vector>

#include "EpubReaderMenuModel.h"
#include "FrontlightPanelModel.h"
#include "PendingOverlayResume.h"
#include "components/SliderValue.h"

TEST(ReaderDrawerModel, TabOrderMatchesTouchDesign) {
  EXPECT_EQ(static_cast<uint8_t>(ReaderDrawerTab::Font), 0);
  EXPECT_EQ(static_cast<uint8_t>(ReaderDrawerTab::Layout), 1);
  EXPECT_EQ(static_cast<uint8_t>(ReaderDrawerTab::More), 2);
  EXPECT_EQ(static_cast<uint8_t>(ReaderDrawerTab::Location), 3);
  EXPECT_EQ(static_cast<uint8_t>(ReaderDrawerTab::Settings), 4);
}

TEST(ReaderDrawerModel, ButtonTabsWrapAtBothEnds) {
  EXPECT_EQ(adjacentReaderDrawerTab(ReaderDrawerTab::Settings, true), ReaderDrawerTab::Font);
  EXPECT_EQ(adjacentReaderDrawerTab(ReaderDrawerTab::Font, false), ReaderDrawerTab::Settings);
  EXPECT_EQ(adjacentReaderDrawerTab(ReaderDrawerTab::More, true), ReaderDrawerTab::Location);
}

TEST(ReaderDrawerModel, FailedPreviewRestoresFontWithoutDiscardingOtherEdits) {
  ReaderSettingsDraft draft;
  draft.fontFamily = 2;
  draft.readerFontPointSize = 25;
  draft.sdFontFamilyName[0] = 'X';
  draft.orientation = 3;
  draft.hyphenationEnabled = 1;
  draft.screenMarginHorizontal = 45;
  ReaderSettingsDraft lastGood;
  lastGood.fontFamily = 1;
  lastGood.readerFontPointSize = 18;
  lastGood.orientation = 0;
  lastGood.screenMarginHorizontal = 15;

  restoreReaderDraftFont(draft, lastGood);
  EXPECT_EQ(draft.fontFamily, 1);
  EXPECT_EQ(draft.readerFontPointSize, 18);
  EXPECT_EQ(draft.sdFontFamilyName[0], '\0');
  EXPECT_EQ(draft.orientation, 3);
  EXPECT_EQ(draft.hyphenationEnabled, 1);
  EXPECT_EQ(draft.screenMarginHorizontal, 45);
}

TEST(ReaderDrawerModel, TapSlidersSnapArbitraryValuesToTheNearestFive) {
  EXPECT_EQ(snapSliderTapValue(82, 70, 200, 5), 80);   // Line Spacing
  EXPECT_EQ(snapSliderTapValue(83, 70, 200, 5), 85);   // Line Spacing
  EXPECT_EQ(snapSliderTapValue(8, 5, 150, 5), 10);     // Screen Margin
  EXPECT_EQ(snapSliderTapValue(43, 0, 100, 5), 45);    // Go to %
  EXPECT_EQ(snapSliderTapValue(118, 5, 120, 5), 120);  // Auto Page Turn
  EXPECT_EQ(snapSliderTapValue(43, 0, 100, 1), 43);    // Fixed values stay exact
  EXPECT_EQ(snapSliderTapValue(3, 0, 4, 1), 3);        // Word spacing levels stay numeric and exact
}

TEST(ReaderDrawerModel, DrawerStateRoundTripsWithoutLosingScroll) {
  ReaderDrawerState original;
  original.tab = ReaderDrawerTab::Location;
  original.pane = ReaderDrawerPane::ReaderFont;
  original.selectedIndex = 17;
  original.rootTopIndex = {2, 4, 6, 8, 10};
  original.paneTopIndex = 13;

  const ReaderDrawerState restored = original;
  EXPECT_EQ(restored.tab, ReaderDrawerTab::Location);
  EXPECT_EQ(restored.pane, ReaderDrawerPane::ReaderFont);
  EXPECT_EQ(restored.selectedIndex, 17);
  EXPECT_EQ(restored.rootTopIndex, (std::array<int16_t, READER_DRAWER_TAB_COUNT>{2, 4, 6, 8, 10}));
  EXPECT_EQ(restored.paneTopIndex, 13);
}

TEST(ReaderDrawerModel, ResumeRestoresScrollToTheActiveRootOrPane) {
  ReaderDrawerState root;
  root.tab = ReaderDrawerTab::Settings;
  root.pane = ReaderDrawerPane::Root;
  restoreReaderDrawerScroll(root, 7);
  EXPECT_EQ(root.rootTopIndex[static_cast<size_t>(ReaderDrawerTab::Settings)], 7);
  EXPECT_EQ(root.paneTopIndex, 0);

  ReaderDrawerState pane;
  pane.tab = ReaderDrawerTab::Location;
  pane.pane = ReaderDrawerPane::ReaderFont;
  restoreReaderDrawerScroll(pane, 11);
  EXPECT_EQ(pane.paneTopIndex, 11);
  EXPECT_EQ(pane.rootTopIndex[static_cast<size_t>(ReaderDrawerTab::Location)], 0);
}

using Item = ReaderDrawerCatalogItem;

std::vector<Item> itemsOf(const ReaderDrawerAvailability& available, const ReaderDrawerTab tab) {
  const auto catalog = makeReaderDrawerCatalog(available);
  const auto& rows = catalog[static_cast<size_t>(tab)];
  return {rows.items.begin(), rows.items.begin() + rows.count};
}

TEST(ReaderDrawerModel, RowsFollowTheOrderOfTheSettingsPages) {
  EXPECT_EQ(itemsOf({}, ReaderDrawerTab::Font),
            (std::vector<Item>{Item::ReaderFont, Item::HeaderText, Item::DictionaryFontFamily, Item::DictionaryFontSize,
                               Item::WordSpacing, Item::TextAa, Item::HeaderBook, Item::PublisherPages,
                               Item::EmbeddedStyle, Item::Images, Item::Focus, Item::GuideDots, Item::IndexingMethod}));
  EXPECT_EQ(itemsOf({}, ReaderDrawerTab::Layout),
            (std::vector<Item>{Item::Orientation, Item::Alignment, Item::Hyphenation, Item::ExtraSpacing,
                               Item::ForceIndents, Item::HeaderMargins, Item::MarginVertical, Item::MarginHorizontal}));
}

TEST(ReaderDrawerModel, ConditionalRowsAppearOnlyWhenAvailable) {
  EXPECT_EQ(itemsOf({}, ReaderDrawerTab::More),
            (std::vector<Item>{Item::SelectChapter, Item::FindInBook, Item::GoToPercent, Item::HeaderReading,
                               Item::AutoPageTurn}));
  ReaderDrawerAvailability available;
  available.hasDictionary = available.hasStablePageNumbers = available.hasPreviousPlace = available.hasPicture = true;
  EXPECT_EQ(itemsOf(available, ReaderDrawerTab::More),
            (std::vector<Item>{Item::Lookup, Item::LookupHistory, Item::HeaderGoTo, Item::SelectChapter,
                               Item::FindInBook, Item::GoToPercent, Item::GoToStablePage, Item::PreviousPlace,
                               Item::HeaderReading, Item::ZoomPicture, Item::AutoPageTurn}));
}

// Everything at once must fit the fixed arrays, and no page may start with a heading or end with one.
TEST(ReaderDrawerModel, FullMenuFitsAndHeadingsStandBetweenRows) {
  ReaderDrawerAvailability all;
  all.hasFootnotes = all.hasDictionary = all.hasBookmarks = all.hasClippings = true;
  all.showReadingPaceReset = all.hasStablePageNumbers = all.buttonDevice = true;
  all.hasPreviousPlace = all.hasPicture = true;
  for (const auto& available : {ReaderDrawerAvailability{}, all}) {
    for (size_t tab = 0; tab < READER_DRAWER_TAB_COUNT; ++tab) {
      const auto rows = itemsOf(available, static_cast<ReaderDrawerTab>(tab));
      ASSERT_LE(rows.size(), ReaderDrawerTabCatalog{}.items.size());
      EXPECT_FALSE(isReaderDrawerHeader(rows.front()));
      EXPECT_FALSE(isReaderDrawerHeader(rows.back()));
      for (size_t i = 1; i < rows.size(); ++i) {
        EXPECT_FALSE(isReaderDrawerHeader(rows[i - 1]) && isReaderDrawerHeader(rows[i]));
      }
    }
  }
}

TEST(ReaderDrawerModel, StatsRowsFollowGlobalAndBookTrackingChoices) {
  const auto has = [](const ReaderDrawerAvailability& available, const Item item) {
    const auto rows = itemsOf(available, ReaderDrawerTab::Settings);
    return std::find(rows.begin(), rows.end(), item) != rows.end();
  };
  ReaderDrawerAvailability available;
  available.bookStatsEnabled = false;
  EXPECT_TRUE(has(available, Item::TrackBookStats));
  EXPECT_FALSE(has(available, Item::DeleteStats));
  available.globalStatsEnabled = false;
  EXPECT_FALSE(has(available, Item::TrackBookStats));
  EXPECT_FALSE(has(available, Item::DeleteStats));
}

TEST(ReaderDrawerModel, ButtonDevicesHaveStatsAndTransfersInTheirTabs) {
  ReaderDrawerAvailability available;
  available.buttonDevice = true;
  EXPECT_EQ(itemsOf(available, ReaderDrawerTab::More).back(), Item::ReadingStats);
  EXPECT_EQ(itemsOf(available, ReaderDrawerTab::Location),
            (std::vector<Item>{Item::BookmarkToggle, Item::SaveClipping, Item::HeaderShare, Item::SyncProgress,
                               Item::NearbyPositionSync, Item::SendNearbyBook, Item::Screenshot, Item::DisplayQr}));
}

TEST(ReaderDrawerModel, StepsGoToTheNextRoundValueAndStayInRange) {
  EXPECT_EQ(readerDrawerStepValue(100, 1, 5, 70, 200), 105);
  EXPECT_EQ(readerDrawerStepValue(103, 1, 5, 70, 200), 105);
  EXPECT_EQ(readerDrawerStepValue(103, -1, 5, 70, 200), 100);
  EXPECT_EQ(readerDrawerStepValue(200, 1, 5, 70, 200), 200);
  EXPECT_EQ(readerDrawerStepValue(5, -1, 5, 5, 150), 5);
  EXPECT_EQ(readerDrawerStepValue(0, -1, 1, 0, 4), 0);
}

TEST(ReaderDrawerModel, RowWindowCountsLowHeadingsAndFollowsTheSelection) {
  // Rows of 72, headings of 36 at 1 and 6, 8 px between them.
  const auto height = [](const int i) { return i == 1 || i == 6 ? 36 : 72; };
  const auto window = [&](const int top, const int keep) {
    return readerDrawerRowWindow(13, 316, 8, top, keep, height);
  };
  EXPECT_EQ(window(0, -1).count, 4);
  EXPECT_EQ(window(2, -1).count, 4);
  EXPECT_EQ(window(0, 4).top, 1);
  EXPECT_EQ(window(5, 2).top, 2);
  // The last page is full and shows the last row.
  EXPECT_EQ(window(12, -1).top, 9);
  EXPECT_EQ(window(12, -1).count, 4);
  EXPECT_EQ(readerDrawerRowWindow(0, 316, 8, 3, -1, height).count, 0);
}

TEST(ReaderDrawerModel, ChangeMaskSeparatesPreviewRelayoutAndOrientation) {
  const auto mask =
      ReaderSettingsChangeMask::Preview | ReaderSettingsChangeMask::Relayout | ReaderSettingsChangeMask::Orientation;
  EXPECT_TRUE(hasReaderSettingsChange(mask, ReaderSettingsChangeMask::Preview));
  EXPECT_TRUE(hasReaderSettingsChange(mask, ReaderSettingsChangeMask::Relayout));
  EXPECT_TRUE(hasReaderSettingsChange(mask, ReaderSettingsChangeMask::Orientation));
  EXPECT_FALSE(hasReaderSettingsChange(mask, ReaderSettingsChangeMask::NonLayout));
}

TEST(FrontlightPanelModel, ChoosesCurrentThenLastThenDeviceStats) {
  EXPECT_EQ(chooseFrontlightBookSource(true, true, true), FrontlightBookSource::CurrentBook);
  EXPECT_EQ(chooseFrontlightBookSource(false, false, true), FrontlightBookSource::LastBook);
  EXPECT_EQ(chooseFrontlightBookSource(true, false, true), FrontlightBookSource::LastBook);
  EXPECT_EQ(chooseFrontlightBookSource(false, false, false), FrontlightBookSource::DeviceOnly);
}

TEST(FrontlightPanelModel, ActiveReaderBookRequiresReaderAndExistingBook) {
  EXPECT_TRUE(hasFrontlightActiveReaderBook(true, true));
  EXPECT_FALSE(hasFrontlightActiveReaderBook(false, true));
  EXPECT_FALSE(hasFrontlightActiveReaderBook(true, false));
}

TEST(FrontlightPanelModel, DrawerNeedsTouchAndFrontlight) {
  EXPECT_TRUE(supportsFrontlightDrawer(true, true));
  EXPECT_FALSE(supportsFrontlightDrawer(true, false));
  EXPECT_FALSE(supportsFrontlightDrawer(false, true));
}

TEST(ReaderDrawerModel, AntiAliasingOnlyRunsWhenTheReaderPreviewWasRedrawn) {
  EXPECT_TRUE(shouldRenderReaderDrawerAntiAliasing(true, true, true));
  EXPECT_FALSE(shouldRenderReaderDrawerAntiAliasing(false, true, true));
  EXPECT_FALSE(shouldRenderReaderDrawerAntiAliasing(true, false, true));
  EXPECT_FALSE(shouldRenderReaderDrawerAntiAliasing(true, true, false));
}

TEST(ReaderDrawerModel, TouchModeDoesNotRenderPhysicalButtonFocus) {
  EXPECT_FALSE(isReaderDrawerRowFocused(false, 0, 0));

  EXPECT_TRUE(isReaderDrawerRowFocused(true, 0, 0));
  EXPECT_FALSE(isReaderDrawerRowFocused(true, 0, 1));
}

TEST(ReaderDrawerModel, LandscapeRootHeightReservesFourRealRows) {
  EXPECT_EQ(readerDrawerListHeightForRows(4, 52, 8), 232);
}

TEST(ReaderDrawerModel, TallLandscapeSheetCoversTheKeypadPanes) {
  EXPECT_TRUE(readerDrawerNeedsTallLandscapeSheet(ReaderDrawerPane::Percent));
  EXPECT_TRUE(readerDrawerNeedsTallLandscapeSheet(ReaderDrawerPane::StablePage));
  EXPECT_FALSE(readerDrawerNeedsTallLandscapeSheet(ReaderDrawerPane::Root));
}

TEST(ReaderDrawerModel, DirtyPreviewCanReplaceAStaleExternalBackdrop) {
  EXPECT_FALSE(readerDrawerNeedsExternalBackdrop(true, true, false));
  EXPECT_FALSE(readerDrawerNeedsExternalBackdrop(true, false, true));
  EXPECT_TRUE(readerDrawerNeedsExternalBackdrop(false, true, true));
  EXPECT_TRUE(readerDrawerNeedsExternalBackdrop(true, false, false));
}

TEST(PendingOverlayResume, ConsumptionIsOneShot) {
  PendingOverlayResume stored;
  stored.origin = PendingOverlayOrigin::Reader;
  stored.overlay = PendingOverlayType::FrontlightDrawer;
  stored.selectedIndex = 3;
  stored.bookPath = "/books/test.epub";
  stored.readerOrientation = 0;
  stored.preserveReaderOrientation = true;

  PendingOverlayResume consumed;
  EXPECT_TRUE(consumePendingOverlayResumeOnce(stored, consumed));
  EXPECT_FALSE(stored.valid());
  EXPECT_EQ(consumed.origin, PendingOverlayOrigin::Reader);
  EXPECT_EQ(consumed.overlay, PendingOverlayType::FrontlightDrawer);
  EXPECT_EQ(consumed.selectedIndex, 3);
  EXPECT_EQ(consumed.bookPath, "/books/test.epub");
  EXPECT_EQ(consumed.readerOrientation, 0);
  EXPECT_TRUE(consumed.preserveReaderOrientation);

  PendingOverlayResume second;
  EXPECT_FALSE(consumePendingOverlayResumeOnce(stored, second));
}

TEST(ReaderDrawerModel, SamplePreviewCoversLiveTextSettingsOnly) {
  using Pane = ReaderDrawerPane;
  using Tab = ReaderDrawerTab;
  EXPECT_TRUE(readerDrawerShowsSamplePreview(Pane::ReaderFont, Tab::Font));
  for (const auto tab : {Tab::Font, Tab::Layout}) EXPECT_TRUE(readerDrawerShowsSamplePreview(Pane::Root, tab));
  for (const auto tab : {Tab::More, Tab::Location, Tab::Settings})
    EXPECT_FALSE(readerDrawerShowsSamplePreview(Pane::Root, tab));
  EXPECT_FALSE(readerDrawerShowsSamplePreview(Pane::Percent, Tab::More));
}
