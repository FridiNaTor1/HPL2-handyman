/*
 * Copyright © 2026 HPL2-handyman contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The Cg compatibility prefix is adapted from vitaGL
 * (Rinnegatamante/vitaGL commit 3dddc43eff782a7ae7cc4b26498aba58fcf875c2)
 * and includes this project's extension-free compatibility changes. The
 * shader tails are generated translations of the GPL-licensed forward
	 * shader bodies in RendererVitaForward.cpp. The first six programs derive
	 * from a local capture-manifest v2, with explicit Cg sampler semantics added
	 * where the GXM contract reserves non-dense texture units. The bounded static
	 * spotlight-gobo permutation derives from the shadow receiver body and adds
	 * one compile-time feature define. The skybox and renderer-owned scene post
	 * programs are small, directly authored Cg. The catalog contains no compiled
	 * GXP data.
 */

#include "impl/VitaGxmForwardShaderSources.h"

#include <cstring>
#include <string>

namespace hpl
{
	namespace
	{
		static const char gVertexStageLeader[] =
			"#define VGL_IS_VERTEX_SHADER\n";
		static const char gFragmentStageLeader[] =
			"varying in float4 gl_FragCoord : WPOS;\n";
		static const char gStaticGoboFragmentStageLeader[] =
			"varying in float4 gl_FragCoord : WPOS;\n"
			"#define HPL_VITA_FORWARD_STATIC_GOBO 1\n";

		/* Shared, exact vitaGL GLSL-to-Cg compatibility preamble. */
		static const char gCompatibilityPrefix[] =
R"HPLCG(#define GL_ES 1
#define VITAGL
// HPL2 extension-free build: GL_FIXED attributes are rejected at the API boundary.
inline float4x4 vglMul(float4x4 M1, float4x4 M2) { return mul(M2, M1); }
inline float3x3 vglMul(float3x3 M1, float3x3 M2) { return mul(M2, M1); }
inline float2x2 vglMul(float2x2 M1, float2x2 M2) { return mul(M2, M1); }
inline float4x4 vglMul(float4x4 M, float v) { return v * M; }
inline float3x3 vglMul(float3x3 M, float v) { return v * M; }
inline float2x2 vglMul(float2x2 M, float v) { return v * M; }
inline float4x4 vglMul(float v, float4x4 M) { return M * v; }
inline float3x3 vglMul(float v, float3x3 M) { return M * v; }
inline float2x2 vglMul(float v, float2x2 M) { return M * v; }
inline float4 vglMul(float4x4 M, float4 v) { return mul(v, M); }
inline float3 vglMul(float3x3 M, float3 v) { return mul(v, M); }
inline float2 vglMul(float2x2 M, float2 v) { return mul(v, M); }
inline float4 vglMul(float4 v, float4x4 M) { return mul(M, v); }
inline float3 vglMul(float3 v, float3x3 M) { return mul(M, v); }
inline float2 vglMul(float2 v, float2x2 M) { return mul(M, v); }
inline float4 vglMul(float v1, float4 v2) { return v1 * v2; }
inline float3 vglMul(float v1, float3 v2) { return v1 * v2; }
inline float2 vglMul(float v1, float2 v2) { return v1 * v2; }
inline float vglMul(float v1, float v2) { return v1 * v2; }
inline float4 vglMul(float4 v1, float4 v2) { return v1 * v2; }
inline float3 vglMul(float3 v1, float3 v2) { return v1 * v2; }
inline float2 vglMul(float2 v1, float2 v2) { return v1 * v2; }
inline float4 vglMul(float4 v1, float v2) { return v1 * v2; }
inline float3 vglMul(float3 v1, float v2) { return v1 * v2; }
inline float2 vglMul(float2 v1, float v2) { return v1 * v2; }
inline int4 vglMul(int4 v1, int4 v2) { return v1 * v2; }
inline int3 vglMul(int3 v1, int3 v2) { return v1 * v2; }
inline int2 vglMul(int2 v1, int2 v2) { return v1 * v2; }
inline int4 vglMul(int v1, int4 v2) { return v1 * v2; }
inline int3 vglMul(int v1, int3 v2) { return v1 * v2; }
inline int2 vglMul(int v1, int2 v2) { return v1 * v2; }
inline int vglMul(int v1, int v2) { return v1 * v2; }
inline int4 vglMul(int4 v1, int v2) { return v1 * v2; }
inline int3 vglMul(int3 v1, int v2) { return v1 * v2; }
inline int2 vglMul(int2 v1, int v2) { return v1 * v2; }
inline int greaterThanEqual(int a, int b) { return (a >= b ? 1 : 0); }
inline int2 greaterThanEqual(int2 a, int2 b) { return int2(a.x >= b.x ? 1 : 0, a.y >= b.y ? 1 : 0); }
inline int3 greaterThanEqual(int3 a, int3 b) { return int3(a.x >= b.x ? 1 : 0, a.y >= b.y ? 1 : 0, a.z >= b.z ? 1 : 0); }
inline int4 greaterThanEqual(int4 a, int4 b) { return int4(a.x >= b.x ? 1 : 0, a.y >= b.y ? 1 : 0, a.z >= b.z ? 1 : 0, a.w >= b.w ? 1 : 0); }
inline int greaterThanEqual(float a, float b) { return (a >= b ? 1 : 0); }
inline int2 greaterThanEqual(float2 a, float2 b) { return int2(a.x >= b.x ? 1 : 0, a.y >= b.y ? 1 : 0); }
inline int3 greaterThanEqual(float3 a, float3 b) { return int3(a.x >= b.x ? 1 : 0, a.y >= b.y ? 1 : 0, a.z >= b.z ? 1 : 0); }
inline int4 greaterThanEqual(float4 a, float4 b) { return int4(a.x >= b.x ? 1 : 0, a.y >= b.y ? 1 : 0, a.z >= b.z ? 1 : 0, a.w >= b.w ? 1 : 0); }
inline int greaterThan(int a, int b) { return (a >= b ? 1 : 0); }
inline int2 greaterThan(int2 a, int2 b) { return int2(a.x > b.x ? 1 : 0, a.y > b.y ? 1 : 0); }
inline int3 greaterThan(int3 a, int3 b) { return int3(a.x > b.x ? 1 : 0, a.y > b.y ? 1 : 0, a.z > b.z ? 1 : 0); }
inline int4 greaterThan(int4 a, int4 b) { return int4(a.x > b.x ? 1 : 0, a.y > b.y ? 1 : 0, a.z > b.z ? 1 : 0, a.w > b.w ? 1 : 0); }
inline int greaterThan(float a, float b) { return (a > b ? 1 : 0); }
inline int2 greaterThan(float2 a, float2 b) { return int2(a.x > b.x ? 1 : 0, a.y > b.y ? 1 : 0); }
inline int3 greaterThan(float3 a, float3 b) { return int3(a.x > b.x ? 1 : 0, a.y > b.y ? 1 : 0, a.z > b.z ? 1 : 0); }
inline int4 greaterThan(float4 a, float4 b) { return int4(a.x > b.x ? 1 : 0, a.y > b.y ? 1 : 0, a.z > b.z ? 1 : 0, a.w > b.w ? 1 : 0); }
#define lessThan(x, y) greaterThanEqual(y, x)
#define lessThanEqual(x, y) greaterThan(y, x)
inline int equal(int a, int b) { return (a == b ? 1 : 0); }
inline int2 equal(int2 a, int2 b) { return int2(a.x == b.x ? 1 : 0, a.y == b.y ? 1 : 0); }
inline int3 equal(int3 a, int3 b) { return int3(a.x == b.x ? 1 : 0, a.y == b.y ? 1 : 0, a.z == b.z ? 1 : 0); }
inline int4 equal(int4 a, int4 b) { return int4(a.x == b.x ? 1 : 0, a.y == b.y ? 1 : 0, a.z == b.z ? 1 : 0, a.w == b.w ? 1 : 0); }
inline int equal(float a, float b) { return (a == b ? 1 : 0); }
inline int2 equal(float2 a, float2 b) { return int2(a.x == b.x ? 1 : 0, a.y == b.y ? 1 : 0); }
inline int3 equal(float3 a, float3 b) { return int3(a.x == b.x ? 1 : 0, a.y == b.y ? 1 : 0, a.z == b.z ? 1 : 0); }
inline int4 equal(float4 a, float4 b) { return int4(a.x == b.x ? 1 : 0, a.y == b.y ? 1 : 0, a.z == b.z ? 1 : 0, a.w == b.w ? 1 : 0); }
inline int notEqual(int a, int b) { return (a != b ? 1 : 0); }
inline int2 notEqual(int2 a, int2 b) { return int2(a.x != b.x ? 1 : 0, a.y != b.y ? 1 : 0); }
inline int3 notEqual(int3 a, int3 b) { return int3(a.x != b.x ? 1 : 0, a.y != b.y ? 1 : 0, a.z != b.z ? 1 : 0); }
inline int4 notEqual(int4 a, int4 b) { return int4(a.x != b.x ? 1 : 0, a.y != b.y ? 1 : 0, a.z != b.z ? 1 : 0, a.w != b.w ? 1 : 0); }
inline int notEqual(float a, float b) { return (a != b ? 1 : 0); }
inline int2 notEqual(float2 a, float2 b) { return int2(a.x != b.x ? 1 : 0, a.y != b.y ? 1 : 0); }
inline int3 notEqual(float3 a, float3 b) { return int3(a.x != b.x ? 1 : 0, a.y != b.y ? 1 : 0, a.z != b.z ? 1 : 0); }
inline int4 notEqual(float4 a, float4 b) { return int4(a.x != b.x ? 1 : 0, a.y != b.y ? 1 : 0, a.z != b.z ? 1 : 0, a.w != b.w ? 1 : 0); }
inline float4 texture2DProj(sampler2D s, float3 c) { return tex2Dproj(s, c); }
inline float4 texture2DProj(sampler2D s, float4 c) { return tex2Dproj(s, c.xyw); }
inline float4 texture2DProj(sampler2D s, float4 c, float b) { return tex2Dbias(s, float4(c.xy / c.w, 1, b)); }
inline float4 texture2DProj(sampler2D s, float3 c, float b) { return tex2Dbias(s, float4(c.xy / c.z, 1, b)); }
#define inversesqrt rsqrt
#define samplerCube samplerCUBE
inline float4 glslTexture2D(sampler2D x, float2 s) { return tex2D(x,s); }
inline float4 glslTexture2D(sampler2D x, float3 s) { return tex2D(x,s); }
inline float4 glslTexture2D(sampler2D x, float2 s, float b) { return tex2Dbias(x,float4(s,1,b)); }
inline float4 textureCube(samplerCUBE x, float3 s) { return texCUBE(x,s); }
inline float4 textureCube(samplerCUBE x, float4 s) { return texCUBE(x,s); }
inline float4 textureCube(samplerCUBE x, float3 s, float b) { return texCUBEbias(x,float4(s,b)); }
inline float4 texture2DLod(sampler2D x, float2 coord, float lod) { return tex2Dlod(x, float4(coord, 0.0f, lod)); }
#define dFdx(a) ddx(a)
#define dFdy(a) ddy(a)
#define s x
#define t y
#define st xy
#define ts yx
#define ss xx
#define tt yy
#define texture2D glslTexture2D
#define lowp
#define mediump
#define highp
#define vec2 float2
#define vec3 float3
#define vec4 float4
#define mix(a,b,c) lerp(a,b,c)
inline float vgl_atan(float x, float y) { return atan2(x, y); }
inline float2 vgl_atan(float2 x, float2 y) { return atan2(x, y); }
inline float3 vgl_atan(float3 x, float3 y) { return atan2(x, y); }
inline float4 vgl_atan(float4 x, float4 y) { return atan2(x, y); }
inline float vgl_atan(float x) { return atan(x); }
inline float2 vgl_atan(float2 x) { return atan(x); }
inline float3 vgl_atan(float3 x) { return atan(x); }
inline float4 vgl_atan(float4 x) { return atan(x); }
#define atan vgl_atan
#define ivec2 int2
#define ivec3 int3
#define ivec4 int4
#define bvec2 bool2
#define bvec3 bool3
#define bvec4 bool4
#define fract(x) frac(x)
#define mod(x,y) fmod(x,y)
#define mat2 float2x2
#define mat3 float3x3
#define mat4 float4x4
#define matrix _matrix
#define Matrix _Matrix
#define sampler _sampler
#define vgl varying
#define POUT(x, y) \
	varying out x : CLP##y
#define FOUT(x, y) \
	varying out x : FOGC
#define COUT(x, y) \
	varying out x : COLOR##y
#define VOUT(x, y) \
	varying out x : TEXCOORD##y
#define FIN(x, y) \
	varying in x : FOGC
#define CIN(x, y) \
	varying in x : COLOR##y
#define VIN(x, y) \
	varying in x : TEXCOORD##y
#ifdef VGL_IS_VERTEX_SHADER
varying out float4 gl_Position : POSITION;
#else
varying out float4 gl_FragColor : COLOR;
#endif
)HPLCG";

		static const char gSolidVertexTail[] =
R"HPLCG(#define VGL_HAS_MVP
#define VGL_HAS_MV
#define VGL_HAS_NM
#ifdef VGL_HAS_MVP
uniform float4x4 gl_ModelViewProjectionMatrix;
#endif
#ifdef VGL_HAS_MV
uniform float4x4 gl_ModelViewMatrix;
#endif
#ifdef VGL_HAS_NM
uniform float3x3 gl_NormalMatrix;
#endif
vgl in    vec4 aPosition;
vgl in    vec3 aNormal;
vgl in    vec4 aColor;
vgl in    vec3 aTexCoord0;
vgl in    vec4 aTangent;
VOUT(vec2 vUv,0);
VOUT(vec3 vViewPosition,1);
VOUT(vec3 vViewNormal,2);
VOUT(vec3 vViewTangent,3);
VOUT(vec3 vViewBinormal,4);
VOUT(vec4 vVertexColor,5);
uniform mat4 uUvMatrix;
void main()
{
vec4 viewPosition= vglMul(gl_ModelViewMatrix,aPosition);
vec3 normal=normalize( vglMul(gl_NormalMatrix,aNormal));
vec3 tangent=normalize( vglMul(gl_NormalMatrix,aTangent.xyz));
vec3 binormal=normalize( vglMul(cross(normal,tangent),aTangent.w));
gl_Position= vglMul(gl_ModelViewProjectionMatrix,aPosition);
vUv=( vglMul(uUvMatrix,vec4(aTexCoord0,1.0))).xy;
vViewPosition=viewPosition.xyz;
vViewNormal=normal;
vViewTangent=tangent;
vViewBinormal=binormal;
vVertexColor=aColor;
}
)HPLCG";

		static const char gSolidFragmentTail[] =
R"HPLCG(#ifdef VGL_HAS_MVP
uniform float4x4 gl_ModelViewProjectionMatrix;
#endif
#ifdef VGL_HAS_MV
uniform float4x4 gl_ModelViewMatrix;
#endif
#ifdef VGL_HAS_NM
uniform float3x3 gl_NormalMatrix;
#endif
VIN(vec2 vUv, 0);
VIN(vec3 vViewPosition, 1);
VIN(vec3 vViewNormal, 2);
VIN(vec3 vViewTangent, 3);
VIN(vec3 vViewBinormal, 4);
VIN(vec4 vVertexColor, 5);
uniform sampler2D uDiffuseMap;
uniform sampler2D uNormalMap;
uniform sampler2D uSpecularMap;
uniform sampler2D uAuxMap;
uniform float uHasDiffuse;
uniform float uHasNormal;
uniform float uHasSpecular;
uniform float uAuxMode;
uniform float uIlluminationAmount;
uniform float uCoverage;
uniform float uEmissionOnly;
uniform vec3 uBoxAmbient;
uniform vec4 uLightPositionRadius0;
uniform vec4 uLightPositionRadius1;
uniform vec4 uLightPositionRadius2;
uniform vec4 uLightPositionRadius3;
uniform vec4 uLightColor0;
uniform vec4 uLightColor1;
uniform vec4 uLightColor2;
uniform vec4 uLightColor3;
uniform vec4 uLightDirectionCone0;
uniform vec4 uLightDirectionCone1;
uniform vec4 uLightDirectionCone2;
uniform vec4 uLightDirectionCone3;
uniform vec4 uLightFalloffModes;
uniform float uActiveLightCount;
uniform float uFogEnabled;
uniform vec2 uFogStartLength;
uniform vec4 uFogColor;
uniform float uFogFalloff;
uniform float uInverseGamma;
float EvaluateFalloff(float coordinate,float mode)
{
float start=0.0549019608;
float end=1.0039215686;
float scale=1.0;
if(mode>1.5)
{
start=0.9607843137;
end=0.9921568627;
scale=0.9882352941;
}
else if(mode>0.5)
{
start=0.7568627451;
end=0.9921568627;
}
float position=clamp((coordinate-start)/(end-start),0.0,1.0);
float envelope=1.0-position+ vglMul( vglMul( vglMul(0.5,position),
(1.0-position)),(1.0- vglMul(2.0,position)));
return  vglMul(scale,envelope);
}
vec3 EvaluateLight(vec4 positionRadius,vec4 lightColor,
vec4 directionCone,float packedFalloffMode,vec3 normal,vec3 eyeDirection,
vec3 diffuseColor,float specularAmount,float specularPower)
{
vec3 delta=positionRadius.xyz-vViewPosition;
float distanceToLight=length(delta);
vec3 lightDirection=delta/max(distanceToLight,0.0001);
vec3 scaledDelta= vglMul(delta,positionRadius.w);
float spotMode=floor(packedFalloffMode/3.0);
float radialMode=packedFalloffMode- vglMul(spotMode,3.0);
float attenuation=EvaluateFalloff(dot(scaledDelta,scaledDelta),radialMode);
if(directionCone.w>=0.0)
{
float coneLength=max(1.0-directionCone.w,0.0001);
float cone=clamp((dot(lightDirection,
normalize(directionCone.xyz))-directionCone.w)/coneLength,
0.0,1.0);
attenuation*=EvaluateFalloff(1.0-cone,spotMode);
}
vec3 lightingNormal=directionCone.w<-1.5
?normalize(vViewNormal):normal;
float diffuseAmount=max(dot(lightingNormal,lightDirection),0.0);
vec3 result= vglMul( vglMul( vglMul(diffuseColor,lightColor.rgb),diffuseAmount),attenuation);
if(specularAmount>0.0&&lightColor.a>0.0&&diffuseAmount>0.0)
{
vec3 halfDirection=normalize(lightDirection+eyeDirection);
float highlight=pow(max(dot(lightingNormal,halfDirection),0.0),
specularPower);
result+= vglMul( vglMul( vglMul( vglMul(lightColor.rgb,lightColor.a),specularAmount),
highlight),attenuation);
}
return result;
}
float FogAmount()
{
if(uFogEnabled<0.5)return 0.0;
float linearFog=clamp((-vViewPosition.z-uFogStartLength.x)/
max(uFogStartLength.y,0.0001),0.0,1.0);
return  vglMul(pow(linearFog,max(uFogFalloff,0.0001)),uFogColor.a);
}
void main()
{
vec4 diffuseSample=uHasDiffuse>0.5
?texture2D(uDiffuseMap,vUv):vec4(1.0);
diffuseSample*=vVertexColor;
if(uAuxMode>0.5&&uAuxMode<1.5&&
texture2D(uAuxMap,vUv).a<0.5)
discard;
if(uCoverage<0.999)
{
float dither=fract( vglMul(gl_FragCoord.x,0.754877666)+ vglMul(
gl_FragCoord.y,0.569840296));
if(dither>uCoverage)discard;
}
vec3 emission=vec3(0.0);
if(uAuxMode>1.5)
emission= vglMul(texture2D(uAuxMap,vUv).rgb,uIlluminationAmount);
float fog=FogAmount();
if(uEmissionOnly>0.5)
{
gl_FragColor=vec4( vglMul(emission,(1.0-fog)),1.0);
return;
}
vec3 normal=normalize(vViewNormal);
if(uHasNormal>0.5)
{
vec3 tangentNormal= vglMul(texture2D(uNormalMap,vUv).xyz,2.0)-1.0;
normal=normalize( vglMul(tangentNormal.x,vViewTangent)+ vglMul(
tangentNormal.y,vViewBinormal)+ vglMul(
tangentNormal.z,vViewNormal));
}
float specularAmount=0.0;
float specularPower=1.0;
if(uHasSpecular>0.5)
{
vec2 specular=texture2D(uSpecularMap,vUv).rg;
specularAmount=specular.r;
specularPower=exp2( vglMul(specular.g,10.0))+1.0;
}
vec3 surfaceDiffuse=diffuseSample.rgb;
vec3 eyeDirection=normalize(-vViewPosition);
vec3 light0=vec3(0.0);
if(uActiveLightCount>0.5)light0=EvaluateLight(uLightPositionRadius0,uLightColor0,
uLightDirectionCone0,uLightFalloffModes.x,normal,eyeDirection,surfaceDiffuse,
specularAmount,specularPower);
vec3 light1=vec3(0.0);
if(uActiveLightCount>1.5)light1=EvaluateLight(uLightPositionRadius1,uLightColor1,
uLightDirectionCone1,uLightFalloffModes.y,normal,eyeDirection,surfaceDiffuse,
specularAmount,specularPower);
vec3 light2=vec3(0.0);
if(uActiveLightCount>2.5)light2=EvaluateLight(uLightPositionRadius2,uLightColor2,
uLightDirectionCone2,uLightFalloffModes.z,normal,eyeDirection,surfaceDiffuse,
specularAmount,specularPower);
vec3 light3=vec3(0.0);
if(uActiveLightCount>3.5)light3=EvaluateLight(uLightPositionRadius3,uLightColor3,
uLightDirectionCone3,uLightFalloffModes.w,normal,eyeDirection,surfaceDiffuse,
specularAmount,specularPower);
vec3 litColor= vglMul(surfaceDiffuse,uBoxAmbient);
litColor+=light0+light1+light2+light3;
litColor+=emission;
litColor=mix(litColor,uFogColor.rgb,fog);
litColor=max(litColor,vec3(0.0));
if(abs(uInverseGamma-1.0)>0.0001)
litColor=pow(litColor,vec3(uInverseGamma));
gl_FragColor=vec4(litColor,diffuseSample.a);
}
)HPLCG";

		static const char gSolidShadowVertexTail[] =
R"HPLCG(#define VGL_HAS_MVP
#define VGL_HAS_MV
#define VGL_HAS_NM
#ifdef VGL_HAS_MVP
uniform float4x4 gl_ModelViewProjectionMatrix;
#endif
#ifdef VGL_HAS_MV
uniform float4x4 gl_ModelViewMatrix;
#endif
#ifdef VGL_HAS_NM
uniform float3x3 gl_NormalMatrix;
#endif
vgl in    vec4 aPosition;
vgl in    vec3 aNormal;
vgl in    vec4 aColor;
vgl in    vec3 aTexCoord0;
vgl in    vec4 aTangent;
VOUT(vec2 vUv,0);
VOUT(vec3 vViewPosition,1);
VOUT(vec3 vViewNormal,2);
VOUT(vec3 vViewTangent,3);
VOUT(vec3 vViewBinormal,4);
VOUT(vec4 vVertexColor,5);
VOUT(vec4 vShadowCoord,6);
uniform mat4 uShadowViewProjection;
uniform mat4 uUvMatrix;
void main()
{
vec4 viewPosition= vglMul(gl_ModelViewMatrix,aPosition);
vec3 normal=normalize( vglMul(gl_NormalMatrix,aNormal));
vec3 tangent=normalize( vglMul(gl_NormalMatrix,aTangent.xyz));
vec3 binormal=normalize( vglMul(cross(normal,tangent),aTangent.w));
gl_Position= vglMul(gl_ModelViewProjectionMatrix,aPosition);
vUv=( vglMul(uUvMatrix,vec4(aTexCoord0,1.0))).xy;
vViewPosition=viewPosition.xyz;
vViewNormal=normal;
vViewTangent=tangent;
vViewBinormal=binormal;
vVertexColor=aColor;
vShadowCoord= vglMul(uShadowViewProjection,viewPosition);
}
)HPLCG";

		static const char gSolidShadowFragmentTail[] =
R"HPLCG(#ifdef VGL_HAS_MVP
uniform float4x4 gl_ModelViewProjectionMatrix;
#endif
#ifdef VGL_HAS_MV
uniform float4x4 gl_ModelViewMatrix;
#endif
#ifdef VGL_HAS_NM
uniform float3x3 gl_NormalMatrix;
#endif
VIN(vec2 vUv, 0);
VIN(vec3 vViewPosition, 1);
VIN(vec3 vViewNormal, 2);
VIN(vec3 vViewTangent, 3);
VIN(vec3 vViewBinormal, 4);
VIN(vec4 vVertexColor, 5);
uniform sampler2D uDiffuseMap;
uniform sampler2D uNormalMap;
uniform sampler2D uSpecularMap;
uniform sampler2D uAuxMap;
VIN(vec4 vShadowCoord, 6);
uniform sampler2D uShadowMap : TEXUNIT4;
#if defined(HPL_VITA_FORWARD_STATIC_GOBO)
uniform sampler2D uGoboMap : TEXUNIT7;
#endif
uniform float uShadowActive;
uniform float uShadowLightIndex;
uniform float uHasDiffuse;
uniform float uHasNormal;
uniform float uHasSpecular;
uniform float uAuxMode;
uniform float uIlluminationAmount;
uniform float uCoverage;
uniform float uEmissionOnly;
uniform vec3 uBoxAmbient;
uniform vec4 uLightPositionRadius0;
uniform vec4 uLightPositionRadius1;
uniform vec4 uLightPositionRadius2;
uniform vec4 uLightPositionRadius3;
uniform vec4 uLightColor0;
uniform vec4 uLightColor1;
uniform vec4 uLightColor2;
uniform vec4 uLightColor3;
uniform vec4 uLightDirectionCone0;
uniform vec4 uLightDirectionCone1;
uniform vec4 uLightDirectionCone2;
uniform vec4 uLightDirectionCone3;
uniform vec4 uLightFalloffModes;
uniform float uActiveLightCount;
uniform float uFogEnabled;
uniform vec2 uFogStartLength;
uniform vec4 uFogColor;
uniform float uFogFalloff;
uniform float uInverseGamma;
float EvaluateFalloff(float coordinate,float mode)
{
float start=0.0549019608;
float end=1.0039215686;
float scale=1.0;
if(mode>1.5)
{
start=0.9607843137;
end=0.9921568627;
scale=0.9882352941;
}
else if(mode>0.5)
{
start=0.7568627451;
end=0.9921568627;
}
float position=clamp((coordinate-start)/(end-start),0.0,1.0);
float envelope=1.0-position+ vglMul( vglMul( vglMul(0.5,position),
(1.0-position)),(1.0- vglMul(2.0,position)));
return  vglMul(scale,envelope);
}
vec3 EvaluateLight(vec4 positionRadius,vec4 lightColor,
vec4 directionCone,float packedFalloffMode,vec3 normal,vec3 eyeDirection,
vec3 diffuseColor,float specularAmount,float specularPower)
{
vec3 delta=positionRadius.xyz-vViewPosition;
float distanceToLight=length(delta);
vec3 lightDirection=delta/max(distanceToLight,0.0001);
vec3 scaledDelta= vglMul(delta,positionRadius.w);
float spotMode=floor(packedFalloffMode/3.0);
float radialMode=packedFalloffMode- vglMul(spotMode,3.0);
float attenuation=EvaluateFalloff(dot(scaledDelta,scaledDelta),radialMode);
if(directionCone.w>=0.0)
{
float coneLength=max(1.0-directionCone.w,0.0001);
float cone=clamp((dot(lightDirection,
normalize(directionCone.xyz))-directionCone.w)/coneLength,
0.0,1.0);
attenuation*=EvaluateFalloff(1.0-cone,spotMode);
}
vec3 lightingNormal=directionCone.w<-1.5
?normalize(vViewNormal):normal;
float diffuseAmount=max(dot(lightingNormal,lightDirection),0.0);
vec3 result= vglMul( vglMul( vglMul(diffuseColor,lightColor.rgb),diffuseAmount),attenuation);
if(specularAmount>0.0&&lightColor.a>0.0&&diffuseAmount>0.0)
{
vec3 halfDirection=normalize(lightDirection+eyeDirection);
float highlight=pow(max(dot(lightingNormal,halfDirection),0.0),
specularPower);
result+= vglMul( vglMul( vglMul( vglMul(lightColor.rgb,lightColor.a),specularAmount),
highlight),attenuation);
}
return result;
}
float FogAmount()
{
if(uFogEnabled<0.5)return 0.0;
float linearFog=clamp((-vViewPosition.z-uFogStartLength.x)/
max(uFogStartLength.y,0.0001),0.0,1.0);
return  vglMul(pow(linearFog,max(uFogFalloff,0.0001)),uFogColor.a);
}
float DecodeShadowDepth(vec2 encodedDepth)
{
return dot(encodedDepth,vec2(1.0,1.0/255.0));
}
float CompareShadowDepth(vec2 uv,float receiverDepth)
{
float storedDepth=DecodeShadowDepth(texture2D(uShadowMap,uv).rg);
return receiverDepth<=storedDepth+0.00005?1.0:0.0;
}
float ShadowVisibility()
{
if(uShadowActive<=0.0||vShadowCoord.w<=0.0)return 1.0;
vec3 projected=vShadowCoord.xyz/vShadowCoord.w;
if(projected.x<=0.0||projected.x>=1.0||
projected.y<=0.0||projected.y>=1.0||
projected.z<=0.0||projected.z>=1.0)
return 1.0;
float visibility=0.0;
visibility+=CompareShadowDepth(projected.xy+vec2(-0.001953125,-0.001953125),projected.z);
visibility+=CompareShadowDepth(projected.xy+vec2(0.001953125,-0.001953125),projected.z);
visibility+=CompareShadowDepth(projected.xy+vec2(-0.001953125,0.001953125),projected.z);
visibility+=CompareShadowDepth(projected.xy+vec2(0.001953125,0.001953125),projected.z);
visibility*=0.25;
return 1.0- vglMul(uShadowActive,1.0-visibility);
}
#if defined(HPL_VITA_FORWARD_STATIC_GOBO)
vec3 GoboProjectionColor()
{
if(vShadowCoord.w<=0.0)return vec3(0.0);
vec3 projected=vShadowCoord.xyz/vShadowCoord.w;
if(projected.x<=0.0||projected.x>=1.0||
projected.y<=0.0||projected.y>=1.0||
projected.z<=0.0||projected.z>=1.0)
return vec3(0.0);
return texture2DProj(uGoboMap,vShadowCoord).rgb;
}
#endif
void main()
{
vec4 diffuseSample=uHasDiffuse>0.5
?texture2D(uDiffuseMap,vUv):vec4(1.0);
diffuseSample*=vVertexColor;
if(uAuxMode>0.5&&uAuxMode<1.5&&
texture2D(uAuxMap,vUv).a<0.5)
discard;
if(uCoverage<0.999)
{
float dither=fract( vglMul(gl_FragCoord.x,0.754877666)+ vglMul(
gl_FragCoord.y,0.569840296));
if(dither>uCoverage)discard;
}
vec3 emission=vec3(0.0);
if(uAuxMode>1.5)
emission= vglMul(texture2D(uAuxMap,vUv).rgb,uIlluminationAmount);
float fog=FogAmount();
if(uEmissionOnly>0.5)
{
gl_FragColor=vec4( vglMul(emission,(1.0-fog)),1.0);
return;
}
vec3 normal=normalize(vViewNormal);
if(uHasNormal>0.5)
{
vec3 tangentNormal= vglMul(texture2D(uNormalMap,vUv).xyz,2.0)-1.0;
normal=normalize( vglMul(tangentNormal.x,vViewTangent)+ vglMul(
tangentNormal.y,vViewBinormal)+ vglMul(
tangentNormal.z,vViewNormal));
}
float specularAmount=0.0;
float specularPower=1.0;
if(uHasSpecular>0.5)
{
vec2 specular=texture2D(uSpecularMap,vUv).rg;
specularAmount=specular.r;
specularPower=exp2( vglMul(specular.g,10.0))+1.0;
}
vec3 surfaceDiffuse=diffuseSample.rgb;
vec3 eyeDirection=normalize(-vViewPosition);
vec3 light0=vec3(0.0);
if(uActiveLightCount>0.5)light0=EvaluateLight(uLightPositionRadius0,uLightColor0,
uLightDirectionCone0,uLightFalloffModes.x,normal,eyeDirection,surfaceDiffuse,
specularAmount,specularPower);
vec3 light1=vec3(0.0);
if(uActiveLightCount>1.5)light1=EvaluateLight(uLightPositionRadius1,uLightColor1,
uLightDirectionCone1,uLightFalloffModes.y,normal,eyeDirection,surfaceDiffuse,
specularAmount,specularPower);
vec3 light2=vec3(0.0);
if(uActiveLightCount>2.5)light2=EvaluateLight(uLightPositionRadius2,uLightColor2,
uLightDirectionCone2,uLightFalloffModes.z,normal,eyeDirection,surfaceDiffuse,
specularAmount,specularPower);
vec3 light3=vec3(0.0);
if(uActiveLightCount>3.5)light3=EvaluateLight(uLightPositionRadius3,uLightColor3,
uLightDirectionCone3,uLightFalloffModes.w,normal,eyeDirection,surfaceDiffuse,
specularAmount,specularPower);
float shadow=ShadowVisibility();
vec3 selectedLightModulation=vec3(shadow);
#if defined(HPL_VITA_FORWARD_STATIC_GOBO)
selectedLightModulation*=GoboProjectionColor();
#endif
if(uShadowLightIndex<0.5)light0*=selectedLightModulation;
else if(uShadowLightIndex<1.5)light1*=selectedLightModulation;
else if(uShadowLightIndex<2.5)light2*=selectedLightModulation;
else light3*=selectedLightModulation;
vec3 litColor= vglMul(surfaceDiffuse,uBoxAmbient);
litColor+=light0+light1+light2+light3;
litColor+=emission;
litColor=mix(litColor,uFogColor.rgb,fog);
litColor=max(litColor,vec3(0.0));
if(abs(uInverseGamma-1.0)>0.0001)
litColor=pow(litColor,vec3(uInverseGamma));
gl_FragColor=vec4(litColor,diffuseSample.a);
}
)HPLCG";

		static const char gShadowCasterVertexTail[] =
R"HPLCG(#define VGL_HAS_MVP
#ifdef VGL_HAS_MVP
uniform float4x4 gl_ModelViewProjectionMatrix;
#endif
#ifdef VGL_HAS_MV
uniform float4x4 gl_ModelViewMatrix;
#endif
#ifdef VGL_HAS_NM
uniform float3x3 gl_NormalMatrix;
#endif
vgl in    vec4 aPosition;
vgl in    vec3 aTexCoord0;
VOUT(vec2 vUv,0);
uniform mat4 uUvMatrix;
void main()
{
gl_Position= vglMul(gl_ModelViewProjectionMatrix,aPosition);
vUv=( vglMul(uUvMatrix,vec4(aTexCoord0,1.0))).xy;
}
)HPLCG";

		static const char gShadowCasterFragmentTail[] =
R"HPLCG(#ifdef VGL_HAS_MVP
uniform float4x4 gl_ModelViewProjectionMatrix;
#endif
#ifdef VGL_HAS_MV
uniform float4x4 gl_ModelViewMatrix;
#endif
#ifdef VGL_HAS_NM
uniform float3x3 gl_NormalMatrix;
#endif
VIN(vec2 vUv, 0);
uniform sampler2D uAlphaMap;
uniform float uHasAlpha;
uniform float uCoverage;
vec2 EncodeShadowDepth(float depth)
{
vec2 encoded=fract( vglMul(vec2(1.0,255.0),depth));
encoded.x-=encoded.y/255.0;
return encoded;
}
void main()
{
if(uHasAlpha>0.5&&texture2D(uAlphaMap,vUv).a<0.5)
discard;
if(uCoverage<0.999)
{
float dither=fract( vglMul(gl_FragCoord.x,0.754877666)+ vglMul(
gl_FragCoord.y,0.569840296));
if(dither>uCoverage)discard;
}
gl_FragColor=vec4(EncodeShadowDepth(
min(gl_FragCoord.z,0.999999)),0.0,1.0);
}
)HPLCG";

		static const char gSolidCubeFragmentTail[] =
R"HPLCG(#ifdef VGL_HAS_MVP
uniform float4x4 gl_ModelViewProjectionMatrix;
#endif
#ifdef VGL_HAS_MV
uniform float4x4 gl_ModelViewMatrix;
#endif
#ifdef VGL_HAS_NM
uniform float3x3 gl_NormalMatrix;
#endif
VIN(vec2 vUv, 0);
VIN(vec3 vViewPosition, 1);
VIN(vec3 vViewNormal, 2);
VIN(vec3 vViewTangent, 3);
VIN(vec3 vViewBinormal, 4);
VIN(vec4 vVertexColor, 5);
uniform sampler2D uDiffuseMap;
uniform sampler2D uNormalMap;
uniform sampler2D uSpecularMap;
uniform sampler2D uAuxMap;
uniform samplerCube uCubeMap : TEXUNIT5;
uniform float uHasCubeMap;
uniform float uHasCubeMapAlpha;
uniform vec2 uFresnelBiasPower;
uniform mat4 uInverseViewRotation;
uniform float uHasDiffuse;
uniform float uHasNormal;
uniform float uHasSpecular;
uniform float uAuxMode;
uniform float uIlluminationAmount;
uniform float uCoverage;
uniform float uEmissionOnly;
uniform vec3 uBoxAmbient;
uniform vec4 uLightPositionRadius0;
uniform vec4 uLightPositionRadius1;
uniform vec4 uLightPositionRadius2;
uniform vec4 uLightPositionRadius3;
uniform vec4 uLightColor0;
uniform vec4 uLightColor1;
uniform vec4 uLightColor2;
uniform vec4 uLightColor3;
uniform vec4 uLightDirectionCone0;
uniform vec4 uLightDirectionCone1;
uniform vec4 uLightDirectionCone2;
uniform vec4 uLightDirectionCone3;
uniform vec4 uLightFalloffModes;
uniform float uActiveLightCount;
uniform float uFogEnabled;
uniform vec2 uFogStartLength;
uniform vec4 uFogColor;
uniform float uFogFalloff;
uniform float uInverseGamma;
float EvaluateFalloff(float coordinate,float mode)
{
float start=0.0549019608;
float end=1.0039215686;
float scale=1.0;
if(mode>1.5)
{
start=0.9607843137;
end=0.9921568627;
scale=0.9882352941;
}
else if(mode>0.5)
{
start=0.7568627451;
end=0.9921568627;
}
float position=clamp((coordinate-start)/(end-start),0.0,1.0);
float envelope=1.0-position+ vglMul( vglMul( vglMul(0.5,position),
(1.0-position)),(1.0- vglMul(2.0,position)));
return  vglMul(scale,envelope);
}
vec3 EvaluateLight(vec4 positionRadius,vec4 lightColor,
vec4 directionCone,float packedFalloffMode,vec3 normal,vec3 eyeDirection,
vec3 diffuseColor,float specularAmount,float specularPower)
{
vec3 delta=positionRadius.xyz-vViewPosition;
float distanceToLight=length(delta);
vec3 lightDirection=delta/max(distanceToLight,0.0001);
vec3 scaledDelta= vglMul(delta,positionRadius.w);
float spotMode=floor(packedFalloffMode/3.0);
float radialMode=packedFalloffMode- vglMul(spotMode,3.0);
float attenuation=EvaluateFalloff(dot(scaledDelta,scaledDelta),radialMode);
if(directionCone.w>=0.0)
{
float coneLength=max(1.0-directionCone.w,0.0001);
float cone=clamp((dot(lightDirection,
normalize(directionCone.xyz))-directionCone.w)/coneLength,
0.0,1.0);
attenuation*=EvaluateFalloff(1.0-cone,spotMode);
}
vec3 lightingNormal=directionCone.w<-1.5
?normalize(vViewNormal):normal;
float diffuseAmount=max(dot(lightingNormal,lightDirection),0.0);
vec3 result= vglMul( vglMul( vglMul(diffuseColor,lightColor.rgb),diffuseAmount),attenuation);
if(specularAmount>0.0&&lightColor.a>0.0&&diffuseAmount>0.0)
{
vec3 halfDirection=normalize(lightDirection+eyeDirection);
float highlight=pow(max(dot(lightingNormal,halfDirection),0.0),
specularPower);
result+= vglMul( vglMul( vglMul( vglMul(lightColor.rgb,lightColor.a),specularAmount),
highlight),attenuation);
}
return result;
}
float FogAmount()
{
if(uFogEnabled<0.5)return 0.0;
float linearFog=clamp((-vViewPosition.z-uFogStartLength.x)/
max(uFogStartLength.y,0.0001),0.0,1.0);
return  vglMul(pow(linearFog,max(uFogFalloff,0.0001)),uFogColor.a);
}
void main()
{
vec4 diffuseSample=uHasDiffuse>0.5
?texture2D(uDiffuseMap,vUv):vec4(1.0);
diffuseSample*=vVertexColor;
if(uAuxMode>0.5&&uAuxMode<1.5&&
texture2D(uAuxMap,vUv).a<0.5)
discard;
if(uCoverage<0.999)
{
float dither=fract( vglMul(gl_FragCoord.x,0.754877666)+ vglMul(
gl_FragCoord.y,0.569840296));
if(dither>uCoverage)discard;
}
vec3 emission=vec3(0.0);
if(uAuxMode>1.5)
emission= vglMul(texture2D(uAuxMap,vUv).rgb,uIlluminationAmount);
float fog=FogAmount();
if(uEmissionOnly>0.5)
{
gl_FragColor=vec4( vglMul(emission,(1.0-fog)),1.0);
return;
}
vec3 normal=normalize(vViewNormal);
if(uHasNormal>0.5)
{
vec3 tangentNormal= vglMul(texture2D(uNormalMap,vUv).xyz,2.0)-1.0;
normal=normalize( vglMul(tangentNormal.x,vViewTangent)+ vglMul(
tangentNormal.y,vViewBinormal)+ vglMul(
tangentNormal.z,vViewNormal));
}
float specularAmount=0.0;
float specularPower=1.0;
if(uHasSpecular>0.5)
{
vec2 specular=texture2D(uSpecularMap,vUv).rg;
specularAmount=specular.r;
specularPower=exp2( vglMul(specular.g,10.0))+1.0;
}
vec3 surfaceDiffuse=diffuseSample.rgb;
vec3 eyeDirection=normalize(-vViewPosition);
if(uHasCubeMap>0.5)
{
vec3 cameraSpaceEye=normalize(vViewPosition);
vec3 envUv=reflect(cameraSpaceEye,normal);
envUv=( vglMul(uInverseViewRotation,vec4(envUv,1.0))).xyz;
vec3 reflectionColor=textureCube(uCubeMap,envUv).rgb;
if(uHasCubeMapAlpha>0.5)
reflectionColor*=texture2D(uAuxMap,vUv).a;
float eyeDotNormal=max(dot(-cameraSpaceEye,normal),0.0);
float facing=1.0-eyeDotNormal;
float fresnel=max(uFresnelBiasPower.x+ vglMul(
(1.0-uFresnelBiasPower.x),pow(facing,
max(uFresnelBiasPower.y,0.0001))),0.0);
surfaceDiffuse+= vglMul(reflectionColor,fresnel);
}
vec3 light0=vec3(0.0);
if(uActiveLightCount>0.5)light0=EvaluateLight(uLightPositionRadius0,uLightColor0,
uLightDirectionCone0,uLightFalloffModes.x,normal,eyeDirection,surfaceDiffuse,
specularAmount,specularPower);
vec3 light1=vec3(0.0);
if(uActiveLightCount>1.5)light1=EvaluateLight(uLightPositionRadius1,uLightColor1,
uLightDirectionCone1,uLightFalloffModes.y,normal,eyeDirection,surfaceDiffuse,
specularAmount,specularPower);
vec3 light2=vec3(0.0);
if(uActiveLightCount>2.5)light2=EvaluateLight(uLightPositionRadius2,uLightColor2,
uLightDirectionCone2,uLightFalloffModes.z,normal,eyeDirection,surfaceDiffuse,
specularAmount,specularPower);
vec3 light3=vec3(0.0);
if(uActiveLightCount>3.5)light3=EvaluateLight(uLightPositionRadius3,uLightColor3,
uLightDirectionCone3,uLightFalloffModes.w,normal,eyeDirection,surfaceDiffuse,
specularAmount,specularPower);
vec3 litColor= vglMul(surfaceDiffuse,uBoxAmbient);
litColor+=light0+light1+light2+light3;
litColor+=emission;
litColor=mix(litColor,uFogColor.rgb,fog);
litColor=max(litColor,vec3(0.0));
if(abs(uInverseGamma-1.0)>0.0001)
litColor=pow(litColor,vec3(uInverseGamma));
gl_FragColor=vec4(litColor,diffuseSample.a);
}
)HPLCG";

		static const char gSolidShadowCubeFragmentTail[] =
R"HPLCG(#ifdef VGL_HAS_MVP
uniform float4x4 gl_ModelViewProjectionMatrix;
#endif
#ifdef VGL_HAS_MV
uniform float4x4 gl_ModelViewMatrix;
#endif
#ifdef VGL_HAS_NM
uniform float3x3 gl_NormalMatrix;
#endif
VIN(vec2 vUv, 0);
VIN(vec3 vViewPosition, 1);
VIN(vec3 vViewNormal, 2);
VIN(vec3 vViewTangent, 3);
VIN(vec3 vViewBinormal, 4);
VIN(vec4 vVertexColor, 5);
uniform sampler2D uDiffuseMap;
uniform sampler2D uNormalMap;
uniform sampler2D uSpecularMap;
uniform sampler2D uAuxMap;
uniform samplerCube uCubeMap : TEXUNIT5;
uniform float uHasCubeMap;
uniform float uHasCubeMapAlpha;
uniform vec2 uFresnelBiasPower;
uniform mat4 uInverseViewRotation;
VIN(vec4 vShadowCoord, 6);
uniform sampler2D uShadowMap : TEXUNIT4;
uniform float uShadowActive;
uniform float uShadowLightIndex;
uniform float uHasDiffuse;
uniform float uHasNormal;
uniform float uHasSpecular;
uniform float uAuxMode;
uniform float uIlluminationAmount;
uniform float uCoverage;
uniform float uEmissionOnly;
uniform vec3 uBoxAmbient;
uniform vec4 uLightPositionRadius0;
uniform vec4 uLightPositionRadius1;
uniform vec4 uLightPositionRadius2;
uniform vec4 uLightPositionRadius3;
uniform vec4 uLightColor0;
uniform vec4 uLightColor1;
uniform vec4 uLightColor2;
uniform vec4 uLightColor3;
uniform vec4 uLightDirectionCone0;
uniform vec4 uLightDirectionCone1;
uniform vec4 uLightDirectionCone2;
uniform vec4 uLightDirectionCone3;
uniform vec4 uLightFalloffModes;
uniform float uActiveLightCount;
uniform float uFogEnabled;
uniform vec2 uFogStartLength;
uniform vec4 uFogColor;
uniform float uFogFalloff;
uniform float uInverseGamma;
float EvaluateFalloff(float coordinate,float mode)
{
float start=0.0549019608;
float end=1.0039215686;
float scale=1.0;
if(mode>1.5)
{
start=0.9607843137;
end=0.9921568627;
scale=0.9882352941;
}
else if(mode>0.5)
{
start=0.7568627451;
end=0.9921568627;
}
float position=clamp((coordinate-start)/(end-start),0.0,1.0);
float envelope=1.0-position+ vglMul( vglMul( vglMul(0.5,position),
(1.0-position)),(1.0- vglMul(2.0,position)));
return  vglMul(scale,envelope);
}
vec3 EvaluateLight(vec4 positionRadius,vec4 lightColor,
vec4 directionCone,float packedFalloffMode,vec3 normal,vec3 eyeDirection,
vec3 diffuseColor,float specularAmount,float specularPower)
{
vec3 delta=positionRadius.xyz-vViewPosition;
float distanceToLight=length(delta);
vec3 lightDirection=delta/max(distanceToLight,0.0001);
vec3 scaledDelta= vglMul(delta,positionRadius.w);
float spotMode=floor(packedFalloffMode/3.0);
float radialMode=packedFalloffMode- vglMul(spotMode,3.0);
float attenuation=EvaluateFalloff(dot(scaledDelta,scaledDelta),radialMode);
if(directionCone.w>=0.0)
{
float coneLength=max(1.0-directionCone.w,0.0001);
float cone=clamp((dot(lightDirection,
normalize(directionCone.xyz))-directionCone.w)/coneLength,
0.0,1.0);
attenuation*=EvaluateFalloff(1.0-cone,spotMode);
}
vec3 lightingNormal=directionCone.w<-1.5
?normalize(vViewNormal):normal;
float diffuseAmount=max(dot(lightingNormal,lightDirection),0.0);
vec3 result= vglMul( vglMul( vglMul(diffuseColor,lightColor.rgb),diffuseAmount),attenuation);
if(specularAmount>0.0&&lightColor.a>0.0&&diffuseAmount>0.0)
{
vec3 halfDirection=normalize(lightDirection+eyeDirection);
float highlight=pow(max(dot(lightingNormal,halfDirection),0.0),
specularPower);
result+= vglMul( vglMul( vglMul( vglMul(lightColor.rgb,lightColor.a),specularAmount),
highlight),attenuation);
}
return result;
}
float FogAmount()
{
if(uFogEnabled<0.5)return 0.0;
float linearFog=clamp((-vViewPosition.z-uFogStartLength.x)/
max(uFogStartLength.y,0.0001),0.0,1.0);
return  vglMul(pow(linearFog,max(uFogFalloff,0.0001)),uFogColor.a);
}
float DecodeShadowDepth(vec2 encodedDepth)
{
return dot(encodedDepth,vec2(1.0,1.0/255.0));
}
float CompareShadowDepth(vec2 uv,float receiverDepth)
{
float storedDepth=DecodeShadowDepth(texture2D(uShadowMap,uv).rg);
return receiverDepth<=storedDepth+0.00005?1.0:0.0;
}
float ShadowVisibility()
{
if(uShadowActive<=0.0||vShadowCoord.w<=0.0)return 1.0;
vec3 projected=vShadowCoord.xyz/vShadowCoord.w;
if(projected.x<=0.0||projected.x>=1.0||
projected.y<=0.0||projected.y>=1.0||
projected.z<=0.0||projected.z>=1.0)
return 1.0;
float visibility=0.0;
visibility+=CompareShadowDepth(projected.xy+vec2(-0.001953125,-0.001953125),projected.z);
visibility+=CompareShadowDepth(projected.xy+vec2(0.001953125,-0.001953125),projected.z);
visibility+=CompareShadowDepth(projected.xy+vec2(-0.001953125,0.001953125),projected.z);
visibility+=CompareShadowDepth(projected.xy+vec2(0.001953125,0.001953125),projected.z);
visibility*=0.25;
return 1.0- vglMul(uShadowActive,1.0-visibility);
}
void main()
{
vec4 diffuseSample=uHasDiffuse>0.5
?texture2D(uDiffuseMap,vUv):vec4(1.0);
diffuseSample*=vVertexColor;
if(uAuxMode>0.5&&uAuxMode<1.5&&
texture2D(uAuxMap,vUv).a<0.5)
discard;
if(uCoverage<0.999)
{
float dither=fract( vglMul(gl_FragCoord.x,0.754877666)+ vglMul(
gl_FragCoord.y,0.569840296));
if(dither>uCoverage)discard;
}
vec3 emission=vec3(0.0);
if(uAuxMode>1.5)
emission= vglMul(texture2D(uAuxMap,vUv).rgb,uIlluminationAmount);
float fog=FogAmount();
if(uEmissionOnly>0.5)
{
gl_FragColor=vec4( vglMul(emission,(1.0-fog)),1.0);
return;
}
vec3 normal=normalize(vViewNormal);
if(uHasNormal>0.5)
{
vec3 tangentNormal= vglMul(texture2D(uNormalMap,vUv).xyz,2.0)-1.0;
normal=normalize( vglMul(tangentNormal.x,vViewTangent)+ vglMul(
tangentNormal.y,vViewBinormal)+ vglMul(
tangentNormal.z,vViewNormal));
}
float specularAmount=0.0;
float specularPower=1.0;
if(uHasSpecular>0.5)
{
vec2 specular=texture2D(uSpecularMap,vUv).rg;
specularAmount=specular.r;
specularPower=exp2( vglMul(specular.g,10.0))+1.0;
}
vec3 surfaceDiffuse=diffuseSample.rgb;
vec3 eyeDirection=normalize(-vViewPosition);
if(uHasCubeMap>0.5)
{
vec3 cameraSpaceEye=normalize(vViewPosition);
vec3 envUv=reflect(cameraSpaceEye,normal);
envUv=( vglMul(uInverseViewRotation,vec4(envUv,1.0))).xyz;
vec3 reflectionColor=textureCube(uCubeMap,envUv).rgb;
if(uHasCubeMapAlpha>0.5)
reflectionColor*=texture2D(uAuxMap,vUv).a;
float eyeDotNormal=max(dot(-cameraSpaceEye,normal),0.0);
float facing=1.0-eyeDotNormal;
float fresnel=max(uFresnelBiasPower.x+ vglMul(
(1.0-uFresnelBiasPower.x),pow(facing,
max(uFresnelBiasPower.y,0.0001))),0.0);
surfaceDiffuse+= vglMul(reflectionColor,fresnel);
}
vec3 light0=vec3(0.0);
if(uActiveLightCount>0.5)light0=EvaluateLight(uLightPositionRadius0,uLightColor0,
uLightDirectionCone0,uLightFalloffModes.x,normal,eyeDirection,surfaceDiffuse,
specularAmount,specularPower);
vec3 light1=vec3(0.0);
if(uActiveLightCount>1.5)light1=EvaluateLight(uLightPositionRadius1,uLightColor1,
uLightDirectionCone1,uLightFalloffModes.y,normal,eyeDirection,surfaceDiffuse,
specularAmount,specularPower);
vec3 light2=vec3(0.0);
if(uActiveLightCount>2.5)light2=EvaluateLight(uLightPositionRadius2,uLightColor2,
uLightDirectionCone2,uLightFalloffModes.z,normal,eyeDirection,surfaceDiffuse,
specularAmount,specularPower);
vec3 light3=vec3(0.0);
if(uActiveLightCount>3.5)light3=EvaluateLight(uLightPositionRadius3,uLightColor3,
uLightDirectionCone3,uLightFalloffModes.w,normal,eyeDirection,surfaceDiffuse,
specularAmount,specularPower);
float shadow=ShadowVisibility();
if(uShadowLightIndex<0.5)light0*=shadow;
else if(uShadowLightIndex<1.5)light1*=shadow;
else if(uShadowLightIndex<2.5)light2*=shadow;
else light3*=shadow;
vec3 litColor= vglMul(surfaceDiffuse,uBoxAmbient);
litColor+=light0+light1+light2+light3;
litColor+=emission;
litColor=mix(litColor,uFogColor.rgb,fog);
litColor=max(litColor,vec3(0.0));
if(abs(uInverseGamma-1.0)>0.0001)
litColor=pow(litColor,vec3(uInverseGamma));
gl_FragColor=vec4(litColor,diffuseSample.a);
}
)HPLCG";

		static const char gTranslucentVertexTail[] =
R"HPLCG(#define VGL_HAS_MVP
#define VGL_HAS_MV
#ifdef VGL_HAS_MVP
uniform float4x4 gl_ModelViewProjectionMatrix;
#endif
#ifdef VGL_HAS_MV
uniform float4x4 gl_ModelViewMatrix;
#endif
#ifdef VGL_HAS_NM
uniform float3x3 gl_NormalMatrix;
#endif
vgl in    vec4 aPosition;
vgl in    vec4 aColor;
vgl in    vec3 aTexCoord0;
VOUT(vec2 vUv,0);
VOUT(vec3 vViewPosition,1);
VOUT(vec4 vVertexColor,2);
void main()
{
vec4 viewPosition= vglMul(gl_ModelViewMatrix,aPosition);
gl_Position= vglMul(gl_ModelViewProjectionMatrix,aPosition);
vUv=aTexCoord0.xy;
vViewPosition=viewPosition.xyz;
vVertexColor=aColor;
}
)HPLCG";

		static const char gTranslucentFragmentTail[] =
R"HPLCG(#ifdef VGL_HAS_MVP
uniform float4x4 gl_ModelViewProjectionMatrix;
#endif
#ifdef VGL_HAS_MV
uniform float4x4 gl_ModelViewMatrix;
#endif
#ifdef VGL_HAS_NM
uniform float3x3 gl_NormalMatrix;
#endif
VIN(vec2 vUv, 0);
VIN(vec3 vViewPosition, 1);
VIN(vec4 vVertexColor, 2);
uniform sampler2D uDiffuseMap;
uniform float uHasDiffuse;
uniform float uAlpha;
uniform float uBlendMode;
uniform float uCoverage;
uniform float uFogEnabled;
uniform vec2 uFogStartLength;
uniform vec4 uFogColor;
uniform float uFogFalloff;
uniform float uInverseGamma;
void main()
{
vec4 color=uHasDiffuse>0.5
?texture2D(uDiffuseMap,vUv):vec4(1.0);
color*=vVertexColor;
color.rgb=max(color.rgb,vec3(0.0));
if(abs(uInverseGamma-1.0)>0.0001)
color.rgb=pow(color.rgb,vec3(uInverseGamma));
if(uCoverage<0.999)
{
float dither=fract( vglMul(gl_FragCoord.x,0.754877666)+ vglMul(
gl_FragCoord.y,0.569840296));
if(dither>uCoverage)discard;
}
float visibility=1.0;
if(uFogEnabled>0.5)
{
float linearFog=clamp((-vViewPosition.z-uFogStartLength.x)/
max(uFogStartLength.y,0.0001),0.0,1.0);
float fog= vglMul(pow(linearFog,max(uFogFalloff,0.0001)),
uFogColor.a);
visibility=1.0-fog;
}
float finalAlpha= vglMul(uAlpha,visibility);
if(uBlendMode<1.5)
{
color.rgb*=finalAlpha;
}
else if(uBlendMode<2.5)
{
color.rgb+= vglMul((vec3(1.0)-color.rgb),(1.0-finalAlpha));
}
else if(uBlendMode<3.5)
{
color.rgb= vglMul(color.rgb,finalAlpha)+ vglMul(
vec3(0.5),(1.0-finalAlpha));
}
else if(uBlendMode<4.5)
{
color.a*=finalAlpha;
}
else
{
color*=finalAlpha;
}
gl_FragColor=color;
}
)HPLCG";

		/*
		 * Unlike the six translated forward permutations, this compact shader is
		 * authored directly in Cg and therefore needs no vitaGL compatibility
		 * prefix. Explicit input semantics keep its strict GXM reflection stable.
		 */
		static const char gSkyBoxVertexSource[] =
R"HPLSKY(void main(
float4 aPosition : POSITION,
float3 aTexCoord0 : TEXCOORD0,
uniform float4x4 gl_ModelViewProjectionMatrix,
out float4 gl_Position : POSITION,
out float3 vCubeDirection : TEXCOORD0)
{
gl_Position=mul(aPosition,gl_ModelViewProjectionMatrix);
vCubeDirection=aTexCoord0;
}
)HPLSKY";

		static const char gSkyBoxFragmentSource[] =
R"HPLSKY(float4 main(
float3 vCubeDirection : TEXCOORD0,
uniform samplerCUBE uSkyBoxMap,
uniform float4 uSkyBoxColor,
uniform float uInverseGamma) : COLOR
{
float4 color=texCUBE(uSkyBoxMap,normalize(vCubeDirection));
color*=uSkyBoxColor;
color.rgb=max(color.rgb,float3(0.0f));
if(abs(uInverseGamma-1.0f)>0.0001f)
color.rgb=pow(color.rgb,float3(uInverseGamma));
return color;
}
)HPLSKY";

		/* Shared full-screen transform for all renderer-owned post passes. */
		static const char gPostVertexSource[] =
R"HPLPOST(void main(
float4 aPosition : POSITION,
float3 aTexCoord0 : TEXCOORD0,
uniform float4x4 gl_ModelViewProjectionMatrix,
out float4 gl_Position : POSITION,
out float2 vTexCoord : TEXCOORD0)
{
gl_Position=mul(aPosition,gl_ModelViewProjectionMatrix);
vTexCoord=aTexCoord0.xy;
}
)HPLPOST";

		/*
		 * Keep the historical program name for cache/catalog compatibility, but do
		 * not high-pass the image. With bilinear sampling, taps one source texel
		 * from the quarter-resolution pixel centre cover the complete 4x4 source
		 * footprint and avoid a square threshold edge around small light sources.
		 */
		static const char gBloomThresholdFragmentSource[] =
R"HPLPOST(uniform sampler2D uSceneMap : TEXUNIT0;
uniform float2 uSourceTexel;
float4 main(float2 vTexCoord : TEXCOORD0) : COLOR
{
float2 sampleOffset=uSourceTexel;
float4 color=(tex2D(uSceneMap,vTexCoord+float2(-sampleOffset.x,-sampleOffset.y))+
tex2D(uSceneMap,vTexCoord+float2(sampleOffset.x,-sampleOffset.y))+
tex2D(uSceneMap,vTexCoord+float2(-sampleOffset.x,sampleOffset.y))+
tex2D(uSceneMap,vTexCoord+float2(sampleOffset.x,sampleOffset.y)))*0.25f;
return float4(color.rgb,1.0f);
}
)HPLPOST";

		/* One horizontal/vertical pair of the retail/Android bloom kernel. */
		static const char gBloomBlurFragmentSource[] =
R"HPLPOST(uniform sampler2D uBlurMap : TEXUNIT0;
uniform float2 uTexelStep;
float4 main(float2 vTexCoord : TEXCOORD0) : COLOR
{
float3 color=tex2D(uBlurMap,vTexCoord-uTexelStep*2.5f).rgb*0.25f;
color+=tex2D(uBlurMap,vTexCoord-uTexelStep*0.75f).rgb*0.3f;
color+=tex2D(uBlurMap,vTexCoord).rgb*0.5f;
color+=tex2D(uBlurMap,vTexCoord+uTexelStep*0.75f).rgb*0.3f;
color+=tex2D(uBlurMap,vTexCoord+uTexelStep*2.5f).rgb*0.25f;
return float4(color/1.6f,1.0f);
}
)HPLPOST";

		static const char gSceneCompositeFragmentSource[] =
R"HPLPOST(uniform sampler2D uSceneMap : TEXUNIT0;
uniform float uInverseGamma;
float4 main(float2 vTexCoord : TEXCOORD0) : COLOR
{
float4 scene=tex2D(uSceneMap,vTexCoord);
float3 linearColor=max(scene.rgb,float3(0.0f));
float3 outputColor=pow(linearColor,float3(uInverseGamma));
return float4(outputColor,scene.a);
}
)HPLPOST";

		/*
		 * Gameplay screen effects are fused into a single display composite.  The
		 * authored insanity maps retain the desktop deformation character, radial
		 * blur retains its five weighted taps, and the authored 256x1 sepia lookup
		 * is sampled through an equivalent height-one 2D GXM texture.
		 */
		static const char gSceneEffectsCompositeFragmentSource[] =
R"HPLPOST(uniform sampler2D uSceneMap : TEXUNIT0;
uniform sampler2D uAmpMap0 : TEXUNIT1;
uniform sampler2D uAmpMap1 : TEXUNIT2;
uniform sampler2D uZoomMap : TEXUNIT3;
uniform sampler2D uSepiaMap : TEXUNIT4;
uniform float uInverseGamma;
uniform float2 uSceneTexel;
uniform float2 uDistortionTimeBlend;
uniform float2 uDistortionAlpha;
uniform float2 uRadialBlur;
uniform float uSepiaAmount;
float3 SampleScene(float2 uv)
{
return max(tex2D(uSceneMap,uv).rgb,float3(0.0f));
}
float2 ResolveSceneUv(float2 sourceUv,float2 safeMin,float2 safeMax)
{
sourceUv=clamp(sourceUv,safeMin,safeMax);
float2 uv=sourceUv;
if(uDistortionAlpha.x>0.0001f||uDistortionAlpha.y>0.0001f)
{
float3 amp=tex2D(uAmpMap0,sourceUv).rgb*(1.0f-uDistortionTimeBlend.y)+
tex2D(uAmpMap1,sourceUv).rgb*uDistortionTimeBlend.y;
amp*=uDistortionAlpha.x*0.04f;
float3 zoom=tex2D(uZoomMap,sourceUv).rgb;
float aspectScale=uSceneTexel.x/uSceneTexel.y;
uv+=(zoom.xy-float2(0.5f))*2.0f*0.6f*zoom.z*uDistortionAlpha.y*
float2(aspectScale,1.0f);
float2 sinUv=float2(uv.x/aspectScale,uv.y)*0.6f;
uv.x+=sin(uDistortionTimeBlend.x+sinUv.y)*amp.x*aspectScale;
uv.y+=sin(uDistortionTimeBlend.x+sinUv.x*1.83f)*amp.y;
}
return clamp(uv,safeMin,safeMax);
}
float4 main(float2 vTexCoord : TEXCOORD0) : COLOR
{
float2 safeMin=uSceneTexel*0.5f;
float2 safeMax=float2(1.0f)-safeMin;
float3 linearColor;
if(uRadialBlur.x>0.0001f)
{
float2 pixelDelta=(float2(0.5f)-vTexCoord)/uSceneTexel;
float pixelDistance=max(length(pixelDelta),0.0001f);
float distanceFromCenter=max(0.0f,pixelDistance*2.0f*uSceneTexel.x-
uRadialBlur.y);
float2 blurStep=(pixelDelta/pixelDistance)*distanceFromCenter*
uRadialBlur.x/uSceneTexel.x*uSceneTexel;
linearColor=SampleScene(ResolveSceneUv(vTexCoord-blurStep,
safeMin,safeMax))*0.1f;
linearColor+=SampleScene(ResolveSceneUv(vTexCoord-blurStep*0.5f,
safeMin,safeMax))*0.2f;
linearColor+=SampleScene(ResolveSceneUv(vTexCoord,
safeMin,safeMax))*0.5f;
linearColor+=SampleScene(ResolveSceneUv(vTexCoord+blurStep*0.5f,
safeMin,safeMax))*0.2f;
linearColor+=SampleScene(ResolveSceneUv(vTexCoord+blurStep,
safeMin,safeMax))*0.1f;
linearColor/=1.1f;
}
else
{
linearColor=SampleScene(ResolveSceneUv(vTexCoord,safeMin,safeMax));
}
if(uSepiaAmount>0.0001f)
{
float3 sepia=float3(tex2D(uSepiaMap,float2(saturate(linearColor.x),0.5f)).x,
tex2D(uSepiaMap,float2(saturate(linearColor.y),0.5f)).y,
tex2D(uSepiaMap,float2(saturate(linearColor.z),0.5f)).z);
linearColor=linearColor*(1.0f-uSepiaAmount)+sepia*uSepiaAmount;
}
float3 outputColor=pow(max(linearColor,float3(0.0f)),
float3(uInverseGamma));
return float4(outputColor,1.0f);
}
)HPLPOST";

		/*
		 * Accumulate the authored insanity result into persistent linear
		 * history. Source alpha drives fixed-function alpha blending, reproducing
		 * the desktop recurrence without sampling the render target being written.
		 * Radial blur, sepia and gamma remain in the later display composite.
		 */
		static const char gImageTrailAccumFragmentSource[] =
R"HPLPOST(uniform sampler2D uSceneMap : TEXUNIT0;
uniform sampler2D uAmpMap0 : TEXUNIT1;
uniform sampler2D uAmpMap1 : TEXUNIT2;
uniform sampler2D uZoomMap : TEXUNIT3;
uniform float2 uSceneTexel;
uniform float2 uDistortionTimeBlend;
uniform float2 uDistortionAlpha;
uniform float uSourceAlpha;
float4 main(float2 vTexCoord : TEXCOORD0) : COLOR
{
float2 safeMin=uSceneTexel*0.5f;
float2 safeMax=float2(1.0f)-safeMin;
float2 uv=vTexCoord;
if(uDistortionAlpha.x>0.0001f||uDistortionAlpha.y>0.0001f)
{
float3 amp=tex2D(uAmpMap0,vTexCoord).rgb*(1.0f-uDistortionTimeBlend.y)+
tex2D(uAmpMap1,vTexCoord).rgb*uDistortionTimeBlend.y;
amp*=uDistortionAlpha.x*0.04f;
float3 zoom=tex2D(uZoomMap,vTexCoord).rgb;
float aspectScale=uSceneTexel.x/uSceneTexel.y;
uv+=(zoom.xy-float2(0.5f))*2.0f*0.6f*zoom.z*uDistortionAlpha.y*
float2(aspectScale,1.0f);
float2 sinUv=float2(uv.x/aspectScale,uv.y)*0.6f;
uv.x+=sin(uDistortionTimeBlend.x+sinUv.y)*amp.x*aspectScale;
uv.y+=sin(uDistortionTimeBlend.x+sinUv.x*1.83f)*amp.y;
}
uv=clamp(uv,safeMin,safeMax);
float3 scene=tex2D(uSceneMap,uv).rgb;
float3 linearColor=max(scene,float3(0.0f));
return float4(linearColor,saturate(uSourceAlpha));
}
)HPLPOST";

		enum eUniqueSource
		{
			eUniqueSource_SolidVertex,
			eUniqueSource_SolidFragment,
			eUniqueSource_SolidShadowVertex,
			eUniqueSource_SolidShadowFragment,
			eUniqueSource_ShadowCasterVertex,
			eUniqueSource_ShadowCasterFragment,
			eUniqueSource_SolidCubeFragment,
			eUniqueSource_SolidShadowCubeFragment,
			eUniqueSource_TranslucentVertex,
			eUniqueSource_TranslucentFragment,
			eUniqueSource_SkyBoxVertex,
			eUniqueSource_SkyBoxFragment,
			eUniqueSource_PostVertex,
			eUniqueSource_BloomThresholdFragment,
			eUniqueSource_BloomBlurFragment,
			eUniqueSource_SceneCompositeFragment,
			eUniqueSource_SolidShadowGoboFragment,
			eUniqueSource_SceneEffectsCompositeFragment,
			eUniqueSource_ImageTrailAccumFragment,
			eUniqueSource_Count
		};

		struct cSourcePieces
		{
			const char *mpStageLeader;
			const char *mpTail;
			bool mbUseCompatibilityPrefix;
		};

		static const cSourcePieces gvSourcePieces[eUniqueSource_Count] = {
			{ gVertexStageLeader, gSolidVertexTail, true },
			{ gFragmentStageLeader, gSolidFragmentTail, true },
			{ gVertexStageLeader, gSolidShadowVertexTail, true },
			{ gFragmentStageLeader, gSolidShadowFragmentTail, true },
			{ gVertexStageLeader, gShadowCasterVertexTail, true },
			{ gFragmentStageLeader, gShadowCasterFragmentTail, true },
			{ gFragmentStageLeader, gSolidCubeFragmentTail, true },
			{ gFragmentStageLeader, gSolidShadowCubeFragmentTail, true },
			{ gVertexStageLeader, gTranslucentVertexTail, true },
			{ gFragmentStageLeader, gTranslucentFragmentTail, true },
			{ NULL, gSkyBoxVertexSource, false },
			{ NULL, gSkyBoxFragmentSource, false },
			{ NULL, gPostVertexSource, false },
			{ NULL, gBloomThresholdFragmentSource, false },
			{ NULL, gBloomBlurFragmentSource, false },
			{ NULL, gSceneCompositeFragmentSource, false },
			{ gStaticGoboFragmentStageLeader, gSolidShadowFragmentTail, true },
			{ NULL, gSceneEffectsCompositeFragmentSource, false },
			{ NULL, gImageTrailAccumFragmentSource, false },
		};

		static const eUniqueSource
			gvProgramSourceSlots[eVitaGxmForwardProgram_Count][2] = {
			{ eUniqueSource_SolidVertex, eUniqueSource_SolidFragment },
			{ eUniqueSource_SolidShadowVertex, eUniqueSource_SolidShadowFragment },
			{ eUniqueSource_ShadowCasterVertex, eUniqueSource_ShadowCasterFragment },
			{ eUniqueSource_SolidVertex, eUniqueSource_SolidCubeFragment },
			{ eUniqueSource_SolidShadowVertex, eUniqueSource_SolidShadowCubeFragment },
			{ eUniqueSource_TranslucentVertex, eUniqueSource_TranslucentFragment },
			{ eUniqueSource_SkyBoxVertex, eUniqueSource_SkyBoxFragment },
			{ eUniqueSource_PostVertex,
				eUniqueSource_BloomThresholdFragment },
			{ eUniqueSource_PostVertex, eUniqueSource_BloomBlurFragment },
			{ eUniqueSource_PostVertex,
				eUniqueSource_SceneCompositeFragment },
			{ eUniqueSource_SolidShadowVertex,
				eUniqueSource_SolidShadowGoboFragment },
			{ eUniqueSource_PostVertex,
				eUniqueSource_SceneEffectsCompositeFragment },
			{ eUniqueSource_PostVertex,
				eUniqueSource_ImageTrailAccumFragment },
		};

		static const cVitaGxmForwardShaderSourceIdentity
			gvExpectedIdentities[eVitaGxmForwardProgram_Count][2] = {
			{ { 9408u, UINT64_C(0x5a1254b86658551c) },
			  { 13959u, UINT64_C(0xe81abacb10a4bc1d) } },
			{ { 9529u, UINT64_C(0xf2a140f1bddcc767) },
			  { 15892u, UINT64_C(0xa487eb9673c9d093) } },
			{ { 8798u, UINT64_C(0x533657a0f4aadf1f) },
			  { 9098u, UINT64_C(0xf21244a9f276da4c) } },
			{ { 9408u, UINT64_C(0x5a1254b86658551c) },
			  { 14683u, UINT64_C(0xa747d7df19f1ac48) } },
			{ { 9529u, UINT64_C(0xf2a140f1bddcc767) },
			  { 15971u, UINT64_C(0xdcfc346f13faae0a) } },
			{ { 8950u, UINT64_C(0x8a141fc03593ffe8) },
			  { 9893u, UINT64_C(0x774fed4fe63874f0) } },
			{ { 280u, UINT64_C(0x42eb10507178fca0) },
			  { 368u, UINT64_C(0x535512771fea8c99) } },
			{ { 273u, UINT64_C(0x02e45c8f700c7e56) },
			  { 477u, UINT64_C(0xb33be309f521ec1c) } },
			{ { 273u, UINT64_C(0x02e45c8f700c7e56) },
			  { 441u, UINT64_C(0x704c30eed36980b0) } },
			{ { 273u, UINT64_C(0x02e45c8f700c7e56) },
			  { 307u, UINT64_C(0x23154877718dbd8d) } },
			{ { 9529u, UINT64_C(0xf2a140f1bddcc767) },
			  { 16142u, UINT64_C(0x3c17f9925346ee16) } },
			{ { 273u, UINT64_C(0x02e45c8f700c7e56) },
			  { 2578u, UINT64_C(0xd350036d8056c985) } },
			{ { 273u, UINT64_C(0x02e45c8f700c7e56) },
			  { 1156u, UINT64_C(0x2fa60e0aa3e34ddb) } },
		};

		bool ReplaceSingleSourceText(std::string& asSource,
			const char *apNeedle, const char *apReplacement)
		{
			const std::string::size_type position = asSource.find(apNeedle);
			if(position == std::string::npos) return false;
			if(asSource.find(apNeedle, position + 1) != std::string::npos)
				return false;
			asSource.replace(position, std::strlen(apNeedle), apReplacement);
			return true;
		}

		bool SpecializeStaticGoboConePolicy(std::string& asSource)
		{
			/* Desktop projected gobos replace spotlight cone/falloff attenuation.
			 * Specialize only this assembled permutation so every pre-existing
			 * non-gobo source remains byte-for-byte and cache-key identical. Radial
			 * attenuation stays inside EvaluateLight for all four slots. */
			return ReplaceSingleSourceText(asSource,
				"vec3 diffuseColor,float specularAmount,float specularPower)\n{",
				"vec3 diffuseColor,float specularAmount,float specularPower,\n"
				"float skipCone)\n{") &&
				ReplaceSingleSourceText(asSource,
					"if(directionCone.w>=0.0)\n{",
					"if(directionCone.w>=0.0&&skipCone<0.5)\n{") &&
				ReplaceSingleSourceText(asSource,
					"uLightDirectionCone0,uLightFalloffModes.x,normal,eyeDirection,surfaceDiffuse,\n"
					"specularAmount,specularPower);",
					"uLightDirectionCone0,uLightFalloffModes.x,normal,eyeDirection,surfaceDiffuse,\n"
					"specularAmount,specularPower,\n"
					"(uShadowLightIndex<0.5)?1.0:0.0);") &&
				ReplaceSingleSourceText(asSource,
					"uLightDirectionCone1,uLightFalloffModes.y,normal,eyeDirection,surfaceDiffuse,\n"
					"specularAmount,specularPower);",
					"uLightDirectionCone1,uLightFalloffModes.y,normal,eyeDirection,surfaceDiffuse,\n"
					"specularAmount,specularPower,\n"
					"(uShadowLightIndex>=0.5&&uShadowLightIndex<1.5)?1.0:0.0);") &&
				ReplaceSingleSourceText(asSource,
					"uLightDirectionCone2,uLightFalloffModes.z,normal,eyeDirection,surfaceDiffuse,\n"
					"specularAmount,specularPower);",
					"uLightDirectionCone2,uLightFalloffModes.z,normal,eyeDirection,surfaceDiffuse,\n"
					"specularAmount,specularPower,\n"
					"(uShadowLightIndex>=1.5&&uShadowLightIndex<2.5)?1.0:0.0);") &&
				ReplaceSingleSourceText(asSource,
					"uLightDirectionCone3,uLightFalloffModes.w,normal,eyeDirection,surfaceDiffuse,\n"
					"specularAmount,specularPower);",
					"uLightDirectionCone3,uLightFalloffModes.w,normal,eyeDirection,surfaceDiffuse,\n"
					"specularAmount,specularPower,\n"
					"(uShadowLightIndex>=2.5)?1.0:0.0);");
		}

		bool GetIndices(eVitaGxmForwardProgram aProgram,
			eVitaGxmForwardStage aStage, size_t& alProgramIndex,
			size_t& alStageIndex)
		{
			const int programIndex = static_cast<int>(aProgram);
			if(programIndex < 0 ||
				programIndex >= eVitaGxmForwardProgram_Count)
				return false;
			if(aStage == eVitaGxmForwardStage_Vertex)
				alStageIndex = 0;
			else if(aStage == eVitaGxmForwardStage_Fragment)
				alStageIndex = 1;
			else
				return false;
			alProgramIndex = static_cast<size_t>(programIndex);
			return true;
		}

		class cForwardShaderSourceCatalog
		{
		public:
			cForwardShaderSourceCatalog()
			{
				for(size_t i = 0; i < eUniqueSource_Count; ++i)
				{
					const bool usePrefix =
						gvSourcePieces[i].mbUseCompatibilityPrefix;
					const size_t leaderSize = usePrefix
						? std::strlen(gvSourcePieces[i].mpStageLeader) : 0;
					const size_t prefixSize = usePrefix
						? sizeof(gCompatibilityPrefix) - 1 : 0;
					mvSources[i].reserve(leaderSize + prefixSize +
						std::strlen(gvSourcePieces[i].mpTail));
					if(usePrefix)
					{
						mvSources[i].append(gvSourcePieces[i].mpStageLeader);
						mvSources[i].append(gCompatibilityPrefix);
					}
					mvSources[i].append(gvSourcePieces[i].mpTail);
				}

				if(!SpecializeStaticGoboConePolicy(
					mvSources[eUniqueSource_SolidShadowGoboFragment]))
				{
					mvSources[eUniqueSource_SolidShadowGoboFragment].clear();
				}

				for(size_t program = 0;
					program < eVitaGxmForwardProgram_Count; ++program)
				{
					for(size_t stage = 0; stage < 2; ++stage)
					{
						const std::string& source =
							mvSources[gvProgramSourceSlots[program][stage]];
						const cVitaGxmForwardShaderSourceIdentity& identity =
							gvExpectedIdentities[program][stage];
						mbValid[program][stage] =
							source.size() == identity.mlSourceSize &&
							VitaGxmForwardShaderSourceFnv1a64(source.data(),
								source.size()) == identity.mlFnv1a64;
					}
				}
			}

			const std::string& Get(size_t alProgramIndex,
				size_t alStageIndex) const
			{
				return mvSources[
					gvProgramSourceSlots[alProgramIndex][alStageIndex]];
			}

			bool IsValid(size_t alProgramIndex, size_t alStageIndex) const
			{
				return mbValid[alProgramIndex][alStageIndex];
			}

		private:
			std::string mvSources[eUniqueSource_Count];
			bool mbValid[eVitaGxmForwardProgram_Count][2];
		};

		const cForwardShaderSourceCatalog& GetCatalog()
		{
			static const cForwardShaderSourceCatalog catalog;
			return catalog;
		}
	}

	uint64_t VitaGxmForwardShaderSourceFnv1a64(
		const char *apSource, size_t alSourceSize)
	{
		if(apSource == NULL && alSourceSize != 0) return 0;
		uint64_t hash = UINT64_C(14695981039346656037);
		for(size_t i = 0; i < alSourceSize; ++i)
		{
			hash ^= static_cast<unsigned char>(apSource[i]);
			hash *= UINT64_C(1099511628211);
		}
		return hash;
	}

	const cVitaGxmForwardShaderSourceIdentity *
		VitaGxmGetForwardShaderSourceIdentity(
			eVitaGxmForwardProgram aProgram, eVitaGxmForwardStage aStage)
	{
		size_t programIndex = 0;
		size_t stageIndex = 0;
		if(!GetIndices(aProgram, aStage, programIndex, stageIndex))
			return NULL;
		return &gvExpectedIdentities[programIndex][stageIndex];
	}

	bool VitaGxmGetForwardShaderSource(
		eVitaGxmForwardProgram aProgram, eVitaGxmForwardStage aStage,
		cVitaGxmForwardShaderSourceView& aView)
	{
		aView = cVitaGxmForwardShaderSourceView();
		size_t programIndex = 0;
		size_t stageIndex = 0;
		if(!GetIndices(aProgram, aStage, programIndex, stageIndex))
			return false;

		const cForwardShaderSourceCatalog& catalog = GetCatalog();
		if(!catalog.IsValid(programIndex, stageIndex)) return false;
		const std::string& source = catalog.Get(programIndex, stageIndex);
		const cVitaGxmForwardShaderSourceIdentity& identity =
			gvExpectedIdentities[programIndex][stageIndex];
		aView.mpSource = source.c_str();
		aView.mlSourceSize = source.size();
		aView.mlExpectedFnv1a64 = identity.mlFnv1a64;
		return true;
	}
}
