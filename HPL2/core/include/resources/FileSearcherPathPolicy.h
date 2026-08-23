/*
 * Copyright © 2026 HPL2-handyman contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef HPL_FILESEARCHER_PATH_POLICY_H
#define HPL_FILESEARCHER_PATH_POLICY_H

#include <cstddef>
#include <string>
#include <vector>

namespace hpl
{
	namespace FileSearcherPathPolicy
	{
		template<class StringType>
		bool IsSeparator(typename StringType::value_type aChar)
		{
			return aChar == static_cast<typename StringType::value_type>('/') ||
				aChar == static_cast<typename StringType::value_type>('\\');
		}

		template<class StringType>
		bool LeafEqualsAscii(const StringType& asPath, const char* apText)
		{
			typename StringType::size_type lEnd = asPath.size();
			while(lEnd > 0 && IsSeparator<StringType>(asPath[lEnd - 1])) --lEnd;

			typename StringType::size_type lStart = lEnd;
			while(lStart > 0 && !IsSeparator<StringType>(asPath[lStart - 1])) --lStart;

			size_t lTextLength = 0;
			while(apText[lTextLength] != '\0') ++lTextLength;
			if(lEnd - lStart != lTextLength) return false;

			for(size_t i = 0; i < lTextLength; ++i)
			{
				if(asPath[lStart + i] !=
					static_cast<typename StringType::value_type>(apText[i]))
					return false;
			}
			return true;
		}

		template<class StringType>
		bool LeafStartsWithAscii(const StringType& asPath, const char* apText)
		{
			typename StringType::size_type lEnd = asPath.size();
			while(lEnd > 0 && IsSeparator<StringType>(asPath[lEnd - 1])) --lEnd;

			typename StringType::size_type lStart = lEnd;
			while(lStart > 0 && !IsSeparator<StringType>(asPath[lStart - 1])) --lStart;

			size_t lTextLength = 0;
			while(apText[lTextLength] != '\0') ++lTextLength;
			if(lEnd - lStart < lTextLength) return false;

			for(size_t i = 0; i < lTextLength; ++i)
			{
				if(asPath[lStart + i] !=
					static_cast<typename StringType::value_type>(apText[i]))
					return false;
			}
			return true;
		}

		template<class StringType>
		bool IsMetadataJunkFileName(const StringType& asPath)
		{
			return LeafStartsWithAscii(asPath, "._") ||
				LeafEqualsAscii(asPath, ".DS_Store");
		}

		template<class StringType>
		bool IsMetadataJunkDirectoryName(const StringType& asPath)
		{
			return LeafEqualsAscii(asPath, "__MACOSX");
		}

		/**
		 * Canonicalizes a resource query without consulting the filesystem.
		 * Leading traversal components are ignored because FileSearcher resolves
		 * resource suffixes within registered roots. Internal traversal still
		 * removes the preceding component. A false result has no file basename.
		 */
		template<class StringType>
		bool CanonicalizeResourceQuery(const StringType& asInput, StringType& asOutput)
		{
			typedef typename StringType::size_type tSize;
			asOutput.clear();
			if(asInput.empty()) return false;

			const bool bTrailingSeparator =
				IsSeparator<StringType>(asInput[asInput.size() - 1]);
			const bool bHasDrivePrefix = asInput.size() >= 2 &&
				asInput[1] == static_cast<typename StringType::value_type>(':');
			tSize lPos = 0;

			asOutput.reserve(asInput.size());
			if(bHasDrivePrefix)
			{
				asOutput.append(asInput, 0, 2);
				lPos = 2;
				if(lPos < asInput.size() && IsSeparator<StringType>(asInput[lPos]))
				{
					asOutput.push_back(static_cast<typename StringType::value_type>('/'));
					while(lPos < asInput.size() &&
						IsSeparator<StringType>(asInput[lPos])) ++lPos;
				}
			}
			else if(IsSeparator<StringType>(asInput[0]))
			{
				asOutput.push_back(static_cast<typename StringType::value_type>('/'));
				while(lPos < asInput.size() &&
					IsSeparator<StringType>(asInput[lPos])) ++lPos;
			}

			std::vector<tSize> vRollbackSizes;
			bool bLastComponentWasFile = false;
			while(lPos < asInput.size())
			{
				while(lPos < asInput.size() &&
					IsSeparator<StringType>(asInput[lPos])) ++lPos;
				if(lPos >= asInput.size()) break;

				const tSize lStart = lPos;
				while(lPos < asInput.size() &&
					!IsSeparator<StringType>(asInput[lPos])) ++lPos;
				const tSize lLength = lPos - lStart;

				const bool bCurrentDirectory = lLength == 1 &&
					asInput[lStart] == static_cast<typename StringType::value_type>('.');
				const bool bParentDirectory = lLength == 2 &&
					asInput[lStart] == static_cast<typename StringType::value_type>('.') &&
					asInput[lStart + 1] == static_cast<typename StringType::value_type>('.');

				if(bCurrentDirectory)
				{
					bLastComponentWasFile = false;
					continue;
				}
				if(bParentDirectory)
				{
					if(!vRollbackSizes.empty())
					{
						asOutput.resize(vRollbackSizes.back());
						vRollbackSizes.pop_back();
					}
					bLastComponentWasFile = false;
					continue;
				}

				const tSize lRollbackSize = asOutput.size();
				if(!asOutput.empty() &&
					!IsSeparator<StringType>(asOutput[asOutput.size() - 1]))
					asOutput.push_back(static_cast<typename StringType::value_type>('/'));
				asOutput.append(asInput, lStart, lLength);
				vRollbackSizes.push_back(lRollbackSize);
				bLastComponentWasFile = true;
			}

			if(bTrailingSeparator || !bLastComponentWasFile || vRollbackSizes.empty())
			{
				asOutput.clear();
				return false;
			}
			return true;
		}
	}
}

#endif // HPL_FILESEARCHER_PATH_POLICY_H
