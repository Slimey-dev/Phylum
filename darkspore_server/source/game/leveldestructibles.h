
#ifndef _GAME_LEVELDESTRUCTIBLES_HEADER
#define _GAME_LEVELDESTRUCTIBLES_HEADER

// Include
#include "predefined.h"
#include "destructibles.h"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

// Game
namespace Game {
	class Instance;
	class ObjectManager;

	// LevelDestructibles
	// The level's destructibles as networked objects (LEVEL_DESTRUCTIBLES, docs/level-objects.md), made once
	// per level at the first player's start from the markersets the client loads
	// (Instance::ClientDrawnMarkersets, not the server's own pick). Each is made from its marker as the doors
	// are: the marker's noun, position, orientation, scale and marker id, the noun's team (0), no collision
	// (affectsNavMesh is false and the navmesh has no hole there, so the server's walks go through; INFERRED
	// that the client's own physics then lets heroes through too). Each is sent its ObjectCreate, the
	// attribute block its NPC class gives it (Object::Initialize: MaxHealth from baseHealth 1, scaled as for
	// NPCs, 0.6 in 1-1, and CriticalRating 5), its agent blackboard, and its default graphics state ("alive")
	// as SetObjectGfxState once the client has it. They are level scenery (Object::IsLevelScenery): no AI, no
	// passive, not found by the server's own area queries. With LEVEL_BREAKABLES each gets its health and can
	// be hit and broken (Object::IsBreakable, docs/level-objects.md "Breaking them"). With it off there is no
	// CombatantData: the server's health is 0, and the client keeps the placeholder 100 its combatant set-up
	// writes in client mode (0x9d8e60).
	class LevelDestructibles {
		public:
			struct Made {
				uint32_t objectId = 0;
				uint32_t markerId = 0;
				std::string markerset;
				// hash of the graphics state sent after the create, 0 for none.
				uint32_t gfxState = 0;
				bool gfxSent = false;
			};

			explicit LevelDestructibles(Instance& game);

			// Makes the destructibles of these markersets of the level, once (each arriving player calls it).
			void Create(const Level& level, const std::vector<std::string>& markersets);
			// Sends each one's graphics state once the clients have its ObjectCreate.
			void Update();

			bool IsCreated() const { return mCreated; }
			const std::vector<Made>& GetMade() const { return mMade; }
			const DestructibleSelection& GetSelection() const { return mSelection; }

			// One marker made into a destructible as the level makes them (the self-check makes one by hand).
			// The graphics state to send after its create is returned in `gfxState` (0 for none).
			static ObjectPtr CreateOne(ObjectManager& objects, const MarkerPtr& marker, uint32_t& gfxState);

		private:
			Instance& mGame;
			DestructibleSelection mSelection;
			std::vector<Made> mMade;
			bool mCreated = false;
	};
}

#endif
