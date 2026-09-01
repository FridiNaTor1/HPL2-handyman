/*
 * Focused host regression for the Vita-only closest-hit Newton ray policy.
 */

#include "physics/VitaPhysicsRayClipPolicy.h"
#include "physics/PhysicsTypes.h"

#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

#ifndef HPL2_PHYSICS_TYPES_HEADER_PATH
#error "HPL2_PHYSICS_TYPES_HEADER_PATH must name PhysicsTypes.h"
#endif
#ifndef HPL2_PHYSICS_NEWTON_SOURCE_PATH
#error "HPL2_PHYSICS_NEWTON_SOURCE_PATH must name PhysicsWorldNewton.cpp"
#endif
#ifndef HPL2_CHARACTER_BODY_HEADER_PATH
#error "HPL2_CHARACTER_BODY_HEADER_PATH must name CharacterBody.h"
#endif
#ifndef HPL2_CHARACTER_BODY_SOURCE_PATH
#error "HPL2_CHARACTER_BODY_SOURCE_PATH must name CharacterBody.cpp"
#endif
#ifndef HPL2_LUX_MAP_HELPER_HEADER_PATH
#error "HPL2_LUX_MAP_HELPER_HEADER_PATH must name LuxMapHelper.h"
#endif
#ifndef HPL2_LUX_MAP_HELPER_SOURCE_PATH
#error "HPL2_LUX_MAP_HELPER_SOURCE_PATH must name LuxMapHelper.cpp"
#endif

namespace
{
	int gFailures = 0;

	void Check(bool abCondition, const std::string& asMessage)
	{
		if(abCondition) return;
		std::cerr << "FAIL: " << asMessage << "\n";
		++gFailures;
	}

	std::string ReadFile(const char* apPath)
	{
		std::ifstream file(apPath, std::ios::in | std::ios::binary);
		std::ostringstream stream;
		stream << file.rdbuf();
		return stream.str();
	}

	std::size_t CountOccurrences(const std::string& asText,
		const std::string& asNeedle)
	{
		std::size_t count = 0;
		std::size_t position = 0;
		while((position = asText.find(asNeedle, position)) !=
			std::string::npos)
		{
			++count;
			position += asNeedle.size();
		}
		return count;
	}

	std::string SliceClass(const std::string& asHeader,
		const std::string& asClassName, const std::string& asNextMarker)
	{
		const std::size_t begin = asHeader.find(asClassName);
		if(begin == std::string::npos) return std::string();
		const std::size_t end = asHeader.find(asNextMarker, begin + 1);
		if(end == std::string::npos) return asHeader.substr(begin);
		return asHeader.substr(begin, end - begin);
	}

	class cDefaultRayCallback : public hpl::iPhysicsRayCallback
	{
	public:
		bool OnIntersect(hpl::iPhysicsBody*, hpl::cPhysicsRayParams*)
		{
			return true;
		}
	};

	class cClosestRayCallback : public cDefaultRayCallback
	{
	public:
		bool AllowsClosestHitRayClipping() const {return true;}
	};

	void TestPolicyContract()
	{
		using hpl::ResolveVitaPhysicsRayFilterResult;

		Check(ResolveVitaPhysicsRayFilterResult(false, false, 0.25f) == 0.0f,
			"a stopping callback still terminates the ray");
		Check(ResolveVitaPhysicsRayFilterResult(false, true, 0.25f) == 0.0f,
			"opt-in cannot override a callback-requested stop");
		Check(ResolveVitaPhysicsRayFilterResult(true, false, 0.25f) == 1.0f,
			"the default callback preserves the legacy full-ray result");
		Check(ResolveVitaPhysicsRayFilterResult(true, true, 0.25f) == 0.25f,
			"a closest-hit callback returns its accepted intersection fraction");
		Check(ResolveVitaPhysicsRayFilterResult(true, true, 0.0f) == 0.0f &&
			ResolveVitaPhysicsRayFilterResult(true, true, 1.0f) == 1.0f,
			"valid Newton fraction endpoints are preserved");
		Check(ResolveVitaPhysicsRayFilterResult(true, true, -0.01f) == 1.0f &&
			ResolveVitaPhysicsRayFilterResult(true, true, 1.01f) == 1.0f,
			"an invalid fraction fails closed to legacy continuation");

		cDefaultRayCallback defaultCallback;
		cClosestRayCallback closestCallback;
		hpl::iPhysicsRayCallback* pDefault = &defaultCallback;
		hpl::iPhysicsRayCallback* pClosest = &closestCallback;
		Check(pDefault->AllowsClosestHitRayClipping() == false,
			"the callback capability defaults to disabled");
		Check(pClosest->AllowsClosestHitRayClipping(),
			"closest-hit callbacks can explicitly opt in through virtual dispatch");
	}

	void TestProductionIntegration()
	{
		const std::string physicsTypes =
			ReadFile(HPL2_PHYSICS_TYPES_HEADER_PATH);
		const std::string physicsNewton =
			ReadFile(HPL2_PHYSICS_NEWTON_SOURCE_PATH);
		const std::string characterHeader =
			ReadFile(HPL2_CHARACTER_BODY_HEADER_PATH);
		const std::string characterSource =
			ReadFile(HPL2_CHARACTER_BODY_SOURCE_PATH);
		const std::string mapHeader =
			ReadFile(HPL2_LUX_MAP_HELPER_HEADER_PATH);
		const std::string mapSource =
			ReadFile(HPL2_LUX_MAP_HELPER_SOURCE_PATH);

		Check(!physicsTypes.empty() && !physicsNewton.empty() &&
			!characterHeader.empty() && !characterSource.empty() &&
			!mapHeader.empty() && !mapSource.empty(),
			"all production integration sources are readable");

		const std::size_t baseGuard = physicsTypes.find(
			"#if defined(HPL2_VITA)",
			physicsTypes.find("class iPhysicsRayCallback"));
		const std::size_t baseMethod = physicsTypes.find(
			"virtual bool AllowsClosestHitRayClipping() const {return false;}");
		const std::size_t baseGuardEnd = physicsTypes.find("#endif", baseMethod);
		Check(baseGuard != std::string::npos &&
			baseMethod != std::string::npos && baseGuardEnd != std::string::npos &&
			baseGuard < baseMethod && baseMethod < baseGuardEnd,
			"the default-false callback capability exists only in Vita objects");

		const std::size_t filterBegin = physicsNewton.find(
			"static float RayCastFilterFunc");
		const std::size_t filterEnd = physicsNewton.find(
			"void cPhysicsWorldNewton::CastRay", filterBegin);
		Check(filterBegin != std::string::npos && filterEnd != std::string::npos,
			"the Newton filter adapter can be isolated");
		if(filterBegin != std::string::npos && filterEnd != std::string::npos)
		{
			const std::string filter = physicsNewton.substr(filterBegin,
				filterEnd - filterBegin);
			const std::size_t vitaGuard = filter.find("#if defined(HPL2_VITA)");
			const std::size_t resolver = filter.find(
				"ResolveVitaPhysicsRayFilterResult(bRet,");
			const std::size_t capability = filter.find(
				"gpRayCallback->AllowsClosestHitRayClipping(), afIntersetParam)");
			const std::size_t desktopGuard = filter.find("#else", resolver);
			const std::size_t legacyContinue = filter.find(
				"if(bRet) return 1;", desktopGuard);
			const std::size_t legacyStop = filter.find(
				"else return 0;", legacyContinue);
			const std::size_t guardEnd = filter.find("#endif", legacyStop);
			Check(vitaGuard != std::string::npos && vitaGuard < resolver &&
				resolver < capability && capability < desktopGuard &&
				desktopGuard < legacyContinue && legacyContinue < legacyStop &&
				legacyStop < guardEnd,
				"only Vita resolves an opt-in fraction while desktop keeps exact 1/0 returns");
		}

		const std::string characterClass = SliceClass(characterHeader,
			"class cCharacterBodyRay", "class iCharacterBody");
		Check(characterClass.find("bool BeforeIntersect(iPhysicsBody *pBody);") !=
			std::string::npos &&
			characterClass.find(
				"bool AllowsClosestHitRayClipping() const {return true;}") !=
				std::string::npos,
			"the character-body closest ray opts in and owns a prefilter");
		const std::size_t charPrefilter = characterSource.find(
			"bool cCharacterBodyRay::BeforeIntersect");
		const std::size_t charFilter = characterSource.find(
			"return pBody->IsCharacter()==false && pBody->GetCollideCharacter();",
			charPrefilter);
		const std::size_t charIntersect = characterSource.find(
			"bool cCharacterBodyRay::OnIntersect", charFilter);
		const std::size_t retainedFilter = characterSource.find(
			"pBody->IsCharacter()==false && pBody->GetCollideCharacter()",
			charIntersect);
		Check(charPrefilter != std::string::npos &&
			charFilter != std::string::npos && charIntersect != std::string::npos &&
			retainedFilter != std::string::npos,
			"the Vita character prefilter rejects only categories already ignored by OnIntersect");
		const std::size_t prefilterGuard = characterSource.find(
			"#if defined(HPL2_VITA)",
			characterSource.find("// RAY CAST"));
		const std::size_t vitaPrefilter = characterSource.find(
			"static const bool gbCharacterRayUsePrefilter = true;",
			prefilterGuard);
		const std::size_t desktopGuard = characterSource.find("#else",
			vitaPrefilter);
		const std::size_t desktopPrefilter = characterSource.find(
			"static const bool gbCharacterRayUsePrefilter = false;",
			desktopGuard);
		const std::size_t prefilterGuardEnd = characterSource.find("#endif",
			desktopPrefilter);
		Check(prefilterGuard != std::string::npos &&
			prefilterGuard < vitaPrefilter && vitaPrefilter < desktopGuard &&
			desktopGuard < desktopPrefilter &&
			desktopPrefilter < prefilterGuardEnd,
			"character rays enable their proven-safe prefilter only on Vita");
		Check(CountOccurrences(characterSource,
			"gbCharacterRayUsePrefilter);") == 2,
			"both character-body ray sites use the platform-selected prefilter policy");

		const std::string entityClass = SliceClass(mapHeader,
			"class cLuxClosestEntityCallback", "class cLuxClosestCharColliderCallback");
		const std::string charColliderClass = SliceClass(mapHeader,
			"class cLuxClosestCharColliderCallback", "class cLuxAttackRayCallback");
		const std::string lineOfSightClass = SliceClass(mapHeader,
			"class cLuxLineOfSightCallback", "class cLuxClosestEntityCallback");
		const std::string attackClass = SliceClass(mapHeader,
			"class cLuxAttackRayCallback", "class cLuxMapHelper");
		Check(entityClass.find("AllowsClosestHitRayClipping") != std::string::npos &&
			charColliderClass.find("AllowsClosestHitRayClipping") !=
				std::string::npos,
			"both game callbacks which retain minimum distance explicitly opt in");
		Check(lineOfSightClass.find("AllowsClosestHitRayClipping") ==
			std::string::npos &&
			attackClass.find("AllowsClosestHitRayClipping") == std::string::npos,
			"first-hit and attack callbacks do not opt in");
		Check(CountOccurrences(characterHeader + mapHeader,
			"AllowsClosestHitRayClipping() const {return true;}") == 3,
			"exactly the three audited production callbacks opt in");
		Check(mapSource.find(
			"&mClosestEntityCallback, avStart,vEnd,true,false,false,true)") !=
			std::string::npos &&
			mapSource.find(
			"&mClosestharColliderCallback, avStart,vEnd,true,true,false,true)") !=
			std::string::npos,
			"both opted-in game callbacks already run their eligibility prefilters");

		const std::size_t closestEntity = mapSource.find(
			"bool cLuxClosestEntityCallback::OnIntersect");
		const std::size_t closestCharacter = mapSource.find(
			"bool cLuxClosestCharColliderCallback::OnIntersect");
		Check(closestEntity != std::string::npos &&
			mapSource.find("apParams->mfDist < mfClosestDist", closestEntity) <
				closestCharacter &&
			closestCharacter != std::string::npos &&
			mapSource.find("apParams->mfDist < mfClosestDist", closestCharacter) !=
				std::string::npos,
			"each opted-in game callback still retains only its minimum-distance hit");
	}
}

int main()
{
	TestPolicyContract();
	TestProductionIntegration();

	if(gFailures != 0)
	{
		std::cerr << "VitaPhysicsRayClipPolicyTest: " << gFailures <<
			" failure(s)\n";
		return 1;
	}

	std::cout << "VitaPhysicsRayClipPolicyTest: passed\n";
	return 0;
}
