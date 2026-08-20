/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#include "LuxVitaControlProfile.h"

#include <iostream>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace
{
	bool Expect(bool abCondition, const char* apMessage)
	{
		if(abCondition) return true;
		std::cerr << apMessage << '\n';
		return false;
	}

	struct cMockStoredBinding
	{
		std::string msPrimary;
		std::string msSecondary;
	};

	typedef std::map<std::string, cMockStoredBinding> tMockKeyConfig;
	typedef std::map<std::string, std::vector<std::string> > tMockActions;

	struct cMockIntrinsicBinding
	{
		const char* mpAction;
		const char* mpInput;
	};

	void AddIntrinsicBindings(tMockActions& aActions,
		eLuxVitaModelClass aModelClass)
	{
		static const cMockIntrinsicBinding handheldBindings[] =
		{
			{"Interact", "Vita.RightShoulder"},
			{"Rotate", "Vita.RightShoulder"}
		};
		static const cMockIntrinsicBinding tvBindings[] =
		{
			{"Attack", "Vita.Ext2.L1"},
			{"Interact", "Vita.Ext2.R1"},
			{"Run", "Vita.Ext2.L2"},
			{"Lean", "Vita.Ext2.R2"},
			{"CrosshairToggle", "Vita.Ext2.L3"},
			{"Rotate", "Vita.Ext2.R3"}
		};
		const cMockIntrinsicBinding* bindings =
			aModelClass == eLuxVitaModelClass_TV ? tvBindings :
			handheldBindings;
		const int count = aModelClass == eLuxVitaModelClass_TV ?
			static_cast<int>(sizeof(tvBindings) / sizeof(tvBindings[0])) :
			static_cast<int>(sizeof(handheldBindings) /
				sizeof(handheldBindings[0]));
		for(int i = 0; i < count; ++i)
		{
			std::vector<std::string>& inputs =
				aActions[bindings[i].mpAction];
			bool hasIntrinsic = false;
			for(size_t j = 0; j < inputs.size(); ++j)
				if(inputs[j] == bindings[i].mpInput) hasIntrinsic = true;
			if(!hasIntrinsic) inputs.push_back(bindings[i].mpInput);
		}
	}

	void SerializeActions(const tMockActions& aActions,
		tMockKeyConfig& aConfig)
	{
		for(tMockActions::const_iterator it = aActions.begin();
			it != aActions.end(); ++it)
		{
			cMockStoredBinding& stored = aConfig[it->first];
			stored.msPrimary.clear();
			stored.msSecondary.clear();
			int field = 0;
			for(size_t i = 0; i < it->second.size() && field < 2; ++i)
			{
				const std::string& input = it->second[i];
				const size_t separator = input.find('.');
				const std::string type = input.substr(0, separator);
				if(!LuxVitaCanSerializeInputType(type.c_str())) continue;
				if(field++ == 0) stored.msPrimary = input;
				else stored.msSecondary = input;
			}
		}
	}

	tMockActions LoadMockProfile(tMockKeyConfig& aConfig, int& alVersion,
		eLuxVitaModelClass& aStoredModelClass,
		eLuxVitaModelClass aRuntimeModelClass)
	{
		tMockActions actions;
		if(LuxVitaShouldMigrateControlProfile(alVersion,
			aStoredModelClass, aRuntimeModelClass))
		{
			int count = 0;
			const cLuxVitaProductionActionBinding* bindings =
				LuxVitaProductionActionBindings(aRuntimeModelClass, count);
			for(int i = 0; i < count; ++i)
			{
				std::vector<std::string>& inputs =
					actions[bindings[i].mpAction];
				if(bindings[i].mpPrimary[0])
					inputs.push_back(bindings[i].mpPrimary);
				if(bindings[i].mpSecondary[0])
					inputs.push_back(bindings[i].mpSecondary);
			}
			AddIntrinsicBindings(actions, aRuntimeModelClass);
			// Production ordering: serialize first, marker last. A direct config
			// save at this point therefore cannot persist new marker/old keys.
			SerializeActions(actions, aConfig);
			alVersion = kLuxVitaControlProfileVersion;
			aStoredModelClass = aRuntimeModelClass;
		}
		else
		{
			for(tMockKeyConfig::const_iterator it = aConfig.begin();
				it != aConfig.end(); ++it)
			{
				if(!it->second.msPrimary.empty())
					actions[it->first].push_back(it->second.msPrimary);
				if(!it->second.msSecondary.empty())
					actions[it->first].push_back(it->second.msSecondary);
			}
			AddIntrinsicBindings(actions, aRuntimeModelClass);
		}
		return actions;
	}

	int CountInput(const std::vector<std::string>& aInputs,
		const std::string& asInput)
	{
		int count = 0;
		for(size_t i = 0; i < aInputs.size(); ++i)
			if(aInputs[i] == asInput) ++count;
		return count;
	}
}

int main()
{
	const eLuxVitaModelClass handheld = eLuxVitaModelClass_Handheld;
	const eLuxVitaModelClass tv = eLuxVitaModelClass_TV;

	if(!Expect(LuxVitaModelClassFromKernelResult(1) == tv &&
		LuxVitaModelClassFromKernelResult(0) == handheld &&
		LuxVitaModelClassFromKernelResult(-1) == handheld &&
		LuxVitaModelClassFromKernelResult(2) == handheld,
		"only sceKernelIsPSVitaTV()==1 may select the PS TV profile"))
		return 1;
	if(!Expect(LuxVitaModelHasTouchAndMotion(handheld) &&
		LuxVitaModelUsesSyntheticUseRotate(handheld) &&
		!LuxVitaModelUsesExt2GameplayFallback(handheld) &&
		!LuxVitaModelHasTouchAndMotion(tv) &&
		!LuxVitaModelUsesSyntheticUseRotate(tv) &&
		LuxVitaModelUsesExt2GameplayFallback(tv),
		"PS TV must gate phantom handheld input and enable Ext2 gameplay input"))
		return 1;

	cLuxVitaTVExt2InputPolicy ext2;
	const unsigned int ext2All =
		eLuxVitaExt2ButtonMask_LeftShoulder |
		eLuxVitaExt2ButtonMask_RightShoulder |
		eLuxVitaExt2ButtonMask_LeftTrigger |
		eLuxVitaExt2ButtonMask_RightTrigger |
		eLuxVitaExt2ButtonMask_LeftStickClick |
		eLuxVitaExt2ButtonMask_RightStickClick;
	if(!Expect(eLuxVitaExt2ButtonMask_LeftStickClick == 0x00000002 &&
		eLuxVitaExt2ButtonMask_RightStickClick == 0x00000004 &&
		eLuxVitaExt2ButtonMask_LeftTrigger == 0x00000100 &&
		eLuxVitaExt2ButtonMask_RightTrigger == 0x00000200 &&
		eLuxVitaExt2ButtonMask_LeftShoulder == 0x00000400 &&
		eLuxVitaExt2ButtonMask_RightShoulder == 0x00000800 &&
		ext2All == eLuxVitaExt2ButtonMask_All,
		"host Ext2 masks must match the six VitaSDK controller bits")) return 1;
	ext2.UpdateFromRead(1, ext2All | 0x00004000);
	if(!Expect(ext2.GetButtons() == ext2All &&
		ext2.IsDown(eLuxVitaButton_LeftShoulder) &&
		ext2.IsDown(eLuxVitaButton_RightShoulder) &&
		ext2.IsDown(eLuxVitaButton_LeftTrigger) &&
		ext2.IsDown(eLuxVitaButton_RightTrigger) &&
		ext2.IsDown(eLuxVitaButton_LeftStickClick) &&
		ext2.IsDown(eLuxVitaButton_RightStickClick) &&
		!ext2.IsDown(eLuxVitaButton_Cross),
		"successful Ext2 reads must expose only the six fixed gameplay bits"))
		return 1;
	ext2.UpdateFromRead(0, ext2All);
	if(!Expect(ext2.GetButtons() == 0,
		"an empty Ext2 read must clear every native button")) return 1;
	ext2.UpdateFromRead(1, eLuxVitaExt2ButtonMask_RightTrigger);
	if(!Expect(ext2.IsDown(eLuxVitaButton_RightTrigger) &&
		!ext2.IsDown(eLuxVitaButton_LeftTrigger),
		"Ext2 trigger bits must remain independently addressable")) return 1;
	ext2.UpdateFromRead(-1, ext2All);
	if(!Expect(ext2.GetButtons() == 0,
		"a failed Ext2 read must fail closed instead of retaining held input"))
		return 1;
	if(!Expect(LuxVitaGetSdlButton(eLuxVitaButton_Cross) ==
		eLuxVitaSdlButton_A &&
		LuxVitaGetSdlButton(eLuxVitaButton_Circle) == eLuxVitaSdlButton_B &&
		LuxVitaGetSdlButton(eLuxVitaButton_Square) == eLuxVitaSdlButton_X &&
		LuxVitaGetSdlButton(eLuxVitaButton_Triangle) == eLuxVitaSdlButton_Y,
		"Vita face buttons must use SDL's Cross=A, Circle=B, Square=X, Triangle=Y mapping"))
		return 1;
	if(!Expect(LuxVitaGetSdlButton(eLuxVitaButton_Select) ==
		eLuxVitaSdlButton_Back &&
		LuxVitaGetSdlButton(eLuxVitaButton_Start) == eLuxVitaSdlButton_Start,
		"Select and Start must use SDL Back and Start")) return 1;

	for(int i = eLuxVitaButton_Cross; i <= eLuxVitaButton_DpadRight; ++i)
	{
		const eLuxVitaButton button = static_cast<eLuxVitaButton>(i);
		if(!Expect(LuxVitaButtonExists(handheld, button),
			"every physical handheld button must be marked available")) return 1;
		if(!Expect(LuxVitaGetGameplayBinding(handheld, button) !=
			eLuxVitaGameplayBinding_None,
			"every physical handheld button must have a gameplay role")) return 1;
	}
	for(int i = eLuxVitaButton_LeftTrigger;
		i <= eLuxVitaButton_RightStickClick; ++i)
	{
		const eLuxVitaButton button = static_cast<eLuxVitaButton>(i);
		if(!Expect(!LuxVitaButtonExists(handheld, button) &&
			LuxVitaGetGameplayBinding(handheld, button) ==
				eLuxVitaGameplayBinding_None,
			"L2/R2/L3/R3 must never be required on handheld Vita")) return 1;
	}
	for(int i = eLuxVitaButton_Cross;
		i < eLuxVitaButton_LastEnum; ++i)
	{
		const eLuxVitaButton button = static_cast<eLuxVitaButton>(i);
		if(!Expect(LuxVitaButtonExists(tv, button) &&
			LuxVitaGetGameplayBinding(tv, button) !=
				eLuxVitaGameplayBinding_None,
			"PS TV must assign every full-controller button")) return 1;
	}

	if(!Expect(
		LuxVitaGetGameplayBinding(handheld, eLuxVitaButton_Cross) ==
			eLuxVitaGameplayBinding_Jump &&
		LuxVitaGetGameplayBinding(handheld, eLuxVitaButton_Circle) ==
			eLuxVitaGameplayBinding_Crouch &&
		LuxVitaGetGameplayBinding(handheld, eLuxVitaButton_Square) ==
			eLuxVitaGameplayBinding_AttackOrThrow &&
		LuxVitaGetGameplayBinding(handheld, eLuxVitaButton_Triangle) ==
			eLuxVitaGameplayBinding_Lantern,
		"face-button gameplay layout must match the Vita design")) return 1;
	if(!Expect(
		LuxVitaGetGameplayBinding(handheld, eLuxVitaButton_LeftShoulder) ==
			eLuxVitaGameplayBinding_Run &&
		LuxVitaGetGameplayBinding(handheld, eLuxVitaButton_RightShoulder) ==
			eLuxVitaGameplayBinding_UseOrRotate &&
		LuxVitaGetGameplayBinding(handheld, eLuxVitaButton_Start) ==
			eLuxVitaGameplayBinding_Pause &&
		LuxVitaGetGameplayBinding(handheld, eLuxVitaButton_Select) ==
			eLuxVitaGameplayBinding_Inventory,
		"shoulders, Pause, and Select Inventory must match the Vita layout"))
		return 1;
	if(!Expect(
		LuxVitaGetGameplayBinding(handheld, eLuxVitaButton_DpadLeft) ==
			eLuxVitaGameplayBinding_RecentText &&
		LuxVitaGetGameplayBinding(handheld, eLuxVitaButton_DpadRight) ==
			eLuxVitaGameplayBinding_QuestLog &&
		LuxVitaGetGameplayBinding(handheld, eLuxVitaButton_DpadUp) ==
			eLuxVitaGameplayBinding_HeldObjectFarther &&
		LuxVitaGetGameplayBinding(handheld, eLuxVitaButton_DpadDown) ==
			eLuxVitaGameplayBinding_HeldObjectCloser,
		"D-pad shortcuts and held-object depth must be preserved")) return 1;

	if(!Expect(
		LuxVitaGetGameplayBinding(tv, eLuxVitaButton_Cross) ==
			eLuxVitaGameplayBinding_Jump &&
		LuxVitaGetGameplayBinding(tv, eLuxVitaButton_Circle) ==
			eLuxVitaGameplayBinding_Crouch &&
		LuxVitaGetGameplayBinding(tv, eLuxVitaButton_Square) ==
			eLuxVitaGameplayBinding_Lantern &&
		LuxVitaGetGameplayBinding(tv, eLuxVitaButton_Triangle) ==
			eLuxVitaGameplayBinding_Journal &&
		LuxVitaGetGameplayBinding(tv, eLuxVitaButton_LeftShoulder) ==
			eLuxVitaGameplayBinding_AttackOrThrow &&
		LuxVitaGetGameplayBinding(tv, eLuxVitaButton_RightShoulder) ==
			eLuxVitaGameplayBinding_Interact &&
		LuxVitaGetGameplayBinding(tv, eLuxVitaButton_LeftTrigger) ==
			eLuxVitaGameplayBinding_Run &&
		LuxVitaGetGameplayBinding(tv, eLuxVitaButton_RightTrigger) ==
			eLuxVitaGameplayBinding_LeanModifier &&
		LuxVitaGetGameplayBinding(tv, eLuxVitaButton_LeftStickClick) ==
			eLuxVitaGameplayBinding_CrosshairToggle &&
		LuxVitaGetGameplayBinding(tv, eLuxVitaButton_RightStickClick) ==
			eLuxVitaGameplayBinding_Rotate,
		"PS TV must use desktop-style full-controller gameplay defaults"))
		return 1;

	if(!Expect(LuxVitaGetUiBinding(eLuxVitaButton_Cross) ==
		eLuxVitaUiBinding_Accept &&
		LuxVitaGetUiBinding(eLuxVitaButton_Circle) == eLuxVitaUiBinding_Cancel &&
		LuxVitaGetUiBinding(eLuxVitaButton_Start) == eLuxVitaUiBinding_Cancel,
		"Cross/Circle/Start must provide conventional menu controls")) return 1;
	if(!Expect(LuxVitaGetUiBinding(eLuxVitaButton_LeftShoulder) ==
		eLuxVitaUiBinding_PreviousPage &&
		LuxVitaGetUiBinding(eLuxVitaButton_RightShoulder) ==
		eLuxVitaUiBinding_NextPage,
		"shoulders must remain available for UI paging")) return 1;
	if(!Expect(LuxVitaGetUiBinding(eLuxVitaButton_Square) ==
		eLuxVitaUiBinding_None &&
		LuxVitaGetUiBinding(eLuxVitaButton_Triangle) == eLuxVitaUiBinding_None,
		"Square/Triangle must not inherit desktop UIDelete/UIClear shortcuts"))
		return 1;

	if(!Expect(LuxVitaGetStickBinding(eLuxVitaStick_Left, false) ==
		eLuxVitaStickBinding_Move &&
		LuxVitaGetStickBinding(eLuxVitaStick_Left, true) ==
		eLuxVitaStickBinding_Move,
		"left stick must keep movement while an object rotates")) return 1;
	if(!Expect(LuxVitaGetStickBinding(eLuxVitaStick_Right, false) ==
		eLuxVitaStickBinding_Look &&
		LuxVitaGetStickBinding(eLuxVitaStick_Right, true) ==
		eLuxVitaStickBinding_RotateGrabbedObject,
		"right stick must switch from look to grabbed-object rotation")) return 1;

	if(!Expect(LuxVitaShouldMigrateControlProfile(0, handheld, handheld) &&
		LuxVitaShouldMigrateControlProfile(-7, handheld, handheld) &&
		LuxVitaShouldMigrateControlProfile(2, handheld, handheld) &&
		!LuxVitaShouldMigrateControlProfile(kLuxVitaControlProfileVersion,
			handheld, handheld) &&
		!LuxVitaShouldMigrateControlProfile(8, tv, tv) &&
		LuxVitaShouldMigrateControlProfile(kLuxVitaControlProfileVersion,
			eLuxVitaModelClass_Invalid, handheld) &&
		LuxVitaShouldMigrateControlProfile(kLuxVitaControlProfileVersion,
			handheld, tv) &&
		LuxVitaShouldMigrateControlProfile(25, tv, handheld),
		"old/unknown/model-switched profiles must migrate while a stable "
		"current or future class preserves remaps")) return 1;

	int productionCount = 0;
	const cLuxVitaProductionActionBinding* production =
		LuxVitaProductionActionBindings(handheld, productionCount);
	if(!Expect(productionCount == 19,
		"production Vita table must cover every configurable action")) return 1;
	std::set<std::string> productionActions;
	for(int i = 0; i < productionCount; ++i)
	{
		if(!Expect(productionActions.insert(production[i].mpAction).second,
			"production Vita action entries must be unique")) return 1;
		const char* fields[] =
			{production[i].mpPrimary, production[i].mpSecondary};
		for(int field = 0; field < 2; ++field)
		{
			const std::string input = fields[field];
			if(!Expect(input.find("Keyboard.") != 0 &&
				input.find("MouseButton.") != 0 &&
				input.find("Trigger") == std::string::npos &&
				input.find("RightShoulder") == std::string::npos &&
				input.find("LeftStick") == std::string::npos &&
				input.find("RightStick") == std::string::npos,
				"production Vita keys must not contain desktop or unavailable "
				"handheld controls")) return 1;
		}
	}
	const char* expectedProductionActions[] =
	{
		"Inventory", "Journal", "QuestLog", "RecentText",
		"CrosshairToggle", "Forward", "Backward", "Right", "Left",
		"LeanRight", "LeanLeft", "Lean", "Attack", "Interact",
		"Rotate", "Lantern", "Run", "Crouch", "Jump"
	};
	for(size_t i = 0; i < sizeof(expectedProductionActions) /
		sizeof(expectedProductionActions[0]); ++i)
	{
		if(!Expect(productionActions.count(expectedProductionActions[i]) == 1,
			"production Vita table is missing a configurable action")) return 1;
	}
	const cLuxVitaProductionActionBinding* interact =
		LuxVitaFindProductionActionBinding(handheld, "Interact");
	const cLuxVitaProductionActionBinding* rotate =
		LuxVitaFindProductionActionBinding(handheld, "Rotate");
	const cLuxVitaProductionActionBinding* inventory =
		LuxVitaFindProductionActionBinding(handheld, "Inventory");
	const cLuxVitaProductionActionBinding* attack =
		LuxVitaFindProductionActionBinding(handheld, "Attack");
	const cLuxVitaProductionActionBinding* crouch =
		LuxVitaFindProductionActionBinding(handheld, "Crouch");
	if(!Expect(interact && rotate && interact->mpPrimary[0] == '\0' &&
		interact->mpSecondary[0] == '\0' && rotate->mpPrimary[0] == '\0' &&
		rotate->mpSecondary[0] == '\0' &&
		inventory && std::string(inventory->mpPrimary) ==
			"GamepadButton.Button Back" &&
		attack && std::string(attack->mpPrimary) ==
			"GamepadButton.Button X" &&
		crouch && std::string(crouch->mpPrimary) ==
			"GamepadButton.Button B" &&
		!LuxVitaCanSerializeInputType("Vita") &&
		!LuxVitaCanSerializeInputType("Touch") &&
		LuxVitaCanSerializeInputType("GamepadButton"),
		"intrinsic R/touch inputs must never occupy persisted key slots"))
		return 1;

	int tvProductionCount = 0;
	const cLuxVitaProductionActionBinding* tvProduction =
		LuxVitaProductionActionBindings(tv, tvProductionCount);
	if(!Expect(tvProductionCount == 19 &&
		tvProduction != production,
		"PS TV must have a complete, distinct persisted profile")) return 1;
	const cLuxVitaProductionActionBinding* tvJournal =
		LuxVitaFindProductionActionBinding(tv, "Journal");
	const cLuxVitaProductionActionBinding* tvLantern =
		LuxVitaFindProductionActionBinding(tv, "Lantern");
	const cLuxVitaProductionActionBinding* tvAttack =
		LuxVitaFindProductionActionBinding(tv, "Attack");
	const cLuxVitaProductionActionBinding* tvInteract =
		LuxVitaFindProductionActionBinding(tv, "Interact");
	const cLuxVitaProductionActionBinding* tvRun =
		LuxVitaFindProductionActionBinding(tv, "Run");
	const cLuxVitaProductionActionBinding* tvLean =
		LuxVitaFindProductionActionBinding(tv, "Lean");
	const cLuxVitaProductionActionBinding* tvCrosshair =
		LuxVitaFindProductionActionBinding(tv, "CrosshairToggle");
	const cLuxVitaProductionActionBinding* tvRotate =
		LuxVitaFindProductionActionBinding(tv, "Rotate");
	if(!Expect(tvJournal && std::string(tvJournal->mpPrimary) ==
			"GamepadButton.Button Y" &&
		tvLantern && std::string(tvLantern->mpPrimary) ==
			"GamepadButton.Button X" &&
		tvAttack && std::string(tvAttack->mpPrimary) ==
			"GamepadButton.Button LeftShoulder" &&
		tvInteract && std::string(tvInteract->mpPrimary) ==
			"GamepadButton.Button RightShoulder" &&
		tvRun && std::string(tvRun->mpPrimary) ==
			"GamepadAxis.Axis LeftTrigger.Positive" &&
		tvLean && std::string(tvLean->mpPrimary) ==
			"GamepadAxis.Axis RightTrigger.Positive" &&
		tvCrosshair && std::string(tvCrosshair->mpPrimary) ==
			"GamepadButton.Button LeftStick" &&
		tvRotate && std::string(tvRotate->mpPrimary) ==
			"GamepadButton.Button RightStick",
		"PS TV persisted defaults must match the full-controller design"))
		return 1;

	// Missing marker: replace a desktop profile, serialize it, then model the
	// direct SetProfile save/reload path.
	tMockKeyConfig missingConfig;
	missingConfig["Forward"].msPrimary = "Keyboard.W";
	missingConfig["Interact"].msPrimary = "MouseButton.Left";
	missingConfig["Run"].msSecondary = "Keyboard.LeftShift";
	int missingVersion = 0;
	eLuxVitaModelClass missingModel = eLuxVitaModelClass_Invalid;
	tMockActions migrated = LoadMockProfile(missingConfig, missingVersion,
		missingModel, handheld);
	if(!Expect(missingVersion == kLuxVitaControlProfileVersion &&
		missingModel == handheld &&
		missingConfig["Forward"].msPrimary ==
			"GamepadAxis.Axis LeftY.Negative" &&
		missingConfig["Interact"].msPrimary.empty() &&
		missingConfig["Interact"].msSecondary.empty() &&
		CountInput(migrated["Interact"], "Vita.RightShoulder") == 1 &&
		CountInput(migrated["Rotate"], "Vita.RightShoulder") == 1,
		"missing profile migration must atomically replace desktop keys and "
		"add one intrinsic R binding")) return 1;
	tMockKeyConfig directSavedConfig = missingConfig;
	int directSavedVersion = missingVersion;
	eLuxVitaModelClass directSavedModel = missingModel;
	tMockActions reloaded =
		LoadMockProfile(directSavedConfig, directSavedVersion,
			directSavedModel, handheld);
	if(!Expect(directSavedConfig["Forward"].msPrimary ==
			"GamepadAxis.Axis LeftY.Negative" &&
		CountInput(reloaded["Interact"], "Vita.RightShoulder") == 1 &&
		CountInput(reloaded["Rotate"], "Vita.RightShoulder") == 1,
		"direct-save/reload must keep migrated keys coherent without duplicate R"))
		return 1;

	int negativeVersion = -1;
	eLuxVitaModelClass negativeModel = handheld;
	tMockKeyConfig negativeConfig;
	negativeConfig["Jump"].msPrimary = "Keyboard.Space";
	LoadMockProfile(negativeConfig, negativeVersion, negativeModel, handheld);
	if(!Expect(negativeVersion == kLuxVitaControlProfileVersion &&
		negativeConfig["Jump"].msPrimary == "GamepadButton.Button A",
		"negative profile versions must rebuild from production defaults"))
		return 1;

	tMockKeyConfig staleV1Config;
	staleV1Config["Inventory"].msPrimary = "GamepadButton.Button X";
	staleV1Config["Attack"].msPrimary = "GamepadButton.Button B";
	staleV1Config["Crouch"].msPrimary = "GamepadButton.Button Back";
	int staleV1Version = 1;
	eLuxVitaModelClass staleV1Model = handheld;
	LoadMockProfile(staleV1Config, staleV1Version, staleV1Model, handheld);
	if(!Expect(staleV1Version == kLuxVitaControlProfileVersion &&
		staleV1Config["Inventory"].msPrimary ==
			"GamepadButton.Button Back" &&
		staleV1Config["Attack"].msPrimary ==
			"GamepadButton.Button X" &&
		staleV1Config["Crouch"].msPrimary ==
			"GamepadButton.Button B",
		"stale v1 candidate mappings must migrate coherently to the v2 layout"))
		return 1;

	for(int preservedVersion = kLuxVitaControlProfileVersion;
		preservedVersion <= kLuxVitaControlProfileVersion + 1;
		++preservedVersion)
	{
		tMockKeyConfig preservedConfig;
		preservedConfig["Jump"].msPrimary = "GamepadButton.Button Y";
		preservedConfig["Forward"].msPrimary.clear();
		int version = preservedVersion == kLuxVitaControlProfileVersion ?
			preservedVersion : 25;
		eLuxVitaModelClass preservedModel = handheld;
		tMockActions preserved = LoadMockProfile(preservedConfig, version,
			preservedModel, handheld);
		if(!Expect(version == (preservedVersion ==
				kLuxVitaControlProfileVersion ? preservedVersion : 25) &&
			preserved["Jump"][0] == "GamepadButton.Button Y" &&
			preserved["Forward"].empty(),
			"current and future profile markers must preserve custom and empty remaps"))
			return 1;
	}

	// A stable PS TV class preserves later remaps, while changing device class
	// installs the new device's usable defaults exactly once.
	tMockKeyConfig switchedConfig;
	switchedConfig["Attack"].msPrimary = "GamepadButton.Button X";
	switchedConfig["Interact"].msPrimary.clear();
	int switchedVersion = kLuxVitaControlProfileVersion;
	eLuxVitaModelClass switchedModel = handheld;
	tMockActions switchedToTV = LoadMockProfile(switchedConfig,
		switchedVersion, switchedModel, tv);
	if(!Expect(switchedModel == tv &&
		switchedConfig["Attack"].msPrimary ==
			"GamepadButton.Button LeftShoulder" &&
		switchedConfig["Interact"].msPrimary ==
			"GamepadButton.Button RightShoulder" &&
		CountInput(switchedToTV["Attack"], "Vita.Ext2.L1") == 1 &&
		CountInput(switchedToTV["Interact"], "Vita.Ext2.R1") == 1 &&
		CountInput(switchedToTV["Run"], "Vita.Ext2.L2") == 1 &&
		CountInput(switchedToTV["Lean"], "Vita.Ext2.R2") == 1 &&
		CountInput(switchedToTV["CrosshairToggle"], "Vita.Ext2.L3") == 1 &&
		CountInput(switchedToTV["Rotate"], "Vita.Ext2.R3") == 1,
		"handheld-to-TV switch must add all fixed Ext2 gameplay fallbacks"))
		return 1;
	switchedConfig["Attack"].msPrimary = "GamepadButton.Button Y";
	tMockActions stableTV = LoadMockProfile(switchedConfig, switchedVersion,
		switchedModel, tv);
	if(!Expect(stableTV["Attack"][0] == "GamepadButton.Button Y" &&
		switchedConfig["Attack"].msPrimary == "GamepadButton.Button Y" &&
		CountInput(stableTV["Attack"], "Vita.Ext2.L1") == 1,
		"stable PS TV must preserve remaps and add one intrinsic fallback"))
		return 1;
	AddIntrinsicBindings(stableTV, tv);
	AddIntrinsicBindings(stableTV, tv);
	if(!Expect(CountInput(stableTV["Attack"], "Vita.Ext2.L1") == 1 &&
		CountInput(stableTV["Interact"], "Vita.Ext2.R1") == 1 &&
		CountInput(stableTV["Run"], "Vita.Ext2.L2") == 1 &&
		CountInput(stableTV["Lean"], "Vita.Ext2.R2") == 1 &&
		CountInput(stableTV["CrosshairToggle"], "Vita.Ext2.L3") == 1 &&
		CountInput(stableTV["Rotate"], "Vita.Ext2.R3") == 1,
		"state/config rebuilds must not accumulate duplicate Ext2 bindings"))
		return 1;
	tMockKeyConfig serializedTV = switchedConfig;
	SerializeActions(stableTV, serializedTV);
	if(!Expect(serializedTV["Attack"].msPrimary ==
		"GamepadButton.Button Y" &&
		serializedTV["Attack"].msSecondary.empty() &&
		serializedTV["Interact"].msPrimary ==
			"GamepadButton.Button RightShoulder" &&
		serializedTV["Interact"].msSecondary.empty(),
		"fixed Ext2 fallbacks must never occupy serialized remap slots"))
		return 1;
	tMockActions switchedBack = LoadMockProfile(switchedConfig,
		switchedVersion, switchedModel, handheld);
	if(!Expect(switchedModel == handheld &&
		switchedConfig["Attack"].msPrimary == "GamepadButton.Button X" &&
		switchedConfig["Interact"].msPrimary.empty() &&
		CountInput(switchedBack["Interact"], "Vita.RightShoulder") == 1,
		"TV-to-handheld switch must restore handheld defaults and intrinsic R"))
		return 1;

	cLuxVitaDebugChordPolicy chord;
	chord.Update(false, true);
	if(!Expect(!chord.ConsumesSelectThisFrame() &&
		!chord.ConsumeDumpRequest(),
		"Select alone must open Inventory immediately with no chord latency"))
		return 1;
	chord.Update(false, false);
	if(!Expect(!chord.ConsumesSelectThisFrame(),
		"Select-alone release must not be consumed")) return 1;

	chord.Reset();
	chord.Update(true, false);
	if(!Expect(!chord.SuppressesUpThisFrame() &&
		!chord.ConsumeDumpRequest(),
		"Up alone must provide immediate held-object depth")) return 1;
	chord.Update(true, true);
	if(!Expect(chord.ConsumesSelectThisFrame() &&
		chord.SuppressesUpThisFrame() && chord.ConsumeDumpRequest() &&
		!chord.ConsumeDumpRequest(),
		"Up-held then Select-down must capture both actions and dump once"))
		return 1;
	chord.Update(false, true);
	if(!Expect(chord.ConsumesSelectThisFrame() &&
		!chord.SuppressesUpThisFrame() && !chord.ConsumeDumpRequest(),
		"Select must stay captured when Up releases first")) return 1;
	chord.Update(true, true);
	if(!Expect(chord.ConsumesSelectThisFrame() &&
		chord.SuppressesUpThisFrame() && !chord.ConsumeDumpRequest(),
		"re-pressed Up must remain suppressed without another dump")) return 1;
	chord.Update(true, false);
	if(!Expect(chord.ConsumesSelectThisFrame() &&
		!chord.HasCapturedSelect(),
		"captured Select must be consumed through its physical release frame"))
		return 1;
	chord.Update(true, false);
	if(!Expect(!chord.ConsumesSelectThisFrame() &&
		!chord.SuppressesUpThisFrame(),
		"capture must end immediately after the Select release frame")) return 1;

	chord.Reset();
	chord.Update(true, true);
	if(!Expect(!chord.ConsumesSelectThisFrame() &&
		!chord.ConsumeDumpRequest(),
		"simultaneous Up/Select from idle must not trigger the directional chord"))
		return 1;
	chord.Reset();
	chord.Update(false, true);
	chord.Update(true, true);
	if(!Expect(!chord.ConsumesSelectThisFrame() &&
		!chord.ConsumeDumpRequest(),
		"Select-first then Up must not trigger the directional chord")) return 1;

	std::cout << "Vita controller profile tests passed\n";
	return 0;
}
