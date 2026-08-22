/*
 * Native GXM bring-up application. This intentionally does not initialize
 * vitaGL or vitaShaRK. It validates precompiled shader patching, RGBA texture
 * upload, indexed static geometry, D24 depth testing, UV sampling, alpha
 * blending and per-frame vertex data. Press START to exit.
 */

#include "impl/LowLevelGraphicsVitaGxm.h"

#include <psp2/ctrl.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>

#include <math.h>
#include <new>
#include <stdio.h>
#include <string.h>

#ifndef HPL2_VITA_GXM_SMOKE_FRAME_LIMIT
#define HPL2_VITA_GXM_SMOKE_FRAME_LIMIT 0
#endif
#ifndef HPL2_VITA_GXM_SMOKE_TEARDOWN_LEVEL
#define HPL2_VITA_GXM_SMOKE_TEARDOWN_LEVEL 3
#endif
#ifndef HPL2_VITA_GXM_SMOKE_TEXTURE_FORMAT_PROOF
#define HPL2_VITA_GXM_SMOKE_TEXTURE_FORMAT_PROOF 0
#endif
#ifndef HPL2_VITA_GXM_SMOKE_TEXTURE_FORMAT_PROOF_SCALE
#define HPL2_VITA_GXM_SMOKE_TEXTURE_FORMAT_PROOF_SCALE 1
#endif
#ifndef HPL2_VITA_GXM_SMOKE_TEXTURE_FORMAT_PROOF_FILLER_PAIRS
#define HPL2_VITA_GXM_SMOKE_TEXTURE_FORMAT_PROOF_FILLER_PAIRS 0
#endif

namespace {
	const unsigned int kCheckerSize = 64;
	unsigned char gvCheckerPixels[kCheckerSize * kCheckerSize * 4];

	void LogStage(const char* apStage)
	{
		printf("[gxm-smoke] %s\n", apStage);
		fflush(stdout);
	}

	float TriangleWave(unsigned int alFrame, unsigned int alPeriod,
		float afMinimum, float afMaximum)
	{
		const unsigned int phase = alFrame % alPeriod;
		const unsigned int half = alPeriod / 2;
		const float unit = phase < half
			? static_cast<float>(phase) / static_cast<float>(half)
			: static_cast<float>(alPeriod - phase) / static_cast<float>(half);
		return afMinimum + (afMaximum - afMinimum) * unit;
	}

	void FillCheckerTextureBgra()
	{
		for(unsigned int y = 0; y < kCheckerSize; ++y)
		{
			for(unsigned int x = 0; x < kCheckerSize; ++x)
			{
				unsigned char* pPixel =
					&gvCheckerPixels[(y * kCheckerSize + x) * 4];
				const bool alternate =
					((((x / 8) ^ (y / 8)) & 1u) != 0);
				unsigned char red = 0;
				unsigned char green = 0;
				unsigned char blue = 0;
				if(x < kCheckerSize / 2 && y < kCheckerSize / 2)
				{
					red = 255; green = alternate ? 96 : 16; blue = 16;
				}
				else if(x >= kCheckerSize / 2 && y < kCheckerSize / 2)
				{
					red = 16; green = 255; blue = alternate ? 96 : 16;
				}
				else if(x < kCheckerSize / 2)
				{
					red = alternate ? 96 : 16; green = 16; blue = 255;
				}
				else
				{
					const unsigned char value = alternate ? 255 : 40;
					red = value; green = value; blue = value;
				}
				pPixel[0] = blue;
				pPixel[1] = green;
				pPixel[2] = red;
				pPixel[3] = 255;
			}
		}
	}

#if HPL2_VITA_GXM_SMOKE_TEXTURE_FORMAT_PROOF
	const unsigned int kProofSquareWidth =
		256 * HPL2_VITA_GXM_SMOKE_TEXTURE_FORMAT_PROOF_SCALE;
	const unsigned int kProofSquareHeight =
		256 * HPL2_VITA_GXM_SMOKE_TEXTURE_FORMAT_PROOF_SCALE;
	const unsigned int kProofRectangleWidth =
		256 * HPL2_VITA_GXM_SMOKE_TEXTURE_FORMAT_PROOF_SCALE;
	const unsigned int kProofRectangleHeight =
		512 * HPL2_VITA_GXM_SMOKE_TEXTURE_FORMAT_PROOF_SCALE;

	struct cTextureFormatProof
	{
		hpl::cVitaGxmTexture2D mSquareRgba8;
		hpl::cVitaGxmTexture2D mSquareBc1;
		hpl::cVitaGxmTexture2D mRectangleRgba8;
		hpl::cVitaGxmTexture2D mRectangleBc1;
	};

	unsigned short ProofColor565(unsigned int alBlockX,
		unsigned int alBlockY, unsigned int alBlockWidth,
		unsigned int alBlockHeight, unsigned int alSeed)
	{
		// Give each optional filler pair a distinct source hash. This prevents an
		// emulator texture cache from collapsing all pressure-test allocations to
		// one identical image while keeping the RGBA8 and BC1 members pixel-equal.
		if(alSeed != 0 && alBlockX == 1 && alBlockY == 1)
			return static_cast<unsigned short>(0x8000u | (alSeed & 0x7ffu));
		// Every source block is a single exact RGB565 endpoint. The border and
		// diagonal provide unambiguous orientation markers, while the interior
		// makes block-row or tile-order corruption immediately visible.
		if(alBlockX == 0) return 0xF800u; // red: left
		if(alBlockX + 1 == alBlockWidth) return 0xFFE0u; // yellow: right
		if(alBlockY == 0) return 0x07E0u; // green: top
		if(alBlockY + 1 == alBlockHeight) return 0x001Fu; // blue: bottom
		if((alBlockX * alBlockHeight) / alBlockWidth == alBlockY)
			return 0xF81Fu; // magenta diagonal
		static const unsigned short palette[7] = {
			0xF800u, 0x07E0u, 0x001Fu, 0xFFE0u,
			0xF81Fu, 0x07FFu, 0xFFFFu
		};
		const unsigned int coarseX = alBlockX / 2u;
		const unsigned int coarseY = alBlockY / 2u;
		return palette[(coarseX + coarseY * 3u +
			((coarseX ^ coarseY) & 3u)) % 7u];
	}

	void ExpandProofColor565(unsigned short alColor,
		unsigned char& alRed, unsigned char& alGreen,
		unsigned char& alBlue)
	{
		const unsigned int red = (alColor >> 11) & 31u;
		const unsigned int green = (alColor >> 5) & 63u;
		const unsigned int blue = alColor & 31u;
		alRed = static_cast<unsigned char>((red << 3) | (red >> 2));
		alGreen = static_cast<unsigned char>((green << 2) | (green >> 4));
		alBlue = static_cast<unsigned char>((blue << 3) | (blue >> 2));
	}

	void FillTextureFormatProof(unsigned int alWidth,
		unsigned int alHeight, unsigned char* apRgba8,
		unsigned char* apBc1, unsigned int alSeed)
	{
		const unsigned int blockWidth = alWidth / 4u;
		const unsigned int blockHeight = alHeight / 4u;
		for(unsigned int blockY = 0; blockY < blockHeight; ++blockY)
		{
			for(unsigned int blockX = 0; blockX < blockWidth; ++blockX)
			{
				const unsigned short color = ProofColor565(blockX, blockY,
					blockWidth, blockHeight, alSeed);
				unsigned char* pBlock =
					apBc1 + (blockY * blockWidth + blockX) * 8u;
				pBlock[0] = static_cast<unsigned char>(color & 0xffu);
				pBlock[1] = static_cast<unsigned char>(color >> 8);
				// Endpoint one is black and every selector is zero. Since every
				// authored endpoint is nonzero, this is opaque four-color BC1.
				pBlock[2] = 0;
				pBlock[3] = 0;
				pBlock[4] = 0;
				pBlock[5] = 0;
				pBlock[6] = 0;
				pBlock[7] = 0;

				unsigned char red = 0;
				unsigned char green = 0;
				unsigned char blue = 0;
				ExpandProofColor565(color, red, green, blue);
				for(unsigned int localY = 0; localY < 4; ++localY)
				{
					for(unsigned int localX = 0; localX < 4; ++localX)
					{
						unsigned char* pPixel = apRgba8 +
							(((blockY * 4u + localY) * alWidth +
							(blockX * 4u + localX)) * 4u);
						pPixel[0] = red;
						pPixel[1] = green;
						pPixel[2] = blue;
						pPixel[3] = 255;
					}
				}
			}
		}
	}

	unsigned int ProofHashBytes(const unsigned char* apBytes,
		unsigned int alByteCount)
	{
		unsigned int hash = 2166136261u;
		for(unsigned int i = 0; i < alByteCount; ++i)
		{
			hash ^= apBytes[i];
			hash *= 16777619u;
		}
		return hash;
	}

	unsigned int ProofDecodedBc1Hash(unsigned int alWidth,
		unsigned int alHeight, const unsigned char* apBc1)
	{
		unsigned int hash = 2166136261u;
		const unsigned int blockWidth = alWidth / 4u;
		for(unsigned int y = 0; y < alHeight; ++y)
		{
			for(unsigned int x = 0; x < alWidth; ++x)
			{
				const unsigned char* pBlock = apBc1 +
					(((y / 4u) * blockWidth + x / 4u) * 8u);
				const unsigned short color = static_cast<unsigned short>(
					pBlock[0] | (static_cast<unsigned short>(pBlock[1]) << 8));
				unsigned char rgba[4];
				ExpandProofColor565(color, rgba[0], rgba[1], rgba[2]);
				rgba[3] = 255;
				for(unsigned int component = 0; component < 4; ++component)
				{
					hash ^= rgba[component];
					hash *= 16777619u;
				}
			}
		}
		return hash;
	}

	bool CreateTextureFormatProofPair(hpl::cVitaGxmContext& aContext,
		unsigned int alWidth, unsigned int alHeight,
		hpl::cVitaGxmTexture2D& aRgba8Texture,
		hpl::cVitaGxmTexture2D& aBc1Texture, bool abLogHashes = true,
		unsigned int alSeed = 0)
	{
		const unsigned int rgbaByteSize = alWidth * alHeight * 4u;
		const unsigned int bc1ByteSize = alWidth * alHeight / 2u;
		unsigned char* pRgba8 =
			static_cast<unsigned char*>(malloc(rgbaByteSize));
		unsigned char* pBc1 =
			static_cast<unsigned char*>(malloc(bc1ByteSize));
		if(pRgba8 == NULL || pBc1 == NULL)
		{
			free(pBc1);
			free(pRgba8);
			return false;
		}
		FillTextureFormatProof(alWidth, alHeight, pRgba8, pBc1, alSeed);
		const unsigned int rgbaHash = ProofHashBytes(pRgba8, rgbaByteSize);
		const unsigned int decodedBc1Hash =
			ProofDecodedBc1Hash(alWidth, alHeight, pBc1);
		if(abLogHashes)
		{
			printf("[gxm-smoke] texture-format-proof source=%ux%u "
				"rgba-fnv=%08x decoded-bc1-fnv=%08x\n",
				alWidth, alHeight, rgbaHash, decodedBc1Hash);
			fflush(stdout);
		}
		if(rgbaHash != decodedBc1Hash)
		{
			free(pBc1);
			free(pRgba8);
			return false;
		}

		bool result = aContext.CreateTexture2D(aRgba8Texture,
			alWidth, alHeight, hpl::eVitaGxmTextureSource_RGBA8, pRgba8);
		if(result)
		{
			const hpl::cVitaGxmCompressedMipView level = {
				pBc1, bc1ByteSize
			};
			result = aContext.CreateCompressedTexture2D(aBc1Texture,
				alWidth, alHeight, hpl::eVitaGxmBlockCompression_BC1,
				&level, 1);
		}
		free(pBc1);
		free(pRgba8);
		return result;
	}

	void DestroyTextureFormatProof(hpl::cVitaGxmContext& aContext,
		cTextureFormatProof& aProof)
	{
		aContext.DestroyTexture(aProof.mRectangleBc1);
		aContext.DestroyTexture(aProof.mRectangleRgba8);
		aContext.DestroyTexture(aProof.mSquareBc1);
		aContext.DestroyTexture(aProof.mSquareRgba8);
	}

	void DestroyTextureFormatProofFillers(hpl::cVitaGxmContext& aContext,
		cTextureFormatProof* apFillers, unsigned int alCount)
	{
		if(apFillers == NULL) return;
		for(unsigned int filler = 0; filler < alCount; ++filler)
			DestroyTextureFormatProof(aContext, apFillers[filler]);
		delete[] apFillers;
	}

	bool DrawTextureFormatProof(hpl::cVitaGxmContext& aContext,
		const cTextureFormatProof& aProof)
	{
		// Left to right: square RGBA8, square BC1, 1:2 RGBA8, 1:2 BC1.
		// Each pair uses identical vertices, UVs and output size. The source-size
		// scale is configurable so the same proof can cover production-sized
		// descriptors without changing its on-screen comparison geometry.
		return aContext.DrawTexturedQuad(aProof.mSquareRgba8,
			16.0f, 64.0f, 256.0f, 256.0f, 0.0f, 0.0f, 1.0f, 1.0f,
			255, 255, 255, 255, hpl::eVitaGxmGuiBlend_Replace) &&
			aContext.DrawTexturedQuad(aProof.mSquareBc1,
				288.0f, 64.0f, 256.0f, 256.0f, 0.0f, 0.0f, 1.0f, 1.0f,
				255, 255, 255, 255, hpl::eVitaGxmGuiBlend_Replace) &&
			aContext.DrawTexturedQuad(aProof.mRectangleRgba8,
				640.0f, 64.0f, 128.0f, 256.0f, 0.0f, 0.0f, 1.0f, 1.0f,
				255, 255, 255, 255, hpl::eVitaGxmGuiBlend_Replace) &&
			aContext.DrawTexturedQuad(aProof.mRectangleBc1,
				800.0f, 64.0f, 128.0f, 256.0f, 0.0f, 0.0f, 1.0f, 1.0f,
				255, 255, 255, 255, hpl::eVitaGxmGuiBlend_Replace);
	}

	int RunTextureFormatProof(hpl::cVitaGxmContext& aContext)
	{
		cTextureFormatProof* pFillers = NULL;
#if HPL2_VITA_GXM_SMOKE_TEXTURE_FORMAT_PROOF_FILLER_PAIRS != 0
		pFillers = new(std::nothrow) cTextureFormatProof[
			HPL2_VITA_GXM_SMOKE_TEXTURE_FORMAT_PROOF_FILLER_PAIRS];
		if(pFillers == NULL)
		{
			LogStage("texture-format proof filler handle allocation failed");
			aContext.Shutdown();
			return 2;
		}
		for(unsigned int filler = 0;
			filler < HPL2_VITA_GXM_SMOKE_TEXTURE_FORMAT_PROOF_FILLER_PAIRS;
			++filler)
		{
			if(!CreateTextureFormatProofPair(aContext, 256, 256,
				pFillers[filler].mSquareRgba8,
				pFillers[filler].mSquareBc1, false, filler + 1u))
			{
				DestroyTextureFormatProofFillers(aContext, pFillers, filler + 1u);
				printf("Native GXM texture-format filler %u creation failed: %s\n",
					filler, aContext.GetLastError());
				aContext.Shutdown();
				return 2;
			}
		}
		printf("[gxm-smoke] texture-format proof allocated %u filler "
			"RGBA8/BC1 pairs before visible descriptors\n",
			static_cast<unsigned int>(
				HPL2_VITA_GXM_SMOKE_TEXTURE_FORMAT_PROOF_FILLER_PAIRS));
		fflush(stdout);
#endif
		cTextureFormatProof proof;
		if(!CreateTextureFormatProofPair(aContext,
			kProofSquareWidth, kProofSquareHeight,
			proof.mSquareRgba8, proof.mSquareBc1) ||
			!CreateTextureFormatProofPair(aContext,
				kProofRectangleWidth, kProofRectangleHeight,
				proof.mRectangleRgba8, proof.mRectangleBc1))
		{
			printf("Native GXM texture-format proof creation failed: %s\n",
				aContext.GetLastError());
			DestroyTextureFormatProof(aContext, proof);
			DestroyTextureFormatProofFillers(aContext, pFillers,
				HPL2_VITA_GXM_SMOKE_TEXTURE_FORMAT_PROOF_FILLER_PAIRS);
			aContext.Shutdown();
			sceKernelDelayThread(5 * 1000 * 1000);
			return 2;
		}
		printf("[gxm-smoke] texture-format proof ready: %ux%u RGBA8 | "
			"%ux%u BC1 | %ux%u RGBA8 | %ux%u BC1\n",
			kProofSquareWidth, kProofSquareHeight,
			kProofSquareWidth, kProofSquareHeight,
			kProofRectangleWidth, kProofRectangleHeight,
			kProofRectangleWidth, kProofRectangleHeight);
		fflush(stdout);

		unsigned int frame = 0;
		bool running = true;
		while(running)
		{
			SceCtrlData pad;
			pad.buttons = 0;
			if(sceCtrlPeekBufferPositive(0, &pad, 1) > 0 &&
				(pad.buttons & SCE_CTRL_START) != 0)
				running = false;
			if(!aContext.BeginFrame() ||
				!aContext.Clear(0.015f, 0.02f, 0.035f, 1.0f) ||
				!aContext.ClearDepth(1.0f))
			{
				printf("Native GXM texture-format proof frame failed: %s\n",
					aContext.GetLastError());
				aContext.WaitIdle();
				DestroyTextureFormatProof(aContext, proof);
				DestroyTextureFormatProofFillers(aContext, pFillers,
					HPL2_VITA_GXM_SMOKE_TEXTURE_FORMAT_PROOF_FILLER_PAIRS);
				aContext.Shutdown();
				sceKernelDelayThread(5 * 1000 * 1000);
				return 4;
			}
			bool drawsSucceeded = true;
			for(unsigned int filler = 0;
				filler < HPL2_VITA_GXM_SMOKE_TEXTURE_FORMAT_PROOF_FILLER_PAIRS;
				++filler)
			{
				drawsSucceeded = drawsSucceeded &&
					aContext.DrawTexturedQuad(pFillers[filler].mSquareRgba8,
						0.0f, 0.0f, 1.0f, 1.0f) &&
					aContext.DrawTexturedQuad(pFillers[filler].mSquareBc1,
						1.0f, 0.0f, 1.0f, 1.0f);
			}
			if(!drawsSucceeded || !DrawTextureFormatProof(aContext, proof))
			{
				printf("Native GXM texture-format proof draw failed: %s\n",
					aContext.GetLastError());
				aContext.WaitIdle();
				DestroyTextureFormatProof(aContext, proof);
				DestroyTextureFormatProofFillers(aContext, pFillers,
					HPL2_VITA_GXM_SMOKE_TEXTURE_FORMAT_PROOF_FILLER_PAIRS);
				aContext.Shutdown();
				return 4;
			}
			if(!aContext.EndFrame() || aContext.IsFrameActive() ||
				aContext.GetLastErrorCode() < 0)
			{
				printf("Native GXM texture-format proof presentation failed: %s\n",
					aContext.GetLastError());
				aContext.WaitIdle();
				DestroyTextureFormatProof(aContext, proof);
				DestroyTextureFormatProofFillers(aContext, pFillers,
					HPL2_VITA_GXM_SMOKE_TEXTURE_FORMAT_PROOF_FILLER_PAIRS);
				aContext.Shutdown();
				sceKernelDelayThread(5 * 1000 * 1000);
				return 5;
			}
			++frame;
#if HPL2_VITA_GXM_SMOKE_FRAME_LIMIT != 0
			if(frame >= HPL2_VITA_GXM_SMOKE_FRAME_LIMIT)
				running = false;
#endif
		}

#if HPL2_VITA_GXM_SMOKE_TEARDOWN_LEVEL >= 1
		LogStage("texture-format proof teardown: WaitIdle begin");
		aContext.WaitIdle();
		LogStage("texture-format proof teardown: WaitIdle complete");
#endif
#if HPL2_VITA_GXM_SMOKE_TEARDOWN_LEVEL >= 2
		DestroyTextureFormatProof(aContext, proof);
		DestroyTextureFormatProofFillers(aContext, pFillers,
			HPL2_VITA_GXM_SMOKE_TEXTURE_FORMAT_PROOF_FILLER_PAIRS);
		LogStage("texture-format proof teardown: textures destroyed");
#endif
#if HPL2_VITA_GXM_SMOKE_TEARDOWN_LEVEL >= 3
		LogStage("texture-format proof teardown: context shutdown begin");
		aContext.Shutdown();
		LogStage("texture-format proof teardown: context shutdown complete");
#endif
		LogStage("texture-format proof teardown: sceKernelExitProcess begin");
		sceKernelExitProcess(0);
		return 0;
	}
#endif

	void MakeTopLeftOrtho(float afWidth, float afHeight, float* apMatrix)
	{
		memset(apMatrix, 0, 16 * sizeof(float));
		apMatrix[0] = 2.0f / afWidth;
		apMatrix[5] = -2.0f / afHeight;
		apMatrix[10] = -2.0f;
		apMatrix[12] = -1.0f;
		apMatrix[13] = 1.0f;
		apMatrix[14] = 1.0f;
		apMatrix[15] = 1.0f;
	}

	void MakeIdentity(float* apMatrix)
	{
		memset(apMatrix, 0, 16 * sizeof(float));
		apMatrix[0] = 1.0f;
		apMatrix[5] = 1.0f;
		apMatrix[10] = 1.0f;
		apMatrix[15] = 1.0f;
	}

	// GXM's proven shader upload layout is column-major. Do not replace these
	// helpers with a raw HPL cMatrixf copy; that engine type has different raw
	// translation indices.
	void MultiplyColumnMajor(const float* apLeft, const float* apRight,
		float* apResult)
	{
		float result[16];
		for(unsigned int column = 0; column < 4; ++column)
		{
			for(unsigned int row = 0; row < 4; ++row)
			{
				float value = 0.0f;
				for(unsigned int k = 0; k < 4; ++k)
					value += apLeft[k * 4 + row] *
						apRight[column * 4 + k];
				result[column * 4 + row] = value;
			}
		}
		memcpy(apResult, result, sizeof(result));
	}

	void MakeTranslation(float afX, float afY, float afZ, float* apMatrix)
	{
		MakeIdentity(apMatrix);
		apMatrix[12] = afX;
		apMatrix[13] = afY;
		apMatrix[14] = afZ;
	}

	void MakeRotationX(float afAngle, float* apMatrix)
	{
		MakeIdentity(apMatrix);
		const float cosine = cosf(afAngle);
		const float sine = sinf(afAngle);
		apMatrix[5] = cosine;
		apMatrix[6] = sine;
		apMatrix[9] = -sine;
		apMatrix[10] = cosine;
	}

	void MakeRotationY(float afAngle, float* apMatrix)
	{
		MakeIdentity(apMatrix);
		const float cosine = cosf(afAngle);
		const float sine = sinf(afAngle);
		apMatrix[0] = cosine;
		apMatrix[2] = -sine;
		apMatrix[8] = sine;
		apMatrix[10] = cosine;
	}

	void MakePerspective(float afVerticalFovRadians, float afAspect,
		float afNear, float afFar, float* apMatrix)
	{
		memset(apMatrix, 0, 16 * sizeof(float));
		const float scale = 1.0f / tanf(afVerticalFovRadians * 0.5f);
		apMatrix[0] = scale / afAspect;
		apMatrix[5] = scale;
		apMatrix[10] = (afFar + afNear) / (afNear - afFar);
		apMatrix[11] = -1.0f;
		apMatrix[14] = (2.0f * afFar * afNear) / (afNear - afFar);
	}

	void MakeCubeFaceTransform(unsigned int alFace, float* apMatrix)
	{
		float translation[16];
		float rotation[16];
		switch(alFace)
		{
		case 0:
			MakeTranslation(0.0f, 0.0f, 1.0f, apMatrix);
			return;
		case 1:
			MakeTranslation(0.0f, 0.0f, -1.0f, translation);
			MakeRotationY(3.141592654f, rotation);
			break;
		case 2:
			MakeTranslation(1.0f, 0.0f, 0.0f, translation);
			MakeRotationY(1.570796327f, rotation);
			break;
		case 3:
			MakeTranslation(-1.0f, 0.0f, 0.0f, translation);
			MakeRotationY(-1.570796327f, rotation);
			break;
		case 4:
			MakeTranslation(0.0f, 1.0f, 0.0f, translation);
			MakeRotationX(-1.570796327f, rotation);
			break;
		default:
			MakeTranslation(0.0f, -1.0f, 0.0f, translation);
			MakeRotationX(1.570796327f, rotation);
			break;
		}
		MultiplyColumnMajor(translation, rotation, apMatrix);
	}

	void MakeCubeFaceWvp(unsigned int alFrame, unsigned int alFace,
		float* apMatrix)
	{
		float projection[16];
		float translation[16];
		float rotationX[16];
		float rotationY[16];
		float face[16];
		float temporary0[16];
		float temporary1[16];
		MakePerspective(0.872664626f, 960.0f / 544.0f,
			0.1f, 32.0f, projection);
		MakeTranslation(-1.55f, 0.35f, -5.3f, translation);
		MakeRotationX(static_cast<float>(alFrame) * 0.009f, rotationX);
		MakeRotationY(static_cast<float>(alFrame) * 0.014f, rotationY);
		MakeCubeFaceTransform(alFace, face);
		MultiplyColumnMajor(rotationY, rotationX, temporary0);
		MultiplyColumnMajor(translation, temporary0, temporary1);
		MultiplyColumnMajor(temporary1, face, temporary0);
		MultiplyColumnMajor(projection, temporary0, apMatrix);
	}

	void SetGuiQuad(hpl::cVitaGxmGuiVertex* apVertices,
		float afX, float afY, float afWidth, float afHeight,
		unsigned char alRed, unsigned char alGreen,
		unsigned char alBlue, unsigned char alAlpha)
	{
		const float right = afX + afWidth;
		const float bottom = afY + afHeight;
		apVertices[0].x = afX;  apVertices[0].y = afY;
		apVertices[0].u = 0.0f; apVertices[0].v = 0.0f;
		apVertices[1].x = right; apVertices[1].y = afY;
		apVertices[1].u = 1.0f; apVertices[1].v = 0.0f;
		apVertices[2].x = right; apVertices[2].y = bottom;
		apVertices[2].u = 1.0f; apVertices[2].v = 1.0f;
		apVertices[3].x = afX;  apVertices[3].y = bottom;
		apVertices[3].u = 0.0f; apVertices[3].v = 1.0f;
		for(unsigned int i = 0; i < 4; ++i)
		{
			apVertices[i].r = alRed;
			apVertices[i].g = alGreen;
			apVertices[i].b = alBlue;
			apVertices[i].a = alAlpha;
		}
	}
}

int main()
{
	sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG);
#if HPL2_VITA_GXM_SMOKE_TEXTURE_FORMAT_PROOF
	hpl::cVitaGxmContext context;
	if(!context.Init())
	{
		printf("Native GXM texture-format proof initialization failed: %s\n",
			context.GetLastError());
		sceKernelDelayThread(5 * 1000 * 1000);
		return 1;
	}
	LogStage("native GXM context initialized for texture-format proof");
	return RunTextureFormatProof(context);
#else
	hpl::cLowLevelGraphicsVitaGxm graphics;
	if(!graphics.Init(960, 544, 0, 32, 1, 0,
		hpl::eGpuProgramFormat_GLSL, "Amnesia GXM Bring-up",
		hpl::cVector2l(0)))
	{
		printf("Native GXM low-level initialization failed\n");
		sceKernelDelayThread(5 * 1000 * 1000);
		return 1;
	}
	LogStage("low-level adapter initialized");
	hpl::cVitaGxmContext& context = graphics.GetGxmContextForPreview();
	FillCheckerTextureBgra();
	hpl::cVitaGxmTexture2D checker;
	if(!context.CreateTexture2D(checker, kCheckerSize, kCheckerSize,
		hpl::eVitaGxmTextureSource_BGRA8, gvCheckerPixels))
	{
		printf("Native GXM texture creation failed: %s\n",
			context.GetLastError());
		context.Shutdown();
		sceKernelDelayThread(5 * 1000 * 1000);
		return 2;
	}
	LogStage("BGRA texture upload complete");

	const hpl::cVitaGxmMeshVertex faceVertices[4] = {
		{ -1.0f, -1.0f, 0.0f, 0.0f, 1.0f, 255, 255, 255, 255 },
		{  1.0f, -1.0f, 0.0f, 1.0f, 1.0f, 255, 255, 255, 255 },
		{  1.0f,  1.0f, 0.0f, 1.0f, 0.0f, 255, 255, 255, 255 },
		{ -1.0f,  1.0f, 0.0f, 0.0f, 0.0f, 255, 255, 255, 255 }
	};
	const uint16_t faceIndices[6] = { 0, 1, 2, 2, 3, 0 };
	hpl::cVitaGxmStaticMesh faceMesh;
	if(!context.CreateStaticMesh(faceMesh, faceVertices, 4, faceIndices, 6))
	{
		printf("Native GXM static mesh creation failed: %s\n",
			context.GetLastError());
		context.DestroyTexture(checker);
		context.Shutdown();
		sceKernelDelayThread(5 * 1000 * 1000);
		return 3;
	}
	LogStage("static U16 mesh creation complete");

	unsigned int frame = 0;
	bool running = true;
	float virtualOrtho[16];
	MakeTopLeftOrtho(480.0f, 272.0f, virtualOrtho);
	const hpl::cVitaGxmClipRect virtualBounds = {
		0.0f, 0.0f, 480.0f, 272.0f
	};
	// The 2x projection maps this to physical x=117..336, y=329..486.
	// No edge is 32-pixel tile aligned, so region-clip leakage is conspicuous.
	const hpl::cVitaGxmClipRect clipRect = {
		58.5f, 164.5f, 109.5f, 78.5f
	};
	while(running)
	{
		SceCtrlData pad;
		pad.buttons = 0;
		if(sceCtrlPeekBufferPositive(0, &pad, 1) > 0 &&
			(pad.buttons & SCE_CTRL_START) != 0)
			running = false;

		const float pulse = TriangleWave(frame, 180, 0.08f, 0.32f);
		const float slide = TriangleWave(frame, 240, -96.0f, 96.0f);
		const unsigned char overlayAlpha = static_cast<unsigned char>(
			TriangleWave(frame, 150, 72.0f, 208.0f));
		hpl::cVitaGxmGuiVertex guiBatch[8];
		hpl::cVitaGxmGuiVertex clippedQuad[4];
		hpl::cVitaGxmGuiVertex clipBorder[16];
		SetGuiQuad(&guiBatch[0], 14.0f, 12.0f, 70.0f, 42.0f,
			255, 96, 96, 176);
		SetGuiQuad(&guiBatch[4], 90.0f, 12.0f, 70.0f, 42.0f,
			96, 196, 255, 176);
		guiBatch[1].g = 255;
		guiBatch[2].b = 255;
		guiBatch[7].r = 255;
		SetGuiQuad(clippedQuad, 24.0f, 136.0f, 180.0f, 125.0f,
			255, 24, 220, 255);
		SetGuiQuad(&clipBorder[0], 57.5f, 163.5f, 111.5f, 1.0f,
			32, 255, 255, 255);
		SetGuiQuad(&clipBorder[4], 57.5f, 243.0f, 111.5f, 1.0f,
			32, 255, 255, 255);
		SetGuiQuad(&clipBorder[8], 57.5f, 164.5f, 1.0f, 78.5f,
			32, 255, 255, 255);
		SetGuiQuad(&clipBorder[12], 168.0f, 164.5f, 1.0f, 78.5f,
			32, 255, 255, 255);
		graphics.SetClearColor(hpl::cColor(0.035f + pulse * 0.15f,
			0.07f + pulse * 0.25f, 0.16f + pulse, 1.0f));
		graphics.ClearFrameBuffer(eClearFrameBufferFlag_Color |
			eClearFrameBufferFlag_Depth);
		bool frameSucceeded = context.IsFrameActive();
		for(unsigned int face = 0; face < 6 && frameSucceeded; ++face)
		{
			float cubeWvp[16];
			MakeCubeFaceWvp(frame, face, cubeWvp);
			frameSucceeded = context.DrawTexturedMesh(faceMesh, checker, cubeWvp);
		}
		if(!frameSucceeded ||
			!context.DrawTexturedQuad(checker, 585.0f + slide * 0.35f, 112.0f,
				280.0f, 280.0f, 0.0f, 0.0f, 1.0f, 1.0f,
				255, 255, 255, 255, hpl::eVitaGxmGuiBlend_Replace) ||
			!context.DrawTexturedQuad(checker, 650.0f - slide * 0.20f,
				220.0f, 156.0f, 156.0f, 0.0f, 0.0f, 1.0f, 1.0f,
				255, 196, 255, overlayAlpha,
				hpl::eVitaGxmGuiBlend_Alpha) ||
			!context.DrawTexturedQuad(checker, 700.0f, 64.0f,
				96.0f, 96.0f, 0.0f, 0.0f, 1.0f, 1.0f,
				64, 32, 96, 128, hpl::eVitaGxmGuiBlend_Add) ||
			!context.DrawTexturedQuad(checker, 700.0f, 176.0f,
				96.0f, 96.0f, 0.0f, 0.0f, 1.0f, 1.0f,
				192, 192, 192, 255, hpl::eVitaGxmGuiBlend_Modulate) ||
			!context.DrawTexturedQuad(checker, 700.0f, 288.0f,
				96.0f, 96.0f, 0.0f, 0.0f, 1.0f, 1.0f,
				128, 96, 128, 128,
				hpl::eVitaGxmGuiBlend_PremultipliedAlpha) ||
			!context.DrawGuiQuads(checker, guiBatch, 2,
				hpl::eVitaGxmGuiBlend_Alpha, virtualOrtho) ||
			!context.SetGuiClipRect(clipRect, virtualBounds, virtualOrtho) ||
			!context.DrawGuiQuads(checker, clippedQuad, 1,
				hpl::eVitaGxmGuiBlend_Replace, virtualOrtho) ||
			!context.DisableGuiClipRect() ||
			!context.DrawGuiQuads(checker, clipBorder, 4,
				hpl::eVitaGxmGuiBlend_Add, virtualOrtho))
		{
			printf("Native GXM frame failed: %s\n", context.GetLastError());
			context.WaitIdle();
			context.DestroyStaticMesh(faceMesh);
			context.DestroyTexture(checker);
			context.Shutdown();
			sceKernelDelayThread(5 * 1000 * 1000);
			return 4;
		}
		graphics.SwapBuffers();
		if(context.IsFrameActive() || context.GetLastErrorCode() < 0)
		{
			printf("Native GXM presentation failed: %s\n",
				context.GetLastError());
			graphics.WaitAndFinishRendering();
			context.DestroyStaticMesh(faceMesh);
			context.DestroyTexture(checker);
			context.Shutdown();
			sceKernelDelayThread(5 * 1000 * 1000);
			return 5;
		}
		++frame;
#if HPL2_VITA_GXM_SMOKE_FRAME_LIMIT != 0
		if(frame >= HPL2_VITA_GXM_SMOKE_FRAME_LIMIT)
			running = false;
#endif
	}

#if HPL2_VITA_GXM_SMOKE_TEARDOWN_LEVEL >= 1
	LogStage("teardown: WaitIdle begin");
	graphics.WaitAndFinishRendering();
	LogStage("teardown: WaitIdle complete");
#endif
#if HPL2_VITA_GXM_SMOKE_TEARDOWN_LEVEL >= 2
	context.DestroyStaticMesh(faceMesh);
	LogStage("teardown: static mesh destroy complete");
	context.DestroyTexture(checker);
	LogStage("teardown: texture destroy complete");
#endif
#if HPL2_VITA_GXM_SMOKE_TEARDOWN_LEVEL >= 3
	LogStage("teardown: context shutdown begin");
	context.Shutdown();
	LogStage("teardown: context shutdown complete");
#endif
	LogStage("teardown: sceKernelExitProcess begin");
	sceKernelExitProcess(0);
	return 0;
#endif
}
