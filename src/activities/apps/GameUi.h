#pragma once

#include <GfxRenderer.h>
#include <HalStorage.h>
#include <I18n.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>

#include "AppArt.h"
#include "GameGlyphs.h"
#include "MappedInputManager.h"
#include "activities/RenderLock.h"
#include "components/TouchHeaderBackButton.h"
#include "components/UITheme.h"
#include "fontIds.h"
#include "util/AtomicFile.h"

// Drawing, touch and storage helpers shared by the built-in apps. The panel is
// one bit deep, so "grey" here is always a pixel pattern.
namespace gameui {

constexpr char kSaveDir[] = "/.crosspoint/games";

// The spacing every app screen shares, so they line up with one another:
// - kHeaderGap between the header and the first thing below it, and between
//   the battery row and a button in the header's corner;
// - kSectionGap between the stacked parts of a screen (board, keys, buttons);
// - kBottomMargin between the lowest control and the foot of the screen.
constexpr int kHeaderGap = 8;
constexpr int kSectionGap = 12;
constexpr int kBottomMargin = 20;
// A button in the header is as tall as the smallest comfortable touch target.
constexpr int kCornerHeight = 40;
constexpr int kBatteryRowBottom = 35;  // the corner button stays clear of the battery above it
// Apps use the same top bar as every other screen; games centre their corner button on it.
constexpr int kTitleOffset = 0;

struct Box {
  int x = 0;
  int y = 0;
  int w = 0;
  int h = 0;

  bool contains(const int px, const int py) const { return px >= x && px < x + w && py >= y && py < y + h; }
  // The same box grown by `margin` on every side, for forgiving touch targets.
  Box grown(const int margin) const { return Box{x - margin, y - margin, w + 2 * margin, h + 2 * margin}; }
};

// Greys out what is already drawn in the box by clearing every other pixel.
inline void fade(const GfxRenderer& renderer, const Box& box) {
  for (int y = box.y; y < box.y + box.h; ++y) {
    for (int x = box.x + ((box.x + y) & 1); x < box.x + box.w; x += 2) renderer.drawPixel(x, y, false);
  }
}

// A light tint of sparse dots that leaves text on top fully legible.
inline void tint(const GfxRenderer& renderer, const Box& box) {
  for (int y = box.y; y < box.y + box.h; ++y) {
    if (y & 1) continue;
    for (int x = box.x; x < box.x + box.w; ++x) {
      if ((x & 3) == ((y & 2) ? 2 : 0)) renderer.drawPixel(x, y, true);
    }
  }
}

// Top of a text line that centres capital letters and digits of the font in
// the box. One reference glyph keeps every label on the same baseline.
inline int centredTextY(const GfxRenderer& renderer, const int fontId, const Box& box) {
  const auto bounds = renderer.getTextVerticalBounds(fontId, "H");
  return box.y + (box.h - (bounds.bottom - bounds.top)) / 2 - bounds.top;
}

inline void centredText(const GfxRenderer& renderer, const int fontId, const Box& box, const char* text,
                        const bool black = true, const EpdFontFamily::Style style = EpdFontFamily::REGULAR) {
  const int x = box.x + (box.w - renderer.getTextWidth(fontId, text, style)) / 2;
  renderer.drawText(fontId, x, centredTextY(renderer, fontId, box), text, black, style);
}

// A bold line in the largest of the UI fonts that fits the box; translations
// can be half as long again as the English they stand for.
inline void fittedText(const GfxRenderer& renderer, const Box& box, const char* text, const bool black = true) {
  int fontId = UI_12_FONT_ID;
  if (renderer.getTextWidth(fontId, text, EpdFontFamily::BOLD) > box.w) fontId = UI_10_FONT_ID;
  if (renderer.getTextWidth(fontId, text, EpdFontFamily::BOLD) > box.w) fontId = SMALL_FONT_ID;
  centredText(renderer, fontId, box, text, black, EpdFontFamily::BOLD);
}

// Black text with a white rim, for labels that sit on a pixel pattern.
inline void rimmedText(const GfxRenderer& renderer, const int fontId, const Box& box, const char* text,
                       const EpdFontFamily::Style style = EpdFontFamily::BOLD) {
  const int x = box.x + (box.w - renderer.getTextWidth(fontId, text, style)) / 2;
  const int y = centredTextY(renderer, fontId, box);
  for (int dy = -2; dy <= 2; ++dy) {
    for (int dx = -2; dx <= 2; ++dx) {
      if (dx != 0 || dy != 0) renderer.drawText(fontId, x + dx, y + dy, text, false, style);
    }
  }
  renderer.drawText(fontId, x, y, text, true, style);
}

// A one-bit bitmap (rows padded to whole bytes, 1 = ink) painted in black or white.
inline void bitsAt(const GfxRenderer& renderer, const uint8_t* data, const int width, const int rows, const int x,
                   const int y, const bool black) {
  const int stride = (width + 7) / 8;
  for (int row = 0; row < rows; ++row) {
    const uint8_t* line = data + row * stride;
    for (int column = 0; column < width; ++column) {
      if (line[column / 8] & (0x80 >> (column % 8))) renderer.drawPixel(x + column, y + row, black);
    }
  }
}

inline void stamp(const GfxRenderer& renderer, const appart::Bitmap& bitmap, const int x, const int y,
                  const bool black = true) {
  bitsAt(renderer, bitmap.bits, bitmap.width, bitmap.height, x, y, black);
}

// A piece that stays readable on any square: its white underlay first, then its ink.
inline void stampOver(const GfxRenderer& renderer, const appart::Bitmap& ink, const appart::Bitmap& underlay,
                      const int x, const int y) {
  stamp(renderer, underlay, x, y, false);
  stamp(renderer, ink, x, y, true);
}

// The large game letters and digits (GameGlyphs.h), which the UI fonts are too
// small for. A glyph is centred in its box by the height of a capital.
inline void glyphAt(const GfxRenderer& renderer, const gameglyphs::Glyph& glyph, const uint8_t* bits, const int rows,
                    const int x, const int y, const bool black) {
  bitsAt(renderer, bits + glyph.offset, glyph.width, rows, x, y, black);
}

enum class Ink : uint8_t {
  Black,   // on a white box
  White,   // on a black box
  Rimmed,  // black with a white rim, on a pixel pattern
};

inline void centredGlyph(const GfxRenderer& renderer, const gameglyphs::Glyph& glyph, const uint8_t* bits,
                         const int rows, const int cap, const Box& box, const Ink ink) {
  const int x = box.x + (box.w - glyph.width) / 2;
  const int y = box.y + (box.h - cap) / 2;
  if (ink == Ink::Rimmed) {
    for (int dy = -2; dy <= 2; dy += 2) {
      for (int dx = -2; dx <= 2; dx += 2) {
        if (dx != 0 || dy != 0) glyphAt(renderer, glyph, bits, rows, x + dx, y + dy, false);
      }
    }
  }
  glyphAt(renderer, glyph, bits, rows, x, y, ink != Ink::White);
}

// letter: 'a'..'z' or 'A'..'Z'.
inline void bigLetter(const GfxRenderer& renderer, const char letter, const Box& box, const Ink ink) {
  const int index = (letter >= 'a' && letter <= 'z') ? letter - 'a' : letter - 'A';
  if (index < 0 || index >= 26) return;
  centredGlyph(renderer, gameglyphs::kLetterGlyphs[index], gameglyphs::kLetterBits, gameglyphs::kLetterRows,
               gameglyphs::kLetterCap, box, ink);
}

// digit: 1..9. Bold for printed clues, regular for the player's own digits.
inline void bigDigit(const GfxRenderer& renderer, const int digit, const bool bold, const Box& box, const Ink ink) {
  if (digit < 1 || digit > 9) return;
  if (bold) {
    centredGlyph(renderer, gameglyphs::kDigitBoldGlyphs[digit - 1], gameglyphs::kDigitBoldBits,
                 gameglyphs::kDigitBoldRows, gameglyphs::kDigitBoldCap, box, ink);
  } else {
    centredGlyph(renderer, gameglyphs::kDigitRegularGlyphs[digit - 1], gameglyphs::kDigitRegularBits,
                 gameglyphs::kDigitRegularRows, gameglyphs::kDigitRegularCap, box, ink);
  }
}

// A label wider than its button (a long translation) is drawn in the small font.
inline void button(const GfxRenderer& renderer, const Box& box, const char* label, const bool filled,
                   const int fontId = UI_10_FONT_ID) {
  if (filled) {
    renderer.fillRoundedRect(box.x, box.y, box.w, box.h, 8, Color::Black);
  } else {
    renderer.drawRoundedRect(box.x, box.y, box.w, box.h, 2, 8, true);
  }
  const bool fits = renderer.getTextWidth(fontId, label, EpdFontFamily::BOLD) <= box.w - 8;
  centredText(renderer, fits ? fontId : SMALL_FONT_ID, box, label, !filled, EpdFontFamily::BOLD);
}

// A button with a picture above its word.
inline void iconButton(const GfxRenderer& renderer, const Box& box, const appart::Bitmap& icon, const char* label,
                       const bool filled) {
  if (filled) {
    renderer.fillRoundedRect(box.x, box.y, box.w, box.h, 10, Color::Black);
  } else {
    renderer.drawRoundedRect(box.x, box.y, box.w, box.h, 2, 10, true);
  }
  constexpr int labelHeight = 30;
  const int iconY = box.y + (box.h - icon.height - labelHeight - 4) / 2;
  stamp(renderer, icon, box.x + (box.w - icon.width) / 2, iconY, !filled);
  fittedText(renderer, {box.x + 3, iconY + icon.height + 4, box.w - 6, labelHeight}, label, !filled);
}

// Diagonal hatching, the dark squares of a printed chess diagram.
inline void hatch(const GfxRenderer& renderer, const Box& box) {
  for (int y = box.y; y < box.y + box.h; ++y) {
    for (int x = box.x + ((4 - ((box.x + y) & 3)) & 3); x < box.x + box.w; x += 4) renderer.drawPixel(x, y, true);
  }
}

inline void disc(const GfxRenderer& renderer, const int cx, const int cy, const int radius, const bool black) {
  for (int dy = -radius; dy <= radius; ++dy) {
    const int half = static_cast<int>(sqrtf(static_cast<float>(radius * radius - dy * dy)));
    renderer.fillRect(cx - half, cy + dy, 2 * half + 1, 1, black);
  }
}

// The 52 x 28 round switch of the shared list rows, for screens that draw themselves.
// right = its right edge, cy = its middle.
inline void pillSwitch(const GfxRenderer& renderer, const int right, const int cy, const bool on) {
  constexpr int width = 52;
  constexpr int height = 28;
  const int x = right - width;
  const int y = cy - height / 2;
  if (on) {
    renderer.fillRoundedRect(x, y, width, height, height / 2, Color::Black);
  } else {
    renderer.drawRoundedRect(x, y, width, height, 2, height / 2, true);
  }
  disc(renderer, on ? right - height / 2 : x + height / 2, cy, 9, !on);
}

inline void ring(const GfxRenderer& renderer, const int cx, const int cy, const int radius, const int thickness,
                 const bool black) {
  const int inner = radius - thickness;
  for (int dy = -radius; dy <= radius; ++dy) {
    const int half = static_cast<int>(sqrtf(static_cast<float>(radius * radius - dy * dy)));
    if (dy <= -inner || dy >= inner) {
      renderer.fillRect(cx - half, cy + dy, 2 * half + 1, 1, black);
      continue;
    }
    const int hole = static_cast<int>(sqrtf(static_cast<float>(inner * inner - dy * dy)));
    renderer.fillRect(cx - half, cy + dy, half - hole, 1, black);
    renderer.fillRect(cx + hole + 1, cy + dy, half - hole, 1, black);
  }
}

// Corner brackets on a board square: the mark of the move just played.
inline void brackets(const GfxRenderer& renderer, const Box& box) {
  constexpr int length = 12;
  constexpr int thick = 3;
  const int right = box.x + box.w;
  const int bottom = box.y + box.h;
  renderer.fillRect(box.x + 2, box.y + 2, length, thick, true);
  renderer.fillRect(box.x + 2, box.y + 2, thick, length, true);
  renderer.fillRect(right - 2 - length, box.y + 2, length, thick, true);
  renderer.fillRect(right - 2 - thick, box.y + 2, thick, length, true);
  renderer.fillRect(box.x + 2, bottom - 2 - thick, length, thick, true);
  renderer.fillRect(box.x + 2, bottom - 2 - length, thick, length, true);
  renderer.fillRect(right - 2 - length, bottom - 2 - thick, length, thick, true);
  renderer.fillRect(right - 2 - thick, bottom - 2 - length, thick, length, true);
}

// One of several options in a panel: filled when it is the one chosen, greyed
// when the row does not apply.
inline void choice(const GfxRenderer& renderer, const Box& box, const char* label, const bool chosen,
                   const bool enabled = true) {
  button(renderer, box, label, chosen && enabled);
  if (!enabled) fade(renderer, box);
}

// A white panel with a frame, laid over whatever is already drawn.
inline void panelFrame(const GfxRenderer& renderer, const Box& box) {
  renderer.fillRoundedRect(box.x - 3, box.y - 3, box.w + 6, box.h + 6, 14, Color::White);
  renderer.drawRoundedRect(box.x, box.y, box.w, box.h, 3, 12, true);
}

// --- the header of an app screen ---------------------------------------------------------------
// Where the back arrow and the title sit inside the touch header.
inline int headerTitleCentreY(const GfxRenderer& renderer, const MappedInputManager& input) {
  const Rect header = TouchHeaderBackButton::headerRect(renderer, input);
  const Rect icon = TouchHeaderBackButton::layout(header).iconRect;
  const int iconBottom = icon.y + (icon.height + TouchHeaderBackButton::ICON_SIZE) / 2;
  const int offset = std::clamp(kTitleOffset, 0, std::max(0, header.y + header.height - iconBottom));
  return icon.y + offset + icon.height / 2;
}

inline int headerBottom(const GfxRenderer& renderer, const MappedInputManager& input) {
  const Rect header = TouchHeaderBackButton::headerRect(renderer, input);
  return header.y + header.height;
}

// Where an app's own content starts and where its lowest control ends.
inline int contentTop(const GfxRenderer& renderer, const MappedInputManager& input) {
  return headerBottom(renderer, input) + kHeaderGap;
}

inline int contentBottom(const GfxRenderer& renderer) { return renderer.getScreenHeight() - kBottomMargin; }

// A button in the top right corner of the header, level with the title and in
// the title's letter size. Its right edge lines up with the battery above it,
// and it keeps kHeaderGap clear of the battery row.
inline Box headerCornerBox(const GfxRenderer& renderer, const MappedInputManager& input, const char* label) {
  const int width = renderer.getTextWidth(UI_12_FONT_ID, label, EpdFontFamily::BOLD) + 48;
  return Box{renderer.getScreenWidth() - StatusBarMetrics::sideInset - width,
             std::max(kBatteryRowBottom, headerTitleCentreY(renderer, input) - kCornerHeight / 2), width, kCornerHeight};
}

inline void cornerButton(const GfxRenderer& renderer, const Box& box, const char* label) {
  button(renderer, box, label, false, UI_12_FONT_ID);
}

// The usual header - back arrow, title, clock and battery - without the rule
// under it. `centred` replaces the title with a line in the middle; `rightEdge`
// is where that line has to stop (the left edge of a corner button).
inline void drawHeader(GfxRenderer& renderer, const MappedInputManager& input, const char* title,
                       const char* centred = nullptr, const int rightEdge = 0) {
  const Rect header = TouchHeaderBackButton::headerRect(renderer, input);
  if (input.hasTouchHardware()) {
    TouchHeaderBackButton::draw(renderer, header, centred ? "" : title, true);
  } else {
    GUI.drawHeader(renderer, header, centred ? "" : title);
  }
  if (centred) {
    const int left = TouchHeaderBackButton::layout(header).titleX;
    const int right = rightEdge > 0 ? rightEdge - 8 : renderer.getScreenWidth() - left;
    const int centreY = headerTitleCentreY(renderer, input);
    const bool fits = renderer.getTextWidth(UI_12_FONT_ID, centred, EpdFontFamily::BOLD) <= right - left;
    centredText(renderer, fits ? UI_12_FONT_ID : UI_10_FONT_ID, {left, centreY - 20, right - left, 40}, centred, true,
                EpdFontFamily::BOLD);
  }
}

// VARAGH: the apps on readers without a touch screen (X4 Classic, X3). Each
// screen lists what can be tapped while it draws; the direction buttons move a
// frame to the nearest of those in that direction and Confirm taps it, so the
// games keep their touch logic. On a touch screen it only passes taps through.
struct ButtonPointer {
  static constexpr uint16_t kMaxTargets = 400;  // a 19x19 Go board and its buttons
  struct Target {
    int16_t x, y, w, h;
  };

  bool enabled = false;
  Target targets[kMaxTargets];
  uint16_t count = 0;
  // Centre of the framed target; kept across redraws, which rebuild the list.
  int focusX = -1;
  int focusY = -1;
  unsigned long confirmDownMs = 0;

  void begin(const MappedInputManager& input) { enabled = !input.hasTouchHardware(); }
  // Call at the start of every render, then add() each tappable box.
  void clear() { count = 0; }
  void add(const Box& b) {
    if (enabled && count < kMaxTargets && b.w > 0 && b.h > 0) {
      targets[count++] = {static_cast<int16_t>(b.x), static_cast<int16_t>(b.y), static_cast<int16_t>(b.w),
                          static_cast<int16_t>(b.h)};
    }
  }
  // Puts the frame on the box (e.g. the cell a game wants to start from).
  void focus(const Box& b) {
    focusX = b.x + b.w / 2;
    focusY = b.y + b.h / 2;
  }
  bool focusedOn(const Box& b) const { return enabled && count > 0 && b.contains(focusX, focusY); }

  // Call at the end of render, before the display update.
  void draw(const GfxRenderer& renderer) {
    if (!enabled || count == 0) return;
    if (focusX < 0) {
      // A new screen starts from its middle, near the board.
      focusX = renderer.getScreenWidth() / 2;
      focusY = renderer.getScreenHeight() / 2;
    }
    const Target& t = targets[nearest(focusX, focusY)];
    focusX = t.x + t.w / 2;
    focusY = t.y + t.h / 2;
    // Inverted lines show on white and on black alike.
    constexpr int k = 4;
    renderer.invertRect(t.x - k, t.y - k, t.w + 2 * k, k);
    renderer.invertRect(t.x - k, t.y + t.h, t.w + 2 * k, k);
    renderer.invertRect(t.x - k, t.y, k, t.h);
    renderer.invertRect(t.x + t.w, t.y, k, t.h);
  }

  // Call once per loop instead of input.wasScreenTapped(x, y). Direction
  // buttons move the frame (sets repaint); Confirm reports a tap at its centre.
  bool tapped(MappedInputManager& input, int& x, int& y, bool& repaint) {
    if (!enabled) return input.wasScreenTapped(x, y);
    RenderLock lock;  // the target list is rebuilt while drawing
    using B = MappedInputManager::Button;
    if (input.wasPressed(B::Confirm)) confirmDownMs = millis();
    int dx = 0;
    int dy = 0;
    if (input.wasReleased(B::Left)) dx = -1;
    if (input.wasReleased(B::Right)) dx = 1;
    if (input.wasReleased(B::Up) || input.wasReleased(B::PageBack)) dy = -1;
    if (input.wasReleased(B::Down) || input.wasReleased(B::PageForward)) dy = 1;
    if ((dx != 0 || dy != 0) && move(dx, dy)) repaint = true;
    if (count == 0 || !input.wasReleased(B::Confirm) || confirmDownMs == 0) return false;
    confirmDownMs = 0;
    x = focusX;
    y = focusY;
    return true;
  }

  // Confirm held this long on the framed box (HoldButton on button readers).
  unsigned long heldOn(const MappedInputManager& input, const Box& b) const {
    if (!focusedOn(b) || confirmDownMs == 0 || !input.isPressed(MappedInputManager::Button::Confirm)) return 0;
    return millis() - confirmDownMs;
  }
  // A completed hold must not also tap the box when Confirm comes up.
  void consumeConfirm() { confirmDownMs = 0; }

 private:
  uint16_t nearest(const int px, const int py) const {
    uint16_t best = 0;
    long bestD = -1;
    for (uint16_t i = 0; i < count; ++i) {
      const long ddx = targets[i].x + targets[i].w / 2 - px;
      const long ddy = targets[i].y + targets[i].h / 2 - py;
      const long d = ddx * ddx + ddy * ddy;
      if (bestD < 0 || d < bestD) {
        bestD = d;
        best = i;
      }
    }
    return best;
  }

  // The nearest target lying in the direction; one off to the side counts
  // as further (twice, squared), so rows and columns are followed, yet the
  // diagonal neighbour on a checkers board beats a square two rows on.
  bool move(const int dx, const int dy) {
    long bestScore = -1;
    int bx = focusX;
    int by = focusY;
    for (uint16_t i = 0; i < count; ++i) {
      const int cx = targets[i].x + targets[i].w / 2;
      const int cy = targets[i].y + targets[i].h / 2;
      const long along = dx != 0 ? static_cast<long>(cx - focusX) * dx : static_cast<long>(cy - focusY) * dy;
      const long across = dx != 0 ? std::labs(cy - focusY) : std::labs(cx - focusX);
      if (along <= 0) continue;
      const long score = along * along + 2 * across * across;
      if (bestScore < 0 || score < bestScore) {
        bestScore = score;
        bx = cx;
        by = cy;
      }
    }
    if (bestScore < 0) return false;
    focusX = bx;
    focusY = by;
    return true;
  }
};

// A button that acts only when it is held: it fills from the left while the
// finger rests on it, in a few steps because the panel repaints slowly.
struct HoldButton {
  static constexpr unsigned long kHoldMs = 1200;
  static constexpr uint8_t kSteps = 4;

  static constexpr unsigned long kHintMs = 2000;

  Box box;
  uint8_t step = 0;  // 0 = not held, kSteps = full
  // A plain tap shows a short note under the button: it needs a hold.
  unsigned long hintUntilMs = 0;

  // Call on every loop. Returns true once, when the hold is complete; sets
  // `repaint` when the fill has to be drawn again.
  // With a ButtonPointer on a button reader, Confirm held on the framed box counts.
  bool update(MappedInputManager& input, bool& repaint, ButtonPointer* pointer = nullptr) {
    int x = 0;
    int y = 0;
    unsigned long heldMs = 0;
    uint8_t now = 0;
    if (pointer && pointer->enabled) {
      heldMs = pointer->heldOn(input, box);
      if (heldMs >= kHoldMs) {
        pointer->consumeConfirm();
        step = 0;
        repaint = true;
        return true;
      }
      now = heldMs >= 100 ? static_cast<uint8_t>(1 + (heldMs - 100) * (kSteps - 1) / (kHoldMs - 100)) : 0;
    } else if (box.w > 0 && input.isScreenTouchTapCandidate(x, y, heldMs) && box.grown(8).contains(x, y)) {
      if (heldMs >= kHoldMs) {
        // The rest of this touch is not a tap on whatever comes next.
        input.suppressCurrentTouchContact();
        step = 0;
        repaint = true;
        return true;
      }
      now = heldMs >= 100 ? static_cast<uint8_t>(1 + (heldMs - 100) * (kSteps - 1) / (kHoldMs - 100)) : 0;
    }
    if (now != step) {
      step = now;
      repaint = true;
    }
    if (box.w > 0 && input.wasScreenTapped(x, y) && box.grown(8).contains(x, y)) {
      hintUntilMs = millis() + kHintMs;
      repaint = true;
    } else if (hintUntilMs != 0 && static_cast<long>(millis() - hintUntilMs) >= 0) {
      hintUntilMs = 0;
      repaint = true;
    }
    return false;
  }

  void draw(const GfxRenderer& renderer, const char* label, const char* hint) const {
    cornerButton(renderer, box, label);
    if (step > 0) renderer.invertRect(box.x + 4, box.y + 4, (box.w - 8) * step / kSteps, box.h - 8);
    if (hintUntilMs == 0) return;
    // The note sits under the button, right edges lined up, over whatever is there.
    const int textW = renderer.getTextWidth(SMALL_FONT_ID, hint);
    const int w = textW + 24;
    const int h = renderer.getLineHeight(SMALL_FONT_ID) + 14;
    const int x = box.x + box.w - w;
    const int y = box.y + box.h + 6;
    renderer.fillRoundedRect(x, y, w, h, 10, Color::White);
    renderer.drawRoundedRect(x, y, w, h, 2, 10, true);
    renderer.drawText(SMALL_FONT_ID, x + 12, y + 7, hint, true);
  }
};

// --- the board games: chess, checkers, Go, tic-tac-toe -----------------------------------------
constexpr int kStripHeight = 30;
constexpr int kToolGap = 8;

enum Opponent : uint8_t { Computer = 0, TwoPlayers = 1 };

// The choices every board game has; saved with each game.
struct Match {
  uint8_t opponent = Computer;
  uint8_t level = 1;  // 0 easy, 1 medium, 2 hard
  uint8_t human = 0;  // the player's side, numbered as in the game itself
};

inline const char* levelName(const int level) {
  return level == 0 ? tr(STR_SUDOKU_EASY) : (level == 1 ? tr(STR_SUDOKU_MEDIUM) : tr(STR_SUDOKU_HARD));
}

// `count` equal boxes side by side in `row`.
inline void splitRow(Box* boxes, const int count, const Box& row, const int gap) {
  const int width = (row.w - (count - 1) * gap) / count;
  for (int i = 0; i < count; ++i) boxes[i] = {row.x + i * (width + gap), row.y, width, row.h};
}

// The line above or below a board: a name in bold, then a detail. Returns the
// text's y, for what a game adds at the right end.
inline int nameStrip(const GfxRenderer& renderer, const Box& board, const int y, const char* name,
                     const char* detail) {
  const int textY = centredTextY(renderer, UI_10_FONT_ID, {board.x, y, board.w, kStripHeight});
  renderer.drawText(UI_10_FONT_ID, board.x, textY, name, true, EpdFontFamily::BOLD);
  renderer.drawText(UI_10_FONT_ID, board.x + renderer.getTextWidth(UI_10_FONT_ID, name, EpdFontFamily::BOLD) + 10,
                    textY, detail);
  return textY;
}

inline int sideStrip(const GfxRenderer& renderer, const Box& board, const int y, const Match& match, const uint8_t side,
                     const char* sideName) {
  if (match.opponent != Computer) return nameStrip(renderer, board, y, sideName, "");
  if (side == match.human) return nameStrip(renderer, board, y, tr(STR_GAME_YOU), sideName);
  return nameStrip(renderer, board, y, tr(STR_GAME_COMPUTER), levelName(match.level));
}

// The New game panel over the board: opponent, level and side, then Cancel and
// Start. A game may have one row of its own (extras), which it draws and reads itself.
struct NewGamePanel {
  enum class Tap : uint8_t { Choice, Cancel, Start };

  uint8_t firstSide = 0;  // the number of the side in the left box
  int levelCount = 3;
  int extraCount = 0;
  bool extrasOnTop = false;  // above the opponents rather than below them

  Box frame;
  Box opponents[2];
  Box extras[3];
  Box levels[3];
  Box sides[2];
  Box foot[2];  // Cancel, Start

  void layout(const Box& board, const int top) {
    constexpr int pad = 18;
    constexpr int titleHeight = 40;
    constexpr int rowHeight = 56;
    constexpr int gap = 12;
    const int rowCount = extraCount > 0 ? 5 : 4;
    frame = {board.x + 6, board.y + top, board.w - 12,
             pad + titleHeight + rowCount * rowHeight + (rowCount - 1) * gap + pad};
    Box row{frame.x + pad, frame.y + pad + titleHeight, frame.w - 2 * pad, rowHeight};
    const auto place = [&](Box* boxes, const int count) {
      if (count == 0) return;
      splitRow(boxes, count, row, gap);
      row.y += rowHeight + gap;
    };
    if (extrasOnTop) place(extras, extraCount);
    place(opponents, 2);
    if (!extrasOnTop) place(extras, extraCount);
    place(levels, levelCount);
    place(sides, 2);
    place(foot, 2);
  }

  Tap tap(Match& draft, const int x, const int y) const {
    const bool computer = draft.opponent == Computer;
    for (int i = 0; i < 2; ++i) {
      if (opponents[i].contains(x, y)) draft.opponent = static_cast<uint8_t>(i);
      if (computer && sides[i].contains(x, y)) draft.human = static_cast<uint8_t>(firstSide + i);
    }
    for (int i = 0; i < levelCount; ++i) {
      if (computer && levels[i].contains(x, y)) draft.level = static_cast<uint8_t>(i);
    }
    if (foot[1].contains(x, y)) return Tap::Start;
    return foot[0].contains(x, y) ? Tap::Cancel : Tap::Choice;
  }

  void draw(const GfxRenderer& renderer, const Match& draft, const char* leftSide, const char* rightSide,
            const bool canCancel) const {
    panelFrame(renderer, frame);
    centredText(renderer, UI_12_FONT_ID, {frame.x, frame.y + 14, frame.w, 36}, tr(STR_GAME_NEW), true,
                EpdFontFamily::BOLD);
    const bool computer = draft.opponent == Computer;
    choice(renderer, opponents[0], tr(STR_GAME_COMPUTER), computer);
    choice(renderer, opponents[1], tr(STR_GAME_TWO_PLAYERS), !computer);
    for (int i = 0; i < levelCount; ++i) choice(renderer, levels[i], levelName(i), draft.level == i, computer);
    choice(renderer, sides[0], leftSide, draft.human == firstSide, computer);
    choice(renderer, sides[1], rightSide, draft.human != firstSide, computer);
    if (canCancel) button(renderer, foot[0], tr(STR_CANCEL), false);
    button(renderer, foot[1], tr(STR_GAME_START), true);
  }

  void addTo(ButtonPointer& pointer, const Match& draft, const bool canCancel) const {
    for (const auto& b : opponents) pointer.add(b);
    for (const auto& b : extras) pointer.add(b);
    if (draft.opponent == Computer) {
      for (const auto& b : levels) pointer.add(b);
      for (const auto& b : sides) pointer.add(b);
    }
    if (canCancel) pointer.add(foot[0]);
    pointer.add(foot[1]);
  }
};

// The clock digits (AppArt.h): '0'..'9' and ':'.
struct DigitSet {
  const appart::Glyph* glyphs;
  const uint8_t* bits;
  int rows;
};

inline int digitIndex(const char c) { return c >= '0' && c <= '9' ? c - '0' : (c == ':' ? 10 : -1); }

inline int digitTextWidth(const DigitSet& set, const char* text, const int gap) {
  int width = 0;
  for (const char* c = text; *c; ++c) {
    const int index = digitIndex(*c);
    if (index >= 0) width += set.glyphs[index].width + gap;
  }
  return width > 0 ? width - gap : 0;
}

// Draws the digits centred on centreX with their tops at y.
inline void digitText(const GfxRenderer& renderer, const DigitSet& set, const char* text, const int centreX,
                      const int y, const int gap, const bool black = true) {
  int x = centreX - digitTextWidth(set, text, gap) / 2;
  for (const char* c = text; *c; ++c) {
    const int index = digitIndex(*c);
    if (index < 0) continue;
    bitsAt(renderer, set.bits + set.glyphs[index].offset, set.glyphs[index].width, set.rows, x, y, black);
    x += set.glyphs[index].width + gap;
  }
}

inline bool readSave(const char* path, uint8_t* out, const size_t size) {
  recoverAtomicFile(path);
  if (!Storage.exists(path)) return false;
  HalFile file;
  if (!Storage.openFileForRead("GAME", path, file)) return false;
  const int got = file.read(out, size);
  file.close();
  return got == static_cast<int>(size);
}

inline bool writeSave(const char* path, const uint8_t* data, const size_t size) {
  Storage.mkdir(kSaveDir);
  return writeFileAtomic("GAME", path, data, size);
}

}  // namespace gameui
