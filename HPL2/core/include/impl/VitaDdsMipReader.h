/*
 * Copyright © 2026 HPL2-handyman contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef HPL_VITA_DDS_MIP_READER_H
#define HPL_VITA_DDS_MIP_READER_H

#include "impl/VitaDdsMipPolicy.h"
#include "system/SystemTypes.h"

namespace hpl {

	class cBitmap;

	/** Inspects only the header and length of a strict legacy BC1/BC2/BC3 DDS. */
	bool VitaDdsInspectFile(const tWString& asPath, cVitaDdsFileInfo& aInfo);

	/** Computes canonical path + stat size/mtime without reading source content.
	 *
	 * This deliberately avoids hashing source bytes so cache hits stay fast. A
	 * replacement that preserves both byte size and filesystem modification time
	 * is indistinguishable on Vita; callers that deliberately preserve those
	 * fields must invalidate textures-v1 themselves.
	 */
	bool VitaDdsGetSourceStatIdentity(const tWString& asPath,
		cVitaDdsSourceIdentity& aIdentity);

	/** Computes the cache identity and optionally validates/returns DDS layout.
	 *
	 * Passing NULL for apInfo is metadata-only. Requesting layout information
	 * performs the strict source-header inspection.
	 */
	bool VitaDdsGetSourceIdentity(const tWString& asPath,
		cVitaDdsSourceIdentity& aIdentity,
		cVitaDdsFileInfo* apInfo = NULL);

	/** Derives ux0:data/Amnesia/cache/textures-v1/<hash>.dds using stat only. */
	bool VitaDdsDeriveCachePath(const tWString& asSourcePath,
		unsigned int alDownscaleLevel, tWString& asCachePath);

	/** Reads only the authored level selected by alDownscaleLevel.
	 *
	 * The returned bitmap owns one compressed base level. NULL means the caller
	 * must use its established image-loader fallback.
	 */
	cBitmap* VitaDdsLoadSelectedMip(const tWString& asPath,
		unsigned int alDownscaleLevel, cVitaDdsFileInfo* apInfo = NULL);

	/** Loads a compact cache whose envelope matches current source metadata.
	 *
	 * With apSourceInfo == NULL, a hit never opens or reads the source DDS.
	 */
	cBitmap* VitaDdsLoadSelectedMipCache(const tWString& asSourcePath,
		const tWString& asCachePath, unsigned int alDownscaleLevel,
		cVitaDdsFileInfo* apSourceInfo = NULL);

	/** Tries a stat-derived textures-v1 cache before opening the source DDS.
	 *
	 * A successful Custom Story source read also attempts a transactional
	 * first-use cache write. Retail misses remain read-only so choosing Play now
	 * cannot add hidden writes to a loading screen. Invalid derived entries are
	 * discarded before strict source fallback. Cache creation failure never
	 * changes the returned source bitmap.
	 */
	cBitmap* VitaDdsLoadPreferredSelectedMip(const tWString& asSourcePath,
		unsigned int alDownscaleLevel, bool* apUsedCache = NULL,
		cVitaDdsFileInfo* apSourceInfo = NULL);

	/** Writes one selected mip as a complete, independently valid DDS file.
	 *
	 * asDestinationPath must differ from asSourcePath. Callers should provide a
	 * temporary cache path and atomically rename it after this returns true.
	 * The source is never changed or deleted by this function.
	 */
	bool VitaDdsWriteSelectedMipFile(const tWString& asSourcePath,
		const tWString& asDestinationPath, unsigned int alDownscaleLevel,
		cVitaDdsFileInfo* apCompactInfo = NULL);

	/** Writes the cache envelope and compact DDS consumed by TextureManager.
	 *
	 * A true result guarantees the destination was flushed, fsynced, then fully
	 * reopened and validated against current source stat identity, compact header,
	 * exact length and payload hash. Callers do not need a second validation pass.
	 */
	bool VitaDdsWriteSelectedMipCacheFile(const tWString& asSourcePath,
		const tWString& asDestinationPath, unsigned int alDownscaleLevel,
		cVitaDdsFileInfo* apCompactInfo = NULL);
}

#endif // HPL_VITA_DDS_MIP_READER_H
