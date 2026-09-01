/*
 * Copyright © 2026 HPL2-handyman contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef HPL_VITA_RENDER_LIST_SORT_POLICY_H
#define HPL_VITA_RENDER_LIST_SORT_POLICY_H

#include <vector>

namespace hpl
{
	template<int TTextureUnitCount, class TKey>
	inline bool VitaRenderListDiffuseKeyMatches(const TKey& aLeft,
		const TKey& aRight)
	{
		if(aLeft.mpObject != aRight.mpObject ||
			aLeft.mpProgram != aRight.mpProgram ||
			aLeft.mpVertexBuffer != aRight.mpVertexBuffer ||
			aLeft.mpModelMatrix != aRight.mpModelMatrix) return false;
		for(int i = 0; i < TTextureUnitCount; ++i)
			if(aLeft.mvTextures[i] != aRight.mvTextures[i]) return false;
		return true;
	}

	// This is the original diffuse comparator expressed over captured inputs.
	// It deliberately retains the same program, texture-unit, vertex-buffer,
	// matrix, and final object-address precedence.
	template<int TTextureUnitCount, class TKey>
	inline bool VitaRenderListDiffuseKeyLess(const TKey& aLeft,
		const TKey& aRight)
	{
		if(aLeft.mpProgram != aRight.mpProgram)
			return aLeft.mpProgram < aRight.mpProgram;
		for(int i = 0; i < TTextureUnitCount; ++i)
		{
			if(aLeft.mvTextures[i] != aRight.mvTextures[i])
				return aLeft.mvTextures[i] < aRight.mvTextures[i];
		}
		if(aLeft.mpVertexBuffer != aRight.mpVertexBuffer)
			return aLeft.mpVertexBuffer < aRight.mpVertexBuffer;
		if(aLeft.mpModelMatrix != aRight.mpModelMatrix)
			return aLeft.mpModelMatrix < aRight.mpModelMatrix;
		return aLeft.mpObject < aRight.mpObject;
	}

	// A render-list sort may be reused only when the complete authored source
	// sequence and every value read by its comparator are byte-for-byte
	// equivalent to the previously compiled sequence. Keeping the validity bit
	// separate is important: two empty vectors on the first frame do not prove
	// that an output cache has ever been compiled.
	template<class TKey>
	inline bool VitaRenderListExactKeySequenceMatches(
		const std::vector<TKey>& avCachedKeys,
		const std::vector<TKey>& avCurrentKeys,
		bool abCacheValid)
	{
		if(!abCacheValid ||
			avCachedKeys.size() != avCurrentKeys.size()) return false;
		for(std::size_t i = 0; i < avCurrentKeys.size(); ++i)
			if(!(avCachedKeys[i] == avCurrentKeys[i])) return false;
		return true;
	}
}

#endif // HPL_VITA_RENDER_LIST_SORT_POLICY_H
