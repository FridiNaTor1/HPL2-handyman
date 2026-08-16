/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#ifndef LUX_TOUCH_HUD_GFX_H
#define LUX_TOUCH_HUD_GFX_H

#if defined(__ANDROID__)

#include "LuxBase.h"

// Creates one managed GUI image containing the project-owned, procedural
// high-density control backing. The returned Gfx owns the atlas image ref.
cGuiGfxElement* LuxCreateTouchControlBacking(cGui* apGui);

#endif

#endif // LUX_TOUCH_HUD_GFX_H
