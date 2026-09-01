if(NOT DEFINED HPL2_LEGACY_SOURCE_DIR)
    message(FATAL_ERROR "HPL2_LEGACY_SOURCE_DIR was not provided")
endif()

set(_newton_root "${HPL2_LEGACY_SOURCE_DIR}/external/Newton")
set(_newton_types_header "${_newton_root}/core/dgTypes.h")
set(_newton_types_source "${_newton_root}/core/dgTypes.cpp")
set(_newton_threads_header "${_newton_root}/core/dgThreads.h")
set(_newton_threads_source "${_newton_root}/core/dgThreads.cpp")
set(_newton_polygon_soup_builder
    "${_newton_root}/core/dgPolygonSoupBuilder.h")

foreach(_newton_file IN ITEMS
        "${_newton_types_header}"
        "${_newton_types_source}"
        "${_newton_threads_header}"
        "${_newton_threads_source}"
        "${_newton_polygon_soup_builder}")
    if(NOT EXISTS "${_newton_file}")
        message(FATAL_ERROR "Newton source was not found: ${_newton_file}")
    endif()
endforeach()

# Count literal anchors so a dependency update cannot silently leave a partial
# or over-applied patch. This also makes every replacement safe to rerun.
function(_hpl2_count_occurrences _haystack _needle _out_var)
    string(LENGTH "${_needle}" _needle_length)
    if(_needle_length EQUAL 0)
        message(FATAL_ERROR "Cannot count an empty Newton patch anchor")
    endif()
    set(_remaining "${_haystack}")
    set(_count 0)
    while(TRUE)
        string(FIND "${_remaining}" "${_needle}" _position)
        if(_position EQUAL -1)
            break()
        endif()
        math(EXPR _next "${_position} + ${_needle_length}")
        string(SUBSTRING "${_remaining}" ${_next} -1 _remaining)
        math(EXPR _count "${_count} + 1")
    endwhile()
    set(${_out_var} ${_count} PARENT_SCOPE)
endfunction()

function(_hpl2_patch_exact _content_var _original _patched _expected _label)
    set(_content "${${_content_var}}")
    _hpl2_count_occurrences("${_content}" "${_patched}" _patched_count)
    if(_patched_count EQUAL _expected)
        set(${_content_var} "${_content}" PARENT_SCOPE)
        return()
    elseif(NOT _patched_count EQUAL 0)
        message(FATAL_ERROR
            "Newton Vita patch '${_label}' is only partially applied: "
            "expected ${_expected} patched anchors, found ${_patched_count}")
    endif()

    _hpl2_count_occurrences("${_content}" "${_original}" _original_count)
    if(NOT _original_count EQUAL _expected)
        message(FATAL_ERROR
            "Newton Vita patch '${_label}' source drift: expected "
            "${_expected} original anchors, found ${_original_count}")
    endif()
    string(REPLACE "${_original}" "${_patched}" _content "${_content}")
    set(${_content_var} "${_content}" PARENT_SCOPE)
endfunction()

# Newton 2.31 assumes every non-PowerPC target is x86 SIMD-capable. Vita uses
# the scalar implementation until the old Newton SIMD layer has a NEON port.
file(READ "${_newton_types_header}" _types_header)
set(_types_header_original "${_types_header}")
_hpl2_patch_exact(_types_header
    "#if !(defined (__ppc__) || defined (__USE_DOUBLE_PRECISION__) || defined (_SCALAR_ARITHMETIC_ONLY))"
    "#if !(defined (__ppc__) || defined (__vita__) || defined (__USE_DOUBLE_PRECISION__) || defined (_SCALAR_ARITHMETIC_ONLY))"
    1 "disable x86 SIMD")
_hpl2_patch_exact(_types_header
    "#ifdef __linux__\n\t#include <pthread.h>"
    "#if defined (__linux__) || defined (__vita__)\n\t#include <pthread.h>"
    1 "pthread include")
_hpl2_patch_exact(_types_header
    "#if defined (__linux__) || defined (__vita__)\n\t#include <pthread.h>"
    "#if defined (__linux__) || defined (__vita__)\n\t#include <pthread.h>\n\t#if defined (__vita__)\n\t\t#include <semaphore.h>\n\t#endif"
    1 "Vita worker semaphore include")
_hpl2_patch_exact(_types_header
    "#if (defined (__linux__) || defined(__FreeBSD__))"
    "#if (defined (__linux__) || defined(__FreeBSD__) || defined(__vita__))"
    1 "pthread typedefs")
if(NOT _types_header STREQUAL _types_header_original)
    file(WRITE "${_newton_types_header}" "${_types_header}")
endif()

# The legacy CPU probe contains only x86 CPUID assembly. Supply an explicit
# scalar Vita result without selecting its Linux block.
file(READ "${_newton_types_source}" _types_source)
set(_types_source_original "${_types_source}")
set(_vita_cpu_probe [=[#if defined (__vita__)
	dgCpuClass dgApi dgGetCpuType ()
	{
		return dgNoSimdPresent;
	}
#endif

]=])
_hpl2_count_occurrences("${_types_source}" "${_vita_cpu_probe}" _vita_probe_count)
if(_vita_probe_count GREATER 1)
    message(FATAL_ERROR "Newton Vita CPU probe was inserted more than once")
elseif(_vita_probe_count EQUAL 0)
    set(_cpu_probe_anchor "#endif\n\n\nnamespace InternalGeoUtil")
    _hpl2_count_occurrences("${_types_source}" "${_cpu_probe_anchor}"
        _cpu_probe_anchor_count)
    if(NOT _cpu_probe_anchor_count EQUAL 1)
        message(FATAL_ERROR
            "Newton CPU-probe source drift: expected one insertion anchor, "
            "found ${_cpu_probe_anchor_count}")
    endif()
    string(REPLACE "${_cpu_probe_anchor}"
        "#endif\n\n${_vita_cpu_probe}namespace InternalGeoUtil"
        _types_source "${_types_source}")
endif()
if(NOT _types_source STREQUAL _types_source_original)
    file(WRITE "${_newton_types_source}" "${_types_source}")
endif()

# VitaSDK provides pthreads and GCC atomics. Reuse Newton's Unix worker path,
# with the three user CPU cores reported explicitly instead of sysconf().
file(READ "${_newton_threads_header}" _threads_header)
set(_threads_header_original "${_threads_header}")
_hpl2_patch_exact(_threads_header
    "defined (__linux__) || defined (__APPLE__)  || defined (__FreeBSD__)"
    "defined (__linux__) || defined (__vita__) || defined (__APPLE__)  || defined (__FreeBSD__)"
    1 "worker entry point")
_hpl2_patch_exact(_threads_header
    "defined(__linux__) || defined(__APPLE__) || defined(__FreeBSD__)"
    "defined(__linux__) || defined(__vita__) || defined(__APPLE__) || defined(__FreeBSD__)"
    1 "pthread worker state")
_hpl2_patch_exact(_threads_header
    "\tdgWorkerThread* m_queue[DG_MAXQUEUE];\n\tpthread_t m_threadhandles[DG_MAXIMUN_THREADS];"
    "\tdgWorkerThread* m_queue[DG_MAXQUEUE];\n#if defined (__vita__)\n\tsem_t m_workSemaphore;\n#endif\n\tpthread_t m_threadhandles[DG_MAXIMUN_THREADS];"
    1 "Vita worker semaphore state")
if(NOT _threads_header STREQUAL _threads_header_original)
    file(WRITE "${_newton_threads_header}" "${_threads_header}")
endif()

file(READ "${_newton_threads_source}" _threads_source)
set(_threads_source_original "${_threads_source}")
_hpl2_patch_exact(_threads_source
    "defined (__linux__) || defined (__APPLE__)"
    "defined (__linux__) || defined (__vita__) || defined (__APPLE__)"
    6 "Linux/Apple worker operations")
_hpl2_patch_exact(_threads_source
    "(defined (__linux__))"
    "(defined (__linux__) || defined (__vita__))"
    2 "GCC atomic operations")
set(_vita_spin_unlock_original [=[inline void dgSpinUnlock (dgInt32 *spin)
{
	*spin = 0;
}]=])
set(_vita_spin_unlock_patched [=[inline void dgSpinUnlock (dgInt32 *spin)
{
	#if defined (__vita__)
		// Newton's legacy Unix unlock was only a plain store. ARM requires an
		// explicit release operation so writes made inside the critical section
		// are visible before another core acquires the lock.
		__sync_lock_release((int32_t*)spin);
	#else
		*spin = 0;
	#endif
}]=])
_hpl2_patch_exact(_threads_source
    "${_vita_spin_unlock_original}"
    "${_vita_spin_unlock_patched}"
    1 "Vita spin-lock release semantics")
_hpl2_patch_exact(_threads_source
    "defined (__linux__) || defined (__FreeBSD__)"
    "defined (__linux__) || defined (__vita__) || defined (__FreeBSD__)"
    2 "Linux/FreeBSD worker operations")
_hpl2_patch_exact(_threads_source
    "\t\tm_numberOfCPUCores = sysconf(_SC_NPROCESSORS_ONLN);"
    "\t\t#if defined (__vita__)\n\t\t\tm_numberOfCPUCores = 3;\n\t\t#else\n\t\t\tm_numberOfCPUCores = sysconf(_SC_NPROCESSORS_ONLN);\n\t\t#endif"
    1 "Vita CPU core count")
_hpl2_count_occurrences("${_threads_source}"
    "const size_t workerStackSize = 256 * 1024;"
    _vita_worker_stack_marker_count)
if(_vita_worker_stack_marker_count GREATER 1)
    message(FATAL_ERROR
        "Newton Vita worker stack patch was inserted more than once")
elseif(_vita_worker_stack_marker_count EQUAL 0)
    _hpl2_patch_exact(_threads_source
        "\t\t\t#ifndef _MAC_IPHONE\n\t\t\t\tfor(dgInt32 i=0; i < m_numOfThreads; i++) {\n\t\t\t\t\tpthread_create( &m_threadhandles[i], NULL, ThreadExecute, &m_localData[i]);\n\t\t\t\t}\n\t\t\t#endif"
        "\t\t\t#ifndef _MAC_IPHONE\n\t\t\t\t#if defined (__vita__)\n\t\t\t\t\tif (sem_init(&m_workSemaphore, 0, 0) != 0) {\n\t\t\t\t\t\tm_numOfThreads = 0;\n\t\t\t\t\t\treturn;\n\t\t\t\t\t}\n\t\t\t\t\tconst dgInt32 requestedThreads = m_numOfThreads;\n\t\t\t\t\tdgInt32 createdThreads = 0;\n\t\t\t\t\tfor(; createdThreads < requestedThreads; createdThreads++) {\n\t\t\t\t\t\tif (pthread_create(&m_threadhandles[createdThreads], NULL, ThreadExecute, &m_localData[createdThreads]) != 0) {\n\t\t\t\t\t\t\tbreak;\n\t\t\t\t\t\t}\n\t\t\t\t\t}\n\t\t\t\t\tif (createdThreads != requestedThreads) {\n\t\t\t\t\t\tm_exit = true;\n\t\t\t\t\t\tm_workToDo = DG_MAXQUEUE + 1;\n\t\t\t\t\t\tfor(dgInt32 i=0; i < createdThreads; i++) {\n\t\t\t\t\t\t\tsem_post(&m_workSemaphore);\n\t\t\t\t\t\t}\n\t\t\t\t\t\tfor(dgInt32 i=0; i < createdThreads; i++) {\n\t\t\t\t\t\t\tpthread_join(m_threadhandles[i], NULL);\n\t\t\t\t\t\t}\n\t\t\t\t\t\tsem_destroy(&m_workSemaphore);\n\t\t\t\t\t\tm_exit = false;\n\t\t\t\t\t\tm_workToDo = 0;\n\t\t\t\t\t\tm_numOfThreads = 0;\n\t\t\t\t\t\treturn;\n\t\t\t\t\t}\n\t\t\t\t#else\n\t\t\t\t\tfor(dgInt32 i=0; i < m_numOfThreads; i++) {\n\t\t\t\t\t\tpthread_create( &m_threadhandles[i], NULL, ThreadExecute, &m_localData[i]);\n\t\t\t\t\t}\n\t\t\t\t#endif\n\t\t\t#endif"
        1 "Vita worker semaphore initialization")
endif()
set(_vita_worker_default_stack_creation [=[					if (sem_init(&m_workSemaphore, 0, 0) != 0) {
						m_numOfThreads = 0;
						return;
					}
					const dgInt32 requestedThreads = m_numOfThreads;
					dgInt32 createdThreads = 0;
					for(; createdThreads < requestedThreads; createdThreads++) {
						if (pthread_create(&m_threadhandles[createdThreads], NULL, ThreadExecute, &m_localData[createdThreads]) != 0) {
							break;
						}
					}]=])
set(_vita_worker_explicit_stack_creation [=[					if (sem_init(&m_workSemaphore, 0, 0) != 0) {
						m_numOfThreads = 0;
						return;
					}

					// VitaSDK's NULL pthread attributes provide only a 32 KiB stack.
					// Newton's scalar mesh-contact path has individual stack frames near
					// 100 KiB, so give each persistent worker explicit headroom.
					pthread_attr_t workerAttributes;
					if (pthread_attr_init(&workerAttributes) != 0) {
						sem_destroy(&m_workSemaphore);
						m_numOfThreads = 0;
						return;
					}
					const size_t workerStackSize = 256 * 1024;
					if (pthread_attr_setstacksize(&workerAttributes, workerStackSize) != 0) {
						pthread_attr_destroy(&workerAttributes);
						sem_destroy(&m_workSemaphore);
						m_numOfThreads = 0;
						return;
					}

					const dgInt32 requestedThreads = m_numOfThreads;
					dgInt32 createdThreads = 0;
					for(; createdThreads < requestedThreads; createdThreads++) {
						if (pthread_create(&m_threadhandles[createdThreads], &workerAttributes, ThreadExecute, &m_localData[createdThreads]) != 0) {
							break;
						}
					}
					pthread_attr_destroy(&workerAttributes);]=])
_hpl2_patch_exact(_threads_source
    "${_vita_worker_default_stack_creation}"
    "${_vita_worker_explicit_stack_creation}"
    1 "Vita Newton worker stack size")
_hpl2_count_occurrences("${_threads_source}"
    "if (m_numOfThreads > 0) {\n\t\t\t\tsem_destroy(&m_workSemaphore);"
    _vita_worker_shutdown_guard_count)
if(_vita_worker_shutdown_guard_count GREATER 1)
    message(FATAL_ERROR
        "Newton Vita worker shutdown guard was inserted more than once")
elseif(_vita_worker_shutdown_guard_count EQUAL 0)
    _hpl2_patch_exact(_threads_source
        "\t\tdgSpinUnlock( &m_criticalSection );\n\n\t\t#ifndef _MAC_IPHONE\n\t\t\tfor(dgInt32 i=0; i<m_numOfThreads; i++ ) {\n\t\t\t\tpthread_join( m_threadhandles[i], NULL );\n\t\t\t}\n\t\t#endif"
        "\t\tdgSpinUnlock( &m_criticalSection );\n\n\t\t#if defined (__vita__)\n\t\t\tfor(dgInt32 i=0; i<m_numOfThreads; i++ ) {\n\t\t\t\tsem_post(&m_workSemaphore);\n\t\t\t}\n\t\t#endif\n\n\t\t#ifndef _MAC_IPHONE\n\t\t\tfor(dgInt32 i=0; i<m_numOfThreads; i++ ) {\n\t\t\t\tpthread_join( m_threadhandles[i], NULL );\n\t\t\t}\n\t\t#endif\n\t\t#if defined (__vita__)\n\t\t\tsem_destroy(&m_workSemaphore);\n\t\t#endif"
        1 "Vita worker semaphore shutdown")
endif()
_hpl2_patch_exact(_threads_source
    "\t\t#if defined (__vita__)\n\t\t\tsem_destroy(&m_workSemaphore);\n\t\t#endif"
    "\t\t#if defined (__vita__)\n\t\t\tif (m_numOfThreads > 0) {\n\t\t\t\tsem_destroy(&m_workSemaphore);\n\t\t\t}\n\t\t#endif"
    1 "Vita worker semaphore initialized-state shutdown guard")
_hpl2_patch_exact(_threads_source
    "\t\t\tdgInterlockedIncrement( &m_workToDo );\n\t\t\tdgSpinUnlock( &m_criticalSection );"
    "\t\t\tdgInterlockedIncrement( &m_workToDo );\n\t\t\t#if defined (__vita__)\n\t\t\t\tsem_post(&m_workSemaphore);\n\t\t\t#endif\n\t\t\tdgSpinUnlock( &m_criticalSection );"
    1 "Vita worker semaphore signal")
_hpl2_patch_exact(_threads_source
    "\t\tfor (;;) { \n\t\t\twhile ( m_workToDo == 0 ) {\n\t\t\t\tdgThreadYield();\n\t\t\t}\n\t\t\tdgSpinLock( &m_workToDoSpinLock );"
    "\t\t#if defined (__vita__)\n\t\t\twhile (sem_wait(&m_workSemaphore) != 0) {\n\t\t\t}\n\t\t#endif\n\t\tfor (;;) { \n\t\t\t#if !defined (__vita__)\n\t\t\t\twhile ( m_workToDo == 0 ) {\n\t\t\t\t\tdgThreadYield();\n\t\t\t\t}\n\t\t\t#endif\n\t\t\tdgSpinLock( &m_workToDoSpinLock );"
    1 "Vita worker blocking wait")
set(_vita_worker_barrier_original [=[void dgThreads::SynchronizationBarrier ()
{
	while(m_workInProgress) {
		dgThreadYield();
	}
}]=])
set(_vita_worker_barrier_patched [=[void dgThreads::SynchronizationBarrier ()
{
	while(m_workInProgress) {
		dgThreadYield();
	}
	#if defined (__vita__)
		// Pair the workers' atomic completion decrements with an acquire fence
		// before the main thread consumes any physics results they produced.
		__sync_synchronize();
	#endif
}]=])
_hpl2_patch_exact(_threads_source
    "${_vita_worker_barrier_original}"
    "${_vita_worker_barrier_patched}"
    1 "Vita worker synchronization barrier")
if(NOT _threads_source STREQUAL _threads_source_original)
    file(WRITE "${_newton_threads_source}" "${_threads_source}")
endif()

# Newton 2.31 gives each of the five temporary polygon-soup arrays a 262,144
# element growth quantum. The first triangle therefore commits about 9 MiB of
# builder storage before the final collision tree is allocated. Keep the same
# growable arrays and output, but use a Vita-sized quantum so dense map loads do
# not overlap that fixed desktop-era reservation with every source mesh.
file(READ "${_newton_polygon_soup_builder}" _polygon_soup_builder)
set(_polygon_soup_builder_original "${_polygon_soup_builder}")
_hpl2_patch_exact(_polygon_soup_builder
    ":dgArray<dgTriplex>(1024 * 256, allocator)"
    ":dgArray<dgTriplex>(1024 * 16, allocator)"
    1 "polygon-soup vertex-array growth")
_hpl2_patch_exact(_polygon_soup_builder
    ":dgArray<dgInt32>(1024 * 256, allocator)"
    ":dgArray<dgInt32>(1024 * 16, allocator)"
    1 "polygon-soup index-array growth")
if(NOT _polygon_soup_builder STREQUAL _polygon_soup_builder_original)
    file(WRITE "${_newton_polygon_soup_builder}"
        "${_polygon_soup_builder}")
endif()
