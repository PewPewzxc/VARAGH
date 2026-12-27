#pragma once

#include <string>
#include <vector>

class GfxRenderer;
struct RecentBook;
namespace freeink {
struct Icon;
}

// The Desk Home: a big clock and date, the book being read, and six tiles the reader's owner chooses.
namespace deskhome {

struct Tile {
  const char* label;
  const freeink::Icon* icon;
};

struct Model {
  const RecentBook* book = nullptr;  // none: the card says so
  std::string coverPath;             // thumbnail on the card, "" if none
  int coverHeight = 0;
  float percent = -1.0f;
  std::vector<Tile> tiles;
  int selected = -1;  // 0 = book, 1.. = tiles; -1 = nothing framed (touch)
};

// Draws between `top` and `bottom` and registers the touch areas: the book as Cover 0, tiles as Item 0...
void draw(GfxRenderer& renderer, const Model& model, int top, int bottom);

}  // namespace deskhome
