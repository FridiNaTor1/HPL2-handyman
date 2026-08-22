/*
 * Copyright © 2026 HPL2-handyman contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef HPL_VITA_GXM_FORWARD_SHADER_SOURCES_H
#define HPL_VITA_GXM_FORWARD_SHADER_SOURCES_H

#include "impl/VitaGxmForwardProgramPolicy.h"

#include <stddef.h>
#include <stdint.h>

namespace hpl
{
	/*
	 * Stable identity of one VitaShaRK compiler input. Captured/translated and
	 * directly authored programs use the same regression guard. Source sizes
	 * exclude the terminating NUL. FNV-1a is an identity check, not a security
	 * primitive.
	 */
	struct cVitaGxmForwardShaderSourceIdentity
	{
		size_t mlSourceSize;
		uint64_t mlFnv1a64;
	};

	/*
	 * Process-lifetime view of a complete, NUL-terminated Cg program. mpSource
	 * is textual compiler input; the catalog never contains compiled GXP data.
	 */
	struct cVitaGxmForwardShaderSourceView
	{
		cVitaGxmForwardShaderSourceView()
			: mpSource(NULL), mlSourceSize(0), mlExpectedFnv1a64(0)
		{
		}

		const char *mpSource;
		size_t mlSourceSize;
		uint64_t mlExpectedFnv1a64;
	};

	/* Return false and clear aView when either enum value is invalid. */
	bool VitaGxmGetForwardShaderSource(
		eVitaGxmForwardProgram aProgram, eVitaGxmForwardStage aStage,
		cVitaGxmForwardShaderSourceView& aView);

	const cVitaGxmForwardShaderSourceIdentity *
		VitaGxmGetForwardShaderSourceIdentity(
			eVitaGxmForwardProgram aProgram, eVitaGxmForwardStage aStage);

	uint64_t VitaGxmForwardShaderSourceFnv1a64(
		const char *apSource, size_t alSourceSize);
}

#endif // HPL_VITA_GXM_FORWARD_SHADER_SOURCES_H
