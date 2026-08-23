/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#ifndef LUX_VITA_MEMORY_POLICY_H
#define LUX_VITA_MEMORY_POLICY_H

// Keep the value a compile-time expression: Vita newlib reads the exported
// variable before C++ dynamic initializers run. The SFO enables the 109 MiB
// extended-memory mode. A 192 MiB heap covers the campaign and unusually dense
// custom maps while retaining 173 MiB of the expanded user-memory budget for
// GXM, audio, modules, stacks, and other system allocations.
#define LUX_VITA_NEWLIB_HEAP_SIZE_BYTES (192u * 1024u * 1024u)

inline unsigned int LuxVitaNewlibHeapSizeBytes()
{
	return LUX_VITA_NEWLIB_HEAP_SIZE_BYTES;
}

#endif
