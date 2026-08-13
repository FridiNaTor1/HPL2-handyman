/*
 * Vulkan shader translator and ultrawide projection regression test.
 *
 * Built by the VulkanShaderTranslatorTest CMake target.
 */

#include "impl/VulkanShaderTranslator.h"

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
			"  float target = abs(outputX);\n"
			"  float thetaMax = atan(afTangentHalfHorizontal);\n"
			"  float paniniEdge = (afDistance + 1.0) * sin(thetaMax) / "
				"(afDistance + cos(thetaMax));\n"
			"  float radius = target;\n"
			"  for(int i = 0; i < 5; ++i) {\n"
			"    float theta = atan(afTangentHalfHorizontal * radius);\n"
			"    float cosTheta = cos(theta);\n"
			"    float sinTheta = sin(theta);\n"
			"    float denominator = afDistance + cosTheta;\n"
			"    float panini = (afDistance + 1.0) * sinTheta / "
				"denominator / paniniEdge;\n"
			"    float paniniThetaDerivative = (afDistance + 1.0) * "
				"(1.0 + afDistance * cosTheta) / "
				"(denominator * denominator) / paniniEdge;\n"
			"    float thetaRadiusDerivative = afTangentHalfHorizontal / "
				"(1.0 + afTangentHalfHorizontal * afTangentHalfHorizontal * "
				"radius * radius);\n"
			"    float value = radius + radius * radius * (panini - radius);\n"
			"    float derivative = 1.0 + 2.0 * radius * "
				"(panini - radius) + radius * radius * "
				"(paniniThetaDerivative * thetaRadiusDerivative - 1.0);\n"
			"    radius = clamp(radius - (value - target) / "
				"max(derivative, 0.5), 0.0, 1.0);\n"
			"  }\n"
			"  float sourceX = outputX < 0.0 ? -radius : radius;\n"
			"  uv.x = (sourceX * 0.5 + 0.5) * avTextureSize.x;\n"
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
		Check(fragment.find("uv.y =") == std::string::npos,
			"ultrawide projection leaves vertical texture coordinates unchanged");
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
		const double fPanini = PaniniNormalized(afRadius,
			afTangentHalfHorizontal, afDistance);
		return afRadius + afRadius * afRadius * (fPanini - afRadius);
	}

	double UltrawideForwardDerivative(double afRadius,
		double afTangentHalfHorizontal, double afDistance)
	{
		const double fPanini = PaniniNormalized(afRadius,
			afTangentHalfHorizontal, afDistance);
		const double fPaniniDerivative = PaniniNormalizedDerivative(afRadius,
			afTangentHalfHorizontal, afDistance);
		return 1.0 + 2.0 * afRadius * (fPanini - afRadius) +
			afRadius * afRadius * (fPaniniDerivative - 1.0);
	}

	double UltrawideDistanceForTest(double afPhysicalAspect,
		double afTangentHalfHorizontal)
	{
		const double fStartAspect = 21.0 / 9.0;
		const double fFullAspect = 32.0 / 9.0;
		if(afPhysicalAspect <= fStartAspect || afTangentHalfHorizontal <= 0.0)
			return 0.0;
		double fT = Clamp((afPhysicalAspect - fStartAspect) /
			(fFullAspect - fStartAspect), 0.0, 1.0);
		fT = fT * fT * (3.0 - 2.0 * fT);
		double fDistance = 0.1 * fT;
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

	double UltrawideInverseRadius(double afTarget,
		double afTangentHalfHorizontal, double afDistance)
	{
		double fRadius = Clamp(afTarget, 0.0, 1.0);
		for(int i = 0; i < 5; ++i)
		{
			const double fValue = UltrawideForwardRadius(fRadius,
				afTangentHalfHorizontal, afDistance);
			const double fDerivative = UltrawideForwardDerivative(fRadius,
				afTangentHalfHorizontal, afDistance);
			fRadius = Clamp(fRadius - (fValue - afTarget) /
				(fDerivative < 0.5 ? 0.5 : fDerivative), 0.0, 1.0);
		}
		return fRadius;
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
				fTangentHalfHorizontal);
			double fMinimumDerivative = 1000.0;
			double fMaximumDerivative = -1000.0;
			double fPrevious = -1.0;
			for(int i = 0; i <= 20000; ++i)
			{
				const double fRadius = (double)i / 20000.0;
				const double fOutput = UltrawideForwardRadius(fRadius,
					fTangentHalfHorizontal, fDistance);
				const double fDerivative = UltrawideForwardDerivative(fRadius,
					fTangentHalfHorizontal, fDistance);
				if(fDerivative < fMinimumDerivative)
					fMinimumDerivative = fDerivative;
				if(fDerivative > fMaximumDerivative)
					fMaximumDerivative = fDerivative;
				Check(fOutput + 0.0000001 >= fPrevious,
					"ultrawide forward mapping is globally monotonic");
				fPrevious = fOutput;
			}

			Check(NearlyEqual(UltrawideForwardRadius(0.0,
				fTangentHalfHorizontal, fDistance), 0.0),
				"ultrawide mapping fixes the center ray");
			Check(NearlyEqual(UltrawideForwardDerivative(0.0,
				fTangentHalfHorizontal, fDistance), 1.0),
				"ultrawide mapping preserves exact center scale");
			Check(NearlyEqual(UltrawideForwardRadius(1.0,
				fTangentHalfHorizontal, fDistance), 1.0),
				"ultrawide mapping fixes the image edge");
			Check(fMinimumDerivative >= 0.6498,
				"ultrawide mapping respects the minimum-scale cap");
			Check(fMaximumDerivative <= 1.1001,
				"ultrawide mapping avoids a mid-field scale hump");

			for(int i = 0; i <= 100; ++i)
			{
				const double fTarget = (double)i / 100.0;
				const double fSource = UltrawideInverseRadius(fTarget,
					fTangentHalfHorizontal, fDistance);
				Check(fSource >= 0.0 && fSource <= 1.0,
					"ultrawide inverse stays inside the source image");
				Check(NearlyEqual(UltrawideForwardRadius(fSource,
					fTangentHalfHorizontal, fDistance), fTarget, 0.00001),
					"five Newton iterations accurately invert the mapping");
			}
		}

		Check(NearlyEqual(UltrawideDistanceForTest(21.0 / 9.0,
			(21.0 / 9.0) * fTangentHalfVertical), 0.0),
			"ultrawide projection remains disabled through 21:9");
		Check(NearlyEqual(UltrawideDistanceForTest(32.0 / 9.0,
			(32.0 / 9.0) * fTangentHalfVertical), 0.1),
			"ultrawide projection reaches d=0.1 at 32:9");
		Check(UltrawideDistanceForTest(12.0,
			12.0 * fTangentHalfVertical) < 0.1,
			"exceptionally wide projections taper d to preserve edge scale");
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

}

int main()
{
	TestRepresentativePair();
	TestSelectiveVertexInputs();
	TestFixedFunctionInputMask();
	TestUnionInterfacesAndMrtOnly();
	TestLegacyFloatSuffixAndSamplerAssignment();
	TestNoColorFragmentVariant();
	TestUltrawideProjectionPair();
	TestUltrawideProjectionMath();
	TestDiagnostics();

	if(gFailures != 0)
	{
		std::cerr << gFailures << " VulkanShaderTranslator test(s) failed\n";
		return EXIT_FAILURE;
	}
	std::cout << "VulkanShaderTranslator tests passed\n";
	return EXIT_SUCCESS;
}
