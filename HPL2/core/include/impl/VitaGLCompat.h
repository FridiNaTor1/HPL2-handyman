/*
 * Small OpenGL compatibility surface for the diagnostic PS Vita renderer.
 *
 * HPL2's OpenGL backend predates core names for many ARB/EXT entry points.
 * vitaGL exposes the corresponding core entry points, but intentionally does
 * not emulate desktop-only features such as MRT or 3D textures.  Keep those
 * limitations explicit in the call sites; this header only supplies spelling
 * aliases and conservative capability flags.
 */
#ifndef HPL_VITAGL_COMPAT_H
#define HPL_VITAGL_COMPAT_H

#include <vitaGL.h>

// Stable attribute locations shared by HPL2's Vita shaders and both OpenGL
// vertex-buffer implementations.  vitaGL cannot infer GLSL 1.20's legacy
// gl_Vertex/gl_Normal/etc. arrays for a custom program, so those shaders use
// explicit attributes bound to this small, deterministic ABI before linking.
enum eHplVitaVertexAttribute
{
	eHplVitaVertexAttribute_Position = 0,
	eHplVitaVertexAttribute_Normal = 1,
	eHplVitaVertexAttribute_Color = 2,
	eHplVitaVertexAttribute_Texture0 = 3,
	eHplVitaVertexAttribute_Tangent = 4,
	eHplVitaVertexAttribute_Count = 5
};

static_assert(eHplVitaVertexAttribute_Position == 0 &&
	eHplVitaVertexAttribute_Tangent + 1 == eHplVitaVertexAttribute_Count,
	"Vita shader and vertex-buffer attribute ABI changed");

#define GLEW_OK 0
#define GLEW_ARB_debug_output 0
#define GLEW_ARB_fragment_program 0
#define GLEW_ARB_fragment_shader 1
#define GLEW_ARB_multisample 0
#define GLEW_ARB_multitexture 1
#define GLEW_ARB_texture_compression 1
#define GLEW_ARB_texture_float 0
#define GLEW_ARB_texture_rectangle 0
#define GLEW_ARB_vertex_buffer_object 1
#define GLEW_ATI_fragment_shader 0
#define GLEW_ATI_separate_stencil 1
#define GLEW_ATI_shader_texture_lod 0
#define GLEW_EXT_blend_func_separate 1
#define GLEW_EXT_framebuffer_object 1
#define GLEW_EXT_gpu_shader4 0
#define GLEW_EXT_packed_depth_stencil 1
#define GLEW_EXT_stencil_two_side 0
#define GLEW_EXT_texture_compression_s3tc 1
#define GLEW_EXT_texture_filter_anisotropic 1
#define GLEW_NV_vertex_program3 0
#define GLEW_SGIS_generate_mipmap 1

static inline GLenum glewInit(void) { return GLEW_OK; }
static inline const GLubyte* glewGetErrorString(GLenum)
{
	return reinterpret_cast<const GLubyte*>("vitaGL compatibility layer");
}

/* Extension entry points used by the legacy renderer. */
#define glActiveTextureARB glActiveTexture
#define glBeginQueryARB glBeginQuery
#define glBindBufferARB glBindBuffer
#define glBindFramebufferEXT glBindFramebuffer
#define glBindRenderbufferEXT glBindRenderbuffer
#define glBlendFuncSeparateEXT glBlendFuncSeparate
#define glBufferDataARB glBufferData
#define glCheckFramebufferStatusEXT glCheckFramebufferStatus
#define glClientActiveTextureARB glClientActiveTexture
#define glCompressedTexImage2DARB glCompressedTexImage2D
#define glDeleteBuffersARB glDeleteBuffers
#define glDeleteFramebuffersEXT glDeleteFramebuffers
#define glDeleteQueriesARB glDeleteQueries
#define glDeleteRenderbuffersEXT glDeleteRenderbuffers
#define glEndQueryARB glEndQuery
#define glFramebufferRenderbufferEXT glFramebufferRenderbuffer
#define glFramebufferTexture2DEXT glFramebufferTexture2D
#define glGenBuffersARB glGenBuffers
#define glGenFramebuffersEXT glGenFramebuffers
#define glGenQueriesARB glGenQueries
#define glGenRenderbuffersEXT glGenRenderbuffers
#define glGenerateMipmapEXT glGenerateMipmap
#define glGetQueryObjectivARB glGetQueryObjectiv
#define glMultiTexCoord2fARB glMultiTexCoord2f
#define glRenderbufferStorageEXT glRenderbufferStorage
#define glStencilOpSeparateATI glStencilOpSeparate

// ATI_separate_stencil takes front/back functions, unlike the core entry
// point's face/function pair. Preserve the legacy call semantics explicitly.
static inline void hplVitaStencilFuncSeparateATI(GLenum frontFunc,
	GLenum backFunc, GLint ref, GLuint mask)
{
	glStencilFuncSeparate(GL_FRONT, frontFunc, ref, mask);
	glStencilFuncSeparate(GL_BACK, backFunc, ref, mask);
}
#define glStencilFuncSeparateATI hplVitaStencilFuncSeparateATI

/* vitaGL's fixed-function compatibility accepts two texture coordinates. */
static inline void hplVitaTexCoord3f(GLfloat s, GLfloat t, GLfloat)
{
	glTexCoord2f(s, t);
}
static inline void hplVitaMultiTexCoord3f(GLenum target, GLfloat s, GLfloat t,
	GLfloat)
{
	glMultiTexCoord2f(target, s, t);
}
#define glTexCoord3f hplVitaTexCoord3f
#define glMultiTexCoord3fARB hplVitaMultiTexCoord3f

/* Secondary colors are not exposed by vitaGL and are unused by Simple. */
static inline void hplVitaSecondaryColorPointer(GLint, GLenum, GLsizei,
	const GLvoid*) {}
#define glSecondaryColorPointerEXT hplVitaSecondaryColorPointer
static inline void hplVitaActiveStencilFace(GLenum) {}
#define glActiveStencilFaceEXT hplVitaActiveStencilFace

/* ARB/EXT token spellings. */
#define GL_ADD_SIGNED_ARB GL_ADD_SIGNED
#define GL_ARRAY_BUFFER_ARB GL_ARRAY_BUFFER
#define GL_BGRA_EXT GL_BGRA
#define GL_BGR_EXT GL_BGR
#define GL_COLOR_ATTACHMENT0_EXT GL_COLOR_ATTACHMENT0
#define GL_COMBINE_ALPHA_ARB GL_COMBINE_ALPHA
#define GL_COMBINE_ARB GL_COMBINE
#define GL_COMBINE_RGB_ARB GL_COMBINE_RGB
#define GL_CONSTANT_ARB GL_CONSTANT
#define GL_DECR_WRAP_EXT GL_DECR_WRAP
#define GL_DEPTH24_STENCIL8_EXT GL_DEPTH24_STENCIL8
#define GL_DEPTH_ATTACHMENT_EXT GL_DEPTH_ATTACHMENT
#define GL_DYNAMIC_DRAW_ARB GL_DYNAMIC_DRAW
#define GL_ELEMENT_ARRAY_BUFFER_ARB GL_ELEMENT_ARRAY_BUFFER
#define GL_FRAMEBUFFER_COMPLETE_EXT GL_FRAMEBUFFER_COMPLETE
#define GL_FRAMEBUFFER_EXT GL_FRAMEBUFFER
#define GL_INCR_WRAP_EXT GL_INCR_WRAP
#define GL_INTERPOLATE_ARB GL_INTERPOLATE
#define GL_MAX_COLOR_ATTACHMENTS_EXT GL_MAX_COLOR_ATTACHMENTS
#define GL_MAX_TEXTURE_COORDS_ARB GL_MAX_TEXTURE_COORDS
#define GL_MAX_TEXTURE_IMAGE_UNITS_ARB GL_MAX_TEXTURE_IMAGE_UNITS
#define GL_OPERAND0_ALPHA_ARB GL_OPERAND0_ALPHA
#define GL_OPERAND0_RGB_ARB GL_OPERAND0_RGB
#define GL_OPERAND1_ALPHA_ARB GL_OPERAND1_ALPHA
#define GL_OPERAND1_RGB_ARB GL_OPERAND1_RGB
#define GL_OPERAND2_ALPHA_ARB GL_OPERAND2_ALPHA
#define GL_OPERAND2_RGB_ARB GL_OPERAND2_RGB
#define GL_PREVIOUS_ARB GL_PREVIOUS
#define GL_PRIMARY_COLOR_ARB GL_PRIMARY_COLOR
#define GL_QUERY_RESULT_ARB GL_QUERY_RESULT
#define GL_QUERY_RESULT_AVAILABLE_ARB GL_QUERY_RESULT_AVAILABLE
#define GL_RENDERBUFFER_EXT GL_RENDERBUFFER
#define GL_RGBA16F_ARB GL_RGBA16F
#define GL_RGB_SCALE_ARB GL_RGB_SCALE
#define GL_SAMPLES_PASSED_ARB GL_SAMPLES_PASSED
#define GL_SOURCE0_ALPHA_ARB GL_SRC0_ALPHA
#define GL_SOURCE0_RGB_ARB GL_SRC0_RGB
#define GL_SOURCE1_ALPHA_ARB GL_SRC1_ALPHA
#define GL_SOURCE1_RGB_ARB GL_SRC1_RGB
#define GL_SOURCE2_ALPHA_ARB GL_SRC2_ALPHA
#define GL_SOURCE2_RGB_ARB GL_SRC2_RGB
#define GL_STATIC_DRAW_ARB GL_STATIC_DRAW
#define GL_STENCIL_ATTACHMENT_EXT GL_STENCIL_ATTACHMENT
#define GL_STENCIL_INDEX8_EXT GL_STENCIL_INDEX8
#define GL_STREAM_DRAW_ARB GL_STREAM_DRAW
#define GL_SUBTRACT_ARB GL_SUBTRACT
#define GL_TEXTURE0_ARB GL_TEXTURE0
#define GL_TEXTURE1_ARB GL_TEXTURE1
#define GL_TEXTURE2_ARB GL_TEXTURE2
#define GL_TEXTURE3_ARB GL_TEXTURE3
#define GL_TEXTURE4_ARB GL_TEXTURE4
#define GL_TEXTURE_CUBE_MAP_ARB GL_TEXTURE_CUBE_MAP
#define GL_TEXTURE_CUBE_MAP_POSITIVE_X_ARB GL_TEXTURE_CUBE_MAP_POSITIVE_X

/* Tokens intentionally unsupported by vitaGL, retained for compilation only. */
#ifndef GL_ALPHA16F_ARB
#define GL_ALPHA16F_ARB 0x881C
#define GL_ALPHA32F_ARB 0x8816
#define GL_LUMINANCE16F_ARB 0x881E
#define GL_LUMINANCE32F_ARB 0x8818
#define GL_LUMINANCE_ALPHA16F_ARB 0x881F
#define GL_LUMINANCE_ALPHA32F_ARB 0x8819
#define GL_RGB16F_ARB 0x881B
#define GL_RGB32F_ARB 0x8815
#define GL_RGBA32F_ARB 0x8814
#endif
#ifndef GL_CLAMP_TO_BORDER
#define GL_CLAMP_TO_BORDER 0x812D
#endif
#ifndef GL_COMPARE_R_TO_TEXTURE
#define GL_COMPARE_R_TO_TEXTURE 0x884E
#define GL_TEXTURE_COMPARE_MODE 0x884C
#define GL_TEXTURE_COMPARE_FUNC 0x884D
#endif
#ifndef GL_DOT3_RGB_ARB
#define GL_DOT3_RGB_ARB 0x86AE
#define GL_DOT3_RGBA_ARB 0x86AF
#endif
#ifndef GL_MAX_DRAW_BUFFERS
#define GL_MAX_DRAW_BUFFERS 0x8824
#endif
#ifndef GL_FRAMEBUFFER_UNSUPPORTED_EXT
#define GL_FRAMEBUFFER_UNSUPPORTED_EXT 0x8CDD
#define GL_FRAMEBUFFER_INCOMPLETE_ATTACHMENT_EXT 0x8CD6
#define GL_FRAMEBUFFER_INCOMPLETE_DIMENSIONS_EXT 0x8CD9
#define GL_FRAMEBUFFER_INCOMPLETE_DRAW_BUFFER_EXT 0x8CDB
#define GL_FRAMEBUFFER_INCOMPLETE_FORMATS_EXT 0x8CDA
#define GL_FRAMEBUFFER_INCOMPLETE_MISSING_ATTACHMENT_EXT 0x8CD7
#define GL_FRAMEBUFFER_INCOMPLETE_READ_BUFFER_EXT 0x8CDC
#endif
#ifndef GL_MULTISAMPLE_ARB
#define GL_MULTISAMPLE_ARB 0x809D
#endif
#ifndef GL_SECONDARY_COLOR_ARRAY
#define GL_SECONDARY_COLOR_ARRAY 0x845E
#endif
#ifndef GL_INDEX_ARRAY
#define GL_INDEX_ARRAY 0x8077
#define GL_EDGE_FLAG_ARRAY 0x8079
#endif
#ifndef GL_STENCIL_TEST_TWO_SIDE_EXT
#define GL_STENCIL_TEST_TWO_SIDE_EXT 0x8910
#endif
#ifndef GL_TEXTURE_3D
#define GL_TEXTURE_3D 0x806F
#define GL_TEXTURE_WRAP_R 0x8072
#endif
#ifndef GL_TEXTURE_RECTANGLE_NV
#define GL_TEXTURE_RECTANGLE_NV 0x84F5
#endif
#ifndef GL_STENCIL_INDEX1_EXT
#define GL_STENCIL_INDEX1_EXT 0x8D46
#define GL_STENCIL_INDEX4_EXT 0x8D47
#define GL_STENCIL_INDEX16_EXT 0x8D49
#endif

#endif
