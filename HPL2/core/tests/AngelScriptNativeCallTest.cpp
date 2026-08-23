#include <angelscript.h>

#include "impl/scriptstring.h"

#include <cstdio>
#include <cstring>
#include <string>

namespace
{
	struct cAccumulator
	{
		int mlValue;

		void Reset()
		{
			mlValue = 0;
		}

		void Add(int alValue)
		{
			mlValue += alValue;
		}

		int Get() const
		{
			return mlValue;
		}

		void AddRef()
		{
		}

		void Release()
		{
		}
	};

	cAccumulator gAccumulator = { 0 };
	cAccumulator* gpAccumulator = &gAccumulator;

	int NativeAdd(int alLeft, int alRight)
	{
		return alLeft + alRight;
	}

	double NativeMixedMath(double afFirst, float afSecond, int alThird)
	{
		return afFirst + static_cast<double>(afSecond) + alThird;
	}

	asINT64 NativeWideMath(asINT64 alFirst, int alSecond, double afScale)
	{
		return alFirst + static_cast<asINT64>(alSecond * afScale);
	}

	CScriptString* NativeOwnedString(std::string& asValue)
	{
		return new CScriptString(asValue);
	}

	CScriptString* NativeOwnedSubstring(std::string& asValue,
		int alStart, int alCount)
	{
		return new CScriptString(asValue.substr(alStart, alCount));
	}

	void MessageCallback(const asSMessageInfo* apMessage, void*)
	{
		const char* pType = "info";
		if(apMessage->type == asMSGTYPE_WARNING) pType = "warning";
		if(apMessage->type == asMSGTYPE_ERROR) pType = "error";
		std::fprintf(stderr, "%s (%d, %d): %s: %s\n",
			apMessage->section, apMessage->row, apMessage->col, pType,
			apMessage->message);
	}

	bool CheckRegistration(int alResult, const char* apDeclaration)
	{
		if(alResult >= 0) return true;
		std::fprintf(stderr, "AngelScript registration failed (%d): %s\n",
			alResult, apDeclaration);
		return false;
	}
}

int main()
{
	asIScriptEngine* pEngine = asCreateScriptEngine(ANGELSCRIPT_VERSION);
	if(pEngine == NULL)
	{
		std::fprintf(stderr, "Could not create the AngelScript engine\n");
		return 1;
	}
	const char* pLibraryOptions = asGetLibraryOptions();
	#if defined(HPL2_VITA)
	if(pLibraryOptions == NULL ||
		std::strstr(pLibraryOptions, "AS_PSVITA") == NULL)
	{
		std::fprintf(stderr,
			"AngelScript did not select its Vita native ABI: %s\n",
			pLibraryOptions != NULL ? pLibraryOptions : "<no options>");
		pEngine->Release();
		return 11;
	}
	#endif
	if(pLibraryOptions == NULL ||
		std::strstr(pLibraryOptions, "AS_MAX_PORTABILITY") != NULL)
	{
		std::fprintf(stderr,
			"AngelScript native calling conventions are unavailable: %s\n",
			pLibraryOptions != NULL ? pLibraryOptions : "<no options>");
		pEngine->Release();
		return 10;
	}
	std::printf("AngelScript options: %s\n", pLibraryOptions);
	RegisterScriptArrayCompat(pEngine);
	RegisterScriptString(pEngine);
	RegisterScriptStringUtils(pEngine);

	bool bRegistrationSucceeded = true;
	bRegistrationSucceeded &= CheckRegistration(
		pEngine->SetMessageCallback(asFUNCTION(MessageCallback), NULL,
			asCALL_CDECL), "message callback");
	bRegistrationSucceeded &= CheckRegistration(
		pEngine->RegisterGlobalFunction("int NativeAdd(int, int)",
			asFUNCTION(NativeAdd), asCALL_CDECL), "NativeAdd");
	bRegistrationSucceeded &= CheckRegistration(
		pEngine->RegisterGlobalFunction(
			"double NativeMixedMath(double, float, int)",
			asFUNCTION(NativeMixedMath), asCALL_CDECL), "NativeMixedMath");
	bRegistrationSucceeded &= CheckRegistration(
		pEngine->RegisterGlobalFunction(
			"int64 NativeWideMath(int64, int, double)",
			asFUNCTION(NativeWideMath), asCALL_CDECL), "NativeWideMath");
	bRegistrationSucceeded &= CheckRegistration(
		pEngine->RegisterGlobalFunction(
			"string@ NativeOwnedString(string &in)",
			asFUNCTION(NativeOwnedString), asCALL_CDECL),
		"NativeOwnedString");
	bRegistrationSucceeded &= CheckRegistration(
		pEngine->RegisterGlobalFunction(
			"string@ NativeOwnedSubstring(string &in, int, int)",
			asFUNCTION(NativeOwnedSubstring), asCALL_CDECL),
		"NativeOwnedSubstring");

	bRegistrationSucceeded &= CheckRegistration(
		pEngine->RegisterObjectType("Accumulator", 0, asOBJ_REF),
		"Accumulator type");
	bRegistrationSucceeded &= CheckRegistration(
		pEngine->RegisterObjectBehaviour("Accumulator", asBEHAVE_ADDREF,
			"void f()", asMETHOD(cAccumulator, AddRef), asCALL_THISCALL),
		"Accumulator add-reference behaviour");
	bRegistrationSucceeded &= CheckRegistration(
		pEngine->RegisterObjectBehaviour("Accumulator", asBEHAVE_RELEASE,
			"void f()", asMETHOD(cAccumulator, Release), asCALL_THISCALL),
		"Accumulator release behaviour");
	bRegistrationSucceeded &= CheckRegistration(
		pEngine->RegisterObjectMethod("Accumulator", "void Reset()",
			asMETHOD(cAccumulator, Reset), asCALL_THISCALL),
		"Accumulator::Reset");
	bRegistrationSucceeded &= CheckRegistration(
		pEngine->RegisterObjectMethod("Accumulator", "void Add(int)",
			asMETHOD(cAccumulator, Add), asCALL_THISCALL),
		"Accumulator::Add");
	bRegistrationSucceeded &= CheckRegistration(
		pEngine->RegisterObjectMethod("Accumulator", "int Get() const",
			asMETHOD(cAccumulator, Get), asCALL_THISCALL),
		"Accumulator::Get");
	bRegistrationSucceeded &= CheckRegistration(
		pEngine->RegisterGlobalProperty("Accumulator@ accumulator",
			&gpAccumulator), "accumulator property");

	if(!bRegistrationSucceeded)
	{
		pEngine->Release();
		return 2;
	}

	const char* pScript =
		"uint LegacyParseStringUIntStep(uint output, int digit)\n"
		"{\n"
		"    output = (digit != -1)?(10*output+digit):(output);\n"
		"    return output;\n"
		"}\n"
		"\n"
		"int LegacyConditionalArmType(int value)\n"
		"{\n"
		"    return 1;\n"
		"}\n"
		"\n"
		"int LegacyConditionalArmType(uint value)\n"
		"{\n"
		"    return 2;\n"
		"}\n"
		"\n"
		"int Run()\n"
		"{\n"
		"    accumulator.Reset();\n"
		"    accumulator.Add(NativeAdd(19, 23));\n"
		"    if(NativeMixedMath(3.25, 1.5f, 7) != 11.75) return -10;\n"
		"    if(NativeWideMath(0x100000002, 5, 4.0) != 0x100000016) return -20;\n"
		"    string@ message = \"arm\" + \"64\";\n"
		"    if(message != \"arm64\") return -30;\n"
		"    if(join(split(\"aarch64\", \"64\"), \"-\") != \"aarch-\") return -40;\n"
		"    string@[] empty;\n"
		"    if(join(empty, \",\") != \"\") return -50;\n"
		"    string@ first = NativeOwnedString(\"first\");\n"
		"    string@ second = NativeOwnedString(\"second\");\n"
		"    if(first != \"first\" || second != \"second\") return -60;\n"
		"    @second = NativeOwnedString(\"replacement\");\n"
		"    if(first != \"first\" || second != \"replacement\") return -61;\n"
		"    string@ slice = NativeOwnedSubstring(\"abcdef\", 1, 3);\n"
		"    if(slice != \"bcd\") return -62;\n"
		"    string source = \"copied\";\n"
		"    string@ retained = NativeOwnedString(source);\n"
		"    source = \"changed\";\n"
		"    if(retained != \"copied\") return -63;\n"
		"    string direct = NativeOwnedString(\"direct\");\n"
		"    if(direct != \"direct\") return -64;\n"
		"    if(\"pre\" + NativeOwnedString(\"fix\") != \"prefix\") return -65;\n"
		"    if(LegacyParseStringUIntStep(7, 3) != 73) return -66;\n"
		"    if(LegacyParseStringUIntStep(73, -1) != 73) return -67;\n"
		"    if(LegacyConditionalArmType(true ? int(1) : uint(2)) != 1) return -68;\n"
		"    if(LegacyConditionalArmType(true ? uint(1) : int(2)) != 2) return -69;\n"
		"    return accumulator.Get();\n"
		"}\n";

	asIScriptModule* pModule =
		pEngine->GetModule("native-call-test", asGM_ALWAYS_CREATE);
	if(pModule == NULL ||
		pModule->AddScriptSection("native-call-test", pScript) < 0 ||
		pModule->Build() < 0)
	{
		std::fprintf(stderr, "AngelScript test module did not compile\n");
		pEngine->Release();
		return 3;
	}

	asIScriptContext* pContext = pEngine->CreateContext();
	if(pContext == NULL)
	{
		std::fprintf(stderr, "Could not create the AngelScript test context\n");
		pEngine->Release();
		return 4;
	}

#if ANGELSCRIPT_VERSION >= 23000
	asIScriptFunction* pFunction = pModule->GetFunctionByDecl("int Run()");
	const int lPrepareResult =
		pFunction != NULL ? pContext->Prepare(pFunction) : asNO_FUNCTION;
#else
	const int lFunctionId = pModule->GetFunctionIdByDecl("int Run()");
	const int lPrepareResult =
		lFunctionId >= 0 ? pContext->Prepare(lFunctionId) : asNO_FUNCTION;
#endif
	if(lPrepareResult < 0)
	{
		std::fprintf(stderr, "Could not prepare AngelScript Run() (%d)\n",
			lPrepareResult);
		pContext->Release();
		pEngine->Release();
		return 5;
	}

	const int lExecuteResult = pContext->Execute();
	const int lScriptResult = static_cast<int>(pContext->GetReturnDWord());
	if(lExecuteResult != asEXECUTION_FINISHED || lScriptResult != 42)
	{
		std::fprintf(stderr,
			"AngelScript native-call test failed (execution=%d, result=%d)\n",
			lExecuteResult, lScriptResult);
		pContext->Release();
		pEngine->Release();
		return 6;
	}

	const char* pReloadScript =
		"int Run()\n"
		"{\n"
		"    return join(split(\"reload:64\", \":\"), \"-\") == \"reload-64\" ? 64 : -64;\n"
		"}\n";
	pModule = pEngine->GetModule("native-call-test", asGM_ALWAYS_CREATE);
	if(pModule == NULL ||
		pModule->AddScriptSection("native-call-reload-test", pReloadScript) < 0 ||
		pModule->Build() < 0)
	{
		std::fprintf(stderr, "AngelScript replacement module did not compile\n");
		pContext->Release();
		pEngine->Release();
		return 7;
	}

#if ANGELSCRIPT_VERSION >= 23000
	pFunction = pModule->GetFunctionByDecl("int Run()");
	const int lReloadPrepareResult =
		pFunction != NULL ? pContext->Prepare(pFunction) : asNO_FUNCTION;
#else
	const int lReloadFunctionId = pModule->GetFunctionIdByDecl("int Run()");
	const int lReloadPrepareResult =
		lReloadFunctionId >= 0 ? pContext->Prepare(lReloadFunctionId) : asNO_FUNCTION;
#endif
	if(lReloadPrepareResult < 0)
	{
		std::fprintf(stderr,
			"Could not prepare replacement AngelScript Run() (%d)\n",
			lReloadPrepareResult);
		pContext->Release();
		pEngine->Release();
		return 8;
	}

	const int lReloadExecuteResult = pContext->Execute();
	const int lReloadScriptResult =
		static_cast<int>(pContext->GetReturnDWord());
	pContext->Release();
	pEngine->Release();

	if(lReloadExecuteResult != asEXECUTION_FINISHED ||
		lReloadScriptResult != 64)
	{
		std::fprintf(stderr,
			"AngelScript replacement-module test failed "
			"(execution=%d, result=%d)\n",
			lReloadExecuteResult, lReloadScriptResult);
		return 9;
	}

	std::printf("AngelScript native ABI/string/array/reload tests passed\n");
	return 0;
}
