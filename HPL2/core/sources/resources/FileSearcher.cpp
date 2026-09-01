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

#include "resources/FileSearcher.h"
#include "resources/FileSearcherPathPolicy.h"

#include "system/LowLevelSystem.h"
#include "system/String.h"
#include "system/Platform.h"

#include "resources/LowLevelResources.h"

#if defined(HPL2_VITA)
#include <cstring>
#include <cwctype>
#include <psp2/io/dirent.h>
#endif

namespace hpl {

#if defined(HPL2_VITA)
	namespace
	{
		bool VitaFileMaskMatches(const wchar_t* apPattern,
			const wchar_t* apName)
		{
			switch(apPattern[0])
			{
			case L'\0':
				return apName[0] == L'\0';
			case L'*':
				return VitaFileMaskMatches(apPattern + 1, apName) ||
					(apName[0] != L'\0' &&
					 VitaFileMaskMatches(apPattern, apName + 1));
			case L'?':
				return apName[0] != L'\0' &&
					VitaFileMaskMatches(apPattern + 1, apName + 1);
			default:
				return std::towupper(apPattern[0]) ==
					std::towupper(apName[0]) &&
					VitaFileMaskMatches(apPattern + 1, apName + 1);
			}
		}

		bool VitaFindDirectoryEntries(const tWString& asPath,
			const tWString& asMask, tWStringList& alstFiles,
			tWStringList& alstDirectories)
		{
			const tString path = cString::To8Char(asPath);
			const SceUID directory = sceIoDopen(path.c_str());
			if(directory < 0) return false;

			bool success = true;
			for(;;)
			{
				SceIoDirent entry;
				std::memset(&entry, 0, sizeof(entry));
				const int result = sceIoDread(directory, &entry);
				if(result == 0) break;
				if(result < 0)
				{
					success = false;
					break;
				}
				if(entry.d_name[0] == '\0') continue;
				const tWString name = cString::To16Char(entry.d_name);
				if(SCE_S_ISDIR(entry.d_stat.st_mode))
				{
					// Preserve the resource searcher's existing behavior: hidden
					// directories (including . and ..) are not traversed.
					if(entry.d_name[0] != '.') alstDirectories.push_back(name);
				}
				else if(VitaFileMaskMatches(asMask.c_str(), name.c_str()))
				{
					// Hidden files have historically been visible to this scanner.
					alstFiles.push_back(name);
				}
			}
			if(sceIoDclose(directory) < 0) success = false;
			alstFiles.sort();
			alstDirectories.sort();
			return success;
		}
	}
#endif

	//////////////////////////////////////////////////////////////////////////
	// CONSTRUCTORS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cFileSearcherEntry::cFileSearcherEntry(const tWString& asPath)
	{
		msPath = asPath;
        
		tWString sSepp = _W("/\\");
		cString::GetStringVecW(msPath,mvPathDirs,&sSepp);
	}

	//-----------------------------------------------------------------------


	//////////////////////////////////////////////////////////////////////////
	// CONSTRUCTORS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cFileSearcher::cFileSearcher()
	{
		msNull = _W("");
	}

	//-----------------------------------------------------------------------

	cFileSearcher::~cFileSearcher()
	{
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PUBLIC METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------
	
	void cFileSearcher::AddDirectory(const tWString& asSearchPath, const tString &asMask, bool abAddSubDirectories)
	{
		//Make the path with only "/" and lower case.
		tWString sPath = cString::ReplaceCharToW(asSearchPath,_W("\\"),_W("/"));
		const tWString sFullPath = cString::ReplaceCharToW(
			cPlatform::GetFullFilePath(sPath), _W("\\"), _W("/"));
		if(sFullPath.empty()) return;

		// The old scanner declared this set but never populated it. Keep file
		// indexing and recursive traversal as separate states so a later
		// non-recursive -> recursive call still discovers children without
		// indexing the same directory's files twice.
		const tWString sStatePrefix = sFullPath + _W("\x1f") +
			cString::To16Char(asMask) + _W("\x1f");
		const tWString sFilesState = sStatePrefix + _W("files");
		const tWString sChildrenState = sStatePrefix + _W("children");
		const bool bAddFiles =
			m_setLoadedDirs.insert(sFilesState).second;
		const bool bAddChildren = abAddSubDirectories &&
			m_setLoadedDirs.insert(sChildrenState).second;
		if(!bAddFiles && !bAddChildren) return;

#if defined(HPL2_VITA)
		// Vita has no resource-tree symlink requirement. Resolve each directory
		// once and build child file paths from it, avoiding one realpath() call
		// per asset during every boot.
		sPath = sFullPath;
#endif

		///////////////////////////////
		// Add all files in the directory and collect child directories. Vita's
		// native directory entries already contain stat data, so a single pass
		// replaces the previous files pass + folders pass and their duplicate
		// stat calls.
		tWStringList lstFileNames;
		tWStringList lstDirNames;
#if defined(HPL2_VITA)
		if(!VitaFindDirectoryEntries(sPath, cString::To16Char(asMask),
			lstFileNames, lstDirNames))
		{
			if(bAddFiles) m_setLoadedDirs.erase(sFilesState);
			if(bAddChildren) m_setLoadedDirs.erase(sChildrenState);
			return;
		}
#else
		cPlatform::FindFilesInDir(lstFileNames,sPath, cString::To16Char(asMask));
		if(bAddChildren)
			cPlatform::FindFoldersInDir(lstDirNames,sPath,false);
#endif

		if(bAddFiles)
		for(tWStringListIt it = lstFileNames.begin();
			it != lstFileNames.end(); ++it)
		{
			tWString& sFile = *it;
			if(FileSearcherPathPolicy::IsMetadataJunkFileName(sFile)) continue;

			tString sLowFile = cString::ToLowerCase(cString::To8Char(sFile));
			tWString sFilePath;
#if defined(HPL2_VITA)
			sFilePath = cString::ReplaceCharToW(
				cString::SetFilePathW(sFile, sPath), _W("\\"), _W("/"));
#else
			sFilePath = cString::ReplaceCharToW(
				cPlatform::GetFullFilePath(
					cString::SetFilePathW(sFile, sPath)),
				_W("\\"), _W("/"));
#endif
			//Check if file and path already exist
			const std::pair<tFilePathMapIt, tFilePathMapIt> range =
				m_mapFiles.equal_range(sLowFile);
			bool bAlreadyAdded = false;
			for(tFilePathMapIt pathIt = range.first; pathIt != range.second;
				++pathIt)
			{
				if(pathIt->second.msPath == sFilePath)
				{
					bAlreadyAdded = true;
					break;
				}
			}
			if(bAlreadyAdded) continue;

			//Add file
			//Log("Adding lowercase file: '%s' with path: '%s'\n 8bitHash: %u 16bitHash %u\n", sLowFile.c_str(), cString::To8Char(sFilePath).c_str(),
			//	cString::GetHash(cString::To8Char(sFilePath)), cString::GetHashW(sFilePath));
			m_mapFiles.insert(tFilePathMap::value_type(sLowFile, cFileSearcherEntry(sFilePath) ));
		}
		
		//////////////////////////////////
		//Search sub directories if set.
		if(bAddChildren)
		{
			for(tWStringListIt it = lstDirNames.begin();it!=lstDirNames.end();it++)
			{
				if(FileSearcherPathPolicy::IsMetadataJunkDirectoryName(*it)) continue;

				tWString sNewPath = cString::SetFilePathW(*it, sPath);

				AddDirectory(sNewPath,asMask,true);
			}
		}
	}

	//-----------------------------------------------------------------------

	void cFileSearcher::ClearDirectories()
	{
		m_mapFiles.clear();
		m_setLoadedDirs.clear();
	}

	//-----------------------------------------------------------------------

	const tWString& cFileSearcher::GetFilePath(const tString& asFileNameAndPath, int *apEqualCount)
	{
		tString sCanonicalQuery;
		if(!FileSearcherPathPolicy::CanonicalizeResourceQuery(
			asFileNameAndPath, sCanonicalQuery))
		{
			if(apEqualCount) *apEqualCount = 0;
			return msNull;
		}

		tString sFile = cString::GetFileName(sCanonicalQuery);
		tString sLowName = cString::ToLowerCase(sFile);

		//////////////////////
		//Get the iterator to path
		tFilePathMapIt it = m_mapFiles.find(sLowName);
		if(it == m_mapFiles.end())
		{
			if(apEqualCount) *apEqualCount = 0;
			return msNull;
		}
		
		//////////////////////
		//Count the number of files with same name
		//if 1, just return it.
		size_t lCount = m_mapFiles.count(sLowName);
		if(lCount==1 && apEqualCount==NULL)
		{
			return it->second.msPath;
		}

		/////////////////////////////
		//Compare paths
		tWString sWantedPath = cString::To16Char(cString::GetFilePath(sCanonicalQuery));
		if(sWantedPath == _W("")) return it->second.msPath;

		tWStringVec vWantedDirs;
		tWString sSepp =_W("/\\");
		
		int lBestEqualCount = 0;
        tFilePathMapIt bestEqualIt = it;
        
		cString::GetStringVecW(sWantedPath, vWantedDirs,&sSepp);

		//Iterate according to count and compare
		for(size_t itcount=0; itcount<lCount; ++itcount, ++it)
		{
			///////////////////////////////
			//Compare the wanted path with current, seeing how many directories are in common

			//Start with the wanted path dir
			int lEqualCount1 =0;
			int j = (int)it->second.mvPathDirs.size()-1;
            for(int i= (int)vWantedDirs.size()-1; (i>=0 && j>=0); --j)
			{
				//if equal, increase equal count and go to next wanted dir
				if(vWantedDirs[i] == it->second.mvPathDirs[j])
				{
					lEqualCount1++;
					--i;
				}
			}

			//Start with the available path dir
			int lEqualCount2 =0;
			j = (int)vWantedDirs.size()-1;
			for(int i= (int)it->second.mvPathDirs.size()-1; (i>=0 && j>=0); --j)
			{
				//if equal, increase equal count and go to next wanted dir
				if(it->second.mvPathDirs[i] == vWantedDirs[j])
				{
					lEqualCount2++;
					--i;
				}
			}

			int lMaxCount = lEqualCount1 > lEqualCount2 ? lEqualCount1 : lEqualCount2;

			/////////////////////
			//If a better equal count was found, use that.
			if(lMaxCount > lBestEqualCount)
			{
				lBestEqualCount = lMaxCount;
                bestEqualIt = it;				
			}
		}

		if(apEqualCount) *apEqualCount = lBestEqualCount;

		//Return best fit
		return bestEqualIt->second.msPath;
	}

	//-----------------------------------------------------------------------

}
