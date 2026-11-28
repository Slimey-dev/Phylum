// Include
#include "captainaffixes.h"

#include "enginemodifier.h"
#include "lua.h"
#include "noun.h"
#include "object.h"

#include "utils/functions.h"

#include <format>

// Game
namespace Game {
	CaptainAffixes::CaptainAffixes(Lua& lua) : mLua(lua) {}

	bool CaptainAffixes::IsCaptain(const NonPlayerClass& npcClass) {
		return !npcClass.GetEliteAffixes().empty();
	}

	std::vector<std::string> CaptainAffixes::AffixModifiers(const NonPlayerClass& npcClass, int32_t difficulty) {
		std::vector<std::string> modifiers;
		for (const auto& affix : npcClass.GetEliteAffixes()) {
			const auto& npcAffix = affix.GetNpcAffix();
			if (npcAffix && affix.AppliesAt(difficulty) && !npcAffix->GetModifier().empty()) {
				modifiers.push_back(npcAffix->GetModifier());
			}
		}
		return modifiers;
	}

	uint32_t CaptainAffixes::StartCaptain(const Object& captain) {
		const auto affix = NounDatabase::Instance().GetNpcAffix(utils::hash_id("CaptainCreate.NPCAffix"));
		if (!affix || affix->GetModifier().empty()) {
			mLua.Trace(std::format("CAPTAIN object={} skipped=no CaptainCreate.NPCAffix", captain.GetId()));
			return 0;
		}

		const uint32_t id = RequestEngineModifier(mLua, captain.GetId(), affix->GetModifier());
		mLua.Trace(std::format("CAPTAIN object={} modifier={} id={}", captain.GetId(), affix->GetModifier(), id));
		return id;
	}

	size_t CaptainAffixes::MakeElite(const Object& creature, int32_t difficulty) {
		const auto& noun = creature.GetNoun();
		const auto& npcClass = noun ? noun->GetNonPlayerClassData() : nullptr;
		if (!npcClass) {
			return 0;
		}

		size_t started = 0;
		for (const auto& modifier : AffixModifiers(*npcClass, difficulty)) {
			const uint32_t id = RequestEngineModifier(mLua, creature.GetId(), modifier);
			mLua.Trace(std::format("ELITE object={} affix={} id={}", creature.GetId(), modifier, id));
			started += id != 0;
		}
		return started;
	}
}
