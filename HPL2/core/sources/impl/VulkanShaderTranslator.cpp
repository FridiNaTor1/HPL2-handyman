/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#include "impl/VulkanShaderTranslator.h"

#include <shaderc/shaderc.hpp>

#include <algorithm>
#include <cctype>
#include <limits>
#include <regex>
#include <set>
#include <sstream>

namespace hpl {

	namespace {

		const int kMaxTextureUnits = 8;
		const int kTexCoordLocationBase = 0;
		const int kCustomVaryingLocationBase = 8;
		const unsigned int kVertexPositionLocation = 0;
		const unsigned int kVertexNormalLocation = 1;
		const unsigned int kVertexColorLocation = 2;
		const unsigned int kVertexSecondaryColorLocation = 3;
		const unsigned int kVertexTexCoordLocationBase = 4;

		struct cParsedShader
		{
			std::map<tString, tString> mUniforms;
			std::map<tString, tString> mSamplers;
			std::map<tString, tString> mVaryings;
			std::set<int> mTexCoords;
			std::set<int> mMultiTexCoords;
			std::set<int> mFragmentOutputs;
			bool mbUsesFragCoord;
			bool mbUsesNormal;
			bool mbUsesColor;
			bool mbUsesSecondaryColor;

			cParsedShader()
				: mbUsesFragCoord(false), mbUsesNormal(false), mbUsesColor(false),
				  mbUsesSecondaryColor(false)
			{
			}
		};

		struct cBaseUniform
		{
			const char* mpName;
			eVulkanUniformType mType;
		};

		const cBaseUniform gvBaseUniforms[] = {
			{"hplModelViewMatrix", eVulkanUniformType_Mat4},
			{"hplProjectionMatrix", eVulkanUniformType_Mat4},
			{"hplTextureMatrix", eVulkanUniformType_Mat4},
			{"hplViewport", eVulkanUniformType_Vec4},
			{"hplFixedColor", eVulkanUniformType_Vec4},
			{"hplTextureConstantColor", eVulkanUniformType_Vec4},
			{"hplClipPlane0", eVulkanUniformType_Vec4},
			{"hplClipPlane1", eVulkanUniformType_Vec4},
			{"hplClipPlane2", eVulkanUniformType_Vec4},
			{"hplClipPlane3", eVulkanUniformType_Vec4},
			{"hplRenderState", eVulkanUniformType_Vec4}
		};

		unsigned int AlignUp(unsigned int alValue, unsigned int alAlignment)
		{
			return alAlignment == 0
				? alValue
				: (alValue + alAlignment - 1u) & ~(alAlignment - 1u);
		}

		tString RegexReplace(const tString& asInput, const char* apPattern,
			const tString& asReplacement)
		{
			return std::regex_replace(asInput, std::regex(apPattern), asReplacement);
		}

		void ReplaceAll(tString& asText, const tString& asNeedle,
			const tString& asReplacement)
		{
			if(asNeedle.empty()) return;
			size_t lPosition = 0;
			while((lPosition = asText.find(asNeedle, lPosition)) != tString::npos)
			{
				asText.replace(lPosition, asNeedle.size(), asReplacement);
				lPosition += asReplacement.size();
			}
		}

		tString StripComments(const tString& asSource)
		{
			tString result = asSource;
			bool bLineComment = false;
			bool bBlockComment = false;
			for(size_t i = 0; i < result.size(); ++i)
			{
				if(bLineComment)
				{
					if(result[i] == '\n') bLineComment = false;
					else result[i] = ' ';
					continue;
				}
				if(bBlockComment)
				{
					if(result[i] == '*' && i + 1 < result.size() && result[i + 1] == '/')
					{
						result[i] = result[i + 1] = ' ';
						++i;
						bBlockComment = false;
					}
					else if(result[i] != '\n') result[i] = ' ';
					continue;
				}
				if(result[i] == '/' && i + 1 < result.size())
				{
					if(result[i + 1] == '/')
					{
						result[i] = result[i + 1] = ' ';
						++i;
						bLineComment = true;
					}
					else if(result[i + 1] == '*')
					{
						result[i] = result[i + 1] = ' ';
						++i;
						bBlockComment = true;
					}
				}
			}
			return result;
		}

		bool IsIdentifierCharacter(char aCharacter)
		{
			return std::isalnum(static_cast<unsigned char>(aCharacter)) != 0 ||
				aCharacter == '_';
		}

		bool ContainsIdentifier(const tString& asSource, const tString& asIdentifier)
		{
			size_t position = 0;
			while((position = asSource.find(asIdentifier, position)) != tString::npos)
			{
				const size_t end = position + asIdentifier.size();
				const bool bLeftBoundary = position == 0 ||
					!IsIdentifierCharacter(asSource[position - 1]);
				const bool bRightBoundary = end == asSource.size() ||
					!IsIdentifierCharacter(asSource[end]);
				if(bLeftBoundary && bRightBoundary) return true;
				position = end;
			}
			return false;
		}

		bool TypeFromString(const tString& asType, eVulkanUniformType& aType)
		{
			if(asType == "int")        aType = eVulkanUniformType_Int;
			else if(asType == "float") aType = eVulkanUniformType_Float;
			else if(asType == "vec2")  aType = eVulkanUniformType_Vec2;
			else if(asType == "vec3")  aType = eVulkanUniformType_Vec3;
			else if(asType == "vec4")  aType = eVulkanUniformType_Vec4;
			else if(asType == "mat4")  aType = eVulkanUniformType_Mat4;
			else return false;
			return true;
		}

		const char* TypeToString(eVulkanUniformType aType)
		{
			switch(aType)
			{
			case eVulkanUniformType_Int:   return "int";
			case eVulkanUniformType_Float: return "float";
			case eVulkanUniformType_Vec2:  return "vec2";
			case eVulkanUniformType_Vec3:  return "vec3";
			case eVulkanUniformType_Vec4:  return "vec4";
			case eVulkanUniformType_Mat4:  return "mat4";
			}
			return "float";
		}

		bool AddTypedSymbol(std::map<tString, tString>& aSymbols,
			const tString& asName, const tString& asType,
			const char* apSymbolKind, tString& asDiagnostics)
		{
			std::map<tString, tString>::const_iterator existing = aSymbols.find(asName);
			if(existing != aSymbols.end() && existing->second != asType)
			{
				asDiagnostics = tString(apSymbolKind) + " '" + asName +
					"' is declared as both " + existing->second + " and " + asType;
				return false;
			}
			aSymbols[asName] = asType;
			return true;
		}

		bool ParseShader(const tString& asSource, bool abFragment,
			cParsedShader& aParsed, tString& asDiagnostics)
		{
			const tString sSource = StripComments(asSource);
			// Use (^|\n) instead of std::regex::multiline. GCC's C++11 libstdc++ did
			// not expose multiline until later language modes, while HPL2 builds as C++11.
			const std::regex uniformRe(
				"(^|\\n)[ \\t]*uniform[ \\t]+(int|float|vec2|vec3|vec4|mat4)[ \\t]+([A-Za-z_][A-Za-z0-9_]*)[ \\t]*;");
			const std::regex samplerRe(
				"(^|\\n)[ \\t]*uniform[ \\t]+(sampler1D|sampler2D|sampler2DRect|sampler2DShadow|sampler3D|samplerCube)[ \\t]+([A-Za-z_][A-Za-z0-9_]*)[ \\t]*;");
			const std::regex varyingRe(
				"(^|\\n)[ \\t]*(?:centroid[ \\t]+)?varying[ \\t]+(float|vec2|vec3|vec4)[ \\t]+([A-Za-z_][A-Za-z0-9_]*)[ \\t]*;");

			for(std::sregex_iterator it(sSource.begin(), sSource.end(), uniformRe), end;
				it != end; ++it)
			{
				if(!AddTypedSymbol(aParsed.mUniforms, (*it)[3].str(), (*it)[2].str(),
					"Uniform", asDiagnostics)) return false;
			}
			for(std::sregex_iterator it(sSource.begin(), sSource.end(), samplerRe), end;
				it != end; ++it)
			{
				if(!AddTypedSymbol(aParsed.mSamplers, (*it)[3].str(), (*it)[2].str(),
					"Sampler", asDiagnostics)) return false;
			}
			for(std::sregex_iterator it(sSource.begin(), sSource.end(), varyingRe), end;
				it != end; ++it)
			{
				if(!AddTypedSymbol(aParsed.mVaryings, (*it)[3].str(), (*it)[2].str(),
					"Varying", asDiagnostics)) return false;
			}

			const std::regex texCoordRe("gl_TexCoord[ \\t]*\\[[ \\t]*([0-7])[ \\t]*\\]");
			for(std::sregex_iterator it(sSource.begin(), sSource.end(), texCoordRe), end;
				it != end; ++it)
				aParsed.mTexCoords.insert((*it)[1].str()[0] - '0');

			const std::regex multiTexCoordRe(
				"gl_MultiTexCoord[ \t]*([0-4])([^A-Za-z0-9_]|$)");
			for(std::sregex_iterator it(sSource.begin(), sSource.end(), multiTexCoordRe), end;
				it != end; ++it)
				aParsed.mMultiTexCoords.insert((*it)[1].str()[0] - '0');

			aParsed.mbUsesNormal = ContainsIdentifier(sSource, "gl_Normal");
			aParsed.mbUsesColor = ContainsIdentifier(sSource, "gl_Color");
			aParsed.mbUsesSecondaryColor = ContainsIdentifier(sSource, "gl_SecondaryColor");
			if(abFragment)
			{
				aParsed.mbUsesFragCoord = ContainsIdentifier(sSource, "gl_FragCoord");
				if(ContainsIdentifier(sSource, "gl_FragColor"))
					aParsed.mFragmentOutputs.insert(0);
				const std::regex fragDataRe(
					"gl_FragData[ \\t]*\\[[ \\t]*([0-3])[ \\t]*\\]");
				for(std::sregex_iterator it(sSource.begin(), sSource.end(), fragDataRe), end;
					it != end; ++it)
					aParsed.mFragmentOutputs.insert((*it)[1].str()[0] - '0');
			}
			return true;
		}

		tString BuildUniformBlock(const std::vector<cVulkanUniformInfo>& avUniforms)
		{
			std::ostringstream out;
			out << "layout(std140, set = 0, binding = 0) uniform HplUniforms\n{\n";
			for(size_t i = 0; i < avUniforms.size(); ++i)
			{
				const cVulkanUniformInfo& uniform = avUniforms[i];
				out << "    layout(offset = " << uniform.mlOffset << ") "
					<< TypeToString(uniform.mType) << " " << uniform.msName << ";\n";
			}
			out << "};\n";
			return out.str();
		}

		void RewriteIndexedBuiltin(tString& asSource, const char* apBuiltin,
			const char* apReplacement, int alMaxIndex)
		{
			for(int i = 0; i <= alMaxIndex; ++i)
			{
				std::ostringstream pattern;
				pattern << apBuiltin << "[ \\t]*\\[[ \\t]*" << i << "[ \\t]*\\]";
				std::ostringstream replacement;
				replacement << apReplacement << i;
				asSource = std::regex_replace(asSource, std::regex(pattern.str()),
					replacement.str());
			}
		}

		tString RewriteBody(tString sSource)
		{
			// Match line starts portably in C++11 and retain the preceding newline.
			sSource = RegexReplace(sSource,
				"(^|\\n)[ \\t]*#version[^\\r\\n]*", "$1");
			sSource = RegexReplace(sSource,
				"(^|\\n)[ \\t]*#extension[^\\r\\n]*", "$1");
			sSource = RegexReplace(sSource,
				"(^|\\n)[ \\t]*uniform[ \\t]+(?:int|float|vec2|vec3|vec4|mat4|sampler1D|sampler2D|sampler2DRect|sampler2DShadow|sampler3D|samplerCube)[ \\t]+[A-Za-z_][A-Za-z0-9_]*[ \\t]*;[^\\r\\n]*",
				"$1");
			sSource = RegexReplace(sSource,
				"(^|\\n)[ \\t]*(?:centroid[ \\t]+)?varying[ \\t]+(?:float|vec2|vec3|vec4)[ \\t]+[A-Za-z_][A-Za-z0-9_]*[ \\t]*;[^\\r\\n]*",
				"$1");

			// GLSL 1.20 accepted a C-style suffix which GLSL 450 rejects.
			sSource = RegexReplace(sSource,
				"(^|[^A-Za-z0-9_])([0-9]+(?:\\.[0-9]*)?(?:[eE][+-]?[0-9]+)?)[fF]([^A-Za-z0-9_]|$)",
				"$1$2$3");

			ReplaceAll(sSource, "texture2DRectProj", "hplTextureRectProj");
			ReplaceAll(sSource, "texture2DRect", "hplTextureRect");
			ReplaceAll(sSource, "shadow2DProj", "hplShadow2DProj");
			ReplaceAll(sSource, "shadow2D", "hplShadow2D");
			ReplaceAll(sSource, "texture2DProj", "textureProj");
			ReplaceAll(sSource, "texture2D", "texture");
			ReplaceAll(sSource, "texture1D", "texture");
			ReplaceAll(sSource, "texture3D", "texture");
			ReplaceAll(sSource, "textureCube", "texture");

			RewriteIndexedBuiltin(sSource, "gl_TexCoord", "hpl_TexCoord", 7);
			RewriteIndexedBuiltin(sSource, "gl_FragData", "hpl_FragData", 3);
			ReplaceAll(sSource, "gl_FragColor", "hpl_FragData0");

			// Rewrite longer compatibility names first because some contain shorter ones.
			ReplaceAll(sSource, "gl_ModelViewProjectionMatrix",
				"(hplProjectionMatrix * hplModelViewMatrix)");
			ReplaceAll(sSource, "gl_ModelViewMatrix", "hplModelViewMatrix");
			ReplaceAll(sSource, "gl_ProjectionMatrix", "hplProjectionMatrix");
			ReplaceAll(sSource, "gl_TextureMatrix", "hplTextureMatrix");
			ReplaceAll(sSource, "gl_NormalMatrix",
				"mat3(transpose(inverse(hplModelViewMatrix)))");
			for(int i = 0; i <= 4; ++i)
			{
				std::ostringstream legacy;
				std::ostringstream replacement;
				legacy << "gl_MultiTexCoord" << i;
				replacement << "hpl_MultiTexCoord" << i;
				ReplaceAll(sSource, legacy.str(), replacement.str());
			}
			ReplaceAll(sSource, "gl_SecondaryColor", "hpl_SecondaryColor");
			ReplaceAll(sSource, "gl_Vertex", "hpl_Vertex");
			ReplaceAll(sSource, "gl_Normal", "hpl_Normal");
			ReplaceAll(sSource, "gl_Color", "hpl_Color");
			ReplaceAll(sSource, "gl_FragCoord", "hpl_FragCoord");
			sSource = RegexReplace(sSource, "ftransform[ \\t]*\\([ \\t]*\\)",
				"(hplProjectionMatrix * hplModelViewMatrix * hpl_Vertex)");
			sSource = RegexReplace(sSource,
				"void[ \\t]+main[ \\t]*\\([ \\t]*(?:void)?[ \\t]*\\)",
				"void hpl_user_main()");
			return sSource;
		}

		bool AppendSamplerDeclarations(std::ostringstream& out,
			const std::map<tString, tString>& aStageSamplers,
			const std::map<tString, int>& aSamplerUnits,
			tString& asDiagnostics)
		{
			for(std::map<tString, tString>::const_iterator it = aStageSamplers.begin();
				it != aStageSamplers.end(); ++it)
			{
				std::map<tString, int>::const_iterator unit = aSamplerUnits.find(it->first);
				if(unit == aSamplerUnits.end())
				{
					asDiagnostics = "No texture unit was assigned to sampler '" + it->first + "'";
					return false;
				}
				if(unit->second < 0 || unit->second >= kMaxTextureUnits)
				{
					asDiagnostics = "Sampler '" + it->first + "' uses an invalid texture unit";
					return false;
				}
				tString sType = it->second;
				if(sType == "sampler2DRect") sType = "sampler2D";
				out << "layout(set = 0, binding = " << (unit->second + 1)
					<< ") uniform " << sType << " " << it->first << ";\n";
			}
			return true;
		}

		void AppendCompatibilityFunctions(std::ostringstream& out)
		{
			out << "vec4 hplTextureRect(sampler2D s, vec2 p) { "
				   "return texture(s, p / vec2(textureSize(s, 0))); }\n"
				<< "vec4 hplTextureRect(sampler2D s, vec3 p) { "
				   "return texture(s, p.xy / vec2(textureSize(s, 0))); }\n"
				<< "vec4 hplTextureRect(sampler2D s, vec4 p) { "
				   "return textureProj(s, vec3(p.xy / vec2(textureSize(s, 0)), p.w)); }\n"
				<< "vec4 hplTextureRectProj(sampler2D s, vec3 p) { "
				   "return textureProj(s, vec3(p.xy / vec2(textureSize(s, 0)), p.z)); }\n"
				<< "vec4 hplTextureRectProj(sampler2D s, vec4 p) { "
				   "return textureProj(s, vec3(p.xy / vec2(textureSize(s, 0)), p.w)); }\n"
				<< "vec4 hplShadow2DProj(sampler2DShadow s, vec4 p) { "
				   "return vec4(textureProj(s, p)); }\n"
				<< "vec4 hplShadow2D(sampler2DShadow s, vec3 p) { "
				   "return vec4(texture(s, p)); }\n";
		}

		bool MakeStageSource(const tString& asOriginal, bool abVertex,
			bool abPrivateFragmentOutputs,
			const cParsedShader& aStage,
			const std::set<int>& aInterfaceTexCoords,
			const std::map<tString, tString>& aInterfaceVaryings,
			const std::map<tString, int>& aVaryingLocations,
			const std::map<tString, int>& aSamplerUnits,
			const std::vector<cVulkanUniformInfo>& avUniforms,
			int alClipVaryingLocation,
			tString& asOutput, tString& asDiagnostics)
		{
			std::ostringstream out;
			out << "#version 450\n";
			out << BuildUniformBlock(avUniforms) << "\n";

			if(abVertex)
			{
				// Position is also used by the compatibility clip-plane wrapper. Emit
				// every other input only when the preprocessed vertex source references
				// its legacy built-in. These locations mirror cVertexBufferVulkan.
				out << "layout(location = " << kVertexPositionLocation
					<< ") in vec4 hpl_Vertex;\n";
				if(aStage.mbUsesNormal)
					out << "layout(location = " << kVertexNormalLocation
						<< ") in vec3 hpl_Normal;\n";
				if(aStage.mbUsesColor)
					out << "layout(location = " << kVertexColorLocation
						<< ") in vec4 hpl_Color;\n";
				if(aStage.mbUsesSecondaryColor)
					out << "layout(location = " << kVertexSecondaryColorLocation
						<< ") in vec4 hpl_SecondaryColor;\n";
				for(std::set<int>::const_iterator it = aStage.mMultiTexCoords.begin();
					it != aStage.mMultiTexCoords.end(); ++it)
					out << "layout(location = " << (kVertexTexCoordLocationBase + *it)
						<< ") in vec4 hpl_MultiTexCoord" << *it << ";\n";
			}

			for(std::set<int>::const_iterator it = aInterfaceTexCoords.begin();
				it != aInterfaceTexCoords.end(); ++it)
			{
				out << "layout(location = " << (kTexCoordLocationBase + *it) << ") "
					<< (abVertex ? "out" : "in") << " vec4 hpl_TexCoord" << *it << ";\n";
			}
			for(std::map<tString, tString>::const_iterator it = aInterfaceVaryings.begin();
				it != aInterfaceVaryings.end(); ++it)
			{
				out << "layout(location = " << aVaryingLocations.find(it->first)->second << ") "
					<< (abVertex ? "out" : "in") << " " << it->second
					<< " " << it->first << ";\n";
			}
			if(alClipVaryingLocation >= 0)
				out << "layout(location = " << alClipVaryingLocation << ") "
					<< (abVertex ? "out" : "in") << " vec4 hplClipDistances;\n";

			if(!abVertex)
			{
				for(std::set<int>::const_iterator it = aStage.mFragmentOutputs.begin();
					it != aStage.mFragmentOutputs.end(); ++it)
				{
					if(abPrivateFragmentOutputs)
						out << "vec4 hpl_FragData" << *it << ";\n";
					else
						out << "layout(location = " << *it
							<< ") out vec4 hpl_FragData" << *it << ";\n";
				}
			}

			if(!AppendSamplerDeclarations(out, aStage.mSamplers, aSamplerUnits, asDiagnostics))
				return false;
			out << "\n";

			if(!abVertex)
			{
				// The Vulkan backend renders every target with a positive-height,
				// upper-left viewport after converting clip-space Y in the vertex
				// wrapper. Render-target texels and gl_FragCoord therefore share the
				// same upper-left origin. In particular, deferred shaders must sample
				// the G-buffer at the fragment's unmodified pixel coordinate.
				out << "#define hpl_FragCoord gl_FragCoord\n";
				AppendCompatibilityFunctions(out);
			}

			out << RewriteBody(asOriginal) << "\n";
			if(abVertex)
			{
				out << "void main()\n{\n"
					<< "    hpl_user_main();\n"
					<< "    gl_Position.y = -gl_Position.y;\n"
					<< "    gl_Position.z = 0.5 * (gl_Position.z + gl_Position.w);\n"
					<< "    vec4 hplClipPosition = hplModelViewMatrix * hpl_Vertex;\n";
				const char* pClipTarget = alClipVaryingLocation >= 0
					? "hplClipDistances" : "gl_ClipDistance";
				for(int i = 0; i < 4; ++i)
					out << "    " << pClipTarget << "[" << i
						<< "] = dot(hplClipPosition, hplClipPlane" << i << ");\n";
				out << "}\n";
			}
			else
			{
				out << "bool hplAlphaTest(float a)\n{\n"
					<< "    if(hplRenderState.x < 0.5) return true;\n"
					<< "    int f = int(hplRenderState.y + 0.5); float r = hplRenderState.z;\n"
					<< "    if(f == 0) return false; if(f == 1) return a < r; if(f == 2) return a <= r;\n"
					<< "    if(f == 3) return a > r; if(f == 4) return a >= r; if(f == 5) return a == r;\n"
					<< "    if(f == 6) return a != r; return true;\n"
					<< "}\n"
					<< "void main()\n{\n"
					<< "    hpl_user_main();\n";
				if(aStage.mFragmentOutputs.find(0) != aStage.mFragmentOutputs.end())
					out << "    if(!hplAlphaTest(hpl_FragData0.a)) discard;\n";
				// Reject after the shader body so its implicit derivatives stay valid.
				if(alClipVaryingLocation >= 0)
					out << "    if(any(lessThan(hplClipDistances, vec4(0.0)))) discard;\n";
				out << "}\n";
			}

			asOutput = out.str();
			return true;
		}

		bool ValidateShadercInput(const tString& asSource, tString& asDiagnostics)
		{
			if(asSource.empty())
			{
				asDiagnostics = "Shader source is empty";
				return false;
			}
			if(asSource.find("@ifdef") != tString::npos ||
			   asSource.find("@elseif") != tString::npos ||
			   asSource.find("@else") != tString::npos ||
			   asSource.find("@endif") != tString::npos ||
			   asSource.find("@include") != tString::npos ||
			   asSource.find("@define") != tString::npos)
			{
				asDiagnostics = "Shader source still contains HPL preprocessing directives";
				return false;
			}
			return true;
		}

	}

	cVulkanUniformInfo::cVulkanUniformInfo()
		: mType(eVulkanUniformType_Float), mlOffset(0), mlSize(0)
	{
	}

	cVulkanUniformInfo::cVulkanUniformInfo(const tString& asName,
		eVulkanUniformType aType, unsigned int alOffset, unsigned int alSize)
		: msName(asName), mType(aType), mlOffset(alOffset), mlSize(alSize)
	{
	}

	cVulkanShaderTranslation::cVulkanShaderTranslation()
		: mlVertexInputMask(0), mlUniformBufferSize(0)
	{
	}

	unsigned int cVulkanShaderTranslator::GetStd140Alignment(eVulkanUniformType aType)
	{
		switch(aType)
		{
		case eVulkanUniformType_Int:
		case eVulkanUniformType_Float: return 4;
		case eVulkanUniformType_Vec2:  return 8;
		case eVulkanUniformType_Vec3:
		case eVulkanUniformType_Vec4:
		case eVulkanUniformType_Mat4:  return 16;
		}
		return 16;
	}

	unsigned int cVulkanShaderTranslator::GetStd140Size(eVulkanUniformType aType)
	{
		switch(aType)
		{
		case eVulkanUniformType_Int:
		case eVulkanUniformType_Float: return 4;
		case eVulkanUniformType_Vec2:  return 8;
		case eVulkanUniformType_Vec3:
		case eVulkanUniformType_Vec4:  return 16;
		case eVulkanUniformType_Mat4:  return 64;
		}
		return 16;
	}

	bool cVulkanShaderTranslator::TranslatePair(const tString& asVertexSource,
		const tString& asFragmentSource,
		const std::map<tString, int>& aRequestedSamplerUnits,
		cVulkanShaderTranslation& aOutput, bool abClipDistance)
	{
		aOutput = cVulkanShaderTranslation();
		if(!ValidateShadercInput(asVertexSource, aOutput.msDiagnostics) ||
		   !ValidateShadercInput(asFragmentSource, aOutput.msDiagnostics))
			return false;

		cParsedShader vertex;
		cParsedShader fragment;
		if(!ParseShader(asVertexSource, false, vertex, aOutput.msDiagnostics) ||
		   !ParseShader(asFragmentSource, true, fragment, aOutput.msDiagnostics))
			return false;
		if(fragment.mFragmentOutputs.empty())
		{
			aOutput.msDiagnostics = "Fragment shader writes no gl_FragColor/gl_FragData output";
			return false;
		}

		aOutput.mlVertexInputMask = 1u << kVertexPositionLocation;
		if(vertex.mbUsesNormal) aOutput.mlVertexInputMask |= 1u << kVertexNormalLocation;
		if(vertex.mbUsesColor) aOutput.mlVertexInputMask |= 1u << kVertexColorLocation;
		if(vertex.mbUsesSecondaryColor)
			aOutput.mlVertexInputMask |= 1u << kVertexSecondaryColorLocation;
		for(std::set<int>::const_iterator it = vertex.mMultiTexCoords.begin();
			it != vertex.mMultiTexCoords.end(); ++it)
			aOutput.mlVertexInputMask |= 1u << (kVertexTexCoordLocationBase + *it);

		std::map<tString, tString> uniforms = vertex.mUniforms;
		for(std::map<tString, tString>::const_iterator it = fragment.mUniforms.begin();
			it != fragment.mUniforms.end(); ++it)
		{
			if(!AddTypedSymbol(uniforms, it->first, it->second,
				"Uniform", aOutput.msDiagnostics)) return false;
		}

		std::map<tString, tString> varyings = vertex.mVaryings;
		for(std::map<tString, tString>::const_iterator it = fragment.mVaryings.begin();
			it != fragment.mVaryings.end(); ++it)
		{
			if(!AddTypedSymbol(varyings, it->first, it->second,
				"Varying", aOutput.msDiagnostics)) return false;
		}
		// Declare the union in both stages. This lets a fragment variant consume a
		// varying/texcoord even when a minimal paired vertex variant did not mention it.
		std::set<int> texCoords = vertex.mTexCoords;
		texCoords.insert(fragment.mTexCoords.begin(), fragment.mTexCoords.end());
		std::map<tString, int> varyingLocations;
		int lVaryingLocation = kCustomVaryingLocationBase;
		for(std::map<tString, tString>::const_iterator it = varyings.begin();
			it != varyings.end(); ++it)
			varyingLocations[it->first] = lVaryingLocation++;

		// Prefer an unused texcoord slot so the interface stays within the 16
		// locations every Vulkan device guarantees.
		int lClipVaryingLocation = -1;
		if(!abClipDistance)
		{
			for(int i = kTexCoordLocationBase; i < kCustomVaryingLocationBase; ++i)
			{
				if(texCoords.find(i - kTexCoordLocationBase) != texCoords.end()) continue;
				lClipVaryingLocation = i;
				break;
			}
			if(lClipVaryingLocation < 0) lClipVaryingLocation = lVaryingLocation;
		}

		std::map<tString, tString> samplers = vertex.mSamplers;
		for(std::map<tString, tString>::const_iterator it = fragment.mSamplers.begin();
			it != fragment.mSamplers.end(); ++it)
		{
			if(!AddTypedSymbol(samplers, it->first, it->second,
				"Sampler", aOutput.msDiagnostics)) return false;
		}

		aOutput.mSamplerUnits = aRequestedSamplerUnits;
		std::set<int> usedUnits;
		for(std::map<tString, int>::const_iterator it = aOutput.mSamplerUnits.begin();
			it != aOutput.mSamplerUnits.end(); ++it)
		{
			if(samplers.find(it->first) == samplers.end()) continue;
			if(it->second < 0 || it->second >= kMaxTextureUnits)
			{
				aOutput.msDiagnostics = "Sampler '" + it->first +
					"' was assigned outside texture units 0..7";
				return false;
			}
			if(usedUnits.find(it->second) != usedUnits.end())
			{
				// Aliasing samplers is valid when feature variants make them mutually
				// exclusive; active samplers in one translated pair must be unique.
				for(std::map<tString, int>::const_iterator other = aOutput.mSamplerUnits.begin();
					other != it; ++other)
				{
					if(samplers.find(other->first) != samplers.end() &&
					   other->second == it->second)
					{
						std::ostringstream unitText;
						unitText << it->second;
						aOutput.msDiagnostics = "Samplers '" + other->first + "' and '" +
							it->first + "' both use texture unit " +
							unitText.str();
						return false;
					}
				}
			}
			usedUnits.insert(it->second);
		}
		for(std::map<tString, tString>::const_iterator it = samplers.begin();
			it != samplers.end(); ++it)
		{
			if(aOutput.mSamplerUnits.find(it->first) != aOutput.mSamplerUnits.end()) continue;
			int lUnit = 0;
			while(lUnit < kMaxTextureUnits && usedUnits.find(lUnit) != usedUnits.end()) ++lUnit;
			if(lUnit >= kMaxTextureUnits)
			{
				aOutput.msDiagnostics = "More than eight texture units are required";
				return false;
			}
			aOutput.mSamplerUnits[it->first] = lUnit;
			usedUnits.insert(lUnit);
		}

		unsigned int lOffset = 0;
		std::set<tString> emittedUniforms;
		for(size_t i = 0; i < sizeof(gvBaseUniforms) / sizeof(gvBaseUniforms[0]); ++i)
		{
			const cBaseUniform& base = gvBaseUniforms[i];
			std::map<tString, tString>::const_iterator declared = uniforms.find(base.mpName);
			if(declared != uniforms.end())
			{
				eVulkanUniformType declaredType;
				if(!TypeFromString(declared->second, declaredType) || declaredType != base.mType)
				{
					aOutput.msDiagnostics = "Built-in uniform '" + tString(base.mpName) +
						"' has incompatible type " + declared->second;
					return false;
				}
			}
			lOffset = AlignUp(lOffset, GetStd140Alignment(base.mType));
			const unsigned int lSize = GetStd140Size(base.mType);
			aOutput.mvUniforms.push_back(cVulkanUniformInfo(
				base.mpName, base.mType, lOffset, lSize));
			emittedUniforms.insert(base.mpName);
			lOffset += lSize;
		}
		for(std::map<tString, tString>::const_iterator it = uniforms.begin();
			it != uniforms.end(); ++it)
		{
			if(emittedUniforms.find(it->first) != emittedUniforms.end()) continue;
			eVulkanUniformType type;
			if(!TypeFromString(it->second, type))
			{
				aOutput.msDiagnostics = "Unsupported uniform type '" + it->second +
					"' for " + it->first;
				return false;
			}
			lOffset = AlignUp(lOffset, GetStd140Alignment(type));
			const unsigned int lSize = GetStd140Size(type);
			aOutput.mvUniforms.push_back(cVulkanUniformInfo(
				it->first, type, lOffset, lSize));
			lOffset += lSize;
		}
		aOutput.mlUniformBufferSize = AlignUp(lOffset, 16);

		if(!MakeStageSource(asVertexSource, true, false, vertex, texCoords, varyings,
			varyingLocations, aOutput.mSamplerUnits, aOutput.mvUniforms,
			lClipVaryingLocation,
			aOutput.msVertexSource, aOutput.msDiagnostics)) return false;
		if(!MakeStageSource(asFragmentSource, false, false, fragment, texCoords, varyings,
			varyingLocations, aOutput.mSamplerUnits, aOutput.mvUniforms,
			lClipVaryingLocation,
			aOutput.msFragmentSource, aOutput.msDiagnostics)) return false;
		if(!MakeStageSource(asFragmentSource, false, true, fragment, texCoords, varyings,
			varyingLocations, aOutput.mSamplerUnits, aOutput.mvUniforms,
			lClipVaryingLocation,
			aOutput.msNoColorFragmentSource, aOutput.msDiagnostics)) return false;
		return true;
	}

	bool cVulkanShaderTranslator::CompileToSpirV(const tString& asSource,
		bool abVertex, const tString& asDebugName,
		std::vector<uint32_t>& avOutput, tString& asDiagnostics)
	{
		shaderc::Compiler compiler;
		shaderc::CompileOptions options;
		options.SetSourceLanguage(shaderc_source_language_glsl);
#if defined(__ANDROID__)
		// Match the Android instance contract. SPIR-V 1.3 is part of Vulkan 1.1,
		// but compiling against a Vulkan 1.3 environment may admit capabilities
		// which a 1.1 mobile driver is not required to support.
		options.SetTargetEnvironment(shaderc_target_env_vulkan,
			shaderc_env_version_vulkan_1_1);
#else
		options.SetTargetEnvironment(shaderc_target_env_vulkan, shaderc_env_version_vulkan_1_3);
#endif
		options.SetTargetSpirv(shaderc_spirv_version_1_3);
		options.SetOptimizationLevel(shaderc_optimization_level_performance);

		const shaderc_shader_kind kind = abVertex
			? shaderc_vertex_shader : shaderc_fragment_shader;
		shaderc::SpvCompilationResult result = compiler.CompileGlslToSpv(
			asSource, kind, asDebugName.c_str(), "main", options);
		asDiagnostics = result.GetErrorMessage();
		if(result.GetCompilationStatus() != shaderc_compilation_status_success)
		{
			avOutput.clear();
			return false;
		}
		avOutput.assign(result.cbegin(), result.cend());
		return true;
	}

}
