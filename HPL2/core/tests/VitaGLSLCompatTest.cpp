/*
 * Focused regression tests for the Vita GLSL 1.20 compatibility normalizer.
 */

#include "impl/VitaGLSLCompat.h"

#include <cstdlib>
#include <iostream>
#include <string>

namespace
{
	int gFailures = 0;

	void Check(bool abCondition, const std::string& asMessage)
	{
		if(abCondition) return;
		std::cerr << "FAIL: " << asMessage << "\n";
		++gFailures;
	}

	void TestExplicitVitaShaderIsUnchanged()
	{
		const std::string source =
			"#version 120\n"
			"attribute vec4 aPosition;\n"
			"uniform mat4 gl_ModelViewProjectionMatrix;\n"
			"void main() { gl_Position = gl_ModelViewProjectionMatrix * aPosition; }\n";
		const hpl::cVitaGLSLCompatResult result =
			hpl::NormalizeVitaGLSLSource(source, true);
		Check(!result.mbChanged, "explicit Vita shader is not rewritten");
		Check(result.mlFlags == 0, "explicit Vita shader needs no legacy ABI flags");
		Check(result.msSource == source, "explicit Vita shader remains byte-identical");
	}

	void TestDepthOnlyVertexShader()
	{
		const std::string source =
			"////////////////////////////////////////////////////////\r\n"
			"#version 120\r\n"
			"\r\n"
			"void main()\r\n"
			"{\r\n"
			"    gl_Position = ftransform();\r\n"
			"}\r\n";
		const hpl::cVitaGLSLCompatResult result =
			hpl::NormalizeVitaGLSLSource(source, true);
		Check(result.mbChanged, "ftransform vertex shader is normalized");
		Check(result.mlFlags == hpl::eVitaGLSLCompatFlag_Position,
			"ftransform requires only the position ABI");
		Check(result.msSource.find("attribute vec4 aPosition;") !=
			std::string::npos, "position attribute is declared");
		Check(result.msSource.find(
			"(gl_ModelViewProjectionMatrix * aPosition)") != std::string::npos,
			"ftransform is expanded without a legacy builtin");
		Check(result.msSource.find("#line 4") != std::string::npos,
			"retail shader line number is restored after injected declarations");
		Check(result.msSource.find("ftransform") == std::string::npos,
			"executable ftransform token is gone");
	}

	void TestRepresentativeLegacyPair()
	{
		const std::string vertex =
			"#version 120\n"
			"#extension GL_ARB_draw_buffers : enable\n"
			"// gl_Vertex gl_Normal gl_TexCoord[0] stay documentation.\n"
			"varying vec3 gvNormal;\n"
			"varying vec4 gvColor;\n"
			"void main() {\n"
			"  gl_Position = gl_ModelViewProjectionMatrix * gl_Vertex;\n"
			"  gvNormal = gl_NormalMatrix * gl_Normal;\n"
			"  gvColor = gl_Color;\n"
			"  gl_TexCoord [ 0 ] = gl_MultiTexCoord0;\n"
			"  gl_TexCoord[1] = gl_MultiTexCoord1;\n"
			"}\n";
		const std::string fragment =
			"#version 120\n"
			"uniform sampler2D image;\n"
			"void main() {\n"
			"  gl_FragColor = texture2D(image, gl_TexCoord[0].xy) +\n"
			"    vec4(gl_TexCoord[1].xy, 0.0, 0.0);\n"
			"}\n";

		const hpl::cVitaGLSLCompatResult normalizedVertex =
			hpl::NormalizeVitaGLSLSource(vertex, true);
		const hpl::cVitaGLSLCompatResult normalizedFragment =
			hpl::NormalizeVitaGLSLSource(fragment, false);

		const unsigned int expectedVertex =
			hpl::eVitaGLSLCompatFlag_Position |
			hpl::eVitaGLSLCompatFlag_Normal |
			hpl::eVitaGLSLCompatFlag_Color |
			hpl::eVitaGLSLCompatFlag_Texture0 |
			hpl::eVitaGLSLCompatFlag_Tangent |
			hpl::eVitaGLSLCompatFlag_TexCoord0 |
			hpl::eVitaGLSLCompatFlag_TexCoord1;
		Check(normalizedVertex.mlFlags == expectedVertex,
			"vertex legacy inputs map to the complete explicit Vita ABI");
		Check(normalizedFragment.mlFlags ==
			(hpl::eVitaGLSLCompatFlag_TexCoord0 |
			 hpl::eVitaGLSLCompatFlag_TexCoord1),
			"fragment requires the same two explicit varyings");
		Check(normalizedVertex.msSource.find("attribute vec3 aNormal;") !=
			std::string::npos, "normal attribute uses its three-component ABI");
		Check(normalizedVertex.msSource.find("attribute vec4 aTangent;") !=
			std::string::npos, "MultiTexCoord1 maps to the tangent ABI slot");
		Check(normalizedVertex.msSource.find("hplVitaTexCoord0") !=
			std::string::npos && normalizedFragment.msSource.find(
			"hplVitaTexCoord0") != std::string::npos,
			"vertex and fragment use a matching texcoord-zero varying");
		Check(normalizedVertex.msSource.find("hplVitaTexCoord1") !=
			std::string::npos && normalizedFragment.msSource.find(
			"hplVitaTexCoord1") != std::string::npos,
			"vertex and fragment use a matching texcoord-one varying");
		Check(normalizedVertex.msSource.find("gl_NormalMatrix") !=
			std::string::npos, "matrix builtin is retained for vitaGL's supported binding");
		Check(normalizedVertex.msSource.find(
			"// gl_Vertex gl_Normal gl_TexCoord[0] stay documentation.") !=
			std::string::npos, "legacy names inside comments are not rewritten");
		Check(normalizedVertex.msSource.find("#extension") <
			normalizedVertex.msSource.find("attribute vec4 aPosition;"),
			"compatibility declarations follow leading GLSL directives");
	}

	void TestOnlySupportedIndicesAndTokensChange()
	{
		const std::string source =
			"#version 120\n"
			"// ftransform() and gl_Vertex are comments.\n"
			"const char *debug = \"gl_TexCoord[0]\";\n"
			"void main() { gl_TexCoord[2] = vec4(0.0); }\n";
		const hpl::cVitaGLSLCompatResult result =
			hpl::NormalizeVitaGLSLSource(source, true);
		Check(!result.mbChanged,
			"comment, string, and unsupported texcoord index do not trigger rewriting");
		Check(result.msSource == source,
			"non-executable and out-of-scope legacy tokens remain byte-identical");
	}

	void TestRectangleSamplerRemainsExplicitlyUnsupported()
	{
		const std::string source =
			"#version 120\n"
			"uniform sampler2DRect diffuseMap;\n"
			"void main() {\n"
			"  gl_FragColor = texture2DRect(diffuseMap, gl_TexCoord[0].xy);\n"
			"}\n";
		const hpl::cVitaGLSLCompatResult result =
			hpl::NormalizeVitaGLSLSource(source, false);
		Check(result.mbChanged,
			"rectangle shader's legacy texcoord is still normalized");
		Check(result.msSource.find("hplVitaTexCoord0") != std::string::npos,
			"rectangle shader receives the explicit texcoord varying");
		Check(result.msSource.find("sampler2DRect") != std::string::npos &&
			result.msSource.find("texture2DRect") != std::string::npos,
			"rectangle sampling is deliberately left for a higher-level fallback");
	}

	void TestNormalizationIsIdempotent()
	{
		const std::string source =
			"#version 120\n"
			"void main() { gl_Position = ftransform(); }\n";
		const hpl::cVitaGLSLCompatResult first =
			hpl::NormalizeVitaGLSLSource(source, true);
		const hpl::cVitaGLSLCompatResult second =
			hpl::NormalizeVitaGLSLSource(first.msSource, true);
		Check(first.mbChanged, "first normalization changes legacy source");
		Check(!second.mbChanged, "second normalization has no work");
		Check(second.msSource == first.msSource,
			"normalization is byte-stable after the first pass");
	}
}

int main()
{
	TestExplicitVitaShaderIsUnchanged();
	TestDepthOnlyVertexShader();
	TestRepresentativeLegacyPair();
	TestOnlySupportedIndicesAndTokensChange();
	TestRectangleSamplerRemainsExplicitlyUnsupported();
	TestNormalizationIsIdempotent();

	if(gFailures != 0)
	{
		std::cerr << gFailures << " Vita GLSL compatibility test(s) failed\n";
		return EXIT_FAILURE;
	}
	std::cout << "Vita GLSL compatibility tests passed\n";
	return EXIT_SUCCESS;
}
