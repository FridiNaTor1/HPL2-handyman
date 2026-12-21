/*
 * Vulkan shader translator and ultrawide projection regression test.
 *
 * Built by the VulkanShaderTranslatorTest CMake target.
 */

#include "impl/VulkanShaderTranslator.h"
#include "impl/VulkanRenderTargetPolicy.h"
#include "graphics/PostEffect_ImageTrail.h"
#include "graphics/PostEffectComposite.h"
#include "graphics/Renderer.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace {

	int gFailures = 0;

	void Check(bool abCondition, const std::string& asMessage)
	{
		if(abCondition) return;
		std::cerr << "FAIL: " << asMessage << "\n";
		++gFailures;
	}

	size_t CountSubstring(const std::string& asText, const std::string& asNeedle)
	{
		if(asNeedle.empty()) return 0;
		size_t lCount = 0;
		size_t lPosition = 0;
		while((lPosition = asText.find(asNeedle, lPosition)) != std::string::npos)
		{
			++lCount;
			lPosition += asNeedle.size();
		}
		return lCount;
	}

	bool CompilePair(const hpl::cVulkanShaderTranslation& aTranslation,
		const std::string& asName)
	{
		std::vector<uint32_t> spirv;
		std::string diagnostics;
		if(!hpl::cVulkanShaderTranslator::CompileToSpirV(
			aTranslation.msVertexSource, true, asName + " vertex", spirv, diagnostics))
		{
			std::cerr << "FAIL: " << asName << " vertex shaderc compile\n"
				<< diagnostics << "\n" << aTranslation.msVertexSource << "\n";
			++gFailures;
			return false;
		}
		if(spirv.empty())
		{
			std::cerr << "FAIL: " << asName << " vertex SPIR-V is empty\n";
			++gFailures;
			return false;
		}
		if(!hpl::cVulkanShaderTranslator::CompileToSpirV(
			aTranslation.msFragmentSource, false, asName + " fragment", spirv, diagnostics))
		{
			std::cerr << "FAIL: " << asName << " fragment shaderc compile\n"
				<< diagnostics << "\n" << aTranslation.msFragmentSource << "\n";
			++gFailures;
			return false;
		}
		if(spirv.empty())
		{
			std::cerr << "FAIL: " << asName << " fragment SPIR-V is empty\n";
			++gFailures;
			return false;
		}
		if(!hpl::cVulkanShaderTranslator::CompileToSpirV(
			aTranslation.msNoColorFragmentSource, false,
			asName + " no-color fragment", spirv, diagnostics))
		{
			std::cerr << "FAIL: " << asName << " no-color fragment shaderc compile\n"
				<< diagnostics << "\n" << aTranslation.msNoColorFragmentSource << "\n";
			++gFailures;
			return false;
		}
		if(spirv.empty())
		{
			std::cerr << "FAIL: " << asName << " no-color fragment SPIR-V is empty\n";
			++gFailures;
			return false;
		}
		return true;
	}

	void TestRepresentativePair()
	{
		const std::string vertex =
			"#version 120\n"
			"uniform mat4 hplModelViewMatrix;\n"
			"uniform float afScale;\n"
			"varying vec3 gvNormal;\n"
			"void main(void) {\n"
			"  gl_Position = ftransform();\n"
			"  gl_TexCoord[0] = gl_MultiTexCoord0;\n"
			"  gl_TexCoord[4] = gl_MultiTexCoord4;\n"
			"  gvNormal = normalize(gl_NormalMatrix * gl_Normal) * afScale;\n"
			"}\n";
		const std::string fragment =
			"#version 120\n"
			"#extension GL_ARB_texture_rectangle : enable\n"
			"uniform sampler2DRect screenMap;\n"
			"uniform samplerCube envMap;\n"
			"uniform sampler1D rampMap;\n"
			"uniform sampler2DShadow shadowMap;\n"
			"varying vec3 gvNormal;\n"
			"void main() {\n"
			"  vec4 c = texture2DRect(screenMap, gl_FragCoord.xy);\n"
			"  c += textureCube(envMap, gvNormal);\n"
			"  c += texture1D(rampMap, gl_TexCoord[4].x);\n"
			"  c += shadow2DProj(shadowMap, vec4(gl_TexCoord[0].xyz, 1.0));\n"
			"  gl_FragColor = c;\n"
			"}\n";

		std::map<std::string, int> samplers;
		samplers["screenMap"] = 0;
		samplers["envMap"] = 1;
		samplers["rampMap"] = 2;
		samplers["shadowMap"] = 3;
		hpl::cVulkanShaderTranslation translated;
		Check(hpl::cVulkanShaderTranslator::TranslatePair(
			vertex, fragment, samplers, translated),
			"representative pair translates: " + translated.msDiagnostics);
		if(!translated.msDiagnostics.empty()) return;

		Check(CountSubstring(translated.msVertexSource, " hplModelViewMatrix;") == 1,
			"base uniform declared exactly once");
		Check(translated.msVertexSource.find(
			"layout(location = 8) in vec4 hpl_MultiTexCoord4;") != std::string::npos,
			"MultiTexCoord4 uses VertexBufferVulkan location 8");
		Check((translated.mlVertexInputMask & (1u << 1)) != 0,
			"referenced normal input is retained in the input mask");
		Check(translated.msFragmentSource.find("hplTextureRect") != std::string::npos,
			"rectangle texture helper emitted");
		Check(translated.msFragmentSource.find(
			"#define hpl_FragCoord gl_FragCoord") != std::string::npos,
			"fragment coordinate preserves Vulkan's upper-left raster coordinate");
		Check(translated.msFragmentSource.find(
			"hplViewport.y - gl_FragCoord.y") == std::string::npos,
			"fragment coordinate is not vertically mirrored before G-buffer sampling");
		CompilePair(translated, "representative");
	}

	void TestFragmentClipFallback()
	{
		std::string body;
		for(int i = 0; i < 8; ++i)
		{
			const std::string n(1, (char)('0' + i));
			body += "gl_TexCoord[" + n + "] = gl_MultiTexCoord0; ";
		}
		const std::string fragment =
			"#version 120\nvarying vec3 v;\n"
			"void main() { gl_FragColor = vec4(v, 1.0) + gl_TexCoord[0]; }\n";
		for(int full = 0; full < 2; ++full)
		{
			const std::string vertex = "#version 120\nvarying vec3 v;\nvoid main() { "
				"gl_Position = ftransform(); v = vec3(1.0); " +
				(full ? body : std::string("gl_TexCoord[0] = gl_MultiTexCoord0; ")) + "}\n";
			hpl::cVulkanShaderTranslation t;
			Check(hpl::cVulkanShaderTranslator::TranslatePair(vertex, fragment,
				std::map<std::string, int>(), t, false),
				"fragment clip fallback translates: " + t.msDiagnostics);
			const std::string location = full ? "9" : "1";
			Check(t.msVertexSource.find("gl_ClipDistance") == std::string::npos &&
				t.msVertexSource.find("layout(location = " + location +
					") out vec4 hplClipDistances;") != std::string::npos,
				"clip fallback uses a free varying and no ClipDistance built-in");
			Check(CountSubstring(t.msFragmentSource, "lessThan(hplClipDistances") == 1 &&
				CountSubstring(t.msNoColorFragmentSource, "lessThan(hplClipDistances") == 1,
				"both fragment variants reject clipped fragments");
			CompilePair(t, "fragment clip fallback");
		}
	}

	void TestSelectiveVertexInputs()
	{
		const std::string vertex =
			"#version 120\n"
			"// gl_Normal gl_Color gl_MultiTexCoord4 are comments, not inputs.\n"
			"void main() { gl_Position = ftransform(); }\n";
		const std::string fragment =
			"#version 120\n"
			"void main() { gl_FragColor = vec4(1.0); }\n";

		hpl::cVulkanShaderTranslation translated;
		Check(hpl::cVulkanShaderTranslator::TranslatePair(vertex, fragment,
			std::map<std::string, int>(), translated),
			"selective-input pair translates: " + translated.msDiagnostics);
		if(!translated.msDiagnostics.empty()) return;

		Check(translated.mlVertexInputMask == (1u << 0),
			"position is the only declared input when other built-ins are unused");
		Check(translated.msVertexSource.find(
			"layout(location = 1) in vec3 hpl_Normal;") == std::string::npos,
			"unused normal input is omitted");
		Check(translated.msVertexSource.find(
			"layout(location = 2) in vec4 hpl_Color;") == std::string::npos,
			"unused color input is omitted");
		Check(translated.msVertexSource.find(
			"layout(location = 8) in vec4 hpl_MultiTexCoord4;") == std::string::npos,
			"comment-only texcoord input is omitted");
		CompilePair(translated, "selective-inputs");
	}

	void TestFixedFunctionInputMask()
	{
		const std::string vertex =
			"#version 120\n"
			"varying vec4 color;\n"
			"void main() { gl_Position = ftransform(); "
			"gl_TexCoord[0] = gl_MultiTexCoord0; color = gl_Color; }\n";
		const std::string fragment =
			"#version 120\n"
			"uniform sampler2D image; varying vec4 color;\n"
			"void main() { gl_FragColor = texture2D(image, gl_TexCoord[0].xy) * color; }\n";
		std::map<std::string, int> samplers;
		samplers["image"] = 0;
		hpl::cVulkanShaderTranslation translated;
		Check(hpl::cVulkanShaderTranslator::TranslatePair(
			vertex, fragment, samplers, translated),
			"fixed-function pair translates: " + translated.msDiagnostics);
		if(!translated.msDiagnostics.empty()) return;

		const unsigned int expected = (1u << 0) | (1u << 2) | (1u << 4);
		Check(translated.mlVertexInputMask == expected,
			"fixed GUI pair declares position, color, and texcoord0 only");
		Check(translated.msVertexSource.find(
			"layout(location = 1) in vec3 hpl_Normal;") == std::string::npos,
			"fixed GUI pair does not require a normal");
		CompilePair(translated, "fixed-function-inputs");
	}

	void TestUnionInterfacesAndMrtOnly()
	{
		const std::string vertex =
			"#version 120\n"
			"void main() { gl_Position = ftransform(); }\n";
		const std::string fragment =
			"#version 120\n"
			"varying vec3 fragmentOnly;\n"
			"void main() {\n"
			"  gl_FragData[1] = vec4(fragmentOnly + gl_TexCoord[2].xyz, 1.0);\n"
			"}\n";

		hpl::cVulkanShaderTranslation translated;
		Check(hpl::cVulkanShaderTranslator::TranslatePair(vertex, fragment,
			std::map<std::string, int>(), translated),
			"union-interface pair translates: " + translated.msDiagnostics);
		if(!translated.msDiagnostics.empty()) return;

		Check(translated.msVertexSource.find("out vec3 fragmentOnly;") != std::string::npos,
			"fragment-only varying is declared as vertex output");
		Check(translated.msVertexSource.find("out vec4 hpl_TexCoord2;") != std::string::npos,
			"fragment-only texcoord is declared as vertex output");
		Check(translated.msFragmentSource.find("hpl_FragData0") == std::string::npos,
			"MRT-only fragment wrapper does not assume output zero");
		CompilePair(translated, "union-mrt");
	}

	void TestLegacyFloatSuffixAndSamplerAssignment()
	{
		const std::string vertex =
			"void main() { gl_Position = gl_ModelViewProjectionMatrix * gl_Vertex; }\n";
		const std::string fragment =
			"uniform sampler2D diffuseMap;\n"
			"uniform float amount;\n"
			"void main() { gl_FragColor = texture2D(diffuseMap, vec2(0.5f)) * amount; }\n";
		hpl::cVulkanShaderTranslation translated;
		Check(hpl::cVulkanShaderTranslator::TranslatePair(vertex, fragment,
			std::map<std::string, int>(), translated),
			"legacy suffix pair translates: " + translated.msDiagnostics);
		if(!translated.msDiagnostics.empty()) return;
		Check(translated.mSamplerUnits.find("diffuseMap") != translated.mSamplerUnits.end() &&
			translated.mSamplerUnits.find("diffuseMap")->second == 0,
			"unassigned sampler receives first free texture unit");
		Check(translated.msFragmentSource.find("0.5f") == std::string::npos,
			"legacy float suffix removed");
		CompilePair(translated, "float-suffix");
	}

	void TestNoColorFragmentVariant()
	{
		const std::string vertex =
			"void main() { gl_Position = ftransform(); "
			"gl_TexCoord[0] = gl_MultiTexCoord0; }\n";
		const std::string fragment =
			"uniform sampler2D alphaMap;\n"
			"void main() {\n"
			"  gl_FragData[0] = texture2D(alphaMap, gl_TexCoord[0].xy);\n"
			"  gl_FragData[1] = vec4(0.25);\n"
			"}\n";
		std::map<std::string, int> samplers;
		samplers["alphaMap"] = 0;
		hpl::cVulkanShaderTranslation translated;
		Check(hpl::cVulkanShaderTranslator::TranslatePair(
			vertex, fragment, samplers, translated),
			"no-color pair translates: " + translated.msDiagnostics);
		if(!translated.msDiagnostics.empty()) return;

		Check(translated.msFragmentSource.find(
			"layout(location = 0) out vec4 hpl_FragData0;") != std::string::npos,
			"normal fragment variant retains color output zero");
		Check(translated.msFragmentSource.find(
			"layout(location = 1) out vec4 hpl_FragData1;") != std::string::npos,
			"normal fragment variant retains color output one");
		Check(translated.msNoColorFragmentSource.find(
			"layout(location = 0) out") == std::string::npos &&
			translated.msNoColorFragmentSource.find(
			"layout(location = 1) out") == std::string::npos,
			"no-color fragment variant exposes no color-output interface");
		Check(translated.msNoColorFragmentSource.find(
			"vec4 hpl_FragData0;") != std::string::npos &&
			translated.msNoColorFragmentSource.find(
			"vec4 hpl_FragData1;") != std::string::npos,
			"no-color fragment variant provides private legacy output lvalues");
		Check(translated.msNoColorFragmentSource.find(
			"if(!hplAlphaTest(hpl_FragData0.a)) discard;") != std::string::npos,
			"no-color fragment variant retains compatibility alpha-test discard");
		Check(translated.msNoColorFragmentSource.find(
			"texture(alphaMap, hpl_TexCoord0.xy)") != std::string::npos,
			"no-color fragment variant retains the original texture/sample body");
		CompilePair(translated, "no-color-fragment");
	}

	void TestUltrawideProjectionPair()
	{
		const std::string vertex =
			"#version 120\n"
			"void main() {\n"
			"  gl_Position = gl_ModelViewProjectionMatrix * gl_Vertex;\n"
			"  gl_TexCoord[0] = gl_MultiTexCoord0;\n"
			"}\n";
		const std::string fragment =
			"#version 120\n"
			"#extension GL_ARB_texture_rectangle : enable\n"
			"uniform sampler2DRect diffuseMap;\n"
			"uniform float afTangentHalfHorizontal;\n"
			"uniform float afDistance;\n"
			"uniform vec2 avTextureSize;\n"
			"void main() {\n"
			"  vec2 uv = gl_TexCoord[0].xy;\n"
			"  float outputX = (uv.x / avTextureSize.x) * 2.0 - 1.0;\n"
			"  float outputY = (uv.y / avTextureSize.y) * 2.0 - 1.0;\n"
			"  float target = abs(outputX);\n"
			"  float tangentRoot = sqrt(1.0 + afTangentHalfHorizontal * "
				"afTangentHalfHorizontal);\n"
			"  float paniniEdge = (afDistance + 1.0) * "
				"afTangentHalfHorizontal / (afDistance * tangentRoot + 1.0);\n"
			"  float panini = target * paniniEdge / (afDistance + 1.0);\n"
			"  float discriminant = max(0.0, 1.0 - panini * panini * "
				"(afDistance * afDistance - 1.0));\n"
			"  float halfTheta = panini * (afDistance + 1.0) / "
				"(1.0 + sqrt(discriminant));\n"
			"  float halfThetaSquared = halfTheta * halfTheta;\n"
			"  float oneMinusHalfThetaSquared = "
				"max(1.0 - halfThetaSquared, 0.000001);\n"
			"  float cosTheta = oneMinusHalfThetaSquared / "
				"(1.0 + halfThetaSquared);\n"
			"  float radius = clamp((2.0 * halfTheta / "
				"oneMinusHalfThetaSquared) / "
				"max(afTangentHalfHorizontal, 0.000001), 0.0, 1.0);\n"
			"  float verticalScale = (afTangentHalfHorizontal / paniniEdge) * "
				"(afDistance + 1.0) * cosTheta / "
				"(afDistance + cosTheta);\n"
			"  float sourceX = outputX < 0.0 ? -radius : radius;\n"
			"  float sourceY = clamp(outputY / max(verticalScale, 1.0), "
				"-1.0, 1.0);\n"
			"  uv.x = (sourceX * 0.5 + 0.5) * avTextureSize.x;\n"
			"  uv.y = (sourceY * 0.5 + 0.5) * avTextureSize.y;\n"
			"  gl_FragColor = texture2DRect(diffuseMap, uv);\n"
			"}\n";
		std::map<std::string, int> samplers;
		samplers["diffuseMap"] = 0;
		hpl::cVulkanShaderTranslation translated;
		Check(hpl::cVulkanShaderTranslator::TranslatePair(
			vertex, fragment, samplers, translated),
			"ultrawide projection pair translates: " + translated.msDiagnostics);
		if(!translated.msDiagnostics.empty()) return;

		Check(translated.msFragmentSource.find("hplTextureRect(diffuseMap") !=
			std::string::npos,
			"ultrawide rectangle sample uses normalized Vulkan helper");
		Check(translated.mSamplerUnits.find("diffuseMap") !=
			translated.mSamplerUnits.end() &&
			translated.mSamplerUnits.find("diffuseMap")->second == 0,
			"ultrawide input is bound to texture unit zero");
		Check(fragment.find("uv.y =") != std::string::npos,
			"standard Panini projection remaps vertical texture coordinates");
		Check(fragment.find("for(") == std::string::npos &&
			fragment.find("atan(") == std::string::npos &&
			fragment.find("sin(") == std::string::npos &&
			fragment.find("cos(") == std::string::npos,
			"analytic Panini inverse avoids iterative and transcendental work");
		CompilePair(translated, "ultrawide-projection");
	}

	double Clamp(double afValue, double afMinimum, double afMaximum)
	{
		if(afValue < afMinimum) return afMinimum;
		if(afValue > afMaximum) return afMaximum;
		return afValue;
	}

	double PaniniNormalized(double afRadius, double afTangentHalfHorizontal,
		double afDistance)
	{
		const double fTheta = std::atan(afTangentHalfHorizontal * afRadius);
		const double fThetaMax = std::atan(afTangentHalfHorizontal);
		const double fPanini = (afDistance + 1.0) * std::sin(fTheta) /
			(afDistance + std::cos(fTheta));
		const double fPaniniEdge = (afDistance + 1.0) * std::sin(fThetaMax) /
			(afDistance + std::cos(fThetaMax));
		return fPanini / fPaniniEdge;
	}

	double PaniniNormalizedDerivative(double afRadius,
		double afTangentHalfHorizontal, double afDistance)
	{
		const double fTheta = std::atan(afTangentHalfHorizontal * afRadius);
		const double fThetaMax = std::atan(afTangentHalfHorizontal);
		const double fCosTheta = std::cos(fTheta);
		const double fDenominator = afDistance + fCosTheta;
		const double fPaniniEdge = (afDistance + 1.0) * std::sin(fThetaMax) /
			(afDistance + std::cos(fThetaMax));
		const double fPaniniThetaDerivative = (afDistance + 1.0) *
			(1.0 + afDistance * fCosTheta) /
			(fDenominator * fDenominator) / fPaniniEdge;
		const double fThetaRadiusDerivative = afTangentHalfHorizontal /
			(1.0 + afTangentHalfHorizontal * afTangentHalfHorizontal *
			 afRadius * afRadius);
		return fPaniniThetaDerivative * fThetaRadiusDerivative;
	}

	double UltrawideForwardRadius(double afRadius,
		double afTangentHalfHorizontal, double afDistance)
	{
		return PaniniNormalized(afRadius,
			afTangentHalfHorizontal, afDistance);
	}

	double UltrawideForwardDerivative(double afRadius,
		double afTangentHalfHorizontal, double afDistance)
	{
		return PaniniNormalizedDerivative(afRadius,
			afTangentHalfHorizontal, afDistance);
	}

	double UltrawideVerticalScale(double afRadius,
		double afTangentHalfHorizontal, double afDistance)
	{
		const double fTheta = std::atan(afTangentHalfHorizontal * afRadius);
		const double fThetaMax = std::atan(afTangentHalfHorizontal);
		const double fCosTheta = std::cos(fTheta);
		const double fPaniniEdge = (afDistance + 1.0) *
			std::sin(fThetaMax) / (afDistance + std::cos(fThetaMax));
		return (afTangentHalfHorizontal / fPaniniEdge) *
			(afDistance + 1.0) * fCosTheta /
			(afDistance + fCosTheta);
	}

	double UltrawideDistanceForTest(double afPhysicalAspect,
		double afTangentHalfHorizontal, bool abEnabled = false,
		double afStrength = 1.0)
	{
		const double fStartAspect = 21.0 / 9.0;
		const double fFullAspect = 32.0 / 9.0;
		if(abEnabled == false)
			return 0.0;
		if(afPhysicalAspect <= fStartAspect || afTangentHalfHorizontal <= 0.0)
			return 0.0;
		afStrength = Clamp(afStrength, 0.0, 1.0);
		double fT = Clamp((afPhysicalAspect - fStartAspect) /
			(fFullAspect - fStartAspect), 0.0, 1.0);
		fT = fT * fT * (3.0 - 2.0 * fT);
		double fDistance = 0.1 * fT * afStrength;
		if(fDistance <= 0.0)
			return 0.0;
		if(UltrawideForwardDerivative(1.0, afTangentHalfHorizontal,
			fDistance) < 0.65)
		{
			double fLow = 0.0;
			double fHigh = fDistance;
			for(int i = 0; i < 12; ++i)
			{
				const double fMiddle = (fLow + fHigh) * 0.5;
				if(UltrawideForwardDerivative(1.0,
					afTangentHalfHorizontal, fMiddle) >= 0.65)
					fLow = fMiddle;
				else
					fHigh = fMiddle;
			}
			fDistance = fLow;
		}
		return fDistance;
	}

	double UltrawidePaniniEdgeForTest(double afTangentHalfHorizontal,
		double afDistance)
	{
		if(afTangentHalfHorizontal <= 0.0)
			return 0.0;
		if(afDistance <= 0.0)
			return afTangentHalfHorizontal;

		const double fThetaMax = std::atan(afTangentHalfHorizontal);
		return (afDistance + 1.0) * std::sin(fThetaMax) /
			(afDistance + std::cos(fThetaMax));
	}

	double UltrawideEffectiveCenterFOVForTest(double afRenderFOV,
		double afPhysicalAspect, double afCameraAspect, bool abEnabled,
		double afStrength)
	{
		const double fTangentHalfVertical = std::tan(afRenderFOV * 0.5);
		const double fTangentHalfHorizontal =
			afCameraAspect * fTangentHalfVertical;
		const double fDistance = UltrawideDistanceForTest(afPhysicalAspect,
			fTangentHalfHorizontal, abEnabled, afStrength);
		if(fDistance <= 0.0)
			return afRenderFOV;
		return 2.0 * std::atan(UltrawidePaniniEdgeForTest(
			fTangentHalfHorizontal, fDistance) / afCameraAspect);
	}

	double UltrawideCompensatedFOVForTest(double afBaseFOV,
		double afPhysicalAspect, double afCameraAspect, bool abEnabled,
		double afStrength, double afCompensation = 0.5)
	{
		const double fPi = 3.14159265358979323846;
		if(afBaseFOV <= 0.0 || afBaseFOV >= fPi ||
			afPhysicalAspect <= 0.0 || afCameraAspect <= 0.0)
		{
			return afBaseFOV;
		}

		afCompensation = Clamp(afCompensation, 0.0, 1.0);
		if(afCompensation <= 0.0)
			return afBaseFOV;

		const double fBaseTangentHalfVertical = std::tan(afBaseFOV * 0.5);
		const double fBaseTangentHalfHorizontal =
			afCameraAspect * fBaseTangentHalfVertical;
		const double fBaseDistance = UltrawideDistanceForTest(afPhysicalAspect,
			fBaseTangentHalfHorizontal, abEnabled, afStrength);
		if(fBaseDistance <= 0.0)
			return afBaseFOV;

		const double fBaseEffectiveTangentHalfHorizontal =
			UltrawidePaniniEdgeForTest(fBaseTangentHalfHorizontal,
				fBaseDistance);
		const double fTargetTangentHalfHorizontal =
			fBaseEffectiveTangentHalfHorizontal + afCompensation *
			(fBaseTangentHalfHorizontal - fBaseEffectiveTangentHalfHorizontal);

		// Distance can taper at exceptional aspect/FOV combinations, so mirror
		// the runtime's bounded solve instead of assuming that d stays constant.
		const double fMaximumTangentHalfHorizontal =
			std::tan(89.0 * fPi / 180.0);
		if(fBaseTangentHalfHorizontal >= fMaximumTangentHalfHorizontal)
			return afBaseFOV;
		double fLow = fBaseTangentHalfHorizontal;
		double fHigh = fLow * 1.25;
		if(fHigh < fLow + 0.01) fHigh = fLow + 0.01;
		if(fHigh > fMaximumTangentHalfHorizontal)
			fHigh = fMaximumTangentHalfHorizontal;
		double fHighEdge = UltrawidePaniniEdgeForTest(fHigh,
			UltrawideDistanceForTest(afPhysicalAspect, fHigh,
				abEnabled, afStrength));
		for(int i = 0; i < 12 &&
			fHighEdge < fTargetTangentHalfHorizontal &&
			fHigh < fMaximumTangentHalfHorizontal; ++i)
		{
			fHigh *= 1.5;
			if(fHigh > fMaximumTangentHalfHorizontal)
				fHigh = fMaximumTangentHalfHorizontal;
			fHighEdge = UltrawidePaniniEdgeForTest(fHigh,
				UltrawideDistanceForTest(afPhysicalAspect, fHigh,
					abEnabled, afStrength));
		}
		if(fHighEdge < fTargetTangentHalfHorizontal)
			return afBaseFOV;

		for(int i = 0; i < 16; ++i)
		{
			const double fMiddle = (fLow + fHigh) * 0.5;
			const double fMiddleEdge = UltrawidePaniniEdgeForTest(fMiddle,
				UltrawideDistanceForTest(afPhysicalAspect, fMiddle,
					abEnabled, afStrength));
			if(fMiddleEdge < fTargetTangentHalfHorizontal)
				fLow = fMiddle;
			else
				fHigh = fMiddle;
		}
		return 2.0 * std::atan(((fLow + fHigh) * 0.5) / afCameraAspect);
	}

	double UltrawideInverseRadius(double afTarget,
		double afTangentHalfHorizontal, double afDistance)
	{
		if(afTangentHalfHorizontal <= 0.0) return 0.0;
		const double fPaniniEdge = UltrawidePaniniEdgeForTest(
			afTangentHalfHorizontal, afDistance);
		const double fPanini = Clamp(afTarget, 0.0, 1.0) * fPaniniEdge /
			(afDistance + 1.0);
		const double fDiscriminant = std::max(0.0, 1.0 -
			fPanini * fPanini * (afDistance * afDistance - 1.0));
		const double fHalfTheta = fPanini * (afDistance + 1.0) /
			(1.0 + std::sqrt(fDiscriminant));
		const double fHalfThetaSquared = fHalfTheta * fHalfTheta;
		return Clamp((2.0 * fHalfTheta / (1.0 - fHalfThetaSquared)) /
			afTangentHalfHorizontal, 0.0, 1.0);
	}

	bool NearlyEqual(double afA, double afB, double afEpsilon = 0.00001)
	{
		return std::fabs(afA - afB) <= afEpsilon;
	}

	void TestUltrawideProjectionMath()
	{
		const double fPi = 3.14159265358979323846;
		const double fTangentHalfVertical = std::tan(70.0 * fPi / 360.0);
		const double vAspects[] = {
			21.0 / 9.0, 32.0 / 9.0, 4.0, 48.0 / 9.0,
			64.0 / 9.0, 8.0, 12.0
		};

		for(size_t lAspect = 0;
			lAspect < sizeof(vAspects) / sizeof(vAspects[0]); ++lAspect)
		{
			const double fAspect = vAspects[lAspect];
			const double fTangentHalfHorizontal =
				fAspect * fTangentHalfVertical;
			const double fDistance = UltrawideDistanceForTest(fAspect,
				fTangentHalfHorizontal, true);
			double fMinimumDerivative = 1000.0;
			double fMaximumDerivative = -1000.0;
			double fMinimumVerticalScale = 1000.0;
			double fMaximumVerticalScale = -1000.0;
			double fPrevious = -1.0;
			for(int i = 0; i <= 20000; ++i)
			{
				const double fRadius = (double)i / 20000.0;
				const double fOutput = UltrawideForwardRadius(fRadius,
					fTangentHalfHorizontal, fDistance);
				const double fDerivative = UltrawideForwardDerivative(fRadius,
					fTangentHalfHorizontal, fDistance);
				const double fVerticalScale = UltrawideVerticalScale(fRadius,
					fTangentHalfHorizontal, fDistance);
				if(fDerivative < fMinimumDerivative)
					fMinimumDerivative = fDerivative;
				if(fDerivative > fMaximumDerivative)
					fMaximumDerivative = fDerivative;
				if(fVerticalScale < fMinimumVerticalScale)
					fMinimumVerticalScale = fVerticalScale;
				if(fVerticalScale > fMaximumVerticalScale)
					fMaximumVerticalScale = fVerticalScale;
				Check(fOutput + 0.0000001 >= fPrevious,
					"ultrawide forward mapping is globally monotonic");
				fPrevious = fOutput;
			}

			Check(NearlyEqual(UltrawideForwardRadius(0.0,
				fTangentHalfHorizontal, fDistance), 0.0),
				"ultrawide mapping fixes the center ray");
			const double fCenterScale = UltrawideForwardDerivative(0.0,
				fTangentHalfHorizontal, fDistance);
			Check(fCenterScale >= 1.0 - 0.00001,
				"standard Panini mapping does not shrink the center");
			Check(NearlyEqual(fCenterScale, UltrawideVerticalScale(0.0,
				fTangentHalfHorizontal, fDistance)),
				"standard Panini mapping has isotropic center zoom");
			Check(NearlyEqual(UltrawideForwardRadius(1.0,
				fTangentHalfHorizontal, fDistance), 1.0),
				"ultrawide mapping fixes the image edge");
			Check(fMinimumDerivative >= 0.6498,
				"ultrawide mapping respects the minimum-scale cap");
			Check(fMaximumDerivative <= 1.456,
				"standard Panini center zoom stays bounded");
			Check(fMinimumVerticalScale >= 0.9998,
				"vertical inverse never samples outside the source image");
			Check(NearlyEqual(UltrawideVerticalScale(1.0,
				fTangentHalfHorizontal, fDistance), 1.0),
				"standard Panini vertical mapping fixes the image edge");
			Check(NearlyEqual(fMaximumVerticalScale, fCenterScale, 0.00001),
				"standard Panini vertical zoom is greatest at the center");

			for(int i = 0; i <= 100; ++i)
			{
				const double fTarget = (double)i / 100.0;
				const double fSource = UltrawideInverseRadius(fTarget,
					fTangentHalfHorizontal, fDistance);
				Check(fSource >= 0.0 && fSource <= 1.0,
					"ultrawide inverse stays inside the source image");
				Check(NearlyEqual(UltrawideForwardRadius(fSource,
					fTangentHalfHorizontal, fDistance), fTarget, 0.000000001),
					"analytic half-angle solution exactly inverts the mapping");
				const double fSourceY = 1.0 / UltrawideVerticalScale(fSource,
					fTangentHalfHorizontal, fDistance);
				Check(fSourceY >= 0.0 && fSourceY <= 1.00001,
					"standard Panini inverse keeps vertical samples in range");
			}
		}

		Check(NearlyEqual(UltrawideDistanceForTest(21.0 / 9.0,
			(21.0 / 9.0) * fTangentHalfVertical, true), 0.0),
			"ultrawide projection remains disabled through 21:9");
		Check(NearlyEqual(UltrawideDistanceForTest(32.0 / 9.0,
			(32.0 / 9.0) * fTangentHalfVertical), 0.0),
			"ultrawide projection is disabled by default");
		Check(NearlyEqual(UltrawideDistanceForTest(32.0 / 9.0,
			(32.0 / 9.0) * fTangentHalfVertical, true), 0.1),
			"optional ultrawide projection reaches d=0.1 at 32:9");
		Check(UltrawideDistanceForTest(12.0,
			12.0 * fTangentHalfVertical, true) < 0.1,
			"exceptionally wide projections taper d to preserve edge scale");

		const double fTangentHalfHorizontal32 =
			(32.0 / 9.0) * fTangentHalfVertical;
		const double fCenterZoom32 = UltrawideForwardDerivative(0.0,
			fTangentHalfHorizontal32, 0.1);
		Check(NearlyEqual(fCenterZoom32, 1.1529958, 0.00001),
			"32:9 standard Panini mode documents its center zoom tradeoff");
		const double fEffectiveVerticalFOV = 2.0 * std::atan(
			fTangentHalfVertical / fCenterZoom32) * 180.0 / fPi;
		Check(NearlyEqual(fEffectiveVerticalFOV, 62.5401, 0.001),
			"32:9 standard Panini mode documents its effective center FOV");
	}

	void TestUltrawideFOVCompensation()
	{
		const double fPi = 3.14159265358979323846;
		const double fBaseFOV = 70.0 * fPi / 180.0;
		const double fAspect32 = 32.0 / 9.0;

		const double fNoCompensation = UltrawideCompensatedFOVForTest(
			fBaseFOV, fAspect32, fAspect32, true, 1.0, 0.0);
		Check(NearlyEqual(fNoCompensation, fBaseFOV),
			"zero FOV compensation leaves the render camera unchanged");
		const double fNoCompensationEffective =
			UltrawideEffectiveCenterFOVForTest(fNoCompensation,
				fAspect32, fAspect32, true, 1.0);
		Check(NearlyEqual(fNoCompensationEffective * 180.0 / fPi,
			62.5401, 0.001),
			"zero compensation retains the documented 32:9 Panini center FOV");

		const double fDefaultCompensation = UltrawideCompensatedFOVForTest(
			fBaseFOV, fAspect32, fAspect32, true, 1.0);
		const double fDefaultEffective = UltrawideEffectiveCenterFOVForTest(
			fDefaultCompensation, fAspect32, fAspect32, true, 1.0);
		Check(NearlyEqual(fDefaultCompensation * 180.0 / fPi,
			74.9718, 0.001),
			"default half compensation renders about 74.97 degrees at 32:9");
		Check(NearlyEqual(fDefaultEffective * 180.0 / fPi,
			66.3494, 0.001),
			"default half compensation presents about 66.35 center degrees");
		const double fBaseTangent = std::tan(fBaseFOV * 0.5);
		const double fUncompensatedEffectiveTangent =
			std::tan(fNoCompensationEffective * 0.5);
		Check(NearlyEqual(std::tan(fDefaultEffective * 0.5),
			(fBaseTangent + fUncompensatedEffectiveTangent) * 0.5,
			0.000001),
			"default compensation recovers half the loss in perspective tangent space");

		const double fFullCompensation = UltrawideCompensatedFOVForTest(
			fBaseFOV, fAspect32, fAspect32, true, 1.0, 1.0);
		const double fFullEffective = UltrawideEffectiveCenterFOVForTest(
			fFullCompensation, fAspect32, fAspect32, true, 1.0);
		Check(NearlyEqual(fFullCompensation * 180.0 / fPi,
			79.8071, 0.001),
			"full compensation requires about 79.81 render degrees at 32:9");
		Check(NearlyEqual(fFullEffective, fBaseFOV, 0.00001),
			"full compensation restores the authored center projection scale");

		Check(NearlyEqual(UltrawideCompensatedFOVForTest(fBaseFOV,
			21.0 / 9.0, 21.0 / 9.0, true, 1.0), fBaseFOV),
			"FOV compensation is an exact no-op through 21:9");
		Check(NearlyEqual(UltrawideCompensatedFOVForTest(fBaseFOV,
			fAspect32, fAspect32, false, 1.0), fBaseFOV),
			"FOV compensation is an exact no-op when Panini is disabled");
		Check(NearlyEqual(UltrawideCompensatedFOVForTest(fBaseFOV,
			fAspect32, fAspect32, true, 0.0), fBaseFOV),
			"FOV compensation is an exact no-op at zero projection strength");

		double fPreviousRenderFOV = fBaseFOV;
		double fPreviousEffectiveFOV = fNoCompensationEffective;
		for(int i = 0; i <= 4; ++i)
		{
			const double fCompensation = (double)i / 4.0;
			const double fRenderFOV = UltrawideCompensatedFOVForTest(
				fBaseFOV, fAspect32, fAspect32, true, 1.0, fCompensation);
			const double fEffectiveFOV = UltrawideEffectiveCenterFOVForTest(
				fRenderFOV, fAspect32, fAspect32, true, 1.0);
			Check(fRenderFOV + 0.0000001 >= fPreviousRenderFOV,
				"render FOV grows monotonically with compensation");
			Check(fEffectiveFOV + 0.0000001 >= fPreviousEffectiveFOV,
				"effective center FOV grows monotonically with compensation");
			fPreviousRenderFOV = fRenderFOV;
			fPreviousEffectiveFOV = fEffectiveFOV;
		}

		const double vRampAspects[] = {
			21.0 / 9.0, 24.0 / 9.0, 28.0 / 9.0, 32.0 / 9.0,
			48.0 / 9.0, 64.0 / 9.0
		};
		fPreviousRenderFOV = fBaseFOV;
		for(size_t i = 0;
			i < sizeof(vRampAspects) / sizeof(vRampAspects[0]); ++i)
		{
			const double fAspect = vRampAspects[i];
			const double fRenderFOV = UltrawideCompensatedFOVForTest(
				fBaseFOV, fAspect, fAspect, true, 1.0);
			Check(std::isfinite(fRenderFOV) &&
				fRenderFOV + 0.0000001 >= fPreviousRenderFOV,
				"automatic FOV compensation follows the ultrawide aspect ramp");
			fPreviousRenderFOV = fRenderFOV;
		}

		const double fExtremeAspect = 12.0;
		const double fExtremeRenderFOV = UltrawideCompensatedFOVForTest(
			fBaseFOV, fExtremeAspect, fExtremeAspect, true, 1.0);
		const double fExtremeTangentHalfHorizontal = fExtremeAspect *
			std::tan(fExtremeRenderFOV * 0.5);
		const double fExtremeDistance = UltrawideDistanceForTest(
			fExtremeAspect, fExtremeTangentHalfHorizontal, true, 1.0);
		Check(std::isfinite(fExtremeRenderFOV) &&
			fExtremeRenderFOV >= fBaseFOV && fExtremeRenderFOV < fPi,
			"exceptional-width FOV compensation remains finite and bounded");
		Check(fExtremeDistance < 0.1 &&
			UltrawideForwardDerivative(1.0,
				fExtremeTangentHalfHorizontal, fExtremeDistance) >= 0.6498,
			"exceptional-width FOV solve retains the Panini edge-scale taper");
		Check(NearlyEqual(fExtremeRenderFOV,
			UltrawideCompensatedFOVForTest(fBaseFOV, fExtremeAspect,
				fExtremeAspect, true, 1.0), 0.000000001),
			"automatic FOV calculation is stable across repeated calls");

		const double fScriptedCameraAspect = fAspect32 * 0.9;
		const double fScriptedRenderFOV = UltrawideCompensatedFOVForTest(
			fBaseFOV, fAspect32, fScriptedCameraAspect, true, 0.65);
		Check(std::isfinite(fScriptedRenderFOV) &&
			fScriptedRenderFOV > fBaseFOV && fScriptedRenderFOV < fFullCompensation,
			"FOV compensation handles projection strength and scripted camera aspect");
	}

	void TestDiagnostics()
	{
		hpl::cVulkanShaderTranslation translated;
		Check(!hpl::cVulkanShaderTranslator::TranslatePair(
			"varying vec3 value; void main(){gl_Position=gl_Vertex;}",
			"varying vec4 value; void main(){gl_FragColor=value;}",
			std::map<std::string, int>(), translated),
			"mismatched varying type is rejected");

		Check(!hpl::cVulkanShaderTranslator::TranslatePair(
			"@ifdef FEATURE\nvoid main(){gl_Position=gl_Vertex;}\n@endif\n",
			"void main(){gl_FragColor=vec4(1.0);}",
			std::map<std::string, int>(), translated),
			"unpreprocessed HPL directives are rejected clearly");
	}

	void TestVulkanRenderTargetPolicy()
	{
		using namespace hpl;
		Check(cVulkanProgramCacheIdentity(41, 1) !=
			cVulkanProgramCacheIdentity(42, 1),
			"allocator address reuse cannot alias distinct Vulkan programs");
		Check(cVulkanProgramCacheIdentity(41, 1) !=
			cVulkanProgramCacheIdentity(41, 2),
			"relinking a Vulkan program invalidates its pipeline cache identity");
		Check(cVulkanProgramCacheIdentity(41, 2) ==
			cVulkanProgramCacheIdentity(41, 2),
			"stable program/link identities retain valid pipeline cache hits");
		Check(VulkanQueryEndNeedsSubmission(7, 7) &&
			!VulkanQueryEndNeedsSubmission(8, 7),
			"a query End is submitted before stale host availability can be trusted");
		Check(VulkanBufferUpdateNeedsRename(19, 19, true) &&
			!VulkanBufferUpdateNeedsRename(18, 19, true) &&
			!VulkanBufferUpdateNeedsRename(19, 19, false),
			"same-recording vertex updates rename live backing while a fence-safe slot reuses it");
		Check(VulkanRenderAreaCoversTarget(0, 0, -1, -1, 1920, 1080),
			"implicit full render areas can fold clears into attachment loadOp");
		Check(VulkanRenderAreaCoversTarget(0, 0, 1920, 1080, 1920, 1080),
			"explicit full render areas can fold clears into attachment loadOp");
		Check(!VulkanRenderAreaCoversTarget(1, 0, 1919, 1080, 1920, 1080) &&
			!VulkanRenderAreaCoversTarget(0, 0, 1280, 720, 1920, 1080),
			"partial render areas retain the immediate clear path");
		Check(VulkanCalculateClearRect(0, 0, -1, -1, 1920, 1080,
			false, 0, 0, 0, 0) == cVulkanRenderRect(0, 0, 1920, 1080),
			"implicit clear rectangles cover the complete render area");
		Check(VulkanCalculateClearRect(0, 0, 1280, 720, 1920, 1080,
			false, 0, 0, 0, 0) == cVulkanRenderRect(0, 0, 1280, 720),
			"logical clears never exceed a partial dynamic render area");
		Check(VulkanCalculateClearRect(100, 50, 1280, 720, 1920, 1080,
			true, 200, 100, 400, 300) == cVulkanRenderRect(200, 100, 400, 300),
			"active scissors restrict attachment clears within the render area");
		Check(VulkanCalculateClearRect(1800, 1000, 400, 300, 1920, 1080,
			false, 0, 0, 0, 0) == cVulkanRenderRect(1800, 1000, 120, 80),
			"clear rectangles are clipped to attachment bounds");
		Check(VulkanCalculateClearRect(-100, -50, 400, 300, 1920, 1080,
			false, 0, 0, 0, 0) == cVulkanRenderRect(0, 0, 300, 250),
			"negative render origins do not extend clear rectangles");
		Check(VulkanCalculateClearRect(0, 0, 1280, 720, 1920, 1080,
			true, -100, -50, 400, 300) == cVulkanRenderRect(0, 0, 300, 250),
			"negative scissor origins do not extend clear rectangles");
		Check(VulkanCalculateClearRect(0, 0, 1280, 720, 1920, 1080,
			true, 1500, 800, 100, 100).IsEmpty(),
			"non-overlapping scissors produce no attachment clear command");

		Check(VulkanShouldRedirectDefaultTarget(1.25f, true),
			"non-neutral gamma redirects a new frame into the sampled source");
		Check(!VulkanShouldRedirectDefaultTarget(1.0f, true) &&
			!VulkanShouldRedirectDefaultTarget(1.25f, false),
			"neutral gamma and unavailable resources do not redirect");
		Check(VulkanShouldRedirectDefaultTarget(1.0f, true, false),
			"surfaces without transfer-source images redirect neutral frames so late gamma toggles remain exact");
		Check(VulkanChooseGammaPresentationPath(true, 1.0f, true, true) ==
			eVulkanGammaPresentationPath_RedirectedSource,
			"a redirected frame still composites once after a live toggle to neutral");
		Check(VulkanChooseGammaPresentationPath(false, 1.25f, true, true) ==
			eVulkanGammaPresentationPath_CopySwapchain,
			"a neutral-start frame preserves live gamma through the one-frame copy fallback");
		Check(VulkanChooseGammaPresentationPath(false, 1.25f, true, false) ==
			eVulkanGammaPresentationPath_None,
			"the fallback never reads a swapchain without transfer-source usage");
		Check(VulkanChooseGammaPresentationPath(false, 1.0f, true, true) ==
			eVulkanGammaPresentationPath_None,
			"neutral frames avoid both the copy and fullscreen composite");
	}

	void TestScreenSpaceEffectScalingAndOrder()
	{
		using namespace hpl;
		Check(NearlyEqual(iRenderer::GetRefractionReferenceWidth(
			cVector2l(1920, 1080)), 1920.0),
			"refraction keeps its authored width at 16:9");
		Check(NearlyEqual(iRenderer::GetRefractionReferenceWidth(
			cVector2l(3360, 1440)), 3360.0),
			"refraction keeps its authored width through 21:9");
		Check(NearlyEqual(iRenderer::GetRefractionReferenceWidth(
			cVector2l(5120, 1440)), 3360.0),
			"32:9 refraction is capped to the 21:9 presentation width");
		Check(NearlyEqual(iRenderer::GetRefractionReferenceWidth(
			cVector2l(7680, 2160)), 5040.0),
			"refraction scaling follows height at exceptional widths");

		tPostEffectMap effectOrder;
		effectOrder.insert(tPostEffectMap::value_type(25, NULL));
		effectOrder.insert(tPostEffectMap::value_type(1000, NULL));
		effectOrder.insert(tPostEffectMap::value_type(100, NULL));
		tPostEffectMap::const_iterator it = effectOrder.begin();
		Check(it != effectOrder.end() && it->first == 1000,
			"the world projection priority executes before screen-space effects");
		if(it != effectOrder.end()) ++it;
		Check(it != effectOrder.end() && it->first == 100,
			"post effects retain descending priority order");
	}

	void TestImageTrailFrameRateIndependence()
	{
		using namespace hpl;
		const float fAmount = 2.0f;
		const float fAlpha60 = PostEffectImageTrailSourceAlpha(
			fAmount, 1.0f / 60.0f);
		const float fAlpha120 = PostEffectImageTrailSourceAlpha(
			fAmount, 1.0f / 120.0f);
		const float fAlpha240 = PostEffectImageTrailSourceAlpha(
			fAmount, 1.0f / 240.0f);
		const double fRetention60 = std::pow(1.0 - fAlpha60, 60.0);
		const double fRetention120 = std::pow(1.0 - fAlpha120, 120.0);
		const double fRetention240 = std::pow(1.0 - fAlpha240, 240.0);

		Check(NearlyEqual(fAlpha60, std::exp(-1.8f), 0.000001),
			"image trail exactly retains its authored 60 Hz source weight");
		Check(NearlyEqual(fRetention60, fRetention120, 0.000001) &&
			NearlyEqual(fRetention60, fRetention240, 0.000001),
			"image-trail history decay is independent of render refresh rate");
		Check(fAlpha240 > 0.04f && fAlpha240 < 0.05f,
			"240 Hz image trail keeps incorporating the current frame");
		Check(PostEffectImageTrailSourceAlpha(0.0f, 1.0f / 240.0f) == 1.0f,
			"zero image-trail amount always presents the current frame");
		Check(PostEffectImageTrailSourceAlpha(fAmount, 0.0f) == 0.0f,
			"zero elapsed time does not advance temporal history");
	}

}

int main()
{
	TestRepresentativePair();
	TestFragmentClipFallback();
	TestSelectiveVertexInputs();
	TestFixedFunctionInputMask();
	TestUnionInterfacesAndMrtOnly();
	TestLegacyFloatSuffixAndSamplerAssignment();
	TestNoColorFragmentVariant();
	TestUltrawideProjectionPair();
	TestUltrawideProjectionMath();
	TestUltrawideFOVCompensation();
	TestDiagnostics();
	TestVulkanRenderTargetPolicy();
	TestScreenSpaceEffectScalingAndOrder();
	TestImageTrailFrameRateIndependence();

	if(gFailures != 0)
	{
		std::cerr << gFailures << " VulkanShaderTranslator test(s) failed\n";
		return EXIT_FAILURE;
	}
	std::cout << "VulkanShaderTranslator tests passed\n";
	return EXIT_SUCCESS;
}
