#include "DeskHome.h"

#include <Bitmap.h>
#include <FreeInkUIGfxRenderer.h>
#include <GfxRenderer.h>
#include <HalStorage.h>
#include <I18n.h>
#include <Icon.h>

#include <algorithm>
#include <cstdio>

#include "CrossPointSettings.h"
#include "RecentBooksStore.h"
#include "activities/apps/ClockFace.h"
#include "components/TouchRegistry.h"
#include "components/UITheme.h"
#include "fontIds.h"
#include "util/CalendarMath.h"

namespace deskhome {
namespace {

constexpr int kSide = 24;
constexpr int kColumns = 3;
constexpr int kGap = 12;

void centred(const GfxRenderer& renderer, const int font, const int x, const int width, const int y, const char* text,
             const EpdFontFamily::Style style = EpdFontFamily::REGULAR) {
  const std::string shown = renderer.truncatedText(font, text, width, style);
  renderer.drawText(font, x + (width - renderer.getTextWidth(font, shown.c_str(), style)) / 2, y, shown.c_str(), true,
                    style);
}

// Clock, date and (if the clock app shows it) the Persian date. Returns the y below them.
int drawClock(GfxRenderer& renderer, const int top) {
  calmath::DateTime time;
  if (!clockface::now(time)) return top;  // no clock on this reader, or never set
  const int width = renderer.getScreenWidth();
  int y = top + clockface::drawBigTime(renderer, top, time) + 14;

  // The date in the chosen calendar; with both, Persian sits under the Gregorian line.
  const bool gregorian = SETTINGS.calendarType != CrossPointSettings::CALENDAR_PERSIAN;
  const calmath::Date persian = calmath::toPersian(time.date);
  const calmath::Date& first = gregorian ? time.date : persian;
  char line[96];
  snprintf(line, sizeof(line), tr(STR_CLOCK_DATE_FORMAT), clockface::weekdayName(calmath::weekday(time.date)),
           static_cast<int>(first.day),
           gregorian ? clockface::monthName(first.month) : clockface::persianMonthName(first.month),
           static_cast<int>(first.year));
  centred(renderer, UI_12_FONT_ID, kSide, width - kSide * 2, y, line);
  y += renderer.getLineHeight(UI_12_FONT_ID) + 2;

  if (SETTINGS.calendarType == CrossPointSettings::CALENDAR_BOTH) {
    snprintf(line, sizeof(line), "%d %s %d", static_cast<int>(persian.day), clockface::persianMonthName(persian.month),
             static_cast<int>(persian.year));
    centred(renderer, UI_10_FONT_ID, kSide, width - kSide * 2, y, line);
    y += renderer.getLineHeight(UI_10_FONT_ID);
  }
  return y + 12;
}

bool drawCover(GfxRenderer& renderer, const Model& model, const int x, const int y, const int width, const int height) {
  if (model.coverPath.empty()) return false;
  HalFile file;
  if (!Storage.openFileForRead("DESK", model.coverPath, file)) return false;
  Bitmap bitmap(file);
  if (bitmap.parseHeaders() != BmpReaderError::Ok) return false;
  const int w = std::min<int>(width, bitmap.getWidth());
  renderer.drawBitmap(bitmap, x, y, w, height);
  renderer.drawRect(x, y, w, height, true);
  return true;
}

void drawBookCard(GfxRenderer& renderer, const Model& model, const Rect& card) {
  renderer.drawRoundedRect(card.x, card.y, card.width, card.height, model.selected == 0 ? 4 : 2, 12, true);
  const int pad = 12;
  if (!model.book) {
    centred(renderer, UI_12_FONT_ID, card.x + pad, card.width - pad * 2, card.y + card.height / 2 - 30,
            tr(STR_NO_OPEN_BOOK), EpdFontFamily::BOLD);
    centred(renderer, UI_10_FONT_ID, card.x + pad, card.width - pad * 2, card.y + card.height / 2 + 6,
            tr(STR_START_READING));
    return;
  }
  TouchRegistry::getInstance().add(card, 0, TouchRegistry::Cover);

  const int coverHeight = card.height - pad * 2;
  const int coverWidth = coverHeight * 2 / 3;
  const int coverX = card.x + pad;
  const int coverY = card.y + pad;
  if (!drawCover(renderer, model, coverX, coverY, coverWidth, coverHeight)) {
    renderer.drawRect(coverX, coverY, coverWidth, coverHeight, 2, true);
    const auto lines = renderer.wrappedText(UI_10_FONT_ID, model.book->title.c_str(), coverWidth - 12, 4,
                                            EpdFontFamily::BOLD);
    int y = coverY + 16;
    for (const auto& line : lines) {
      centred(renderer, UI_10_FONT_ID, coverX + 6, coverWidth - 12, y, line.c_str(), EpdFontFamily::BOLD);
      y += renderer.getLineHeight(UI_10_FONT_ID);
    }
  }

  const int textX = coverX + coverWidth + 16;
  const int textWidth = card.x + card.width - pad - textX;
  int y = coverY + 6;
  for (const auto& line :
       renderer.wrappedText(UI_12_FONT_ID, model.book->title.c_str(), textWidth, 3, EpdFontFamily::BOLD)) {
    renderer.drawText(UI_12_FONT_ID, textX, y, line.c_str(), true, EpdFontFamily::BOLD);
    y += renderer.getLineHeight(UI_12_FONT_ID);
  }
  if (!model.book->author.empty()) {
    const std::string author = renderer.truncatedText(UI_10_FONT_ID, model.book->author.c_str(), textWidth);
    renderer.drawText(UI_10_FONT_ID, textX, y + 4, author.c_str(), true);
  }
  if (model.percent >= 0.0f) {
    const int percent = std::clamp(static_cast<int>(model.percent + 0.5f), 0, 100);
    const int barY = coverY + coverHeight - 40;
    renderer.drawRect(textX, barY, textWidth, 10, true);
    renderer.fillRect(textX, barY, textWidth * percent / 100, 10, true);
    char text[8];
    snprintf(text, sizeof(text), "%d%%", percent);
    renderer.drawText(UI_10_FONT_ID, textX, barY + 16, text, true);
  }
}

void drawTiles(GfxRenderer& renderer, const Model& model, const Rect& area) {
  namespace fui = freeink::ui;
  const int count = static_cast<int>(model.tiles.size());
  if (count == 0) return;
  const int rows = (count + kColumns - 1) / kColumns;
  const int width = (area.width - kGap * (kColumns - 1)) / kColumns;
  const int height = (area.height - kGap * (rows - 1)) / rows;
  const int line = renderer.getLineHeight(UI_10_FONT_ID);
  for (int i = 0; i < count; i++) {
    const Tile& tile = model.tiles[i];
    const Rect box{area.x + (i % kColumns) * (width + kGap), area.y + (i / kColumns) * (height + kGap), width, height};
    TouchRegistry::getInstance().add(box, i, TouchRegistry::Item);
    renderer.drawRoundedRect(box.x, box.y, box.width, box.height, model.selected == i + 1 ? 4 : 1, 12, true);
    const freeink::Icon& icon = *tile.icon;
    const int contentY = box.y + (box.height - icon.h - 8 - line) / 2;
    const fui::BitmapRef bitmap{icon.bits, icon.w, icon.h, fui::BitmapFormat::Mask1, true};
    fui::forEachBitmapPixel(
        fui::Rect{static_cast<int16_t>(box.x + (box.width - icon.w) / 2), static_cast<int16_t>(contentY),
                  static_cast<int16_t>(icon.w), static_cast<int16_t>(icon.h)},
        bitmap, fui::BitmapMode::Center,
        [&renderer](const int16_t px, const int16_t py) { renderer.drawPixel(px, py, true); });
    // A long name (German) is set smaller rather than cut.
    const int font = renderer.getTextWidth(UI_10_FONT_ID, tile.label) <= box.width - 6 ? UI_10_FONT_ID : SMALL_FONT_ID;
    centred(renderer, font, box.x + 3, box.width - 6, contentY + icon.h + 8, tile.label);
  }
}

}  // namespace

void draw(GfxRenderer& renderer, const Model& model, const int top, const int bottom) {
  const int width = renderer.getScreenWidth();
  const int below = drawClock(renderer, top);

  const int rows = (static_cast<int>(model.tiles.size()) + kColumns - 1) / kColumns;
  const int room = bottom - below - kGap;
  // The card keeps its height; the tiles take what is left, up to a comfortable size.
  const int cardHeight = std::min(250, room * 52 / 100);
  const int tileHeight = rows > 0 ? std::min(124, (room - cardHeight - kGap * rows) / rows) : 0;
  const int tilesHeight = rows > 0 ? tileHeight * rows + kGap * (rows - 1) : 0;

  // Without a clock the card and tiles sit in the middle of the screen.
  int y = below;
  if (below == top) y = top + std::max(0, (room - cardHeight - kGap * 2 - tilesHeight) / 2);
  drawBookCard(renderer, model, Rect{kSide, y, width - kSide * 2, cardHeight});
  const int tilesY = std::min(bottom - tilesHeight, y + cardHeight + kGap * 2);
  drawTiles(renderer, model, Rect{kSide, tilesY, width - kSide * 2, tilesHeight});
}

}  // namespace deskhome
