/*
 * Copyright © 2009-2020 Frictional Games
 *
 * This file is part of Amnesia: The Dark Descent.
 *
 * Amnesia: The Dark Descent is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#include "LuxAppIcon.h"

#if defined(LINUX) && USE_SDL2
#include "impl/SDLCompat.h"
#include "LuxAppIconData.h"

namespace
{
	SDL_Surface* CreateLuxWindowIcon()
	{
		SDL_RWops* pStream = SDL_RWFromConstMem(
			kLuxWindowIconBmp, (int)sizeof(kLuxWindowIconBmp));
		if(pStream == NULL)
			return NULL;

		return SDL_LoadBMP_RW(pStream, 1);
	}
}
#endif

void LuxConfigureApplicationIcon()
{
#if defined(LINUX) && USE_SDL2
	static const char* const kApplicationId = "com.frictionalgames.Amnesia";

	// SDL 2 reads these before creating the video device. Respect an explicit
	// user override while providing a stable identity for Wayland and X11.
	SDL_setenv("SDL_VIDEO_WAYLAND_WMCLASS", kApplicationId, 0);
	SDL_setenv("SDL_VIDEO_X11_WMCLASS", kApplicationId, 0);
	SDL_SetHint("SDL_APP_NAME", "Amnesia: The Dark Descent");
	hpl::RegisterSDLWindowIconProvider(CreateLuxWindowIcon);
#endif
}
