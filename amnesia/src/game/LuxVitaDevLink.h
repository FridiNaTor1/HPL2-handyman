/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#ifndef LUX_VITA_DEV_LINK_H
#define LUX_VITA_DEV_LINK_H

#if defined(HPL2_VITA) && defined(HPL2_VITA_DEVLINK)

#include "LuxTypes.h"

class cLuxVitaDevLinkImpl;

/** Debug-build-only, outbound connection to a developer-owned PC.
 *
 * The protocol intentionally has no continuous remote input, arbitrary path
 * selection, shell, or general console. Rendering and the small allow-listed
 * map-load/view commands remain on the main thread; the worker is limited to
 * bounded transport and command validation.
 */
class cLuxVitaDevLink : public iLuxUpdateable
{
public:
	cLuxVitaDevLink();
	~cLuxVitaDevLink();

	void OnStart();
	void OnExit();
	void OnDraw(float afFrameTime);
	void OnPostBufferSwap();
	void Update(float afTimeStep);
	void OnPauseUpdate(float afTimeStep);

private:
	cLuxVitaDevLinkImpl* mpImpl;
};

#endif

#endif // LUX_VITA_DEV_LINK_H
