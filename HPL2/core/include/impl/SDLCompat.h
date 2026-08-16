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

#ifndef HPL_SDL_COMPAT_H
#define HPL_SDL_COMPAT_H

#if USE_SDL2
#include <SDL.h>
#include <SDL_syswm.h>
#else
#include "SDL/SDL.h"
#include "SDL/SDL_syswm.h"
#endif

#include <string.h>
#if defined(__linux__) && !defined(__ANDROID__)
#include <stdlib.h>
#endif

namespace hpl
{
#if USE_SDL2
    typedef SDL_Surface* (*tSDLWindowIconProvider)();

    inline tSDLWindowIconProvider& SDLWindowIconProviderStorage()
    {
        static tSDLWindowIconProvider pProvider = NULL;
        return pProvider;
    }

    /**
     * Register application-owned icon data without making the reusable engine
     * depend on a particular game's artwork or filesystem layout.
     */
    inline void RegisterSDLWindowIconProvider(tSDLWindowIconProvider apProvider)
    {
        SDLWindowIconProviderStorage() = apProvider;
    }

    inline void ApplyRegisteredSDLWindowIcon(SDL_Window* apWindow)
    {
        tSDLWindowIconProvider pProvider = SDLWindowIconProviderStorage();
        if(apWindow == NULL || pProvider == NULL)
            return;

        SDL_Surface* pIcon = pProvider();
        if(pIcon == NULL)
            return;

        SDL_SetWindowIcon(apWindow, pIcon);
        SDL_FreeSurface(pIcon);
    }
#endif

    /**
     * Select native Wayland before SDL initializes its video subsystem.
     *
     * SDL deliberately gives an explicit SDL_VIDEODRIVER value precedence.
     * This only supplies the natural default for a Wayland desktop session.
     */
    inline bool ConfigurePreferredSDLVideoDriver()
    {
#if defined(__linux__) && !defined(__ANDROID__) && USE_SDL2 && defined(HPL2_USE_SYSTEM_SDL2)
        if (getenv("SDL_VIDEODRIVER") != NULL)
            return false;

        const char *pWaylandDisplay = getenv("WAYLAND_DISPLAY");
        const char *pSessionType = getenv("XDG_SESSION_TYPE");
        const bool bWaylandSession =
            (pWaylandDisplay != NULL && pWaylandDisplay[0] != '\0') ||
            (pSessionType != NULL && strcmp(pSessionType, "wayland") == 0);

        if (bWaylandSession && setenv("SDL_VIDEODRIVER", "wayland", 0) == 0)
            return true;
#endif
        return false;
    }

    inline bool SDLVideoDriverIsWayland()
    {
#if USE_SDL2
        const char *pDriver = SDL_GetCurrentVideoDriver();
        return pDriver != NULL && strcmp(pDriver, "wayland") == 0;
#else
        return false;
#endif
    }

#if USE_SDL2
    /**
     * Resolved startup mode for an SDL2 graphics window.
     *
     * Width/height 0 is HPL's launcher sentinel for "use the desktop mode".
     * It only has that meaning together with fullscreen; a malformed windowed
     * 0-sized request falls back to the traditional 800x600 window instead.
     */
    struct cSDLWindowStartupMode
    {
        cSDLWindowStartupMode()
            : mlDisplay(0), mlWidth(800), mlHeight(600),
              mlDesktopWidth(0), mlDesktopHeight(0),
              mlFullscreenFlags(0), mbFullscreenRequested(false),
              mbDesktopFullscreen(false)
        {
        }

        int mlDisplay;
        int mlWidth;
        int mlHeight;
        int mlDesktopWidth;
        int mlDesktopHeight;
        Uint32 mlFullscreenFlags;
        bool mbFullscreenRequested;
        bool mbDesktopFullscreen;
    };

    inline cSDLWindowStartupMode ResolveSDLWindowStartupMode(
        int alWidth, int alHeight, int alDisplay, bool abFullscreen)
    {
        cSDLWindowStartupMode mode;

        const int lDisplayCount = SDL_GetNumVideoDisplays();
        mode.mlDisplay = lDisplayCount > 0 && alDisplay >= 0 && alDisplay < lDisplayCount
            ? alDisplay : 0;

        SDL_DisplayMode desktopMode;
        if(SDL_GetDesktopDisplayMode(mode.mlDisplay, &desktopMode) == 0)
        {
            mode.mlDesktopWidth = desktopMode.w;
            mode.mlDesktopHeight = desktopMode.h;
        }

        const bool bInvalidSize = alWidth <= 0 || alHeight <= 0;
        mode.mbFullscreenRequested = abFullscreen;
        mode.mbDesktopFullscreen = abFullscreen &&
            (bInvalidSize || SDLVideoDriverIsWayland());
        if(abFullscreen)
        {
            mode.mlFullscreenFlags = mode.mbDesktopFullscreen
                ? SDL_WINDOW_FULLSCREEN_DESKTOP : SDL_WINDOW_FULLSCREEN;
        }

        // A desktop-fullscreen window is first created windowed at the desktop
        // dimensions, then promoted below. This gives Wayland compositors a
        // configured xdg_toplevel before the fullscreen request and also leaves
        // a useful native-sized window if fullscreen negotiation is rejected.
        if(mode.mbDesktopFullscreen &&
           mode.mlDesktopWidth > 0 && mode.mlDesktopHeight > 0)
        {
            mode.mlWidth = mode.mlDesktopWidth;
            mode.mlHeight = mode.mlDesktopHeight;
        }
        else if(!bInvalidSize)
        {
            mode.mlWidth = alWidth;
            mode.mlHeight = alHeight;
        }

        return mode;
    }

    inline bool SDLWindowFullscreenActive(SDL_Window* apWindow)
    {
        if(apWindow == NULL) return false;
        return (SDL_GetWindowFlags(apWindow) & SDL_WINDOW_FULLSCREEN) != 0;
    }

	/**
	 * Wait for an asynchronous SDL2 window-state request to be acknowledged.
	 * SDL_PumpEvents deliberately leaves input and quit events in the queue for
	 * HPL's input subsystem. Requiring two identical observations prevents a
	 * fullscreen flag change from accepting the stale pre-configure size that
	 * Wayland can briefly expose.
	 */
	inline bool WaitForSDLWindowMode(SDL_Window* apWindow, bool abFullscreen,
		int alExpectedWidth, int alExpectedHeight, Uint32 alTimeoutMs = 1500)
	{
		if(apWindow == NULL) return false;
		int lLastWidth = -1;
		int lLastHeight = -1;
		int lStableObservations = 0;
		const Uint32 lStartTime = SDL_GetTicks();
		do
		{
			SDL_PumpEvents();
			int lWidth = 0;
			int lHeight = 0;
			SDL_GetWindowSize(apWindow, &lWidth, &lHeight);
			const bool bExpectedState = SDLWindowFullscreenActive(apWindow) == abFullscreen;
			const bool bExpectedSize = alExpectedWidth <= 0 || alExpectedHeight <= 0 ||
				(lWidth == alExpectedWidth && lHeight == alExpectedHeight);
			if(bExpectedState && lWidth > 0 && lHeight > 0 && bExpectedSize)
			{
				if(lWidth == lLastWidth && lHeight == lLastHeight)
					++lStableObservations;
				else
					lStableObservations = 1;
				if(lStableObservations >= 2) return true;
			}
			else
			{
				lStableObservations = 0;
			}
			lLastWidth = lWidth;
			lLastHeight = lHeight;
			SDL_Delay(10);
		}
		while((Uint32)(SDL_GetTicks() - lStartTime) < alTimeoutMs);
		return false;
	}

	/**
	 * Apply a resolved mode to an existing SDL2 window.
	 *
	 * Native Wayland has no exclusive mode-setting or client-controlled toplevel
	 * position, so ResolveSDLWindowStartupMode maps all of its fullscreen modes
	 * to desktop fullscreen. Windowed 0x0 requests have already been converted
	 * to a positive fallback by the resolver.
	 */
	inline bool ApplySDLWindowMode(SDL_Window* apWindow,
		const cSDLWindowStartupMode& aMode, Uint32 alTimeoutMs = 1500)
	{
		if(apWindow == NULL) return false;
		int lExpectedWidth = aMode.mbDesktopFullscreen
			? aMode.mlDesktopWidth : aMode.mlWidth;
		int lExpectedHeight = aMode.mbDesktopFullscreen
			? aMode.mlDesktopHeight : aMode.mlHeight;

		// Leave the old fullscreen role before changing its display mode or
		// restoring windowed geometry.
		if(SDLWindowFullscreenActive(apWindow))
		{
			if(SDL_SetWindowFullscreen(apWindow, 0) < 0) return false;
			if(!WaitForSDLWindowMode(apWindow, false, 0, 0, alTimeoutMs))
				return false;
		}

		if(!aMode.mbFullscreenRequested)
		{
			SDL_RestoreWindow(apWindow);
			SDL_SetWindowSize(apWindow, aMode.mlWidth, aMode.mlHeight);
			if(!SDLVideoDriverIsWayland())
			{
				SDL_SetWindowPosition(apWindow,
					SDL_WINDOWPOS_CENTERED_DISPLAY(aMode.mlDisplay),
					SDL_WINDOWPOS_CENTERED_DISPLAY(aMode.mlDisplay));
			}
			return WaitForSDLWindowMode(apWindow, false,
				aMode.mlWidth, aMode.mlHeight, alTimeoutMs);
		}

		if(!SDLVideoDriverIsWayland())
		{
			SDL_SetWindowPosition(apWindow,
				SDL_WINDOWPOS_CENTERED_DISPLAY(aMode.mlDisplay),
				SDL_WINDOWPOS_CENTERED_DISPLAY(aMode.mlDisplay));
		}

		if(aMode.mbDesktopFullscreen)
		{
			if(SDL_SetWindowDisplayMode(apWindow, NULL) < 0) return false;
			// Giving Wayland a configured desktop-sized window before promotion
			// avoids KWin's transient 0x0 xdg_toplevel configure path.
			if(aMode.mlDesktopWidth > 0 && aMode.mlDesktopHeight > 0)
				SDL_SetWindowSize(apWindow,
					aMode.mlDesktopWidth, aMode.mlDesktopHeight);
		}
		else
		{
			SDL_DisplayMode wantedMode;
			if(SDL_GetDesktopDisplayMode(aMode.mlDisplay, &wantedMode) < 0)
				return false;
			wantedMode.w = aMode.mlWidth;
			wantedMode.h = aMode.mlHeight;
			SDL_DisplayMode closestMode;
			if(SDL_GetClosestDisplayMode(aMode.mlDisplay,
				&wantedMode, &closestMode) == NULL)
				return false;
			if(SDL_SetWindowDisplayMode(apWindow, &closestMode) < 0) return false;
			lExpectedWidth = closestMode.w;
			lExpectedHeight = closestMode.h;
		}

		if(SDL_SetWindowFullscreen(apWindow, aMode.mlFullscreenFlags) < 0)
			return false;
		return WaitForSDLWindowMode(apWindow, true,
			lExpectedWidth, lExpectedHeight, alTimeoutMs);
	}

    /**
     * Promote an already configured, visible window to its requested startup
     * fullscreen state. SDL_PumpEvents updates (but does not consume) queued
     * input while the compositor applies the configure.
     */
    inline bool ApplySDLWindowStartupFullscreen(
        SDL_Window* apWindow, const cSDLWindowStartupMode& aMode,
        Uint32 alTimeoutMs = 1500)
    {
        if(apWindow == NULL) return false;
        if(!aMode.mbFullscreenRequested) return true;
        if(SDL_SetWindowFullscreen(apWindow, aMode.mlFullscreenFlags) < 0)
            return false;

        const Uint32 lStartTime = SDL_GetTicks();
        do
        {
            SDL_PumpEvents();
            int lWidth = 0;
            int lHeight = 0;
            SDL_GetWindowSize(apWindow, &lWidth, &lHeight);
            const bool bExpectedDesktopSize = !aMode.mbDesktopFullscreen ||
                aMode.mlDesktopWidth <= 0 || aMode.mlDesktopHeight <= 0 ||
                (lWidth == aMode.mlDesktopWidth && lHeight == aMode.mlDesktopHeight);
            if(SDLWindowFullscreenActive(apWindow) &&
               lWidth > 0 && lHeight > 0 && bExpectedDesktopSize)
                return true;
            SDL_Delay(10);
        }
        while((Uint32)(SDL_GetTicks() - lStartTime) < alTimeoutMs);

        // The fullscreen flag records requested state and can become visible
        // before Wayland delivers the corresponding configure. Do not let a
        // stale, constrained windowed extent pass as completed fullscreen.
        return false;
    }
#endif
}

#endif // HPL_SDL_COMPAT_H
