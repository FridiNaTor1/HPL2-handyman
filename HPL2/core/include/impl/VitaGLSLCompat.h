/*
 * Copyright © 2026 HPL2-handyman contributors
 *
 * This file is part of Amnesia: The Dark Descent.
 *
 * Amnesia: The Dark Descent is free software: you can redistribute it and/or
 * modify it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#ifndef HPL_VITA_GLSL_COMPAT_H
#define HPL_VITA_GLSL_COMPAT_H

#include <cctype>
#include <sstream>
#include <string>

namespace hpl
{
	enum eVitaGLSLCompatFlag
	{
		eVitaGLSLCompatFlag_Position = 1 << 0,
		eVitaGLSLCompatFlag_Normal = 1 << 1,
		eVitaGLSLCompatFlag_Color = 1 << 2,
		eVitaGLSLCompatFlag_Texture0 = 1 << 3,
		eVitaGLSLCompatFlag_Tangent = 1 << 4,
		eVitaGLSLCompatFlag_TexCoord0 = 1 << 5,
		eVitaGLSLCompatFlag_TexCoord1 = 1 << 6
	};

	struct cVitaGLSLCompatResult
	{
		cVitaGLSLCompatResult()
			: mlFlags(0), mbChanged(false)
		{
		}

		std::string msSource;
		unsigned int mlFlags;
		bool mbChanged;
	};

	namespace VitaGLSLCompatDetail
	{
		inline bool IsIdentifierStart(char aChar)
		{
			const unsigned char value = static_cast<unsigned char>(aChar);
			return std::isalpha(value) != 0 || aChar == '_';
		}

		inline bool IsIdentifierChar(char aChar)
		{
			const unsigned char value = static_cast<unsigned char>(aChar);
			return std::isalnum(value) != 0 || aChar == '_';
		}

		inline size_t SkipHorizontalSpace(const std::string& asSource,
			size_t alPosition)
		{
			while(alPosition < asSource.size() &&
				(asSource[alPosition] == ' ' || asSource[alPosition] == '\t' ||
				 asSource[alPosition] == '\r'))
			{
				++alPosition;
			}
			return alPosition;
		}

		inline bool MatchEmptyCall(const std::string& asSource,
			size_t alIdentifierEnd, size_t& alOutEnd)
		{
			size_t position = SkipHorizontalSpace(asSource, alIdentifierEnd);
			if(position >= asSource.size() || asSource[position] != '(')
				return false;
			position = SkipHorizontalSpace(asSource, position + 1);
			if(position >= asSource.size() || asSource[position] != ')')
				return false;
			alOutEnd = position + 1;
			return true;
		}

		inline bool MatchTexCoordIndex(const std::string& asSource,
			size_t alIdentifierEnd, int& alOutIndex, size_t& alOutEnd)
		{
			size_t position = SkipHorizontalSpace(asSource, alIdentifierEnd);
			if(position >= asSource.size() || asSource[position] != '[')
				return false;
			position = SkipHorizontalSpace(asSource, position + 1);
			if(position >= asSource.size() ||
				(asSource[position] != '0' && asSource[position] != '1'))
			{
				return false;
			}
			alOutIndex = asSource[position] - '0';
			position = SkipHorizontalSpace(asSource, position + 1);
			if(position >= asSource.size() || asSource[position] != ']')
				return false;
			alOutEnd = position + 1;
			return true;
		}

		inline bool IsPreambleLine(const std::string& asLine,
			bool& abInBlockComment)
		{
			size_t position = 0;
			while(position < asLine.size())
			{
				while(position < asLine.size() &&
					(asLine[position] == ' ' || asLine[position] == '\t' ||
					 asLine[position] == '\r'))
				{
					++position;
				}
				if(position == asLine.size()) return true;

				if(abInBlockComment)
				{
					const size_t end = asLine.find("*/", position);
					if(end == std::string::npos) return true;
					abInBlockComment = false;
					position = end + 2;
					continue;
				}

				if(asLine.compare(position, 2, "//") == 0) return true;
				if(asLine.compare(position, 2, "/*") == 0)
				{
					abInBlockComment = true;
					position += 2;
					continue;
				}

				// Keep all leading directives ahead of declarations. In particular,
				// GLSL requires #version and #extension to precede ordinary tokens.
				if(asLine[position] == '#') return true;
				return false;
			}
			return true;
		}

		inline size_t FindPreambleEnd(const std::string& asSource)
		{
			size_t position = 0;
			bool inBlockComment = false;
			while(position < asSource.size())
			{
				const size_t newline = asSource.find('\n', position);
				const size_t lineEnd = newline == std::string::npos ?
					asSource.size() : newline;
				if(!IsPreambleLine(asSource.substr(position, lineEnd - position),
					inBlockComment))
				{
					break;
				}
				if(newline == std::string::npos) return asSource.size();
				position = newline + 1;
			}
			return position;
		}

		inline size_t LineNumberAt(const std::string& asSource, size_t alPosition)
		{
			size_t line = 1;
			for(size_t i = 0; i < alPosition && i < asSource.size(); ++i)
			{
				if(asSource[i] == '\n') ++line;
			}
			return line;
		}

		inline std::string BuildDeclarations(unsigned int alFlags,
			bool abVertexShader, size_t alOriginalLine)
		{
			std::string declarations =
				"// HPL2 Vita: explicit compatibility inputs for legacy GLSL.\n";
			if(abVertexShader)
			{
				if(alFlags & eVitaGLSLCompatFlag_Position)
					declarations += "attribute vec4 aPosition;\n";
				if(alFlags & eVitaGLSLCompatFlag_Normal)
					declarations += "attribute vec3 aNormal;\n";
				if(alFlags & eVitaGLSLCompatFlag_Color)
					declarations += "attribute vec4 aColor;\n";
				if(alFlags & eVitaGLSLCompatFlag_Texture0)
					declarations += "attribute vec4 aTexCoord0;\n";
				if(alFlags & eVitaGLSLCompatFlag_Tangent)
					declarations += "attribute vec4 aTangent;\n";
			}
			if(alFlags & eVitaGLSLCompatFlag_TexCoord0)
				declarations += "varying vec4 hplVitaTexCoord0;\n";
			if(alFlags & eVitaGLSLCompatFlag_TexCoord1)
				declarations += "varying vec4 hplVitaTexCoord1;\n";

			// Restore retail-source line numbering after the injected ABI block.
			std::ostringstream lineDirective;
			lineDirective << "#line " << alOriginalLine << "\n";
			declarations += lineDirective.str();
			return declarations;
		}
	}

	inline cVitaGLSLCompatResult NormalizeVitaGLSLSource(
		const std::string& asSource, bool abVertexShader)
	{
		using namespace VitaGLSLCompatDetail;

		cVitaGLSLCompatResult result;
		std::string normalized;
		normalized.reserve(asSource.size() + 256);

		size_t position = 0;
		while(position < asSource.size())
		{
			if(asSource.compare(position, 2, "//") == 0)
			{
				const size_t end = asSource.find('\n', position + 2);
				const size_t copyEnd = end == std::string::npos ?
					asSource.size() : end;
				normalized.append(asSource, position, copyEnd - position);
				position = copyEnd;
				continue;
			}
			if(asSource.compare(position, 2, "/*") == 0)
			{
				const size_t end = asSource.find("*/", position + 2);
				const size_t copyEnd = end == std::string::npos ?
					asSource.size() : end + 2;
				normalized.append(asSource, position, copyEnd - position);
				position = copyEnd;
				continue;
			}
			if(asSource[position] == '"' || asSource[position] == '\'')
			{
				const char quote = asSource[position];
				size_t end = position + 1;
				while(end < asSource.size())
				{
					if(asSource[end] == '\\' && end + 1 < asSource.size())
					{
						end += 2;
						continue;
					}
					if(asSource[end++] == quote) break;
				}
				normalized.append(asSource, position, end - position);
				position = end;
				continue;
			}

			if(!IsIdentifierStart(asSource[position]))
			{
				normalized += asSource[position++];
				continue;
			}

			const size_t identifierStart = position;
			while(position < asSource.size() &&
				IsIdentifierChar(asSource[position]))
			{
				++position;
			}
			const std::string identifier = asSource.substr(identifierStart,
				position - identifierStart);

			if(abVertexShader && identifier == "ftransform")
			{
				size_t callEnd = position;
				if(MatchEmptyCall(asSource, position, callEnd))
				{
					normalized +=
						"(gl_ModelViewProjectionMatrix * aPosition)";
					result.mlFlags |= eVitaGLSLCompatFlag_Position;
					position = callEnd;
					continue;
				}
			}
			if(abVertexShader && identifier == "gl_Vertex")
			{
				normalized += "aPosition";
				result.mlFlags |= eVitaGLSLCompatFlag_Position;
				continue;
			}
			if(abVertexShader && identifier == "gl_Normal")
			{
				normalized += "aNormal";
				result.mlFlags |= eVitaGLSLCompatFlag_Normal;
				continue;
			}
			if(abVertexShader && identifier == "gl_Color")
			{
				normalized += "aColor";
				result.mlFlags |= eVitaGLSLCompatFlag_Color;
				continue;
			}
			if(abVertexShader && identifier == "gl_MultiTexCoord0")
			{
				normalized += "aTexCoord0";
				result.mlFlags |= eVitaGLSLCompatFlag_Texture0;
				continue;
			}
			if(abVertexShader && identifier == "gl_MultiTexCoord1")
			{
				normalized += "aTangent";
				result.mlFlags |= eVitaGLSLCompatFlag_Tangent;
				continue;
			}
			if(identifier == "gl_TexCoord")
			{
				int index = -1;
				size_t indexedEnd = position;
				if(MatchTexCoordIndex(asSource, position, index, indexedEnd))
				{
					if(index == 0)
					{
						normalized += "hplVitaTexCoord0";
						result.mlFlags |= eVitaGLSLCompatFlag_TexCoord0;
					}
					else
					{
						normalized += "hplVitaTexCoord1";
						result.mlFlags |= eVitaGLSLCompatFlag_TexCoord1;
					}
					position = indexedEnd;
					continue;
				}
			}

			normalized.append(asSource, identifierStart,
				position - identifierStart);
		}

		if(result.mlFlags == 0)
		{
			result.msSource = asSource;
			return result;
		}

		const size_t insertion = FindPreambleEnd(normalized);
		const size_t originalLine = LineNumberAt(normalized, insertion);
		result.msSource.assign(normalized, 0, insertion);
		result.msSource += BuildDeclarations(result.mlFlags, abVertexShader,
			originalLine);
		result.msSource.append(normalized, insertion, std::string::npos);
		result.mbChanged = true;
		return result;
	}
}

#endif
