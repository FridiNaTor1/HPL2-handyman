/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#ifndef LUX_PLATFORM_INPUT_CAPABILITIES_H
#define LUX_PLATFORM_INPUT_CAPABILITIES_H

#if defined(__ANDROID__) || defined(HPL2_VITA)
#define LUX_HAS_TOUCH_UI 1
#define LUX_HAS_TOUCH_JOURNAL 1
#endif

#endif // LUX_PLATFORM_INPUT_CAPABILITIES_H
