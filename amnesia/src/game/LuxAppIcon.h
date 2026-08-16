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

#ifndef LUX_APP_ICON_H
#define LUX_APP_ICON_H

/**
 * Configure the desktop identity before SDL initializes its video subsystem.
 *
 * Linux compositors use the application id to associate a Wayland toplevel
 * with its desktop entry. The same setup also registers the legacy window
 * bitmap used by SDL on X11 and other desktops that expose per-window icons.
 */
void LuxConfigureApplicationIcon();

#endif
