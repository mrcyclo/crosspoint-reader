#pragma once

#include <FreeInkUIIcon.h>

#include <cstdint>

#include "components/CatalogScreens.h"
#include "components/UITheme.h"
#include "components/icons/listIcons.h"

// catalogScreenHeader() with a Sync Books button left of its two trailing buttons, in the geometry
// of fui::header(): 12 px right inset, 4 px top inset plus actionOffsetY, 4 px gap.
inline void syncBooksHeader(UiAppHost::UiScreen& screen, const GfxRenderer& renderer, const char* title,
                            const CatalogHeaderButton& trailing, const CatalogHeaderButton& adjacent,
                            const freeink::ui::ActionId backAction, const freeink::ui::ActionId syncAction) {
  namespace fui = freeink::ui;
  constexpr int16_t TRAILING_EDGE = 12;
  constexpr int16_t BUTTON_TOP = 4;
  constexpr int16_t BUTTON_GAP = 4;

  const auto& metrics = UITheme::getInstance().getMetrics();
  const auto frameRect = screen.frame().screen();
  fui::HeaderProps header;
  GUI.applyHeaderStatus(renderer, header);
  const fui::Rect band = BaseTheme::headerBand(renderer,
                                               fui::Rect{frameRect.x, static_cast<int16_t>(metrics.topPadding),
                                                         frameRect.width, static_cast<int16_t>(metrics.headerHeight)},
                                               header);
  const int16_t size = header.trailingSize > 0 ? header.trailingSize : static_cast<int16_t>(band.height - 8);
  catalogScreenHeader(screen, renderer, title, trailing, adjacent, backAction, static_cast<int16_t>(size + BUTTON_GAP));

  fui::ButtonProps sync;
  sync.icon = fui::bitmapFromIcon(icon_download_32);
  sync.action = syncAction;
  sync.styles = fui::plainStyles(fui::Paint::solid(fui::Color::Black));
  sync.minTouchSize = screen.theme().minTouchSize;
  const int16_t x = static_cast<int16_t>(band.right() - TRAILING_EDGE - 3 * size - 2 * BUTTON_GAP);
  const int16_t y = static_cast<int16_t>(band.y + BUTTON_TOP + header.actionOffsetY);
  fui::button(screen.frame(), fui::Rect{x, y, size, size}, sync);
}
