/*
 * Copyright © 2026 HPL2-handyman contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef HPL_SERIALIZE_CLASS_INPUT_POLICY_H
#define HPL_SERIALIZE_CLASS_INPUT_POLICY_H

#include "impl/TinyXmlInputPolicy.h"

namespace hpl
{
	namespace SerializeClassInputPolicy
	{
		static const size_t kMaximumXmlFileBytes =
			TinyXmlInputPolicy::kMaximumSaveXmlFileBytes;
		static const size_t kKernelMemBlockAlignment =
			TinyXmlInputPolicy::kKernelMemBlockAlignment;

		inline bool ComputeScratchAllocationSize(size_t alFileBytes,
			size_t& alAllocationBytes)
		{
			return TinyXmlInputPolicy::ComputeScratchAllocationSize(
				alFileBytes, kMaximumXmlFileBytes, alAllocationBytes);
		}

		/**
		 * Reproduces TiXmlDocument::LoadFile's XML 1.0 line-ending pass in place.
		 * The caller owns at least alFileBytes + 1 writable bytes. Embedded NULs
		 * deliberately terminate normalization, matching TinyXML's original loop.
		 * Returns the normalized byte count before the terminator.
		 */
		inline size_t NormalizeXmlLineEndings(char *apData,
			size_t alFileBytes)
		{
			return TinyXmlInputPolicy::NormalizeLineEndings(
				apData, alFileBytes);
		}
	}
}

#endif // HPL_SERIALIZE_CLASS_INPUT_POLICY_H
