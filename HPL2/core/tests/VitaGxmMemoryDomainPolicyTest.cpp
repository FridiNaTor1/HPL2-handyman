#include "impl/VitaGxmMemoryDomainPolicy.h"

#include <cstdlib>
#include <iostream>

namespace {
	void Check(bool abCondition, const char* apMessage)
	{
		if(abCondition) return;
		std::cerr << "FAIL: " << apMessage << '\n';
		std::exit(1);
	}
}

int main()
{
	using namespace hpl;
	Check(VitaGxmMemoryDomainIsValid(eVitaGxmMemoryDomain_MainArena),
		"main arena is valid");
	Check(VitaGxmMemoryDomainIsValid(eVitaGxmMemoryDomain_DedicatedCdram),
		"dedicated CDRAM is valid");
	Check(!VitaGxmMemoryDomainIsValid(eVitaGxmMemoryDomain_LastEnum),
		"sentinel is invalid");
	Check(VitaGxmMemoryDomainAlignment(eVitaGxmMemoryDomain_MainArena) == 4096u,
		"main alignment");
	Check(VitaGxmMemoryDomainAlignment(
		eVitaGxmMemoryDomain_DedicatedCdram) == 256u * 1024u,
		"CDRAM alignment");

	unsigned int size = 99u;
	Check(!VitaGxmTryDedicatedAllocationSize(1u,
		eVitaGxmMemoryDomain_MainArena, size) && size == 0u,
		"main allocations cannot enter the dedicated path");
	Check(VitaGxmTryDedicatedAllocationSize(480u * 272u * 4u,
		eVitaGxmMemoryDomain_DedicatedCdram, size) && size == 524288u,
		"scene color rounds to a whole CDRAM memblock");
	Check(VitaGxmTryDedicatedAllocationSize(480u * 288u * 4u,
		eVitaGxmMemoryDomain_DedicatedCdram, size) && size == 786432u,
		"tiled D16 conservative storage rounds safely");
	Check(!VitaGxmTryDedicatedAllocationSize(0u,
		eVitaGxmMemoryDomain_DedicatedCdram, size) && size == 0u,
		"zero-sized CDRAM allocation is rejected");

	std::cout << "Vita GXM memory-domain policy tests passed\n";
	return 0;
}
