#pragma once

#include <FreeInkApp.h>
#include <FreeInkUIIcon.h>

#include <cstddef>
#include <cstdint>

#include "components/icons/listIcons.h"

// The library header with a Sync Books button left of its two trailing buttons, in their geometry:
// 12 px right inset, 4 px top inset plus actionOffsetY, 4 px gap.
template <size_t MaxInteractions>
void headerWithSyncBooks(freeink::ui::Frame<MaxInteractions>& frame, const freeink::ui::Rect& band,
                         freeink::ui::HeaderProps& header, const freeink::ui::ActionId action) {
  namespace fui = freeink::ui;
  constexpr int16_t TRAILING_EDGE = 12;
  constexpr int16_t BUTTON_TOP = 4;
  constexpr int16_t BUTTON_GAP = 4;
  const int16_t size = header.trailingSize > 0 ? header.trailingSize : static_cast<int16_t>(band.height - 8);
  header.rightReserve = static_cast<int16_t>(size + BUTTON_GAP);
  fui::header(frame, band, header);

  fui::ButtonProps sync;
  sync.icon = fui::bitmapFromIcon(icon_download_32);
  sync.action = action;
  sync.styles = header.trailingStyles;
  sync.radius = header.trailingRadius;
  sync.minTouchSize = header.minTouchSize;
  const int16_t x = static_cast<int16_t>(band.right() - TRAILING_EDGE - 3 * size - 2 * BUTTON_GAP);
  const int16_t y = static_cast<int16_t>(band.y + BUTTON_TOP + header.actionOffsetY);
  fui::button(frame, fui::Rect{x, y, size, size}, sync);
}
