/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#ifndef HPL_STRING_UTF8_H
#define HPL_STRING_UTF8_H

#include "system/SystemTypes.h"

namespace hpl {

	tWString DecodeUTF8ToWide(const tString& asString);
	tString EncodeWideToUTF8(const tWString& asString);
}

#endif
