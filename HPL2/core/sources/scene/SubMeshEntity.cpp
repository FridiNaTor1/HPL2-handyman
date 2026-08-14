/*
 * Copyright © 2009-2020 Frictional Games
 * 
 * This file is part of Amnesia: The Dark Descent.
 * 
 * Amnesia: The Dark Descent is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version. 

 * Amnesia: The Dark Descent is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 * 
 * You should have received a copy of the GNU General Public License
 * along with Amnesia: The Dark Descent.  If not, see <https://www.gnu.org/licenses/>.
 */

#include "scene/SubMeshEntity.h"

#include "scene/MeshEntity.h"

#include "resources/MaterialManager.h"
#include "resources/MeshManager.h"
#include "graphics/VertexBuffer.h"
#include "graphics/Material.h"
#include "graphics/Mesh.h"
#include "graphics/SubMesh.h"

#include "graphics/Animation.h"
#include "graphics/AnimationTrack.h"
#include "graphics/Skeleton.h"
#include "graphics/Bone.h"

#include "scene/AnimationState.h"
#include "scene/NodeState.h"

#include "physics/PhysicsBody.h"

#include "math/Math.h"

#if defined(HPL2_ENABLE_PARALLEL_SKINNING)
#include "system/LowLevelSystem.h"

#include <condition_variable>
#include <mutex>
#include <thread>
#endif

namespace hpl {
	//////////////////////////////////////////////////////////////////////////
	// CONSTRUCTORS
	//////////////////////////////////////////////////////////////////////////

	cSubMeshEntity::cSubMeshEntity(const tString &asName, cMeshEntity *apMeshEntity, cSubMesh * apSubMesh,
								cMaterialManager* apMaterialManager) : iRenderable(asName)
	{
		mpMeshEntity = apMeshEntity;
		mpSubMesh = apSubMesh;

		mbIsOneSided = mpSubMesh->GetIsOneSided();
		mvOneSidedNormal = mpSubMesh->GetOneSidedNormal();

		mpMaterialManager = apMaterialManager;

		mbGraphicsUpdated = false;
		mlLastSkinningGeneration = mpMeshEntity->mlBoneMatricesGeneration - 1;

		if(mpMeshEntity->GetMesh()->GetSkeleton())
		{
			mpDynVtxBuffer = mpSubMesh->GetVertexBuffer()->CreateCopy(eVertexBufferType_Hardware,eVertexBufferUsageType_Dynamic,eFlagBit_All);
			mvDynTriangles = *mpSubMesh->GetTriangleVecPtr();
		}
		else
		{
			mpDynVtxBuffer = NULL;
		}

		mpLocalNode = NULL;

		mpEntityCallback = hplNew( cSubMeshEntityBodyUpdate, () );
		mbUpdateBody = false;

		mpMaterial = NULL;

		mpUserData = NULL;

		//This is used to see if null should be returned.
		// 0 = no check made, test if matrix is identity
		// -1 = Matrix was not identity
		// 1 = matrix was identiy
		mlStaticNullMatrixCount =0;
	}

	cSubMeshEntity::~cSubMeshEntity()
	{
		hplDelete(mpEntityCallback);

		if(mpDynVtxBuffer) hplDelete(mpDynVtxBuffer);

		/* Clear any custom textures here*/	
		if(mpMaterial) mpMaterialManager->Destroy(mpMaterial);
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// BODY CALLBACK
	//////////////////////////////////////////////////////////////////////////
	
	//-----------------------------------------------------------------------
	
	void cSubMeshEntityBodyUpdate::OnTransformUpdate(iEntity3D* apEntity)
	{
		/*cSubMeshEntity *pSubEntity = static_cast<cSubMeshEntity*>(apEntity);

		if(pSubEntity->GetBody())
		{
			if(apEntity->GetWorldMatrix() != pSubEntity->GetBody()->GetLocalMatrix())
			{
				Log("Setting matrix on %s from\n",pSubEntity->GetBody()->GetName().c_str());
				Log("  %s\n",apEntity->GetWorldMatrix().ToString().c_str());
				Log("  %s\n",pSubEntity->GetBody()->GetLocalMatrix().ToString().c_str());

				pSubEntity->GetBody()->SetMatrix(apEntity->GetWorldMatrix());
			}
		}*/
	}
	
	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PUBLIC METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	void cSubMeshEntity::UpdateLogic(float afTimeStep)
	{
		
	}

	//-----------------------------------------------------------------------


	cMaterial* cSubMeshEntity::GetMaterial()
	{
		if(mpMaterial==NULL && mpSubMesh->GetMaterial()==NULL)
		{
			//Error("Materials for sub entity %s are NULL!\n",GetName().c_str());
		}

		if(mpMaterial) 
			return mpMaterial;
		else 
			return mpSubMesh->GetMaterial();
	}

	//-----------------------------------------------------------------------

	// Set Src as private variable to give this a little boost! Or?
	static inline void MatrixFloatTransformSet(float *pDest, const cMatrixf &a_mtxA, const float* pSrc, const float fWeight)
	{
		pDest[0] = ( a_mtxA.m[0][0] * pSrc[0] + a_mtxA.m[0][1] * pSrc[1] + a_mtxA.m[0][2] * pSrc[2] + a_mtxA.m[0][3] ) * fWeight;
		pDest[1] = ( a_mtxA.m[1][0] * pSrc[0] + a_mtxA.m[1][1] * pSrc[1] + a_mtxA.m[1][2] * pSrc[2] + a_mtxA.m[1][3] ) * fWeight;
		pDest[2] = ( a_mtxA.m[2][0] * pSrc[0] + a_mtxA.m[2][1] * pSrc[1] + a_mtxA.m[2][2] * pSrc[2] + a_mtxA.m[2][3] ) * fWeight;
	}

	static inline void MatrixFloatRotateSet(float *pDest, const cMatrixf &a_mtxA, const float* pSrc, const float fWeight)
	{
		pDest[0] = ( a_mtxA.m[0][0] * pSrc[0] + a_mtxA.m[0][1] * pSrc[1] + a_mtxA.m[0][2] * pSrc[2] ) * fWeight;
		pDest[1] = ( a_mtxA.m[1][0] * pSrc[0] + a_mtxA.m[1][1] * pSrc[1] + a_mtxA.m[1][2] * pSrc[2] ) * fWeight;
		pDest[2] = ( a_mtxA.m[2][0] * pSrc[0] + a_mtxA.m[2][1] * pSrc[1] + a_mtxA.m[2][2] * pSrc[2] ) * fWeight;
	}

	//-----------------------------------------------------------------------

	// Set Src as private variable to give this a little boost!Or?
	static inline void MatrixFloatTransformAdd(float *pDest, const cMatrixf &a_mtxA, const float* pSrc, const float fWeight)
	{
		pDest[0] += ( a_mtxA.m[0][0] * pSrc[0] + a_mtxA.m[0][1] * pSrc[1] + a_mtxA.m[0][2] * pSrc[2] + a_mtxA.m[0][3] ) * fWeight;
		pDest[1] += ( a_mtxA.m[1][0] * pSrc[0] + a_mtxA.m[1][1] * pSrc[1] + a_mtxA.m[1][2] * pSrc[2] + a_mtxA.m[1][3] ) * fWeight;
		pDest[2] += ( a_mtxA.m[2][0] * pSrc[0] + a_mtxA.m[2][1] * pSrc[1] + a_mtxA.m[2][2] * pSrc[2] + a_mtxA.m[2][3] ) * fWeight;
	}

	static inline void MatrixFloatRotateAdd(float *pDest, const cMatrixf &a_mtxA, const float* pSrc, const float fWeight)
	{
		pDest[0] += ( a_mtxA.m[0][0] * pSrc[0] + a_mtxA.m[0][1] * pSrc[1] + a_mtxA.m[0][2] * pSrc[2] ) * fWeight;
		pDest[1] += ( a_mtxA.m[1][0] * pSrc[0] + a_mtxA.m[1][1] * pSrc[1] + a_mtxA.m[1][2] * pSrc[2] ) * fWeight;
		pDest[2] += ( a_mtxA.m[2][0] * pSrc[0] + a_mtxA.m[2][1] * pSrc[1] + a_mtxA.m[2][2] * pSrc[2] ) * fWeight;
	}

	//-----------------------------------------------------------------------

	struct cSkinningJob
	{
		const float *mpBindPos;
		const float *mpBindNormal;
		const float *mpBindTangent;
		const float *mpWeights;
		const unsigned char *mpBones;
		const cMatrixf *mpBoneMatrices;

		float *mpSkinPos;
		float *mpSkinNormal;
		float *mpSkinTangent;

		int mlPositionStride;
		int mlVertexCount;
	};

	// CPU-only worker kernel: raw immutable inputs and a disjoint destination range.
	static void SkinVerticesRange(const cSkinningJob &aJob, int alBegin, int alEnd)
	{
		for(int vtx = alBegin; vtx < alEnd; ++vtx)
		{
			const float *pWeight = aJob.mpWeights + vtx * 4;
			if(*pWeight == 0) continue;

			const unsigned char *pBoneIdx = aJob.mpBones + vtx * 4;
			const float *pBindPos = aJob.mpBindPos + vtx * aJob.mlPositionStride;
			const float *pBindNormal = aJob.mpBindNormal + vtx * 3;
			const float *pBindTangent = aJob.mpBindTangent + vtx * 4;
			float *pSkinPos = aJob.mpSkinPos + vtx * aJob.mlPositionStride;
			float *pSkinNormal = aJob.mpSkinNormal + vtx * 3;
			float *pSkinTangent = aJob.mpSkinTangent + vtx * 4;

			const cMatrixf &mtxTransform = aJob.mpBoneMatrices[*pBoneIdx];
			MatrixFloatTransformSet(pSkinPos, mtxTransform, pBindPos, *pWeight);
			MatrixFloatRotateSet(pSkinNormal, mtxTransform, pBindNormal, *pWeight);
			MatrixFloatRotateSet(pSkinTangent, mtxTransform, pBindTangent, *pWeight);

			++pWeight;
			++pBoneIdx;
			int lCount = 1;

			// Preserve the serial arithmetic order within every vertex.
			while(lCount < 4 && *pWeight != 0)
			{
				const cMatrixf &mtxAdditional = aJob.mpBoneMatrices[*pBoneIdx];
				MatrixFloatTransformAdd(pSkinPos, mtxAdditional, pBindPos, *pWeight);
				MatrixFloatRotateAdd(pSkinNormal, mtxAdditional, pBindNormal, *pWeight);
				MatrixFloatRotateAdd(pSkinTangent, mtxAdditional, pBindTangent, *pWeight);

				++pWeight;
				++pBoneIdx;
				++lCount;
			}
		}
	}

#if defined(HPL2_ENABLE_PARALLEL_SKINNING)
	#ifndef HPL2_SKINNING_PARALLEL_THRESHOLD
		#define HPL2_SKINNING_PARALLEL_THRESHOLD 8192
	#endif
	#ifndef HPL2_SKINNING_MIN_VERTICES_PER_CHUNK
		#define HPL2_SKINNING_MIN_VERTICES_PER_CHUNK 2048
	#endif

	class cSkinningWorkerPool
	{
	public:
		cSkinningWorkerPool()
			: mpJob(NULL), mlWorkerCount(0),
			  mlActiveWorkers(0), mlFinishedWorkers(0), mlJobGeneration(0),
			  mbShutdown(false)
		{
			for(int i = 0; i < kMaxWorkers; ++i)
			{
				try
				{
					mvThreads[i] = std::thread(WorkerMain, this, i);
					++mlWorkerCount;
				}
				catch(...)
				{
					// A partial pool is useful; zero workers makes Run use the serial path.
					break;
				}
			}
			Log("CPU skinning worker pool: %d worker thread(s).\n", mlWorkerCount);
		}

		~cSkinningWorkerPool()
		{
			std::unique_lock<std::mutex> submitLock(mSubmitMutex);
			{
				std::lock_guard<std::mutex> stateLock(mMutex);
				mbShutdown = true;
			}
			mWorkCondition.notify_all();

			for(int i = 0; i < mlWorkerCount; ++i)
			{
				if(mvThreads[i].joinable()) mvThreads[i].join();
			}
		}

		bool Run(const cSkinningJob &aJob)
		{
			if(mlWorkerCount == 0 || aJob.mlVertexCount < HPL2_SKINNING_PARALLEL_THRESHOLD)
				return false;

			int lActiveWorkers = mlWorkerCount;
			while(lActiveWorkers > 0 &&
				  aJob.mlVertexCount / (lActiveWorkers + 1) < HPL2_SKINNING_MIN_VERTICES_PER_CHUNK)
			{
				--lActiveWorkers;
			}
			if(lActiveWorkers == 0) return false;

			// Serializes callers while workers use the stack-owned job descriptor.
			std::unique_lock<std::mutex> submitLock(mSubmitMutex);
			{
				std::lock_guard<std::mutex> stateLock(mMutex);
				mpJob = &aJob;
				mlActiveWorkers = lActiveWorkers;
				mlFinishedWorkers = 0;
				++mlJobGeneration;
			}
			mWorkCondition.notify_all();

			// The render thread handles one disjoint chunk while the workers run.
			const int lMainBegin = aJob.mlVertexCount * lActiveWorkers / (lActiveWorkers + 1);
			SkinVerticesRange(aJob, lMainBegin, aJob.mlVertexCount);

			std::unique_lock<std::mutex> stateLock(mMutex);
			while(mlFinishedWorkers < mlActiveWorkers)
				mDoneCondition.wait(stateLock);
			mpJob = NULL;
			return true;
		}

	private:
		enum { kMaxWorkers = 3 };

		static void WorkerMain(cSkinningWorkerPool *apPool, int alWorkerIndex)
		{
			unsigned long long lObservedGeneration = 0;

			std::unique_lock<std::mutex> stateLock(apPool->mMutex);
			while(!apPool->mbShutdown)
			{
				while(!apPool->mbShutdown && lObservedGeneration == apPool->mlJobGeneration)
					apPool->mWorkCondition.wait(stateLock);
				if(apPool->mbShutdown) break;

				lObservedGeneration = apPool->mlJobGeneration;
				const cSkinningJob *pJob = apPool->mpJob;
				const int lActiveWorkers = apPool->mlActiveWorkers;
				stateLock.unlock();

				if(alWorkerIndex < lActiveWorkers)
				{
					const int lBegin = pJob->mlVertexCount * alWorkerIndex /
						(lActiveWorkers + 1);
					const int lEnd = pJob->mlVertexCount * (alWorkerIndex + 1) /
						(lActiveWorkers + 1);
					SkinVerticesRange(*pJob, lBegin, lEnd);
				}

				stateLock.lock();
				if(alWorkerIndex < lActiveWorkers)
				{
					++apPool->mlFinishedWorkers;
					if(apPool->mlFinishedWorkers == lActiveWorkers)
						apPool->mDoneCondition.notify_one();
				}
			}
		}

		std::mutex mSubmitMutex;
		std::mutex mMutex;
		std::condition_variable mWorkCondition;
		std::condition_variable mDoneCondition;
		std::thread mvThreads[kMaxWorkers];
		const cSkinningJob *mpJob;
		int mlWorkerCount;
		int mlActiveWorkers;
		int mlFinishedWorkers;
		unsigned long long mlJobGeneration;
		bool mbShutdown;
	};

	class cSkinningWorkerPoolHolder
	{
	public:
		cSkinningWorkerPoolHolder() : mpPool(NULL), mbCreationAttempted(false) {}
		~cSkinningWorkerPoolHolder() { Shutdown(); }

		cSkinningWorkerPool *GetOrCreate()
		{
			if(!mbCreationAttempted)
			{
				mbCreationAttempted = true;
				try
				{
					mpPool = new cSkinningWorkerPool;
				}
				catch(...)
				{
					mpPool = NULL;
				}
			}
			return mpPool;
		}

		void Shutdown()
		{
			delete mpPool;
			mpPool = NULL;
			mbCreationAttempted = false;
		}

	private:
		cSkinningWorkerPool *mpPool;
		bool mbCreationAttempted;
	};

	static cSkinningWorkerPoolHolder &GetSkinningWorkerPoolHolder()
	{
		static cSkinningWorkerPoolHolder holder;
		return holder;
	}
#endif

	void ShutdownSkinningWorkerPool()
	{
#if defined(HPL2_ENABLE_PARALLEL_SKINNING)
		GetSkinningWorkerPoolHolder().Shutdown();
#endif
	}

	//-----------------------------------------------------------------------

	void cSubMeshEntity::UpdateGraphicsForFrame(float afFrameTime)
	{
		////////////////////////////////////
		//Update things in parent first.
		mpMeshEntity->UpdateGraphicsForFrame(afFrameTime);

		////////////////////////////////////
		// If it has dynamic mesh, update it.
		if(mpDynVtxBuffer)
		{
			if(mpMeshEntity->mbSkeletonPhysicsSleeping && mbGraphicsUpdated)
			{
				return;
			}

			if(mlLastSkinningGeneration == mpMeshEntity->mlBoneMatricesGeneration)
			{
				return;
			}
			
			mbGraphicsUpdated = true;

			const float *pBindPos = mpSubMesh->GetVertexBuffer()->GetFloatArray(eVertexBufferElement_Position);
			const float *pBindNormal = mpSubMesh->GetVertexBuffer()->GetFloatArray(eVertexBufferElement_Normal);
			const float *pBindTangent = mpSubMesh->GetVertexBuffer()->GetFloatArray(eVertexBufferElement_Texture1Tangent);

			float *pSkinPos = mpDynVtxBuffer->GetFloatArray(eVertexBufferElement_Position);
			float *pSkinNormal = mpDynVtxBuffer->GetFloatArray(eVertexBufferElement_Normal);
			float *pSkinTangent = mpDynVtxBuffer->GetFloatArray(eVertexBufferElement_Texture1Tangent);

			const int lVtxStride = mpDynVtxBuffer->GetElementNum(eVertexBufferElement_Position);
			const int lVtxNum = mpDynVtxBuffer->GetVertexNum();

			cSkinningJob skinningJob;
			skinningJob.mpBindPos = pBindPos;
			skinningJob.mpBindNormal = pBindNormal;
			skinningJob.mpBindTangent = pBindTangent;
			skinningJob.mpWeights = mpSubMesh->mpVertexWeights;
			skinningJob.mpBones = mpSubMesh->mpVertexBones;
			skinningJob.mpBoneMatrices = mpMeshEntity->mvBoneMatrices.empty()
				? NULL : &mpMeshEntity->mvBoneMatrices[0];
			skinningJob.mpSkinPos = pSkinPos;
			skinningJob.mpSkinNormal = pSkinNormal;
			skinningJob.mpSkinTangent = pSkinTangent;
			skinningJob.mlPositionStride = lVtxStride;
			skinningJob.mlVertexCount = lVtxNum;

#if defined(HPL2_ENABLE_PARALLEL_SKINNING)
			cSkinningWorkerPool *pWorkerPool = NULL;
			if(lVtxNum >= HPL2_SKINNING_PARALLEL_THRESHOLD)
				pWorkerPool = GetSkinningWorkerPoolHolder().GetOrCreate();
			if(lVtxNum < HPL2_SKINNING_PARALLEL_THRESHOLD ||
			   pWorkerPool == NULL || !pWorkerPool->Run(skinningJob))
#endif
				SkinVerticesRange(skinningJob, 0, lVtxNum);

			//No stencil shadows:
			/*float *pSkinPosArray = mpDynVtxBuffer->GetArray(eVertexElementFlag_Position);
			if(mpMeshEntity->GetRenderFlagBit(eRenderableFlag_ShadowCaster))
			{
				//Update the shadow double
				memcpy(&pSkinPosArray[lVtxStride*lVtxNum],pSkinPosArray,sizeof(float)*lVtxStride*lVtxNum);
				for(int vtx=lVtxStride*lVtxNum + lVtxStride-1; vtx < lVtxStride*lVtxNum*2; vtx+=lVtxStride)
				{
					pSkinPosArray[vtx] = 0;
				}
			}*/

			//Update buffer
			mpDynVtxBuffer->UpdateData(eVertexElementFlag_Position | eVertexElementFlag_Normal | eVertexElementFlag_Texture1,false);
			mlLastSkinningGeneration = mpMeshEntity->mlBoneMatricesGeneration;
			
			//No stencil shadows:
			/*if(mpMeshEntity->GetRenderFlagBit(eRenderableFlag_ShadowCaster))
			{
				//Update triangles
				cMath::CreateTriangleData(mvDynTriangles,
					mpDynVtxBuffer->GetIndices(), mpDynVtxBuffer->GetIndexNum(),
					pSkinPosArray, lVtxStride, lVtxNum);
			}*/
		}
		
	}

	//-----------------------------------------------------------------------


	iVertexBuffer* cSubMeshEntity::GetVertexBuffer()
	{
		if(mpDynVtxBuffer)
		{
			return mpDynVtxBuffer;
		}
		else
		{
			return mpSubMesh->GetVertexBuffer();
		}
	}

	//-----------------------------------------------------------------------


	cBoundingVolume* cSubMeshEntity::GetBoundingVolume()
	{
		if(mpMeshEntity->GetMesh()->GetSkeleton())
		{
			return mpMeshEntity->GetBoundingVolume();
		}	
		else
		{
			if(mbUpdateBoundingVolume)
			{
				mBoundingVolume.SetTransform(GetWorldMatrix());
				mbUpdateBoundingVolume = false;
			}

			return &mBoundingVolume;
		}
	}

	//-----------------------------------------------------------------------


	int cSubMeshEntity::GetMatrixUpdateCount()
	{
		return GetTransformUpdateCount();
	}

	//-----------------------------------------------------------------------

	cMatrixf* cSubMeshEntity::GetModelMatrix(cFrustum *apFrustum)
	{
		////////////////////////
		// Static entity
		if(IsStatic() && mlStaticNullMatrixCount>=0)
		{
			if(mlStaticNullMatrixCount==0)
			{
				if(GetWorldMatrix() == cMatrixf::Identity) 	mlStaticNullMatrixCount = 1;
				else										mlStaticNullMatrixCount = -1;

				if(mlStaticNullMatrixCount == 1)return NULL;
				else							return &GetWorldMatrix();
					
			}
			else
			{
				return NULL;
			}
		}
		////////////////////////
		// Dynamic
		else
		{
			return &GetWorldMatrix();
		}
	}

	//-----------------------------------------------------------------------

	void cSubMeshEntity::SetLocalNode(cNode3D *apNode)
	{
		mpLocalNode = apNode;

		mpLocalNode->AddEntity(this);
	}

	//-----------------------------------------------------------------------

	cNode3D* cSubMeshEntity::GetLocalNode()
	{
		return mpLocalNode;
	}

	//-----------------------------------------------------------------------

	void cSubMeshEntity::SetUpdateBody(bool abX)
	{
		mbUpdateBody = abX;

		/*if(mbUpdateBody)
		{
			AddCallback(mpEntityCallback);
		}
		else
		{
			RemoveCallback(mpEntityCallback);
		}*/
	}
	
	bool cSubMeshEntity::GetUpdateBody()
	{
		return mbUpdateBody;
	}

	//-----------------------------------------------------------------------

	cTriangleData& cSubMeshEntity::GetTriangle(int alIndex)
	{ 
		if(mpDynVtxBuffer)
			return mvDynTriangles[alIndex];
		else
			return (*mpSubMesh->GetTriangleVecPtr())[alIndex];
	}
	int cSubMeshEntity::GetTriangleNum()
	{ 
		if(mpDynVtxBuffer)
			return (int)mvDynTriangles.size();
		else
			return (int)mpSubMesh->GetTriangleVecPtr()->size();
	}

	tTriangleDataVec* cSubMeshEntity::GetTriangleVecPtr()
	{ 
		if(mpDynVtxBuffer)
			return &mvDynTriangles;
		else
			return mpSubMesh->GetTriangleVecPtr();
	}
	
	//-----------------------------------------------------------------------
	
	void cSubMeshEntity::SetCustomMaterial(cMaterial *apMaterial, bool abDestroyOldCustom)
	{
		if(abDestroyOldCustom)
		{
			if(mpMaterial) mpMaterialManager->Destroy(mpMaterial);
		}

        mpMaterial = apMaterial;
	}
	
	//-----------------------------------------------------------------------
	
	//////////////////////////////////////////////////////////////////////////
	// PUBLIC METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	void cSubMeshEntity::OnTransformUpdated()
	{
		mpMeshEntity->mbUpdateBoundingVolume = true;
	}

	//-----------------------------------------------------------------------

}
