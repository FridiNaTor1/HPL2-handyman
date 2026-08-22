/* Portable GUI clipping rules shared by the native Vita GXM backend. */

#ifndef HPL_VITA_GXM_CLIP_POLICY_H
#define HPL_VITA_GXM_CLIP_POLICY_H

#include <float.h>
#include <stdint.h>
#include <string.h>

namespace hpl {

	struct cVitaGxmClipRect
	{
		float mfX;
		float mfY;
		float mfWidth;
		float mfHeight;
	};

	enum eVitaGxmClipIntersection
	{
		eVitaGxmClipIntersection_Invalid,
		eVitaGxmClipIntersection_Empty,
		eVitaGxmClipIntersection_Visible
	};

	enum eVitaGxmGuiCoordinateState
	{
		eVitaGxmGuiCoordinateState_Ready,
		eVitaGxmGuiCoordinateState_UnknownProjection,
		eVitaGxmGuiCoordinateState_ScissorNeedsIdentityModelView
	};

	inline bool VitaGxmIsFiniteClipValue(float afValue)
	{
#if FLT_RADIX == 2 && FLT_MANT_DIG == 24
		if(sizeof(afValue) == sizeof(uint32_t))
		{
			uint32_t bits = 0;
			memcpy(&bits, &afValue, sizeof(bits));
			return (bits & UINT32_C(0x7F800000)) !=
				UINT32_C(0x7F800000);
		}
#endif
		return afValue == afValue && afValue >= -FLT_MAX && afValue <= FLT_MAX;
	}

	/** The current exact-scissor path converts framebuffer pixels into the
	 * orthographic projection's object coordinates, then stamps that rectangle
	 * with the GUI WVP. A model-view transform would incorrectly transform the
	 * screen-space scissor too, so only an exact identity is accepted there.
	 */
	inline bool VitaGxmIsIdentityMatrix4x4(const float* apMatrix)
	{
		if(apMatrix == NULL) return false;
		for(unsigned int row = 0; row < 4; ++row)
		{
			for(unsigned int column = 0; column < 4; ++column)
			{
				const float expected = row == column ? 1.0f : 0.0f;
				if(apMatrix[row * 4 + column] != expected) return false;
			}
		}
		return true;
	}

	/** Classifies whether the native 2D GUI path has enough coordinate metadata
	 * to render exactly. Arbitrary projections remain reserved for the future 3D
	 * GUI vertex/depth path. A transformed model-view is otherwise valid, except
	 * when an independent framebuffer-space scissor is active.
	 */
	inline eVitaGxmGuiCoordinateState VitaGxmClassifyGuiCoordinateState(
		bool abProjectionBoundsKnown, bool abScissorActive,
		const float* apModelViewMatrix)
	{
		if(!abProjectionBoundsKnown)
			return eVitaGxmGuiCoordinateState_UnknownProjection;
		if(abScissorActive && !VitaGxmIsIdentityMatrix4x4(apModelViewMatrix))
			return eVitaGxmGuiCoordinateState_ScissorNeedsIdentityModelView;
		return eVitaGxmGuiCoordinateState_Ready;
	}

	/** Intersects a requested GUI rectangle with its projection coordinate
	 * bounds. Zero-area requests and disjoint rectangles are valid empty clips;
	 * negative sizes and non-finite/overflowing edges are invalid input.
	 */
	inline eVitaGxmClipIntersection VitaGxmIntersectClipRect(
		const cVitaGxmClipRect& aRequested,
		const cVitaGxmClipRect& aBounds,
		cVitaGxmClipRect& aIntersection)
	{
		aIntersection.mfX = 0.0f;
		aIntersection.mfY = 0.0f;
		aIntersection.mfWidth = 0.0f;
		aIntersection.mfHeight = 0.0f;
		if(!VitaGxmIsFiniteClipValue(aRequested.mfX) ||
			!VitaGxmIsFiniteClipValue(aRequested.mfY) ||
			!VitaGxmIsFiniteClipValue(aRequested.mfWidth) ||
			!VitaGxmIsFiniteClipValue(aRequested.mfHeight) ||
			!VitaGxmIsFiniteClipValue(aBounds.mfX) ||
			!VitaGxmIsFiniteClipValue(aBounds.mfY) ||
			!VitaGxmIsFiniteClipValue(aBounds.mfWidth) ||
			!VitaGxmIsFiniteClipValue(aBounds.mfHeight) ||
			aRequested.mfWidth < 0.0f || aRequested.mfHeight < 0.0f ||
			aBounds.mfWidth <= 0.0f || aBounds.mfHeight <= 0.0f)
			return eVitaGxmClipIntersection_Invalid;

		const double requestedRight =
			static_cast<double>(aRequested.mfX) + aRequested.mfWidth;
		const double requestedBottom =
			static_cast<double>(aRequested.mfY) + aRequested.mfHeight;
		const double boundsRight =
			static_cast<double>(aBounds.mfX) + aBounds.mfWidth;
		const double boundsBottom =
			static_cast<double>(aBounds.mfY) + aBounds.mfHeight;
		if(requestedRight < -FLT_MAX || requestedRight > FLT_MAX ||
			requestedBottom < -FLT_MAX || requestedBottom > FLT_MAX ||
			boundsRight < -FLT_MAX || boundsRight > FLT_MAX ||
			boundsBottom < -FLT_MAX || boundsBottom > FLT_MAX)
			return eVitaGxmClipIntersection_Invalid;

		const double left = aRequested.mfX > aBounds.mfX
			? aRequested.mfX : aBounds.mfX;
		const double top = aRequested.mfY > aBounds.mfY
			? aRequested.mfY : aBounds.mfY;
		const double right = requestedRight < boundsRight
			? requestedRight : boundsRight;
		const double bottom = requestedBottom < boundsBottom
			? requestedBottom : boundsBottom;
		aIntersection.mfX = static_cast<float>(left);
		aIntersection.mfY = static_cast<float>(top);
		if(right <= left || bottom <= top)
			return eVitaGxmClipIntersection_Empty;
		aIntersection.mfWidth = static_cast<float>(right - left);
		aIntersection.mfHeight = static_cast<float>(bottom - top);
		return eVitaGxmClipIntersection_Visible;
	}

	/** Maps a top-left-origin framebuffer rectangle into the coordinate system
	 * covered by an orthographic GUI projection. The rectangle may extend beyond
	 * the viewport; the caller can intersect the result with projection bounds.
	 */
	inline bool VitaGxmMapFramebufferRectToProjection(
		const cVitaGxmClipRect& aFramebufferRect,
		const cVitaGxmClipRect& aViewport,
		const cVitaGxmClipRect& aProjectionBounds,
		cVitaGxmClipRect& aProjectionRect)
	{
		aProjectionRect.mfX = 0.0f;
		aProjectionRect.mfY = 0.0f;
		aProjectionRect.mfWidth = 0.0f;
		aProjectionRect.mfHeight = 0.0f;
		const float* values[] = {
			&aFramebufferRect.mfX, &aFramebufferRect.mfY,
			&aFramebufferRect.mfWidth, &aFramebufferRect.mfHeight,
			&aViewport.mfX, &aViewport.mfY,
			&aViewport.mfWidth, &aViewport.mfHeight,
			&aProjectionBounds.mfX, &aProjectionBounds.mfY,
			&aProjectionBounds.mfWidth, &aProjectionBounds.mfHeight
		};
		for(unsigned int i = 0; i < sizeof(values) / sizeof(values[0]); ++i)
		{
			if(!VitaGxmIsFiniteClipValue(*values[i])) return false;
		}
		if(aFramebufferRect.mfWidth < 0.0f ||
			aFramebufferRect.mfHeight < 0.0f ||
			aViewport.mfWidth <= 0.0f || aViewport.mfHeight <= 0.0f ||
			aProjectionBounds.mfWidth <= 0.0f ||
			aProjectionBounds.mfHeight <= 0.0f)
			return false;

		const double scaleX = static_cast<double>(aProjectionBounds.mfWidth) /
			aViewport.mfWidth;
		const double scaleY = static_cast<double>(aProjectionBounds.mfHeight) /
			aViewport.mfHeight;
		const double x = aProjectionBounds.mfX +
			(static_cast<double>(aFramebufferRect.mfX) - aViewport.mfX) * scaleX;
		const double y = aProjectionBounds.mfY +
			(static_cast<double>(aFramebufferRect.mfY) - aViewport.mfY) * scaleY;
		const double width =
			static_cast<double>(aFramebufferRect.mfWidth) * scaleX;
		const double height =
			static_cast<double>(aFramebufferRect.mfHeight) * scaleY;
		if(x < -FLT_MAX || x > FLT_MAX || y < -FLT_MAX || y > FLT_MAX ||
			width < 0.0 || width > FLT_MAX || height < 0.0 || height > FLT_MAX)
			return false;

		aProjectionRect.mfX = static_cast<float>(x);
		aProjectionRect.mfY = static_cast<float>(y);
		aProjectionRect.mfWidth = static_cast<float>(width);
		aProjectionRect.mfHeight = static_cast<float>(height);
		return true;
	}
}

#endif // HPL_VITA_GXM_CLIP_POLICY_H
