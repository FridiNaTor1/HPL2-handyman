/*
 * Copyright © 2026 HPL2-handyman contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef HPL_TINY_XML_FILE_LOADER_H
#define HPL_TINY_XML_FILE_LOADER_H

#include "system/SystemTypes.h"

#include <cstddef>

class TiXmlDocument;

namespace hpl
{
#if defined(HPL2_VITA)
	/**
	 * Uses TinyXML's ordinary heap-backed loader for documents below the policy
	 * threshold and kernel scratch for larger documents such as map XML.
	 */
	bool LoadTinyXmlDocumentFile(TiXmlDocument& aDocument,
		const tWString& asPath, char *apError, size_t alErrorCapacity);

	/**
	 * Loads and parses XML through a cached USER_RW kernel block rather than
	 * TinyXML's contiguous newlib allocation. The scratch block is released as
	 * soon as Parse returns. apError receives a stable, human-readable failure.
	 */
	bool LoadTinyXmlFileFromKernelScratch(TiXmlDocument& aDocument,
		const tWString& asPath, size_t alMaximumFileBytes,
		char *apError, size_t alErrorCapacity);
#endif
}

#endif // HPL_TINY_XML_FILE_LOADER_H
