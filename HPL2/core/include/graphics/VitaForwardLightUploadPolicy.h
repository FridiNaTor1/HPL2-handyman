/*
 * Copyright © 2026 HPL2-handyman contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef HPL_VITA_FORWARD_LIGHT_UPLOAD_POLICY_H
#define HPL_VITA_FORWARD_LIGHT_UPLOAD_POLICY_H

#include <cstddef>

namespace hpl {

	/*
	 * View-dependent values shared by every solid which selects the same local
	 * light. The renderer creates these packets immediately before the solid
	 * pass, after gameplay has finished updating lights for the frame.
	 */
	struct cVitaForwardFrameLightUploadPacket
	{
		cVitaForwardFrameLightUploadPacket()
			: mpStableId(NULL), mpViewIdentity(NULL), mlStableOrder(0),
			  mlGeneration(0), mlRenderFrame(-1), mfPositionX(0.0f),
			  mfPositionY(0.0f), mfPositionZ(0.0f), mfInverseRadius(1.0f),
			  mfColorR(0.0f), mfColorG(0.0f), mfColorB(0.0f),
			  mfColorA(0.0f), mfDirectionX(0.0f), mfDirectionY(0.0f),
			  mfDirectionZ(1.0f), mfCone(-1.0f),
			  mfPackedFalloffMode(0.0f)
		{
		}

		const void *mpStableId;
		const void *mpViewIdentity;
		unsigned int mlStableOrder;
		unsigned int mlGeneration;
		int mlRenderFrame;

		float mfPositionX;
		float mfPositionY;
		float mfPositionZ;
		float mfInverseRadius;
		float mfColorR;
		float mfColorG;
		float mfColorB;
		float mfColorA;
		float mfDirectionX;
		float mfDirectionY;
		float mfDirectionZ;
		float mfCone;
		float mfPackedFalloffMode;
	};

	inline bool VitaForwardFrameLightUploadPacketMatches(
		const cVitaForwardFrameLightUploadPacket& aPacket,
		const void *apStableId, const void *apViewIdentity,
		unsigned int alStableOrder, unsigned int alGeneration,
		int alRenderFrame)
	{
		return aPacket.mpStableId == apStableId &&
			aPacket.mpViewIdentity == apViewIdentity &&
			aPacket.mlStableOrder == alStableOrder &&
			aPacket.mlGeneration == alGeneration &&
			aPacket.mlRenderFrame == alRenderFrame;
	}
}

#endif
