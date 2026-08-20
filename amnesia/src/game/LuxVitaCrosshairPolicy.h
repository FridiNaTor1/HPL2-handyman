/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#ifndef LUX_VITA_CROSSHAIR_POLICY_H
#define LUX_VITA_CROSSHAIR_POLICY_H

// HPL2's center HUD was authored for a 600-pixel-tall virtual canvas.  The
// default crosshair image is 20x20, but its visible mark occupies only 2x2
// pixels.  Rendering that canvas into Vita's 544-pixel framebuffer minifies
// the mark to a faint sub-pixel sample.  Keep crosshairs and contextual focus
// icons at no less than their authored pixel size while leaving larger output
// modes unscaled.
inline float LuxVitaCrosshairScale(float afFramebufferHeight)
{
	const float fAuthoredHudHeight = 600.0f;
	if(afFramebufferHeight <= 0.0f ||
		afFramebufferHeight >= fAuthoredHudHeight)
	{
		return 1.0f;
	}
	return fAuthoredHudHeight / afFramebufferHeight;
}

#endif // LUX_VITA_CROSSHAIR_POLICY_H
