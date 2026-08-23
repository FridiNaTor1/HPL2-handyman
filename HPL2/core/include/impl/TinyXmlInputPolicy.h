/*
 * Copyright © 2026 HPL2-handyman contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef HPL_TINY_XML_INPUT_POLICY_H
#define HPL_TINY_XML_INPUT_POLICY_H

#include <cstddef>

namespace hpl
{
	namespace TinyXmlInputPolicy
	{
		static const size_t kKernelMemBlockAlignment = 4u * 1024u;
		static const size_t kMaximumSaveXmlFileBytes = 32u * 1024u * 1024u;
		static const size_t kMaximumDocumentXmlFileBytes = 64u * 1024u * 1024u;
		static const size_t kDocumentKernelScratchThresholdBytes =
			256u * 1024u;

		inline bool ShouldUseKernelScratchForDocument(size_t alFileBytes)
		{
			return alFileBytes >= kDocumentKernelScratchThresholdBytes;
		}

		inline bool ComputeScratchAllocationSize(size_t alFileBytes,
			size_t alMaximumFileBytes, size_t& alAllocationBytes)
		{
			alAllocationBytes = 0;
			if(alFileBytes == 0 || alMaximumFileBytes == 0 ||
				alFileBytes > alMaximumFileBytes)
			{
				return false;
			}

			const size_t lMaximumSize = static_cast<size_t>(-1);
			if(alFileBytes > lMaximumSize - 1u) return false;

			// Reserve TinyXML's terminator, then satisfy USER_RW's 4 KiB size
			// granularity without allowing either operation to wrap size_t.
			const size_t lRequiredBytes = alFileBytes + 1u;
			const size_t lRemainder =
				lRequiredBytes % kKernelMemBlockAlignment;
			const size_t lPadding = lRemainder == 0 ? 0 :
				kKernelMemBlockAlignment - lRemainder;
			if(lRequiredBytes > lMaximumSize - lPadding) return false;
			alAllocationBytes = lRequiredBytes + lPadding;
			return true;
		}

		/**
		 * Reproduces TiXmlDocument::LoadFile's XML 1.0 line-ending pass in place.
		 * The caller owns at least alFileBytes + 1 writable bytes. Embedded NULs
		 * deliberately terminate normalization, matching TinyXML's original loop.
		 */
		inline size_t NormalizeLineEndings(char *apData, size_t alFileBytes)
		{
			if(apData == NULL) return 0;
			apData[alFileBytes] = '\0';

			size_t lRead = 0;
			size_t lWrite = 0;
			while(lRead < alFileBytes && apData[lRead] != '\0')
			{
				if(apData[lRead] == '\r')
				{
					apData[lWrite++] = '\n';
					++lRead;
					if(lRead < alFileBytes && apData[lRead] == '\n')
						++lRead;
				}
				else
				{
					apData[lWrite++] = apData[lRead++];
				}
			}
			apData[lWrite] = '\0';
			return lWrite;
		}
	}
}

#endif // HPL_TINY_XML_INPUT_POLICY_H
