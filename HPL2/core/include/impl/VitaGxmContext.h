/*
 * Copyright © 2009-2020 Frictional Games
 * Copyright © 2026 HPL2-handyman contributors
 *
 * This file is part of Amnesia: The Dark Descent.
 *
 * Amnesia: The Dark Descent is free software: you can redistribute it and/or
 * modify it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or (at your
 * option) any later version.
 */

#ifndef HPL_VITA_GXM_CONTEXT_H
#define HPL_VITA_GXM_CONTEXT_H

#if defined(HPL2_VITA)

#include "impl/VitaGxmClipPolicy.h"
#include "impl/VitaGxmCompressedTexturePolicy.h"
#include "impl/VitaGxmForwardMeshPolicy.h"
#include "impl/VitaGxmMemoryDomainPolicy.h"
#include "impl/VitaGxmPipelineKey.h"
#include "impl/VitaGxmRetirementBatchPolicy.h"
#include "impl/VitaGxmTexturePolicy.h"
#include "impl/VitaGxmVisibilityPolicy.h"

#include <psp2/gxm.h>
#include <psp2/types.h>

namespace hpl {
	class cVitaGxmContext;
	struct cVitaGxmDeferredTexture;
	struct cVitaGxmDeferredForwardMesh;
	struct cVitaGxmTextureArenaPage;
	class cFrameBufferVitaGxm;
	class cDepthStencilBufferVitaGxm;

	struct cVitaGxmCompressedMipView
	{
		const void* mpBlocks;
		unsigned int mlByteSize;
	};

	/** One tightly packed or explicitly pitched source level for a cube face.
	 * The context converts the selected HPL pixel layout to native RGBA8 while
	 * copying it into GXM's swizzled cube storage.
	 */
	struct cVitaGxmTextureMipView
	{
		const void* mpPixels;
		unsigned int mlByteSize;
		unsigned int mlSourcePitch;
	};

	/** Packed position/UV/color layout used by HPL2's immediate GUI batches.
	 * Each quad is four perimeter vertices in TL, TR, BR, BL order.
	 */
	struct cVitaGxmGuiVertex
	{
		float x;
		float y;
		float u;
		float v;
		unsigned char r;
		unsigned char g;
		unsigned char b;
		unsigned char a;
	};

	/** Fixed upload layout for native-GXM world geometry. The RGBA field is
	 * retained for HPL vertex-data parity; the current bootstrap mesh shader
	 * consumes position and UV while later material variants will consume it.
	 */
	struct cVitaGxmMeshVertex
	{
		float x;
		float y;
		float z;
		float u;
		float v;
		unsigned char r;
		unsigned char g;
		unsigned char b;
		unsigned char a;
	};

	/** A native sampled-texture allocation owned through cVitaGxmContext.
	 * The historical class name is retained because existing 2D call sites use
	 * it, but the GXM descriptor may now own either a 2D or cube texture.
	 */
	class cVitaGxmTexture2D
	{
	public:
		cVitaGxmTexture2D();

		bool IsValid() const
		{
			return mUid >= 0 && mpPixels != NULL && mpOwner != NULL &&
				mpRetirementRecord != NULL;
		}
		/** True while any part of the owned allocation still needs retirement.
		 * This deliberately differs from IsValid after a partial teardown.
		 */
		bool NeedsRetirement() const
		{
			return mUid >= 0 || mpPixels != NULL || mpOwner != NULL ||
				mpRetirementRecord != NULL;
		}
		unsigned int GetWidth() const { return mlWidth; }
		unsigned int GetHeight() const { return mlHeight; }
		unsigned int GetPitch() const { return mlPitch; }
		unsigned int GetMipCount() const { return mlMipCount; }
		unsigned int GetStorageByteSize() const { return mlStorageByteSize; }
		bool IsCompressed() const { return mbCompressed; }
		bool IsCube() const { return mbCube; }
		eVitaGxmMemoryDomain GetRequestedMemoryDomain() const
		{
			return mRequestedMemoryDomain;
		}
		eVitaGxmMemoryDomain GetActualMemoryDomain() const
		{
			return mActualMemoryDomain;
		}
		bool UsedMemoryDomainFallback() const { return mbMemoryDomainFallback; }
		const SceGxmTexture* GetNativeTexture() const { return &mTexture; }
		const cVitaGxmContext* GetOwnerContext() const { return mpOwner; }

	private:
		friend class cVitaGxmContext;

		SceUID mUid;
		void* mpPixels;
		unsigned int mlAllocationSize;
		unsigned int mlWidth;
		unsigned int mlHeight;
		unsigned int mlPitch;
		unsigned int mlMipCount;
		unsigned int mlStorageByteSize;
		bool mbCompressed;
		bool mbCube;
		eVitaGxmMemoryDomain mRequestedMemoryDomain;
		eVitaGxmMemoryDomain mActualMemoryDomain;
		bool mbMemoryDomainFallback;
		SceGxmTexture mTexture;
		cVitaGxmContext* mpOwner;
		/** Preallocated when the native texture slice is created. During deferred
		 * retirement it becomes a queue node; after the GPU is idle the same record
		 * becomes the arena's free-span node without allocating from a destructor.
		 */
		cVitaGxmDeferredTexture* mpRetirementRecord;

		cVitaGxmTexture2D(const cVitaGxmTexture2D&);
		cVitaGxmTexture2D& operator=(const cVitaGxmTexture2D&);
	};

	/** Owned, immutable F32x3/F32x2/U8N4 vertex and U16 index buffers. */
	class cVitaGxmStaticMesh
	{
	public:
		cVitaGxmStaticMesh();

		bool IsValid() const { return mVertexUid >= 0 && mIndexUid >= 0; }
		unsigned int GetVertexCount() const { return mlVertexCount; }
		unsigned int GetIndexCount() const { return mlIndexCount; }

	private:
		friend class cVitaGxmContext;

		SceUID mVertexUid;
		SceUID mIndexUid;
		void* mpVertices;
		void* mpIndices;
		unsigned int mlVertexAllocationSize;
		unsigned int mlIndexAllocationSize;
		unsigned int mlVertexCount;
		unsigned int mlIndexCount;
		cVitaGxmContext* mpOwner;

		cVitaGxmStaticMesh(const cVitaGxmStaticMesh&);
		cVitaGxmStaticMesh& operator=(const cVitaGxmStaticMesh&);
	};

	/** Owned immutable buffers using the exact 72-byte VitaForwardSolid ABI. */
	class cVitaGxmForwardMesh
	{
	public:
		cVitaGxmForwardMesh();

		bool IsValid() const
		{
			return mVertexUid >= 0 && mIndexUid >= 0 &&
				mpVertices != NULL && mpIndices != NULL && mpOwner != NULL &&
				mpRetirementRecord != NULL;
		}
		/** True while native storage or its preallocated retirement record is
		 * still owned by this handle. */
		bool NeedsRetirement() const
		{
			return mVertexUid >= 0 || mIndexUid >= 0 || mpVertices != NULL ||
				mpIndices != NULL || mpOwner != NULL ||
				mpRetirementRecord != NULL;
		}
		const cVitaGxmForwardVertex* GetVertices() const
		{
			return static_cast<const cVitaGxmForwardVertex*>(mpVertices);
		}
		const uint16_t* GetIndices() const
		{
			return static_cast<const uint16_t*>(mpIndices);
		}
		unsigned int GetVertexCount() const { return mlVertexCount; }
		unsigned int GetIndexCount() const { return mlIndexCount; }

	private:
		friend class cVitaGxmContext;

		SceUID mVertexUid;
		SceUID mIndexUid;
		void* mpVertices;
		void* mpIndices;
		unsigned int mlVertexAllocationSize;
		unsigned int mlIndexAllocationSize;
		unsigned int mlVertexCount;
		unsigned int mlIndexCount;
		cVitaGxmContext* mpOwner;
		/** Allocated together with the persistent mesh, so destruction during a
		 * frame can transfer ownership to the context without allocating. */
		cVitaGxmDeferredForwardMesh* mpRetirementRecord;

		cVitaGxmForwardMesh(const cVitaGxmForwardMesh&);
		cVitaGxmForwardMesh& operator=(const cVitaGxmForwardMesh&);
	};

	/**
	 * Owns the native GXM device, display queue and swapchain used by the
	 * Vita backend. Its bootstrap shader is an embedded GXP program, so the
	 * context itself does not depend on a runtime compiler.
	 *
	 * Only one GXM owner may exist in a process.
	 */
	class cVitaGxmContext
	{
	public:
		static const unsigned int kScreenWidth = 960;
		static const unsigned int kScreenHeight = 544;
		static const unsigned int kScreenStride = 960;
		static const unsigned int kDisplayBufferCount = 3;
		/** Hard upper bound for scene restarts against one render target in a
		 * logical frame. Offscreen render targets that need capture/restart must
		 * declare a matching scenesPerFrame budget when they are created.
		 */
		static const unsigned int kMaximumScenesPerFrame = 8;

		cVitaGxmContext();
		~cVitaGxmContext();

		bool Init();
		void Shutdown();

		bool BeginFrame();
		/** Starts a logical frame directly on an offscreen target. This avoids an
		 * empty native-resolution display scene when a renderer's first useful
		 * pass is scene color. The frame must still return to the display target
		 * before EndFrame queues it for presentation.
		 */
		bool BeginFrameOffscreen(
			const SceGxmRenderTarget* apRenderTarget,
			const SceGxmColorSurface* apColorSurface,
			const SceGxmDepthStencilSurface* apDepthStencilSurface,
			unsigned int alWidth, unsigned int alHeight);
		/** Ends the current scene and begins a bounded offscreen scene inside the
		 * same logical frame. The supplied surface descriptors and render target
		 * remain owned by the caller and must outlive the scene. Display-to-
		 * offscreen and offscreen-to-offscreen transitions share one strict total
		 * scene budget; dynamic upload storage is deliberately not rewound.
		 */
		bool SwitchToOffscreenScene(
			const SceGxmRenderTarget* apRenderTarget,
			const SceGxmColorSurface* apColorSurface,
			const SceGxmDepthStencilSurface* apDepthStencilSurface,
			unsigned int alWidth, unsigned int alHeight);
		/** Ends the active offscreen scene and resumes rendering into the current
		 * display backbuffer without queueing or presenting it.
		 */
		bool SwitchToDisplayScene();
		/** Copies a top-left-oriented rectangle from the active linear ABGR color
		 * surface into an owned linear RGBA8 texture. Submitted draws are finished
		 * before the transfer and the same scene is restarted without presenting.
		 * Source and destination rectangles must be in bounds and may not alias.
		 */
		bool CopyActiveColorSurfaceToTexture(
			cVitaGxmTexture2D& aDestination,
			unsigned int alSourceX, unsigned int alSourceY,
			unsigned int alWidth, unsigned int alHeight,
			unsigned int alDestinationX = 0,
			unsigned int alDestinationY = 0);
		/** Copies the most recently submitted display surface while no logical frame
		 * is active. The transfer is completed before returning and consumes no GXM
		 * scene slot, so the destination may be sampled by the next frame immediately.
		 */
		bool CopyPresentedColorSurfaceToTexture(
			cVitaGxmTexture2D& aDestination,
			unsigned int alSourceX, unsigned int alSourceY,
			unsigned int alWidth, unsigned int alHeight,
			unsigned int alDestinationX = 0,
			unsigned int alDestinationY = 0);
		/** Reads a rectangle from the most recently submitted linear display
		 * surface into tightly packed RGBA8 CPU memory. This is intentionally a
		 * synchronous, post-swap diagnostics path: no logical frame may be active,
		 * and all submitted GXM work is finished before the row copies begin.
		 */
		bool CopyPresentedColorSurfaceToRgba8(
			unsigned char* apDestination, unsigned int alDestinationPitch,
			unsigned int alSourceX, unsigned int alSourceY,
			unsigned int alWidth, unsigned int alHeight);
		/** Reads the presented 960x544 display into a tightly packed 480x272
		 * RGB8 diagnostics image. Point sampling keeps the one-shot developer
		 * capture bounded without allocating a full-size bitmap on the Vita. */
		bool CopyPresentedColorSurfaceToHalfRgb8(
			unsigned char* apDestination, unsigned int alDestinationPitch);
		/** Submit and finish the active scene, then resume the same target with
		 * its color/depth contents retained. This is the synchronous implementation
		 * of HPL's WaitAndFinishRendering contract and consumes one scene slot.
		 */
		bool SynchronizeActiveScene();
		bool Clear(float afRed, float afGreen, float afBlue, float afAlpha,
			unsigned int alX = 0, unsigned int alY = 0,
			unsigned int alWidth = 0, unsigned int alHeight = 0);
		/** Clears depth without touching the color attachment. Values outside the
		 * normalized depth range are clamped; NaN falls back to the far plane.
		 */
		bool ClearDepth(float afDepth = 1.0f, unsigned int alX = 0,
			unsigned int alY = 0, unsigned int alWidth = 0,
			unsigned int alHeight = 0);
		/** Uploads common HPL source layouts into an owned linear RGBA8 GXM
		 * texture. Source rows may be tightly packed or explicitly padded.
		 */
		bool CreateTexture2D(cVitaGxmTexture2D& aTexture,
			unsigned int alWidth, unsigned int alHeight,
			eVitaGxmTextureSourceFormat aSourceFormat, const void* apPixels,
			unsigned int alSourcePitch = 0,
			eVitaGxmMemoryDomain aRequestedMemoryDomain =
				eVitaGxmMemoryDomain_MainArena);
		bool CreateTextureRgba8(cVitaGxmTexture2D& aTexture,
			unsigned int alWidth, unsigned int alHeight, const void* apPixels,
			unsigned int alSourcePitch = 0);
		/** Uploads an authored BC1/BC2/BC3 mip chain. Each view contains
		 * tightly packed row-major DDS blocks for one level, starting at the
		 * selected native base. The implementation performs GXM block swizzling.
		 */
		bool CreateCompressedTexture2D(cVitaGxmTexture2D& aTexture,
			unsigned int alWidth, unsigned int alHeight,
			eVitaGxmBlockCompression aCompression,
			const cVitaGxmCompressedMipView* apLevels,
			unsigned int alLevelCount);
		/** Uploads six cube faces in +X, -X, +Y, -Y, +Z, -Z order. Views are
		 * face-major (`face * alLevelCount + level`). GXM cube storage is
		 * swizzled per level and reserves the complete mathematical mip chain
		 * between aligned faces whenever more than one authored level is used.
		 */
		bool CreateTextureCube(cVitaGxmTexture2D& aTexture,
			unsigned int alWidth, unsigned int alHeight,
			eVitaGxmTextureSourceFormat aSourceFormat,
			const cVitaGxmTextureMipView* apFaceLevels,
			unsigned int alLevelCount);
		/** Compressed counterpart of CreateTextureCube for authored DDS
		 * BC1/BC2/BC3 faces. The same face-major view ordering applies.
		 */
		bool CreateCompressedTextureCube(cVitaGxmTexture2D& aTexture,
			unsigned int alWidth, unsigned int alHeight,
			eVitaGxmBlockCompression aCompression,
			const cVitaGxmCompressedMipView* apFaceLevels,
			unsigned int alLevelCount);
		/** Retryable destruction for an engine-owned sampled texture. It must run
		 * outside an active scene and finishes submitted uses before reusing the
		 * texture's arena slice.
		 */
		bool DestroyTexture2D(cVitaGxmTexture2D& aTexture);
		/** Returns the arena slice immediately when safe, otherwise transfers the
		 * preallocated retirement record to this context for retry at the next safe
		 * point. A successful return means the caller may destroy its handle even if
		 * the slice remains queued until submitted GPU work is finished.
		 */
		bool RetireTexture2D(cVitaGxmTexture2D& aTexture);
		/** Exchanges two live texture allocations owned by this context. This is
		 * used to commit an immutable texture replacement only after the new
		 * allocation and sampler state are complete. It is intentionally forbidden
		 * during a scene, so callers can never change storage under a submitted draw.
		 */
		bool ExchangeTexture2DStorage(cVitaGxmTexture2D& aFirst,
			cVitaGxmTexture2D& aSecond);
		/** Compatibility wrapper for the older preview call sites. It uses the
		 * deferred-safe retirement path so a void API cannot discard failed state.
		 */
		void DestroyTexture(cVitaGxmTexture2D& aTexture);
		bool SetTextureFilter(cVitaGxmTexture2D& aTexture,
			SceGxmTextureFilter aMinFilter,
			SceGxmTextureFilter aMagFilter,
			SceGxmTextureMipFilter aMipFilter =
				SCE_GXM_TEXTURE_MIP_FILTER_DISABLED);
		bool SetTextureAddressMode(cVitaGxmTexture2D& aTexture,
			SceGxmTextureAddrMode aUAddressMode,
			SceGxmTextureAddrMode aVAddressMode);
		bool CreateStaticMesh(cVitaGxmStaticMesh& aMesh,
			const cVitaGxmMeshVertex* apVertices, unsigned int alVertexCount,
			const uint16_t* apIndices, unsigned int alIndexCount);
		void DestroyStaticMesh(cVitaGxmStaticMesh& aMesh);
		bool CreateForwardMesh(cVitaGxmForwardMesh& aMesh,
			const cVitaGxmForwardVertex* apVertices,
			unsigned int alVertexCount, const uint16_t* apIndices,
			unsigned int alIndexCount);
		/** Copies one packed forward triangle mesh into the current display
		 * slot's uncached transient arena. The returned pointers remain valid for
		 * this logical frame and are protected from reuse by a vertex-completion
		 * notification emitted by EndFrame. Allocation never wraps or waits.
		 */
		bool UploadTransientForwardMesh(
			const cVitaGxmForwardVertex* apVertices,
			unsigned int alVertexCount, const uint16_t* apIndices,
			unsigned int alIndexCount,
			const cVitaGxmForwardVertex*& apUploadedVertices,
			const uint16_t*& apUploadedIndices);
		/** Retryable destruction for the engine-facing forward mesh. It must run
		 * outside an active scene and after submitted uses are idle.
		 */
		bool DestroyForwardMesh(cVitaGxmForwardMesh& aMesh);
		/** Releases immediately between frames, or transfers the mesh's
		 * preallocated retirement record to a bounded context-owned queue while a
		 * frame is active. The caller's handle is empty on successful deferral. */
		bool RetireForwardMesh(cVitaGxmForwardMesh& aMesh);
		bool DrawTexturedMesh(const cVitaGxmStaticMesh& aMesh,
			const cVitaGxmTexture2D& aTexture, const float* apWvpMatrix);
		bool DrawGuiQuads(const cVitaGxmTexture2D& aTexture,
			const cVitaGxmGuiVertex* apVertices, unsigned int alQuadCount,
			eVitaGxmGuiBlendMode aBlendMode = eVitaGxmGuiBlend_Alpha,
			const float* apWvpMatrix = NULL);
		/** Draws GUI quads without a sampled texture. Position and color are read
		 * from the common GUI vertex layout; UV fields are ignored. This is the
		 * native counterpart of HPL's filled-rectangle GUI elements.
		 */
		bool DrawColorQuads(const cVitaGxmGuiVertex* apVertices,
			unsigned int alQuadCount,
			eVitaGxmGuiBlendMode aBlendMode = eVitaGxmGuiBlend_Alpha,
			const float* apWvpMatrix = NULL);
		bool DrawTexturedQuad(const cVitaGxmTexture2D& aTexture,
			float afX, float afY, float afWidth, float afHeight,
			float afU0 = 0.0f, float afV0 = 0.0f,
			float afU1 = 1.0f, float afV1 = 1.0f,
			unsigned char alRed = 255, unsigned char alGreen = 255,
			unsigned char alBlue = 255, unsigned char alAlpha = 255,
			eVitaGxmGuiBlendMode aBlendMode = eVitaGxmGuiBlend_Alpha);
		/** Enables exact S8 stencil clipping. The bounds and rectangle use the
		 * same coordinate space as apWvpMatrix; disjoint/zero-area clips reject
		 * all following GUI fragments until DisableGuiClipRect is called.
		 */
		bool SetGuiClipRect(const cVitaGxmClipRect& aRequestedRect,
			const cVitaGxmClipRect& aCoordinateBounds,
			const float* apWvpMatrix = NULL);
		bool DisableGuiClipRect();
		bool EndFrame();
		void WaitIdle();
		/** Establishes one between-frame idle point shared by all immediate
		 * texture/forward-mesh retirements in this (possibly nested) scope. */
		bool BeginRetirementBatch();
		bool EndRetirementBatch();
		/** Begins one context-private native visibility batch in the active scene.
		 * A false return is fail-open: all three banks may still be owned by prior
		 * fragment workloads, and this function never waits for one to finish.
		 */
		bool BeginVisibilityBatch(cVitaGxmVisibilityBatchHandle& aHandle);
		/** Allocates and enables the next front-facing SET query in a batch. The
		 * returned index addresses the matching entry in PollVisibilityBatch.
		 */
		bool BeginVisibilityQuery(
			const cVitaGxmVisibilityBatchHandle& aHandle,
			unsigned int& alQueryIndex);
		bool EndVisibilityQuery(
			const cVitaGxmVisibilityBatchHandle& aHandle);
		/** Polls the fragment notification without waiting. Ready results sum the
		 * four native GXM lanes and release the bank for later reuse.
		 */
		eVitaGxmVisibilityPollResult PollVisibilityBatch(
			const cVitaGxmVisibilityBatchHandle& aHandle,
			cVitaGxmVisibilityBatchResults& aResults);

		void SetVsync(bool abEnabled) { mbVsync = abEnabled; }
		bool IsInitialized() const { return mbInitialized; }
		/** Native teardown remains legal after Shutdown stops accepting frames but
		 * before all externally owned render targets and mappings are released. */
		bool IsNativeContextAlive() const
		{
			return mbLibraryInitialized && mpContext != NULL;
		}
		bool IsFrameActive() const { return mbFrameActive; }
		bool IsDisplaySceneActive() const
		{
			return mbFrameActive && mbSceneActive && mbActiveSceneIsDisplay;
		}
		unsigned int GetActiveSceneWidth() const { return mlActiveSceneWidth; }
		unsigned int GetActiveSceneHeight() const { return mlActiveSceneHeight; }
		unsigned int GetSceneCountForPreview() const { return mlSceneCount; }
		unsigned int GetDisplaySceneCountForPreview() const
		{
			return mlDisplaySceneCount;
		}
		unsigned int GetOffscreenSceneCountForPreview() const
		{
			return mlOffscreenSceneCount;
		}
		const char* GetLastError() const { return msLastError; }
		int GetLastErrorCode() const { return mlLastErrorCode; }

		SceGxmContext* GetNativeContext() const { return mpContext; }
		SceGxmShaderPatcher* GetShaderPatcher() const { return mpShaderPatcher; }
		unsigned int GetLiveMeshCountForPreview() const
		{
			return mlLiveMeshCount;
		}
		unsigned int GetLiveTextureCountForPreview() const
		{
			return mlLiveTextureCount;
		}
		unsigned int GetDeferredTextureCountForPreview() const
		{
			return mlDeferredTextureCount;
		}
		unsigned int GetDeferredForwardMeshCountForPreview() const
		{
			return mlDeferredForwardMeshCount;
		}
		unsigned int GetLastDynamicVertexWaitUsForPreview() const
		{
			return mlLastDynamicVertexWaitUs;
		}
		unsigned int GetLastDisplayQueueWaitUsForPreview() const
		{
			return mlLastDisplayQueueWaitUs;
		}
		unsigned int GetLastSceneCountForPreview() const
		{
			return mlLastSceneCount;
		}
		unsigned int GetLastDisplaySceneCountForPreview() const
		{
			return mlLastDisplaySceneCount;
		}
		unsigned int GetLastOffscreenSceneCountForPreview() const
		{
			return mlLastOffscreenSceneCount;
		}

	private:
		struct cMemoryBlock
		{
			SceUID mUid;
			void* mpAddress;
			unsigned int mlSize;
		};

		struct cDisplayCallbackData
		{
			void* mpAddress;
			unsigned int mbWaitVblank;
		};

		struct cClearVertex
		{
			float x;
			float y;
		};

		struct cColorVertex
		{
			float x;
			float y;
			unsigned char r;
			unsigned char g;
			unsigned char b;
			unsigned char a;
		};

		bool AllocateMappedMemory(const char* apName, int alType,
			unsigned int alSize, unsigned int alAttributes,
			cMemoryBlock& aBlock);
		bool AllocateVertexUsse(const char* apName, unsigned int alSize,
			cMemoryBlock& aBlock, unsigned int& alOffset);
		bool AllocateFragmentUsse(const char* apName, unsigned int alSize,
			cMemoryBlock& aBlock, unsigned int& alOffset);
		static void ResetMemoryBlock(cMemoryBlock& aBlock);
		void FreeMappedMemory(cMemoryBlock& aBlock);
		void FreeVertexUsse(cMemoryBlock& aBlock);
		void FreeFragmentUsse(cMemoryBlock& aBlock);

		bool Fail(const char* apOperation, int alResult);
		bool ReportError(const char* apOperation, int alResult);
		bool AllocateTextureArenaSlice(unsigned int alByteSize,
			cVitaGxmDeferredTexture*& apRecord, SceUID& aUid,
			void*& apPixels, unsigned int& alAllocationSize);
		bool ReturnTextureArenaSlice(cVitaGxmDeferredTexture* apRecord);
		bool AllocateDedicatedTextureStorage(unsigned int alByteSize,
			cVitaGxmDeferredTexture*& apRecord, SceUID& aUid,
			void*& apPixels, unsigned int& alAllocationSize);
		bool ReleaseTextureStorage(cVitaGxmDeferredTexture* apRecord);
		bool TextureStorageMatches(const cVitaGxmTexture2D& aTexture,
			const cVitaGxmDeferredTexture* apRecord) const;
		bool ReleaseTextureArenaPages();
		bool RetryDeferredTextureRetirements();
		void ResetTextureHandle(cVitaGxmTexture2D& aTexture);
		bool RetryDeferredForwardMeshRetirements();
		bool ReleaseDeferredForwardMesh(
			cVitaGxmDeferredForwardMesh& aRecord);
		void ResetForwardMeshHandle(cVitaGxmForwardMesh& aMesh);
		void PrepareImmediateRetirement();
		bool RegisterFrameBufferResource();
		bool UnregisterFrameBufferResource();
		bool RegisterDepthStencilResource();
		bool UnregisterDepthStencilResource();
		int BeginNativeScene(const SceGxmRenderTarget* apRenderTarget,
			SceGxmSyncObject* apFragmentSyncObject,
			const SceGxmColorSurface* apColorSurface,
			const SceGxmDepthStencilSurface* apDepthStencilSurface,
			unsigned int alWidth, unsigned int alHeight,
			bool abDisplayScene);
		int EndNativeScene(
			const SceGxmNotification* apVertexNotification = NULL);
		bool PrepareLogicalFrame();
		bool ActiveSceneStateIsConsistent() const;
		int WaitForDynamicVertexArena(unsigned int alDisplaySlot);
		void DisableNativeVisibilityTest();
		bool AbortActiveVisibilityBatch(const char* apOperation);
		void ResetActiveSceneDefaults(unsigned int alWidth,
			unsigned int alHeight);
		void ResetActiveSceneTracking();
		void ResetLogicalFrameTracking();
		void AbandonLogicalFrame();
		void* AllocateDynamicVertices(unsigned int alSize,
			unsigned int alAlignment);
		static void DisplayCallback(const void* apCallbackData);
		static void* PatcherHostAlloc(void* apUserData, unsigned int alSize);
		static void PatcherHostFree(void* apUserData, void* apMemory);

		bool mbLibraryInitialized;
		bool mbInitialized;
		bool mbFrameActive;
		bool mbSceneActive;
		bool mbActiveSceneIsDisplay;
		bool mbDisplayPresented;
		bool mbVsync;
		unsigned int mlActiveSceneWidth;
		unsigned int mlActiveSceneHeight;
		unsigned int mlSceneCount;
		unsigned int mlDisplaySceneCount;
		unsigned int mlOffscreenSceneCount;
		unsigned int mlLastDynamicVertexWaitUs;
		unsigned int mlLastDisplayQueueWaitUs;
		unsigned int mlLastSceneCount;
		unsigned int mlLastDisplaySceneCount;
		unsigned int mlLastOffscreenSceneCount;
		int mlLastErrorCode;
		char msLastError[192];

		SceGxmContext* mpContext;
		void* mpContextHostMemory;
		SceGxmRenderTarget* mpRenderTarget;
		const SceGxmRenderTarget* mpActiveRenderTarget;
		SceGxmSyncObject* mpActiveFragmentSyncObject;
		const SceGxmColorSurface* mpActiveColorSurface;
		const SceGxmDepthStencilSurface* mpActiveDepthStencilSurface;
		SceGxmShaderPatcher* mpShaderPatcher;

		cMemoryBlock mVdmRingBuffer;
		cMemoryBlock mVertexRingBuffer;
		cMemoryBlock mFragmentRingBuffer;
		cMemoryBlock mFragmentUsseRingBuffer;
		cMemoryBlock mPatcherBuffer;
		cMemoryBlock mPatcherVertexUsse;
		cMemoryBlock mPatcherFragmentUsse;
		cMemoryBlock mDepthBuffer;
		cMemoryBlock mStencilBuffer;
		cMemoryBlock mClearVertices;
		cMemoryBlock mClearIndices;
		cMemoryBlock mGuiQuadIndices;
		cMemoryBlock mVisibilityBuffer;
		SceGxmNotification mVisibilityNotification;
		cVitaGxmVisibilityBatchPolicy mVisibilityBatchPolicy;
		cMemoryBlock mvDynamicVertices[kDisplayBufferCount];
		unsigned int mvDynamicVertexOffsets[kDisplayBufferCount];
		SceGxmNotification
			mvDynamicVertexNotifications[kDisplayBufferCount];
		bool mvDynamicVertexNotificationPending[kDisplayBufferCount];

		cMemoryBlock mvDisplayBuffers[kDisplayBufferCount];
		SceGxmColorSurface mvDisplaySurfaces[kDisplayBufferCount];
		SceGxmSyncObject* mvDisplaySync[kDisplayBufferCount];
		SceGxmDepthStencilSurface mDepthSurface;
		unsigned int mlFrontBufferIndex;
		unsigned int mlBackBufferIndex;
		cDisplayCallbackData mDisplayCallbackData;

		SceGxmShaderPatcherId mClearVertexProgramId;
		SceGxmShaderPatcherId mClearFragmentProgramId;
		bool mbClearVertexRegistered;
		bool mbClearFragmentRegistered;
		SceGxmVertexProgram* mpClearVertexProgram;
		SceGxmFragmentProgram* mpClearFragmentProgram;
		SceGxmFragmentProgram* mpDepthClearFragmentProgram;
		const SceGxmProgramParameter* mpClearColorParameter;

		SceGxmShaderPatcherId mColorVertexProgramId;
		SceGxmShaderPatcherId mColorFragmentProgramId;
		bool mbColorVertexRegistered;
		bool mbColorFragmentRegistered;
		SceGxmVertexProgram* mpColorVertexProgram;
		SceGxmFragmentProgram* mpStencilMaskFragmentProgram;
		SceGxmFragmentProgram*
			mvColorFragmentPrograms[eVitaGxmGuiBlend_Count];
		const SceGxmProgramParameter* mpColorWvpParameter;

		SceGxmShaderPatcherId mTextureVertexProgramId;
		SceGxmShaderPatcherId mTextureFragmentProgramId;
		bool mbTextureVertexRegistered;
		bool mbTextureFragmentRegistered;
		SceGxmVertexProgram* mpTextureVertexProgram;
		SceGxmFragmentProgram*
			mvTextureFragmentPrograms[eVitaGxmGuiBlend_Count];
		const SceGxmProgramParameter* mpTextureWvpParameter;
		unsigned int mlTextureSamplerIndex;
		unsigned int mlLiveTextureCount;
		unsigned int mlDeferredTextureCount;
		cVitaGxmDeferredTexture* mpDeferredTextureRetirements;
		cVitaGxmTextureArenaPage* mpTextureArenaPages;

		SceGxmShaderPatcherId mMeshVertexProgramId;
		SceGxmShaderPatcherId mMeshFragmentProgramId;
		bool mbMeshVertexRegistered;
		bool mbMeshFragmentRegistered;
		SceGxmVertexProgram* mpMeshVertexProgram;
		SceGxmFragmentProgram* mpMeshFragmentProgram;
		const SceGxmProgramParameter* mpMeshWvpParameter;
		unsigned int mlMeshSamplerIndex;
		unsigned int mlLiveMeshCount;
		unsigned int mlDeferredForwardMeshCount;
		cVitaGxmDeferredForwardMesh* mpDeferredForwardMeshRetirements;
		cVitaGxmRetirementBatchPolicy mRetirementBatchPolicy;
		unsigned int mlLiveFrameBufferCount;
		unsigned int mlLiveDepthStencilCount;
		float mfOrthoMatrix[16];

		friend class cFrameBufferVitaGxm;
		friend class cDepthStencilBufferVitaGxm;

		// This owner predates the engine's universal C++11 baseline. Keep copy
		// operations private and undefined so older Vita builds reject copies too.
		cVitaGxmContext(const cVitaGxmContext&);
		cVitaGxmContext& operator=(const cVitaGxmContext&);
	};
}

#endif // HPL2_VITA
#endif // HPL_VITA_GXM_CONTEXT_H
