/*
 * Copyright © 2026 HPL2-handyman contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "impl/TinyXmlFileLoader.h"

#if defined(HPL2_VITA)

#include "impl/TinyXmlInputPolicy.h"
#include "impl/tinyXML/tinyxml.h"
#include "system/Platform.h"

#include <psp2/kernel/sysmem.h>

#include <stdarg.h>
#include <stdio.h>

namespace hpl
{
	namespace
	{
		enum eTinyXmlScratchMode
		{
			eTinyXmlScratchMode_LargeDocuments,
			eTinyXmlScratchMode_Always
		};

		void SetInputError(char *apError, size_t alCapacity,
			const char *apFormat, ...)
		{
			if(apError == NULL || alCapacity == 0) return;
			va_list args;
			va_start(args, apFormat);
			vsnprintf(apError, alCapacity, apFormat, args);
			va_end(args);
			apError[alCapacity - 1] = '\0';
		}

		class cFileGuard
		{
		public:
			explicit cFileGuard(FILE *apFile) : mpFile(apFile) {}
			~cFileGuard()
			{
				if(mpFile != NULL) fclose(mpFile);
			}

			FILE *Get() const { return mpFile; }

		private:
			cFileGuard(const cFileGuard&);
			cFileGuard& operator=(const cFileGuard&);
			FILE *mpFile;
		};

		class cKernelScratchGuard
		{
		public:
			cKernelScratchGuard()
				: mUid(-1), mpData(NULL), mpLastOperation(""),
				  mlLastResult(0)
			{
			}

			~cKernelScratchGuard()
			{
				if(mUid >= 0) (void)sceKernelFreeMemBlock(mUid);
			}

			bool Allocate(size_t alBytes)
			{
				mUid = sceKernelAllocMemBlock("HPL2TinyXmlScratch",
					SCE_KERNEL_MEMBLOCK_TYPE_USER_RW,
					static_cast<SceSize>(alBytes), NULL);
				if(mUid < 0)
				{
					mlLastResult = mUid;
					mUid = -1;
					mpLastOperation = "sceKernelAllocMemBlock";
					return false;
				}

				void *pBase = NULL;
				mlLastResult = sceKernelGetMemBlockBase(mUid, &pBase);
				if(mlLastResult < 0 || pBase == NULL)
				{
					if(mlLastResult >= 0) mlLastResult = -1;
					mpLastOperation = "sceKernelGetMemBlockBase";
					return false;
				}
				mpData = static_cast<char*>(pBase);
				return true;
			}

			bool Release()
			{
				if(mUid < 0) return true;
				mlLastResult = sceKernelFreeMemBlock(mUid);
				if(mlLastResult < 0)
				{
					mpLastOperation = "sceKernelFreeMemBlock";
					return false;
				}
				mUid = -1;
				mpData = NULL;
				return true;
			}

			char *GetData() const { return mpData; }
			const char *GetLastOperation() const { return mpLastOperation; }
			int GetLastResult() const { return mlLastResult; }

		private:
			cKernelScratchGuard(const cKernelScratchGuard&);
			cKernelScratchGuard& operator=(const cKernelScratchGuard&);

			SceUID mUid;
			char *mpData;
			const char *mpLastOperation;
			int mlLastResult;
		};

		bool LoadTinyXmlFile(TiXmlDocument& aDocument,
			const tWString& asPath, size_t alMaximumFileBytes,
			eTinyXmlScratchMode aScratchMode,
			char *apError, size_t alErrorCapacity)
		{
			if(apError != NULL && alErrorCapacity > 0) apError[0] = '\0';
			FILE *pFile = cPlatform::OpenFile(asPath, _W("rb"));
			if(pFile == NULL)
			{
				SetInputError(apError, alErrorCapacity,
					"could not open XML file");
				return false;
			}
			cFileGuard fileGuard(pFile);

			if(fseek(fileGuard.Get(), 0, SEEK_END) != 0)
			{
				SetInputError(apError, alErrorCapacity,
					"could not seek XML file");
				return false;
			}
			const long lSignedLength = ftell(fileGuard.Get());
			if(lSignedLength <= 0 || fseek(fileGuard.Get(), 0, SEEK_SET) != 0)
			{
				SetInputError(apError, alErrorCapacity,
					"XML file is empty or could not be measured");
				return false;
			}

			const size_t lFileBytes = static_cast<size_t>(lSignedLength);
			size_t lAllocationBytes = 0;
			if(!TinyXmlInputPolicy::ComputeScratchAllocationSize(
				lFileBytes, alMaximumFileBytes, lAllocationBytes))
			{
				SetInputError(apError, alErrorCapacity,
					"XML file is too large (%u bytes; maximum %u)",
					static_cast<unsigned int>(lFileBytes),
					static_cast<unsigned int>(alMaximumFileBytes));
				return false;
			}

			const bool bUseKernelScratch =
				aScratchMode == eTinyXmlScratchMode_Always ||
				TinyXmlInputPolicy::ShouldUseKernelScratchForDocument(
					lFileBytes);
			if(!bUseKernelScratch)
			{
				const bool bParsed = aDocument.LoadFile(fileGuard.Get());
				if(!bParsed)
				{
					SetInputError(apError, alErrorCapacity, "%s",
						aDocument.ErrorDesc());
				}
				return bParsed;
			}

			cKernelScratchGuard scratch;
			if(!scratch.Allocate(lAllocationBytes))
			{
				SetInputError(apError, alErrorCapacity,
					"%s failed (0x%08X)", scratch.GetLastOperation(),
					static_cast<unsigned int>(scratch.GetLastResult()));
				return false;
			}

			char *pXml = scratch.GetData();
			if(fread(pXml, lFileBytes, 1, fileGuard.Get()) != 1)
			{
				SetInputError(apError, alErrorCapacity,
					"could not read XML file into kernel scratch memory");
				return false;
			}

			TinyXmlInputPolicy::NormalizeLineEndings(pXml, lFileBytes);
			aDocument.Clear();
			aDocument.Parse(pXml, NULL, TIXML_DEFAULT_ENCODING);
			const bool bParsed = !aDocument.Error();

			// TinyXML owns all node and attribute strings after Parse.
			if(!scratch.Release())
			{
				SetInputError(apError, alErrorCapacity,
					"%s failed (0x%08X)", scratch.GetLastOperation(),
					static_cast<unsigned int>(scratch.GetLastResult()));
				return false;
			}
			if(!bParsed)
			{
				SetInputError(apError, alErrorCapacity, "%s",
					aDocument.ErrorDesc());
				return false;
			}
			return true;
		}
	}

	bool LoadTinyXmlDocumentFile(TiXmlDocument& aDocument,
		const tWString& asPath, char *apError, size_t alErrorCapacity)
	{
		return LoadTinyXmlFile(aDocument, asPath,
			TinyXmlInputPolicy::kMaximumDocumentXmlFileBytes,
			eTinyXmlScratchMode_LargeDocuments,
			apError, alErrorCapacity);
	}

	bool LoadTinyXmlFileFromKernelScratch(TiXmlDocument& aDocument,
		const tWString& asPath, size_t alMaximumFileBytes,
		char *apError, size_t alErrorCapacity)
	{
		return LoadTinyXmlFile(aDocument, asPath, alMaximumFileBytes,
			eTinyXmlScratchMode_Always, apError, alErrorCapacity);
	}
}

#endif // HPL2_VITA
