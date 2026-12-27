#pragma once

#include <algorithm>
#include <cstdint>

#include "Epub/css/CssStyle.h"

/**
 * BlockStyle - Block-level styling properties
 */
struct BlockStyle {
  // Upper bound (in em) for any single side's horizontal margin or padding.
  // Some EPUBs apply huge em-based insets to chapter-opener classes; without a
  // cap, effectiveWidth collapses to 1-2 words per line and justification dumps
  // the remaining space into a single gap.
  static constexpr float MAX_HORIZONTAL_INSET_EM = 2.0f;

  CssTextAlign alignment = CssTextAlign::Justify;

  // Spacing (in pixels)
  int16_t marginTop = 0;
  int16_t marginBottom = 0;
  int16_t marginLeft = 0;
  int16_t marginRight = 0;
  int16_t paddingTop = 0;     // treated same as margin for rendering
  int16_t paddingBottom = 0;  // treated same as margin for rendering
  int16_t paddingLeft = 0;    // treated same as margin for rendering
  int16_t paddingRight = 0;   // treated same as margin for rendering
  int16_t cappedLeft = 0;     // what the cap below took off the left and right, for hanging indents
  int16_t cappedRight = 0;
  int16_t textIndent = 0;
  bool textIndentDefined = false;  // true if text-indent was explicitly set in CSS
  bool textAlignDefined = false;   // true if text-align was explicitly set in CSS
  bool isRtl = false;              // true if resolved direction is RTL
  bool directionDefined = false;   // true if direction was explicitly set in CSS/HTML
  bool pageBreakBefore = false;
  bool pageBreakAfter = false;
  // Set when this block was created by a <br> element. Used by startNewTextBlock to inject
  // a full line-height gap when the <br> block stays empty (section-break use case).
  // NOT propagated through getCombinedBlockStyle so it can't leak into sibling blocks.
  bool fromBrElement = false;
  // CSS font-size relative to the reader font (1 = body size); inherited by child blocks.
  float fontScale = 1.0f;
  bool fontScaleDefined = false;
  int32_t fontId = 0;  // laid-out size variant of the reader font; 0 = the section's reader font

  // Margins of a damaged stylesheet must not wrap around.
  static int16_t addPixels(const int a, const int b) {
    return static_cast<int16_t>(std::clamp<int>(a + b, INT16_MIN, INT16_MAX));
  }

  // Combined insets (margin + padding)
  [[nodiscard]] int16_t leftInset() const { return marginLeft + paddingLeft; }
  [[nodiscard]] int16_t rightInset() const { return marginRight + paddingRight; }
  [[nodiscard]] int16_t totalHorizontalInset() const { return leftInset() + rightInset(); }
  [[nodiscard]] int16_t topInset() const { return addPixels(std::max<int>(marginTop, 0), std::max<int>(paddingTop, 0)); }
  [[nodiscard]] int16_t bottomInset() const {
    return addPixels(std::max<int>(marginBottom, 0), std::max<int>(paddingBottom, 0));
  }

  // Return a copy with bottom margins/padding zeroed out.
  [[nodiscard]] BlockStyle withoutBottom() const {
    BlockStyle result = *this;
    result.marginBottom = 0;
    result.paddingBottom = 0;
    return result;
  }

  // Return a copy with top margins/padding zeroed out.
  [[nodiscard]] BlockStyle withoutTop() const {
    BlockStyle result = *this;
    result.marginTop = 0;
    result.paddingTop = 0;
    return result;
  }

  // Return a copy with bottom margins/padding collapsed (max) with the source's.
  // Uses CSS margin collapsing: adjacent parent-child margins resolve to the larger value.
  [[nodiscard]] BlockStyle addBottom(const BlockStyle& source) const {
    BlockStyle result = *this;
    result.marginBottom = std::max(marginBottom, source.marginBottom);
    result.paddingBottom = addPixels(paddingBottom, source.paddingBottom);
    return result;
  }

  enum class CombineAxis : uint8_t {
    Horizontal = 1,  // margins left/right, padding left/right, text-align, text-indent
    Vertical = 2,    // margins top/bottom, padding top/bottom
  };

  // Combine this style's properties with a child style along the specified axis.
  // Properties on the other axis are kept from the child unchanged.
  [[nodiscard]] BlockStyle getCombinedBlockStyle(const BlockStyle& child, CombineAxis axis) const {
    BlockStyle result = child;

    if (axis == CombineAxis::Horizontal) {
      result.marginLeft = addPixels(child.marginLeft, marginLeft);
      result.marginRight = addPixels(child.marginRight, marginRight);
      result.paddingLeft = addPixels(child.paddingLeft, paddingLeft);
      result.paddingRight = addPixels(child.paddingRight, paddingRight);
      result.cappedLeft = addPixels(child.cappedLeft, cappedLeft);
      result.cappedRight = addPixels(child.cappedRight, cappedRight);
      if (!child.textIndentDefined && textIndentDefined) {
        result.textIndent = textIndent;
        result.textIndentDefined = true;
      }
      if (!child.textAlignDefined && textAlignDefined) {
        result.alignment = alignment;
        result.textAlignDefined = true;
      }
    } else {
      result.marginTop = std::max(child.marginTop, marginTop);
      result.marginBottom = std::max(child.marginBottom, marginBottom);
      result.paddingTop = addPixels(child.paddingTop, paddingTop);
      result.paddingBottom = addPixels(child.paddingBottom, paddingBottom);
    }
    // fromBrElement is consumed by startNewTextBlock and should not leak through ancestor style merging.
    result.fromBrElement = false;

    // Direction is inherited independently of the horizontal/vertical box model.
    if (!child.directionDefined && directionDefined) {
      result.isRtl = isRtl;
      result.directionDefined = true;
    }
    if (!child.fontScaleDefined && fontScaleDefined) {
      result.fontScale = fontScale;
      result.fontScaleDefined = true;
    }
    return result;
  }

  // Create a BlockStyle from CSS style properties, resolving CssLength values to pixels
  // emSize is the current font line height, used for em/rem unit conversion
  // paragraphAlignment is the user's paragraphAlignment setting preference
  static BlockStyle fromCssStyle(const CssStyle& cssStyle, const float emSize, const CssTextAlign paragraphAlignment,
                                 const uint16_t viewportWidth = 0) {
    BlockStyle blockStyle;
    const float vw = viewportWidth;
    const auto maxHorizontalInsetPx = static_cast<int16_t>(emSize * MAX_HORIZONTAL_INSET_EM);
    const auto capped = [&](const CssLength& length, int16_t& removed) {
      const int16_t pixels = length.toPixelsInt16(emSize, vw);
      removed = addPixels(removed, std::max(0, pixels - maxHorizontalInsetPx));
      return std::min(pixels, maxHorizontalInsetPx);
    };
    // Resolve all CssLength values to pixels using the current font's em size and viewport width
    blockStyle.marginTop = cssStyle.marginTop.toPixelsInt16(emSize, vw);
    blockStyle.marginBottom = cssStyle.marginBottom.toPixelsInt16(emSize, vw);
    blockStyle.marginLeft = capped(cssStyle.marginLeft, blockStyle.cappedLeft);
    blockStyle.marginRight = capped(cssStyle.marginRight, blockStyle.cappedRight);

    blockStyle.paddingTop = cssStyle.paddingTop.toPixelsInt16(emSize, vw);
    blockStyle.paddingBottom = cssStyle.paddingBottom.toPixelsInt16(emSize, vw);
    blockStyle.paddingLeft = capped(cssStyle.paddingLeft, blockStyle.cappedLeft);
    blockStyle.paddingRight = capped(cssStyle.paddingRight, blockStyle.cappedRight);

    // For textIndent: if it's a percentage we can't resolve (no viewport width),
    // leave textIndentDefined=false so the space-width fallback in resolveFirstLineIndent() is used
    if (cssStyle.hasTextIndent() && cssStyle.textIndent.isResolvable(vw)) {
      blockStyle.textIndent = cssStyle.textIndent.toPixelsInt16(emSize, vw);
      blockStyle.textIndentDefined = true;
    }
    blockStyle.textAlignDefined = cssStyle.hasTextAlign();
    // User setting overrides CSS, unless "Book's Style" alignment setting is selected
    if (paragraphAlignment == CssTextAlign::None) {
      blockStyle.alignment = blockStyle.textAlignDefined ? cssStyle.textAlign : CssTextAlign::Justify;
    } else {
      blockStyle.alignment = paragraphAlignment;
    }
    if (cssStyle.hasDirection()) {
      blockStyle.isRtl = cssStyle.direction == CssTextDirection::Rtl;
      blockStyle.directionDefined = true;
    }
    if (cssStyle.hasPageBreakBefore()) {
      blockStyle.pageBreakBefore = cssStyle.pageBreakBefore;
    }
    if (cssStyle.hasPageBreakAfter()) {
      blockStyle.pageBreakAfter = cssStyle.pageBreakAfter;
    }
    return blockStyle;
  }
};
