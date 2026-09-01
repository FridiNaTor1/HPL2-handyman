/*
 * Copyright © 2026 HPL2-handyman contributors
 *
 * This file is part of Amnesia: The Dark Descent.
 *
 * Amnesia: The Dark Descent is free software: you can redistribute it and/or
 * modify it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or (at your
 * option) any later version.
 */

#ifndef HPL_GPU_PROGRAM_VITA_GXM_H
#define HPL_GPU_PROGRAM_VITA_GXM_H

#if defined(HPL2_VITA)

#include "graphics/GPUProgram.h"
#include "impl/VitaGxmForwardProgramPolicy.h"
#include "impl/VitaGxmPipelineKey.h"
#include "impl/VitaGxmUniformBufferPolicy.h"

#include <psp2/gxm.h>

#include <stdint.h>
#include <vector>

namespace hpl
{
	class cGpuShaderVitaGxm;
	class cVitaGxmContext;

	/*
	 * State which GXM bakes into a patched fragment program. A renderer may
	 * request this value on every draw; cGpuProgramVitaGxm retains one patched
	 * variant for each distinct state.
	 */
	struct cVitaGxmFragmentProgramState
	{
		cVitaGxmFragmentProgramState();

		SceGxmOutputRegisterFormat mOutputFormat;
		SceGxmMultisampleMode mMultisampleMode;
		uint8_t mlColorMask;
		bool mbBlendEnabled;
		SceGxmBlendFunc mColorFunction;
		SceGxmBlendFactor mColorSourceFactor;
		SceGxmBlendFactor mColorDestinationFactor;
		SceGxmBlendFunc mAlphaFunction;
		SceGxmBlendFactor mAlphaSourceFactor;
		SceGxmBlendFactor mAlphaDestinationFactor;
	};

	/*
	 * Linked native-GXM counterpart of HPL's mutable GPU-program interface.
	 *
	 * GXM has no mutable uniform locations or independently mutable blend state.
	 * This object therefore keeps a bounded CPU image of every reflected default
	 * uniform and lazily patches fragment variants for the requested render
	 * state. The attached cGpuShaderVitaGxm objects must outlive this program,
	 * matching iGpuProgram's existing shader lifetime contract.
	 */
	class cGpuProgramVitaGxm : public iGpuProgram
	{
	public:
		cGpuProgramVitaGxm(const tString& asName,
			cVitaGxmContext& aContext);
		~cGpuProgramVitaGxm() override;

		bool Link() override;
		void Bind() override;
		void UnBind() override;
		bool CanAccessAPIMatrix() override { return false; }

		bool SetSamplerToUnit(const tString& asSamplerName,
			int alUnit) override;
		int GetVariableId(const tString& asName) override;
		bool GetVariableAsId(const tString& asName, int alId) override;

		bool SetInt(int alVarId, int alX) override;
		bool SetFloat(int alVarId, float afX) override;
		bool SetVec2f(int alVarId, float afX, float afY) override;
		bool SetVec3f(int alVarId, float afX, float afY,
			float afZ) override;
		bool SetVec4f(int alVarId, float afX, float afY,
			float afZ, float afW) override;
		bool SetMatrixf(int alVarId, const cMatrixf& aMatrix) override;
		bool SetMatrixf(int alVarId, eGpuShaderMatrix aType,
			eGpuShaderMatrixOp aOperation) override;

		bool IsLinked() const { return mbLinked; }
		eVitaGxmForwardProgram GetForwardProgram() const
		{
			return mForwardProgram;
		}
		SceGxmVertexProgram *GetVertexProgram() const
		{
			return mpVertexProgram;
		}
		/** Monotonic identity for this instance's current linked native objects.
		 * It changes across relinks and teardown attempts so low-level pointer
		 * caches cannot mistake allocator address reuse for the same program. */
		uint64_t GetNativeGeneration() const
		{
			return mlNativeGeneration;
		}
		const SceGxmProgram *GetRawVertexProgram() const
		{
			return mpVertexRaw;
		}
		const SceGxmProgram *GetRawFragmentProgram() const
		{
			return mpFragmentRaw;
		}

		/* Caller sets both patched programs before reserving their default
		 * uniform buffers. The values copied here remain owned by this object. */
		bool PrepareUniformBuffers(SceGxmContext *apContext) const;
		SceGxmFragmentProgram *GetOrCreateFragmentProgram(
			const cVitaGxmFragmentProgramState& aState);

		unsigned int GetSamplerBindingCount() const;
		bool GetSamplerBinding(unsigned int alIndex,
			unsigned int& alTextureUnit, unsigned int& alResourceIndex,
			bool& abCube) const;

		/* Compatibility matrices are supplied by the native low-level renderer,
		 * not by an implicit graphics API matrix stack. Both 4x4 and the forward
		 * shader's 3x3 normal matrix are accepted by reflected shape. */
		bool SetBuiltInMatrix(const tString& asName,
			const cMatrixf& aMatrix);
		/** Writes the reflected compatibility matrices without repeating string
		 * and contract lookups for every submitted mesh. The normal matrix may be
		 * omitted only when this linked program does not declare one. */
		bool SetBuiltInMatrices(const cMatrixf& aModelViewProjection,
			const cMatrixf& aModelView, const cMatrixf* apNormalMatrix);
		bool UsesBuiltInNormalMatrix() const
		{
			return mlBuiltInNormalMatrixUniform >= 0;
		}

		/* Explicitly releases patched programs before attached shader storage is
		 * destroyed. It is retryable if the patcher reports a transient failure. */
		bool DestroyNativeObjects();

		static cGpuProgramVitaGxm *GetCurrentProgram()
		{
			return mpCurrentProgram;
		}

	private:
		struct cUniformSlot
		{
			cUniformSlot();

			tString msName;
			eVitaGxmForwardStage mStage;
			eVitaGxmForwardValueShape mShape;
			cVitaGxmPackedUniformLayout mPackedLayout;
		};

		struct cParameterSlot
		{
			cParameterSlot();
			cParameterSlot(const tString& asName, int alUniformIndex);

			tString msName;
			int mlUniformIndex;
		};

		struct cSamplerBinding
		{
			tString msName;
			uint32_t mlTextureUnit;
			uint32_t mlResourceIndex;
			bool mbCube;
		};

		struct cFragmentVariant
		{
			cVitaGxmFragmentProgramKey mKey;
			SceGxmFragmentProgram *mpProgram;
		};

		bool ReflectAndValidate();
		bool CreateFixedVertexProgram();
		int FindUniform(const tString& asName) const;
		bool WriteParameter(int alVarId,
			eVitaGxmForwardValueShape aExpectedShape,
			const float *apValues, uint32_t alValueCount);
		bool WriteMatrix(int alUniformIndex, const cMatrixf& aMatrix);
		bool MakeFragmentKey(const cVitaGxmFragmentProgramState& aState,
			cVitaGxmFragmentProgramKey& aKey) const;
		void ResetLinkState();

		cVitaGxmContext *mpContextOwner;
		SceGxmShaderPatcher *mpPatcher;
		const SceGxmProgram *mpVertexRaw;
		const SceGxmProgram *mpFragmentRaw;
		SceGxmShaderPatcherId mVertexProgramId;
		SceGxmShaderPatcherId mFragmentProgramId;
		bool mbVertexRegistered;
		bool mbFragmentRegistered;
		SceGxmVertexProgram *mpVertexProgram;
		bool mbLinked;
		uint64_t mlNativeGeneration;
		eVitaGxmForwardProgram mForwardProgram;
		int mlBuiltInModelViewProjectionUniform;
		int mlBuiltInModelViewUniform;
		int mlBuiltInNormalMatrixUniform;

		std::vector<cUniformSlot> mvUniforms;
		std::vector<cParameterSlot> mvParameters;
		std::vector<cSamplerBinding> mvSamplerBindings;
		std::vector<cFragmentVariant> mvFragmentVariants;
		std::vector<float> mvVertexDefaultUniformBuffer;
		std::vector<float> mvFragmentDefaultUniformBuffer;

		static cGpuProgramVitaGxm *mpCurrentProgram;

		cGpuProgramVitaGxm(const cGpuProgramVitaGxm&);
		cGpuProgramVitaGxm& operator=(const cGpuProgramVitaGxm&);
	};
}

#endif // HPL2_VITA

#endif // HPL_GPU_PROGRAM_VITA_GXM_H
