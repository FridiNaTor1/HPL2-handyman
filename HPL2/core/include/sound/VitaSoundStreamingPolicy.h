/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#ifndef HPL_VITA_SOUND_STREAMING_POLICY_H
#define HPL_VITA_SOUND_STREAMING_POLICY_H

#include <cstddef>

namespace hpl {

	// Decoding a complete Ogg sample on the game thread can stop a Vita frame
	// for seconds. Keep undeclared loops resident so several persistent decoders
	// cannot contend with the game thread, but stream one-shots whose eager
	// decode cost or aggregate variant cost is likely noticeable.
	static const unsigned long kVitaSoundStreamCompressedByteThreshold =
		64UL * 1024UL;
	static const size_t kVitaSoundStreamOneShotVariantThreshold = 4;
	static const unsigned long kVitaSoundStreamVariantFileByteFloor =
		16UL * 1024UL;
	static const unsigned long kVitaSoundStreamVariantGroupByteThreshold =
		96UL * 1024UL;

	inline bool VitaShouldStreamSound(bool abDeclaredStream, bool abOggFile,
		bool abLoop, size_t alVariantCount, unsigned long alCompressedBytes,
		unsigned long alCompressedGroupBytes)
	{
		if(abDeclaredStream) return true;
		if(abOggFile == false) return false;
		if(abLoop) return false;

		if(alCompressedBytes >= kVitaSoundStreamCompressedByteThreshold)
			return true;

		// A variant count alone catches hundreds of tiny footsteps and impacts,
		// turning cheap resident samples into repeated file/decoder work. Reserve
		// aggregate streaming for substantial one-shot groups (for example the
		// six reaction voices), while leaving small high-frequency effects cached.
		return alVariantCount >= kVitaSoundStreamOneShotVariantThreshold &&
			alCompressedBytes >= kVitaSoundStreamVariantFileByteFloor &&
			alCompressedGroupBytes >=
				kVitaSoundStreamVariantGroupByteThreshold;
	}

	inline bool VitaShouldStreamDirectSound(bool abOggFile)
	{
		return abOggFile;
	}
}

#endif
