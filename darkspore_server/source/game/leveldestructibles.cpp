
// Include
#include "leveldestructibles.h"

#include "config.h"
#include "instance.h"
#include "lua.h"
#include "noun.h"
#include "object.h"
#include "objectmanager.h"

#include "utils/functions.h"

#include <format>
#include <iostream>

// Game
namespace Game {
	static_assert(destructibleNounType == static_cast<uint32_t>(NounType::DestructibleOrnament));

	LevelDestructibles::LevelDestructibles(Instance& game) : mGame(game) {}

	ObjectPtr LevelDestructibles::CreateOne(ObjectManager& objects, const MarkerPtr& marker, uint32_t& gfxState) {
		gfxState = 0;
		auto object = marker ? objects.Create(marker) : nullptr;
		if (!object) {
			return nullptr;
		}

		// INFERRED, as for the doors and teleporters: off, so nothing the client's physics has differs from
		// the server's walks (the navmesh has no hole at any 1-1 machine).
		object->SetHasCollision(false);
		object->MarkLevelScenery();
		// Its health (hasCombatantComponent, with the NPC class's baseHealth scaled as an NPC's): 1 before
		// scaling for every instrument, so any hit that lands breaks it.
		if (Config::GetBool(ConfigKey::CONFIG_LEVEL_BREAKABLES) && object->GetNoun() && object->GetNoun()->HasCombatantComponent() &&
			object->GetNoun()->GetNonPlayerClassData()) {
			object->MakeBreakable();
		}

		// The marker's own state first (a horde door's "default opened"), else the noun's ("alive").
		std::string state = marker->GetDefaultGfxState();
		if (state.empty() && object->GetNoun()) {
			state = object->GetNoun()->GetDefaultGfxState();
		}
		if (!state.empty()) {
			gfxState = utils::hash_id(state);
		}
		return object;
	}

	void LevelDestructibles::Create(const Level& level, const std::vector<std::string>& markersets) {
		if (mCreated) {
			return;
		}
		mCreated = true;

		std::vector<std::pair<std::string, Markerset>> loaded;
		loaded.reserve(markersets.size());
		for (const auto& name : markersets) {
			Markerset markerset;
			if (level.GetMarkerset(name, markerset)) {
				loaded.emplace_back(name, std::move(markerset));
			}
		}
		std::vector<std::pair<std::string, const Markerset*>> sets;
		for (const auto& [name, markerset] : loaded) {
			sets.emplace_back(name, &markerset);
		}

		const auto& nouns = NounDatabase::Instance();
		mSelection = SelectDestructibles(sets, [&nouns](uint32_t id) -> std::optional<uint32_t> {
			const auto noun = nouns.Get(id);
			return noun ? std::optional<uint32_t>(static_cast<uint32_t>(noun->GetType())) : std::nullopt;
		});

		auto& objects = mGame.GetObjectManager();
		size_t failed = 0;
		for (const auto& plan : mSelection.create) {
			uint32_t gfxState = 0;
			const auto object = CreateOne(objects, plan.marker, gfxState);
			if (!object) {
				++failed;
				continue;
			}
			mMade.push_back({ object->GetId(), plan.marker->GetId(), plan.markerset, gfxState, false });
		}

		size_t missing = 0;
		std::string missingNames;
		for (const auto& [noun, count] : mSelection.missingNouns) {
			missing += count;
			missingNames += " " + noun;
		}
		size_t other = 0;
		for (const auto& [_, count] : mSelection.otherTypes) {
			other += count;
		}
		const auto line = std::format("LEVEL destructibles made={} failed={} missingNouns={}{} otherTypes={} markersets={}",
			mMade.size(), failed, missing, missingNames, other, markersets.size());
		std::cout << "Level: " << line.substr(6) << std::endl;
		mGame.GetLua().Trace(line);
	}

	void LevelDestructibles::Update() {
		auto& objects = mGame.GetObjectManager();
		for (auto& made : mMade) {
			if (made.gfxSent || made.gfxState == 0) {
				continue;
			}
			const auto object = objects.Get(made.objectId);
			if (!object || object->IsMarkedForDeletion()) {
				made.gfxSent = true;
				continue;
			}
			if (!object->IsCreated()) {
				continue;
			}
			mGame.SendObjectGfxState(object, made.gfxState);
			made.gfxSent = true;
		}
	}
}
