/* Focused host tests for Vita prerequisite and retail-root startup policy. */

#include "impl/VitaStartupPolicy.h"

#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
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

	bool MakeDirectories(const std::string& asPath)
	{
		for(size_t slash = 1; slash <= asPath.size(); ++slash)
		{
			if(slash != asPath.size() && asPath[slash] != '/') continue;
			const std::string component = asPath.substr(0, slash);
			if(component.empty()) continue;
			if(mkdir(component.c_str(), 0700) != 0 && errno != EEXIST)
				return false;
		}
		return true;
	}

	bool WriteFile(const std::string& asPath)
	{
		const size_t slash = asPath.rfind('/');
		if(slash != std::string::npos &&
			!MakeDirectories(asPath.substr(0, slash)))
			return false;
		FILE *file = fopen(asPath.c_str(), "wb");
		if(file == NULL) return false;
		const unsigned char contents[] = { 't', 'e', 's', 't', '\n' };
		const bool success = fwrite(contents, 1, sizeof(contents), file) ==
			sizeof(contents) && fclose(file) == 0;
		return success;
	}

	void RemoveTree(const std::string& asPath)
	{
		struct stat info;
		if(lstat(asPath.c_str(), &info) != 0) return;
		if(!S_ISDIR(info.st_mode) || S_ISLNK(info.st_mode))
		{
			unlink(asPath.c_str());
			return;
		}

		DIR *directory = opendir(asPath.c_str());
		if(directory != NULL)
		{
			for(struct dirent *entry = readdir(directory); entry != NULL;
				entry = readdir(directory))
			{
				if(strcmp(entry->d_name, ".") == 0 ||
					strcmp(entry->d_name, "..") == 0)
					continue;
				RemoveTree(asPath + "/" + entry->d_name);
			}
			closedir(directory);
		}
		rmdir(asPath.c_str());
	}

	class cTemporaryDirectory
	{
	public:
		cTemporaryDirectory()
		{
			char path[] = "/tmp/hpl2-vita-startup-XXXXXX";
			char *created = mkdtemp(path);
			if(created != NULL) msPath = created;
		}

		~cTemporaryDirectory()
		{
			if(!msPath.empty()) RemoveTree(msPath);
		}

		std::string msPath;
	};

	void PopulateRetailRoot(const std::string& asRoot)
	{
		static const char *files[] =
		{
			"resources.cfg",
			"materials.cfg",
			"config/main_init.cfg",
			"config/game.cfg",
			"maps/main/ch01/00_rainy_hall.map"
		};
		for(size_t i = 0; i < sizeof(files) / sizeof(files[0]); ++i)
			Check(WriteFile(asRoot + "/" + files[i]),
				std::string("create fixture ") + files[i]);
	}

	void TestMissingRoot()
	{
		cTemporaryDirectory temporary;
		const hpl::cVitaRetailRootResolution result =
			hpl::ResolveVitaRetailRoot(temporary.msPath + "/missing");
		Check(result.mStatus == hpl::eVitaRetailRootStatus_Missing,
			"a missing transfer directory stays missing");
		Check(result.mlCandidateCount == 0,
			"a missing transfer directory has no candidates");
	}

	void TestDirectRetailRoot()
	{
		cTemporaryDirectory temporary;
		PopulateRetailRoot(temporary.msPath);
		const hpl::cVitaRetailRootResolution result =
			hpl::ResolveVitaRetailRoot(temporary.msPath);
		Check(result.mStatus == hpl::eVitaRetailRootStatus_Found,
			"retail files copied directly are accepted");
		Check(result.msPath == temporary.msPath,
			"direct retail root is selected byte-for-byte");
		Check(result.mlCandidateCount == 1,
			"direct retail root is the only candidate");
	}

	void TestSingleSteamWrapper()
	{
		cTemporaryDirectory temporary;
		const std::string wrapper =
			temporary.msPath + "/Amnesia The Dark Descent";
		PopulateRetailRoot(wrapper);
		const hpl::cVitaRetailRootResolution result =
			hpl::ResolveVitaRetailRoot(temporary.msPath);
		Check(result.mStatus == hpl::eVitaRetailRootStatus_Found,
			"one copied Steam game folder is accepted");
		Check(result.msPath == wrapper,
			"the complete immediate Steam wrapper is selected");
	}

	void TestAmbiguousRootsFailClosed()
	{
		cTemporaryDirectory wrapped;
		PopulateRetailRoot(wrapped.msPath + "/first");
		PopulateRetailRoot(wrapped.msPath + "/second");
		hpl::cVitaRetailRootResolution result =
			hpl::ResolveVitaRetailRoot(wrapped.msPath);
		Check(result.mStatus == hpl::eVitaRetailRootStatus_Ambiguous,
			"two complete wrapper directories are rejected");
		Check(result.msPath.empty(), "an ambiguous result selects no path");

		cTemporaryDirectory directAndWrapped;
		PopulateRetailRoot(directAndWrapped.msPath);
		PopulateRetailRoot(directAndWrapped.msPath + "/old-copy");
		result = hpl::ResolveVitaRetailRoot(directAndWrapped.msPath);
		Check(result.mStatus == hpl::eVitaRetailRootStatus_Ambiguous,
			"a direct root plus a wrapper is rejected");
	}

	void TestIncompleteWrapperIsIgnored()
	{
		cTemporaryDirectory temporary;
		Check(WriteFile(temporary.msPath + "/partial/resources.cfg"),
			"create partial wrapper fixture");
		const hpl::cVitaRetailRootResolution result =
			hpl::ResolveVitaRetailRoot(temporary.msPath);
		Check(result.mStatus == hpl::eVitaRetailRootStatus_Missing,
			"an incomplete copied directory is not selected");
	}

	void TestLinkedWrapperIsIgnored()
	{
		cTemporaryDirectory temporary;
		const std::string outside = temporary.msPath + "-retail";
		PopulateRetailRoot(outside);
		const std::string link = temporary.msPath + "/linked-retail";
		if(symlink(outside.c_str(), link.c_str()) != 0)
		{
			RemoveTree(outside);
			return;
		}
		const hpl::cVitaRetailRootResolution result =
			hpl::ResolveVitaRetailRoot(temporary.msPath);
		Check(result.mStatus == hpl::eVitaRetailRootStatus_Missing,
			"a linked wrapper is never followed");
		RemoveTree(outside);
	}

	void TestShaderCompilerValidationPolicy()
	{
		Check(hpl::IsVitaIoNotFoundResult(
			static_cast<int>(0x80010002u)),
			"the Vita ENOENT result is the only SCE missing-file result");
		Check(hpl::IsVitaIoNotFoundResult(-ENOENT),
			"a POSIX-backed test shim can report a missing file");
		Check(!hpl::IsVitaIoNotFoundResult(
			static_cast<int>(0x8001000du)),
			"permission and access failures are not mistaken for missing files");

		using namespace hpl;
		Check(ChooseVitaShaderCompilerAction(
			eVitaShaderCompilerFileStatus_Valid,
			eVitaShaderCompilerFileStatus_Unreadable,
			eVitaShaderCompilerFileStatus_Invalid) ==
			eVitaShaderCompilerAction_UseCanonical,
			"a valid canonical module always wins");
		Check(ChooseVitaShaderCompilerAction(
			eVitaShaderCompilerFileStatus_Invalid,
			eVitaShaderCompilerFileStatus_Valid,
			eVitaShaderCompilerFileStatus_Valid) ==
			eVitaShaderCompilerAction_UsePibExternal,
			"a valid PIB fallback is used without overwriting another module");
		Check(ChooseVitaShaderCompilerAction(
			eVitaShaderCompilerFileStatus_Missing,
			eVitaShaderCompilerFileStatus_Missing,
			eVitaShaderCompilerFileStatus_Valid) ==
			eVitaShaderCompilerAction_InstallInbox,
			"a legal inbox copy is installed only when canonical storage is empty");
		Check(ChooseVitaShaderCompilerAction(
			eVitaShaderCompilerFileStatus_Invalid,
			eVitaShaderCompilerFileStatus_Missing,
			eVitaShaderCompilerFileStatus_Valid) ==
			eVitaShaderCompilerAction_InvalidCanonical,
			"an invalid canonical file is preserved instead of overwritten");
		Check(ChooseVitaShaderCompilerAction(
			eVitaShaderCompilerFileStatus_Unreadable,
			eVitaShaderCompilerFileStatus_Missing,
			eVitaShaderCompilerFileStatus_Valid) ==
			eVitaShaderCompilerAction_InspectionFailed,
			"an inaccessible canonical location fails closed");
		Check(ChooseVitaShaderCompilerAction(
			eVitaShaderCompilerFileStatus_Missing,
			eVitaShaderCompilerFileStatus_Unreadable,
			eVitaShaderCompilerFileStatus_Missing) ==
			eVitaShaderCompilerAction_InspectionFailed,
			"an inaccessible fallback is not reported as simply absent");

		Check(!hpl::IsPlausibleVitaShaderCompilerSize(0),
			"empty shader module is implausible");
		Check(!hpl::IsPlausibleVitaShaderCompilerSize(
			hpl::HPL2_VITA_SHADER_COMPILER_MIN_BYTES - 1),
			"short shader module is implausible");
		Check(hpl::IsPlausibleVitaShaderCompilerSize(3 * 1024 * 1024),
			"a representative multi-megabyte module size is plausible");
		Check(!hpl::IsPlausibleVitaShaderCompilerSize(
			hpl::HPL2_VITA_SHADER_COMPILER_MAX_BYTES + 1),
			"unreasonably large shader module is implausible");

		const unsigned char validMagic[] = { 'S', 'C', 'E', 0 };
		const unsigned char elfMagic[] = { 0x7f, 'E', 'L', 'F' };
		Check(hpl::HasVitaSelfMagic(validMagic, sizeof(validMagic)),
			"SCE SELF magic is accepted");
		Check(!hpl::HasVitaSelfMagic(elfMagic, sizeof(elfMagic)),
			"an unrelated ELF is rejected");
		Check(!hpl::HasVitaSelfMagic(validMagic, 3),
			"truncated magic is rejected");
	}
}

int main()
{
	TestMissingRoot();
	TestDirectRetailRoot();
	TestSingleSteamWrapper();
	TestAmbiguousRootsFailClosed();
	TestIncompleteWrapperIsIgnored();
	TestLinkedWrapperIsIgnored();
	TestShaderCompilerValidationPolicy();

	if(gFailures != 0)
	{
		std::cerr << gFailures << " Vita startup policy test(s) failed.\n";
		return EXIT_FAILURE;
	}
	std::cout << "Vita startup policy tests passed.\n";
	return EXIT_SUCCESS;
}
