/*
 * Copyright © 2026 HPL2-handyman contributors
 *
 * This file is part of Amnesia: The Dark Descent.
 */

#ifndef HPL_VITA_GXM_MEMORY_DOMAIN_POLICY_H
#define HPL_VITA_GXM_MEMORY_DOMAIN_POLICY_H

#include <limits.h>

namespace hpl {

	/** Explicit native allocation domains. Main-arena storage is the only
	 * reusable domain; dedicated CDRAM storage always owns one whole memblock. */
	enum eVitaGxmMemoryDomain
	{
		eVitaGxmMemoryDomain_MainArena = 0,
		eVitaGxmMemoryDomain_DedicatedCdram,
		eVitaGxmMemoryDomain_LastEnum
	};

	const unsigned int kVitaGxmMainMemoryAlignment = 4u * 1024u;
	const unsigned int kVitaGxmCdramMemoryAlignment = 256u * 1024u;

	inline bool VitaGxmMemoryDomainIsValid(eVitaGxmMemoryDomain aDomain)
	{
		return aDomain == eVitaGxmMemoryDomain_MainArena ||
			aDomain == eVitaGxmMemoryDomain_DedicatedCdram;
	}

	inline const char* VitaGxmMemoryDomainName(eVitaGxmMemoryDomain aDomain)
	{
		return aDomain == eVitaGxmMemoryDomain_DedicatedCdram
			? "dedicated-cdram" : "main-arena";
	}

	inline unsigned int VitaGxmMemoryDomainAlignment(
		eVitaGxmMemoryDomain aDomain)
	{
		return aDomain == eVitaGxmMemoryDomain_DedicatedCdram
			? kVitaGxmCdramMemoryAlignment : kVitaGxmMainMemoryAlignment;
	}

	inline bool VitaGxmTryDedicatedAllocationSize(unsigned int alByteSize,
		eVitaGxmMemoryDomain aDomain, unsigned int& alAllocationSize)
	{
		alAllocationSize = 0;
		if(aDomain != eVitaGxmMemoryDomain_DedicatedCdram || alByteSize == 0)
			return false;
		const unsigned int alignment = VitaGxmMemoryDomainAlignment(aDomain);
		if(alByteSize > UINT_MAX - (alignment - 1u)) return false;
		alAllocationSize = (alByteSize + alignment - 1u) & ~(alignment - 1u);
		return alAllocationSize >= alByteSize;
	}
}

#endif // HPL_VITA_GXM_MEMORY_DOMAIN_POLICY_H
