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

#include "system/SerializeClass.h"


#include "system/LowLevelSystem.h"

#include "system/String.h"
#include "system/Platform.h"

#include "graphics/GraphicsTypes.h"
#include "math/MathTypes.h"
#include "system/Container.h"

#include "impl/TinyXmlFileLoader.h"
#include "impl/TinyXmlInputPolicy.h"
#include "impl/tinyXML/tinyxml.h"

#include "resources/BinaryBuffer.h"

#define ZLIB_WINAPI
#include <zlib.h>
#include <new>
#include <stdio.h>

#if defined(_WIN32)
	#ifndef WIN32_LEAN_AND_MEAN
		#define WIN32_LEAN_AND_MEAN
	#endif
	#ifndef NOMINMAX
		#define NOMINMAX
	#endif
	#include <windows.h>
#elif defined(HPL2_VITA)
	#include <psp2/io/fcntl.h>
	#include <unistd.h>
#endif

namespace hpl {

	#define kSavedDataCRCKey (0x12AD11A1)
	
	//////////////////////////////////////////////////////////////////////////
	// SERIALIZEABLE
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// SERIALIZE SAVED CLASS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cSerializeSavedClass::cSerializeSavedClass(const char* asName,const char *asParent,
							cSerializeMemberField* apMemberFields, size_t alSize,
							iSerializable* (*apCreateFunc)())
	{
		msName = asName;
		msParentName = asParent;
		mpMemberFields = apMemberFields;
		mlSize = alSize;
		mpCreateFunc = apCreateFunc;
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// SERIALIZE MEMBER FIELD ITERATOR
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cSerializeMemberFieldIterator::cSerializeMemberFieldIterator(cSerializeSavedClass *apTopClass)
	{
		mlFieldNum =0;
		mpSavedClass = apTopClass;

		//Make sure that the first field type is not null
		if(mpSavedClass && mpSavedClass->mpMemberFields[mlFieldNum].mType == eSerializeType_NULL)
		{
			if(mpSavedClass->msParentName[0] != '\0')
			{
				cSerializeSavedClass *pClass = cSerializeClass::GetClass(mpSavedClass->msParentName);
				if(pClass) {
					mpSavedClass = pClass;
					mlFieldNum =0;
				}
			}
		}
	}

	//-----------------------------------------------------------------------

	bool cSerializeMemberFieldIterator::HasNext()
	{
		if(mpSavedClass == NULL ||
			mpSavedClass->mpMemberFields[mlFieldNum].mType == eSerializeType_NULL)
		{
			return false;
		}

		return true;
	}

	//-----------------------------------------------------------------------

	cSerializeMemberField* cSerializeMemberFieldIterator::GetNext()
	{
		cSerializeMemberField *pField = &mpSavedClass->mpMemberFields[mlFieldNum];
		mlFieldNum++;

		if(mpSavedClass->mpMemberFields[mlFieldNum].mType == eSerializeType_NULL)
		{
			if(mpSavedClass->msParentName[0] != '\0')
			{
				cSerializeSavedClass *pClass = cSerializeClass::GetClass(mpSavedClass->msParentName);
				if(pClass) {
					mpSavedClass = pClass;
					mlFieldNum =0;
				}
			}
		}

		return pField;
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// SERIALIZE CLASS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cSerializeSavedClass gvSerializeTempClasses[kMaxSerializeClasses];
	int glSerializeTempClassesNum =0;

	//Define static variables
	tSerializeSavedClassMap cSerializeClass::m_mapSavedClasses;
	bool cSerializeClass::mbDataSetup = false;
	tString cSerializeClass::msTempString = "";
	char cSerializeClass::msTempCharArray[2048];

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PUBLIC SERIALIZE CLASS METHODS
	//////////////////////////////////////////////////////////////////////////

	static bool gbLog=false;
	static int glTabs=0;
	static tString gsTabString="";

	namespace
	{
		class cContainerIteratorGuard
		{
		public:
			explicit cContainerIteratorGuard(iContainerIterator *apIterator)
				: mpIterator(apIterator)
			{
			}

			~cContainerIteratorGuard()
			{
				if(mpIterator != NULL) hplDelete(mpIterator);
			}

		private:
			cContainerIteratorGuard(const cContainerIteratorGuard&);
			cContainerIteratorGuard& operator=(const cContainerIteratorGuard&);

			iContainerIterator *mpIterator;
		};

		class cFileGuard
		{
		public:
			explicit cFileGuard(FILE *apFile) : mpFile(apFile) {}
			~cFileGuard()
			{
				if(mpFile != NULL) fclose(mpFile);
			}

			FILE *Get() const { return mpFile; }
			void Close()
			{
				if(mpFile == NULL) return;
				fclose(mpFile);
				mpFile = NULL;
			}

		private:
			cFileGuard(const cFileGuard&);
			cFileGuard& operator=(const cFileGuard&);

			FILE *mpFile;
		};

		bool StreamWriteIndent(FILE *apFile, int alDepth)
		{
			for(int i = 0; i < alDepth; ++i)
			{
				if(fputs("    ", apFile) == EOF) return false;
			}
			return true;
		}

		bool StreamWriteElementStart(FILE *apFile,
			const TiXmlElement &aElement, int alDepth)
		{
			if(StreamWriteIndent(apFile, alDepth) == false) return false;
			if(fprintf(apFile, "<%s", aElement.Value()) < 0) return false;
			for(const TiXmlAttribute *pAttribute = aElement.FirstAttribute();
				pAttribute != NULL; pAttribute = pAttribute->Next())
			{
				if(fputc(' ', apFile) == EOF) return false;
				pAttribute->Print(apFile, alDepth);
				if(ferror(apFile)) return false;
			}
			return fputs(">\n", apFile) != EOF;
		}

		bool StreamWriteElementEnd(FILE *apFile,
			const char *apName, int alDepth)
		{
			if(StreamWriteIndent(apFile, alDepth) == false) return false;
			return fprintf(apFile, "</%s>\n", apName) >= 0;
		}

		bool StreamWriteLeaf(FILE *apFile,
			const TiXmlElement &aElement, int alDepth)
		{
			aElement.Print(apFile, alDepth);
			if(ferror(apFile)) return false;
			return fputc('\n', apFile) != EOF;
		}

		bool StreamFlushFile(FILE *apFile)
		{
			if(fflush(apFile) != 0) return false;
		#if defined(HPL2_VITA)
			// Vita newlib's fsync() translates the libc descriptor to its
			// underlying SceUID and calls sceIoSyncByFd(). Do this while the
			// temporary file is still open so a published path never names
			// data which only existed in stdio or filesystem caches.
			return fsync(fileno(apFile)) == 0;
		#else
			return true;
		#endif
		}

	#if defined(HPL2_VITA)
		tWString StreamBackupFileName(const tWString &asDestination)
		{
			// Keep the original extension so the save-file scanner can still
			// discover and load the backup if power is lost between two renames.
			const size_t lSlash = asDestination.find_last_of(_W("/\\"));
			const size_t lDot = asDestination.find_last_of(_W('.'));
			if(lDot != tWString::npos &&
				(lSlash == tWString::npos || lDot > lSlash))
			{
				return asDestination.substr(0, lDot) + _W(".bak") +
					asDestination.substr(lDot);
			}
			return asDestination + _W(".bak");
		}

		bool StreamOriginalFileName(const tWString &asBackup,
			tWString &asOriginal)
		{
			const tWString sMarker = _W(".bak");
			const size_t lSlash = asBackup.find_last_of(_W("/\\"));
			const size_t lDot = asBackup.find_last_of(_W('.'));
			if(lDot == tWString::npos || lDot < sMarker.size()) return false;
			const size_t lMarker = lDot - sMarker.size();
			if((lSlash != tWString::npos && lMarker <= lSlash) ||
				asBackup.compare(lMarker, sMarker.size(), sMarker) != 0)
			{
				return false;
			}
			asOriginal = asBackup.substr(0, lMarker) + asBackup.substr(lDot);
			return true;
		}

		bool StreamRenameFile(const tWString &asSource,
			const tWString &asDestination)
		{
			// All callers first make sure the destination is absent. Vita
			// newlib can therefore provide relative-path normalization without
			// triggering its destructive replace behavior.
			return rename(cString::To8Char(asSource).c_str(),
				cString::To8Char(asDestination).c_str()) == 0;
		}

		bool StreamSyncDevice(const tWString &asPath)
		{
			const tString sPath = cString::To8Char(asPath);
			const size_t lDeviceEnd = sPath.find(':');
			if(lDeviceEnd == tString::npos) return true;
			const tString sDevice = sPath.substr(0, lDeviceEnd + 1);
			return sceIoSync(sDevice.c_str(), 0) >= 0;
		}

		bool StreamRecoverFile(const tWString &asDestination)
		{
			const tWString sTemporary = asDestination + _W(".tmp");
			const tWString sBackup = StreamBackupFileName(asDestination);
			if(cPlatform::FileExists(asDestination))
			{
				// A published destination always wins. These files can only be
				// remnants from an interrupted or just-completed replacement.
				// Its contents were synced before publication; make the directory
				// entry durable before discarding the rollback copy.
				cPlatform::RemoveFile(sTemporary);
				if(cPlatform::FileExists(sBackup))
				{
					if(!StreamSyncDevice(asDestination)) return false;
					cPlatform::RemoveFile(sBackup);
					if(cPlatform::FileExists(sBackup)) return false;
					(void)StreamSyncDevice(asDestination);
				}
				return true;
			}

			if(cPlatform::FileExists(sBackup))
			{
				// Never promote .tmp: a process interruption can leave it only
				// partly flushed. Restore the last published save instead.
				cPlatform::RemoveFile(sTemporary);
				if(!StreamRenameFile(sBackup, asDestination)) return false;
				return StreamSyncDevice(asDestination);
			}

			cPlatform::RemoveFile(sTemporary);
			return true;
		}

		bool StreamPrepareLoadFile(const tWString &asRequested,
			tWString &asResolved)
		{
			asResolved = asRequested;
			tWString sOriginal;
			if(StreamOriginalFileName(asRequested, sOriginal) &&
				(cPlatform::FileExists(sOriginal) ||
				 cPlatform::FileExists(sOriginal + _W(".tmp"))))
			{
				// The save scanner deliberately sees extension-preserving
				// backups. If it selected one during recovery, reconcile the
				// canonical transaction rather than treating the backup as an
				// unrelated save and leaving its large .tmp orphaned.
				if(!StreamRecoverFile(sOriginal)) return false;
				asResolved = sOriginal;
				return true;
			}
			return StreamRecoverFile(asRequested);
		}
	#endif

		bool StreamReplaceFile(const tWString &asTemporary,
			const tWString &asDestination)
		{
		#if defined(HPL2_VITA)
			// Vita newlib implements rename() by removing an existing target
			// before calling sceIoRename(). Keep the prior save recoverable if
			// that second operation fails or the application is interrupted.
			if(!StreamSyncDevice(asTemporary)) return false;
			const tWString sBackup = StreamBackupFileName(asDestination);
			bool bHaveBackup = cPlatform::FileExists(sBackup);
			if(cPlatform::FileExists(asDestination))
			{
				if(bHaveBackup)
				{
					cPlatform::RemoveFile(sBackup);
					bHaveBackup = cPlatform::FileExists(sBackup);
					if(bHaveBackup) return false;
				}
				if(!StreamRenameFile(asDestination, sBackup)) return false;
				bHaveBackup = true;
				if(!StreamSyncDevice(asDestination))
				{
					if(!cPlatform::FileExists(asDestination))
						(void)StreamRenameFile(sBackup, asDestination);
					(void)StreamSyncDevice(asDestination);
					return false;
				}
			}

			if(!StreamRenameFile(asTemporary, asDestination))
			{
				if(bHaveBackup && !cPlatform::FileExists(asDestination))
				{
					(void)StreamRenameFile(sBackup, asDestination);
					(void)StreamSyncDevice(asDestination);
				}
				return false;
			}
			// The temporary data was fsynced before either rename. Keep the old
			// save until the new destination entry is durable as well.
			if(!StreamSyncDevice(asDestination)) return false;
			if(bHaveBackup)
			{
				cPlatform::RemoveFile(sBackup);
				if(cPlatform::FileExists(sBackup)) return false;
				(void)StreamSyncDevice(asDestination);
			}
			return true;
		#elif defined(_WIN32)
			return MoveFileExW(asTemporary.c_str(), asDestination.c_str(),
				MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE;
		#else
			return rename(cString::To8Char(asTemporary).c_str(),
				cString::To8Char(asDestination).c_str()) == 0;
		#endif
		}
	}

    const char*	GetTabs()
	{
		gsTabString ="";
		for(int i=0; i<glTabs;++i) gsTabString += "   ";
		return gsTabString.c_str();
	}

	cSerializeClass::cSerializeClass(const char* asName,const char* asParent,
									cSerializeMemberField* apMemberFields,size_t alSize,
									iSerializable* (*apCreateFunc)())
	{
		gvSerializeTempClasses[glSerializeTempClassesNum] = cSerializeSavedClass(asName,asParent,
													apMemberFields,alSize,apCreateFunc);

		glSerializeTempClassesNum++;
	}

	//-----------------------------------------------------------------------

	void cSerializeClass::SetLog(bool abX)
	{
		gbLog = abX;
	}

	bool cSerializeClass::GetLog()
	{
		return gbLog;
	}

	//-----------------------------------------------------------------------

	void cSerializeClass::PrintMembers(iSerializable* apData)
	{
		SetUpData();

		cSerializeMemberFieldIterator classIt = GetMemberFieldIterator(apData);

		Log("Members of class '%s':\n", apData->Serialize_GetTopClass().c_str());
		while(classIt.HasNext())
		{
			cSerializeMemberField *pField = classIt.GetNext();

			Log(" '%s':'%s' type: %d offset: %d\n",pField->msName.c_str(),
				ValueToString(apData,pField->mlOffset,pField->mType),
				pField->mType, pField->mlOffset);
		}
	}

	//-----------------------------------------------------------------------

	bool cSerializeClass::SaveToFile(iSerializable* apData, const tWString &asFile,const tString &asRoot, bool abCompressAndCrc)
	{
	#if defined(HPL2_VITA)
		// TinyXML's retained save DOM can be tens of MiB for entity-dense maps,
		// on top of both the live world and its save-data snapshot. The normal
		// Vita save format is uncompressed XML, so write that same structure as
		// a bounded stream instead of keeping a third complete representation.
		if(abCompressAndCrc == false)
			return SaveToFileStreaming(apData, asFile, asRoot);
	#endif

		SetUpData();

		glTabs=0;

		TiXmlDocument* pXmlDoc = hplNew( TiXmlDocument, () );

		//Create root
		TiXmlElement XmlRoot(asRoot.c_str());
		TiXmlElement* pRootElem = static_cast<TiXmlElement*>(pXmlDoc->InsertEndChild(XmlRoot));

		SaveToElement(apData,"",pRootElem);

		///////////////////////////////
		//Normal Save
		if(abCompressAndCrc==false)
		{
			FILE *pFile = cPlatform::OpenFile(asFile, _W("w+"));
			if(pFile==NULL)
			{
				Error("Unable to open serialized file '%s' as w+! Invalid filepointer returned!\n", cString::To8Char(asFile).c_str());
				return false;
			}

			// Enable buffered writing to disk
			char buffer[8*1024];
			setvbuf(pFile, buffer, _IOFBF, 8*1024);

			bool bRet = pXmlDoc->SaveFile(pFile);
			if(bRet==false)
				Error("Couldn't save class to '%s'\n", asFile.c_str());
		
			if(pFile) fclose(pFile);

			hplDelete(pXmlDoc);
			return bRet;
		}
		///////////////////////////////
		//Compressed Save
		else
		{
			/////////////////////////////
			// Get the data
			tString sData;
			sData << *pXmlDoc;

			/////////////////////////////
			// Compress the data
			cBinaryBuffer destBuffer;

			destBuffer.AddCRC_Begin();

			if(destBuffer.CompressAndAdd(&sData[0], sData.size()+1)==false)
			{
				Error("Unable to compress data for serialized data '%s'!\n", cString::To8Char(asFile).c_str());
				return false;
			}

			destBuffer.AddCRC_End(kSavedDataCRCKey);

			/////////////////////////////
			// Save the file
			if(destBuffer.Save(asFile)==false)
			{
				Error("Unable to save serialized file '%s'!\n", cString::To8Char(asFile).c_str());
				return false;
			}

			return true;
		}
	}

	//-----------------------------------------------------------------------

	bool cSerializeClass::SaveToFileStreaming(iSerializable* apData,
		const tWString &asFile, const tString &asRoot)
	{
		SetUpData();
		glTabs = 0;
	#if defined(HPL2_VITA)
		if(!StreamRecoverFile(asFile))
		{
			Error("Couldn't recover the previous streamed save '%s'.\n",
				cString::To8Char(asFile).c_str());
			return false;
		}
	#endif
		const tWString sTemporaryFile = asFile + _W(".tmp");
		cPlatform::RemoveFile(sTemporaryFile);

		FILE *pFile = cPlatform::OpenFile(sTemporaryFile, _W("w+"));
		if(pFile == NULL)
		{
			Error("Unable to open temporary streamed serialized file '%s' as w+! "
				"Invalid filepointer returned!\n",
				cString::To8Char(sTemporaryFile).c_str());
			return false;
		}

		char buffer[8 * 1024];
		setvbuf(pFile, buffer, _IOFBF, sizeof(buffer));

		bool bRet = false;
		try
		{
			TiXmlElement rootElement(asRoot.c_str());
			bRet = StreamWriteElementStart(pFile, rootElement, 0) &&
				SaveToStreamElement(apData, "", pFile, false, 1) &&
				StreamWriteElementEnd(pFile, asRoot.c_str(), 0) &&
				ferror(pFile) == 0;
		}
		catch(const std::bad_alloc&)
		{
			bRet = false;
		}
		catch(...)
		{
			bRet = false;
		}

		if(bRet && !StreamFlushFile(pFile)) bRet = false;
		if(fclose(pFile) != 0) bRet = false;
		if(bRet)
		{
			try
			{
				bRet = StreamReplaceFile(sTemporaryFile, asFile);
			}
			catch(...)
			{
				bRet = false;
			}
		}
		if(!bRet)
		{
			cPlatform::RemoveFile(sTemporaryFile);
			Error("Couldn't stream serialized data; the temporary file was removed.\n");
		}
		return bRet;
	}

	//-----------------------------------------------------------------------

	bool cSerializeClass::SaveToStreamElement(iSerializable* apData,
		const tString &asName, FILE *apFile, bool abIsPointer, int alDepth)
	{
		SetUpData();
		if(apData == NULL) return true;

		TiXmlElement classElement(abIsPointer ? "class_ptr" : "class");
		classElement.SetAttribute("type",
			apData->Serialize_GetTopClass().c_str());
		classElement.SetAttribute("name", asName.c_str());
		if(StreamWriteElementStart(apFile, classElement, alDepth) == false)
			return false;

		if(gbLog)
			Log("---Streaming class '%s' Begin---\n",
				apData->Serialize_GetTopClass().c_str());

		cSerializeMemberFieldIterator classIt = GetMemberFieldIterator(apData);
		while(classIt.HasNext())
		{
			cSerializeMemberField *pField = classIt.GetNext();
			bool bFieldSaved = true;
			switch(pField->mMainType)
			{
			case eSerializeMainType_Variable:
				bFieldSaved = SaveStreamVariable(apFile, alDepth + 1,
					pField, apData);
				break;
			case eSerializeMainType_Array:
				bFieldSaved = SaveStreamArray(apFile, alDepth + 1,
					pField, apData);
				break;
			case eSerializeMainType_Container:
				bFieldSaved = SaveStreamContainer(apFile, alDepth + 1,
					pField, apData);
				break;
			}
			if(bFieldSaved == false) return false;
		}

		if(gbLog)
			Log("---Done streaming class '%s' ---\n",
				apData->Serialize_GetTopClass().c_str());
		return StreamWriteElementEnd(apFile,
			abIsPointer ? "class_ptr" : "class", alDepth);
	}

	//-----------------------------------------------------------------------

	void cSerializeClass::SaveToElement(iSerializable* apData,const tString &asName, TiXmlElement *apParent,
										bool abIsPointer)
	{
		SetUpData();

		if(apData==NULL) return;

		//Create element
		TiXmlElement* pClassElem=NULL;

		if(abIsPointer)
		{
			TiXmlElement XmlClassElem("class_ptr");
			pClassElem = static_cast<TiXmlElement*>(apParent->InsertEndChild(XmlClassElem));
		}
		else
		{
			TiXmlElement XmlClassElem("class");
			pClassElem = static_cast<TiXmlElement*>(apParent->InsertEndChild(XmlClassElem));
		}

		
		//Set attributes
		pClassElem->SetAttribute("type",apData->Serialize_GetTopClass().c_str());
		pClassElem->SetAttribute("name",asName.c_str());

		if(gbLog) Log("---Saving class '%s' Begin---\n",apData->Serialize_GetTopClass().c_str());

		cSerializeMemberFieldIterator classIt = GetMemberFieldIterator(apData);
		
		while(classIt.HasNext())
		{
			cSerializeMemberField *pField = classIt.GetNext();
		
			if(gbLog) Log(" Field : '%s', MainType: %d Type: %d\n",pField->msName.c_str(), pField->mMainType, pField->mType);

			switch(pField->mMainType)
			{
				// VARIABLE /////////////////////////////////
				case eSerializeMainType_Variable:
				{
					SaveVariable(pClassElem,pField, apData);
					break;
				}
				// ARRAY ////////////////////////////////////
				case eSerializeMainType_Array:
				{
					SaveArray(pClassElem,pField, apData);
					break;
				}
				// CONTAINER ////////////////////////////////////
				case eSerializeMainType_Container:
				{
					SaveContainer(pClassElem,pField, apData);
					break;
				}
			}
		}

		if(gbLog) Log("---Done saving class '%s' ---\n",apData->Serialize_GetTopClass().c_str());
  	}

	//-----------------------------------------------------------------------

	bool cSerializeClass::ResolveLoadFile(const tWString &asFile,
		tWString &asResolvedFile, bool abCompressedAndCrc)
	{
		asResolvedFile = asFile;
	#if defined(HPL2_VITA)
		if(!abCompressedAndCrc)
			return StreamPrepareLoadFile(asFile, asResolvedFile);
	#else
		(void)abCompressedAndCrc;
	#endif
		return true;
	}

	//-----------------------------------------------------------------------

	bool cSerializeClass::LoadFromFile(iSerializable* apData, const tWString &asFile, bool abCompressedAndCrc)
	{
		if(apData == NULL) return false;
		try
		{
			SetUpData();
			tWString sLoadFile;
			if(!ResolveLoadFile(asFile, sLoadFile, abCompressedAndCrc))
			{
				Error("Couldn't recover the previous streamed save '%s'.\n",
					cString::To8Char(asFile).c_str());
				return false;
			}
			glTabs=0;
			// Keep the document scoped so an allocation failure in TinyXML or
			// reflected materialization cannot leak the partial DOM.
			TiXmlDocument xmlDoc;

			///////////////////////////////
			//Normal Load
			if(abCompressedAndCrc==false)
			{
			#if defined(HPL2_VITA)
				char vXmlInputError[256];
				const bool bXmlLoaded = LoadTinyXmlFileFromKernelScratch(
					xmlDoc, sLoadFile,
					TinyXmlInputPolicy::kMaximumSaveXmlFileBytes,
					vXmlInputError, sizeof(vXmlInputError));
				if(!bXmlLoaded)
				{
					Error("Couldn't load saved class file '%s': %s.\n",
						cString::To8Char(sLoadFile).c_str(), vXmlInputError);
					return false;
				}
			#else
			#ifdef WIN32
				FILE *pFile = _wfopen(sLoadFile.c_str(),_W("rb"));
			#else
				FILE *pFile = fopen(cString::To8Char(sLoadFile).c_str(),"rb");
			#endif

				if(pFile==NULL)
				{
					Error("Unable to open serialized file '%s' as rb! Invalid filepointer returned!\n", cString::To8Char(sLoadFile).c_str());
					return false;
				}
				cFileGuard fileGuard(pFile);
				const bool bXmlLoaded = xmlDoc.LoadFile(fileGuard.Get());
				if(bXmlLoaded==false)
				{
					Error("Couldn't load saved class file '%s' from %s!\n",
						cString::To8Char(sLoadFile).c_str(),
						xmlDoc.ErrorDesc());
					return false;
				}
				fileGuard.Close();
			#endif
			}
			///////////////////////////////
			//Compressed Load
			else
			{
				////////////////////////////////
				// Get compressed data
				cBinaryBuffer compBuffer;
				if(compBuffer.Load(sLoadFile)==false)
				{
					Error("Unable to open serialized file '%s'!\n", cString::To8Char(sLoadFile).c_str());
					return false;
				}

				////////////////////////////////
				// Check CRC
				if(compBuffer.CheckInternalCRC(kSavedDataCRCKey)==false)
				{
					Error("CRC check for serialized file '%s' failed!\n", cString::To8Char(sLoadFile).c_str());
					return false;
				}

				////////////////////////////////
				// Uncompress data
				cBinaryBuffer textBuffer;
				if(textBuffer.DecompressAndAddFromBuffer(&compBuffer, false)==false)
				{
					Error("Unable to decompress serialized data '%s'!\n", cString::To8Char(sLoadFile).c_str());
					return false;
				}

				////////////////////
				//Load xml
				xmlDoc.Parse(textBuffer.GetDataPointer());
			}

			//Get root
			TiXmlElement* pRootElem = xmlDoc.RootElement();
			if(pRootElem == NULL)
			{
				Error("Serialized file '%s' has no XML root element!\n",
					cString::To8Char(sLoadFile).c_str());
				return false;
			}

			//Get first, there should only be ONE class at the root.
			TiXmlElement* pClassElem = pRootElem->FirstChildElement("class");
			if(pClassElem == NULL)
			{
				Error("Serialized file '%s' has no root class element!\n",
					cString::To8Char(sLoadFile).c_str());
				return false;
			}

			LoadFromElement(apData,pClassElem);
			xmlDoc.Clear();
			return true;
		}
		catch(const std::bad_alloc&)
		{
			Error("Out of memory while loading serialized data.\n");
			return false;
		}
		catch(...)
		{
			Error("Unexpected failure while loading serialized data.\n");
			return false;
		}
	}

	//-----------------------------------------------------------------------

	void cSerializeClass::LoadFromElement(iSerializable* apData, TiXmlElement *apElement,
											bool abIsPointer)
	{
		if(apData == NULL || apElement == NULL) return;
		SetUpData();

		cSerializeSavedClass *pClass = GetClass(apData->Serialize_GetTopClass());
		if(pClass==NULL) return;

		if(gbLog) {
			Log("%sBegin class %s\n",GetTabs(),pClass->msName);
			++glTabs;
		}

		TiXmlElement *pMemberElem = apElement->FirstChildElement();
		for(; pMemberElem != NULL; pMemberElem = pMemberElem->NextSiblingElement())
		{
			tString sMainType = pMemberElem->Value();

			if(gbLog) Log("%sMember field type %s\n",GetTabs(),sMainType.c_str());

			if(sMainType == "var")
			{
				LoadVariable(pMemberElem,apData,pClass);
			}
			else if(sMainType == "array")
			{
				LoadArray(pMemberElem,apData,pClass);
			}
			else if(sMainType == "class")
			{
				LoadClass(pMemberElem,apData,pClass);
			}
			else if(sMainType == "class_ptr")
			{
				LoadClassPointer(pMemberElem,apData,pClass);
			}
			else if(sMainType == "container")
			{
				LoadContainer(pMemberElem,apData,pClass);
			}
		}

		if(gbLog) {
			--glTabs;
			Log("%sEnd class %s\n",GetTabs(),pClass->msName);
		}
	}

	//-----------------------------------------------------------------------

	cSerializeSavedClass * cSerializeClass::GetClass(const tString &asName)
	{
		SetUpData();
		
		tSerializeSavedClassMapIt it = m_mapSavedClasses.find(asName);
		if(it == m_mapSavedClasses.end()) {
			Warning("Serialize class '%s' not found!\n",asName.c_str());
			return NULL;
		}
        
		return &it->second;
	}

	//-----------------------------------------------------------------------

	cSerializeMemberFieldIterator cSerializeClass::GetMemberFieldIterator(iSerializable* apData)
	{
		cSerializeSavedClass *pClass = GetClass(apData->Serialize_GetTopClass());

		return cSerializeMemberFieldIterator(pClass);
	}

	//-----------------------------------------------------------------------

	#define ValueTypePointer(aObject, aOffset, aType)	(aType*)(((char*)aObject)+aOffset)
	#define ValuePointer(aObject, aOffset)				(((char*)aObject)+aOffset)
	#define PointerValue(aPointer,aType)				(*((aType*)aPointer))

	const char* cSerializeClass::ValueToString(void* apData, size_t alOffset, eSerializeType aType)
	{
		void *pVal = ValuePointer(apData,alOffset);

		switch(aType)
		{
			/////////// BOOL ////////////////////////////////
			case eSerializeType_Bool:
			{
				if(PointerValue(pVal,bool)==0) return "false";
				else return "true";
				break;
			}

			/////////// INT 32 ////////////////////////////////
			case eSerializeType_Int32:
			{
				sprintf(msTempCharArray, "%d", PointerValue(pVal,int));
				return msTempCharArray; break;
			}

			/////////// FLOAT 32 ////////////////////////////////
			case eSerializeType_Float32:
			{
				sprintf(msTempCharArray, "%f", PointerValue(pVal,float));
				return msTempCharArray; break;
			}

			/////////// STRING ////////////////////////////////
			case eSerializeType_String:
			{
				tString &sVal = PointerValue(pVal,tString);
				return sVal.c_str(); break;
			}

			/////////// VECTOR 2L ////////////////////////////////
			case eSerializeType_Vector2l:
			{
				cVector2l &vVec = PointerValue(pVal,cVector2l);
				sprintf(msTempCharArray, "%d %d",vVec.x, vVec.y);
				return msTempCharArray; break;
			}

			/////////// VECTOR 2F ////////////////////////////////
			case eSerializeType_Vector2f:
			{
				cVector2f &vVec = PointerValue(pVal,cVector2f);
				sprintf(msTempCharArray, "%f %f",vVec.x, vVec.y);
				return msTempCharArray; break;
			}

			/////////// VECTOR 3L ////////////////////////////////
			case eSerializeType_Vector3l:
			{
				cVector3l &vVec = PointerValue(pVal,cVector3l);
				sprintf(msTempCharArray, "%d %d %d",vVec.x, vVec.y,vVec.z);
				return msTempCharArray; break;
			}

			/////////// VECTOR 3F ////////////////////////////////
			case eSerializeType_Vector3f:
			{
				cVector3f &vVec = PointerValue(pVal,cVector3f);
				sprintf(msTempCharArray, "%f %f %f",vVec.x, vVec.y, vVec.z);
				return msTempCharArray; break;
			}

			/////////// MATRIX F ////////////////////////////////
			case eSerializeType_Matrixf:
			{
				cMatrixf &Mtx = PointerValue(pVal,cMatrixf);
				sprintf(msTempCharArray, "%f %f %f %f "
										 "%f %f %f %f "
										 "%f %f %f %f "
										 "%f %f %f %f",
										Mtx.m[0][0],Mtx.m[0][1],Mtx.m[0][2],Mtx.m[0][3],
										Mtx.m[1][0],Mtx.m[1][1],Mtx.m[1][2],Mtx.m[1][3],
										Mtx.m[2][0],Mtx.m[2][1],Mtx.m[2][2],Mtx.m[2][3],
										Mtx.m[3][0],Mtx.m[3][1],Mtx.m[3][2],Mtx.m[3][3]);
				return msTempCharArray; break;
			}

			/////////// COLOR ////////////////////////////////
			case eSerializeType_Color:
			{
				cColor Col = PointerValue(pVal,cColor);
				sprintf(msTempCharArray, "%f %f %f %f",Col.r, Col.g, Col.b, Col.a);
				return msTempCharArray; break;
			}

			/////////// RECT 2L ////////////////////////////////
			case eSerializeType_Rect2l:
			{
				cRect2l &vR = PointerValue(pVal,cRect2l);
				sprintf(msTempCharArray, "%d %d %d %d",vR.x, vR.y, vR.w, vR.h);
				return msTempCharArray; break;
			}

			/////////// RECT 2F ////////////////////////////////
			case eSerializeType_Rect2f:
				{
					cRect2f &vR = PointerValue(pVal,cRect2f);
					sprintf(msTempCharArray, "%f %f %f %f",vR.x, vR.y, vR.w, vR.h);
					return msTempCharArray; break;
				}

			/////////// PLANE F ////////////////////////////////
			case eSerializeType_Planef:
			{
				cPlanef &vP = PointerValue(pVal,cPlanef);
				sprintf(msTempCharArray, "%f %f %f %f",vP.a, vP.b, vP.c, vP.d);
				return msTempCharArray; break;
			}

			/////////// WSTRING ////////////////////////////////
			case eSerializeType_WString:
			{
				msTempString = "";
				tWString &wsString = PointerValue(pVal,tWString);
				for(size_t i=0; i<wsString.length(); ++i)
				{
					msTempString += cString::ToString((int)wsString[i]) + " ";
				}
				return msTempString.c_str(); break;
			}

		}


		return "";
	}

	//-----------------------------------------------------------------------

	void cSerializeClass::StringToValue(void* apData, size_t alOffset, eSerializeType aType,
										const char* asVal)
	{
		void *pVal = ValuePointer(apData,alOffset);

		switch(aType)
		{
			/////////// BOOL ////////////////////////////////
			case eSerializeType_Bool:
			{
				PointerValue(pVal,bool) = cString::ToBool(asVal,false);
				break;
			}

			////////// INT 32 ////////////////////////////////
			case eSerializeType_Int32:
			{
				PointerValue(pVal,int) = cString::ToInt(asVal,0);
				break;
			}
			////////// FLOAT 32 ////////////////////////////////
			case eSerializeType_Float32:
			{
				PointerValue(pVal,float) = cString::ToFloat(asVal,0);
				break;
			}
			////////// STRING ////////////////////////////////
			case eSerializeType_String:
			{
				PointerValue(pVal,tString) = cString::ToString(asVal,"");
				break;
			}

			/////////// VECTOR 2L ////////////////////////////////
			case eSerializeType_Vector2l:
			{
				tIntVec vVals; vVals.reserve(2);
				cString::GetIntVec(asVal,vVals,NULL);

				PointerValue(pVal,cVector2l).FromVec(&vVals[0]);

				break;
			}

			/////////// VECTOR 2F ////////////////////////////////
			case eSerializeType_Vector2f:
			{
				tFloatVec vVals; vVals.reserve(2);
				cString::GetFloatVec(asVal,vVals,NULL);

				PointerValue(pVal,cVector2f).FromVec(&vVals[0]);

				break;
			}

			/////////// VECTOR 3L ////////////////////////////////
			case eSerializeType_Vector3l:
			{
				tIntVec vVals; vVals.reserve(3);
				cString::GetIntVec(asVal,vVals,NULL);

				PointerValue(pVal,cVector3l).FromVec(&vVals[0]);

				break;
			}

			/////////// VECTOR 3F ////////////////////////////////
			case eSerializeType_Vector3f:
			{
				tFloatVec vVals; vVals.reserve(3);
				cString::GetFloatVec(asVal,vVals,NULL);

				PointerValue(pVal,cVector3f).FromVec(&vVals[0]);

				break;
			}

			/////////// MATRIX F ////////////////////////////////
			case eSerializeType_Matrixf:
			{
				tFloatVec vVals; vVals.reserve(16);
				cString::GetFloatVec(asVal,vVals,NULL);

				PointerValue(pVal,cMatrixf).FromVec(&vVals[0]);

				break;
			}

			/////////// COLOR ////////////////////////////////
			case eSerializeType_Color:
			{
				tFloatVec vVals; vVals.reserve(4);
				cString::GetFloatVec(asVal,vVals,NULL);

				PointerValue(pVal,cColor).FromVec(&vVals[0]);

				break;
			}

			/////////// RECT 2L ////////////////////////////////
			case eSerializeType_Rect2l:
			{
				tIntVec vVals; vVals.reserve(4);
				cString::GetIntVec(asVal,vVals,NULL);

				PointerValue(pVal,cRect2l).FromVec(&vVals[0]);

				break;
			}

			/////////// RECT 2F ////////////////////////////////
			case eSerializeType_Rect2f:
			{
				tFloatVec vVals; vVals.reserve(4);
				cString::GetFloatVec(asVal,vVals,NULL);

				PointerValue(pVal,cRect2f).FromVec(&vVals[0]);

				break;
			}

			/////////// PLANE 2F ////////////////////////////////
			case eSerializeType_Planef:
			{
				tFloatVec vVals; vVals.reserve(4);
				cString::GetFloatVec(asVal,vVals,NULL);

				PointerValue(pVal,cPlanef).FromVec(&vVals[0]);

				break;
			}

			/////////// WSTRING ////////////////////////////////
			case eSerializeType_WString:
			{
				PointerValue(pVal,tWString) = cString::Get16BitFromArray(asVal);
				break;
			}

		}
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PUBLIC SERIALIZE CLASS METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	void cSerializeClass::SaveVariable(TiXmlElement *apElement, cSerializeMemberField *apField,
										iSerializable* apData)
	{
		//CLASS
		if(apField->mType == eSerializeType_Class)
		{
			void *pClassData = ValuePointer(apData,apField->mlOffset);

			SaveToElement((iSerializable*)pClassData,apField->msName,apElement);
		}
		//CLASS POINTER
		else if(apField->mType == eSerializeType_ClassPointer)
		{
			iSerializable** pFieldData = (iSerializable**)ValuePointer(apData,apField->mlOffset);

			SaveToElement(*pFieldData,apField->msName,apElement,true);
		}
		//NORMAL VAR
		else
		{
			TiXmlElement XmlVarElem("var");
			TiXmlElement* pVarElem = static_cast<TiXmlElement*>(apElement->InsertEndChild(XmlVarElem));

			pVarElem->SetAttribute("type",apField->mType);
			pVarElem->SetAttribute("name",apField->msName.c_str());
			pVarElem->SetAttribute("val",ValueToString(apData,apField->mlOffset,apField->mType));
		}
	}

	//-----------------------------------------------------------------------

	void cSerializeClass::SaveArray(TiXmlElement *apElement, cSerializeMemberField *apField,
									iSerializable* apData)
	{
		void *pArrayData = ValuePointer(apData,apField->mlOffset);

		TiXmlElement XmlArrayElem("array");
		TiXmlElement* pArrayElem = static_cast<TiXmlElement*>(apElement->InsertEndChild(XmlArrayElem));

		pArrayElem->SetAttribute("type",apField->mType);
		pArrayElem->SetAttribute("name",apField->msName.c_str());
		pArrayElem->SetAttribute("size",(int)apField->mlArraySize);


		// CLASS ////////////////////////////////////////////
		if(apField->mType == eSerializeType_Class)
		{
			cSerializeSavedClass *pClass = GetClass(((iSerializable*)pArrayData)->Serialize_GetTopClass());
			size_t lClassSize = pClass->mlSize;

			for(size_t i=0; i< apField->mlArraySize; i++)
			{
				size_t lOffset = lClassSize * i;

				SaveToElement((iSerializable*)ValuePointer(pArrayData,lOffset),"",pArrayElem);
			}
		}
		// CLASS POINTER /////////////////////////////////////
		else if(apField->mType == eSerializeType_ClassPointer)
		{
			iSerializable ** pClassDataPtr = (iSerializable **)pArrayData;

			if(*pClassDataPtr==NULL){
				Warning("Array %s is NULL!\n",apField->msName.c_str());
				return;
			}

			pArrayElem->SetAttribute("class_type",(*pClassDataPtr)->Serialize_GetTopClass().c_str());

			for(size_t i=0; i< apField->mlArraySize; i++)
			{
				size_t lOffset = sizeof(void*) * i;

				iSerializable **pValue = (iSerializable**)ValuePointer(pArrayData,lOffset);
				SaveToElement(*pValue,"",pArrayElem,true);
			}
		}
		// VARIABLE /////////////////////////////////////////
		else
		{
			for(size_t i=0; i< apField->mlArraySize; i++)
			{
				size_t lOffset = SizeOfType(apField->mType)* i;

				TiXmlElement XmlClassElem("var");
				TiXmlElement* pVarElem = static_cast<TiXmlElement*>(pArrayElem->InsertEndChild(XmlClassElem));

				pVarElem->SetAttribute("val",ValueToString(pArrayData,lOffset,apField->mType));
			}
		}
	}

	//-----------------------------------------------------------------------

	void cSerializeClass::SaveContainer(TiXmlElement *apElement, cSerializeMemberField *apField,
		iSerializable* apData)
	{
		iContainer* pCont = (iContainer*)ValuePointer(apData,apField->mlOffset);

		iContainerIterator* pContIt = pCont->CreateIteratorPtr();
		if(pContIt == NULL) return;
		cContainerIteratorGuard iteratorGuard(pContIt);

		TiXmlElement XmlArrayElem("container");
		TiXmlElement* pArrayElem = static_cast<TiXmlElement*>(apElement->InsertEndChild(XmlArrayElem));

		pArrayElem->SetAttribute("type",apField->mType);
		pArrayElem->SetAttribute("name",apField->msName.c_str());

		// CLASS ////////////////////////////////////////////
		if(apField->mType == eSerializeType_Class)
		{
			pArrayElem->SetAttribute("class_type",apField->msClassName.c_str());

			while(pContIt->HasNext())
			{
				iSerializable *pData =  (iSerializable*)pContIt->NextPtr();

                SaveToElement(pData,"",pArrayElem);
			}
		}
		// CLASS POINTER /////////////////////////////////////
		else if(apField->mType == eSerializeType_ClassPointer)
		{
			while(pContIt->HasNext())
			{
				iSerializable **pData =  (iSerializable**)pContIt->NextPtr();

				SaveToElement(*pData,"",pArrayElem,true);
			}
		}
		// VARIABLE /////////////////////////////////////////
		else
		{
			while(pContIt->HasNext())
			{
				TiXmlElement XmlClassElem("var");
				TiXmlElement* pVarElem = static_cast<TiXmlElement*>(pArrayElem->InsertEndChild(XmlClassElem));

				 void *pData = const_cast<void *>(pContIt->NextPtr());

				pVarElem->SetAttribute("val",ValueToString(pData,0,apField->mType));
			}
		}

	}


	//-----------------------------------------------------------------------

	bool cSerializeClass::SaveStreamVariable(FILE *apFile, int alDepth,
		cSerializeMemberField *apField, iSerializable *apData)
	{
		if(apField->mType == eSerializeType_Class)
		{
			void *pClassData = ValuePointer(apData, apField->mlOffset);
			return SaveToStreamElement(static_cast<iSerializable*>(pClassData),
				apField->msName, apFile, false, alDepth);
		}
		if(apField->mType == eSerializeType_ClassPointer)
		{
			iSerializable **pFieldData = reinterpret_cast<iSerializable**>(
				ValuePointer(apData, apField->mlOffset));
			return SaveToStreamElement(*pFieldData, apField->msName,
				apFile, true, alDepth);
		}

		TiXmlElement varElement("var");
		varElement.SetAttribute("type", static_cast<int>(apField->mType));
		varElement.SetAttribute("name", apField->msName.c_str());
		varElement.SetAttribute("val", ValueToString(apData,
			apField->mlOffset, apField->mType));
		return StreamWriteLeaf(apFile, varElement, alDepth);
	}

	//-----------------------------------------------------------------------

	bool cSerializeClass::SaveStreamArray(FILE *apFile, int alDepth,
		cSerializeMemberField *apField, iSerializable *apData)
	{
		void *pArrayData = ValuePointer(apData, apField->mlOffset);
		TiXmlElement arrayElement("array");
		arrayElement.SetAttribute("type", static_cast<int>(apField->mType));
		arrayElement.SetAttribute("name", apField->msName.c_str());
		arrayElement.SetAttribute("size",
			static_cast<int>(apField->mlArraySize));

		iSerializable **pClassDataPtr = NULL;
		if(apField->mType == eSerializeType_ClassPointer)
		{
			pClassDataPtr = reinterpret_cast<iSerializable**>(pArrayData);
			if(apField->mlArraySize > 0 && *pClassDataPtr != NULL)
			{
				arrayElement.SetAttribute("class_type",
					(*pClassDataPtr)->Serialize_GetTopClass().c_str());
			}
		}

		if(StreamWriteElementStart(apFile, arrayElement, alDepth) == false)
			return false;

		bool bRet = true;
		if(apField->mType == eSerializeType_Class)
		{
			if(apField->mlArraySize > 0)
			{
				cSerializeSavedClass *pClass = GetClass(
					static_cast<iSerializable*>(pArrayData)->Serialize_GetTopClass());
				if(pClass == NULL) return false;
				for(size_t i = 0; i < apField->mlArraySize && bRet; ++i)
				{
					bRet = SaveToStreamElement(reinterpret_cast<iSerializable*>(
						ValuePointer(pArrayData, pClass->mlSize * i)), "",
						apFile, false, alDepth + 1);
				}
			}
		}
		else if(apField->mType == eSerializeType_ClassPointer)
		{
			if(apField->mlArraySize > 0 && *pClassDataPtr == NULL)
			{
				Warning("Array %s is NULL!\n", apField->msName.c_str());
			}
			else
			{
				for(size_t i = 0; i < apField->mlArraySize && bRet; ++i)
				{
					iSerializable **pValue = reinterpret_cast<iSerializable**>(
						ValuePointer(pArrayData, sizeof(void*) * i));
					bRet = SaveToStreamElement(*pValue, "", apFile, true,
						alDepth + 1);
				}
			}
		}
		else
		{
			for(size_t i = 0; i < apField->mlArraySize && bRet; ++i)
			{
				TiXmlElement varElement("var");
				varElement.SetAttribute("val", ValueToString(pArrayData,
					SizeOfType(apField->mType) * i, apField->mType));
				bRet = StreamWriteLeaf(apFile, varElement, alDepth + 1);
			}
		}

		return bRet && StreamWriteElementEnd(apFile, "array", alDepth);
	}

	//-----------------------------------------------------------------------

	bool cSerializeClass::SaveStreamContainer(FILE *apFile, int alDepth,
		cSerializeMemberField *apField, iSerializable *apData)
	{
		iContainer *pContainer = reinterpret_cast<iContainer*>(
			ValuePointer(apData, apField->mlOffset));
		iContainerIterator *pIterator = pContainer->CreateIteratorPtr();
		if(pIterator == NULL) return false;
		cContainerIteratorGuard iteratorGuard(pIterator);

		TiXmlElement containerElement("container");
		containerElement.SetAttribute("type", static_cast<int>(apField->mType));
		containerElement.SetAttribute("name", apField->msName.c_str());
		if(apField->mType == eSerializeType_Class)
			containerElement.SetAttribute("class_type",
				apField->msClassName.c_str());

		bool bRet = StreamWriteElementStart(apFile, containerElement, alDepth);
		while(bRet && pIterator->HasNext())
		{
			if(apField->mType == eSerializeType_Class)
			{
				iSerializable *pValue = static_cast<iSerializable*>(
					pIterator->NextPtr());
				bRet = SaveToStreamElement(pValue, "", apFile, false,
					alDepth + 1);
			}
			else if(apField->mType == eSerializeType_ClassPointer)
			{
				iSerializable **pValue = reinterpret_cast<iSerializable**>(
					pIterator->NextPtr());
				bRet = SaveToStreamElement(*pValue, "", apFile, true,
					alDepth + 1);
			}
			else
			{
				void *pValue = const_cast<void*>(pIterator->NextPtr());
				TiXmlElement varElement("var");
				varElement.SetAttribute("val",
					ValueToString(pValue, 0, apField->mType));
				bRet = StreamWriteLeaf(apFile, varElement, alDepth + 1);
			}
		}
		return bRet && StreamWriteElementEnd(apFile, "container", alDepth);
	}

	//-----------------------------------------------------------------------


	void cSerializeClass::LoadVariable(TiXmlElement *apElement, iSerializable* apData,
										cSerializeSavedClass *apClass)
	{
		tString sName = cString::ToString(apElement->Attribute("name"),"");
		const char* sVal = apElement->Attribute("val");
		eSerializeType type = cString::ToInt(apElement->Attribute("type"),eSerializeMainType_NULL);

		if(gbLog) Log("%s Saving variable: %s val: %s type: %d\n",GetTabs(),sName.c_str(),sVal,(int)type);

		cSerializeMemberField *pField = GetMemberField(sName,apClass);
		if(pField==NULL) return;

		StringToValue(apData, pField->mlOffset,type,sVal);
   	}

	//-----------------------------------------------------------------------

	void cSerializeClass::LoadArray(TiXmlElement *apElement, iSerializable* apData,cSerializeSavedClass *apClass)
	{
		tString sName = cString::ToString(apElement->Attribute("name"),"");
		tString sClassType = cString::ToString(apElement->Attribute("class_type"),"");
		eSerializeType type = cString::ToInt(apElement->Attribute("type"),eSerializeMainType_NULL);
		size_t lSize = cString::ToInt(apElement->Attribute("size"),0);

		if(gbLog) {
			Log("%s Begin Saving array: '%s' classtype: %s type %d\n",GetTabs(),sName.c_str(),sClassType.c_str(),type);
			++glTabs;
		}

		cSerializeMemberField *pField = GetMemberField(sName,apClass);
		if(pField==NULL) return;

		void *pArrayData = ValuePointer(apData,pField->mlOffset);

		// CLASS ////////////////////////////////////////////
		if(pField->mType == eSerializeType_Class)
		{
			cSerializeSavedClass *pClass = GetClass(((iSerializable*)pArrayData)->Serialize_GetTopClass());
			size_t lClassSize = pClass->mlSize;

			size_t lCount=0;
			TiXmlElement *pVarElem = apElement->FirstChildElement();
			for(; pVarElem != NULL; pVarElem = pVarElem->NextSiblingElement(),++lCount)
			{
				size_t lOffset = lCount * lClassSize;

				LoadFromElement( (iSerializable*)ValuePointer(pArrayData,lOffset),pVarElem);
			}
		}
		// CLASS POINTER ////////////////////////////////////////////
		else if(pField->mType == eSerializeType_ClassPointer)
		{
			size_t lCount=0;
			TiXmlElement *pVarElem = apElement->FirstChildElement();
			for(; pVarElem != NULL; pVarElem = pVarElem->NextSiblingElement(),++lCount)
			{
				size_t lOffset = sizeof(void*) * lCount;
				iSerializable **pValuePtr = (iSerializable**)ValuePointer(pArrayData,lOffset);

				tString sClassType = cString::ToString(pVarElem->Attribute("type"),"");
				cSerializeSavedClass *pSavedClass = GetClass(sClassType);
				if(pSavedClass==NULL) continue;

				if(gbLog) Log("%s Element Class pointer: %s\n",GetTabs(),sClassType.c_str());

				//If NULL, then just create else delete and then create-
				//virtual pointers here...yes yes...
				if(*pValuePtr == NULL) {
					*pValuePtr = pSavedClass->mpCreateFunc();
				}
				else {
					hplDelete(*pValuePtr);
					*pValuePtr = pSavedClass->mpCreateFunc();
				}

				LoadFromElement(*pValuePtr ,pVarElem);
			}
		}
		// VARIABLE /////////////////////////////////////////
		else
		{
			size_t lCount=0;
			TiXmlElement *pVarElem = apElement->FirstChildElement();
			for(; pVarElem != NULL; pVarElem = pVarElem->NextSiblingElement(),++lCount)
			{
				const char* sVal = pVarElem->Attribute("val");

				if(gbLog) Log("%s Element variable val '%s'\n",GetTabs(),sVal);

				StringToValue(pArrayData,lCount * SizeOfType(type),type,sVal);
			}
		}

		if(gbLog) {
			--glTabs;
			Log("%s End Saving array: %s\n",GetTabs(),sName.c_str());
		}
	}

	//-----------------------------------------------------------------------

	void cSerializeClass::LoadClass(TiXmlElement *apElement, iSerializable* apData,cSerializeSavedClass *apClass)
	{
		tString sName = cString::ToString(apElement->Attribute("name"),"");

		cSerializeMemberField *pField = GetMemberField(sName,apClass);
		if(pField==NULL) return;

		iSerializable *pClassData = (iSerializable*)ValuePointer(apData,pField->mlOffset);

		if(gbLog) Log("%s Saving class name: '%s' top class: '%s'\n",GetTabs(),sName.c_str(),pClassData->Serialize_GetTopClass().c_str());

		LoadFromElement(pClassData,apElement);
	}

	//-----------------------------------------------------------------------

	void cSerializeClass::LoadClassPointer(TiXmlElement *apElement, iSerializable* apData,cSerializeSavedClass *apClass)
	{
		tString sName = cString::ToString(apElement->Attribute("name"),"");
		tString sType = cString::ToString(apElement->Attribute("type"),"");
		bool bNull = cString::ToBool(apElement->Attribute("null"),false);

		cSerializeMemberField *pField = GetMemberField(sName,apClass);
		if(pField==NULL) return;

		iSerializable **pClassDataPtr = (iSerializable**)ValuePointer(apData,pField->mlOffset);

		if(gbLog) Log("%s Saving classpointer name: '%s' type: '%s' null: %d\n",GetTabs(),sName.c_str(),
																				sType.c_str(),bNull?1:0);

		//TODO: Question is here if previous data should be deleted.
		if(bNull)
		{
			*pClassDataPtr = NULL;
			return;
		}

		//If it is NULL create new, else assume it is already created.
		if(*pClassDataPtr == NULL)
		{
			cSerializeSavedClass* pNewClass = GetClass(sType);
			if(pNewClass == NULL)
			{
				Error("Cannot deserialize unknown class pointer type '%s' for member '%s'.\n",
					sType.c_str(), sName.c_str());
				return;
			}
			*pClassDataPtr = pNewClass->mpCreateFunc();
		}

		LoadFromElement(*pClassDataPtr,apElement);
	}

	//-----------------------------------------------------------------------

	void cSerializeClass::LoadContainer(TiXmlElement *apElement, iSerializable* apData,cSerializeSavedClass *apClass)
	{
		tString sName = cString::ToString(apElement->Attribute("name"),"");
		eSerializeType type = cString::ToInt(apElement->Attribute("type"),eSerializeMainType_NULL);

		cSerializeMemberField *pField = GetMemberField(sName,apClass);
		if(pField==NULL) return;

		iContainer *pCont = (iContainer*)ValuePointer(apData,pField->mlOffset);

		if(gbLog){
			Log("%s Begin save container name: '%s' type %d\n",GetTabs(),sName.c_str(),type);
			++glTabs;
		}

		// CLASS ////////////////////////////////////////////
		if(pField->mType == eSerializeType_Class)
		{
			tString sClassType = cString::ToString(apElement->Attribute("class_type"),"");
			pCont->Clear();

			cSerializeSavedClass *pSavedClass = GetClass(sClassType);
			if(pSavedClass==NULL) return;

			TiXmlElement *pVarElem = apElement->FirstChildElement();
			for(; pVarElem != NULL; pVarElem = pVarElem->NextSiblingElement())
			{
				if(gbLog) Log("%sCreating element class %s\n",GetTabs(),sClassType.c_str());

				iSerializable *pData = pSavedClass->mpCreateFunc();

				LoadFromElement(pData,pVarElem);
				pCont->AddVoidClass(pData);

				hplDelete(pData);
			}
		}
		// CLASS POINTER ////////////////////////////////////////////
		else if(pField->mType == eSerializeType_ClassPointer)
		{
			//This should really be smart pointers.
			//Delete all and clear
			if(gbLog) Log("%sClearing container and deleting elements\n",GetTabs());

			iContainerIterator *pContIt = pCont->CreateIteratorPtr();
			if(pContIt != NULL)
			{
				cContainerIteratorGuard iteratorGuard(pContIt);
				while(pContIt->HasNext())
				{
					iSerializable **pContData =
						reinterpret_cast<iSerializable**>(pContIt->NextPtr());
					if(pContData != NULL) hplDelete(*pContData);
				}
			}
            if ( pCont->Size() > 0 )
            {
			    pCont->Clear();
            }

			TiXmlElement *pVarElem = apElement->FirstChildElement();
			for(; pVarElem != NULL; pVarElem = pVarElem->NextSiblingElement())
			{
				tString sClassType = cString::ToString(pVarElem->Attribute("type"),"");
				cSerializeSavedClass *pSavedClass = GetClass(sClassType);
				if(pSavedClass==NULL) continue;

				if(gbLog) Log("%s Container member class pointer '%s'\n",GetTabs(),sClassType.c_str());

				iSerializable *pData = pSavedClass->mpCreateFunc();

				LoadFromElement(pData,pVarElem,true);
				pCont->AddVoidPtr((void**)&pData);
			}
		}
		// VARIABLE /////////////////////////////////////////
		else
		{
			pCont->Clear();

			TiXmlElement *pVarElem = apElement->FirstChildElement();
			for(; pVarElem != NULL; pVarElem = pVarElem->NextSiblingElement())
			{
				const char* sVal = pVarElem->Attribute("val");
				void *pData = hplMalloc(SizeOfType(type));

				if(gbLog) Log("%s Element var val '%s' type: %d\n",GetTabs(),sVal,type);

				StringToValue(pData,0,type,sVal);
				pCont->AddVoidClass(pData);

				hplFree(pData);
			}
		}

		if(gbLog){
			--glTabs;
			Log("%s End save container name: '%s'\n",GetTabs(),sName.c_str());
		}
	}

	//-----------------------------------------------------------------------

	cSerializeMemberField * cSerializeClass::GetMemberField(const tString &asName,cSerializeSavedClass* apClass)
	{
		cSerializeMemberFieldIterator classIt = cSerializeMemberFieldIterator(apClass);

		while(classIt.HasNext())
		{
			cSerializeMemberField* pField = classIt.GetNext();

			if(asName == pField->msName) return pField;
		}

		Warning("Couldn't find member field '%s' in class '%s'\n",asName.c_str(), apClass->msName);
		return NULL;
	}

	//-----------------------------------------------------------------------

	size_t cSerializeClass::SizeOfType(eSerializeType aType)
	{
		switch(aType)
		{
			case eSerializeType_Bool:		return sizeof(bool);
			case eSerializeType_Int32:		return sizeof(int);
			case eSerializeType_Float32:	return sizeof(float);
			case eSerializeType_String:		return sizeof(tString);
			case eSerializeType_Vector2l:	return sizeof(cVector2l);
			case eSerializeType_Vector2f:	return sizeof(cVector2f);
			case eSerializeType_Vector3l:	return sizeof(cVector3l);
			case eSerializeType_Vector3f:	return sizeof(cVector3f);
			case eSerializeType_Matrixf:	return sizeof(cMatrixf);
			case eSerializeType_Color:		return sizeof(cColor);
			case eSerializeType_Rect2l:		return sizeof(cRect2l);
			case eSerializeType_Rect2f:		return sizeof(cRect2f);
			case eSerializeType_Planef:		return sizeof(cPlanef);
			case eSerializeType_WString:	return sizeof(tWString);
		}

		return 0;
	}

	//-----------------------------------------------------------------------


	void cSerializeClass::SetUpData()
	{
		if(mbDataSetup) return;

		mbDataSetup = true;

		for(int i=0; i< glSerializeTempClassesNum; i++)
		{
			m_mapSavedClasses.insert(tSerializeSavedClassMap::value_type(
							tString(gvSerializeTempClasses[i].msName),gvSerializeTempClasses[i])
							);
		}
	}

	//-----------------------------------------------------------------------

	void cSerializeClass::FillSaveClassMembersList(tSerializeSavedClassList *apList, cSerializeSavedClass* apClass)
	{
		if(apClass==NULL) return;
		apList->push_back(apClass);
		FillSaveClassMembersList(apList, GetClass(apClass->msParentName));
	}


	//-----------------------------------------------------------------------

}
