if(NOT DEFINED HPL2_VITAGL_SOURCE_DIR OR
        HPL2_VITAGL_SOURCE_DIR STREQUAL "")
    message(FATAL_ERROR "HPL2_VITAGL_SOURCE_DIR is required")
endif()
if(NOT DEFINED HPL2_VITASHARK_SOURCE_DIR OR
        HPL2_VITASHARK_SOURCE_DIR STREQUAL "")
    message(FATAL_ERROR "HPL2_VITASHARK_SOURCE_DIR is required")
endif()

# vitaShaRK v1.5 assumes sceShaccCgCompileProgram always returns an output
# object.  On an unsupported compiler/runtime combination it may return NULL;
# the wrapper then dereferences address zero before vitaGL can report the
# failed shader.  Preserve a non-NULL failed output for its diagnostics, but
# make a NULL output and a missing/empty program an ordinary failed compile.
set(HPL2_VITASHARK_SOURCE
    "${HPL2_VITASHARK_SOURCE_DIR}/source/vitashark.c")
if(NOT EXISTS "${HPL2_VITASHARK_SOURCE}")
    message(FATAL_ERROR
        "Pinned vitaShaRK source is missing: ${HPL2_VITASHARK_SOURCE}")
endif()
file(READ "${HPL2_VITASHARK_SOURCE}" HPL2_VITASHARK_CONTENT)
set(HPL2_VITASHARK_OUTPUT_GUARD_ORIGINAL [=[
	shark_output = sceShaccCgCompileProgram(&shark_options, &shark_callbacks, 0);
	// Executing logging
	if (shark_log_cb) {
		for (int i = 0; i < shark_output->diagnosticCount; ++i) {
			const SceShaccCgDiagnosticMessage *log = &shark_output->diagnostics[i];
			shark_log_cb(log->message, log->level, log->location ? log->location->lineNumber : -1);
		}
	}
	
	// Returning output
	if (shark_output->programData) *size = shark_output->programSize;
	return (SceGxmProgram *)shark_output->programData;
]=])
set(HPL2_VITASHARK_OUTPUT_GUARD_PATCHED [=[
	shark_output = sceShaccCgCompileProgram(&shark_options, &shark_callbacks, 0);
	if (!shark_output) {
		*size = 0;
		return NULL;
	}

	// Executing logging
	if (shark_log_cb && shark_output->diagnostics) {
		for (int i = 0; i < shark_output->diagnosticCount; ++i) {
			const SceShaccCgDiagnosticMessage *log = &shark_output->diagnostics[i];
			shark_log_cb(log->message, log->level, log->location ? log->location->lineNumber : -1);
		}
	}
	
	// Returning output
	if (!shark_output->programData || !shark_output->programSize) {
		*size = 0;
		return NULL;
	}
	*size = shark_output->programSize;
	return (SceGxmProgram *)shark_output->programData;
]=])
string(FIND "${HPL2_VITASHARK_CONTENT}"
    "${HPL2_VITASHARK_OUTPUT_GUARD_ORIGINAL}"
    HPL2_VITASHARK_OUTPUT_GUARD_ORIGINAL_POS)
string(FIND "${HPL2_VITASHARK_CONTENT}"
    "${HPL2_VITASHARK_OUTPUT_GUARD_PATCHED}"
    HPL2_VITASHARK_OUTPUT_GUARD_PATCHED_POS)
if(NOT HPL2_VITASHARK_OUTPUT_GUARD_ORIGINAL_POS EQUAL -1)
    if(NOT HPL2_VITASHARK_OUTPUT_GUARD_PATCHED_POS EQUAL -1)
        message(FATAL_ERROR
            "Pinned vitaShaRK contains both guarded and unguarded output anchors")
    endif()
    string(REPLACE "${HPL2_VITASHARK_OUTPUT_GUARD_ORIGINAL}"
        "${HPL2_VITASHARK_OUTPUT_GUARD_PATCHED}"
        HPL2_VITASHARK_CONTENT "${HPL2_VITASHARK_CONTENT}")
    file(WRITE "${HPL2_VITASHARK_SOURCE}" "${HPL2_VITASHARK_CONTENT}")
    message(STATUS "Patched pinned vitaShaRK null compile-output guard")
elseif(HPL2_VITASHARK_OUTPUT_GUARD_PATCHED_POS EQUAL -1)
    message(FATAL_ERROR
        "Pinned vitaShaRK compile-output anchor changed; refusing an unsafe patch")
endif()

file(READ "${HPL2_VITASHARK_SOURCE}" HPL2_VITASHARK_PATCHED_CONTENT)
foreach(HPL2_VITASHARK_GUARD_REQUIRED IN ITEMS
        "if (!shark_output)"
        "if (shark_log_cb && shark_output->diagnostics)"
        "if (!shark_output->programData || !shark_output->programSize)"
        "*size = 0;")
    string(FIND "${HPL2_VITASHARK_PATCHED_CONTENT}"
        "${HPL2_VITASHARK_GUARD_REQUIRED}"
        HPL2_VITASHARK_GUARD_REQUIRED_POS)
    if(HPL2_VITASHARK_GUARD_REQUIRED_POS EQUAL -1)
        message(FATAL_ERROR
            "Pinned vitaShaRK compile-output safety anchor is missing: ${HPL2_VITASHARK_GUARD_REQUIRED}")
    endif()
endforeach()

set(HPL2_VITAGL_VGL_SOURCE
    "${HPL2_VITAGL_SOURCE_DIR}/source/vgl.c")
if(NOT EXISTS "${HPL2_VITAGL_VGL_SOURCE}")
    message(FATAL_ERROR
        "Pinned vitaGL source is missing: ${HPL2_VITAGL_VGL_SOURCE}")
endif()

file(READ "${HPL2_VITAGL_VGL_SOURCE}" HPL2_VITAGL_VGL_CONTENT)

# vitaGL r1430 declares one blit stream, but its chained assignment writes a
# nonexistent second element before passing a count of one to the shader
# patcher. Keep the one-stream declaration and initialize only that element.
set(HPL2_VITAGL_BLIT_STREAM_OOB
    "blit_streams[0].indexSource = blit_streams[1].indexSource = SCE_GXM_INDEX_SOURCE_INDEX_16BIT;")
set(HPL2_VITAGL_BLIT_STREAM_FIXED
    "blit_streams[0].indexSource = SCE_GXM_INDEX_SOURCE_INDEX_16BIT;")

string(FIND "${HPL2_VITAGL_VGL_CONTENT}"
    "SceGxmVertexStream blit_streams[1];"
    HPL2_VITAGL_BLIT_STREAM_DECLARATION)
if(HPL2_VITAGL_BLIT_STREAM_DECLARATION EQUAL -1)
    message(FATAL_ERROR
        "Pinned vitaGL blit-stream declaration changed; refusing an unsafe patch")
endif()

string(FIND "${HPL2_VITAGL_VGL_CONTENT}"
    "${HPL2_VITAGL_BLIT_STREAM_OOB}" HPL2_VITAGL_BLIT_STREAM_OOB_POS)
string(FIND "${HPL2_VITAGL_VGL_CONTENT}"
    "${HPL2_VITAGL_BLIT_STREAM_FIXED}" HPL2_VITAGL_BLIT_STREAM_FIXED_POS)

if(NOT HPL2_VITAGL_BLIT_STREAM_OOB_POS EQUAL -1)
    if(NOT HPL2_VITAGL_BLIT_STREAM_FIXED_POS EQUAL -1)
        message(FATAL_ERROR
            "Pinned vitaGL contains both patched and unpatched blit-stream anchors")
    endif()
    string(REPLACE "${HPL2_VITAGL_BLIT_STREAM_OOB}"
        "${HPL2_VITAGL_BLIT_STREAM_FIXED}"
        HPL2_VITAGL_VGL_CONTENT "${HPL2_VITAGL_VGL_CONTENT}")
    file(WRITE "${HPL2_VITAGL_VGL_SOURCE}" "${HPL2_VITAGL_VGL_CONTENT}")
    message(STATUS "Patched pinned vitaGL one-stream blit initialization")
elseif(HPL2_VITAGL_BLIT_STREAM_FIXED_POS EQUAL -1)
    message(FATAL_ERROR
        "Pinned vitaGL blit-stream initializer changed; refusing an unsafe patch")
endif()

file(READ "${HPL2_VITAGL_VGL_SOURCE}" HPL2_VITAGL_VGL_PATCHED_CONTENT)
string(FIND "${HPL2_VITAGL_VGL_PATCHED_CONTENT}"
    "blit_streams[1].indexSource" HPL2_VITAGL_BLIT_STREAM_OOB_REMAINING)
if(NOT HPL2_VITAGL_BLIT_STREAM_OOB_REMAINING EQUAL -1)
    message(FATAL_ERROR "Pinned vitaGL blit-stream out-of-bounds write remains")
endif()

# HPL2 changes vitaGL's generated fixed-function shader source below.  The
# pinned revision's cache contract requires a version bump for any such
# change, otherwise an old v28 GXP can be loaded under a new source identity.
# Reserve v29 for this pinned, extension-free HPL2 variant.  Patch the fetched
# dependency only and fail closed if upstream changes either version anchor.
set(HPL2_VITAGL_SHARED_HEADER
    "${HPL2_VITAGL_SOURCE_DIR}/source/shared.h")
if(NOT EXISTS "${HPL2_VITAGL_SHARED_HEADER}")
    message(FATAL_ERROR
        "Pinned vitaGL shared header is missing: ${HPL2_VITAGL_SHARED_HEADER}")
endif()
file(READ "${HPL2_VITAGL_SHARED_HEADER}" HPL2_VITAGL_SHARED_CONTENT)
set(HPL2_VITAGL_FFP_CACHE_MAGIC_ORIGINAL
    "#define FFP_SHADER_CACHE_MAGIC 28 // This must be increased whenever ffp shader sources or shader mask/combiner mask changes")
set(HPL2_VITAGL_FFP_CACHE_MAGIC_PATCHED
    "#define FFP_SHADER_CACHE_MAGIC 29 // HPL2 extension-free FFP source revision; bump whenever shader source or identity changes")
string(FIND "${HPL2_VITAGL_SHARED_CONTENT}"
    "${HPL2_VITAGL_FFP_CACHE_MAGIC_ORIGINAL}"
    HPL2_VITAGL_FFP_CACHE_MAGIC_ORIGINAL_POS)
string(FIND "${HPL2_VITAGL_SHARED_CONTENT}"
    "${HPL2_VITAGL_FFP_CACHE_MAGIC_PATCHED}"
    HPL2_VITAGL_FFP_CACHE_MAGIC_PATCHED_POS)
if(NOT HPL2_VITAGL_FFP_CACHE_MAGIC_ORIGINAL_POS EQUAL -1)
    if(NOT HPL2_VITAGL_FFP_CACHE_MAGIC_PATCHED_POS EQUAL -1)
        message(FATAL_ERROR
            "Pinned vitaGL contains both upstream and HPL2 FFP cache versions")
    endif()
    string(REPLACE "${HPL2_VITAGL_FFP_CACHE_MAGIC_ORIGINAL}"
        "${HPL2_VITAGL_FFP_CACHE_MAGIC_PATCHED}"
        HPL2_VITAGL_SHARED_CONTENT "${HPL2_VITAGL_SHARED_CONTENT}")
    file(WRITE "${HPL2_VITAGL_SHARED_HEADER}"
        "${HPL2_VITAGL_SHARED_CONTENT}")
    message(STATUS "Bumped pinned HPL2 vitaGL FFP shader cache to v29")
elseif(HPL2_VITAGL_FFP_CACHE_MAGIC_PATCHED_POS EQUAL -1)
    message(FATAL_ERROR
        "Pinned vitaGL FFP cache version changed; refusing an unsafe shader-cache reuse")
endif()

file(READ "${HPL2_VITAGL_SHARED_HEADER}"
    HPL2_VITAGL_SHARED_PATCHED_CONTENT)
string(REGEX MATCHALL
    "#define[ \t]+FFP_SHADER_CACHE_MAGIC[ \t]+[0-9]+"
    HPL2_VITAGL_FFP_CACHE_MAGIC_DEFINITIONS
    "${HPL2_VITAGL_SHARED_PATCHED_CONTENT}")
list(LENGTH HPL2_VITAGL_FFP_CACHE_MAGIC_DEFINITIONS
    HPL2_VITAGL_FFP_CACHE_MAGIC_DEFINITION_COUNT)
if(NOT HPL2_VITAGL_FFP_CACHE_MAGIC_DEFINITION_COUNT EQUAL 1)
    message(FATAL_ERROR
        "Pinned vitaGL must define exactly one FFP shader cache version")
endif()
string(FIND "${HPL2_VITAGL_SHARED_PATCHED_CONTENT}"
    "${HPL2_VITAGL_FFP_CACHE_MAGIC_PATCHED}"
    HPL2_VITAGL_FFP_CACHE_MAGIC_VERIFIED_POS)
if(HPL2_VITAGL_FFP_CACHE_MAGIC_VERIFIED_POS EQUAL -1)
    message(FATAL_ERROR
        "Pinned HPL2 vitaGL FFP shader cache is not exactly v29")
endif()

# The root and stage directories must continue to derive from the same macro
# as the per-shader identities in ffp.c.  Exact anchors make a future upstream
# path split a configure-time error rather than a silent cache collision.
foreach(HPL2_VITAGL_FFP_CACHE_ROOT_REQUIRED IN ITEMS
        "sprintf(fname, \"ux0:data/shader_cache/v%d\", FFP_SHADER_CACHE_MAGIC);"
        "sprintf(fname, \"ux0:data/shader_cache/v%d/v\", FFP_SHADER_CACHE_MAGIC);"
        "sprintf(fname, \"ux0:data/shader_cache/v%d/f\", FFP_SHADER_CACHE_MAGIC);")
    string(FIND "${HPL2_VITAGL_VGL_PATCHED_CONTENT}"
        "${HPL2_VITAGL_FFP_CACHE_ROOT_REQUIRED}"
        HPL2_VITAGL_FFP_CACHE_ROOT_REQUIRED_POS)
    if(HPL2_VITAGL_FFP_CACHE_ROOT_REQUIRED_POS EQUAL -1)
        message(FATAL_ERROR
            "Pinned vitaGL FFP cache path no longer uses the shared cache version: ${HPL2_VITAGL_FFP_CACHE_ROOT_REQUIRED}")
    endif()
endforeach()

# POSTPONED mode intentionally defers GLSL translation until link time. The
# pinned revision restores the semantic mode and frees the temporary attribute
# map after compiling the pair, but then marks the program linked without
# checking whether either runtime compilation actually produced a GXM program.
# Fail unlinked before any null program is inspected by the linker.
set(HPL2_VITAGL_CUSTOM_SHADER_SOURCE
    "${HPL2_VITAGL_SOURCE_DIR}/source/custom_shaders.c")
if(NOT EXISTS "${HPL2_VITAGL_CUSTOM_SHADER_SOURCE}")
    message(FATAL_ERROR
        "Pinned vitaGL shader source is missing: ${HPL2_VITAGL_CUSTOM_SHADER_SOURCE}")
endif()
file(READ "${HPL2_VITAGL_CUSTOM_SHADER_SOURCE}"
    HPL2_VITAGL_CUSTOM_SHADER_CONTENT)

set(HPL2_VITAGL_LINK_GUARD_ORIGINAL [=[
		glsl_sema_mode = VGL_MODE_POSTPONED;
	}

	if (p->status == PROG_LINKED) {
]=])
set(HPL2_VITAGL_LINK_GUARD_PATCHED [=[
		glsl_sema_mode = VGL_MODE_POSTPONED;
	}

	// HPL2: deferred runtime compilation can fail without a GXM program.
	if (!p->vshader->prog || !p->fshader->prog) {
		p->status = PROG_UNLINKED;
		vgl_log("%s:%d: %s: Deferred shader compilation failed; program remains unlinked.\n", __FILE__, __LINE__, __func__);
		return;
	}

	if (p->status == PROG_LINKED) {
]=])
string(FIND "${HPL2_VITAGL_CUSTOM_SHADER_CONTENT}"
    "${HPL2_VITAGL_LINK_GUARD_ORIGINAL}" HPL2_VITAGL_LINK_GUARD_ORIGINAL_POS)
string(FIND "${HPL2_VITAGL_CUSTOM_SHADER_CONTENT}"
    "${HPL2_VITAGL_LINK_GUARD_PATCHED}" HPL2_VITAGL_LINK_GUARD_PATCHED_POS)
if(NOT HPL2_VITAGL_LINK_GUARD_ORIGINAL_POS EQUAL -1)
    if(NOT HPL2_VITAGL_LINK_GUARD_PATCHED_POS EQUAL -1)
        message(FATAL_ERROR
            "Pinned vitaGL contains both guarded and unguarded link anchors")
    endif()
    string(REPLACE "${HPL2_VITAGL_LINK_GUARD_ORIGINAL}"
        "${HPL2_VITAGL_LINK_GUARD_PATCHED}"
        HPL2_VITAGL_CUSTOM_SHADER_CONTENT
        "${HPL2_VITAGL_CUSTOM_SHADER_CONTENT}")
    file(WRITE "${HPL2_VITAGL_CUSTOM_SHADER_SOURCE}"
        "${HPL2_VITAGL_CUSTOM_SHADER_CONTENT}")
    message(STATUS "Patched pinned vitaGL deferred shader link failure guard")
elseif(HPL2_VITAGL_LINK_GUARD_PATCHED_POS EQUAL -1)
    message(FATAL_ERROR
        "Pinned vitaGL deferred-link anchor changed; refusing an unsafe patch")
endif()

file(READ "${HPL2_VITAGL_CUSTOM_SHADER_SOURCE}"
    HPL2_VITAGL_CUSTOM_SHADER_PATCHED_CONTENT)
foreach(HPL2_VITAGL_LINK_GUARD_REQUIRED IN ITEMS
        "vgl_free(p->glsl_attr_map);"
        "glsl_sema_mode = VGL_MODE_POSTPONED;"
        "if (!p->vshader->prog || !p->fshader->prog)"
        "p->status = PROG_UNLINKED;"
        "Deferred shader compilation failed; program remains unlinked.")
    string(FIND "${HPL2_VITAGL_CUSTOM_SHADER_PATCHED_CONTENT}"
        "${HPL2_VITAGL_LINK_GUARD_REQUIRED}"
        HPL2_VITAGL_LINK_GUARD_REQUIRED_POS)
    if(HPL2_VITAGL_LINK_GUARD_REQUIRED_POS EQUAL -1)
        message(FATAL_ERROR
            "Pinned vitaGL deferred-link safety anchor is missing: ${HPL2_VITAGL_LINK_GUARD_REQUIRED}")
    endif()
endforeach()

# Deferred compilation happens in glLinkProgram, while HPL asks for the
# program info log on failure.  The pinned implementation always reports an
# empty program log even when HAVE_SHARK_LOG retained useful per-shader
# diagnostics.  In debug-preview builds expose those bounded strings through
# the standard program log API so they reach hpl.log.
file(READ "${HPL2_VITAGL_CUSTOM_SHADER_SOURCE}"
    HPL2_VITAGL_CUSTOM_SHADER_CONTENT)
set(HPL2_VITAGL_PROGRAM_LOG_ORIGINAL [=[
void glGetProgramInfoLog(GLuint program, GLsizei maxLength, GLsizei *length, GLchar *infoLog) {
	THREAD_SAFE()

	if (length)
		*length = 0;
}
]=])
set(HPL2_VITAGL_PROGRAM_LOG_PATCHED [=[
void glGetProgramInfoLog(GLuint progr, GLsizei maxLength, GLsizei *length, GLchar *infoLog) {
	THREAD_SAFE()

	if (length)
		*length = 0;
#ifdef HAVE_SHARK_LOG
	if (!infoLog || maxLength <= 0)
		return;
	program *p = &progs[progr - 1];
	const char *vlog = p->vshader ? p->vshader->log : NULL;
	const char *flog = p->fshader ? p->fshader->log : NULL;
	int written;
	if (vlog && flog)
		written = snprintf(infoLog, maxLength, "Vertex shader:\n%s\nFragment shader:\n%s", vlog, flog);
	else if (vlog)
		written = snprintf(infoLog, maxLength, "Vertex shader:\n%s", vlog);
	else if (flog)
		written = snprintf(infoLog, maxLength, "Fragment shader:\n%s", flog);
	else {
		infoLog[0] = 0;
		return;
	}
	if (length && written > 0)
		*length = written < maxLength ? written : maxLength - 1;
#endif
}
]=])
string(FIND "${HPL2_VITAGL_CUSTOM_SHADER_CONTENT}"
    "${HPL2_VITAGL_PROGRAM_LOG_ORIGINAL}"
    HPL2_VITAGL_PROGRAM_LOG_ORIGINAL_POS)
string(FIND "${HPL2_VITAGL_CUSTOM_SHADER_CONTENT}"
    "${HPL2_VITAGL_PROGRAM_LOG_PATCHED}"
    HPL2_VITAGL_PROGRAM_LOG_PATCHED_POS)
if(NOT HPL2_VITAGL_PROGRAM_LOG_ORIGINAL_POS EQUAL -1)
    if(NOT HPL2_VITAGL_PROGRAM_LOG_PATCHED_POS EQUAL -1)
        message(FATAL_ERROR
            "Pinned vitaGL contains both empty and diagnostic program-log anchors")
    endif()
    string(REPLACE "${HPL2_VITAGL_PROGRAM_LOG_ORIGINAL}"
        "${HPL2_VITAGL_PROGRAM_LOG_PATCHED}"
        HPL2_VITAGL_CUSTOM_SHADER_CONTENT
        "${HPL2_VITAGL_CUSTOM_SHADER_CONTENT}")
elseif(HPL2_VITAGL_PROGRAM_LOG_PATCHED_POS EQUAL -1)
    message(FATAL_ERROR
        "Pinned vitaGL program-log anchor changed; refusing an unsafe patch")
endif()

set(HPL2_VITAGL_PROGRAM_LOG_LENGTH_ORIGINAL [=[
	case GL_INFO_LOG_LENGTH:
		*params = 0;
		break;
	case GL_PROGRAM_BINARY_LENGTH:
]=])
set(HPL2_VITAGL_PROGRAM_LOG_LENGTH_PATCHED [=[
	case GL_INFO_LOG_LENGTH:
#ifdef HAVE_SHARK_LOG
		*params = 0;
		if (p->vshader && p->vshader->log)
			*params += strlen("Vertex shader:\n") + strlen(p->vshader->log) + 1;
		if (p->fshader && p->fshader->log)
			*params += strlen("Fragment shader:\n") + strlen(p->fshader->log) + 1;
#else
		*params = 0;
#endif
		break;
	case GL_PROGRAM_BINARY_LENGTH:
]=])
string(FIND "${HPL2_VITAGL_CUSTOM_SHADER_CONTENT}"
    "${HPL2_VITAGL_PROGRAM_LOG_LENGTH_ORIGINAL}"
    HPL2_VITAGL_PROGRAM_LOG_LENGTH_ORIGINAL_POS)
string(FIND "${HPL2_VITAGL_CUSTOM_SHADER_CONTENT}"
    "${HPL2_VITAGL_PROGRAM_LOG_LENGTH_PATCHED}"
    HPL2_VITAGL_PROGRAM_LOG_LENGTH_PATCHED_POS)
if(NOT HPL2_VITAGL_PROGRAM_LOG_LENGTH_ORIGINAL_POS EQUAL -1)
    if(NOT HPL2_VITAGL_PROGRAM_LOG_LENGTH_PATCHED_POS EQUAL -1)
        message(FATAL_ERROR
            "Pinned vitaGL contains both empty and diagnostic log-length anchors")
    endif()
    string(REPLACE "${HPL2_VITAGL_PROGRAM_LOG_LENGTH_ORIGINAL}"
        "${HPL2_VITAGL_PROGRAM_LOG_LENGTH_PATCHED}"
        HPL2_VITAGL_CUSTOM_SHADER_CONTENT
        "${HPL2_VITAGL_CUSTOM_SHADER_CONTENT}")
elseif(HPL2_VITAGL_PROGRAM_LOG_LENGTH_PATCHED_POS EQUAL -1)
    message(FATAL_ERROR
        "Pinned vitaGL program-log length anchor changed; refusing an unsafe patch")
endif()
file(WRITE "${HPL2_VITAGL_CUSTOM_SHADER_SOURCE}"
    "${HPL2_VITAGL_CUSTOM_SHADER_CONTENT}")

file(READ "${HPL2_VITAGL_CUSTOM_SHADER_SOURCE}"
    HPL2_VITAGL_CUSTOM_SHADER_PATCHED_CONTENT)
foreach(HPL2_VITAGL_PROGRAM_LOG_REQUIRED IN ITEMS
        "Vertex shader:\\n%s\\nFragment shader:\\n%s"
        "p->vshader && p->vshader->log"
        "p->fshader && p->fshader->log")
    string(FIND "${HPL2_VITAGL_CUSTOM_SHADER_PATCHED_CONTENT}"
        "${HPL2_VITAGL_PROGRAM_LOG_REQUIRED}"
        HPL2_VITAGL_PROGRAM_LOG_REQUIRED_POS)
    if(HPL2_VITAGL_PROGRAM_LOG_REQUIRED_POS EQUAL -1)
        message(FATAL_ERROR
            "Pinned vitaGL diagnostic program-log anchor is missing: ${HPL2_VITAGL_PROGRAM_LOG_REQUIRED}")
    endif()
endforeach()

# vitaGL keeps its fixed-function matrices in mathematical row-major form for
# the native Cg FFP shaders.  Its GLSL translator, however, implements GLSL's
# matrix-times-column-vector operation as Cg mul(vector, matrix), which expects
# the raw OpenGL column-major layout.  The optional FFP bindings for custom
# GLSL programs copied the row-major matrices verbatim, moving translations
# into clip-space W instead of XYZ.  Transpose only these custom-program
# uploads; the native fixed-function path must retain its existing layout.
file(READ "${HPL2_VITAGL_CUSTOM_SHADER_SOURCE}"
    HPL2_VITAGL_CUSTOM_SHADER_CONTENT)
set(HPL2_VITAGL_GLSL_MVP_UPLOAD_ORIGINAL [=[
				vglSetUniformData(p->ffp_binds[FFP_MVP_MATRIX]->vptr, SCE_GXM_PARAMETER_TYPE_F32, 0, 4, 4, (const float *)vgl_mvp_matrix, SCE_GXM_PARAMETER_TYPE_F32); \
]=])
set(HPL2_VITAGL_GLSL_MVP_UPLOAD_PATCHED [=[
				matrix4x4 hpl2_glsl_mvp_matrix; \
				matrix4x4_transpose(hpl2_glsl_mvp_matrix, vgl_mvp_matrix); \
				vglSetUniformData(p->ffp_binds[FFP_MVP_MATRIX]->vptr, SCE_GXM_PARAMETER_TYPE_F32, 0, 4, 4, (const float *)hpl2_glsl_mvp_matrix, SCE_GXM_PARAMETER_TYPE_F32); \
]=])
set(HPL2_VITAGL_GLSL_MV_UPLOAD_ORIGINAL [=[
				vglSetUniformData(p->ffp_binds[FFP_MV_MATRIX]->vptr, SCE_GXM_PARAMETER_TYPE_F32, 0, 4, 4, (const float *)modelview_matrix, SCE_GXM_PARAMETER_TYPE_F32); \
]=])
set(HPL2_VITAGL_GLSL_MV_UPLOAD_PATCHED [=[
				matrix4x4 hpl2_glsl_modelview_matrix; \
				matrix4x4_transpose(hpl2_glsl_modelview_matrix, modelview_matrix); \
				vglSetUniformData(p->ffp_binds[FFP_MV_MATRIX]->vptr, SCE_GXM_PARAMETER_TYPE_F32, 0, 4, 4, (const float *)hpl2_glsl_modelview_matrix, SCE_GXM_PARAMETER_TYPE_F32); \
]=])
set(HPL2_VITAGL_GLSL_NORMAL_UPLOAD_ORIGINAL [=[
				vglSetUniformData(p->ffp_binds[FFP_NORMAL_MATRIX]->vptr, SCE_GXM_PARAMETER_TYPE_F32, 0, 3, 3, (const float *)normal_matrix, SCE_GXM_PARAMETER_TYPE_F32); \
]=])
set(HPL2_VITAGL_GLSL_NORMAL_UPLOAD_PATCHED [=[
				matrix3x3 hpl2_glsl_normal_matrix; \
				matrix3x3_transpose(hpl2_glsl_normal_matrix, normal_matrix); \
				vglSetUniformData(p->ffp_binds[FFP_NORMAL_MATRIX]->vptr, SCE_GXM_PARAMETER_TYPE_F32, 0, 3, 3, (const float *)hpl2_glsl_normal_matrix, SCE_GXM_PARAMETER_TYPE_F32); \
]=])

foreach(HPL2_VITAGL_GLSL_MATRIX_KIND IN ITEMS MVP MV NORMAL)
    set(HPL2_VITAGL_GLSL_MATRIX_ORIGINAL
        "${HPL2_VITAGL_GLSL_${HPL2_VITAGL_GLSL_MATRIX_KIND}_UPLOAD_ORIGINAL}")
    set(HPL2_VITAGL_GLSL_MATRIX_PATCHED
        "${HPL2_VITAGL_GLSL_${HPL2_VITAGL_GLSL_MATRIX_KIND}_UPLOAD_PATCHED}")
    string(FIND "${HPL2_VITAGL_CUSTOM_SHADER_CONTENT}"
        "${HPL2_VITAGL_GLSL_MATRIX_ORIGINAL}"
        HPL2_VITAGL_GLSL_MATRIX_ORIGINAL_POS)
    string(FIND "${HPL2_VITAGL_CUSTOM_SHADER_CONTENT}"
        "${HPL2_VITAGL_GLSL_MATRIX_PATCHED}"
        HPL2_VITAGL_GLSL_MATRIX_PATCHED_POS)
    if(NOT HPL2_VITAGL_GLSL_MATRIX_ORIGINAL_POS EQUAL -1)
        if(NOT HPL2_VITAGL_GLSL_MATRIX_PATCHED_POS EQUAL -1)
            message(FATAL_ERROR
                "Pinned vitaGL contains both row-major and GLSL-layout ${HPL2_VITAGL_GLSL_MATRIX_KIND} upload anchors")
        endif()
        string(REPLACE "${HPL2_VITAGL_GLSL_MATRIX_ORIGINAL}"
            "${HPL2_VITAGL_GLSL_MATRIX_PATCHED}"
            HPL2_VITAGL_CUSTOM_SHADER_CONTENT
            "${HPL2_VITAGL_CUSTOM_SHADER_CONTENT}")
    elseif(HPL2_VITAGL_GLSL_MATRIX_PATCHED_POS EQUAL -1)
        message(FATAL_ERROR
            "Pinned vitaGL custom GLSL ${HPL2_VITAGL_GLSL_MATRIX_KIND} upload anchor changed")
    endif()
endforeach()

# The pinned glUniformMatrix4fv transpose branch accidentally calls the 3x3
# helper.  HPL's GLSL wrapper legitimately passes transpose=true for its
# row-major cMatrixf values, so the typo leaves the fourth row/column
# uninitialized and can corrupt UV animation matrices.
set(HPL2_VITAGL_UNIFORM_MATRIX4_TRANSPOSE_ORIGINAL [=[
		for (int i = 0; i < count; i++) {
			matrix3x3_transpose(&tmp[i * 16], &value[i * 16]);
		}
]=])
set(HPL2_VITAGL_UNIFORM_MATRIX4_TRANSPOSE_PATCHED [=[
		for (int i = 0; i < count; i++) {
			matrix4x4_transpose((float (*)[4])&tmp[i * 16],
				(const float (*)[4])&value[i * 16]);
		}
]=])
string(FIND "${HPL2_VITAGL_CUSTOM_SHADER_CONTENT}"
    "${HPL2_VITAGL_UNIFORM_MATRIX4_TRANSPOSE_ORIGINAL}"
    HPL2_VITAGL_UNIFORM_MATRIX4_TRANSPOSE_ORIGINAL_POS)
string(FIND "${HPL2_VITAGL_CUSTOM_SHADER_CONTENT}"
    "${HPL2_VITAGL_UNIFORM_MATRIX4_TRANSPOSE_PATCHED}"
    HPL2_VITAGL_UNIFORM_MATRIX4_TRANSPOSE_PATCHED_POS)
if(NOT HPL2_VITAGL_UNIFORM_MATRIX4_TRANSPOSE_ORIGINAL_POS EQUAL -1)
    if(NOT HPL2_VITAGL_UNIFORM_MATRIX4_TRANSPOSE_PATCHED_POS EQUAL -1)
        message(FATAL_ERROR
            "Pinned vitaGL contains both broken and corrected 4x4 transpose anchors")
    endif()
    string(REPLACE "${HPL2_VITAGL_UNIFORM_MATRIX4_TRANSPOSE_ORIGINAL}"
        "${HPL2_VITAGL_UNIFORM_MATRIX4_TRANSPOSE_PATCHED}"
        HPL2_VITAGL_CUSTOM_SHADER_CONTENT
        "${HPL2_VITAGL_CUSTOM_SHADER_CONTENT}")
elseif(HPL2_VITAGL_UNIFORM_MATRIX4_TRANSPOSE_PATCHED_POS EQUAL -1)
    message(FATAL_ERROR
        "Pinned vitaGL glUniformMatrix4fv transpose anchor changed")
endif()

file(WRITE "${HPL2_VITAGL_CUSTOM_SHADER_SOURCE}"
    "${HPL2_VITAGL_CUSTOM_SHADER_CONTENT}")
file(READ "${HPL2_VITAGL_CUSTOM_SHADER_SOURCE}"
    HPL2_VITAGL_CUSTOM_SHADER_PATCHED_CONTENT)

function(hpl2_vita_require_exactly_one CONTENT_VAR NEEDLE LABEL)
    string(LENGTH "${${CONTENT_VAR}}" HPL2_VITA_FULL_LENGTH)
    string(REPLACE "${NEEDLE}" "" HPL2_VITA_WITHOUT_NEEDLE
        "${${CONTENT_VAR}}")
    string(LENGTH "${HPL2_VITA_WITHOUT_NEEDLE}"
        HPL2_VITA_STRIPPED_LENGTH)
    string(LENGTH "${NEEDLE}" HPL2_VITA_NEEDLE_LENGTH)
    math(EXPR HPL2_VITA_REMOVED_LENGTH
        "${HPL2_VITA_FULL_LENGTH} - ${HPL2_VITA_STRIPPED_LENGTH}")
    if(NOT HPL2_VITA_REMOVED_LENGTH EQUAL HPL2_VITA_NEEDLE_LENGTH)
        message(FATAL_ERROR
            "Pinned vitaGL must contain exactly one ${LABEL}; removed ${HPL2_VITA_REMOVED_LENGTH} bytes, expected ${HPL2_VITA_NEEDLE_LENGTH}")
    endif()
endfunction()

foreach(HPL2_VITAGL_GLSL_MATRIX_KIND IN ITEMS MVP MV NORMAL)
    set(HPL2_VITAGL_GLSL_MATRIX_ORIGINAL
        "${HPL2_VITAGL_GLSL_${HPL2_VITAGL_GLSL_MATRIX_KIND}_UPLOAD_ORIGINAL}")
    set(HPL2_VITAGL_GLSL_MATRIX_PATCHED
        "${HPL2_VITAGL_GLSL_${HPL2_VITAGL_GLSL_MATRIX_KIND}_UPLOAD_PATCHED}")
    string(FIND "${HPL2_VITAGL_CUSTOM_SHADER_PATCHED_CONTENT}"
        "${HPL2_VITAGL_GLSL_MATRIX_ORIGINAL}"
        HPL2_VITAGL_GLSL_MATRIX_STALE_POS)
    if(NOT HPL2_VITAGL_GLSL_MATRIX_STALE_POS EQUAL -1)
        message(FATAL_ERROR
            "Pinned vitaGL row-major ${HPL2_VITAGL_GLSL_MATRIX_KIND} upload remains")
    endif()
    hpl2_vita_require_exactly_one(
        HPL2_VITAGL_CUSTOM_SHADER_PATCHED_CONTENT
        "${HPL2_VITAGL_GLSL_MATRIX_PATCHED}"
        "custom GLSL ${HPL2_VITAGL_GLSL_MATRIX_KIND} transpose/upload block")
endforeach()

string(FIND "${HPL2_VITAGL_CUSTOM_SHADER_PATCHED_CONTENT}"
    "${HPL2_VITAGL_UNIFORM_MATRIX4_TRANSPOSE_ORIGINAL}"
    HPL2_VITAGL_MATRIX4_STALE_POS)
if(NOT HPL2_VITAGL_MATRIX4_STALE_POS EQUAL -1)
    message(FATAL_ERROR
        "Pinned vitaGL 3x3 helper remains in glUniformMatrix4fv")
endif()
hpl2_vita_require_exactly_one(
    HPL2_VITAGL_CUSTOM_SHADER_PATCHED_CONTENT
    "${HPL2_VITAGL_UNIFORM_MATRIX4_TRANSPOSE_PATCHED}"
    "glUniformMatrix4fv 4x4 transpose loop")

# The redistributable Vita build intentionally uses vitaShaRK without
# SceShaccCgExt.  The pinned vitaGL translator nevertheless injects its
# GL_FIXED unpack helpers into every GLSL shader; those helpers use the
# extension-only bit_cast intrinsic even though HAVE_FIXED_ATTRIBUTES is not
# enabled for this target.  Remove the dead helper block so ordinary shaders
# stay within the base Cg language accepted by libshacccg.suprx.
set(HPL2_VITAGL_TRANSLATOR_HEADER
    "${HPL2_VITAGL_SOURCE_DIR}/source/shaders/glsl_translator_hdr.h")
if(NOT EXISTS "${HPL2_VITAGL_TRANSLATOR_HEADER}")
    message(FATAL_ERROR
        "Pinned vitaGL translator header is missing: ${HPL2_VITAGL_TRANSLATOR_HEADER}")
endif()
file(READ "${HPL2_VITAGL_TRANSLATOR_HEADER}"
    HPL2_VITAGL_TRANSLATOR_HEADER_CONTENT)
set(HPL2_VITAGL_FIXED_UNPACK_ORIGINAL [=[
#define GLFixedToFloat(fx) (float(bit_cast<short2>(fx).y + (bit_cast<unsigned short2>(fx).x * (1.0f / 65536.0f))))
inline float vglUnpack(float v) {
	int bits = bit_cast<int>(v);
	int exponent = (bits >> 23) & 0xFF;
	if ((exponent == 0) || (exponent == 255))
		return GLFixedToFloat(v);
	return v;
}
inline float2 vglUnpack(float2 v) {
	return float2(vglUnpack(v.x), vglUnpack(v.y));
}
inline float3 vglUnpack(float3 v) {
		return float3(vglUnpack(v.x), vglUnpack(v.y), vglUnpack(v.z));
}
inline float4 vglUnpack(float4 v) {
		return float4(vglUnpack(v.x), vglUnpack(v.y), vglUnpack(v.z), vglUnpack(v.w));
}
]=])
set(HPL2_VITAGL_FIXED_UNPACK_PATCHED [=[
// HPL2 extension-free build: GL_FIXED attributes are rejected at the API boundary.
]=])
string(FIND "${HPL2_VITAGL_TRANSLATOR_HEADER_CONTENT}"
    "${HPL2_VITAGL_FIXED_UNPACK_ORIGINAL}"
    HPL2_VITAGL_FIXED_UNPACK_ORIGINAL_POS)
string(FIND "${HPL2_VITAGL_TRANSLATOR_HEADER_CONTENT}"
    "${HPL2_VITAGL_FIXED_UNPACK_PATCHED}"
    HPL2_VITAGL_FIXED_UNPACK_PATCHED_POS)
if(NOT HPL2_VITAGL_FIXED_UNPACK_ORIGINAL_POS EQUAL -1)
    if(NOT HPL2_VITAGL_FIXED_UNPACK_PATCHED_POS EQUAL -1)
        message(FATAL_ERROR
            "Pinned vitaGL translator contains both extension and base-Cg attribute helpers")
    endif()
    string(REPLACE "${HPL2_VITAGL_FIXED_UNPACK_ORIGINAL}"
        "${HPL2_VITAGL_FIXED_UNPACK_PATCHED}"
        HPL2_VITAGL_TRANSLATOR_HEADER_CONTENT
        "${HPL2_VITAGL_TRANSLATOR_HEADER_CONTENT}")
    file(WRITE "${HPL2_VITAGL_TRANSLATOR_HEADER}"
        "${HPL2_VITAGL_TRANSLATOR_HEADER_CONTENT}")
    message(STATUS
        "Patched pinned vitaGL extension-free GLSL translator preamble")
elseif(HPL2_VITAGL_FIXED_UNPACK_PATCHED_POS EQUAL -1)
    message(FATAL_ERROR
        "Pinned vitaGL fixed-attribute translator anchor changed")
endif()

file(READ "${HPL2_VITAGL_TRANSLATOR_HEADER}"
    HPL2_VITAGL_TRANSLATOR_HEADER_PATCHED_CONTENT)
foreach(HPL2_VITAGL_EXTENSION_ONLY_TOKEN IN ITEMS
        "bit_cast" "vglUnpack(" "GLFixedToFloat")
    string(FIND "${HPL2_VITAGL_TRANSLATOR_HEADER_PATCHED_CONTENT}"
        "${HPL2_VITAGL_EXTENSION_ONLY_TOKEN}"
        HPL2_VITAGL_EXTENSION_ONLY_TOKEN_POS)
    if(NOT HPL2_VITAGL_EXTENSION_ONLY_TOKEN_POS EQUAL -1)
        message(FATAL_ERROR
            "Extension-only token remains in vitaGL translator preamble: ${HPL2_VITAGL_EXTENSION_ONLY_TOKEN}")
    endif()
endforeach()

# The FFP templates use vitaGL's TEXCOORDn_HALF semantic aliases when fast
# perspective correction is enabled.  Those aliases are supplied by
# SceShaccCgExt, but the redistributable HPL2 build deliberately targets the
# base libshacccg.suprx interface.  Keep interpolation stage matching intact
# by leaving the ordinary TEXCOORDn semantics in both vertex and fragment
# templates.  This patch is local to the extension-free dependency copy;
# builds which provide SceShaccCgExt retain vitaGL's upstream behavior.
set(HPL2_VITAGL_FFP_HALF_SEMANTICS_BASE_ORIGINAL [=[
#if interp == 1
#define TEXCOORD0 TEXCOORD0_HALF
#define TEXCOORD1 TEXCOORD1_HALF
#define TEXCOORD2 TEXCOORD2_HALF
#define TEXCOORD3 TEXCOORD3_HALF
#define TEXCOORD4 TEXCOORD4_HALF
#define TEXCOORD5 TEXCOORD5_HALF
#define TEXCOORD6 TEXCOORD6_HALF
#endif
]=])
set(HPL2_VITAGL_FFP_HALF_SEMANTICS_EXT_ORIGINAL [=[
#if interp == 1
#define TEXCOORD0 TEXCOORD0_HALF
#define TEXCOORD1 TEXCOORD1_HALF
#define TEXCOORD2 TEXCOORD2_HALF
#define TEXCOORD3 TEXCOORD3_HALF
#define TEXCOORD4 TEXCOORD4_HALF
#define TEXCOORD5 TEXCOORD5_HALF
#define TEXCOORD6 TEXCOORD6_HALF
#define TEXCOORD7 TEXCOORD7_HALF
#endif
]=])
set(HPL2_VITAGL_FFP_HALF_SEMANTICS_PATCHED [=[
// HPL2 extension-free build: use base TEXCOORDn varying semantics.
]=])

foreach(HPL2_VITAGL_FFP_SEMANTIC_TEMPLATE IN ITEMS
        ffp_v.h ffp_f.h ffp_ext_v.h ffp_ext_f.h)
    set(HPL2_VITAGL_FFP_SEMANTIC_PATH
        "${HPL2_VITAGL_SOURCE_DIR}/source/shaders/${HPL2_VITAGL_FFP_SEMANTIC_TEMPLATE}")
    if(NOT EXISTS "${HPL2_VITAGL_FFP_SEMANTIC_PATH}")
        message(FATAL_ERROR
            "Pinned vitaGL FFP semantic template is missing: ${HPL2_VITAGL_FFP_SEMANTIC_PATH}")
    endif()
    file(READ "${HPL2_VITAGL_FFP_SEMANTIC_PATH}"
        HPL2_VITAGL_FFP_SEMANTIC_CONTENT)
    if(HPL2_VITAGL_FFP_SEMANTIC_TEMPLATE MATCHES "^ffp_ext_")
        set(HPL2_VITAGL_FFP_HALF_SEMANTICS_ORIGINAL
            "${HPL2_VITAGL_FFP_HALF_SEMANTICS_EXT_ORIGINAL}")
    else()
        set(HPL2_VITAGL_FFP_HALF_SEMANTICS_ORIGINAL
            "${HPL2_VITAGL_FFP_HALF_SEMANTICS_BASE_ORIGINAL}")
    endif()
    string(FIND "${HPL2_VITAGL_FFP_SEMANTIC_CONTENT}"
        "${HPL2_VITAGL_FFP_HALF_SEMANTICS_ORIGINAL}"
        HPL2_VITAGL_FFP_HALF_SEMANTICS_ORIGINAL_POS)
    string(FIND "${HPL2_VITAGL_FFP_SEMANTIC_CONTENT}"
        "${HPL2_VITAGL_FFP_HALF_SEMANTICS_PATCHED}"
        HPL2_VITAGL_FFP_HALF_SEMANTICS_PATCHED_POS)
    if(NOT HPL2_VITAGL_FFP_HALF_SEMANTICS_ORIGINAL_POS EQUAL -1)
        if(NOT HPL2_VITAGL_FFP_HALF_SEMANTICS_PATCHED_POS EQUAL -1)
            message(FATAL_ERROR
                "Pinned ${HPL2_VITAGL_FFP_SEMANTIC_TEMPLATE} contains both extension and base varying-semantic anchors")
        endif()
        string(REPLACE "${HPL2_VITAGL_FFP_HALF_SEMANTICS_ORIGINAL}"
            "${HPL2_VITAGL_FFP_HALF_SEMANTICS_PATCHED}"
            HPL2_VITAGL_FFP_SEMANTIC_CONTENT
            "${HPL2_VITAGL_FFP_SEMANTIC_CONTENT}")
        file(WRITE "${HPL2_VITAGL_FFP_SEMANTIC_PATH}"
            "${HPL2_VITAGL_FFP_SEMANTIC_CONTENT}")
        message(STATUS
            "Patched pinned ${HPL2_VITAGL_FFP_SEMANTIC_TEMPLATE} extension-free varying semantics")
    elseif(HPL2_VITAGL_FFP_HALF_SEMANTICS_PATCHED_POS EQUAL -1)
        message(FATAL_ERROR
            "Pinned ${HPL2_VITAGL_FFP_SEMANTIC_TEMPLATE} varying-semantic anchor changed")
    endif()

    file(READ "${HPL2_VITAGL_FFP_SEMANTIC_PATH}"
        HPL2_VITAGL_FFP_SEMANTIC_PATCHED_CONTENT)
    string(FIND "${HPL2_VITAGL_FFP_SEMANTIC_PATCHED_CONTENT}"
        "_HALF" HPL2_VITAGL_FFP_HALF_SEMANTIC_REMAINS)
    if(NOT HPL2_VITAGL_FFP_HALF_SEMANTIC_REMAINS EQUAL -1)
        message(FATAL_ERROR
            "Extension-only half semantic remains in ${HPL2_VITAGL_FFP_SEMANTIC_TEMPLATE}")
    endif()
    if(HPL2_VITAGL_FFP_SEMANTIC_TEMPLATE MATCHES "_v\\.h$")
        set(HPL2_VITAGL_FFP_BASE_SEMANTIC_REQUIRED
            "float2 out vTexcoord : TEXCOORD0")
    else()
        set(HPL2_VITAGL_FFP_BASE_SEMANTIC_REQUIRED
            "float2 vTexcoord : TEXCOORD0")
    endif()
    string(FIND "${HPL2_VITAGL_FFP_SEMANTIC_PATCHED_CONTENT}"
        "${HPL2_VITAGL_FFP_BASE_SEMANTIC_REQUIRED}"
        HPL2_VITAGL_FFP_BASE_SEMANTIC_REQUIRED_POS)
    if(HPL2_VITAGL_FFP_BASE_SEMANTIC_REQUIRED_POS EQUAL -1)
        message(FATAL_ERROR
            "Pinned ${HPL2_VITAGL_FFP_SEMANTIC_TEMPLATE} lost its base TEXCOORD0 varying")
    endif()
endforeach()

# FFP has a separate generated vertex template with the same bit_cast-based
# conversion.  HPL2 submits float/short/normalized integer attributes, never
# GL_FIXED.  Remove those unreachable conversions from both pinned templates;
# ffp.c below also rejects GL_FIXED so a future caller cannot silently render
# unconverted 16.16 data.
set(HPL2_VITAGL_FFP_FIXED_MACROS_ORIGINAL [=[
#define GLFixedToFloat(fx) (float(bit_cast<short2>(fx).y + (bit_cast<unsigned short2>(fx).x * (1.0f / 65536.0f))))
#define GLFixed2ToFloat2(fx2) (float2(GLFixedToFloat(fx2.x), GLFixedToFloat(fx2.y)))
#define GLFixed3ToFloat3(fx3) (float3(GLFixedToFloat(fx3.x), GLFixedToFloat(fx3.y), GLFixedToFloat(fx3.z)))
#define GLFixed4ToFloat4(fx4) (float4(GLFixedToFloat(fx4.x), GLFixedToFloat(fx4.y), GLFixedToFloat(fx4.z), GLFixedToFloat(fx4.w)))
]=])
set(HPL2_VITAGL_FFP_FIXED_MACROS_PATCHED [=[
// HPL2 extension-free build: no GL_FIXED shader inputs are generated.
]=])
set(HPL2_VITAGL_FFP_FIXED_POSITION_ORIGINAL [=[
#if fixed_mode_pos == 1
	Nposition.xy = GLFixed2ToFloat2(Nposition.xy);
#endif
#if fixed_mode_pos == 2
	Nposition.xyz = GLFixed3ToFloat3(Nposition.xyz);
#endif
#if fixed_mode_pos == 3
	Nposition = GLFixed4ToFloat4(Nposition);
#endif
]=])
set(HPL2_VITAGL_FFP_FIXED_POSITION_PATCHED [=[
	// GL_FIXED positions are rejected before this shader is selected.
]=])
set(HPL2_VITAGL_FFP_FIXED_NORMAL_ORIGINAL [=[
#if (fixed_mode_mask & 0x01) == 0x01
	Tnormals = GLFixed3ToFloat3(Tnormals);
#endif
]=])
set(HPL2_VITAGL_FFP_FIXED_NORMAL_PATCHED [=[
	// GL_FIXED normals are rejected before this shader is selected.
]=])
set(HPL2_VITAGL_FFP_FIXED_TEX0_ORIGINAL [=[
#if (fixed_mode_mask & 0x02) == 0x02
	Otexcoord0 = GLFixed2ToFloat2(Otexcoord0);
#endif
]=])
set(HPL2_VITAGL_FFP_FIXED_TEX0_PATCHED [=[
	// GL_FIXED texture unit 0 is rejected at the API boundary.
]=])
set(HPL2_VITAGL_FFP_FIXED_TEX1_ORIGINAL [=[
#if (fixed_mode_mask & 0x04) == 0x04
	Utexcoord1 = GLFixed2ToFloat2(Utexcoord1);
#endif
]=])
set(HPL2_VITAGL_FFP_FIXED_TEX1_PATCHED [=[
	// GL_FIXED texture unit 1 is rejected at the API boundary.
]=])
set(HPL2_VITAGL_FFP_FIXED_TEX2_ORIGINAL [=[
#if (fixed_mode_mask & 0x08) == 0x08
	Vtexcoord2 = GLFixed2ToFloat2(Vtexcoord2);
#endif
]=])
set(HPL2_VITAGL_FFP_FIXED_TEX2_PATCHED [=[
	// GL_FIXED texture unit 2 is rejected at the API boundary.
]=])

foreach(HPL2_VITAGL_FFP_TEMPLATE IN ITEMS ffp_v.h ffp_ext_v.h)
    set(HPL2_VITAGL_FFP_TEMPLATE_PATH
        "${HPL2_VITAGL_SOURCE_DIR}/source/shaders/${HPL2_VITAGL_FFP_TEMPLATE}")
    if(NOT EXISTS "${HPL2_VITAGL_FFP_TEMPLATE_PATH}")
        message(FATAL_ERROR
            "Pinned vitaGL FFP template is missing: ${HPL2_VITAGL_FFP_TEMPLATE_PATH}")
    endif()
    file(READ "${HPL2_VITAGL_FFP_TEMPLATE_PATH}"
        HPL2_VITAGL_FFP_TEMPLATE_CONTENT)
    foreach(HPL2_VITAGL_FFP_FIXED_PART IN ITEMS
            MACROS POSITION NORMAL TEX0 TEX1)
        set(HPL2_VITAGL_FFP_FIXED_ORIGINAL
            "${HPL2_VITAGL_FFP_FIXED_${HPL2_VITAGL_FFP_FIXED_PART}_ORIGINAL}")
        set(HPL2_VITAGL_FFP_FIXED_PATCHED
            "${HPL2_VITAGL_FFP_FIXED_${HPL2_VITAGL_FFP_FIXED_PART}_PATCHED}")
        string(FIND "${HPL2_VITAGL_FFP_TEMPLATE_CONTENT}"
            "${HPL2_VITAGL_FFP_FIXED_ORIGINAL}"
            HPL2_VITAGL_FFP_FIXED_ORIGINAL_POS)
        string(FIND "${HPL2_VITAGL_FFP_TEMPLATE_CONTENT}"
            "${HPL2_VITAGL_FFP_FIXED_PATCHED}"
            HPL2_VITAGL_FFP_FIXED_PATCHED_POS)
        if(NOT HPL2_VITAGL_FFP_FIXED_ORIGINAL_POS EQUAL -1)
            if(NOT HPL2_VITAGL_FFP_FIXED_PATCHED_POS EQUAL -1)
                message(FATAL_ERROR
                    "Pinned ${HPL2_VITAGL_FFP_TEMPLATE} contains conflicting ${HPL2_VITAGL_FFP_FIXED_PART} fixed-point anchors")
            endif()
            string(REPLACE "${HPL2_VITAGL_FFP_FIXED_ORIGINAL}"
                "${HPL2_VITAGL_FFP_FIXED_PATCHED}"
                HPL2_VITAGL_FFP_TEMPLATE_CONTENT
                "${HPL2_VITAGL_FFP_TEMPLATE_CONTENT}")
        elseif(HPL2_VITAGL_FFP_FIXED_PATCHED_POS EQUAL -1)
            message(FATAL_ERROR
                "Pinned ${HPL2_VITAGL_FFP_TEMPLATE} ${HPL2_VITAGL_FFP_FIXED_PART} fixed-point anchor changed")
        endif()
    endforeach()

    if(HPL2_VITAGL_FFP_TEMPLATE STREQUAL "ffp_ext_v.h")
        string(FIND "${HPL2_VITAGL_FFP_TEMPLATE_CONTENT}"
            "${HPL2_VITAGL_FFP_FIXED_TEX2_ORIGINAL}"
            HPL2_VITAGL_FFP_FIXED_TEX2_ORIGINAL_POS)
        string(FIND "${HPL2_VITAGL_FFP_TEMPLATE_CONTENT}"
            "${HPL2_VITAGL_FFP_FIXED_TEX2_PATCHED}"
            HPL2_VITAGL_FFP_FIXED_TEX2_PATCHED_POS)
        if(NOT HPL2_VITAGL_FFP_FIXED_TEX2_ORIGINAL_POS EQUAL -1)
            if(NOT HPL2_VITAGL_FFP_FIXED_TEX2_PATCHED_POS EQUAL -1)
                message(FATAL_ERROR
                    "Pinned ffp_ext_v.h contains conflicting TEX2 fixed-point anchors")
            endif()
            string(REPLACE "${HPL2_VITAGL_FFP_FIXED_TEX2_ORIGINAL}"
                "${HPL2_VITAGL_FFP_FIXED_TEX2_PATCHED}"
                HPL2_VITAGL_FFP_TEMPLATE_CONTENT
                "${HPL2_VITAGL_FFP_TEMPLATE_CONTENT}")
        elseif(HPL2_VITAGL_FFP_FIXED_TEX2_PATCHED_POS EQUAL -1)
            message(FATAL_ERROR
                "Pinned ffp_ext_v.h TEX2 fixed-point anchor changed")
        endif()
    endif()

    file(WRITE "${HPL2_VITAGL_FFP_TEMPLATE_PATH}"
        "${HPL2_VITAGL_FFP_TEMPLATE_CONTENT}")
    foreach(HPL2_VITAGL_EXTENSION_ONLY_TOKEN IN ITEMS
            "bit_cast" "GLFixedToFloat" "fixed_mode_pos =="
            "fixed_mode_mask &")
        string(FIND "${HPL2_VITAGL_FFP_TEMPLATE_CONTENT}"
            "${HPL2_VITAGL_EXTENSION_ONLY_TOKEN}"
            HPL2_VITAGL_EXTENSION_ONLY_TOKEN_POS)
        if(NOT HPL2_VITAGL_EXTENSION_ONLY_TOKEN_POS EQUAL -1)
            message(FATAL_ERROR
                "Extension-only token remains in ${HPL2_VITAGL_FFP_TEMPLATE}: ${HPL2_VITAGL_EXTENSION_ONLY_TOKEN}")
        endif()
    endforeach()
endforeach()

# Recreate and preprocess the exact first failing runtime variant from the
# captured Vita log (vertex mask 0x20000020).  This is a pure configure-time
# source check: it does not execute Vita code or depend on the proprietary
# compiler, but it guarantees that the actual sprintf template no longer
# emits extension-only syntax before the ARM library is accepted.
set(HPL2_VITAGL_FFP_BASE_TEMPLATE_PATH
    "${HPL2_VITAGL_SOURCE_DIR}/source/shaders/ffp_v.h")
file(READ "${HPL2_VITAGL_FFP_BASE_TEMPLATE_PATH}"
    HPL2_VITAGL_FFP_BASE_TEMPLATE_CONTENT)
set(HPL2_VITAGL_FFP_RAW_START "R\"(")
set(HPL2_VITAGL_FFP_RAW_END "\n)\";")
string(FIND "${HPL2_VITAGL_FFP_BASE_TEMPLATE_CONTENT}"
    "${HPL2_VITAGL_FFP_RAW_START}" HPL2_VITAGL_FFP_RAW_START_POS)
if(HPL2_VITAGL_FFP_RAW_START_POS EQUAL -1)
    message(FATAL_ERROR "Pinned vitaGL FFP raw-string start changed")
endif()
string(LENGTH "${HPL2_VITAGL_FFP_RAW_START}"
    HPL2_VITAGL_FFP_RAW_START_LENGTH)
math(EXPR HPL2_VITAGL_FFP_RAW_CONTENT_POS
    "${HPL2_VITAGL_FFP_RAW_START_POS} + ${HPL2_VITAGL_FFP_RAW_START_LENGTH}")
string(SUBSTRING "${HPL2_VITAGL_FFP_BASE_TEMPLATE_CONTENT}"
    ${HPL2_VITAGL_FFP_RAW_CONTENT_POS} -1 HPL2_VITAGL_FFP_RAW_TAIL)
string(FIND "${HPL2_VITAGL_FFP_RAW_TAIL}"
    "${HPL2_VITAGL_FFP_RAW_END}" HPL2_VITAGL_FFP_RAW_END_POS)
if(HPL2_VITAGL_FFP_RAW_END_POS EQUAL -1)
    message(FATAL_ERROR "Pinned vitaGL FFP raw-string end changed")
endif()
string(SUBSTRING "${HPL2_VITAGL_FFP_RAW_TAIL}" 0
    ${HPL2_VITAGL_FFP_RAW_END_POS} HPL2_VITAGL_FFP_POLICY_SOURCE)
set(HPL2_VITAGL_FFP_TEXTURED_POLICY_SOURCE
    "${HPL2_VITAGL_FFP_POLICY_SOURCE}")

function(hpl2_vita_replace_first_format FORMAT_VAR REPLACEMENT)
    set(HPL2_VITA_FORMAT_VALUE "${${FORMAT_VAR}}")
    string(FIND "${HPL2_VITA_FORMAT_VALUE}" "%d"
        HPL2_VITA_FORMAT_POS)
    if(HPL2_VITA_FORMAT_POS EQUAL -1)
        message(FATAL_ERROR
            "Pinned vitaGL FFP template has fewer format fields than expected")
    endif()
    string(SUBSTRING "${HPL2_VITA_FORMAT_VALUE}" 0
        ${HPL2_VITA_FORMAT_POS} HPL2_VITA_FORMAT_PREFIX)
    math(EXPR HPL2_VITA_FORMAT_SUFFIX_POS "${HPL2_VITA_FORMAT_POS} + 2")
    string(SUBSTRING "${HPL2_VITA_FORMAT_VALUE}"
        ${HPL2_VITA_FORMAT_SUFFIX_POS} -1 HPL2_VITA_FORMAT_SUFFIX)
    set(${FORMAT_VAR}
        "${HPL2_VITA_FORMAT_PREFIX}${REPLACEMENT}${HPL2_VITA_FORMAT_SUFFIX}"
        PARENT_SCOPE)
endfunction()

# clip planes, textures, colours, lights, shading, normalization, fixed mask,
# fixed position, WVP-on-GPU, half-interpolation.
foreach(HPL2_VITAGL_FFP_POLICY_VALUE IN ITEMS 0 0 1 0 0 0 0 0 0 1)
    hpl2_vita_replace_first_format(HPL2_VITAGL_FFP_POLICY_SOURCE
        "${HPL2_VITAGL_FFP_POLICY_VALUE}")
endforeach()
string(FIND "${HPL2_VITAGL_FFP_POLICY_SOURCE}" "%d"
    HPL2_VITAGL_FFP_POLICY_FORMAT_REMAINS)
if(NOT HPL2_VITAGL_FFP_POLICY_FORMAT_REMAINS EQUAL -1)
    message(FATAL_ERROR
        "Pinned vitaGL FFP template has more format fields than expected")
endif()

set(HPL2_VITAGL_FFP_POLICY_DIR
    "${CMAKE_CURRENT_BINARY_DIR}/generated/vita-shaders")
file(MAKE_DIRECTORY "${HPL2_VITAGL_FFP_POLICY_DIR}")
set(HPL2_VITAGL_FFP_POLICY_INPUT
    "${HPL2_VITAGL_FFP_POLICY_DIR}/ffp-v-20000020.cg")
set(HPL2_VITAGL_FFP_POLICY_OUTPUT
    "${HPL2_VITAGL_FFP_POLICY_DIR}/ffp-v-20000020.preprocessed.cg")
file(WRITE "${HPL2_VITAGL_FFP_POLICY_INPUT}"
    "${HPL2_VITAGL_FFP_POLICY_SOURCE}")
execute_process(
    COMMAND "${CMAKE_C_COMPILER}" -E -P -undef -x c
        "${HPL2_VITAGL_FFP_POLICY_INPUT}" -o
        "${HPL2_VITAGL_FFP_POLICY_OUTPUT}"
    RESULT_VARIABLE HPL2_VITAGL_FFP_POLICY_RESULT
    ERROR_VARIABLE HPL2_VITAGL_FFP_POLICY_ERROR)
if(NOT HPL2_VITAGL_FFP_POLICY_RESULT EQUAL 0)
    message(FATAL_ERROR
        "Could not preprocess the extension-free FFP policy shader: ${HPL2_VITAGL_FFP_POLICY_ERROR}")
endif()
file(READ "${HPL2_VITAGL_FFP_POLICY_OUTPUT}"
    HPL2_VITAGL_FFP_POLICY_PREPROCESSED)
foreach(HPL2_VITAGL_FFP_POLICY_REQUIRED IN ITEMS
        "float4 Nposition"
        "float4 Pcolor"
        "vPosition = mul(Jwvp, Nposition)"
        "vColor = Pcolor"
        "psize = Mpoint_size")
    string(FIND "${HPL2_VITAGL_FFP_POLICY_PREPROCESSED}"
        "${HPL2_VITAGL_FFP_POLICY_REQUIRED}"
        HPL2_VITAGL_FFP_POLICY_REQUIRED_POS)
    if(HPL2_VITAGL_FFP_POLICY_REQUIRED_POS EQUAL -1)
        message(FATAL_ERROR
            "Generated FFP policy shader lost required source: ${HPL2_VITAGL_FFP_POLICY_REQUIRED}")
    endif()
endforeach()
foreach(HPL2_VITAGL_FFP_POLICY_FORBIDDEN IN ITEMS
        "bit_cast" "GLFixed" "vglUnpack" "fixed_mode" "_HALF" "#")
    string(FIND "${HPL2_VITAGL_FFP_POLICY_PREPROCESSED}"
        "${HPL2_VITAGL_FFP_POLICY_FORBIDDEN}"
        HPL2_VITAGL_FFP_POLICY_FORBIDDEN_POS)
    if(NOT HPL2_VITAGL_FFP_POLICY_FORBIDDEN_POS EQUAL -1)
        message(FATAL_ERROR
            "Generated FFP policy shader retained forbidden token: ${HPL2_VITAGL_FFP_POLICY_FORBIDDEN}")
    endif()
endforeach()

# Recreate the next live runtime variant (vertex mask 0x20000028): one
# texture, vertex colour, WVP on the CPU, and interpolation requested.  The
# base compiler must see the matching ordinary TEXCOORD0 varying at both
# stages, never vitaGL's extension-only TEXCOORD0_HALF alias.
foreach(HPL2_VITAGL_FFP_TEXTURED_POLICY_VALUE IN ITEMS
        0 1 1 0 0 0 0 0 0 1)
    hpl2_vita_replace_first_format(HPL2_VITAGL_FFP_TEXTURED_POLICY_SOURCE
        "${HPL2_VITAGL_FFP_TEXTURED_POLICY_VALUE}")
endforeach()
string(FIND "${HPL2_VITAGL_FFP_TEXTURED_POLICY_SOURCE}" "%d"
    HPL2_VITAGL_FFP_TEXTURED_POLICY_FORMAT_REMAINS)
if(NOT HPL2_VITAGL_FFP_TEXTURED_POLICY_FORMAT_REMAINS EQUAL -1)
    message(FATAL_ERROR
        "Pinned vitaGL textured FFP template has more format fields than expected")
endif()

set(HPL2_VITAGL_FFP_TEXTURED_POLICY_INPUT
    "${HPL2_VITAGL_FFP_POLICY_DIR}/ffp-v-20000028.cg")
set(HPL2_VITAGL_FFP_TEXTURED_POLICY_OUTPUT
    "${HPL2_VITAGL_FFP_POLICY_DIR}/ffp-v-20000028.preprocessed.cg")
file(WRITE "${HPL2_VITAGL_FFP_TEXTURED_POLICY_INPUT}"
    "${HPL2_VITAGL_FFP_TEXTURED_POLICY_SOURCE}")
execute_process(
    COMMAND "${CMAKE_C_COMPILER}" -E -P -undef -x c
        "${HPL2_VITAGL_FFP_TEXTURED_POLICY_INPUT}" -o
        "${HPL2_VITAGL_FFP_TEXTURED_POLICY_OUTPUT}"
    RESULT_VARIABLE HPL2_VITAGL_FFP_TEXTURED_POLICY_RESULT
    ERROR_VARIABLE HPL2_VITAGL_FFP_TEXTURED_POLICY_ERROR)
if(NOT HPL2_VITAGL_FFP_TEXTURED_POLICY_RESULT EQUAL 0)
    message(FATAL_ERROR
        "Could not preprocess textured extension-free FFP policy shader: ${HPL2_VITAGL_FFP_TEXTURED_POLICY_ERROR}")
endif()
file(READ "${HPL2_VITAGL_FFP_TEXTURED_POLICY_OUTPUT}"
    HPL2_VITAGL_FFP_TEXTURED_POLICY_PREPROCESSED)
foreach(HPL2_VITAGL_FFP_TEXTURED_POLICY_REQUIRED IN ITEMS
        "float2 Otexcoord0"
        "float2 out vTexcoord : TEXCOORD0"
        "uniform float4x4 Ktexmat[1]"
        "vTexcoord = mul(Ktexmat[0]"
        "vColor = Pcolor")
    string(FIND "${HPL2_VITAGL_FFP_TEXTURED_POLICY_PREPROCESSED}"
        "${HPL2_VITAGL_FFP_TEXTURED_POLICY_REQUIRED}"
        HPL2_VITAGL_FFP_TEXTURED_POLICY_REQUIRED_POS)
    if(HPL2_VITAGL_FFP_TEXTURED_POLICY_REQUIRED_POS EQUAL -1)
        message(FATAL_ERROR
            "Generated textured FFP shader lost required source: ${HPL2_VITAGL_FFP_TEXTURED_POLICY_REQUIRED}")
    endif()
endforeach()
foreach(HPL2_VITAGL_FFP_TEXTURED_POLICY_FORBIDDEN IN ITEMS
        "bit_cast" "GLFixed" "vglUnpack" "fixed_mode" "_HALF" "#")
    string(FIND "${HPL2_VITAGL_FFP_TEXTURED_POLICY_PREPROCESSED}"
        "${HPL2_VITAGL_FFP_TEXTURED_POLICY_FORBIDDEN}"
        HPL2_VITAGL_FFP_TEXTURED_POLICY_FORBIDDEN_POS)
    if(NOT HPL2_VITAGL_FFP_TEXTURED_POLICY_FORBIDDEN_POS EQUAL -1)
        message(FATAL_ERROR
            "Generated textured FFP shader retained forbidden token: ${HPL2_VITAGL_FFP_TEXTURED_POLICY_FORBIDDEN}")
    endif()
endforeach()

# The FFP path predates the custom-shader NULL checks and unconditionally
# copies/registers vitaShaRK's result.  A failed compile therefore turns an
# actionable shader error into a NULL read.  Report at most once per stage,
# retain bounded debug-preview artifacts, and return a sentinel so every FFP
# caller can skip the draw without using a stale or nonexistent program.
set(HPL2_VITAGL_FFP_SOURCE
    "${HPL2_VITAGL_SOURCE_DIR}/source/ffp.c")
if(NOT EXISTS "${HPL2_VITAGL_FFP_SOURCE}")
    message(FATAL_ERROR
        "Pinned vitaGL FFP source is missing: ${HPL2_VITAGL_FFP_SOURCE}")
endif()
file(READ "${HPL2_VITAGL_FFP_SOURCE}" HPL2_VITAGL_FFP_CONTENT)

set(HPL2_VITAGL_FFP_FIXED_POSITION_CASE_ORIGINAL [=[
	case GL_FIXED:
		ffp_vertex_attrib_fixed_pos_mask = size - 1;
		attributes->format = SCE_GXM_ATTRIBUTE_FORMAT_F32;
		bpe = 4;
		break;
]=])
set(HPL2_VITAGL_FFP_FIXED_NORMAL_CASE_ORIGINAL [=[
	case GL_FIXED:
		ffp_vertex_attrib_fixed_mask |= (1 << 0);
		attributes->format = SCE_GXM_ATTRIBUTE_FORMAT_F32;
		bpe = 4;
		break;
]=])
set(HPL2_VITAGL_FFP_FIXED_TEXCOORD_CASE_ORIGINAL [=[
	case GL_FIXED:
		ffp_vertex_attrib_fixed_mask |= (1 << (client_texture_unit + 1));
		attributes->format = SCE_GXM_ATTRIBUTE_FORMAT_F32;
		bpe = 4;
		break;
]=])
set(HPL2_VITAGL_FFP_FIXED_POSITION_CASE_PATCHED [=[
	/* HPL2 extension-free build: fixed positions are unsupported. */
]=])
set(HPL2_VITAGL_FFP_FIXED_NORMAL_CASE_PATCHED [=[
	/* HPL2 extension-free build: fixed normals are unsupported. */
]=])
set(HPL2_VITAGL_FFP_FIXED_TEXCOORD_CASE_PATCHED [=[
	/* HPL2 extension-free build: fixed texcoords are unsupported. */
]=])
foreach(HPL2_VITAGL_FFP_FIXED_CASE IN ITEMS POSITION NORMAL TEXCOORD)
    set(HPL2_VITAGL_FFP_FIXED_CASE_ORIGINAL
        "${HPL2_VITAGL_FFP_FIXED_${HPL2_VITAGL_FFP_FIXED_CASE}_CASE_ORIGINAL}")
    set(HPL2_VITAGL_FFP_FIXED_CASE_PATCHED
        "${HPL2_VITAGL_FFP_FIXED_${HPL2_VITAGL_FFP_FIXED_CASE}_CASE_PATCHED}")
    string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
        "${HPL2_VITAGL_FFP_FIXED_CASE_ORIGINAL}"
        HPL2_VITAGL_FFP_FIXED_CASE_ORIGINAL_POS)
    string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
        "${HPL2_VITAGL_FFP_FIXED_CASE_PATCHED}"
        HPL2_VITAGL_FFP_FIXED_CASE_PATCHED_POS)
    if(NOT HPL2_VITAGL_FFP_FIXED_CASE_ORIGINAL_POS EQUAL -1)
        if(NOT HPL2_VITAGL_FFP_FIXED_CASE_PATCHED_POS EQUAL -1)
            message(FATAL_ERROR
                "Pinned vitaGL contains conflicting ${HPL2_VITAGL_FFP_FIXED_CASE} GL_FIXED cases")
        endif()
        string(REPLACE "${HPL2_VITAGL_FFP_FIXED_CASE_ORIGINAL}"
            "${HPL2_VITAGL_FFP_FIXED_CASE_PATCHED}"
            HPL2_VITAGL_FFP_CONTENT "${HPL2_VITAGL_FFP_CONTENT}")
    elseif(HPL2_VITAGL_FFP_FIXED_CASE_PATCHED_POS EQUAL -1)
        message(FATAL_ERROR
            "Pinned vitaGL ${HPL2_VITAGL_FFP_FIXED_CASE} GL_FIXED anchor changed")
    endif()
endforeach()

# The pinned non-high-FFP build exposes two client texture-coordinate arrays
# (units 0 and 1).  Upstream's range check is both compiled out with
# SKIP_ERROR_HANDLING and off by one, so selecting unit 2 lets
# glTexCoordPointer index one element past every FFP vertex array.  Reject an
# unsupported unit unconditionally, and independently validate the selected
# unit at the pointer entry point before any array indexing.
set(HPL2_VITAGL_FFP_CLIENT_ACTIVE_ORIGINAL [=[
void glClientActiveTexture(GLenum texture) {
	THREAD_SAFE()

#ifdef HAVE_DLISTS
	// Enqueueing function to a display list if one is being compiled
	if (_vgl_enqueue_list_func(glClientActiveTexture, DLIST_FUNC_U32, texture))
		return;
#endif
#ifndef SKIP_ERROR_HANDLING
	if ((texture < GL_TEXTURE0) && (texture > GL_TEXTURE15)) {
		SET_GL_ERROR_WITH_VALUE(GL_INVALID_ENUM, texture)
	}
	if (texture - GL_TEXTURE0 > TEXTURE_COORDS_NUM) {
		vgl_log("%s:%d Attempting to use a too high client texture unit (GL_TEXTURE%d).\n", __FILE__, __LINE__, texture - GL_TEXTURE0);
	}
#endif
	client_texture_unit = texture - GL_TEXTURE0;
}
]=])
set(HPL2_VITAGL_FFP_CLIENT_ACTIVE_PATCHED [=[
void glClientActiveTexture(GLenum texture) {
	THREAD_SAFE()

#ifdef HAVE_DLISTS
	// Enqueueing function to a display list if one is being compiled
	if (_vgl_enqueue_list_func(glClientActiveTexture, DLIST_FUNC_U32, texture))
		return;
#endif
	/* HPL2 pinned build: reject unsupported client coordinate units before array indexing. */
	if (texture < GL_TEXTURE0 ||
			texture >= GL_TEXTURE0 + TEXTURE_COORDS_NUM) {
		SET_GL_ERROR_WITH_VALUE(GL_INVALID_ENUM, texture)
	}
	client_texture_unit = texture - GL_TEXTURE0;
}
]=])
string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
    "${HPL2_VITAGL_FFP_CLIENT_ACTIVE_ORIGINAL}"
    HPL2_VITAGL_FFP_CLIENT_ACTIVE_ORIGINAL_POS)
string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
    "${HPL2_VITAGL_FFP_CLIENT_ACTIVE_PATCHED}"
    HPL2_VITAGL_FFP_CLIENT_ACTIVE_PATCHED_POS)
if(NOT HPL2_VITAGL_FFP_CLIENT_ACTIVE_ORIGINAL_POS EQUAL -1)
    if(NOT HPL2_VITAGL_FFP_CLIENT_ACTIVE_PATCHED_POS EQUAL -1)
        message(FATAL_ERROR
            "Pinned vitaGL contains conflicting client texture-unit guards")
    endif()
    string(REPLACE "${HPL2_VITAGL_FFP_CLIENT_ACTIVE_ORIGINAL}"
        "${HPL2_VITAGL_FFP_CLIENT_ACTIVE_PATCHED}"
        HPL2_VITAGL_FFP_CONTENT "${HPL2_VITAGL_FFP_CONTENT}")
elseif(HPL2_VITAGL_FFP_CLIENT_ACTIVE_PATCHED_POS EQUAL -1)
    message(FATAL_ERROR
        "Pinned vitaGL client texture-unit anchor changed")
endif()

set(HPL2_VITAGL_FFP_TEXCOORD_POINTER_GUARD_ORIGINAL [=[
#endif

	ffp_vertex_attrib_offsets[FFP_ATTRIB_TEX(client_texture_unit)] = (uint32_t)pointer;
]=])
set(HPL2_VITAGL_FFP_TEXCOORD_POINTER_GUARD_PATCHED [=[
#endif

	/* HPL2 pinned build: never index FFP arrays with invalid client texture state. */
	if (client_texture_unit < 0 || client_texture_unit >= TEXTURE_COORDS_NUM) {
		SET_GL_ERROR_WITH_VALUE(GL_INVALID_OPERATION, client_texture_unit)
	}

	ffp_vertex_attrib_offsets[FFP_ATTRIB_TEX(client_texture_unit)] = (uint32_t)pointer;
]=])
string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
    "${HPL2_VITAGL_FFP_TEXCOORD_POINTER_GUARD_ORIGINAL}"
    HPL2_VITAGL_FFP_TEXCOORD_POINTER_GUARD_ORIGINAL_POS)
string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
    "${HPL2_VITAGL_FFP_TEXCOORD_POINTER_GUARD_PATCHED}"
    HPL2_VITAGL_FFP_TEXCOORD_POINTER_GUARD_PATCHED_POS)
if(NOT HPL2_VITAGL_FFP_TEXCOORD_POINTER_GUARD_ORIGINAL_POS EQUAL -1)
    if(NOT HPL2_VITAGL_FFP_TEXCOORD_POINTER_GUARD_PATCHED_POS EQUAL -1)
        message(FATAL_ERROR
            "Pinned vitaGL contains conflicting texcoord pointer guards")
    endif()
    string(REPLACE "${HPL2_VITAGL_FFP_TEXCOORD_POINTER_GUARD_ORIGINAL}"
        "${HPL2_VITAGL_FFP_TEXCOORD_POINTER_GUARD_PATCHED}"
        HPL2_VITAGL_FFP_CONTENT "${HPL2_VITAGL_FFP_CONTENT}")
elseif(HPL2_VITAGL_FFP_TEXCOORD_POINTER_GUARD_PATCHED_POS EQUAL -1)
    message(FATAL_ERROR
        "Pinned vitaGL texcoord pointer anchor changed")
endif()

set(HPL2_VITAGL_FFP_FAILURE_HELPER_ORIGINAL [=[
combiner_mask ffp_combiner_mask = {.raw = 0};
#endif
#endif

SceGxmVertexAttribute ffp_vertex_attribute[FFP_VERTEX_ATTRIBS_NUM];
]=])
set(HPL2_VITAGL_FFP_FAILURE_HELPER_PATCHED [=[
combiner_mask ffp_combiner_mask = {.raw = 0};
#endif
#endif

static void hpl2_report_ffp_compile_failure(uint32_t stage, uint32_t mask,
		const char *cache_fname, const char *source, uint32_t source_size,
		const char *reason) {
	static GLboolean reported[2] = {GL_FALSE, GL_FALSE};
	if (stage > 1 || reported[stage])
		return;
	reported[stage] = GL_TRUE;

	const char *stage_name = stage == 0 ? "vertex" : "fragment";
	const SceShaccCgCompileOutput *output = shark_get_internal_compile_output();
	int diagnostics = output && output->diagnostics && output->diagnosticCount > 0
		? output->diagnosticCount : 0;
	sceClibPrintf("HPL2 vitaGL: FFP %s shader 0x%08X failed (%s); diagnostics=%d, cache=%s\n",
		stage_name, mask, reason, diagnostics, cache_fname);

#ifdef HPL2_VITA_DEBUG_DIAGNOSTICS
	char path[320];
	if (source && source_size) {
		snprintf(path, sizeof(path), "%s.failed.cg", cache_fname);
		SceUID source_file = sceIoOpen(path,
			SCE_O_WRONLY | SCE_O_TRUNC | SCE_O_CREAT, 0777);
		if (source_file >= 0) {
			sceIoWrite(source_file, source, source_size);
			sceIoClose(source_file);
		}
	}

	snprintf(path, sizeof(path), "%s.failed.log", cache_fname);
	SceUID log_file = sceIoOpen(path,
		SCE_O_WRONLY | SCE_O_TRUNC | SCE_O_CREAT, 0777);
	if (log_file >= 0) {
		char line[1024];
		int line_size = snprintf(line, sizeof(line),
			"stage=%s mask=0x%08X reason=%s diagnostics=%d\n",
			stage_name, mask, reason, diagnostics);
		if (line_size > 0)
			sceIoWrite(log_file, line, line_size < (int)sizeof(line)
				? line_size : (int)sizeof(line) - 1);
		int diagnostic_limit = diagnostics < 32 ? diagnostics : 32;
		for (int i = 0; i < diagnostic_limit; ++i) {
			const SceShaccCgDiagnosticMessage *diagnostic = &output->diagnostics[i];
			int source_line = diagnostic->location
				? diagnostic->location->lineNumber : -1;
			line_size = snprintf(line, sizeof(line), "[%d] level=%d line=%d %s\n",
				i, diagnostic->level, source_line,
				diagnostic->message ? diagnostic->message : "(no message)");
			if (line_size > 0)
				sceIoWrite(log_file, line, line_size < (int)sizeof(line)
					? line_size : (int)sizeof(line) - 1);
		}
		sceIoClose(log_file);
	}
#endif
}

static uint8_t hpl2_fail_ffp_compile(uint32_t stage, uint32_t mask,
		const char *cache_fname, const char *source, uint32_t source_size,
		const char *reason) {
	hpl2_report_ffp_compile_failure(stage, mask, cache_fname, source,
		source_size, reason);
	shark_clear_output();
	ffp_mask.raw = -1;
	ffp_dirty_vert = GL_TRUE;
	ffp_dirty_frag = GL_TRUE;
	ffp_dirty_vert_attr = 0xFFFF;
	vgl_error = GL_INVALID_OPERATION;
	return 0;
}

SceGxmVertexAttribute ffp_vertex_attribute[FFP_VERTEX_ATTRIBS_NUM];
]=])
set(HPL2_VITAGL_FFP_FAILURE_HELPER_PATCHED_ANCHOR
    "static void hpl2_report_ffp_compile_failure(uint32_t stage, uint32_t mask,")
string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
    "${HPL2_VITAGL_FFP_FAILURE_HELPER_ORIGINAL}"
    HPL2_VITAGL_FFP_FAILURE_HELPER_ORIGINAL_POS)
string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
    "${HPL2_VITAGL_FFP_FAILURE_HELPER_PATCHED_ANCHOR}"
    HPL2_VITAGL_FFP_FAILURE_HELPER_PATCHED_POS)
if(NOT HPL2_VITAGL_FFP_FAILURE_HELPER_ORIGINAL_POS EQUAL -1)
    if(NOT HPL2_VITAGL_FFP_FAILURE_HELPER_PATCHED_POS EQUAL -1)
        message(FATAL_ERROR
            "Pinned vitaGL contains both guarded and unguarded FFP helper anchors")
    endif()
    string(REPLACE "${HPL2_VITAGL_FFP_FAILURE_HELPER_ORIGINAL}"
        "${HPL2_VITAGL_FFP_FAILURE_HELPER_PATCHED}"
        HPL2_VITAGL_FFP_CONTENT "${HPL2_VITAGL_FFP_CONTENT}")
elseif(HPL2_VITAGL_FFP_FAILURE_HELPER_PATCHED_POS EQUAL -1)
    message(FATAL_ERROR
        "Pinned vitaGL FFP helper anchor changed; refusing an unsafe patch")
endif()

set(HPL2_VITAGL_FFP_OPTIONAL_CACHE_NAME_ORIGINAL [=[
		stage_name, mask, reason, diagnostics, cache_fname);

#ifdef HPL2_VITA_DEBUG_DIAGNOSTICS
	char path[320];
]=])
set(HPL2_VITAGL_FFP_OPTIONAL_CACHE_NAME_PATCHED [=[
		stage_name, mask, reason, diagnostics,
		cache_fname ? cache_fname : "(none)");

#ifdef HPL2_VITA_DEBUG_DIAGNOSTICS
	if (!cache_fname)
		return;
	char path[320];
]=])
string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
    "${HPL2_VITAGL_FFP_OPTIONAL_CACHE_NAME_ORIGINAL}"
    HPL2_VITAGL_FFP_OPTIONAL_CACHE_NAME_ORIGINAL_POS)
string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
    "${HPL2_VITAGL_FFP_OPTIONAL_CACHE_NAME_PATCHED}"
    HPL2_VITAGL_FFP_OPTIONAL_CACHE_NAME_PATCHED_POS)
if(NOT HPL2_VITAGL_FFP_OPTIONAL_CACHE_NAME_ORIGINAL_POS EQUAL -1)
    if(NOT HPL2_VITAGL_FFP_OPTIONAL_CACHE_NAME_PATCHED_POS EQUAL -1)
        message(FATAL_ERROR
            "Pinned vitaGL contains conflicting optional cache-name guards")
    endif()
    string(REPLACE "${HPL2_VITAGL_FFP_OPTIONAL_CACHE_NAME_ORIGINAL}"
        "${HPL2_VITAGL_FFP_OPTIONAL_CACHE_NAME_PATCHED}"
        HPL2_VITAGL_FFP_CONTENT "${HPL2_VITAGL_FFP_CONTENT}")
elseif(HPL2_VITAGL_FFP_OPTIONAL_CACHE_NAME_PATCHED_POS EQUAL -1)
    message(FATAL_ERROR
        "Pinned vitaGL optional cache-name anchor changed")
endif()

set(HPL2_VITAGL_FFP_NEGATIVE_CACHE_ORIGINAL [=[
static void hpl2_report_ffp_compile_failure(uint32_t stage, uint32_t mask,
]=])
set(HPL2_VITAGL_FFP_NEGATIVE_CACHE_PATCHED [=[
#define HPL2_FFP_FAILED_KEY_COUNT 32
typedef struct {
	GLboolean valid;
	GLboolean allow_disk_retry;
	uint8_t stage;
	char cache_name[256];
} hpl2_ffp_failed_key;

static hpl2_ffp_failed_key hpl2_ffp_failed_keys[HPL2_FFP_FAILED_KEY_COUNT];
static uint32_t hpl2_ffp_failed_key_count = 0;
static GLboolean hpl2_ffp_failed_keys_saturated = GL_FALSE;
static GLboolean hpl2_ffp_compiler_state_initialized = GL_FALSE;
static GLboolean hpl2_ffp_compiler_was_online = GL_FALSE;
static GLboolean hpl2_ffp_restart_attempted_offline = GL_FALSE;

static void hpl2_clear_ffp_failed_keys(void) {
	sceClibMemset(hpl2_ffp_failed_keys, 0, sizeof(hpl2_ffp_failed_keys));
	hpl2_ffp_failed_key_count = 0;
	hpl2_ffp_failed_keys_saturated = GL_FALSE;
}

static GLboolean hpl2_has_failed_ffp_key(uint32_t stage,
		const char *cache_name) {
	if (stage > 1 || !cache_name)
		return GL_FALSE;
	for (uint32_t i = 0; i < HPL2_FFP_FAILED_KEY_COUNT; ++i) {
		if (hpl2_ffp_failed_keys[i].valid &&
				hpl2_ffp_failed_keys[i].stage == stage &&
				!strcmp(hpl2_ffp_failed_keys[i].cache_name, cache_name))
			return GL_TRUE;
	}
	return GL_FALSE;
}

static GLboolean hpl2_should_suppress_ffp_compile(uint32_t stage,
		const char *cache_name) {
	return hpl2_ffp_failed_keys_saturated ||
		hpl2_has_failed_ffp_key(stage, cache_name);
}

static GLboolean hpl2_consume_failed_key_disk_retry(uint32_t stage,
		const char *cache_name) {
	if (stage > 1 || !cache_name)
		return GL_FALSE;
	for (uint32_t i = 0; i < hpl2_ffp_failed_key_count; ++i) {
		if (hpl2_ffp_failed_keys[i].valid &&
				hpl2_ffp_failed_keys[i].stage == stage &&
				!strcmp(hpl2_ffp_failed_keys[i].cache_name, cache_name))
			{
				GLboolean allowed = hpl2_ffp_failed_keys[i].allow_disk_retry;
				hpl2_ffp_failed_keys[i].allow_disk_retry = GL_FALSE;
				return allowed;
			}
	}
	return GL_FALSE;
}

static void hpl2_forget_failed_ffp_key(uint32_t stage,
		const char *cache_name) {
	if (stage > 1 || !cache_name)
		return;
	for (uint32_t i = 0; i < hpl2_ffp_failed_key_count; ++i) {
		if (hpl2_ffp_failed_keys[i].valid &&
				hpl2_ffp_failed_keys[i].stage == stage &&
				!strcmp(hpl2_ffp_failed_keys[i].cache_name, cache_name)) {
			for (uint32_t j = i + 1; j < hpl2_ffp_failed_key_count; ++j)
				hpl2_ffp_failed_keys[j - 1] = hpl2_ffp_failed_keys[j];
			--hpl2_ffp_failed_key_count;
			sceClibMemset(&hpl2_ffp_failed_keys[hpl2_ffp_failed_key_count],
				0, sizeof(hpl2_ffp_failed_keys[0]));
			return;
		}
	}
}

static GLboolean hpl2_ffp_cache_file_exists(const char *cache_name) {
	SceUID cache_file = sceIoOpen(cache_name, SCE_O_RDONLY, 0777);
	if (cache_file < 0)
		return GL_FALSE;
	sceIoClose(cache_file);
	return GL_TRUE;
}

static void hpl2_remember_failed_ffp_key(uint32_t stage,
		const char *cache_name, GLboolean allow_disk_retry) {
	if (hpl2_has_failed_ffp_key(stage, cache_name))
		return;
	if (stage > 1 || !cache_name)
		return;
	if (hpl2_ffp_failed_key_count >= HPL2_FFP_FAILED_KEY_COUNT) {
		hpl2_ffp_failed_keys_saturated = GL_TRUE;
		return;
	}
	hpl2_ffp_failed_key *entry =
		&hpl2_ffp_failed_keys[hpl2_ffp_failed_key_count++];
	entry->valid = GL_TRUE;
	entry->allow_disk_retry = allow_disk_retry;
	entry->stage = stage;
	snprintf(entry->cache_name, sizeof(entry->cache_name), "%s", cache_name);
	if (hpl2_ffp_failed_key_count >= HPL2_FFP_FAILED_KEY_COUNT)
		hpl2_ffp_failed_keys_saturated = GL_TRUE;
}

static GLboolean hpl2_prepare_ffp_compiler(void) {
	if (!hpl2_ffp_compiler_state_initialized) {
		hpl2_ffp_compiler_state_initialized = GL_TRUE;
		hpl2_ffp_compiler_was_online = is_shark_online;
	}

	if (is_shark_online) {
		if (!hpl2_ffp_compiler_was_online)
			hpl2_clear_ffp_failed_keys();
		hpl2_ffp_compiler_was_online = GL_TRUE;
		hpl2_ffp_restart_attempted_offline = GL_FALSE;
		return GL_TRUE;
	}

	if (hpl2_ffp_compiler_was_online)
		hpl2_ffp_restart_attempted_offline = GL_FALSE;
	hpl2_ffp_compiler_was_online = GL_FALSE;
	if (!hpl2_ffp_restart_attempted_offline) {
		hpl2_ffp_restart_attempted_offline = GL_TRUE;
		if (start_shader_compiler()) {
			hpl2_clear_ffp_failed_keys();
			hpl2_ffp_compiler_was_online = GL_TRUE;
			return GL_TRUE;
		}
	}
	return GL_FALSE;
}

static void hpl2_report_ffp_compile_failure(uint32_t stage, uint32_t mask,
]=])
set(HPL2_VITAGL_FFP_NEGATIVE_CACHE_PATCHED_ANCHOR
    "#define HPL2_FFP_FAILED_KEY_COUNT 32")
string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
    "${HPL2_VITAGL_FFP_NEGATIVE_CACHE_ORIGINAL}"
    HPL2_VITAGL_FFP_NEGATIVE_CACHE_ORIGINAL_POS)
string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
    "${HPL2_VITAGL_FFP_NEGATIVE_CACHE_PATCHED_ANCHOR}"
    HPL2_VITAGL_FFP_NEGATIVE_CACHE_PATCHED_POS)
if(NOT HPL2_VITAGL_FFP_NEGATIVE_CACHE_PATCHED_POS EQUAL -1)
    # Already patched; the original report signature intentionally remains.
elseif(NOT HPL2_VITAGL_FFP_NEGATIVE_CACHE_ORIGINAL_POS EQUAL -1)
    string(REPLACE "${HPL2_VITAGL_FFP_NEGATIVE_CACHE_ORIGINAL}"
        "${HPL2_VITAGL_FFP_NEGATIVE_CACHE_PATCHED}"
        HPL2_VITAGL_FFP_CONTENT "${HPL2_VITAGL_FFP_CONTENT}")
else()
    message(FATAL_ERROR
        "Pinned vitaGL FFP negative-cache anchor changed")
endif()

set(HPL2_VITAGL_FFP_NEGATIVE_STATE_LEGACY [=[
static uint32_t hpl2_ffp_failed_key_next = 0;
static GLboolean hpl2_ffp_compiler_state_initialized = GL_FALSE;
]=])
set(HPL2_VITAGL_FFP_NEGATIVE_STATE_PATCHED [=[
static uint32_t hpl2_ffp_failed_key_count = 0;
static GLboolean hpl2_ffp_failed_keys_saturated = GL_FALSE;
static GLboolean hpl2_ffp_compiler_state_initialized = GL_FALSE;
]=])
string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
    "${HPL2_VITAGL_FFP_NEGATIVE_STATE_LEGACY}"
    HPL2_VITAGL_FFP_NEGATIVE_STATE_LEGACY_POS)
string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
    "${HPL2_VITAGL_FFP_NEGATIVE_STATE_PATCHED}"
    HPL2_VITAGL_FFP_NEGATIVE_STATE_PATCHED_POS)
if(NOT HPL2_VITAGL_FFP_NEGATIVE_STATE_LEGACY_POS EQUAL -1)
    string(REPLACE "${HPL2_VITAGL_FFP_NEGATIVE_STATE_LEGACY}"
        "${HPL2_VITAGL_FFP_NEGATIVE_STATE_PATCHED}"
        HPL2_VITAGL_FFP_CONTENT "${HPL2_VITAGL_FFP_CONTENT}")
elseif(HPL2_VITAGL_FFP_NEGATIVE_STATE_PATCHED_POS EQUAL -1)
    message(FATAL_ERROR "Pinned vitaGL failed-key state anchor changed")
endif()

set(HPL2_VITAGL_FFP_FAILED_KEY_DISK_FLAG_ORIGINAL [=[
typedef struct {
	GLboolean valid;
	uint8_t stage;
]=])
set(HPL2_VITAGL_FFP_FAILED_KEY_DISK_FLAG_PATCHED [=[
typedef struct {
	GLboolean valid;
	GLboolean allow_disk_retry;
	uint8_t stage;
]=])
string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
    "${HPL2_VITAGL_FFP_FAILED_KEY_DISK_FLAG_ORIGINAL}"
    HPL2_VITAGL_FFP_FAILED_KEY_DISK_FLAG_ORIGINAL_POS)
string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
    "${HPL2_VITAGL_FFP_FAILED_KEY_DISK_FLAG_PATCHED}"
    HPL2_VITAGL_FFP_FAILED_KEY_DISK_FLAG_PATCHED_POS)
if(NOT HPL2_VITAGL_FFP_FAILED_KEY_DISK_FLAG_ORIGINAL_POS EQUAL -1)
    string(REPLACE "${HPL2_VITAGL_FFP_FAILED_KEY_DISK_FLAG_ORIGINAL}"
        "${HPL2_VITAGL_FFP_FAILED_KEY_DISK_FLAG_PATCHED}"
        HPL2_VITAGL_FFP_CONTENT "${HPL2_VITAGL_FFP_CONTENT}")
elseif(HPL2_VITAGL_FFP_FAILED_KEY_DISK_FLAG_PATCHED_POS EQUAL -1)
    message(FATAL_ERROR "Pinned vitaGL failed-key disk flag anchor changed")
endif()

set(HPL2_VITAGL_FFP_NEGATIVE_CLEAR_LEGACY
    "\thpl2_ffp_failed_key_next = 0;")
set(HPL2_VITAGL_FFP_NEGATIVE_CLEAR_PATCHED
    "\thpl2_ffp_failed_key_count = 0;\n\thpl2_ffp_failed_keys_saturated = GL_FALSE;")
string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
    "${HPL2_VITAGL_FFP_NEGATIVE_CLEAR_LEGACY}"
    HPL2_VITAGL_FFP_NEGATIVE_CLEAR_LEGACY_POS)
string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
    "${HPL2_VITAGL_FFP_NEGATIVE_CLEAR_PATCHED}"
    HPL2_VITAGL_FFP_NEGATIVE_CLEAR_PATCHED_POS)
if(NOT HPL2_VITAGL_FFP_NEGATIVE_CLEAR_LEGACY_POS EQUAL -1)
    string(REPLACE "${HPL2_VITAGL_FFP_NEGATIVE_CLEAR_LEGACY}"
        "${HPL2_VITAGL_FFP_NEGATIVE_CLEAR_PATCHED}"
        HPL2_VITAGL_FFP_CONTENT "${HPL2_VITAGL_FFP_CONTENT}")
elseif(HPL2_VITAGL_FFP_NEGATIVE_CLEAR_PATCHED_POS EQUAL -1)
    message(FATAL_ERROR "Pinned vitaGL failed-key clear anchor changed")
endif()

set(HPL2_VITAGL_FFP_NEGATIVE_HELPERS_ORIGINAL [=[
	return GL_FALSE;
}

static void hpl2_remember_failed_ffp_key(uint32_t stage,
]=])
set(HPL2_VITAGL_FFP_NEGATIVE_HELPERS_PATCHED [=[
	return GL_FALSE;
}

static GLboolean hpl2_should_suppress_ffp_compile(uint32_t stage,
		const char *cache_name) {
	return hpl2_ffp_failed_keys_saturated ||
		hpl2_has_failed_ffp_key(stage, cache_name);
}

static GLboolean hpl2_consume_failed_key_disk_retry(uint32_t stage,
		const char *cache_name) {
	if (stage > 1 || !cache_name)
		return GL_FALSE;
	for (uint32_t i = 0; i < hpl2_ffp_failed_key_count; ++i) {
		if (hpl2_ffp_failed_keys[i].valid &&
				hpl2_ffp_failed_keys[i].stage == stage &&
				!strcmp(hpl2_ffp_failed_keys[i].cache_name, cache_name))
			{
				GLboolean allowed = hpl2_ffp_failed_keys[i].allow_disk_retry;
				hpl2_ffp_failed_keys[i].allow_disk_retry = GL_FALSE;
				return allowed;
			}
	}
	return GL_FALSE;
}

static void hpl2_forget_failed_ffp_key(uint32_t stage,
		const char *cache_name) {
	if (stage > 1 || !cache_name)
		return;
	for (uint32_t i = 0; i < hpl2_ffp_failed_key_count; ++i) {
		if (hpl2_ffp_failed_keys[i].valid &&
				hpl2_ffp_failed_keys[i].stage == stage &&
				!strcmp(hpl2_ffp_failed_keys[i].cache_name, cache_name)) {
			for (uint32_t j = i + 1; j < hpl2_ffp_failed_key_count; ++j)
				hpl2_ffp_failed_keys[j - 1] = hpl2_ffp_failed_keys[j];
			--hpl2_ffp_failed_key_count;
			sceClibMemset(&hpl2_ffp_failed_keys[hpl2_ffp_failed_key_count],
				0, sizeof(hpl2_ffp_failed_keys[0]));
			return;
		}
	}
}

static GLboolean hpl2_ffp_cache_file_exists(const char *cache_name) {
	SceUID cache_file = sceIoOpen(cache_name, SCE_O_RDONLY, 0777);
	if (cache_file < 0)
		return GL_FALSE;
	sceIoClose(cache_file);
	return GL_TRUE;
}

static void hpl2_remember_failed_ffp_key(uint32_t stage,
]=])
string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
    "${HPL2_VITAGL_FFP_NEGATIVE_HELPERS_ORIGINAL}"
    HPL2_VITAGL_FFP_NEGATIVE_HELPERS_ORIGINAL_POS)
string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
    "${HPL2_VITAGL_FFP_NEGATIVE_HELPERS_PATCHED}"
    HPL2_VITAGL_FFP_NEGATIVE_HELPERS_PATCHED_POS)
if(NOT HPL2_VITAGL_FFP_NEGATIVE_HELPERS_ORIGINAL_POS EQUAL -1)
    if(NOT HPL2_VITAGL_FFP_NEGATIVE_HELPERS_PATCHED_POS EQUAL -1)
        message(FATAL_ERROR "Pinned vitaGL contains mixed failed-key helpers")
    endif()
    string(REPLACE "${HPL2_VITAGL_FFP_NEGATIVE_HELPERS_ORIGINAL}"
        "${HPL2_VITAGL_FFP_NEGATIVE_HELPERS_PATCHED}"
        HPL2_VITAGL_FFP_CONTENT "${HPL2_VITAGL_FFP_CONTENT}")
elseif(HPL2_VITAGL_FFP_NEGATIVE_HELPERS_PATCHED_POS EQUAL -1)
    message(FATAL_ERROR "Pinned vitaGL failed-key helper anchor changed")
endif()

set(HPL2_VITAGL_FFP_NEGATIVE_REMEMBER_LEGACY [=[
	if (stage > 1 || !cache_name)
		return;
	hpl2_ffp_failed_key *entry =
		&hpl2_ffp_failed_keys[hpl2_ffp_failed_key_next];
	entry->valid = GL_TRUE;
	entry->stage = stage;
	snprintf(entry->cache_name, sizeof(entry->cache_name), "%s", cache_name);
	hpl2_ffp_failed_key_next =
		(hpl2_ffp_failed_key_next + 1) % HPL2_FFP_FAILED_KEY_COUNT;
]=])
set(HPL2_VITAGL_FFP_NEGATIVE_REMEMBER_PATCHED [=[
	if (stage > 1 || !cache_name)
		return;
	if (hpl2_ffp_failed_key_count >= HPL2_FFP_FAILED_KEY_COUNT) {
		hpl2_ffp_failed_keys_saturated = GL_TRUE;
		return;
	}
	hpl2_ffp_failed_key *entry =
		&hpl2_ffp_failed_keys[hpl2_ffp_failed_key_count++];
	entry->valid = GL_TRUE;
	entry->allow_disk_retry = allow_disk_retry;
	entry->stage = stage;
	snprintf(entry->cache_name, sizeof(entry->cache_name), "%s", cache_name);
	if (hpl2_ffp_failed_key_count >= HPL2_FFP_FAILED_KEY_COUNT)
		hpl2_ffp_failed_keys_saturated = GL_TRUE;
]=])
string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
    "${HPL2_VITAGL_FFP_NEGATIVE_REMEMBER_LEGACY}"
    HPL2_VITAGL_FFP_NEGATIVE_REMEMBER_LEGACY_POS)
string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
    "${HPL2_VITAGL_FFP_NEGATIVE_REMEMBER_PATCHED}"
    HPL2_VITAGL_FFP_NEGATIVE_REMEMBER_PATCHED_POS)
if(NOT HPL2_VITAGL_FFP_NEGATIVE_REMEMBER_LEGACY_POS EQUAL -1)
    string(REPLACE "${HPL2_VITAGL_FFP_NEGATIVE_REMEMBER_LEGACY}"
        "${HPL2_VITAGL_FFP_NEGATIVE_REMEMBER_PATCHED}"
        HPL2_VITAGL_FFP_CONTENT "${HPL2_VITAGL_FFP_CONTENT}")
elseif(HPL2_VITAGL_FFP_NEGATIVE_REMEMBER_PATCHED_POS EQUAL -1)
    message(FATAL_ERROR "Pinned vitaGL failed-key insertion anchor changed")
endif()

set(HPL2_VITAGL_FFP_REMEMBER_SIGNATURE_ORIGINAL [=[
static void hpl2_remember_failed_ffp_key(uint32_t stage,
		const char *cache_name) {
]=])
set(HPL2_VITAGL_FFP_REMEMBER_SIGNATURE_PATCHED [=[
static void hpl2_remember_failed_ffp_key(uint32_t stage,
		const char *cache_name, GLboolean allow_disk_retry) {
]=])
string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
    "${HPL2_VITAGL_FFP_REMEMBER_SIGNATURE_ORIGINAL}"
    HPL2_VITAGL_FFP_REMEMBER_SIGNATURE_ORIGINAL_POS)
string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
    "${HPL2_VITAGL_FFP_REMEMBER_SIGNATURE_PATCHED}"
    HPL2_VITAGL_FFP_REMEMBER_SIGNATURE_PATCHED_POS)
if(NOT HPL2_VITAGL_FFP_REMEMBER_SIGNATURE_ORIGINAL_POS EQUAL -1)
    string(REPLACE "${HPL2_VITAGL_FFP_REMEMBER_SIGNATURE_ORIGINAL}"
        "${HPL2_VITAGL_FFP_REMEMBER_SIGNATURE_PATCHED}"
        HPL2_VITAGL_FFP_CONTENT "${HPL2_VITAGL_FFP_CONTENT}")
elseif(HPL2_VITAGL_FFP_REMEMBER_SIGNATURE_PATCHED_POS EQUAL -1)
    message(FATAL_ERROR "Pinned vitaGL failed-key signature anchor changed")
endif()

set(HPL2_VITAGL_FFP_REMEMBER_FAILURE_ORIGINAL [=[
	hpl2_report_ffp_compile_failure(stage, mask, cache_fname, source,
		source_size, reason);
	shark_clear_output();
]=])
set(HPL2_VITAGL_FFP_REMEMBER_FAILURE_PATCHED [=[
	hpl2_report_ffp_compile_failure(stage, mask, cache_fname, source,
		source_size, reason);
	GLboolean allow_disk_retry = reason &&
		(!strcmp(reason, "runtime compiler unavailable") ||
		 !strcmp(reason, "compiler returned no program"));
	hpl2_remember_failed_ffp_key(stage, cache_fname, allow_disk_retry);
	shark_clear_output();
]=])
set(HPL2_VITAGL_FFP_REMEMBER_FAILURE_PATCHED_ANCHOR
    "hpl2_remember_failed_ffp_key(stage, cache_fname")
string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
    "${HPL2_VITAGL_FFP_REMEMBER_FAILURE_ORIGINAL}"
    HPL2_VITAGL_FFP_REMEMBER_FAILURE_ORIGINAL_POS)
string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
    "${HPL2_VITAGL_FFP_REMEMBER_FAILURE_PATCHED_ANCHOR}"
    HPL2_VITAGL_FFP_REMEMBER_FAILURE_PATCHED_POS)
if(NOT HPL2_VITAGL_FFP_REMEMBER_FAILURE_ORIGINAL_POS EQUAL -1)
    if(NOT HPL2_VITAGL_FFP_REMEMBER_FAILURE_PATCHED_POS EQUAL -1)
        message(FATAL_ERROR
            "Pinned vitaGL contains conflicting failed-key recording anchors")
    endif()
    string(REPLACE "${HPL2_VITAGL_FFP_REMEMBER_FAILURE_ORIGINAL}"
        "${HPL2_VITAGL_FFP_REMEMBER_FAILURE_PATCHED}"
        HPL2_VITAGL_FFP_CONTENT "${HPL2_VITAGL_FFP_CONTENT}")
elseif(HPL2_VITAGL_FFP_REMEMBER_FAILURE_PATCHED_POS EQUAL -1)
    message(FATAL_ERROR
        "Pinned vitaGL failed-key recording anchor changed")
endif()

set(HPL2_VITAGL_FFP_REMEMBER_REASON_LEGACY [=[
	hpl2_remember_failed_ffp_key(stage, cache_fname);
	shark_clear_output();
]=])
set(HPL2_VITAGL_FFP_REMEMBER_REASON_PATCHED [=[
	GLboolean allow_disk_retry = reason &&
		(!strcmp(reason, "runtime compiler unavailable") ||
		 !strcmp(reason, "compiler returned no program"));
	hpl2_remember_failed_ffp_key(stage, cache_fname, allow_disk_retry);
	shark_clear_output();
]=])
string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
    "${HPL2_VITAGL_FFP_REMEMBER_REASON_LEGACY}"
    HPL2_VITAGL_FFP_REMEMBER_REASON_LEGACY_POS)
string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
    "${HPL2_VITAGL_FFP_REMEMBER_REASON_PATCHED}"
    HPL2_VITAGL_FFP_REMEMBER_REASON_PATCHED_POS)
if(NOT HPL2_VITAGL_FFP_REMEMBER_REASON_LEGACY_POS EQUAL -1)
    string(REPLACE "${HPL2_VITAGL_FFP_REMEMBER_REASON_LEGACY}"
        "${HPL2_VITAGL_FFP_REMEMBER_REASON_PATCHED}"
        HPL2_VITAGL_FFP_CONTENT "${HPL2_VITAGL_FFP_CONTENT}")
elseif(HPL2_VITAGL_FFP_REMEMBER_REASON_PATCHED_POS EQUAL -1)
    message(FATAL_ERROR "Pinned vitaGL failed-key reason anchor changed")
endif()

set(HPL2_VITAGL_FFP_CACHE_IDENTITIES_ORIGINAL [=[
	uint32_t vert_shader_mask = mask.raw & VERTEX_SHADER_MASK;
	uint32_t frag_shader_mask = mask.raw & FRAGMENT_SHADER_MASK;
	
#ifdef DISABLE_TEXTURE_COMBINER
]=])
set(HPL2_VITAGL_FFP_CACHE_IDENTITIES_PATCHED [=[
	uint32_t vert_shader_mask = mask.raw & VERTEX_SHADER_MASK;
	uint32_t frag_shader_mask = mask.raw & FRAGMENT_SHADER_MASK;
	char hpl2_vertex_cache_name[256];
	char hpl2_fragment_cache_name[256];
#ifdef HAVE_HIGH_FFP_TEXUNITS
	snprintf(hpl2_vertex_cache_name, sizeof(hpl2_vertex_cache_name),
		"ux0:data/shader_cache/v%d/v/%016llX-%d.gxp",
		FFP_SHADER_CACHE_MAGIC, vert_shader_mask, WVP_ON_GPU);
#else
	snprintf(hpl2_vertex_cache_name, sizeof(hpl2_vertex_cache_name),
		"ux0:data/shader_cache/v%d/v/%08X-%d.gxp",
		FFP_SHADER_CACHE_MAGIC, vert_shader_mask, WVP_ON_GPU);
#endif
#ifndef DISABLE_TEXTURE_COMBINER
#ifdef HAVE_HIGH_FFP_TEXUNITS
	snprintf(hpl2_fragment_cache_name, sizeof(hpl2_fragment_cache_name),
		"ux0:data/shader_cache/v%d/f/%016llX-%016llX-%08X.gxp",
		FFP_SHADER_CACHE_MAGIC, frag_shader_mask,
		cmb_mask.raw_high, cmb_mask.raw_low);
#else
	snprintf(hpl2_fragment_cache_name, sizeof(hpl2_fragment_cache_name),
		"ux0:data/shader_cache/v%d/f/%08X-%016llX.gxp",
		FFP_SHADER_CACHE_MAGIC, frag_shader_mask, cmb_mask.raw);
#endif
#else
#ifdef HAVE_HIGH_FFP_TEXUNITS
	snprintf(hpl2_fragment_cache_name, sizeof(hpl2_fragment_cache_name),
		"ux0:data/shader_cache/v%d/f/%016llX-0000000000000000.gxp",
		FFP_SHADER_CACHE_MAGIC, frag_shader_mask);
#else
	snprintf(hpl2_fragment_cache_name, sizeof(hpl2_fragment_cache_name),
		"ux0:data/shader_cache/v%d/f/%08X-0000000000000000.gxp",
		FFP_SHADER_CACHE_MAGIC, frag_shader_mask);
#endif
#endif
	
#ifdef DISABLE_TEXTURE_COMBINER
]=])
string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
    "${HPL2_VITAGL_FFP_CACHE_IDENTITIES_ORIGINAL}"
    HPL2_VITAGL_FFP_CACHE_IDENTITIES_ORIGINAL_POS)
string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
    "${HPL2_VITAGL_FFP_CACHE_IDENTITIES_PATCHED}"
    HPL2_VITAGL_FFP_CACHE_IDENTITIES_PATCHED_POS)
if(NOT HPL2_VITAGL_FFP_CACHE_IDENTITIES_ORIGINAL_POS EQUAL -1)
    if(NOT HPL2_VITAGL_FFP_CACHE_IDENTITIES_PATCHED_POS EQUAL -1)
        message(FATAL_ERROR "Pinned vitaGL contains mixed FFP cache identities")
    endif()
    string(REPLACE "${HPL2_VITAGL_FFP_CACHE_IDENTITIES_ORIGINAL}"
        "${HPL2_VITAGL_FFP_CACHE_IDENTITIES_PATCHED}"
        HPL2_VITAGL_FFP_CONTENT "${HPL2_VITAGL_FFP_CONTENT}")
elseif(HPL2_VITAGL_FFP_CACHE_IDENTITIES_PATCHED_POS EQUAL -1)
    message(FATAL_ERROR "Pinned vitaGL FFP cache-identity anchor changed")
endif()

set(HPL2_VITAGL_FFP_EARLY_FAILED_KEY_GATE_ORIGINAL [=[
	// Checking if vertex shader requires a recompilation
]=])
set(HPL2_VITAGL_FFP_EARLY_FAILED_KEY_GATE_PATCHED [=[
	// Suppress a known failed pipeline before recreating either patched
	// program. A newly supplied disk entry is still tried first when the
	// corresponding base program is absent from the RAM cache.
	if (hpl2_ffp_failed_key_count || hpl2_ffp_failed_keys_saturated)
		hpl2_prepare_ffp_compiler();
	GLboolean hpl2_vertex_failed =
		hpl2_has_failed_ffp_key(0, hpl2_vertex_cache_name);
	GLboolean hpl2_fragment_failed =
		hpl2_has_failed_ffp_key(1, hpl2_fragment_cache_name);
	GLboolean hpl2_vertex_disk_retry = ffp_dirty_vert &&
		hpl2_vertex_failed &&
		hpl2_consume_failed_key_disk_retry(0, hpl2_vertex_cache_name) &&
		hpl2_ffp_cache_file_exists(hpl2_vertex_cache_name);
	GLboolean hpl2_fragment_disk_retry = ffp_dirty_frag &&
		hpl2_fragment_failed &&
		hpl2_consume_failed_key_disk_retry(1, hpl2_fragment_cache_name) &&
		hpl2_ffp_cache_file_exists(hpl2_fragment_cache_name);
	if ((hpl2_vertex_failed ||
			(ffp_dirty_vert && hpl2_ffp_failed_keys_saturated)) &&
			!hpl2_vertex_disk_retry)
		return hpl2_fail_ffp_compile(0, vert_shader_mask,
			hpl2_vertex_cache_name, NULL, 0, "previous failure suppressed");
	if ((hpl2_fragment_failed ||
			(ffp_dirty_frag && hpl2_ffp_failed_keys_saturated)) &&
			!hpl2_fragment_disk_retry)
		return hpl2_fail_ffp_compile(1, frag_shader_mask,
			hpl2_fragment_cache_name, NULL, 0, "previous failure suppressed");

	// Checking if vertex shader requires a recompilation
]=])
# Migrate the short-lived operand order that probed the filesystem before
# consuming its one permitted retry. Consumption must happen first so a
# missing or repeatedly recreated file cannot cause per-draw I/O.
string(REPLACE
    "\t\thpl2_ffp_cache_file_exists(hpl2_vertex_cache_name) &&\n\t\thpl2_consume_failed_key_disk_retry(0, hpl2_vertex_cache_name);"
    "\t\thpl2_consume_failed_key_disk_retry(0, hpl2_vertex_cache_name) &&\n\t\thpl2_ffp_cache_file_exists(hpl2_vertex_cache_name);"
    HPL2_VITAGL_FFP_CONTENT "${HPL2_VITAGL_FFP_CONTENT}")
string(REPLACE
    "\t\thpl2_ffp_cache_file_exists(hpl2_fragment_cache_name) &&\n\t\thpl2_consume_failed_key_disk_retry(1, hpl2_fragment_cache_name);"
    "\t\thpl2_consume_failed_key_disk_retry(1, hpl2_fragment_cache_name) &&\n\t\thpl2_ffp_cache_file_exists(hpl2_fragment_cache_name);"
    HPL2_VITAGL_FFP_CONTENT "${HPL2_VITAGL_FFP_CONTENT}")
string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
    "${HPL2_VITAGL_FFP_EARLY_FAILED_KEY_GATE_ORIGINAL}"
    HPL2_VITAGL_FFP_EARLY_FAILED_KEY_GATE_ORIGINAL_POS)
string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
    "${HPL2_VITAGL_FFP_EARLY_FAILED_KEY_GATE_PATCHED}"
    HPL2_VITAGL_FFP_EARLY_FAILED_KEY_GATE_PATCHED_POS)
if(NOT HPL2_VITAGL_FFP_EARLY_FAILED_KEY_GATE_PATCHED_POS EQUAL -1)
    # Already patched; the original one-line comment intentionally remains
    # at the end of the guarded block.
elseif(NOT HPL2_VITAGL_FFP_EARLY_FAILED_KEY_GATE_ORIGINAL_POS EQUAL -1)
    string(REPLACE "${HPL2_VITAGL_FFP_EARLY_FAILED_KEY_GATE_ORIGINAL}"
        "${HPL2_VITAGL_FFP_EARLY_FAILED_KEY_GATE_PATCHED}"
        HPL2_VITAGL_FFP_CONTENT "${HPL2_VITAGL_FFP_CONTENT}")
else()
    message(FATAL_ERROR "Pinned vitaGL early failed-key gate changed")
endif()

set(HPL2_VITAGL_FFP_VERTEX_COMPILE_ORIGINAL [=[
			// Restarting vitaShaRK if we released it before
			if (!is_shark_online)
				start_shader_compiler();

			// Compiling the new shader
			char vshader[8192];
			sprintf(vshader, ffp_vert_src, mask.clip_planes_num, mask.num_textures, mask.has_colors, mask.lights_num, mask.shading_mode, mask.normalize, mask.fixed_mask, mask.pos_fixed_mask, WVP_ON_GPU, mask.fast_perspective_correction);
			uint32_t size = strlen(vshader);
			SceGxmProgram *t = shark_compile_shader_extended(vshader, &size, SHARK_VERTEX_SHADER, compiler_opts, compiler_fastmath, compiler_fastprecision, compiler_fastint);
			ffp_vertex_program = (SceGxmProgram *)vglMalloc(size);
			vgl_fast_memcpy((void *)ffp_vertex_program, (void *)t, size);
			shark_clear_output();
				
			// Saving compiled shader in filesystem cache
]=])
set(HPL2_VITAGL_FFP_VERTEX_COMPILE_PATCHED [=[
			// Generate first so an unavailable compiler still leaves actionable input.
			char vshader[8192];
			sprintf(vshader, ffp_vert_src, mask.clip_planes_num, mask.num_textures, mask.has_colors, mask.lights_num, mask.shading_mode, mask.normalize, mask.fixed_mask, mask.pos_fixed_mask, WVP_ON_GPU, mask.fast_perspective_correction);
			uint32_t source_size = strlen(vshader);

			// Restarting vitaShaRK if we released it before
			if (!is_shark_online && !start_shader_compiler())
				return hpl2_fail_ffp_compile(0, vert_shader_mask, fname,
					vshader, source_size, "runtime compiler unavailable");

			// Compiling the new shader
			uint32_t size = source_size;
			SceGxmProgram *t = shark_compile_shader_extended(vshader, &size, SHARK_VERTEX_SHADER, compiler_opts, compiler_fastmath, compiler_fastprecision, compiler_fastint);
			if ((!t || !size) &&
					(compiler_opts != SHARK_OPT_DEFAULT || compiler_fastmath ||
					 compiler_fastprecision || compiler_fastint)) {
				shark_clear_output();
				size = source_size;
				t = shark_compile_shader_extended(vshader, &size,
					SHARK_VERTEX_SHADER, SHARK_OPT_DEFAULT,
					SHARK_DISABLE, SHARK_DISABLE, SHARK_DISABLE);
			}
			if (!t || !size)
				return hpl2_fail_ffp_compile(0, vert_shader_mask, fname,
					vshader, source_size,
					"compiler returned no program after safe retry");
			ffp_vertex_program = (SceGxmProgram *)vglMalloc(size);
			if (!ffp_vertex_program)
				return hpl2_fail_ffp_compile(0, vert_shader_mask, fname,
					vshader, source_size, "program copy allocation failed");
			vgl_fast_memcpy((void *)ffp_vertex_program, (void *)t, size);
			shark_clear_output();
				
			// Saving compiled shader in filesystem cache
]=])
set(HPL2_VITAGL_FFP_VERTEX_COMPILE_PATCHED_ANCHOR
    "return hpl2_fail_ffp_compile(0, vert_shader_mask, fname,")
string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
    "${HPL2_VITAGL_FFP_VERTEX_COMPILE_ORIGINAL}"
    HPL2_VITAGL_FFP_VERTEX_COMPILE_ORIGINAL_POS)
string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
    "${HPL2_VITAGL_FFP_VERTEX_COMPILE_PATCHED_ANCHOR}"
    HPL2_VITAGL_FFP_VERTEX_COMPILE_PATCHED_POS)
if(NOT HPL2_VITAGL_FFP_VERTEX_COMPILE_ORIGINAL_POS EQUAL -1)
    if(NOT HPL2_VITAGL_FFP_VERTEX_COMPILE_PATCHED_POS EQUAL -1)
        message(FATAL_ERROR
            "Pinned vitaGL contains both guarded and unguarded FFP vertex compilers")
    endif()
    string(REPLACE "${HPL2_VITAGL_FFP_VERTEX_COMPILE_ORIGINAL}"
        "${HPL2_VITAGL_FFP_VERTEX_COMPILE_PATCHED}"
        HPL2_VITAGL_FFP_CONTENT "${HPL2_VITAGL_FFP_CONTENT}")
elseif(HPL2_VITAGL_FFP_VERTEX_COMPILE_PATCHED_POS EQUAL -1)
    message(FATAL_ERROR
        "Pinned vitaGL FFP vertex compiler anchor changed; refusing an unsafe patch")
endif()

set(HPL2_VITAGL_FFP_FRAGMENT_PREAMBLE_ORIGINAL [=[
			// Restarting vitaShaRK if we released it before
			if (!is_shark_online)
				start_shader_compiler();

			// Compiling the new shader
			char fshader[8192];
]=])
set(HPL2_VITAGL_FFP_FRAGMENT_PREAMBLE_PATCHED [=[
			// Generate first so an unavailable compiler still leaves actionable input.
			char fshader[8192];
]=])
string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
    "${HPL2_VITAGL_FFP_FRAGMENT_PREAMBLE_ORIGINAL}"
    HPL2_VITAGL_FFP_FRAGMENT_PREAMBLE_ORIGINAL_POS)
string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
    "${HPL2_VITAGL_FFP_FRAGMENT_PREAMBLE_PATCHED}"
    HPL2_VITAGL_FFP_FRAGMENT_PREAMBLE_PATCHED_POS)
if(NOT HPL2_VITAGL_FFP_FRAGMENT_PREAMBLE_ORIGINAL_POS EQUAL -1)
    if(NOT HPL2_VITAGL_FFP_FRAGMENT_PREAMBLE_PATCHED_POS EQUAL -1)
        message(FATAL_ERROR
            "Pinned vitaGL contains both guarded and unguarded FFP fragment preambles")
    endif()
    string(REPLACE "${HPL2_VITAGL_FFP_FRAGMENT_PREAMBLE_ORIGINAL}"
        "${HPL2_VITAGL_FFP_FRAGMENT_PREAMBLE_PATCHED}"
        HPL2_VITAGL_FFP_CONTENT "${HPL2_VITAGL_FFP_CONTENT}")
elseif(HPL2_VITAGL_FFP_FRAGMENT_PREAMBLE_PATCHED_POS EQUAL -1)
    message(FATAL_ERROR
        "Pinned vitaGL FFP fragment preamble changed; refusing an unsafe patch")
endif()

set(HPL2_VITAGL_FFP_FRAGMENT_COMPILE_ORIGINAL [=[
			uint32_t size = strlen(fshader);
			SceGxmProgram *t = shark_compile_shader_extended(fshader, &size, SHARK_FRAGMENT_SHADER, compiler_opts, compiler_fastmath, compiler_fastprecision, compiler_fastint);
			ffp_fragment_program = (SceGxmProgram *)vglMalloc(size);
			vgl_fast_memcpy((void *)ffp_fragment_program, (void *)t, size);
			shark_clear_output();

			// Saving compiled shader in filesystem cache
]=])
set(HPL2_VITAGL_FFP_FRAGMENT_COMPILE_PATCHED [=[
			uint32_t source_size = strlen(fshader);
			if (!is_shark_online && !start_shader_compiler())
				return hpl2_fail_ffp_compile(1, frag_shader_mask, fname,
					fshader, source_size, "runtime compiler unavailable");
			uint32_t size = source_size;
			SceGxmProgram *t = shark_compile_shader_extended(fshader, &size, SHARK_FRAGMENT_SHADER, compiler_opts, compiler_fastmath, compiler_fastprecision, compiler_fastint);
			if ((!t || !size) &&
					(compiler_opts != SHARK_OPT_DEFAULT || compiler_fastmath ||
					 compiler_fastprecision || compiler_fastint)) {
				shark_clear_output();
				size = source_size;
				t = shark_compile_shader_extended(fshader, &size,
					SHARK_FRAGMENT_SHADER, SHARK_OPT_DEFAULT,
					SHARK_DISABLE, SHARK_DISABLE, SHARK_DISABLE);
			}
			if (!t || !size)
				return hpl2_fail_ffp_compile(1, frag_shader_mask, fname,
					fshader, source_size,
					"compiler returned no program after safe retry");
			ffp_fragment_program = (SceGxmProgram *)vglMalloc(size);
			if (!ffp_fragment_program)
				return hpl2_fail_ffp_compile(1, frag_shader_mask, fname,
					fshader, source_size, "program copy allocation failed");
			vgl_fast_memcpy((void *)ffp_fragment_program, (void *)t, size);
			shark_clear_output();

			// Saving compiled shader in filesystem cache
]=])
set(HPL2_VITAGL_FFP_FRAGMENT_COMPILE_PATCHED_ANCHOR
    "return hpl2_fail_ffp_compile(1, frag_shader_mask, fname,")
string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
    "${HPL2_VITAGL_FFP_FRAGMENT_COMPILE_ORIGINAL}"
    HPL2_VITAGL_FFP_FRAGMENT_COMPILE_ORIGINAL_POS)
string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
    "${HPL2_VITAGL_FFP_FRAGMENT_COMPILE_PATCHED_ANCHOR}"
    HPL2_VITAGL_FFP_FRAGMENT_COMPILE_PATCHED_POS)
if(NOT HPL2_VITAGL_FFP_FRAGMENT_COMPILE_ORIGINAL_POS EQUAL -1)
    if(NOT HPL2_VITAGL_FFP_FRAGMENT_COMPILE_PATCHED_POS EQUAL -1)
        message(FATAL_ERROR
            "Pinned vitaGL contains both guarded and unguarded FFP fragment compilers")
    endif()
    string(REPLACE "${HPL2_VITAGL_FFP_FRAGMENT_COMPILE_ORIGINAL}"
        "${HPL2_VITAGL_FFP_FRAGMENT_COMPILE_PATCHED}"
        HPL2_VITAGL_FFP_CONTENT "${HPL2_VITAGL_FFP_CONTENT}")
elseif(HPL2_VITAGL_FFP_FRAGMENT_COMPILE_PATCHED_POS EQUAL -1)
    message(FATAL_ERROR
        "Pinned vitaGL FFP fragment compiler anchor changed; refusing an unsafe patch")
endif()

# Existing configured trees may already contain the guarded compiler block
# from an earlier patch revision.  Upgrade those blocks to one bounded retry
# using vitaShaRK's public simple/default settings (O2, no fast flags).  The
# first successful aggressive compile is retained, so this changes only a
# failing FFP variant and preserves the retry's final diagnostics.
set(HPL2_VITAGL_FFP_VERTEX_SAFE_RETRY_ORIGINAL [=[
			SceGxmProgram *t = shark_compile_shader_extended(vshader, &size, SHARK_VERTEX_SHADER, compiler_opts, compiler_fastmath, compiler_fastprecision, compiler_fastint);
			if (!t || !size)
				return hpl2_fail_ffp_compile(0, vert_shader_mask, fname,
					vshader, source_size, "compiler returned no program");
]=])
set(HPL2_VITAGL_FFP_VERTEX_SAFE_RETRY_PATCHED [=[
			SceGxmProgram *t = shark_compile_shader_extended(vshader, &size, SHARK_VERTEX_SHADER, compiler_opts, compiler_fastmath, compiler_fastprecision, compiler_fastint);
			if ((!t || !size) &&
					(compiler_opts != SHARK_OPT_DEFAULT || compiler_fastmath ||
					 compiler_fastprecision || compiler_fastint)) {
				shark_clear_output();
				size = source_size;
				t = shark_compile_shader_extended(vshader, &size,
					SHARK_VERTEX_SHADER, SHARK_OPT_DEFAULT,
					SHARK_DISABLE, SHARK_DISABLE, SHARK_DISABLE);
			}
			if (!t || !size)
				return hpl2_fail_ffp_compile(0, vert_shader_mask, fname,
					vshader, source_size,
					"compiler returned no program after safe retry");
]=])
set(HPL2_VITAGL_FFP_FRAGMENT_SAFE_RETRY_ORIGINAL [=[
			SceGxmProgram *t = shark_compile_shader_extended(fshader, &size, SHARK_FRAGMENT_SHADER, compiler_opts, compiler_fastmath, compiler_fastprecision, compiler_fastint);
			if (!t || !size)
				return hpl2_fail_ffp_compile(1, frag_shader_mask, fname,
					fshader, source_size, "compiler returned no program");
]=])
set(HPL2_VITAGL_FFP_FRAGMENT_SAFE_RETRY_PATCHED [=[
			SceGxmProgram *t = shark_compile_shader_extended(fshader, &size, SHARK_FRAGMENT_SHADER, compiler_opts, compiler_fastmath, compiler_fastprecision, compiler_fastint);
			if ((!t || !size) &&
					(compiler_opts != SHARK_OPT_DEFAULT || compiler_fastmath ||
					 compiler_fastprecision || compiler_fastint)) {
				shark_clear_output();
				size = source_size;
				t = shark_compile_shader_extended(fshader, &size,
					SHARK_FRAGMENT_SHADER, SHARK_OPT_DEFAULT,
					SHARK_DISABLE, SHARK_DISABLE, SHARK_DISABLE);
			}
			if (!t || !size)
				return hpl2_fail_ffp_compile(1, frag_shader_mask, fname,
					fshader, source_size,
					"compiler returned no program after safe retry");
]=])
foreach(HPL2_VITAGL_FFP_RETRY_STAGE IN ITEMS VERTEX FRAGMENT)
    set(HPL2_VITAGL_FFP_SAFE_RETRY_ORIGINAL
        "${HPL2_VITAGL_FFP_${HPL2_VITAGL_FFP_RETRY_STAGE}_SAFE_RETRY_ORIGINAL}")
    set(HPL2_VITAGL_FFP_SAFE_RETRY_PATCHED
        "${HPL2_VITAGL_FFP_${HPL2_VITAGL_FFP_RETRY_STAGE}_SAFE_RETRY_PATCHED}")
    string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
        "${HPL2_VITAGL_FFP_SAFE_RETRY_ORIGINAL}"
        HPL2_VITAGL_FFP_SAFE_RETRY_ORIGINAL_POS)
    string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
        "${HPL2_VITAGL_FFP_SAFE_RETRY_PATCHED}"
        HPL2_VITAGL_FFP_SAFE_RETRY_PATCHED_POS)
    if(NOT HPL2_VITAGL_FFP_SAFE_RETRY_ORIGINAL_POS EQUAL -1)
        if(NOT HPL2_VITAGL_FFP_SAFE_RETRY_PATCHED_POS EQUAL -1)
            message(FATAL_ERROR
                "Pinned vitaGL contains conflicting ${HPL2_VITAGL_FFP_RETRY_STAGE} safe-retry blocks")
        endif()
        string(REPLACE "${HPL2_VITAGL_FFP_SAFE_RETRY_ORIGINAL}"
            "${HPL2_VITAGL_FFP_SAFE_RETRY_PATCHED}"
            HPL2_VITAGL_FFP_CONTENT "${HPL2_VITAGL_FFP_CONTENT}")
    elseif(HPL2_VITAGL_FFP_SAFE_RETRY_PATCHED_POS EQUAL -1)
        message(FATAL_ERROR
            "Pinned vitaGL ${HPL2_VITAGL_FFP_RETRY_STAGE} safe-retry anchor changed")
    endif()
endforeach()

set(HPL2_VITAGL_FFP_VERTEX_NEGATIVE_CHECK_ORIGINAL [=[
			// Restarting vitaShaRK if we released it before
			if (!is_shark_online && !start_shader_compiler())
				return hpl2_fail_ffp_compile(0, vert_shader_mask, fname,
					vshader, source_size, "runtime compiler unavailable");
]=])
set(HPL2_VITAGL_FFP_VERTEX_NEGATIVE_CHECK_PATCHED [=[
			// Restart vitaShaRK once per offline transition. A valid disk cache
			// was already tried before consulting the failed-key cache.
			GLboolean compiler_ready = hpl2_prepare_ffp_compiler();
			if (!retry_after_cache_rejection &&
					hpl2_should_suppress_ffp_compile(0, fname))
				return hpl2_fail_ffp_compile(0, vert_shader_mask, fname,
					vshader, source_size, "previous failure suppressed");
			if (!compiler_ready)
				return hpl2_fail_ffp_compile(0, vert_shader_mask, fname,
					vshader, source_size, "runtime compiler unavailable");
]=])
set(HPL2_VITAGL_FFP_VERTEX_NEGATIVE_CHECK_PATCHED_ANCHOR
    "vshader, source_size, \"previous failure suppressed\"")
string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
    "${HPL2_VITAGL_FFP_VERTEX_NEGATIVE_CHECK_ORIGINAL}"
    HPL2_VITAGL_FFP_VERTEX_NEGATIVE_CHECK_ORIGINAL_POS)
string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
    "${HPL2_VITAGL_FFP_VERTEX_NEGATIVE_CHECK_PATCHED_ANCHOR}"
    HPL2_VITAGL_FFP_VERTEX_NEGATIVE_CHECK_PATCHED_POS)
if(NOT HPL2_VITAGL_FFP_VERTEX_NEGATIVE_CHECK_ORIGINAL_POS EQUAL -1)
    if(NOT HPL2_VITAGL_FFP_VERTEX_NEGATIVE_CHECK_PATCHED_POS EQUAL -1)
        message(FATAL_ERROR
            "Pinned vitaGL contains conflicting vertex failed-key checks")
    endif()
    string(REPLACE "${HPL2_VITAGL_FFP_VERTEX_NEGATIVE_CHECK_ORIGINAL}"
        "${HPL2_VITAGL_FFP_VERTEX_NEGATIVE_CHECK_PATCHED}"
        HPL2_VITAGL_FFP_CONTENT "${HPL2_VITAGL_FFP_CONTENT}")
elseif(HPL2_VITAGL_FFP_VERTEX_NEGATIVE_CHECK_PATCHED_POS EQUAL -1)
    message(FATAL_ERROR
        "Pinned vitaGL vertex failed-key check anchor changed")
endif()

set(HPL2_VITAGL_FFP_FRAGMENT_NEGATIVE_CHECK_ORIGINAL [=[
			if (!is_shark_online && !start_shader_compiler())
				return hpl2_fail_ffp_compile(1, frag_shader_mask, fname,
					fshader, source_size, "runtime compiler unavailable");
]=])
set(HPL2_VITAGL_FFP_FRAGMENT_NEGATIVE_CHECK_PATCHED [=[
			GLboolean compiler_ready = hpl2_prepare_ffp_compiler();
			if (!retry_after_cache_rejection &&
					hpl2_should_suppress_ffp_compile(1, fname))
				return hpl2_fail_ffp_compile(1, frag_shader_mask, fname,
					fshader, source_size, "previous failure suppressed");
			if (!compiler_ready)
				return hpl2_fail_ffp_compile(1, frag_shader_mask, fname,
					fshader, source_size, "runtime compiler unavailable");
]=])
set(HPL2_VITAGL_FFP_FRAGMENT_NEGATIVE_CHECK_PATCHED_ANCHOR
    "fshader, source_size, \"previous failure suppressed\"")
string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
    "${HPL2_VITAGL_FFP_FRAGMENT_NEGATIVE_CHECK_ORIGINAL}"
    HPL2_VITAGL_FFP_FRAGMENT_NEGATIVE_CHECK_ORIGINAL_POS)
string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
    "${HPL2_VITAGL_FFP_FRAGMENT_NEGATIVE_CHECK_PATCHED_ANCHOR}"
    HPL2_VITAGL_FFP_FRAGMENT_NEGATIVE_CHECK_PATCHED_POS)
if(NOT HPL2_VITAGL_FFP_FRAGMENT_NEGATIVE_CHECK_ORIGINAL_POS EQUAL -1)
    if(NOT HPL2_VITAGL_FFP_FRAGMENT_NEGATIVE_CHECK_PATCHED_POS EQUAL -1)
        message(FATAL_ERROR
            "Pinned vitaGL contains conflicting fragment failed-key checks")
    endif()
    string(REPLACE "${HPL2_VITAGL_FFP_FRAGMENT_NEGATIVE_CHECK_ORIGINAL}"
        "${HPL2_VITAGL_FFP_FRAGMENT_NEGATIVE_CHECK_PATCHED}"
        HPL2_VITAGL_FFP_CONTENT "${HPL2_VITAGL_FFP_CONTENT}")
elseif(HPL2_VITAGL_FFP_FRAGMENT_NEGATIVE_CHECK_PATCHED_POS EQUAL -1)
    message(FATAL_ERROR
        "Pinned vitaGL fragment failed-key check anchor changed")
endif()

foreach(HPL2_VITAGL_FFP_NEGATIVE_STAGE RANGE 0 1)
    set(HPL2_VITAGL_FFP_NEGATIVE_CALL_LEGACY
        "if (hpl2_has_failed_ffp_key(${HPL2_VITAGL_FFP_NEGATIVE_STAGE}, fname))")
    set(HPL2_VITAGL_FFP_NEGATIVE_CALL_PATCHED
        "hpl2_should_suppress_ffp_compile(${HPL2_VITAGL_FFP_NEGATIVE_STAGE}, fname)")
    string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
        "${HPL2_VITAGL_FFP_NEGATIVE_CALL_LEGACY}"
        HPL2_VITAGL_FFP_NEGATIVE_CALL_LEGACY_POS)
    string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
        "${HPL2_VITAGL_FFP_NEGATIVE_CALL_PATCHED}"
        HPL2_VITAGL_FFP_NEGATIVE_CALL_PATCHED_POS)
    if(NOT HPL2_VITAGL_FFP_NEGATIVE_CALL_LEGACY_POS EQUAL -1)
        string(REPLACE "${HPL2_VITAGL_FFP_NEGATIVE_CALL_LEGACY}"
            "if (${HPL2_VITAGL_FFP_NEGATIVE_CALL_PATCHED})"
            HPL2_VITAGL_FFP_CONTENT "${HPL2_VITAGL_FFP_CONTENT}")
    elseif(HPL2_VITAGL_FFP_NEGATIVE_CALL_PATCHED_POS EQUAL -1)
        message(FATAL_ERROR
            "Pinned vitaGL stage ${HPL2_VITAGL_FFP_NEGATIVE_STAGE} suppression call changed")
    endif()
endforeach()

foreach(HPL2_VITAGL_FFP_RETRY_STAGE RANGE 0 1)
    set(HPL2_VITAGL_FFP_RETRY_BYPASS_ORIGINAL
        "\t\t\tif (hpl2_should_suppress_ffp_compile(${HPL2_VITAGL_FFP_RETRY_STAGE}, fname))")
    set(HPL2_VITAGL_FFP_RETRY_BYPASS_PATCHED
        "\t\t\tif (!retry_after_cache_rejection &&\n\t\t\t\t\thpl2_should_suppress_ffp_compile(${HPL2_VITAGL_FFP_RETRY_STAGE}, fname))")
    string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
        "${HPL2_VITAGL_FFP_RETRY_BYPASS_ORIGINAL}"
        HPL2_VITAGL_FFP_RETRY_BYPASS_ORIGINAL_POS)
    string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
        "${HPL2_VITAGL_FFP_RETRY_BYPASS_PATCHED}"
        HPL2_VITAGL_FFP_RETRY_BYPASS_PATCHED_POS)
    if(NOT HPL2_VITAGL_FFP_RETRY_BYPASS_ORIGINAL_POS EQUAL -1)
        string(REPLACE "${HPL2_VITAGL_FFP_RETRY_BYPASS_ORIGINAL}"
            "${HPL2_VITAGL_FFP_RETRY_BYPASS_PATCHED}"
            HPL2_VITAGL_FFP_CONTENT "${HPL2_VITAGL_FFP_CONTENT}")
    elseif(HPL2_VITAGL_FFP_RETRY_BYPASS_PATCHED_POS EQUAL -1)
        message(FATAL_ERROR
            "Pinned vitaGL stage ${HPL2_VITAGL_FFP_RETRY_STAGE} retry bypass changed")
    endif()
endforeach()

set(HPL2_VITAGL_FFP_VERTEX_CACHE_LOAD_ORIGINAL [=[
		SceUID f = sceIoOpen(fname, SCE_O_RDONLY, 0777);
		if (f >= 0) {
			// Gathering the precompiled shader from cache
			uint32_t size = sceIoLseek(f, 0, SCE_SEEK_END);
			sceIoLseek(f, 0, SCE_SEEK_SET);
			ffp_vertex_program = (SceGxmProgram *)vglMalloc(size);
			sceIoRead(f, ffp_vertex_program, size);
			sceIoClose(f);
		} else {
]=])
set(HPL2_VITAGL_FFP_VERTEX_CACHE_LOAD_PATCHED [=[
		GLboolean loaded_from_cache = GL_FALSE;
		GLboolean compiled_program = GL_FALSE;
		SceUID f = sceIoOpen(fname, SCE_O_RDONLY, 0777);
		if (f >= 0) {
			// Reject zero, unreasonable, truncated, and malformed cache entries.
			int64_t cache_size = sceIoLseek(f, 0, SCE_SEEK_END);
			if (cache_size >= 64 && cache_size <= 1024 * 1024 &&
					sceIoLseek(f, 0, SCE_SEEK_SET) >= 0) {
				SceGxmProgram *cached_program =
					(SceGxmProgram *)vglMalloc((uint32_t)cache_size);
				if (cached_program) {
					int read_size = sceIoRead(f, cached_program,
						(uint32_t)cache_size);
					if (read_size == (int)cache_size &&
							sceGxmProgramGetSize(cached_program) ==
								(uint32_t)cache_size &&
							sceGxmProgramCheck(cached_program) >= 0) {
						ffp_vertex_program = cached_program;
						loaded_from_cache = GL_TRUE;
					} else {
						vgl_free(cached_program);
					}
				}
			}
			sceIoClose(f);
			if (!loaded_from_cache)
				sceIoRemove(fname);
		}
		if (!loaded_from_cache) {
]=])
set(HPL2_VITAGL_FFP_VERTEX_CACHE_LOAD_PATCHED_ANCHOR [=[
						ffp_vertex_program = cached_program;
						loaded_from_cache = GL_TRUE;
]=])
string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
    "${HPL2_VITAGL_FFP_VERTEX_CACHE_LOAD_ORIGINAL}"
    HPL2_VITAGL_FFP_VERTEX_CACHE_LOAD_ORIGINAL_POS)
string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
    "${HPL2_VITAGL_FFP_VERTEX_CACHE_LOAD_PATCHED_ANCHOR}"
    HPL2_VITAGL_FFP_VERTEX_CACHE_LOAD_PATCHED_POS)
if(NOT HPL2_VITAGL_FFP_VERTEX_CACHE_LOAD_ORIGINAL_POS EQUAL -1)
    if(NOT HPL2_VITAGL_FFP_VERTEX_CACHE_LOAD_PATCHED_POS EQUAL -1)
        message(FATAL_ERROR
            "Pinned vitaGL contains conflicting FFP vertex cache loaders")
    endif()
    string(REPLACE "${HPL2_VITAGL_FFP_VERTEX_CACHE_LOAD_ORIGINAL}"
        "${HPL2_VITAGL_FFP_VERTEX_CACHE_LOAD_PATCHED}"
        HPL2_VITAGL_FFP_CONTENT "${HPL2_VITAGL_FFP_CONTENT}")
elseif(HPL2_VITAGL_FFP_VERTEX_CACHE_LOAD_PATCHED_POS EQUAL -1)
    message(FATAL_ERROR
        "Pinned vitaGL FFP vertex cache-load anchor changed")
endif()

set(HPL2_VITAGL_FFP_FRAGMENT_CACHE_LOAD_ORIGINAL [=[
		SceUID f = sceIoOpen(fname, SCE_O_RDONLY, 0777);
		if (f >= 0) {
			// Gathering the precompiled shader from cache
			uint32_t size = sceIoLseek(f, 0, SCE_SEEK_END);
			sceIoLseek(f, 0, SCE_SEEK_SET);
			ffp_fragment_program = (SceGxmProgram *)vglMalloc(size);
			sceIoRead(f, ffp_fragment_program, size);
			sceIoClose(f);
		} else {
]=])
set(HPL2_VITAGL_FFP_FRAGMENT_CACHE_LOAD_PATCHED [=[
		GLboolean loaded_from_cache = GL_FALSE;
		GLboolean compiled_program = GL_FALSE;
		SceUID f = sceIoOpen(fname, SCE_O_RDONLY, 0777);
		if (f >= 0) {
			// Reject zero, unreasonable, truncated, and malformed cache entries.
			int64_t cache_size = sceIoLseek(f, 0, SCE_SEEK_END);
			if (cache_size >= 64 && cache_size <= 1024 * 1024 &&
					sceIoLseek(f, 0, SCE_SEEK_SET) >= 0) {
				SceGxmProgram *cached_program =
					(SceGxmProgram *)vglMalloc((uint32_t)cache_size);
				if (cached_program) {
					int read_size = sceIoRead(f, cached_program,
						(uint32_t)cache_size);
					if (read_size == (int)cache_size &&
							sceGxmProgramGetSize(cached_program) ==
								(uint32_t)cache_size &&
							sceGxmProgramCheck(cached_program) >= 0) {
						ffp_fragment_program = cached_program;
						loaded_from_cache = GL_TRUE;
					} else {
						vgl_free(cached_program);
					}
				}
			}
			sceIoClose(f);
			if (!loaded_from_cache)
				sceIoRemove(fname);
		}
		if (!loaded_from_cache) {
]=])
set(HPL2_VITAGL_FFP_FRAGMENT_CACHE_LOAD_PATCHED_ANCHOR [=[
						ffp_fragment_program = cached_program;
						loaded_from_cache = GL_TRUE;
]=])
string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
    "${HPL2_VITAGL_FFP_FRAGMENT_CACHE_LOAD_ORIGINAL}"
    HPL2_VITAGL_FFP_FRAGMENT_CACHE_LOAD_ORIGINAL_POS)
string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
    "${HPL2_VITAGL_FFP_FRAGMENT_CACHE_LOAD_PATCHED_ANCHOR}"
    HPL2_VITAGL_FFP_FRAGMENT_CACHE_LOAD_PATCHED_POS)
if(NOT HPL2_VITAGL_FFP_FRAGMENT_CACHE_LOAD_ORIGINAL_POS EQUAL -1)
    if(NOT HPL2_VITAGL_FFP_FRAGMENT_CACHE_LOAD_PATCHED_POS EQUAL -1)
        message(FATAL_ERROR
            "Pinned vitaGL contains conflicting FFP fragment cache loaders")
    endif()
    string(REPLACE "${HPL2_VITAGL_FFP_FRAGMENT_CACHE_LOAD_ORIGINAL}"
        "${HPL2_VITAGL_FFP_FRAGMENT_CACHE_LOAD_PATCHED}"
        HPL2_VITAGL_FFP_CONTENT "${HPL2_VITAGL_FFP_CONTENT}")
elseif(HPL2_VITAGL_FFP_FRAGMENT_CACHE_LOAD_PATCHED_POS EQUAL -1)
    message(FATAL_ERROR
        "Pinned vitaGL FFP fragment cache-load anchor changed")
endif()

set(HPL2_VITAGL_FFP_CACHE_DECLARED_SIZE_ORIGINAL [=[
					if (read_size == (int)cache_size &&
							sceGxmProgramCheck(cached_program) >= 0) {
]=])
set(HPL2_VITAGL_FFP_CACHE_DECLARED_SIZE_PATCHED [=[
					if (read_size == (int)cache_size &&
							sceGxmProgramGetSize(cached_program) ==
								(uint32_t)cache_size &&
							sceGxmProgramCheck(cached_program) >= 0) {
]=])
string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
    "${HPL2_VITAGL_FFP_CACHE_DECLARED_SIZE_ORIGINAL}"
    HPL2_VITAGL_FFP_CACHE_DECLARED_SIZE_ORIGINAL_POS)
string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
    "${HPL2_VITAGL_FFP_CACHE_DECLARED_SIZE_PATCHED}"
    HPL2_VITAGL_FFP_CACHE_DECLARED_SIZE_PATCHED_POS)
if(NOT HPL2_VITAGL_FFP_CACHE_DECLARED_SIZE_ORIGINAL_POS EQUAL -1)
    if(NOT HPL2_VITAGL_FFP_CACHE_DECLARED_SIZE_PATCHED_POS EQUAL -1)
        message(FATAL_ERROR
            "Pinned vitaGL contains mixed cache declared-size guards")
    endif()
    string(REPLACE "${HPL2_VITAGL_FFP_CACHE_DECLARED_SIZE_ORIGINAL}"
        "${HPL2_VITAGL_FFP_CACHE_DECLARED_SIZE_PATCHED}"
        HPL2_VITAGL_FFP_CONTENT "${HPL2_VITAGL_FFP_CONTENT}")
elseif(HPL2_VITAGL_FFP_CACHE_DECLARED_SIZE_PATCHED_POS EQUAL -1)
    message(FATAL_ERROR
        "Pinned vitaGL cache declared-size guard changed")
endif()

set(HPL2_VITAGL_FFP_VERTEX_CACHE_RETRY_ORIGINAL [=[
		if (!loaded_from_cache) {
			// Generate first so an unavailable compiler still leaves actionable input.
			char vshader[8192];
]=])
set(HPL2_VITAGL_FFP_VERTEX_CACHE_RETRY_PATCHED [=[
		GLboolean retry_after_cache_rejection = GL_FALSE;
		int register_result;
hpl2_retry_vertex_program:
		if (!loaded_from_cache) {
			// Generate first so an unavailable compiler still leaves actionable input.
			char vshader[8192];
]=])
set(HPL2_VITAGL_FFP_FRAGMENT_CACHE_RETRY_ORIGINAL [=[
		if (!loaded_from_cache) {
			// Generate first so an unavailable compiler still leaves actionable input.
			char fshader[8192];
]=])
set(HPL2_VITAGL_FFP_FRAGMENT_CACHE_RETRY_PATCHED [=[
		GLboolean retry_after_cache_rejection = GL_FALSE;
		int register_result;
hpl2_retry_fragment_program:
		if (!loaded_from_cache) {
			// Generate first so an unavailable compiler still leaves actionable input.
			char fshader[8192];
]=])
foreach(HPL2_VITAGL_FFP_CACHE_RETRY_STAGE IN ITEMS VERTEX FRAGMENT)
    if(HPL2_VITAGL_FFP_CACHE_RETRY_STAGE STREQUAL "VERTEX")
        set(HPL2_VITAGL_FFP_CACHE_RETRY_HEADER [=[
		GLboolean retry_after_cache_rejection = GL_FALSE;
		int register_result;
hpl2_retry_vertex_program:
]=])
    else()
        set(HPL2_VITAGL_FFP_CACHE_RETRY_HEADER [=[
		GLboolean retry_after_cache_rejection = GL_FALSE;
		int register_result;
hpl2_retry_fragment_program:
]=])
    endif()
    set(HPL2_VITAGL_FFP_CACHE_RETRY_DUPLICATE
        "${HPL2_VITAGL_FFP_CACHE_RETRY_HEADER}${HPL2_VITAGL_FFP_CACHE_RETRY_HEADER}")
    string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
        "${HPL2_VITAGL_FFP_CACHE_RETRY_DUPLICATE}"
        HPL2_VITAGL_FFP_CACHE_RETRY_DUPLICATE_POS)
    if(NOT HPL2_VITAGL_FFP_CACHE_RETRY_DUPLICATE_POS EQUAL -1)
        # Migrate a short-lived development revision whose patched block
        # contained its own original anchor and was consequently applied
        # twice on the next configure.
        string(REPLACE "${HPL2_VITAGL_FFP_CACHE_RETRY_DUPLICATE}"
            "${HPL2_VITAGL_FFP_CACHE_RETRY_HEADER}"
            HPL2_VITAGL_FFP_CONTENT "${HPL2_VITAGL_FFP_CONTENT}")
    endif()
    string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
        "${HPL2_VITAGL_FFP_${HPL2_VITAGL_FFP_CACHE_RETRY_STAGE}_CACHE_RETRY_ORIGINAL}"
        HPL2_VITAGL_FFP_CACHE_RETRY_ORIGINAL_POS)
    string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
        "${HPL2_VITAGL_FFP_${HPL2_VITAGL_FFP_CACHE_RETRY_STAGE}_CACHE_RETRY_PATCHED}"
        HPL2_VITAGL_FFP_CACHE_RETRY_PATCHED_POS)
    if(NOT HPL2_VITAGL_FFP_CACHE_RETRY_PATCHED_POS EQUAL -1)
        # Already patched; the original tail is intentionally part of this
        # larger replacement.
    elseif(NOT HPL2_VITAGL_FFP_CACHE_RETRY_ORIGINAL_POS EQUAL -1)
        string(REPLACE
            "${HPL2_VITAGL_FFP_${HPL2_VITAGL_FFP_CACHE_RETRY_STAGE}_CACHE_RETRY_ORIGINAL}"
            "${HPL2_VITAGL_FFP_${HPL2_VITAGL_FFP_CACHE_RETRY_STAGE}_CACHE_RETRY_PATCHED}"
            HPL2_VITAGL_FFP_CONTENT "${HPL2_VITAGL_FFP_CONTENT}")
    else()
        message(FATAL_ERROR
            "Pinned vitaGL ${HPL2_VITAGL_FFP_CACHE_RETRY_STAGE} cache retry anchor changed")
    endif()
endforeach()

set(HPL2_VITAGL_FFP_VERTEX_REGISTER_ORIGINAL [=[
			shark_clear_output();
				
			// Saving compiled shader in filesystem cache
			f = sceIoOpen(fname, SCE_O_WRONLY | SCE_O_TRUNC | SCE_O_CREAT, 0777);
			sceIoWrite(f, ffp_vertex_program, size);
			sceIoClose(f);
		}
		sceGxmShaderPatcherRegisterProgram(gxm_shader_patcher, ffp_vertex_program, &ffp_vertex_program_id);
		ffp_vertex_unif_buf_size = sceGxmProgramGetDefaultUniformBufferSize(ffp_vertex_program);
		ffp_vertex_unif_buf = vglMalloc(ffp_vertex_unif_buf_size);
]=])
set(HPL2_VITAGL_FFP_VERTEX_REGISTER_PATCHED [=[
			shark_clear_output();
			compiled_program = GL_TRUE;
		}
		register_result = sceGxmShaderPatcherRegisterProgram(
			gxm_shader_patcher, ffp_vertex_program, &ffp_vertex_program_id);
		if (register_result != 0) {
			if (loaded_from_cache) {
				sceIoRemove(fname);
				vgl_free(ffp_vertex_program);
				ffp_vertex_program = NULL;
				loaded_from_cache = GL_FALSE;
				retry_after_cache_rejection = GL_TRUE;
				goto hpl2_retry_vertex_program;
			}
			vgl_free(ffp_vertex_program);
			ffp_vertex_program = NULL;
			return hpl2_fail_ffp_compile(0, vert_shader_mask, fname,
				NULL, 0, "program registration failed");
		}
		ffp_vertex_unif_buf_size =
			sceGxmProgramGetDefaultUniformBufferSize(ffp_vertex_program);
		ffp_vertex_unif_buf = ffp_vertex_unif_buf_size
			? vglMalloc(ffp_vertex_unif_buf_size) : NULL;
		if (ffp_vertex_unif_buf_size && !ffp_vertex_unif_buf) {
			sceGxmShaderPatcherForceUnregisterProgram(
				gxm_shader_patcher, ffp_vertex_program_id);
			vgl_free(ffp_vertex_program);
			ffp_vertex_program = NULL;
			return hpl2_fail_ffp_compile(0, vert_shader_mask, fname,
				NULL, 0, "uniform buffer allocation failed");
		}
		if (compiled_program) {
			uint32_t cache_write_size = sceGxmProgramGetSize(ffp_vertex_program);
			f = sceIoOpen(fname,
				SCE_O_WRONLY | SCE_O_TRUNC | SCE_O_CREAT, 0777);
			if (f >= 0) {
				int write_size = sceIoWrite(f, ffp_vertex_program,
					cache_write_size);
				sceIoClose(f);
				if (write_size != (int)cache_write_size)
					sceIoRemove(fname);
			}
		}
]=])
set(HPL2_VITAGL_FFP_VERTEX_REGISTER_PATCHED_ANCHOR [=[
			return hpl2_fail_ffp_compile(0, vert_shader_mask, fname,
				NULL, 0, "program registration failed");
]=])
string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
    "${HPL2_VITAGL_FFP_VERTEX_REGISTER_ORIGINAL}"
    HPL2_VITAGL_FFP_VERTEX_REGISTER_ORIGINAL_POS)
string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
    "${HPL2_VITAGL_FFP_VERTEX_REGISTER_PATCHED_ANCHOR}"
    HPL2_VITAGL_FFP_VERTEX_REGISTER_PATCHED_POS)
if(NOT HPL2_VITAGL_FFP_VERTEX_REGISTER_ORIGINAL_POS EQUAL -1)
    if(NOT HPL2_VITAGL_FFP_VERTEX_REGISTER_PATCHED_POS EQUAL -1)
        message(FATAL_ERROR
            "Pinned vitaGL contains conflicting FFP vertex registration paths")
    endif()
    string(REPLACE "${HPL2_VITAGL_FFP_VERTEX_REGISTER_ORIGINAL}"
        "${HPL2_VITAGL_FFP_VERTEX_REGISTER_PATCHED}"
        HPL2_VITAGL_FFP_CONTENT "${HPL2_VITAGL_FFP_CONTENT}")
elseif(HPL2_VITAGL_FFP_VERTEX_REGISTER_PATCHED_POS EQUAL -1)
    message(FATAL_ERROR
        "Pinned vitaGL FFP vertex registration anchor changed")
endif()

set(HPL2_VITAGL_FFP_FRAGMENT_REGISTER_ORIGINAL [=[
			shark_clear_output();

			// Saving compiled shader in filesystem cache
			f = sceIoOpen(fname, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0777);
			sceIoWrite(f, ffp_fragment_program, size);
			sceIoClose(f);
		}
		sceGxmShaderPatcherRegisterProgram(gxm_shader_patcher, ffp_fragment_program, &ffp_fragment_program_id);
		ffp_fragment_unif_buf_size = sceGxmProgramGetDefaultUniformBufferSize(ffp_fragment_program);
		if (ffp_fragment_unif_buf_size) {
			ffp_fragment_unif_buf = vglMalloc(ffp_fragment_unif_buf_size);
		} else {
			ffp_fragment_unif_buf = NULL;
		}
]=])
set(HPL2_VITAGL_FFP_FRAGMENT_REGISTER_PATCHED [=[
			shark_clear_output();
			compiled_program = GL_TRUE;
		}
		register_result = sceGxmShaderPatcherRegisterProgram(
			gxm_shader_patcher, ffp_fragment_program, &ffp_fragment_program_id);
		if (register_result != 0) {
			if (loaded_from_cache) {
				sceIoRemove(fname);
				vgl_free(ffp_fragment_program);
				ffp_fragment_program = NULL;
				loaded_from_cache = GL_FALSE;
				retry_after_cache_rejection = GL_TRUE;
				goto hpl2_retry_fragment_program;
			}
			vgl_free(ffp_fragment_program);
			ffp_fragment_program = NULL;
			return hpl2_fail_ffp_compile(1, frag_shader_mask, fname,
				NULL, 0, "program registration failed");
		}
		ffp_fragment_unif_buf_size =
			sceGxmProgramGetDefaultUniformBufferSize(ffp_fragment_program);
		ffp_fragment_unif_buf = ffp_fragment_unif_buf_size
			? vglMalloc(ffp_fragment_unif_buf_size) : NULL;
		if (ffp_fragment_unif_buf_size && !ffp_fragment_unif_buf) {
			sceGxmShaderPatcherForceUnregisterProgram(
				gxm_shader_patcher, ffp_fragment_program_id);
			vgl_free(ffp_fragment_program);
			ffp_fragment_program = NULL;
			return hpl2_fail_ffp_compile(1, frag_shader_mask, fname,
				NULL, 0, "uniform buffer allocation failed");
		}
		if (compiled_program) {
			uint32_t cache_write_size = sceGxmProgramGetSize(ffp_fragment_program);
			f = sceIoOpen(fname,
				SCE_O_WRONLY | SCE_O_TRUNC | SCE_O_CREAT, 0777);
			if (f >= 0) {
				int write_size = sceIoWrite(f, ffp_fragment_program,
					cache_write_size);
				sceIoClose(f);
				if (write_size != (int)cache_write_size)
					sceIoRemove(fname);
			}
		}
]=])
set(HPL2_VITAGL_FFP_FRAGMENT_REGISTER_PATCHED_ANCHOR [=[
			return hpl2_fail_ffp_compile(1, frag_shader_mask, fname,
				NULL, 0, "program registration failed");
]=])
string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
    "${HPL2_VITAGL_FFP_FRAGMENT_REGISTER_ORIGINAL}"
    HPL2_VITAGL_FFP_FRAGMENT_REGISTER_ORIGINAL_POS)
string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
    "${HPL2_VITAGL_FFP_FRAGMENT_REGISTER_PATCHED_ANCHOR}"
    HPL2_VITAGL_FFP_FRAGMENT_REGISTER_PATCHED_POS)
if(NOT HPL2_VITAGL_FFP_FRAGMENT_REGISTER_ORIGINAL_POS EQUAL -1)
    if(NOT HPL2_VITAGL_FFP_FRAGMENT_REGISTER_PATCHED_POS EQUAL -1)
        message(FATAL_ERROR
            "Pinned vitaGL contains conflicting FFP fragment registration paths")
    endif()
    string(REPLACE "${HPL2_VITAGL_FFP_FRAGMENT_REGISTER_ORIGINAL}"
        "${HPL2_VITAGL_FFP_FRAGMENT_REGISTER_PATCHED}"
        HPL2_VITAGL_FFP_CONTENT "${HPL2_VITAGL_FFP_CONTENT}")
elseif(HPL2_VITAGL_FFP_FRAGMENT_REGISTER_PATCHED_POS EQUAL -1)
    message(FATAL_ERROR
        "Pinned vitaGL FFP fragment registration anchor changed")
endif()

set(HPL2_VITAGL_FFP_VERTEX_REGISTER_RETRY_LEGACY [=[
		int register_result = sceGxmShaderPatcherRegisterProgram(
			gxm_shader_patcher, ffp_vertex_program, &ffp_vertex_program_id);
		if (register_result != 0) {
			if (loaded_from_cache)
				sceIoRemove(fname);
			vgl_free(ffp_vertex_program);
			ffp_vertex_program = NULL;
			return hpl2_fail_ffp_compile(0, vert_shader_mask, fname,
				NULL, 0, "program registration failed");
		}
]=])
set(HPL2_VITAGL_FFP_VERTEX_REGISTER_RETRY_PATCHED [=[
		register_result = sceGxmShaderPatcherRegisterProgram(
			gxm_shader_patcher, ffp_vertex_program, &ffp_vertex_program_id);
		if (register_result != 0) {
			if (loaded_from_cache) {
				sceIoRemove(fname);
				vgl_free(ffp_vertex_program);
				ffp_vertex_program = NULL;
				loaded_from_cache = GL_FALSE;
				retry_after_cache_rejection = GL_TRUE;
				goto hpl2_retry_vertex_program;
			}
			vgl_free(ffp_vertex_program);
			ffp_vertex_program = NULL;
			return hpl2_fail_ffp_compile(0, vert_shader_mask, fname,
				NULL, 0, "program registration failed");
		}
]=])
set(HPL2_VITAGL_FFP_FRAGMENT_REGISTER_RETRY_LEGACY [=[
		int register_result = sceGxmShaderPatcherRegisterProgram(
			gxm_shader_patcher, ffp_fragment_program, &ffp_fragment_program_id);
		if (register_result != 0) {
			if (loaded_from_cache)
				sceIoRemove(fname);
			vgl_free(ffp_fragment_program);
			ffp_fragment_program = NULL;
			return hpl2_fail_ffp_compile(1, frag_shader_mask, fname,
				NULL, 0, "program registration failed");
		}
]=])
set(HPL2_VITAGL_FFP_FRAGMENT_REGISTER_RETRY_PATCHED [=[
		register_result = sceGxmShaderPatcherRegisterProgram(
			gxm_shader_patcher, ffp_fragment_program, &ffp_fragment_program_id);
		if (register_result != 0) {
			if (loaded_from_cache) {
				sceIoRemove(fname);
				vgl_free(ffp_fragment_program);
				ffp_fragment_program = NULL;
				loaded_from_cache = GL_FALSE;
				retry_after_cache_rejection = GL_TRUE;
				goto hpl2_retry_fragment_program;
			}
			vgl_free(ffp_fragment_program);
			ffp_fragment_program = NULL;
			return hpl2_fail_ffp_compile(1, frag_shader_mask, fname,
				NULL, 0, "program registration failed");
		}
]=])

# Migrate the short-lived retry revision before validating the final retry
# blocks below. It cleared a consumed key both before fallback and immediately
# after registration, which could re-arm a bad on-disk entry.
string(REPLACE
    "\t\t\t\thpl2_forget_failed_ffp_key(0, fname);\n\t\t\t\tgoto hpl2_retry_vertex_program;"
    "\t\t\t\tgoto hpl2_retry_vertex_program;"
    HPL2_VITAGL_FFP_CONTENT "${HPL2_VITAGL_FFP_CONTENT}")
string(REPLACE
    "\t\tif (loaded_from_cache)\n\t\t\thpl2_forget_failed_ffp_key(0, fname);\n\t\tffp_vertex_unif_buf_size"
    "\t\tffp_vertex_unif_buf_size"
    HPL2_VITAGL_FFP_CONTENT "${HPL2_VITAGL_FFP_CONTENT}")
string(REPLACE
    "\t\t\t\thpl2_forget_failed_ffp_key(1, fname);\n\t\t\t\tgoto hpl2_retry_fragment_program;"
    "\t\t\t\tgoto hpl2_retry_fragment_program;"
    HPL2_VITAGL_FFP_CONTENT "${HPL2_VITAGL_FFP_CONTENT}")
string(REPLACE
    "\t\tif (loaded_from_cache)\n\t\t\thpl2_forget_failed_ffp_key(1, fname);\n\t\tffp_fragment_unif_buf_size"
    "\t\tffp_fragment_unif_buf_size"
    HPL2_VITAGL_FFP_CONTENT "${HPL2_VITAGL_FFP_CONTENT}")

foreach(HPL2_VITAGL_FFP_REGISTER_RETRY_STAGE IN ITEMS VERTEX FRAGMENT)
    string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
        "${HPL2_VITAGL_FFP_${HPL2_VITAGL_FFP_REGISTER_RETRY_STAGE}_REGISTER_RETRY_LEGACY}"
        HPL2_VITAGL_FFP_REGISTER_RETRY_LEGACY_POS)
    string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
        "${HPL2_VITAGL_FFP_${HPL2_VITAGL_FFP_REGISTER_RETRY_STAGE}_REGISTER_RETRY_PATCHED}"
        HPL2_VITAGL_FFP_REGISTER_RETRY_PATCHED_POS)
    if(NOT HPL2_VITAGL_FFP_REGISTER_RETRY_LEGACY_POS EQUAL -1)
        string(REPLACE
            "${HPL2_VITAGL_FFP_${HPL2_VITAGL_FFP_REGISTER_RETRY_STAGE}_REGISTER_RETRY_LEGACY}"
            "${HPL2_VITAGL_FFP_${HPL2_VITAGL_FFP_REGISTER_RETRY_STAGE}_REGISTER_RETRY_PATCHED}"
            HPL2_VITAGL_FFP_CONTENT "${HPL2_VITAGL_FFP_CONTENT}")
    elseif(HPL2_VITAGL_FFP_REGISTER_RETRY_PATCHED_POS EQUAL -1)
        message(FATAL_ERROR
            "Pinned vitaGL ${HPL2_VITAGL_FFP_REGISTER_RETRY_STAGE} registration retry changed")
    endif()
endforeach()

# Keep a consumed disk-recovery key across the one in-call fresh-compile
# fallback. Clearing it here would let a failed fallback re-arm disk retry on
# the next draw when cache deletion failed or another process recreated it.
foreach(HPL2_VITAGL_FFP_RECOVERY_STAGE IN ITEMS VERTEX FRAGMENT)
    if(HPL2_VITAGL_FFP_RECOVERY_STAGE STREQUAL "VERTEX")
        set(HPL2_VITAGL_FFP_RECOVERY_INDEX 0)
        set(HPL2_VITAGL_FFP_RECOVERY_RETRY_LABEL
            "hpl2_retry_vertex_program")
        set(HPL2_VITAGL_FFP_RECOVERY_UNIFORM "ffp_vertex_unif_buf_size")
    else()
        set(HPL2_VITAGL_FFP_RECOVERY_INDEX 1)
        set(HPL2_VITAGL_FFP_RECOVERY_RETRY_LABEL
            "hpl2_retry_fragment_program")
        set(HPL2_VITAGL_FFP_RECOVERY_UNIFORM "ffp_fragment_unif_buf_size")
    endif()

    set(HPL2_VITAGL_FFP_PREMATURE_FORGET_BEFORE_RETRY
        "\t\t\t\thpl2_forget_failed_ffp_key(${HPL2_VITAGL_FFP_RECOVERY_INDEX}, fname);\n\t\t\t\tgoto ${HPL2_VITAGL_FFP_RECOVERY_RETRY_LABEL};")
    set(HPL2_VITAGL_FFP_RETRY_WITHOUT_FORGET
        "\t\t\t\tgoto ${HPL2_VITAGL_FFP_RECOVERY_RETRY_LABEL};")
    string(REPLACE "${HPL2_VITAGL_FFP_PREMATURE_FORGET_BEFORE_RETRY}"
        "${HPL2_VITAGL_FFP_RETRY_WITHOUT_FORGET}"
        HPL2_VITAGL_FFP_CONTENT "${HPL2_VITAGL_FFP_CONTENT}")

    set(HPL2_VITAGL_FFP_PREMATURE_FORGET_AFTER_REGISTER
        "\t\tif (loaded_from_cache)\n\t\t\thpl2_forget_failed_ffp_key(${HPL2_VITAGL_FFP_RECOVERY_INDEX}, fname);\n\t\t${HPL2_VITAGL_FFP_RECOVERY_UNIFORM}")
    set(HPL2_VITAGL_FFP_REGISTER_WITHOUT_FORGET
        "\t\t${HPL2_VITAGL_FFP_RECOVERY_UNIFORM}")
    string(REPLACE "${HPL2_VITAGL_FFP_PREMATURE_FORGET_AFTER_REGISTER}"
        "${HPL2_VITAGL_FFP_REGISTER_WITHOUT_FORGET}"
        HPL2_VITAGL_FFP_CONTENT "${HPL2_VITAGL_FFP_CONTENT}")

    string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
        "${HPL2_VITAGL_FFP_PREMATURE_FORGET_BEFORE_RETRY}"
        HPL2_VITAGL_FFP_PREMATURE_FORGET_BEFORE_RETRY_POS)
    string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
        "${HPL2_VITAGL_FFP_PREMATURE_FORGET_AFTER_REGISTER}"
        HPL2_VITAGL_FFP_PREMATURE_FORGET_AFTER_REGISTER_POS)
    if(NOT HPL2_VITAGL_FFP_PREMATURE_FORGET_BEFORE_RETRY_POS EQUAL -1 OR
            NOT HPL2_VITAGL_FFP_PREMATURE_FORGET_AFTER_REGISTER_POS EQUAL -1)
        message(FATAL_ERROR
            "Pinned vitaGL ${HPL2_VITAGL_FFP_RECOVERY_STAGE} recovery key is cleared prematurely")
    endif()
endforeach()

set(HPL2_VITAGL_FFP_VERTEX_PATCH_CREATE_ORIGINAL [=[
		// Creating patched vertex shader
		patch_vertex_program(gxm_shader_patcher, ffp_vertex_program_id, attrs, ffp_vertex_num_params, streams, ffp_vertex_num_params, &ffp_vertex_program_patched);
		
#ifndef INDICES_SPEEDHACK
		for (int i = 0; i < ffp_vertex_num_params; i++) {
			streams[i].indexSource = index_type;
		}
#endif
]=])
set(HPL2_VITAGL_FFP_VERTEX_PATCH_CREATE_LEGACY [=[
		// Creating patched vertex shader
		SceGxmVertexProgram *patched_vertex_program = NULL;
		int patch_result = sceGxmShaderPatcherCreateVertexProgram(
			gxm_shader_patcher, ffp_vertex_program_id, attrs,
			ffp_vertex_num_params, streams, ffp_vertex_num_params,
			&patched_vertex_program);
		if (patch_result != 0 || !patched_vertex_program) {
			if (patched_vertex_program)
				sceGxmShaderPatcherReleaseVertexProgram(
					gxm_shader_patcher, patched_vertex_program);
			return hpl2_fail_ffp_compile(0, vert_shader_mask,
				hpl2_vertex_cache_name,
				NULL, 0, "vertex program patch failed");
		}
		ffp_vertex_program_patched = patched_vertex_program;
		hpl2_forget_failed_ffp_key(0, hpl2_vertex_cache_name);
		
#ifndef INDICES_SPEEDHACK
		for (int i = 0; i < ffp_vertex_num_params; i++) {
			streams[i].indexSource = index_type;
		}
#endif
]=])
set(HPL2_VITAGL_FFP_VERTEX_PATCH_CREATE_PATCHED [=[
#ifndef INDICES_SPEEDHACK
		for (int i = 0; i < ffp_vertex_num_params; i++) {
			streams[i].indexSource = index_type;
		}
#endif

		// Creating patched vertex shader
		SceGxmVertexProgram *patched_vertex_program = NULL;
		int patch_result = sceGxmShaderPatcherCreateVertexProgram(
			gxm_shader_patcher, ffp_vertex_program_id, attrs,
			ffp_vertex_num_params, streams, ffp_vertex_num_params,
			&patched_vertex_program);
		if (patch_result != 0 || !patched_vertex_program) {
			if (patched_vertex_program)
				sceGxmShaderPatcherReleaseVertexProgram(
					gxm_shader_patcher, patched_vertex_program);
			return hpl2_fail_ffp_compile(0, vert_shader_mask,
				hpl2_vertex_cache_name,
				NULL, 0, "vertex program patch failed");
		}
		ffp_vertex_program_patched = patched_vertex_program;
		hpl2_forget_failed_ffp_key(0, hpl2_vertex_cache_name);
]=])
string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
    "${HPL2_VITAGL_FFP_VERTEX_PATCH_CREATE_ORIGINAL}"
    HPL2_VITAGL_FFP_VERTEX_PATCH_CREATE_ORIGINAL_POS)
string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
    "${HPL2_VITAGL_FFP_VERTEX_PATCH_CREATE_LEGACY}"
    HPL2_VITAGL_FFP_VERTEX_PATCH_CREATE_LEGACY_POS)
string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
    "${HPL2_VITAGL_FFP_VERTEX_PATCH_CREATE_PATCHED}"
    HPL2_VITAGL_FFP_VERTEX_PATCH_CREATE_PATCHED_POS)
if(NOT HPL2_VITAGL_FFP_VERTEX_PATCH_CREATE_ORIGINAL_POS EQUAL -1)
    if(NOT HPL2_VITAGL_FFP_VERTEX_PATCH_CREATE_LEGACY_POS EQUAL -1 OR
            NOT HPL2_VITAGL_FFP_VERTEX_PATCH_CREATE_PATCHED_POS EQUAL -1)
        message(FATAL_ERROR
            "Pinned vitaGL contains conflicting FFP vertex patch creation paths")
    endif()
    string(REPLACE "${HPL2_VITAGL_FFP_VERTEX_PATCH_CREATE_ORIGINAL}"
        "${HPL2_VITAGL_FFP_VERTEX_PATCH_CREATE_PATCHED}"
        HPL2_VITAGL_FFP_CONTENT "${HPL2_VITAGL_FFP_CONTENT}")
    message(STATUS
        "Patched pinned vitaGL vertex index source before program creation")
elseif(NOT HPL2_VITAGL_FFP_VERTEX_PATCH_CREATE_LEGACY_POS EQUAL -1)
    if(NOT HPL2_VITAGL_FFP_VERTEX_PATCH_CREATE_PATCHED_POS EQUAL -1)
        message(FATAL_ERROR
            "Pinned vitaGL contains both late and early vertex index-source paths")
    endif()
    string(REPLACE "${HPL2_VITAGL_FFP_VERTEX_PATCH_CREATE_LEGACY}"
        "${HPL2_VITAGL_FFP_VERTEX_PATCH_CREATE_PATCHED}"
        HPL2_VITAGL_FFP_CONTENT "${HPL2_VITAGL_FFP_CONTENT}")
    message(STATUS
        "Moved pinned vitaGL vertex index source before program creation")
elseif(HPL2_VITAGL_FFP_VERTEX_PATCH_CREATE_PATCHED_POS EQUAL -1)
    message(FATAL_ERROR
        "Pinned vitaGL FFP vertex patch-creation anchor changed")
endif()

# The stream width is part of the vertex-program patch operation, so the sole
# dynamic assignment must precede creation.  Use exact substring searches
# rather than a CMake list of regex matches: the trailing C semicolon in the
# match is itself a CMake list separator and makes list length ambiguous.
set(HPL2_VITAGL_FFP_DYNAMIC_INDEX_SOURCE
    "streams[i].indexSource = index_type;")
string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
    "${HPL2_VITAGL_FFP_DYNAMIC_INDEX_SOURCE}"
    HPL2_VITAGL_FFP_DYNAMIC_INDEX_SOURCE_POS)
if(HPL2_VITAGL_FFP_DYNAMIC_INDEX_SOURCE_POS EQUAL -1)
    message(FATAL_ERROR
        "Pinned vitaGL dynamic vertex index-source assignment is missing")
endif()
string(LENGTH "${HPL2_VITAGL_FFP_DYNAMIC_INDEX_SOURCE}"
    HPL2_VITAGL_FFP_DYNAMIC_INDEX_SOURCE_LENGTH)
math(EXPR HPL2_VITAGL_FFP_DYNAMIC_INDEX_SOURCE_REMAINDER_POS
    "${HPL2_VITAGL_FFP_DYNAMIC_INDEX_SOURCE_POS} + ${HPL2_VITAGL_FFP_DYNAMIC_INDEX_SOURCE_LENGTH}")
string(SUBSTRING "${HPL2_VITAGL_FFP_CONTENT}"
    ${HPL2_VITAGL_FFP_DYNAMIC_INDEX_SOURCE_REMAINDER_POS} -1
    HPL2_VITAGL_FFP_DYNAMIC_INDEX_SOURCE_REMAINDER)
string(FIND "${HPL2_VITAGL_FFP_DYNAMIC_INDEX_SOURCE_REMAINDER}"
    "${HPL2_VITAGL_FFP_DYNAMIC_INDEX_SOURCE}"
    HPL2_VITAGL_FFP_DYNAMIC_INDEX_SOURCE_DUPLICATE_POS)
if(NOT HPL2_VITAGL_FFP_DYNAMIC_INDEX_SOURCE_DUPLICATE_POS EQUAL -1)
    message(FATAL_ERROR
        "Pinned vitaGL must assign the dynamic vertex index source exactly once")
endif()
string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
    "sceGxmShaderPatcherCreateVertexProgram("
    HPL2_VITAGL_FFP_VERTEX_PROGRAM_CREATE_POS)
if(HPL2_VITAGL_FFP_DYNAMIC_INDEX_SOURCE_POS EQUAL -1 OR
        HPL2_VITAGL_FFP_VERTEX_PROGRAM_CREATE_POS EQUAL -1 OR
        NOT HPL2_VITAGL_FFP_DYNAMIC_INDEX_SOURCE_POS LESS
            HPL2_VITAGL_FFP_VERTEX_PROGRAM_CREATE_POS)
    message(FATAL_ERROR
        "Pinned vitaGL dynamic index source must precede vertex program creation")
endif()

set(HPL2_VITAGL_FFP_FRAGMENT_PATCH_CREATE_ORIGINAL [=[
	// Checking if fragment shader requires a blend settings change
	if (ffp_dirty_frag_blend) {
		rebuild_frag_shader(ffp_fragment_program_id, &ffp_fragment_program_patched, ffp_vertex_program, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4);

		// Updating current fixed function pipeline blend config
		ffp_blend_info.raw = blend_info.raw;
	}
]=])
set(HPL2_VITAGL_FFP_FRAGMENT_PATCH_CREATE_PATCHED [=[
	// Checking if fragment shader requires a blend settings change
	if (ffp_dirty_frag_blend) {
		SceGxmFragmentProgram *patched_fragment_program = NULL;
		int patch_result = sceGxmShaderPatcherCreateFragmentProgram(
			gxm_shader_patcher, ffp_fragment_program_id,
			SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, msaa_mode,
			&blend_info.info, ffp_vertex_program,
			&patched_fragment_program);
		if (patch_result != 0 || !patched_fragment_program) {
			if (patched_fragment_program)
				sceGxmShaderPatcherReleaseFragmentProgram(
					gxm_shader_patcher, patched_fragment_program);
			return hpl2_fail_ffp_compile(1, frag_shader_mask,
				hpl2_fragment_cache_name,
				NULL, 0, "fragment program patch failed");
		}
		ffp_fragment_program_patched = patched_fragment_program;
		hpl2_forget_failed_ffp_key(1, hpl2_fragment_cache_name);

		// Updating current fixed function pipeline blend config
		ffp_blend_info.raw = blend_info.raw;
	}
]=])
set(HPL2_VITAGL_FFP_FRAGMENT_PATCH_CREATE_PATCHED_ANCHOR
    "NULL, 0, \"fragment program patch failed\"")
string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
    "${HPL2_VITAGL_FFP_FRAGMENT_PATCH_CREATE_ORIGINAL}"
    HPL2_VITAGL_FFP_FRAGMENT_PATCH_CREATE_ORIGINAL_POS)
string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
    "${HPL2_VITAGL_FFP_FRAGMENT_PATCH_CREATE_PATCHED_ANCHOR}"
    HPL2_VITAGL_FFP_FRAGMENT_PATCH_CREATE_PATCHED_POS)
if(NOT HPL2_VITAGL_FFP_FRAGMENT_PATCH_CREATE_ORIGINAL_POS EQUAL -1)
    if(NOT HPL2_VITAGL_FFP_FRAGMENT_PATCH_CREATE_PATCHED_POS EQUAL -1)
        message(FATAL_ERROR
            "Pinned vitaGL contains conflicting FFP fragment patch creation paths")
    endif()
    string(REPLACE "${HPL2_VITAGL_FFP_FRAGMENT_PATCH_CREATE_ORIGINAL}"
        "${HPL2_VITAGL_FFP_FRAGMENT_PATCH_CREATE_PATCHED}"
        HPL2_VITAGL_FFP_CONTENT "${HPL2_VITAGL_FFP_CONTENT}")
elseif(HPL2_VITAGL_FFP_FRAGMENT_PATCH_CREATE_PATCHED_POS EQUAL -1)
    message(FATAL_ERROR
        "Pinned vitaGL FFP fragment patch-creation anchor changed")
endif()

set(HPL2_VITAGL_FFP_VERTEX_RECOVERY_ORIGINAL [=[
		ffp_vertex_program_patched = patched_vertex_program;
	}
]=])
set(HPL2_VITAGL_FFP_VERTEX_RECOVERY_PATCHED [=[
		ffp_vertex_program_patched = patched_vertex_program;
		hpl2_forget_failed_ffp_key(0, hpl2_vertex_cache_name);
	}
]=])
set(HPL2_VITAGL_FFP_FRAGMENT_RECOVERY_ORIGINAL [=[
		ffp_fragment_program_patched = patched_fragment_program;

		// Updating current fixed function pipeline blend config
]=])
set(HPL2_VITAGL_FFP_FRAGMENT_RECOVERY_PATCHED [=[
		ffp_fragment_program_patched = patched_fragment_program;
		hpl2_forget_failed_ffp_key(1, hpl2_fragment_cache_name);

		// Updating current fixed function pipeline blend config
]=])
foreach(HPL2_VITAGL_FFP_RECOVERY_STAGE IN ITEMS VERTEX FRAGMENT)
    string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
        "${HPL2_VITAGL_FFP_${HPL2_VITAGL_FFP_RECOVERY_STAGE}_RECOVERY_PATCHED}"
        HPL2_VITAGL_FFP_RECOVERY_PATCHED_POS)
    string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
        "${HPL2_VITAGL_FFP_${HPL2_VITAGL_FFP_RECOVERY_STAGE}_RECOVERY_ORIGINAL}"
        HPL2_VITAGL_FFP_RECOVERY_ORIGINAL_POS)
    if(NOT HPL2_VITAGL_FFP_RECOVERY_PATCHED_POS EQUAL -1)
        # Already patched.
    elseif(NOT HPL2_VITAGL_FFP_RECOVERY_ORIGINAL_POS EQUAL -1)
        string(REPLACE
            "${HPL2_VITAGL_FFP_${HPL2_VITAGL_FFP_RECOVERY_STAGE}_RECOVERY_ORIGINAL}"
            "${HPL2_VITAGL_FFP_${HPL2_VITAGL_FFP_RECOVERY_STAGE}_RECOVERY_PATCHED}"
            HPL2_VITAGL_FFP_CONTENT "${HPL2_VITAGL_FFP_CONTENT}")
    else()
        message(FATAL_ERROR
            "Pinned vitaGL ${HPL2_VITAGL_FFP_RECOVERY_STAGE} successful-recovery anchor changed")
    endif()
endforeach()

set(HPL2_VITAGL_FFP_VERTEX_PATCH_KEY_LEGACY [=[
			return hpl2_fail_ffp_compile(0, vert_shader_mask, NULL,
				NULL, 0, "vertex program patch failed");
]=])
set(HPL2_VITAGL_FFP_VERTEX_PATCH_KEY_PATCHED [=[
			return hpl2_fail_ffp_compile(0, vert_shader_mask,
				hpl2_vertex_cache_name,
				NULL, 0, "vertex program patch failed");
]=])
set(HPL2_VITAGL_FFP_FRAGMENT_PATCH_KEY_LEGACY [=[
			return hpl2_fail_ffp_compile(1, frag_shader_mask, NULL,
				NULL, 0, "fragment program patch failed");
]=])
set(HPL2_VITAGL_FFP_FRAGMENT_PATCH_KEY_PATCHED [=[
			return hpl2_fail_ffp_compile(1, frag_shader_mask,
				hpl2_fragment_cache_name,
				NULL, 0, "fragment program patch failed");
]=])
foreach(HPL2_VITAGL_FFP_PATCH_STAGE IN ITEMS VERTEX FRAGMENT)
    string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
        "${HPL2_VITAGL_FFP_${HPL2_VITAGL_FFP_PATCH_STAGE}_PATCH_KEY_LEGACY}"
        HPL2_VITAGL_FFP_PATCH_KEY_LEGACY_POS)
    string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
        "${HPL2_VITAGL_FFP_${HPL2_VITAGL_FFP_PATCH_STAGE}_PATCH_KEY_PATCHED}"
        HPL2_VITAGL_FFP_PATCH_KEY_PATCHED_POS)
    if(NOT HPL2_VITAGL_FFP_PATCH_KEY_LEGACY_POS EQUAL -1)
        string(REPLACE
            "${HPL2_VITAGL_FFP_${HPL2_VITAGL_FFP_PATCH_STAGE}_PATCH_KEY_LEGACY}"
            "${HPL2_VITAGL_FFP_${HPL2_VITAGL_FFP_PATCH_STAGE}_PATCH_KEY_PATCHED}"
            HPL2_VITAGL_FFP_CONTENT "${HPL2_VITAGL_FFP_CONTENT}")
    elseif(HPL2_VITAGL_FFP_PATCH_KEY_PATCHED_POS EQUAL -1)
        message(FATAL_ERROR
            "Pinned vitaGL ${HPL2_VITAGL_FFP_PATCH_STAGE} patch failure key changed")
    endif()
endforeach()

set(HPL2_VITAGL_FFP_ARRAY_DRAW_ORIGINAL [=[
void _glDrawArrays_FixedFunctionIMPL(GLint first, GLsizei count) {
	uint8_t mask_state = reload_ffp_shaders(NULL, NULL, SCE_GXM_INDEX_SOURCE_INDEX_16BIT);
#ifdef HAVE_PROFILING
]=])
set(HPL2_VITAGL_FFP_ARRAY_DRAW_LEGACY [=[
void _glDrawArrays_FixedFunctionIMPL(GLint first, GLsizei count) {
	uint8_t mask_state = reload_ffp_shaders(NULL, NULL, SCE_GXM_INDEX_SOURCE_INDEX_16BIT);
	if (!mask_state)
		return;
#ifdef HAVE_PROFILING
]=])
set(HPL2_VITAGL_FFP_ARRAY_DRAW_PATCHED [=[
GLboolean _glDrawArrays_FixedFunctionIMPL(GLint first, GLsizei count) {
	uint8_t mask_state = reload_ffp_shaders(NULL, NULL, SCE_GXM_INDEX_SOURCE_INDEX_16BIT);
	if (!mask_state)
		return GL_FALSE;
#ifdef HAVE_PROFILING
]=])
string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
    "${HPL2_VITAGL_FFP_ARRAY_DRAW_ORIGINAL}"
    HPL2_VITAGL_FFP_ARRAY_DRAW_ORIGINAL_POS)
string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
    "${HPL2_VITAGL_FFP_ARRAY_DRAW_LEGACY}"
    HPL2_VITAGL_FFP_ARRAY_DRAW_LEGACY_POS)
string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
    "${HPL2_VITAGL_FFP_ARRAY_DRAW_PATCHED}"
    HPL2_VITAGL_FFP_ARRAY_DRAW_PATCHED_POS)
if(NOT HPL2_VITAGL_FFP_ARRAY_DRAW_ORIGINAL_POS EQUAL -1)
    if(NOT HPL2_VITAGL_FFP_ARRAY_DRAW_LEGACY_POS EQUAL -1 OR
            NOT HPL2_VITAGL_FFP_ARRAY_DRAW_PATCHED_POS EQUAL -1)
        message(FATAL_ERROR
            "Pinned vitaGL contains conflicting FFP array-draw anchors")
    endif()
    string(REPLACE "${HPL2_VITAGL_FFP_ARRAY_DRAW_ORIGINAL}"
        "${HPL2_VITAGL_FFP_ARRAY_DRAW_PATCHED}"
        HPL2_VITAGL_FFP_CONTENT "${HPL2_VITAGL_FFP_CONTENT}")
elseif(NOT HPL2_VITAGL_FFP_ARRAY_DRAW_LEGACY_POS EQUAL -1)
    if(NOT HPL2_VITAGL_FFP_ARRAY_DRAW_PATCHED_POS EQUAL -1)
        message(FATAL_ERROR
            "Pinned vitaGL contains both legacy and propagated FFP array draws")
    endif()
    string(REPLACE "${HPL2_VITAGL_FFP_ARRAY_DRAW_LEGACY}"
        "${HPL2_VITAGL_FFP_ARRAY_DRAW_PATCHED}"
        HPL2_VITAGL_FFP_CONTENT "${HPL2_VITAGL_FFP_CONTENT}")
elseif(HPL2_VITAGL_FFP_ARRAY_DRAW_PATCHED_POS EQUAL -1)
    message(FATAL_ERROR
        "Pinned vitaGL FFP array-draw anchor changed; refusing an unsafe patch")
endif()

# A previous revision used an array-helper body anchor that also matched the
# void multidraw helper. Repair that generated-tree state and assert that
# multidraw keeps its own void return contract.
set(HPL2_VITAGL_FFP_MULTIDRAW_ORIGINAL [=[
void _glMultiDrawArrays_FixedFunctionIMPL(SceGxmPrimitiveType gxm_p, uint16_t *idx_ptr, const GLint *first, const GLsizei *count, GLint lowest, GLsizei highest, GLsizei drawcount) {
	uint8_t mask_state = reload_ffp_shaders(NULL, NULL, SCE_GXM_INDEX_SOURCE_INDEX_16BIT);
#ifdef HAVE_PROFILING
]=])
set(HPL2_VITAGL_FFP_MULTIDRAW_BAD [=[
void _glMultiDrawArrays_FixedFunctionIMPL(SceGxmPrimitiveType gxm_p, uint16_t *idx_ptr, const GLint *first, const GLsizei *count, GLint lowest, GLsizei highest, GLsizei drawcount) {
	uint8_t mask_state = reload_ffp_shaders(NULL, NULL, SCE_GXM_INDEX_SOURCE_INDEX_16BIT);
	if (!mask_state)
		return GL_FALSE;
#ifdef HAVE_PROFILING
]=])
set(HPL2_VITAGL_FFP_MULTIDRAW_GOOD [=[
void _glMultiDrawArrays_FixedFunctionIMPL(SceGxmPrimitiveType gxm_p, uint16_t *idx_ptr, const GLint *first, const GLsizei *count, GLint lowest, GLsizei highest, GLsizei drawcount) {
	uint8_t mask_state = reload_ffp_shaders(NULL, NULL, SCE_GXM_INDEX_SOURCE_INDEX_16BIT);
	if (!mask_state)
		return;
#ifdef HAVE_PROFILING
]=])
string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
    "${HPL2_VITAGL_FFP_MULTIDRAW_ORIGINAL}"
    HPL2_VITAGL_FFP_MULTIDRAW_ORIGINAL_POS)
string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
    "${HPL2_VITAGL_FFP_MULTIDRAW_BAD}"
    HPL2_VITAGL_FFP_MULTIDRAW_BAD_POS)
string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
    "${HPL2_VITAGL_FFP_MULTIDRAW_GOOD}"
    HPL2_VITAGL_FFP_MULTIDRAW_GOOD_POS)
if(NOT HPL2_VITAGL_FFP_MULTIDRAW_ORIGINAL_POS EQUAL -1)
    if(NOT HPL2_VITAGL_FFP_MULTIDRAW_BAD_POS EQUAL -1 OR
            NOT HPL2_VITAGL_FFP_MULTIDRAW_GOOD_POS EQUAL -1)
        message(FATAL_ERROR
            "Pinned vitaGL contains conflicting FFP multidraw return anchors")
    endif()
    string(REPLACE "${HPL2_VITAGL_FFP_MULTIDRAW_ORIGINAL}"
        "${HPL2_VITAGL_FFP_MULTIDRAW_GOOD}"
        HPL2_VITAGL_FFP_CONTENT "${HPL2_VITAGL_FFP_CONTENT}")
elseif(NOT HPL2_VITAGL_FFP_MULTIDRAW_BAD_POS EQUAL -1)
    if(NOT HPL2_VITAGL_FFP_MULTIDRAW_GOOD_POS EQUAL -1)
        message(FATAL_ERROR
            "Pinned vitaGL contains conflicting FFP multidraw return anchors")
    endif()
    string(REPLACE "${HPL2_VITAGL_FFP_MULTIDRAW_BAD}"
        "${HPL2_VITAGL_FFP_MULTIDRAW_GOOD}"
        HPL2_VITAGL_FFP_CONTENT "${HPL2_VITAGL_FFP_CONTENT}")
elseif(HPL2_VITAGL_FFP_MULTIDRAW_GOOD_POS EQUAL -1)
    message(FATAL_ERROR
        "Pinned vitaGL FFP multidraw return anchor changed; refusing an unsafe patch")
endif()

set(HPL2_VITAGL_FFP_ELEMENT_DRAW_ORIGINAL [=[
	uint8_t mask_state = reload_ffp_shaders(NULL, NULL, index_type);
#ifdef HAVE_PROFILING
]=])
set(HPL2_VITAGL_FFP_ELEMENT_DRAW_LEGACY [=[
	uint8_t mask_state = reload_ffp_shaders(NULL, NULL, index_type);
	if (!mask_state)
		return;
#ifdef HAVE_PROFILING
]=])
set(HPL2_VITAGL_FFP_ELEMENT_DRAW_PATCHED [=[
	uint8_t mask_state = reload_ffp_shaders(NULL, NULL, index_type);
	if (!mask_state)
		return GL_FALSE;
#ifdef HAVE_PROFILING
]=])
string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
    "${HPL2_VITAGL_FFP_ELEMENT_DRAW_ORIGINAL}"
    HPL2_VITAGL_FFP_ELEMENT_DRAW_ORIGINAL_POS)
string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
    "${HPL2_VITAGL_FFP_ELEMENT_DRAW_LEGACY}"
    HPL2_VITAGL_FFP_ELEMENT_DRAW_LEGACY_POS)
string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
    "${HPL2_VITAGL_FFP_ELEMENT_DRAW_PATCHED}"
    HPL2_VITAGL_FFP_ELEMENT_DRAW_PATCHED_POS)
if(NOT HPL2_VITAGL_FFP_ELEMENT_DRAW_ORIGINAL_POS EQUAL -1)
    if(NOT HPL2_VITAGL_FFP_ELEMENT_DRAW_LEGACY_POS EQUAL -1 OR
            NOT HPL2_VITAGL_FFP_ELEMENT_DRAW_PATCHED_POS EQUAL -1)
        message(FATAL_ERROR
            "Pinned vitaGL contains conflicting FFP element-draw anchors")
    endif()
    string(REPLACE "${HPL2_VITAGL_FFP_ELEMENT_DRAW_ORIGINAL}"
        "${HPL2_VITAGL_FFP_ELEMENT_DRAW_PATCHED}"
        HPL2_VITAGL_FFP_CONTENT "${HPL2_VITAGL_FFP_CONTENT}")
elseif(NOT HPL2_VITAGL_FFP_ELEMENT_DRAW_LEGACY_POS EQUAL -1)
    if(NOT HPL2_VITAGL_FFP_ELEMENT_DRAW_PATCHED_POS EQUAL -1)
        message(FATAL_ERROR
            "Pinned vitaGL contains both legacy and propagated FFP element draws")
    endif()
    string(REPLACE "${HPL2_VITAGL_FFP_ELEMENT_DRAW_LEGACY}"
        "${HPL2_VITAGL_FFP_ELEMENT_DRAW_PATCHED}"
        HPL2_VITAGL_FFP_CONTENT "${HPL2_VITAGL_FFP_CONTENT}")
elseif(HPL2_VITAGL_FFP_ELEMENT_DRAW_PATCHED_POS EQUAL -1)
    message(FATAL_ERROR
        "Pinned vitaGL FFP element-draw anchor changed; refusing an unsafe patch")
endif()

# The setup helpers do not issue the final draw themselves. Propagate shader
# setup failure to draw.c so it cannot submit a stale/nonexistent GXM program.
foreach(HPL2_VITAGL_FFP_SETUP_HELPER IN ITEMS Arrays Elements)
    set(HPL2_VITAGL_FFP_SETUP_SIGNATURE_ORIGINAL
        "void _glDraw${HPL2_VITAGL_FFP_SETUP_HELPER}_FixedFunctionIMPL(")
    set(HPL2_VITAGL_FFP_SETUP_SIGNATURE_PATCHED
        "GLboolean _glDraw${HPL2_VITAGL_FFP_SETUP_HELPER}_FixedFunctionIMPL(")
    string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
        "${HPL2_VITAGL_FFP_SETUP_SIGNATURE_ORIGINAL}"
        HPL2_VITAGL_FFP_SETUP_SIGNATURE_ORIGINAL_POS)
    string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
        "${HPL2_VITAGL_FFP_SETUP_SIGNATURE_PATCHED}"
        HPL2_VITAGL_FFP_SETUP_SIGNATURE_PATCHED_POS)
    if(NOT HPL2_VITAGL_FFP_SETUP_SIGNATURE_ORIGINAL_POS EQUAL -1)
        if(NOT HPL2_VITAGL_FFP_SETUP_SIGNATURE_PATCHED_POS EQUAL -1)
            message(FATAL_ERROR
                "Pinned vitaGL contains conflicting ${HPL2_VITAGL_FFP_SETUP_HELPER} setup-helper signatures")
        endif()
        string(REPLACE "${HPL2_VITAGL_FFP_SETUP_SIGNATURE_ORIGINAL}"
            "${HPL2_VITAGL_FFP_SETUP_SIGNATURE_PATCHED}"
            HPL2_VITAGL_FFP_CONTENT "${HPL2_VITAGL_FFP_CONTENT}")
    elseif(HPL2_VITAGL_FFP_SETUP_SIGNATURE_PATCHED_POS EQUAL -1)
        message(FATAL_ERROR
            "Pinned vitaGL ${HPL2_VITAGL_FFP_SETUP_HELPER} setup-helper signature changed")
    endif()
endforeach()

set(HPL2_VITAGL_FFP_ARRAY_RETURN_ORIGINAL [=[
#ifdef HAVE_PROFILING
	ffp_draw_profiler_cnt += sceKernelGetProcessTimeLow() - draw_start;
	ffp_draw_cnt++;
#endif
}

void _glMultiDrawArrays_FixedFunctionIMPL]=])
set(HPL2_VITAGL_FFP_ARRAY_RETURN_PATCHED [=[
#ifdef HAVE_PROFILING
	ffp_draw_profiler_cnt += sceKernelGetProcessTimeLow() - draw_start;
	ffp_draw_cnt++;
#endif
	return GL_TRUE;
}

void _glMultiDrawArrays_FixedFunctionIMPL]=])
string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
    "${HPL2_VITAGL_FFP_ARRAY_RETURN_ORIGINAL}"
    HPL2_VITAGL_FFP_ARRAY_RETURN_ORIGINAL_POS)
string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
    "${HPL2_VITAGL_FFP_ARRAY_RETURN_PATCHED}"
    HPL2_VITAGL_FFP_ARRAY_RETURN_PATCHED_POS)
if(NOT HPL2_VITAGL_FFP_ARRAY_RETURN_ORIGINAL_POS EQUAL -1)
    if(NOT HPL2_VITAGL_FFP_ARRAY_RETURN_PATCHED_POS EQUAL -1)
        message(FATAL_ERROR
            "Pinned vitaGL contains conflicting FFP array return anchors")
    endif()
    string(REPLACE "${HPL2_VITAGL_FFP_ARRAY_RETURN_ORIGINAL}"
        "${HPL2_VITAGL_FFP_ARRAY_RETURN_PATCHED}"
        HPL2_VITAGL_FFP_CONTENT "${HPL2_VITAGL_FFP_CONTENT}")
elseif(HPL2_VITAGL_FFP_ARRAY_RETURN_PATCHED_POS EQUAL -1)
    message(FATAL_ERROR
        "Pinned vitaGL FFP array return anchor changed; refusing an unsafe patch")
endif()

set(HPL2_VITAGL_FFP_ELEMENT_RETURN_ORIGINAL [=[
#ifdef HAVE_PROFILING
	ffp_draw_profiler_cnt += sceKernelGetProcessTimeLow() - draw_start;
	ffp_draw_cnt++;
#endif
}

void update_fogging_state]=])
set(HPL2_VITAGL_FFP_ELEMENT_RETURN_PATCHED [=[
#ifdef HAVE_PROFILING
	ffp_draw_profiler_cnt += sceKernelGetProcessTimeLow() - draw_start;
	ffp_draw_cnt++;
#endif
	return GL_TRUE;
}

void update_fogging_state]=])
string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
    "${HPL2_VITAGL_FFP_ELEMENT_RETURN_ORIGINAL}"
    HPL2_VITAGL_FFP_ELEMENT_RETURN_ORIGINAL_POS)
string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
    "${HPL2_VITAGL_FFP_ELEMENT_RETURN_PATCHED}"
    HPL2_VITAGL_FFP_ELEMENT_RETURN_PATCHED_POS)
if(NOT HPL2_VITAGL_FFP_ELEMENT_RETURN_ORIGINAL_POS EQUAL -1)
    if(NOT HPL2_VITAGL_FFP_ELEMENT_RETURN_PATCHED_POS EQUAL -1)
        message(FATAL_ERROR
            "Pinned vitaGL contains conflicting FFP element return anchors")
    endif()
    string(REPLACE "${HPL2_VITAGL_FFP_ELEMENT_RETURN_ORIGINAL}"
        "${HPL2_VITAGL_FFP_ELEMENT_RETURN_PATCHED}"
        HPL2_VITAGL_FFP_CONTENT "${HPL2_VITAGL_FFP_CONTENT}")
elseif(HPL2_VITAGL_FFP_ELEMENT_RETURN_PATCHED_POS EQUAL -1)
    message(FATAL_ERROR
        "Pinned vitaGL FFP element return anchor changed; refusing an unsafe patch")
endif()

foreach(HPL2_VITAGL_FFP_LEGACY_VARIANT IN ITEMS MT TEXTURED UNTEXTURED)
    if(HPL2_VITAGL_FFP_LEGACY_VARIANT STREQUAL "MT")
        set(HPL2_VITAGL_FFP_LEGACY_ATTRS "legacy_mt_vertex_attrib_config")
        set(HPL2_VITAGL_FFP_LEGACY_STREAMS "legacy_mt_vertex_stream_config")
    elseif(HPL2_VITAGL_FFP_LEGACY_VARIANT STREQUAL "TEXTURED")
        set(HPL2_VITAGL_FFP_LEGACY_ATTRS "legacy_vertex_attrib_config")
        set(HPL2_VITAGL_FFP_LEGACY_STREAMS "legacy_vertex_stream_config")
    else()
        set(HPL2_VITAGL_FFP_LEGACY_ATTRS "legacy_nt_vertex_attrib_config")
        set(HPL2_VITAGL_FFP_LEGACY_STREAMS "legacy_nt_vertex_stream_config")
    endif()
    set(HPL2_VITAGL_FFP_LEGACY_DRAW_ORIGINAL
        "\t\treload_ffp_shaders(${HPL2_VITAGL_FFP_LEGACY_ATTRS}, ${HPL2_VITAGL_FFP_LEGACY_STREAMS}, SCE_GXM_INDEX_SOURCE_INDEX_16BIT);")
    set(HPL2_VITAGL_FFP_LEGACY_DRAW_LEGACY
        "\t\tif (!reload_ffp_shaders(${HPL2_VITAGL_FFP_LEGACY_ATTRS}, ${HPL2_VITAGL_FFP_LEGACY_STREAMS}, SCE_GXM_INDEX_SOURCE_INDEX_16BIT)) {\n\t\t\tffp_vertex_attrib_state = orig_state;\n\t\t\treturn;\n\t\t}")
    set(HPL2_VITAGL_FFP_LEGACY_DRAW_PATCHED
        "\t\tif (!reload_ffp_shaders(${HPL2_VITAGL_FFP_LEGACY_ATTRS}, ${HPL2_VITAGL_FFP_LEGACY_STREAMS}, SCE_GXM_INDEX_SOURCE_INDEX_16BIT)) {\n\t\t\tffp_vertex_attrib_state = orig_state;\n\t\t\trestore_polygon_mode(prim);\n\t\t\treturn;\n\t\t}")
    string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
        "${HPL2_VITAGL_FFP_LEGACY_DRAW_ORIGINAL}"
        HPL2_VITAGL_FFP_LEGACY_DRAW_ORIGINAL_POS)
    string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
        "${HPL2_VITAGL_FFP_LEGACY_DRAW_LEGACY}"
        HPL2_VITAGL_FFP_LEGACY_DRAW_LEGACY_POS)
    string(FIND "${HPL2_VITAGL_FFP_CONTENT}"
        "${HPL2_VITAGL_FFP_LEGACY_DRAW_PATCHED}"
        HPL2_VITAGL_FFP_LEGACY_DRAW_PATCHED_POS)
    if(NOT HPL2_VITAGL_FFP_LEGACY_DRAW_ORIGINAL_POS EQUAL -1)
        if(NOT HPL2_VITAGL_FFP_LEGACY_DRAW_LEGACY_POS EQUAL -1 OR
                NOT HPL2_VITAGL_FFP_LEGACY_DRAW_PATCHED_POS EQUAL -1)
            message(FATAL_ERROR
                "Pinned vitaGL contains conflicting ${HPL2_VITAGL_FFP_LEGACY_VARIANT} legacy draws")
        endif()
        string(REPLACE "${HPL2_VITAGL_FFP_LEGACY_DRAW_ORIGINAL}"
            "${HPL2_VITAGL_FFP_LEGACY_DRAW_PATCHED}"
            HPL2_VITAGL_FFP_CONTENT "${HPL2_VITAGL_FFP_CONTENT}")
    elseif(NOT HPL2_VITAGL_FFP_LEGACY_DRAW_LEGACY_POS EQUAL -1)
        if(NOT HPL2_VITAGL_FFP_LEGACY_DRAW_PATCHED_POS EQUAL -1)
            message(FATAL_ERROR
                "Pinned vitaGL contains both old and restored ${HPL2_VITAGL_FFP_LEGACY_VARIANT} failure paths")
        endif()
        string(REPLACE "${HPL2_VITAGL_FFP_LEGACY_DRAW_LEGACY}"
            "${HPL2_VITAGL_FFP_LEGACY_DRAW_PATCHED}"
            HPL2_VITAGL_FFP_CONTENT "${HPL2_VITAGL_FFP_CONTENT}")
    elseif(HPL2_VITAGL_FFP_LEGACY_DRAW_PATCHED_POS EQUAL -1)
        message(FATAL_ERROR
            "Pinned vitaGL ${HPL2_VITAGL_FFP_LEGACY_VARIANT} legacy-draw anchor changed")
    endif()
endforeach()

file(WRITE "${HPL2_VITAGL_FFP_SOURCE}" "${HPL2_VITAGL_FFP_CONTENT}")
file(READ "${HPL2_VITAGL_FFP_SOURCE}" HPL2_VITAGL_FFP_PATCHED_CONTENT)
foreach(HPL2_VITAGL_FFP_REQUIRED IN ITEMS
        "hpl2_report_ffp_compile_failure"
        "runtime compiler unavailable"
        "compiler returned no program"
        "program copy allocation failed"
        "if (!t || !size)"
        "hpl2_has_failed_ffp_key"
        "hpl2_consume_failed_key_disk_retry"
        "hpl2_ffp_failed_keys_saturated"
        "previous failure suppressed"
        "HPL2 pinned build: reject unsupported client coordinate units before array indexing."
        "HPL2 pinned build: never index FFP arrays with invalid client texture state."
        "sceGxmProgramCheck(cached_program)"
        "program registration failed"
        "uniform buffer allocation failed"
        "vertex program patch failed"
        "fragment program patch failed"
        "ffp_mask.raw = -1;"
        "SCE_O_WRONLY | SCE_O_TRUNC | SCE_O_CREAT")
    string(FIND "${HPL2_VITAGL_FFP_PATCHED_CONTENT}"
        "${HPL2_VITAGL_FFP_REQUIRED}" HPL2_VITAGL_FFP_REQUIRED_POS)
    if(HPL2_VITAGL_FFP_REQUIRED_POS EQUAL -1)
        message(FATAL_ERROR
            "Pinned vitaGL FFP failure-safety anchor is missing: ${HPL2_VITAGL_FFP_REQUIRED}")
    endif()
endforeach()

foreach(HPL2_VITAGL_FFP_CACHE_IDENTITY_REQUIRED IN ITEMS
        "ux0:data/shader_cache/v%d/v/%08X-%d.gxp"
        "FFP_SHADER_CACHE_MAGIC, vert_shader_mask, WVP_ON_GPU"
        "ux0:data/shader_cache/v%d/f/%08X-%016llX.gxp"
        "FFP_SHADER_CACHE_MAGIC, frag_shader_mask, cmb_mask.raw")
    string(FIND "${HPL2_VITAGL_FFP_PATCHED_CONTENT}"
        "${HPL2_VITAGL_FFP_CACHE_IDENTITY_REQUIRED}"
        HPL2_VITAGL_FFP_CACHE_IDENTITY_REQUIRED_POS)
    if(HPL2_VITAGL_FFP_CACHE_IDENTITY_REQUIRED_POS EQUAL -1)
        message(FATAL_ERROR
            "Pinned vitaGL FFP identity no longer uses the v29 cache namespace: ${HPL2_VITAGL_FFP_CACHE_IDENTITY_REQUIRED}")
    endif()
endforeach()

string(REGEX MATCHALL "return hpl2_fail_ffp_compile"
    HPL2_VITAGL_FFP_FAILURE_RETURNS "${HPL2_VITAGL_FFP_PATCHED_CONTENT}")
list(LENGTH HPL2_VITAGL_FFP_FAILURE_RETURNS
    HPL2_VITAGL_FFP_FAILURE_RETURN_COUNT)
if(NOT HPL2_VITAGL_FFP_FAILURE_RETURN_COUNT EQUAL 16)
    message(FATAL_ERROR
        "Pinned vitaGL must have exactly sixteen guarded FFP failure exits")
endif()

set(HPL2_VITAGL_SHARED_SOURCE
    "${HPL2_VITAGL_SOURCE_DIR}/source/shared.h")
if(NOT EXISTS "${HPL2_VITAGL_SHARED_SOURCE}")
    message(FATAL_ERROR
        "Pinned vitaGL shared header is missing: ${HPL2_VITAGL_SHARED_SOURCE}")
endif()
file(READ "${HPL2_VITAGL_SHARED_SOURCE}" HPL2_VITAGL_SHARED_CONTENT)
foreach(HPL2_VITAGL_FFP_SETUP_HELPER IN ITEMS Arrays Elements)
    set(HPL2_VITAGL_SHARED_SIGNATURE_ORIGINAL
        "void _glDraw${HPL2_VITAGL_FFP_SETUP_HELPER}_FixedFunctionIMPL(")
    set(HPL2_VITAGL_SHARED_SIGNATURE_PATCHED
        "GLboolean _glDraw${HPL2_VITAGL_FFP_SETUP_HELPER}_FixedFunctionIMPL(")
    string(FIND "${HPL2_VITAGL_SHARED_CONTENT}"
        "${HPL2_VITAGL_SHARED_SIGNATURE_ORIGINAL}"
        HPL2_VITAGL_SHARED_SIGNATURE_ORIGINAL_POS)
    string(FIND "${HPL2_VITAGL_SHARED_CONTENT}"
        "${HPL2_VITAGL_SHARED_SIGNATURE_PATCHED}"
        HPL2_VITAGL_SHARED_SIGNATURE_PATCHED_POS)
    if(NOT HPL2_VITAGL_SHARED_SIGNATURE_ORIGINAL_POS EQUAL -1)
        if(NOT HPL2_VITAGL_SHARED_SIGNATURE_PATCHED_POS EQUAL -1)
            message(FATAL_ERROR
                "Pinned vitaGL shared header contains conflicting ${HPL2_VITAGL_FFP_SETUP_HELPER} signatures")
        endif()
        string(REPLACE "${HPL2_VITAGL_SHARED_SIGNATURE_ORIGINAL}"
            "${HPL2_VITAGL_SHARED_SIGNATURE_PATCHED}"
            HPL2_VITAGL_SHARED_CONTENT "${HPL2_VITAGL_SHARED_CONTENT}")
    elseif(HPL2_VITAGL_SHARED_SIGNATURE_PATCHED_POS EQUAL -1)
        message(FATAL_ERROR
            "Pinned vitaGL shared ${HPL2_VITAGL_FFP_SETUP_HELPER} signature changed")
    endif()
endforeach()
file(WRITE "${HPL2_VITAGL_SHARED_SOURCE}" "${HPL2_VITAGL_SHARED_CONTENT}")

set(HPL2_VITAGL_DRAW_SOURCE
    "${HPL2_VITAGL_SOURCE_DIR}/source/draw.c")
if(NOT EXISTS "${HPL2_VITAGL_DRAW_SOURCE}")
    message(FATAL_ERROR
        "Pinned vitaGL draw source is missing: ${HPL2_VITAGL_DRAW_SOURCE}")
endif()
file(READ "${HPL2_VITAGL_DRAW_SOURCE}" HPL2_VITAGL_DRAW_CONTENT)

# The element conversion macros receive their storage through vitaGL's
# historical uint16_t *src ABI.  That pointer is only type-erased storage:
# the call site separately supplies the real index width to the shader setup
# helper.  The pinned macros nevertheless subscript src directly while
# expanding non-native GL_QUADS/GL_LINE_* primitives.  A GL_UNSIGNED_INT
# sequence such as 0,1,2,3 is consequently read as 16-bit 0,0,1,0 and both
# triangles of the quad are degenerate.  Give each macro invocation a view of
# the requested type before either the conversion or native-buffer fast path.
# Keep the 8-bit-to-16-bit converter and all public error/type handling intact.
set(HPL2_VITAGL_TYPED_INDEX_MACROS_ORIGINAL [=[
#ifndef INDICES_DRAW_SPEEDHACK
#define setup_elements_indices(type_t) \
	type_t *ptr; \
	if (gpu_buf != NULL && !prim_is_non_native) { \
		ptr = src; \
		gpu_buf->last_frame = vgl_framecount; \
	} else { \
		switch (mode) { \
		case GL_QUADS: \
			ptr = gpu_alloc_mapped_temp(count * 3 * sizeof(type_t)); \
			for (GLsizei i = 0; i < count / 4; i++) { \
				ptr[i * 6] = src[i * 4]; \
				ptr[i * 6 + 1] = src[i * 4 + 1]; \
				ptr[i * 6 + 2] = src[i * 4 + 3]; \
				ptr[i * 6 + 3] = src[i * 4 + 1]; \
				ptr[i * 6 + 4] = src[i * 4 + 2]; \
				ptr[i * 6 + 5] = src[i * 4 + 3]; \
			} \
			count = (count / 2) * 3; \
			break; \
		case GL_LINE_STRIP: \
			ptr = gpu_alloc_mapped_temp((count - 1) * 2 * sizeof(type_t)); \
			for (GLsizei i = 0; i < count - 1; i++) { \
				ptr[i * 2] = src[i]; \
				ptr[i * 2 + 1] = src[i + 1]; \
			} \
			count = (count - 1) * 2; \
			break; \
		case GL_LINE_LOOP: \
			ptr = gpu_alloc_mapped_temp(count * 2 * sizeof(type_t)); \
			for (GLsizei i = 0; i < count - 1; i++) { \
				ptr[i * 2] = src[i]; \
				ptr[i * 2 + 1] = src[i + 1]; \
			} \
			ptr[(count - 1) * 2] = src[count - 1]; \
			ptr[(count - 1) * 2 + 1] = src[0]; \
			count = count * 2; \
			break; \
		default: \
			ptr = gpu_alloc_mapped_temp(count * sizeof(type_t)); \
			vgl_fast_memcpy(ptr, src, count * sizeof(type_t)); \
			break; \
		} \
	}
#else
#define setup_elements_indices(type_t) \
	type_t *ptr; \
	if (gpu_buf != NULL && !prim_is_non_native) { \
		ptr = src; \
		gpu_buf->last_frame = vgl_framecount; \
	} else { \
		switch (mode) { \
		case GL_QUADS: \
			ptr = gpu_alloc_mapped_temp(count * 3 * sizeof(type_t)); \
			for (GLsizei i = 0; i < count / 4; i++) { \
				ptr[i * 6] = src[i * 4]; \
				ptr[i * 6 + 1] = src[i * 4 + 1]; \
				ptr[i * 6 + 2] = src[i * 4 + 3]; \
				ptr[i * 6 + 3] = src[i * 4 + 1]; \
				ptr[i * 6 + 4] = src[i * 4 + 2]; \
				ptr[i * 6 + 5] = src[i * 4 + 3]; \
			} \
			count = (count / 2) * 3; \
			break; \
		case GL_LINE_STRIP: \
			ptr = gpu_alloc_mapped_temp((count - 1) * 2 * sizeof(type_t)); \
			for (GLsizei i = 0; i < count - 1; i++) { \
				ptr[i * 2] = src[i]; \
				ptr[i * 2 + 1] = src[i + 1]; \
			} \
			count = (count - 1) * 2; \
			break; \
		case GL_LINE_LOOP: \
			ptr = gpu_alloc_mapped_temp(count * 2 * sizeof(type_t)); \
			for (GLsizei i = 0; i < count - 1; i++) { \
				ptr[i * 2] = src[i]; \
				ptr[i * 2 + 1] = src[i + 1]; \
			} \
			ptr[(count - 1) * 2] = src[count - 1]; \
			ptr[(count - 1) * 2 + 1] = src[0]; \
			count = count * 2; \
			break; \
		default: \
			ptr = src; \
			break; \
		} \
	}
#endif
]=])
set(HPL2_VITAGL_TYPED_INDEX_MACROS_PATCHED [=[
#ifndef INDICES_DRAW_SPEEDHACK
#define setup_elements_indices(type_t) \
	type_t *typed_src = (type_t *)src; \
	type_t *ptr; \
	if (gpu_buf != NULL && !prim_is_non_native) { \
		ptr = typed_src; \
		gpu_buf->last_frame = vgl_framecount; \
	} else { \
		switch (mode) { \
		case GL_QUADS: \
			ptr = gpu_alloc_mapped_temp(count * 3 * sizeof(type_t)); \
			for (GLsizei i = 0; i < count / 4; i++) { \
				ptr[i * 6] = typed_src[i * 4]; \
				ptr[i * 6 + 1] = typed_src[i * 4 + 1]; \
				ptr[i * 6 + 2] = typed_src[i * 4 + 3]; \
				ptr[i * 6 + 3] = typed_src[i * 4 + 1]; \
				ptr[i * 6 + 4] = typed_src[i * 4 + 2]; \
				ptr[i * 6 + 5] = typed_src[i * 4 + 3]; \
			} \
			count = (count / 2) * 3; \
			break; \
		case GL_LINE_STRIP: \
			ptr = gpu_alloc_mapped_temp((count - 1) * 2 * sizeof(type_t)); \
			for (GLsizei i = 0; i < count - 1; i++) { \
				ptr[i * 2] = typed_src[i]; \
				ptr[i * 2 + 1] = typed_src[i + 1]; \
			} \
			count = (count - 1) * 2; \
			break; \
		case GL_LINE_LOOP: \
			ptr = gpu_alloc_mapped_temp(count * 2 * sizeof(type_t)); \
			for (GLsizei i = 0; i < count - 1; i++) { \
				ptr[i * 2] = typed_src[i]; \
				ptr[i * 2 + 1] = typed_src[i + 1]; \
			} \
			ptr[(count - 1) * 2] = typed_src[count - 1]; \
			ptr[(count - 1) * 2 + 1] = typed_src[0]; \
			count = count * 2; \
			break; \
		default: \
			ptr = gpu_alloc_mapped_temp(count * sizeof(type_t)); \
			vgl_fast_memcpy(ptr, typed_src, count * sizeof(type_t)); \
			break; \
		} \
	}
#else
#define setup_elements_indices(type_t) \
	type_t *typed_src = (type_t *)src; \
	type_t *ptr; \
	if (gpu_buf != NULL && !prim_is_non_native) { \
		ptr = typed_src; \
		gpu_buf->last_frame = vgl_framecount; \
	} else { \
		switch (mode) { \
		case GL_QUADS: \
			ptr = gpu_alloc_mapped_temp(count * 3 * sizeof(type_t)); \
			for (GLsizei i = 0; i < count / 4; i++) { \
				ptr[i * 6] = typed_src[i * 4]; \
				ptr[i * 6 + 1] = typed_src[i * 4 + 1]; \
				ptr[i * 6 + 2] = typed_src[i * 4 + 3]; \
				ptr[i * 6 + 3] = typed_src[i * 4 + 1]; \
				ptr[i * 6 + 4] = typed_src[i * 4 + 2]; \
				ptr[i * 6 + 5] = typed_src[i * 4 + 3]; \
			} \
			count = (count / 2) * 3; \
			break; \
		case GL_LINE_STRIP: \
			ptr = gpu_alloc_mapped_temp((count - 1) * 2 * sizeof(type_t)); \
			for (GLsizei i = 0; i < count - 1; i++) { \
				ptr[i * 2] = typed_src[i]; \
				ptr[i * 2 + 1] = typed_src[i + 1]; \
			} \
			count = (count - 1) * 2; \
			break; \
		case GL_LINE_LOOP: \
			ptr = gpu_alloc_mapped_temp(count * 2 * sizeof(type_t)); \
			for (GLsizei i = 0; i < count - 1; i++) { \
				ptr[i * 2] = typed_src[i]; \
				ptr[i * 2 + 1] = typed_src[i + 1]; \
			} \
			ptr[(count - 1) * 2] = typed_src[count - 1]; \
			ptr[(count - 1) * 2 + 1] = typed_src[0]; \
			count = count * 2; \
			break; \
		default: \
			ptr = typed_src; \
			break; \
		} \
	}
#endif
]=])
string(FIND "${HPL2_VITAGL_DRAW_CONTENT}"
    "${HPL2_VITAGL_TYPED_INDEX_MACROS_ORIGINAL}"
    HPL2_VITAGL_TYPED_INDEX_MACROS_ORIGINAL_POS)
string(FIND "${HPL2_VITAGL_DRAW_CONTENT}"
    "${HPL2_VITAGL_TYPED_INDEX_MACROS_PATCHED}"
    HPL2_VITAGL_TYPED_INDEX_MACROS_PATCHED_POS)
if(NOT HPL2_VITAGL_TYPED_INDEX_MACROS_ORIGINAL_POS EQUAL -1)
    if(NOT HPL2_VITAGL_TYPED_INDEX_MACROS_PATCHED_POS EQUAL -1)
        message(FATAL_ERROR
            "Pinned vitaGL contains both typed and untyped element-conversion macros")
    endif()
    string(REPLACE "${HPL2_VITAGL_TYPED_INDEX_MACROS_ORIGINAL}"
        "${HPL2_VITAGL_TYPED_INDEX_MACROS_PATCHED}"
        HPL2_VITAGL_DRAW_CONTENT "${HPL2_VITAGL_DRAW_CONTENT}")
    message(STATUS
        "Patched pinned vitaGL typed non-native element conversion")
elseif(HPL2_VITAGL_TYPED_INDEX_MACROS_PATCHED_POS EQUAL -1)
    message(FATAL_ERROR
        "Pinned vitaGL element-conversion macros changed; refusing an unsafe patch")
endif()

# Both speed-hack variants must acquire the typed view and use it for every
# converted read.  The separate 8-bit converter deliberately keeps reading
# src after glDrawElements has expanded it to uint16_t storage.
set(HPL2_VITAGL_TYPED_INDEX_VIEW
    "type_t *typed_src = (type_t *)src;")
string(FIND "${HPL2_VITAGL_DRAW_CONTENT}"
    "${HPL2_VITAGL_TYPED_INDEX_VIEW}"
    HPL2_VITAGL_TYPED_INDEX_VIEW_FIRST_POS)
string(LENGTH "${HPL2_VITAGL_TYPED_INDEX_VIEW}"
    HPL2_VITAGL_TYPED_INDEX_VIEW_LENGTH)
if(HPL2_VITAGL_TYPED_INDEX_VIEW_FIRST_POS EQUAL -1)
    message(FATAL_ERROR
        "Pinned vitaGL must define exactly two typed element-source views")
endif()
math(EXPR HPL2_VITAGL_TYPED_INDEX_VIEW_AFTER_FIRST_POS
    "${HPL2_VITAGL_TYPED_INDEX_VIEW_FIRST_POS} + ${HPL2_VITAGL_TYPED_INDEX_VIEW_LENGTH}")
string(SUBSTRING "${HPL2_VITAGL_DRAW_CONTENT}"
    ${HPL2_VITAGL_TYPED_INDEX_VIEW_AFTER_FIRST_POS} -1
    HPL2_VITAGL_TYPED_INDEX_VIEW_AFTER_FIRST)
string(FIND "${HPL2_VITAGL_TYPED_INDEX_VIEW_AFTER_FIRST}"
    "${HPL2_VITAGL_TYPED_INDEX_VIEW}"
    HPL2_VITAGL_TYPED_INDEX_VIEW_SECOND_POS)
if(HPL2_VITAGL_TYPED_INDEX_VIEW_SECOND_POS EQUAL -1)
    message(FATAL_ERROR
        "Pinned vitaGL must define exactly two typed element-source views")
endif()
math(EXPR HPL2_VITAGL_TYPED_INDEX_VIEW_AFTER_SECOND_POS
    "${HPL2_VITAGL_TYPED_INDEX_VIEW_SECOND_POS} + ${HPL2_VITAGL_TYPED_INDEX_VIEW_LENGTH}")
string(SUBSTRING "${HPL2_VITAGL_TYPED_INDEX_VIEW_AFTER_FIRST}"
    ${HPL2_VITAGL_TYPED_INDEX_VIEW_AFTER_SECOND_POS} -1
    HPL2_VITAGL_TYPED_INDEX_VIEW_AFTER_SECOND)
string(FIND "${HPL2_VITAGL_TYPED_INDEX_VIEW_AFTER_SECOND}"
    "${HPL2_VITAGL_TYPED_INDEX_VIEW}"
    HPL2_VITAGL_TYPED_INDEX_VIEW_THIRD_POS)
if(NOT HPL2_VITAGL_TYPED_INDEX_VIEW_THIRD_POS EQUAL -1)
    message(FATAL_ERROR
        "Pinned vitaGL must define exactly two typed element-source views")
endif()
foreach(HPL2_VITAGL_TYPED_INDEX_REQUIRED IN ITEMS
        "ptr[i * 6] = typed_src[i * 4];"
        "ptr[i * 2] = typed_src[i];"
        "ptr[(count - 1) * 2] = typed_src[count - 1];"
        "vgl_fast_memcpy(ptr, typed_src, count * sizeof(type_t));"
        "#define setup_8bit_elements_indices()")
    string(FIND "${HPL2_VITAGL_DRAW_CONTENT}"
        "${HPL2_VITAGL_TYPED_INDEX_REQUIRED}"
        HPL2_VITAGL_TYPED_INDEX_REQUIRED_POS)
    if(HPL2_VITAGL_TYPED_INDEX_REQUIRED_POS EQUAL -1)
        message(FATAL_ERROR
            "Pinned vitaGL typed index-conversion anchor is missing: ${HPL2_VITAGL_TYPED_INDEX_REQUIRED}")
    endif()
endforeach()

set(HPL2_VITAGL_ARRAY_CALL_ORIGINAL
    "\t\t_glDrawArrays_FixedFunctionIMPL(first, count);")
set(HPL2_VITAGL_ARRAY_CALL_PATCHED
    "\t\tif (!_glDrawArrays_FixedFunctionIMPL(first, count)) {\n\t\t\trestore_polygon_mode(gxm_p);\n\t\t\treturn;\n\t\t}")
string(FIND "${HPL2_VITAGL_DRAW_CONTENT}"
    "${HPL2_VITAGL_ARRAY_CALL_ORIGINAL}"
    HPL2_VITAGL_ARRAY_CALL_ORIGINAL_POS)
string(FIND "${HPL2_VITAGL_DRAW_CONTENT}"
    "${HPL2_VITAGL_ARRAY_CALL_PATCHED}"
    HPL2_VITAGL_ARRAY_CALL_PATCHED_POS)
if(NOT HPL2_VITAGL_ARRAY_CALL_ORIGINAL_POS EQUAL -1)
    if(NOT HPL2_VITAGL_ARRAY_CALL_PATCHED_POS EQUAL -1)
        message(FATAL_ERROR
            "Pinned vitaGL contains conflicting outer FFP array calls")
    endif()
    string(REPLACE "${HPL2_VITAGL_ARRAY_CALL_ORIGINAL}"
        "${HPL2_VITAGL_ARRAY_CALL_PATCHED}"
        HPL2_VITAGL_DRAW_CONTENT "${HPL2_VITAGL_DRAW_CONTENT}")
elseif(HPL2_VITAGL_ARRAY_CALL_PATCHED_POS EQUAL -1)
    message(FATAL_ERROR
        "Pinned vitaGL outer FFP array call changed; refusing an unsafe patch")
endif()

set(HPL2_VITAGL_ELEMENT_CALL_ARGS_1
    "src, count, 0, 0, type != GL_UNSIGNED_INT ? SCE_GXM_INDEX_SOURCE_INDEX_16BIT : SCE_GXM_INDEX_SOURCE_INDEX_32BIT")
set(HPL2_VITAGL_ELEMENT_CALL_ARGS_2
    "src, count, 0, baseVertex, type == GL_UNSIGNED_SHORT ? SCE_GXM_INDEX_SOURCE_INDEX_16BIT : SCE_GXM_INDEX_SOURCE_INDEX_32BIT")
set(HPL2_VITAGL_ELEMENT_CALL_ARGS_3
    "src, count, end + 1, 0, type == GL_UNSIGNED_SHORT ? SCE_GXM_INDEX_SOURCE_INDEX_16BIT : SCE_GXM_INDEX_SOURCE_INDEX_32BIT")
set(HPL2_VITAGL_ELEMENT_CALL_ARGS_4
    "src, count, end + baseVertex + 1, baseVertex, type == GL_UNSIGNED_SHORT ? SCE_GXM_INDEX_SOURCE_INDEX_16BIT : SCE_GXM_INDEX_SOURCE_INDEX_32BIT")
foreach(HPL2_VITAGL_ELEMENT_CALL_INDEX RANGE 1 4)
    set(HPL2_VITAGL_ELEMENT_CALL_ARGS
        "${HPL2_VITAGL_ELEMENT_CALL_ARGS_${HPL2_VITAGL_ELEMENT_CALL_INDEX}}")
    set(HPL2_VITAGL_ELEMENT_CALL_ORIGINAL
        "\t\t_glDrawElements_FixedFunctionIMPL(${HPL2_VITAGL_ELEMENT_CALL_ARGS});")
    set(HPL2_VITAGL_ELEMENT_CALL_PATCHED
        "\t\tif (!_glDrawElements_FixedFunctionIMPL(${HPL2_VITAGL_ELEMENT_CALL_ARGS})) {\n\t\t\trestore_polygon_mode(gxm_p);\n\t\t\treturn;\n\t\t}")
    string(FIND "${HPL2_VITAGL_DRAW_CONTENT}"
        "${HPL2_VITAGL_ELEMENT_CALL_ORIGINAL}"
        HPL2_VITAGL_ELEMENT_CALL_ORIGINAL_POS)
    string(FIND "${HPL2_VITAGL_DRAW_CONTENT}"
        "${HPL2_VITAGL_ELEMENT_CALL_PATCHED}"
        HPL2_VITAGL_ELEMENT_CALL_PATCHED_POS)
    if(NOT HPL2_VITAGL_ELEMENT_CALL_ORIGINAL_POS EQUAL -1)
        if(NOT HPL2_VITAGL_ELEMENT_CALL_PATCHED_POS EQUAL -1)
            message(FATAL_ERROR
                "Pinned vitaGL contains conflicting outer FFP element call ${HPL2_VITAGL_ELEMENT_CALL_INDEX}")
        endif()
        string(REPLACE "${HPL2_VITAGL_ELEMENT_CALL_ORIGINAL}"
            "${HPL2_VITAGL_ELEMENT_CALL_PATCHED}"
            HPL2_VITAGL_DRAW_CONTENT "${HPL2_VITAGL_DRAW_CONTENT}")
    elseif(HPL2_VITAGL_ELEMENT_CALL_PATCHED_POS EQUAL -1)
        message(FATAL_ERROR
            "Pinned vitaGL outer FFP element call ${HPL2_VITAGL_ELEMENT_CALL_INDEX} changed")
    endif()
endforeach()

# gl_primitive_to_gxm may temporarily change polygon state for lines/points.
# Restore it on every fixed-function early exit after that translation, not
# only on compiler failure.
set(HPL2_VITAGL_MISSING_POSITION_ORIGINAL
    "\t\tif (!(ffp_vertex_attrib_state & (1 << 0)))\n\t\t\treturn;")
set(HPL2_VITAGL_MISSING_POSITION_PATCHED
    "\t\tif (!(ffp_vertex_attrib_state & (1 << 0))) {\n\t\t\trestore_polygon_mode(gxm_p);\n\t\t\treturn;\n\t\t}")
string(FIND "${HPL2_VITAGL_DRAW_CONTENT}"
    "${HPL2_VITAGL_MISSING_POSITION_ORIGINAL}"
    HPL2_VITAGL_MISSING_POSITION_ORIGINAL_POS)
string(FIND "${HPL2_VITAGL_DRAW_CONTENT}"
    "${HPL2_VITAGL_MISSING_POSITION_PATCHED}"
    HPL2_VITAGL_MISSING_POSITION_PATCHED_POS)
if(NOT HPL2_VITAGL_MISSING_POSITION_ORIGINAL_POS EQUAL -1)
    if(NOT HPL2_VITAGL_MISSING_POSITION_PATCHED_POS EQUAL -1)
        message(FATAL_ERROR
            "Pinned vitaGL contains mixed missing-position state guards")
    endif()
    string(REPLACE "${HPL2_VITAGL_MISSING_POSITION_ORIGINAL}"
        "${HPL2_VITAGL_MISSING_POSITION_PATCHED}"
        HPL2_VITAGL_DRAW_CONTENT "${HPL2_VITAGL_DRAW_CONTENT}")
elseif(HPL2_VITAGL_MISSING_POSITION_PATCHED_POS EQUAL -1)
    message(FATAL_ERROR
        "Pinned vitaGL missing-position state guard changed")
endif()

set(HPL2_VITAGL_INVALID_OBJECT_TEXTURE_ORIGINAL
    "\t\t\tif (texture_slots[tex_unit->tex_id[0]].status != TEX_VALID)\n\t\t\t\treturn;")
set(HPL2_VITAGL_INVALID_OBJECT_TEXTURE_PATCHED
    "\t\t\tif (texture_slots[tex_unit->tex_id[0]].status != TEX_VALID) {\n\t\t\t\trestore_polygon_mode(gxm_p);\n\t\t\t\treturn;\n\t\t\t}")
string(FIND "${HPL2_VITAGL_DRAW_CONTENT}"
    "${HPL2_VITAGL_INVALID_OBJECT_TEXTURE_ORIGINAL}"
    HPL2_VITAGL_INVALID_OBJECT_TEXTURE_ORIGINAL_POS)
string(FIND "${HPL2_VITAGL_DRAW_CONTENT}"
    "${HPL2_VITAGL_INVALID_OBJECT_TEXTURE_PATCHED}"
    HPL2_VITAGL_INVALID_OBJECT_TEXTURE_PATCHED_POS)
if(NOT HPL2_VITAGL_INVALID_OBJECT_TEXTURE_ORIGINAL_POS EQUAL -1)
    if(NOT HPL2_VITAGL_INVALID_OBJECT_TEXTURE_PATCHED_POS EQUAL -1)
        message(FATAL_ERROR
            "Pinned vitaGL contains conflicting invalid-object-texture guards")
    endif()
    string(REPLACE "${HPL2_VITAGL_INVALID_OBJECT_TEXTURE_ORIGINAL}"
        "${HPL2_VITAGL_INVALID_OBJECT_TEXTURE_PATCHED}"
        HPL2_VITAGL_DRAW_CONTENT "${HPL2_VITAGL_DRAW_CONTENT}")
elseif(HPL2_VITAGL_INVALID_OBJECT_TEXTURE_PATCHED_POS EQUAL -1)
    message(FATAL_ERROR
        "Pinned vitaGL invalid-object-texture guard changed")
endif()

set(HPL2_VITAGL_OBJECT_DRAW_ORIGINAL
    "\t\treload_ffp_shaders(NULL, NULL, SCE_GXM_INDEX_SOURCE_INDEX_16BIT);\n\t\tif (ffp_vertex_attrib_state & (1 << FFP_ATTRIB_TEX0)) {")
set(HPL2_VITAGL_OBJECT_DRAW_LEGACY
    "\t\tif (!reload_ffp_shaders(NULL, NULL, SCE_GXM_INDEX_SOURCE_INDEX_16BIT))\n\t\t\treturn;\n\t\tif (ffp_vertex_attrib_state & (1 << FFP_ATTRIB_TEX0)) {")
set(HPL2_VITAGL_OBJECT_DRAW_PATCHED
    "\t\tif (!reload_ffp_shaders(NULL, NULL, SCE_GXM_INDEX_SOURCE_INDEX_16BIT)) {\n\t\t\trestore_polygon_mode(gxm_p);\n\t\t\treturn;\n\t\t}\n\t\tif (ffp_vertex_attrib_state & (1 << FFP_ATTRIB_TEX0)) {")
string(FIND "${HPL2_VITAGL_DRAW_CONTENT}"
    "${HPL2_VITAGL_OBJECT_DRAW_ORIGINAL}"
    HPL2_VITAGL_OBJECT_DRAW_ORIGINAL_POS)
string(FIND "${HPL2_VITAGL_DRAW_CONTENT}"
    "${HPL2_VITAGL_OBJECT_DRAW_LEGACY}"
    HPL2_VITAGL_OBJECT_DRAW_LEGACY_POS)
string(FIND "${HPL2_VITAGL_DRAW_CONTENT}"
    "${HPL2_VITAGL_OBJECT_DRAW_PATCHED}"
    HPL2_VITAGL_OBJECT_DRAW_PATCHED_POS)
if(NOT HPL2_VITAGL_OBJECT_DRAW_ORIGINAL_POS EQUAL -1)
    if(NOT HPL2_VITAGL_OBJECT_DRAW_LEGACY_POS EQUAL -1 OR
            NOT HPL2_VITAGL_OBJECT_DRAW_PATCHED_POS EQUAL -1)
        message(FATAL_ERROR
            "Pinned vitaGL contains conflicting object-draw anchors")
    endif()
    string(REPLACE "${HPL2_VITAGL_OBJECT_DRAW_ORIGINAL}"
        "${HPL2_VITAGL_OBJECT_DRAW_PATCHED}"
        HPL2_VITAGL_DRAW_CONTENT "${HPL2_VITAGL_DRAW_CONTENT}")
    file(WRITE "${HPL2_VITAGL_DRAW_SOURCE}" "${HPL2_VITAGL_DRAW_CONTENT}")
    message(STATUS "Patched pinned vitaGL FFP compile failure handling")
elseif(NOT HPL2_VITAGL_OBJECT_DRAW_LEGACY_POS EQUAL -1)
    if(NOT HPL2_VITAGL_OBJECT_DRAW_PATCHED_POS EQUAL -1)
        message(FATAL_ERROR
            "Pinned vitaGL contains both leaking and restored object-draw guards")
    endif()
    string(REPLACE "${HPL2_VITAGL_OBJECT_DRAW_LEGACY}"
        "${HPL2_VITAGL_OBJECT_DRAW_PATCHED}"
        HPL2_VITAGL_DRAW_CONTENT "${HPL2_VITAGL_DRAW_CONTENT}")
    file(WRITE "${HPL2_VITAGL_DRAW_SOURCE}" "${HPL2_VITAGL_DRAW_CONTENT}")
    message(STATUS "Completed pinned vitaGL FFP draw-failure propagation")
elseif(HPL2_VITAGL_OBJECT_DRAW_PATCHED_POS EQUAL -1)
    message(FATAL_ERROR
        "Pinned vitaGL object-draw anchor changed; refusing an unsafe patch")
endif()
file(WRITE "${HPL2_VITAGL_DRAW_SOURCE}" "${HPL2_VITAGL_DRAW_CONTENT}")

# init_gxm already attempts to start vitaShaRK. Export a read-only query so the
# engine can fail with an actionable path before either custom or fixed-
# function shader generation sees a missing runtime compiler. Never call
# start_shader_compiler a second time from the engine.
set(HPL2_VITAGL_GXM_SOURCE
    "${HPL2_VITAGL_SOURCE_DIR}/source/gxm.c")
set(HPL2_VITAGL_PUBLIC_HEADER
    "${HPL2_VITAGL_SOURCE_DIR}/source/vitaGL.h")
foreach(HPL2_VITAGL_QUERY_FILE IN ITEMS
        "${HPL2_VITAGL_GXM_SOURCE}" "${HPL2_VITAGL_PUBLIC_HEADER}")
    if(NOT EXISTS "${HPL2_VITAGL_QUERY_FILE}")
        message(FATAL_ERROR
            "Pinned vitaGL compiler-query input is missing: ${HPL2_VITAGL_QUERY_FILE}")
    endif()
endforeach()

file(READ "${HPL2_VITAGL_GXM_SOURCE}" HPL2_VITAGL_GXM_CONTENT)
set(HPL2_VITAGL_QUERY_IMPL_ORIGINAL [=[
	return is_shark_online;
}

void init_gxm(void) {
]=])
set(HPL2_VITAGL_QUERY_IMPL_PATCHED [=[
	return is_shark_online;
}

GLboolean hpl2VglIsRuntimeShaderCompilerReady(void) {
	return is_shark_online;
}

void init_gxm(void) {
]=])
string(FIND "${HPL2_VITAGL_GXM_CONTENT}"
    "${HPL2_VITAGL_QUERY_IMPL_ORIGINAL}" HPL2_VITAGL_QUERY_IMPL_ORIGINAL_POS)
string(FIND "${HPL2_VITAGL_GXM_CONTENT}"
    "${HPL2_VITAGL_QUERY_IMPL_PATCHED}" HPL2_VITAGL_QUERY_IMPL_PATCHED_POS)
if(NOT HPL2_VITAGL_QUERY_IMPL_PATCHED_POS EQUAL -1)
    # Already patched by an earlier configure in this build tree.
elseif(NOT HPL2_VITAGL_QUERY_IMPL_ORIGINAL_POS EQUAL -1)
    string(REPLACE "${HPL2_VITAGL_QUERY_IMPL_ORIGINAL}"
        "${HPL2_VITAGL_QUERY_IMPL_PATCHED}" HPL2_VITAGL_GXM_CONTENT
        "${HPL2_VITAGL_GXM_CONTENT}")
    file(WRITE "${HPL2_VITAGL_GXM_SOURCE}" "${HPL2_VITAGL_GXM_CONTENT}")
    message(STATUS "Patched pinned vitaGL runtime shader compiler query")
else()
    message(FATAL_ERROR
        "Pinned vitaGL compiler-query implementation anchor changed")
endif()

file(READ "${HPL2_VITAGL_PUBLIC_HEADER}" HPL2_VITAGL_HEADER_CONTENT)
set(HPL2_VITAGL_QUERY_DECL_ORIGINAL [=[
void vglSetupRuntimeShaderCompiler(shark_opt opt_level, int32_t use_fastmath, int32_t use_fastprecision, int32_t use_fastint);
]=])
set(HPL2_VITAGL_QUERY_DECL_PATCHED [=[
void vglSetupRuntimeShaderCompiler(shark_opt opt_level, int32_t use_fastmath, int32_t use_fastprecision, int32_t use_fastint);

// HPL2 pinned-r1430 integration: query init_gxm's vitaShaRK result.
GLboolean hpl2VglIsRuntimeShaderCompilerReady(void);
]=])
string(FIND "${HPL2_VITAGL_HEADER_CONTENT}"
    "${HPL2_VITAGL_QUERY_DECL_ORIGINAL}" HPL2_VITAGL_QUERY_DECL_ORIGINAL_POS)
string(FIND "${HPL2_VITAGL_HEADER_CONTENT}"
    "${HPL2_VITAGL_QUERY_DECL_PATCHED}" HPL2_VITAGL_QUERY_DECL_PATCHED_POS)
if(NOT HPL2_VITAGL_QUERY_DECL_PATCHED_POS EQUAL -1)
    # Already patched by an earlier configure in this build tree.
elseif(NOT HPL2_VITAGL_QUERY_DECL_ORIGINAL_POS EQUAL -1)
    string(REPLACE "${HPL2_VITAGL_QUERY_DECL_ORIGINAL}"
        "${HPL2_VITAGL_QUERY_DECL_PATCHED}" HPL2_VITAGL_HEADER_CONTENT
        "${HPL2_VITAGL_HEADER_CONTENT}")
    file(WRITE "${HPL2_VITAGL_PUBLIC_HEADER}"
        "${HPL2_VITAGL_HEADER_CONTENT}")
    message(STATUS "Patched pinned vitaGL compiler-query declaration")
else()
    message(FATAL_ERROR
        "Pinned vitaGL compiler-query declaration anchor changed")
endif()

file(READ "${HPL2_VITAGL_GXM_SOURCE}" HPL2_VITAGL_GXM_PATCHED_CONTENT)
file(READ "${HPL2_VITAGL_PUBLIC_HEADER}" HPL2_VITAGL_HEADER_PATCHED_CONTENT)
string(REGEX MATCHALL "hpl2VglIsRuntimeShaderCompilerReady"
    HPL2_VITAGL_QUERY_IMPL_MATCHES "${HPL2_VITAGL_GXM_PATCHED_CONTENT}")
string(REGEX MATCHALL "hpl2VglIsRuntimeShaderCompilerReady"
    HPL2_VITAGL_QUERY_DECL_MATCHES "${HPL2_VITAGL_HEADER_PATCHED_CONTENT}")
list(LENGTH HPL2_VITAGL_QUERY_IMPL_MATCHES HPL2_VITAGL_QUERY_IMPL_COUNT)
list(LENGTH HPL2_VITAGL_QUERY_DECL_MATCHES HPL2_VITAGL_QUERY_DECL_COUNT)
if(NOT HPL2_VITAGL_QUERY_IMPL_COUNT EQUAL 1 OR
        NOT HPL2_VITAGL_QUERY_DECL_COUNT EQUAL 1)
    message(FATAL_ERROR
        "Pinned vitaGL runtime compiler query was not patched exactly once")
endif()

# Compressed 2D mip uploads use the transfer engine, but the next mip can
# immediately grow the same backing allocation.  Wait for the upload before
# that allocation can be moved or released.  This is a loading-time barrier,
# not a per-frame synchronization point.
set(HPL2_VITAGL_GPU_UTILS_SOURCE
    "${HPL2_VITAGL_SOURCE_DIR}/source/utils/gpu_utils.c")
if(NOT EXISTS "${HPL2_VITAGL_GPU_UTILS_SOURCE}")
    message(FATAL_ERROR
        "Pinned vitaGL compressed-texture source is missing")
endif()
file(READ "${HPL2_VITAGL_GPU_UTILS_SOURCE}" HPL2_VITAGL_GPU_UTILS_CONTENT)
set(HPL2_VITAGL_COMPRESSED_UPLOAD_FUNCTION
    "void gpu_alloc_compressed_texture(int32_t mip_level")
set(HPL2_VITAGL_COMPRESSED_UPLOAD_NEXT "\nvoid gpu_alloc_mipmaps(")
string(FIND "${HPL2_VITAGL_GPU_UTILS_CONTENT}"
    "${HPL2_VITAGL_COMPRESSED_UPLOAD_FUNCTION}"
    HPL2_VITAGL_COMPRESSED_UPLOAD_BEGIN)
string(FIND "${HPL2_VITAGL_GPU_UTILS_CONTENT}"
    "${HPL2_VITAGL_COMPRESSED_UPLOAD_NEXT}"
    HPL2_VITAGL_COMPRESSED_UPLOAD_END)
if(HPL2_VITAGL_COMPRESSED_UPLOAD_BEGIN EQUAL -1 OR
        HPL2_VITAGL_COMPRESSED_UPLOAD_END EQUAL -1 OR
        NOT HPL2_VITAGL_COMPRESSED_UPLOAD_BEGIN LESS
            HPL2_VITAGL_COMPRESSED_UPLOAD_END)
    message(FATAL_ERROR
        "Pinned vitaGL compressed-texture function boundaries changed")
endif()
math(EXPR HPL2_VITAGL_COMPRESSED_UPLOAD_LENGTH
    "${HPL2_VITAGL_COMPRESSED_UPLOAD_END} - ${HPL2_VITAGL_COMPRESSED_UPLOAD_BEGIN}")
string(SUBSTRING "${HPL2_VITAGL_GPU_UTILS_CONTENT}"
    ${HPL2_VITAGL_COMPRESSED_UPLOAD_BEGIN}
    ${HPL2_VITAGL_COMPRESSED_UPLOAD_LENGTH}
    HPL2_VITAGL_COMPRESSED_UPLOAD_CONTENT)

set(HPL2_VITAGL_COMPRESSED_UPLOAD_ORIGINAL [=[
				}
			}
		} else {
			vgl_memset(mip_data, 0, mip_size);
]=])
set(HPL2_VITAGL_COMPRESSED_UPLOAD_PATCHED [=[
				}
				// HPL2: mip storage may be reallocated by the next upload.
				sceGxmTransferFinish();
			}
		} else {
			vgl_memset(mip_data, 0, mip_size);
]=])
string(FIND "${HPL2_VITAGL_COMPRESSED_UPLOAD_CONTENT}"
    "${HPL2_VITAGL_COMPRESSED_UPLOAD_ORIGINAL}"
    HPL2_VITAGL_COMPRESSED_UPLOAD_ORIGINAL_POS)
string(FIND "${HPL2_VITAGL_COMPRESSED_UPLOAD_CONTENT}"
    "${HPL2_VITAGL_COMPRESSED_UPLOAD_PATCHED}"
    HPL2_VITAGL_COMPRESSED_UPLOAD_PATCHED_POS)
if(NOT HPL2_VITAGL_COMPRESSED_UPLOAD_PATCHED_POS EQUAL -1)
    if(NOT HPL2_VITAGL_COMPRESSED_UPLOAD_ORIGINAL_POS EQUAL -1)
        message(FATAL_ERROR
            "Pinned vitaGL has mixed compressed-upload synchronization")
    endif()
elseif(NOT HPL2_VITAGL_COMPRESSED_UPLOAD_ORIGINAL_POS EQUAL -1)
    string(REPLACE "${HPL2_VITAGL_COMPRESSED_UPLOAD_ORIGINAL}"
        "${HPL2_VITAGL_COMPRESSED_UPLOAD_PATCHED}"
        HPL2_VITAGL_COMPRESSED_UPLOAD_PATCHED_FUNCTION
        "${HPL2_VITAGL_COMPRESSED_UPLOAD_CONTENT}")
    string(REPLACE "${HPL2_VITAGL_COMPRESSED_UPLOAD_CONTENT}"
        "${HPL2_VITAGL_COMPRESSED_UPLOAD_PATCHED_FUNCTION}"
        HPL2_VITAGL_GPU_UTILS_CONTENT
        "${HPL2_VITAGL_GPU_UTILS_CONTENT}")
    file(WRITE "${HPL2_VITAGL_GPU_UTILS_SOURCE}"
        "${HPL2_VITAGL_GPU_UTILS_CONTENT}")
    set(HPL2_VITAGL_COMPRESSED_UPLOAD_CONTENT
        "${HPL2_VITAGL_COMPRESSED_UPLOAD_PATCHED_FUNCTION}")
    message(STATUS
        "Synchronized pinned vitaGL compressed mip uploads")
else()
    message(FATAL_ERROR
        "Pinned vitaGL compressed-upload completion anchor changed")
endif()
string(REGEX MATCHALL "HPL2: mip storage may be reallocated"
    HPL2_VITAGL_COMPRESSED_UPLOAD_MARKERS
    "${HPL2_VITAGL_COMPRESSED_UPLOAD_CONTENT}")
list(LENGTH HPL2_VITAGL_COMPRESSED_UPLOAD_MARKERS
    HPL2_VITAGL_COMPRESSED_UPLOAD_MARKER_COUNT)
if(NOT HPL2_VITAGL_COMPRESSED_UPLOAD_MARKER_COUNT EQUAL 1)
    message(FATAL_ERROR
        "Pinned vitaGL compressed-upload synchronization was not applied exactly once")
endif()

# Vita3K's transfer implementation does not reproduce the Vita's compressed
# block swizzle reliably for the DDS textures used by HPL2.  vitaGL already
# ships deterministic CPU fallbacks for those same formats; select them for
# BC1 and BC2/3/5 uploads.  This also avoids relying on an asynchronous
# transfer while a mip chain is being grown.  Other compressed formats keep
# their upstream transfer paths.
set(HPL2_VITAGL_COMPRESSED_UPLOAD_BEFORE_CPU_SWIZZLE
    "${HPL2_VITAGL_COMPRESSED_UPLOAD_CONTENT}")
set(HPL2_VITAGL_BC16_TRANSFER_ORIGINAL [=[
				case SCE_GXM_TEXTURE_FORMAT_UBC2_ABGR:
				case SCE_GXM_TEXTURE_FORMAT_UBC3_ABGR:
				case SCE_GXM_TEXTURE_FORMAT_UBC5_GR:
					if (aligned_width == w && aligned_height == h && h <= 2048 && w <= 2048) {
]=])
set(HPL2_VITAGL_BC16_TRANSFER_PATCHED [=[
				case SCE_GXM_TEXTURE_FORMAT_UBC2_ABGR:
				case SCE_GXM_TEXTURE_FORMAT_UBC3_ABGR:
				case SCE_GXM_TEXTURE_FORMAT_UBC5_GR:
					// HPL2: use deterministic CPU swizzling for 16-byte BC blocks.
					if (GL_FALSE) {
]=])
set(HPL2_VITAGL_BC8_TRANSFER_ORIGINAL [=[
				default:
					if (aligned_width == w && aligned_height == h && h <= 2048) {
]=])
set(HPL2_VITAGL_BC8_TRANSFER_PATCHED [=[
				default:
					// HPL2: use deterministic CPU swizzling for 8-byte BC blocks.
					if (GL_FALSE) {
]=])

foreach(HPL2_VITAGL_BC_WIDTH IN ITEMS BC16 BC8)
    string(FIND "${HPL2_VITAGL_COMPRESSED_UPLOAD_CONTENT}"
        "${HPL2_VITAGL_${HPL2_VITAGL_BC_WIDTH}_TRANSFER_ORIGINAL}"
        HPL2_VITAGL_BC_TRANSFER_ORIGINAL_POS)
    string(FIND "${HPL2_VITAGL_COMPRESSED_UPLOAD_CONTENT}"
        "${HPL2_VITAGL_${HPL2_VITAGL_BC_WIDTH}_TRANSFER_PATCHED}"
        HPL2_VITAGL_BC_TRANSFER_PATCHED_POS)
    if(NOT HPL2_VITAGL_BC_TRANSFER_PATCHED_POS EQUAL -1)
        if(NOT HPL2_VITAGL_BC_TRANSFER_ORIGINAL_POS EQUAL -1)
            message(FATAL_ERROR
                "Pinned vitaGL has mixed ${HPL2_VITAGL_BC_WIDTH} upload paths")
        endif()
    elseif(NOT HPL2_VITAGL_BC_TRANSFER_ORIGINAL_POS EQUAL -1)
        string(REPLACE
            "${HPL2_VITAGL_${HPL2_VITAGL_BC_WIDTH}_TRANSFER_ORIGINAL}"
            "${HPL2_VITAGL_${HPL2_VITAGL_BC_WIDTH}_TRANSFER_PATCHED}"
            HPL2_VITAGL_COMPRESSED_UPLOAD_CONTENT
            "${HPL2_VITAGL_COMPRESSED_UPLOAD_CONTENT}")
    else()
        message(FATAL_ERROR
            "Pinned vitaGL ${HPL2_VITAGL_BC_WIDTH} upload anchor changed")
    endif()
endforeach()

if(NOT HPL2_VITAGL_COMPRESSED_UPLOAD_BEFORE_CPU_SWIZZLE STREQUAL
        HPL2_VITAGL_COMPRESSED_UPLOAD_CONTENT)
    file(READ "${HPL2_VITAGL_GPU_UTILS_SOURCE}"
        HPL2_VITAGL_GPU_UTILS_CONTENT)
    string(REPLACE
        "${HPL2_VITAGL_COMPRESSED_UPLOAD_BEFORE_CPU_SWIZZLE}"
        "${HPL2_VITAGL_COMPRESSED_UPLOAD_CONTENT}"
        HPL2_VITAGL_GPU_UTILS_PATCHED_CONTENT
        "${HPL2_VITAGL_GPU_UTILS_CONTENT}")
    if(HPL2_VITAGL_GPU_UTILS_PATCHED_CONTENT STREQUAL
            HPL2_VITAGL_GPU_UTILS_CONTENT)
        message(FATAL_ERROR
            "Pinned vitaGL compressed-upload function replacement failed")
    endif()
    file(WRITE "${HPL2_VITAGL_GPU_UTILS_SOURCE}"
        "${HPL2_VITAGL_GPU_UTILS_PATCHED_CONTENT}")
    message(STATUS
        "Selected deterministic pinned vitaGL BC texture swizzling")
endif()

string(REGEX MATCHALL "HPL2: use deterministic CPU swizzling"
    HPL2_VITAGL_BC_SWIZZLE_MARKERS
    "${HPL2_VITAGL_COMPRESSED_UPLOAD_CONTENT}")
list(LENGTH HPL2_VITAGL_BC_SWIZZLE_MARKERS
    HPL2_VITAGL_BC_SWIZZLE_MARKER_COUNT)
if(NOT HPL2_VITAGL_BC_SWIZZLE_MARKER_COUNT EQUAL 2)
    message(FATAL_ERROR
        "Pinned vitaGL BC CPU swizzle policy was not applied exactly twice")
endif()

# The stream index-source width must match the index format passed to the draw
# call.  The pinned custom-shader path incorrectly changes a U32 draw to U16
# whenever the largest value happens to fit in 16 bits, which makes ordinary
# HPL mesh triangles fetch the wrong vertices.
file(READ "${HPL2_VITAGL_CUSTOM_SHADER_SOURCE}"
    HPL2_VITAGL_CUSTOM_INDEX_CONTENT)
set(HPL2_VITAGL_CUSTOM_INDEX_ORIGINAL [=[
#ifndef INDICES_SPEEDHACK
	// Check if highest index is small enough for 16 bit usage and if so, downgrade to 16 bit vertex sources for faster emitted code
	if (top_idx && top_idx < 0xFFFF) {
		index_type &= ~1;
	}

	if (index_type & 2) { // Instanced draw
]=])
set(HPL2_VITAGL_CUSTOM_INDEX_PATCHED [=[
#ifndef INDICES_SPEEDHACK
	// HPL2: preserve the index width selected by glDrawElements.
	if (index_type & 2) { // Instanced draw
]=])
string(FIND "${HPL2_VITAGL_CUSTOM_INDEX_CONTENT}"
    "${HPL2_VITAGL_CUSTOM_INDEX_ORIGINAL}"
    HPL2_VITAGL_CUSTOM_INDEX_ORIGINAL_POS)
string(FIND "${HPL2_VITAGL_CUSTOM_INDEX_CONTENT}"
    "${HPL2_VITAGL_CUSTOM_INDEX_PATCHED}"
    HPL2_VITAGL_CUSTOM_INDEX_PATCHED_POS)
if(NOT HPL2_VITAGL_CUSTOM_INDEX_PATCHED_POS EQUAL -1)
    if(NOT HPL2_VITAGL_CUSTOM_INDEX_ORIGINAL_POS EQUAL -1)
        message(FATAL_ERROR
            "Pinned vitaGL has mixed custom index-width handling")
    endif()
elseif(NOT HPL2_VITAGL_CUSTOM_INDEX_ORIGINAL_POS EQUAL -1)
    string(REPLACE "${HPL2_VITAGL_CUSTOM_INDEX_ORIGINAL}"
        "${HPL2_VITAGL_CUSTOM_INDEX_PATCHED}"
        HPL2_VITAGL_CUSTOM_INDEX_CONTENT
        "${HPL2_VITAGL_CUSTOM_INDEX_CONTENT}")
    file(WRITE "${HPL2_VITAGL_CUSTOM_SHADER_SOURCE}"
        "${HPL2_VITAGL_CUSTOM_INDEX_CONTENT}")
    message(STATUS
        "Preserved pinned vitaGL custom draw index width")
else()
    message(FATAL_ERROR
        "Pinned vitaGL custom index-width anchor changed")
endif()
string(REGEX MATCHALL
    "HPL2: preserve the index width selected by glDrawElements"
    HPL2_VITAGL_CUSTOM_INDEX_MARKERS
    "${HPL2_VITAGL_CUSTOM_INDEX_CONTENT}")
list(LENGTH HPL2_VITAGL_CUSTOM_INDEX_MARKERS
    HPL2_VITAGL_CUSTOM_INDEX_MARKER_COUNT)
if(NOT HPL2_VITAGL_CUSTOM_INDEX_MARKER_COUNT EQUAL 1)
    message(FATAL_ERROR
        "Pinned vitaGL custom index-width fix was not applied exactly once")
endif()

# STRICT_UNIFORMS_COMPLIANCE gives HPL2 standard non-negative uniform
# locations.  Location zero is valid in OpenGL, but this pinned vitaGL
# revision rejects it in every glUniform entry point.  Correct all entry
# points together and fail closed if the upstream set changes.
file(READ "${HPL2_VITAGL_CUSTOM_SHADER_SOURCE}"
    HPL2_VITAGL_UNIFORM_LOCATION_CONTENT)
set(HPL2_VITAGL_UNIFORM_LOCATION_ORIGINAL
    "if (location == -1 || location == 0)")
set(HPL2_VITAGL_UNIFORM_LOCATION_PATCHED
    "if (location == -1)")
string(REGEX MATCHALL
    "if [(]location == -1 [|][|] location == 0[)]"
    HPL2_VITAGL_UNIFORM_LOCATION_ORIGINAL_MATCHES
    "${HPL2_VITAGL_UNIFORM_LOCATION_CONTENT}")
string(REGEX MATCHALL
    "if [(]location == -1[)]"
    HPL2_VITAGL_UNIFORM_LOCATION_PATCHED_MATCHES
    "${HPL2_VITAGL_UNIFORM_LOCATION_CONTENT}")
list(LENGTH HPL2_VITAGL_UNIFORM_LOCATION_ORIGINAL_MATCHES
    HPL2_VITAGL_UNIFORM_LOCATION_ORIGINAL_COUNT)
list(LENGTH HPL2_VITAGL_UNIFORM_LOCATION_PATCHED_MATCHES
    HPL2_VITAGL_UNIFORM_LOCATION_PATCHED_COUNT)

if(HPL2_VITAGL_UNIFORM_LOCATION_ORIGINAL_COUNT EQUAL 19 AND
        HPL2_VITAGL_UNIFORM_LOCATION_PATCHED_COUNT EQUAL 0)
    string(REPLACE "${HPL2_VITAGL_UNIFORM_LOCATION_ORIGINAL}"
        "${HPL2_VITAGL_UNIFORM_LOCATION_PATCHED}"
        HPL2_VITAGL_UNIFORM_LOCATION_CONTENT
        "${HPL2_VITAGL_UNIFORM_LOCATION_CONTENT}")
    file(WRITE "${HPL2_VITAGL_CUSTOM_SHADER_SOURCE}"
        "${HPL2_VITAGL_UNIFORM_LOCATION_CONTENT}")
    message(STATUS
        "Enabled standards-compliant pinned vitaGL uniform locations")
elseif(NOT HPL2_VITAGL_UNIFORM_LOCATION_ORIGINAL_COUNT EQUAL 0 OR
        NOT HPL2_VITAGL_UNIFORM_LOCATION_PATCHED_COUNT EQUAL 19)
    message(FATAL_ERROR
        "Pinned vitaGL uniform-location entry points changed")
endif()
