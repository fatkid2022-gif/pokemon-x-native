// The single screen's layouts: where each screen goes on one canvas
// (VulkanPresenter's placements), shared by the player, which shows them,
// and boot, which composes them on the CPU for its shots. A layout (the
// scene's, scenes.h):
//   "panel"   the top screen fills the canvas, the bottom one a panel in a
//             corner, sliding in and out
//   "stacked" both screens one over the other, the sides filled with the top
//             one blurred and dimmed
//   "top"     the top screen alone
// and the setting's own, whatever the scene:
//   "side"    both screens side by side, the top one large on the left, the
//             bottom one smaller at its right, the rest of the window filled
//             with the top one blurred and dimmed
#ifndef FRONTEND_LAYOUTS_H
#define FRONTEND_LAYOUTS_H

#include "runtime/gpu.h"
#include "runtime/vulkan_presenter.h"

#include <string>

namespace frontend {

// the top screen fills the canvas; the bottom one a panel in corner
// ("bottom-right", "top-left"...), size times its own, in from its side as
// shown goes from 0 to 1; a bottom corner lifted by lift (of the top
// screen's 240 rows: over a battle's message box)
void place_single(runtime::VulkanPresenter::View &view, float shown, float size, const std::string &corner, float lift = 0);

// both screens stacked on a canvas as wide as the window's shape, its sides
// filled with the top screen blurred and dimmed
void place_stacked(runtime::VulkanPresenter::View &view);

// side by side: the small screen's size against the large one's, a 3DS
// pixel of each (0.625: 1280x768 beside 640x480 in a window of 1920x1080,
// its whole width used)
constexpr float SIDE_SMALL = 0.625f;

// both screens side by side on a canvas of the window's shape: the top one
// at the left, the bottom one SIDE_SMALL of its size at its right, their
// lower edges level, the two centered; the canvas filled with the top
// screen blurred and dimmed. swapped (the player's L2): the bottom one the
// large one, the top one small at its right
void place_side(runtime::VulkanPresenter::View &view, bool swapped = false);

// the layout by its name ("panel", "stacked", "top", "side"; the panel
// shown as much as shown)
void place(runtime::VulkanPresenter::View &view, const std::string &layout, float shown, float size, const std::string &corner,
           float lift = 0);

// the screens swapped (the player's L2): each placement shows the other
// screen, as tall as it was and as wide as that screen's shape asks, kept
// at its side of the canvas (a corner's panel) or centered (one as wide as
// the canvas, the bars at its sides)
void swap_screens(runtime::VulkanPresenter::View &view);

// the placements in the window's own pixels (the canvas fitted), so two
// layouts with canvases of their own can be mixed
void in_window(runtime::VulkanPresenter::View &view);

// the view's canvas drawn on the CPU, one pixel a canvas unit, the screens'
// pictures sampled at their nearest pixel (boot's shots of what the player
// shows)
runtime::Picture compose(runtime::VulkanPresenter::View view, const runtime::Picture &top, const runtime::Picture &bottom);

} // namespace frontend

#endif
