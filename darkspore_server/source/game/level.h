
#ifndef _GAME_LEVEL_HEADER
#define _GAME_LEVEL_HEADER

// Include
#include "navmesh.h"
#include "noun.h"

#include <glm/gtc/quaternion.hpp>

#include <unordered_map>
#include <memory>
#include <string_view>

// Game
namespace Game {
	// TriggerVolumeShape
	enum class TriggerVolumeShape : uint32_t {
		Sphere = 0,
		Box,
		Capsule
	};

	// TriggerVolumeActivationType
	// Who sets a level trigger off, as the client tests it on enter (0xa16130) and exit (0xa161d0).
	// "A player" is an object a player controls (0x9e4970, object + 0x5c); the client keeps one
	// inside flag per player slot (object + 0x55) for types 2 and 3.
	enum class TriggerVolumeActivationType : uint32_t {
		// Enter and exit for any object.
		AnyObject = 0,
		// Enter and exit for a player.
		Player,
		// Enter for the first player in (no other player was inside), exit for the last one out.
		FirstPlayerIn,
		// Enter once every player is inside, exit for any player that leaves.
		AllPlayers
	};

	// TriggerVolumeEvents
	// The named level events a trigger raises (resolved by 0xa16f40 from def + 0x54/0x58/0x5c).
	class TriggerVolumeEvents {
		public:
			void Read(pugi::xml_node node);

			const std::string& GetOnEnter() const { return mOnEnter; }
			const std::string& GetOnExit() const { return mOnExit; }

		private:
			std::string mOnEnter;
			std::string mOnExit;
	};

	// TriggerVolumeData
	class TriggerVolumeData {
		public:
			void Read(pugi::xml_node node);

			const BoundingBox& GetBoundingBox() const;

			const glm::vec3& GetOffset() const;

			TriggerVolumeShape GetShape() const;
			TriggerVolumeActivationType GetActivationType() const;

			float GetTimeToActivate() const;

			// The sizes as the data gives them. A box's are full sizes: the client halves them
			// for its physics box (0xa16f40).
			float GetSphereRadius() const { return mSphereRadius; }
			float GetBoxWidth() const { return mBoxWidth; }
			float GetBoxLength() const { return mBoxLength; }
			float GetBoxHeight() const { return mBoxHeight; }
			float GetCapsuleRadius() const { return mCapsuleRadius; }
			float GetCapsuleHeight() const { return mCapsuleHeight; }

			// Native callbacks, by name (registered by 0xa173a0).
			const std::string& GetOnEnter() const { return mOnEnter; }
			const std::string& GetOnExit() const { return mOnExit; }
			// Lua functions, by dotted name ("nTutorial_SoloSupportUnlock.main").
			const std::string& GetLuaCallbackOnEnter() const { return mLuaCallbackOnEnter; }
			const std::string& GetLuaCallbackOnExit() const { return mLuaCallbackOnExit; }
			const TriggerVolumeEvents& GetEvents() const { return mEvents; }

			bool IsTriggerOnceOnly() const { return mTriggerOnceOnly; }
			// Fires only for a player who has not beaten the level (0xa15fb0 tests player + 0x125c).
			bool TriggersIfNotBeaten() const { return mTriggerIfNotBeaten; }
			// Not made on a client (0xa16f40 checks def + 0x78 against IsClient).
			bool IsServerOnly() const { return mServerOnly; }

		private:
			BoundingBox mBoundingBox;

			TriggerVolumeEvents mEvents;

			glm::vec3 mOffset {};

			std::string mOnEnter;
			std::string mOnExit;
			std::string mOnStay;
			std::string mLuaCallbackOnEnter;
			std::string mLuaCallbackOnExit;
			std::string mLuaCallbackOnStay;

			TriggerVolumeShape mShape = TriggerVolumeShape::Sphere;
			TriggerVolumeActivationType mActivationType = TriggerVolumeActivationType::AnyObject;

			float mTimeToActivate = 0;
			float mSphereRadius = 0;
			float mBoxWidth = 0;
			float mBoxLength = 0;
			float mBoxHeight = 0;
			float mCapsuleRadius = 0;
			float mCapsuleHeight = 0;

			bool mUseObjectDimensions = false;
			bool mIsKinematic = false;
			bool mPersistentTimer = false;
			bool mTriggerOnceOnly = false;
			bool mTriggerIfNotBeaten = false;
			bool mServerOnly = false;
	};

	// SpawnTriggerData
	// A director marker's spawnTrigger (SharedComponentData + 0x0c): the horde and boss triggers.
	class SpawnTriggerData {
		public:
			void Read(pugi::xml_node node);

			const TriggerVolumeData& GetTriggerVolume() const { return mTriggerVolume; }

			// The level event raised when the horde it starts is over ("horde complete").
			const std::string& GetDeathEvent() const { return mDeathEvent; }

			// A horde's budget and wave count when above 0.
			int32_t GetChallengeOverride() const { return mChallengeOverride; }
			int32_t GetWaveOverride() const { return mWaveOverride; }

		private:
			TriggerVolumeData mTriggerVolume;
			std::string mDeathEvent;
			int32_t mChallengeOverride = 0;
			int32_t mWaveOverride = 0;
	};

	// EventListener
	// One entry of a marker's eventListenerDef: the level event it hears and the callback it runs
	// (registered by 0xa1d430: CloseDoor, ActivateHordeGateTeleporter, HordeSpawner_Register...).
	struct EventListener {
		std::string event;
		std::string callback;
	};

	// TeleporterData
	class TeleporterData {
		public:
			void Read(pugi::xml_node node);

			const std::unique_ptr<TriggerVolumeData>& GetTriggerVolumeData() const;

			uint32_t GetDestinationId() const;

			bool DeferTriggerCreation() const;

		private:
			std::unique_ptr<TriggerVolumeData> mTriggerVolumeData;

			uint32_t mDestinationMarkerId = 0;

			bool mDeferTriggerCreation = false;
	};

	// MarkerInteractableData
	class MarkerInteractableData {
		public:
			void Read(pugi::xml_node node);

			const std::string& GetAbility() const;
			const std::string& GetStartInteractEvent() const;
			const std::string& GetEndInteractEvent() const;
			const std::string& GetOptionalInteractEvent() const;

			int32_t GetUsesAllowed() const;
			int32_t GetChallengeValue() const;

		private:
			std::string mAbility;
			std::string mStartInteractEvent;
			std::string mEndInteractEvent;
			std::string mOptionalInteractEvent;

			int32_t mUsesAllowed = 0;
			int32_t mChallengeValue = 0;
	};

	// Marker
	class Marker {
		public:
			void Read(pugi::xml_node node);

			const std::unique_ptr<TeleporterData>& GetTeleporterData() const;
			const std::unique_ptr<MarkerInteractableData>& GetInteractableData() const;
			const std::unique_ptr<SpawnTriggerData>& GetSpawnTrigger() const { return mSpawnTrigger; }
			// triggerComponent's volume (SharedComponentData + 0x20): a plain trigger zone, such as 1-1's
			// tutorial unlock zone. Null for none.
			const std::unique_ptr<TriggerVolumeData>& GetTriggerComponent() const { return mTriggerComponent; }
			const std::vector<EventListener>& GetEventListeners() const { return mEventListeners; }

			// defaultGfxState's name, or empty ("default opened" for a horde door).
			const std::string& GetDefaultGfxState() const { return mDefaultGfxState; }
			const std::string& GetName() const { return mName; }

			const glm::vec3& GetPosition() const;
			// rotDegrees, as the client's marker field is named (0xf84ae0): degrees, not radians.
			const glm::vec3& GetRotation() const;
			// The rotation as an orientation. The obelisks and teleporters made from markers turn about z
			// alone, but five that tilt a few degrees; the order of x and y is glm's, INFERRED (the
			// client's reader is not found).
			glm::quat GetOrientation() const;

			const std::string& GetNounName() const;

			uint64_t GetOverrideAssetId() const;

			uint32_t GetId() const;
			uint32_t GetNoun() const;
			uint32_t GetTargetId() const;

			// The section of a director spawn point (spawnPointDef sectionType): 0, 1 and 2 are the
			// level's sections A, B and C, 3 is any. 3 without one, as the SpawnPoint_Director* nouns
			// default it.
			uint32_t GetSpawnSection() const;

			float GetScale() const;

			// spawnPointDef activatesSpike. True without one, as the SpawnPoint_Director* nouns default
			// it; every director marker in the shipped data sets it true.
			bool ActivatesSpike() const;

		private:
			std::unique_ptr<TeleporterData> mTeleporterData;
			std::unique_ptr<MarkerInteractableData> mInteractableData;
			std::unique_ptr<SpawnTriggerData> mSpawnTrigger;
			std::unique_ptr<TriggerVolumeData> mTriggerComponent;
			std::vector<EventListener> mEventListeners;
			std::string mDefaultGfxState;

			glm::vec3 mPosition;
			glm::vec3 mRotation;

			std::string mName;
			std::string mNounName;

			uint64_t mOverrideAssetId = 0;

			uint32_t mId = 0;
			uint32_t mNoun = 0;
			uint32_t mTargetId = 0;
			uint32_t mSpawnSection = 3;

			float mScale = 0;

			bool mVisible = false;
			bool mHasCollision = false;
			bool mActivatesSpike = true;

			friend class Markerset;
	};

	using MarkerPtr = std::shared_ptr<Marker>;

	// Markerset
	class Markerset {
		public:
			bool Load(const std::string& difficultyName, const std::string& markersetAsset);
			// Whether Load found and read the file. A level keeps an empty markerset for a name whose file
			// is missing (as it always did); this tells the two apart.
			bool IsLoaded() const { return mLoaded; }

			void Read(pugi::xml_node node);

			const std::vector<MarkerPtr>& GetMarkers() const;
			std::vector<MarkerPtr> GetMarkersByType(uint32_t noun) const;

			// The <group> and <weight> after the markers: "" and 1 when the file has none.
			const std::string& GetGroup() const;
			float GetWeight() const;

		private:
			std::unordered_map<uint32_t, std::vector<MarkerPtr>> mMarkersByNoun;
			std::vector<MarkerPtr> mMarkers;

			std::string mName;
			std::string mGroup;

			float mWeight = 1;
			bool mLoaded = false;

			friend class Level;
	};

	// MarkersetEntry
	// One markerset a level lists. The client loads every markerset of group "none" and picks one
	// markerset of each other group by weight (0x9d6340).
	struct MarkersetEntry {
		std::string name;
		std::string group;
		float weight = 1;

		// Reads a <markersets> entry of a level. A <group> or <weight> the entry does not have comes
		// from the markerset itself, when given one, and is "" and 1 otherwise.
		void Read(pugi::xml_node node, const Markerset* markerset = nullptr);
	};

	// DirectorClass
	class DirectorClass {
		public:
			void Read(pugi::xml_node node);

			const std::string& GetNounName() const;

			int32_t GetMinLevel() const;
			int32_t GetMaxLevel() const;

			bool IsHordeLegal() const;

		private:
			std::string mNounName;

			int32_t mMinLevel = 0;
			int32_t mMaxLevel = 100;

			bool mHordeLegal = true;
	};

	// LevelConfig
	class LevelConfig {
		public:
			void Read(pugi::xml_node node);

			DirectorClass GetMinion(size_t idx) const;
			DirectorClass GetSpecial(size_t idx) const;
			DirectorClass GetBoss(size_t idx) const;
			DirectorClass GetAgent(size_t idx) const;
			DirectorClass GetCaptain(size_t idx) const;

			const std::vector<DirectorClass>& GetMinions() const;
			const std::vector<DirectorClass>& GetSpecials() const;
			const std::vector<DirectorClass>& GetAgents() const;
			const std::vector<DirectorClass>& GetBosses() const { return mBoss; }
			const std::vector<DirectorClass>& GetCaptains() const { return mCaptain; }

		private:
			std::vector<DirectorClass> mMinions;
			std::vector<DirectorClass> mSpecial;
			std::vector<DirectorClass> mBoss;
			std::vector<DirectorClass> mAgent;
			std::vector<DirectorClass> mCaptain;
	};

	// The <objective> names of a LevelObjectives asset (levelobjectives/default.LevelObjectives.xml).
	std::vector<std::string> ReadLevelObjectiveNames(pugi::xml_node levelObjectives);

	// Level
	class Level {
		public:
			Level();
			~Level();
			// Declared, so a commit moves a prepared level instead of copying every markerset.
			Level(const Level&) = default;
			Level(Level&&) noexcept = default;
			Level& operator=(const Level&) = default;
			Level& operator=(Level&&) noexcept = default;

			bool Load(const std::string& difficultyName, const std::string& levelName);

			bool GetMarkerset(const std::string& name, Markerset& markerset) const;

			// Every markerset the level lists, in its order, with group and weight.
			const std::vector<MarkersetEntry>& GetMarkersetEntries() const;

			const LevelConfig& GetConfig() const;
			const LevelConfig& GetFirstTimeConfig() const;
			const LevelConfig& GetPlanetConfig() const;

			// The level's navmesh (its <navMesh> entry, extracted to data/serverdata/navmesh by
			// scripts/navmesh_extract.py), or nothing when it has none or it does not load.
			const std::shared_ptr<const NavMesh>& GetNavMesh() const;

			// Reads data/serverdata/navmesh/<name>.bfx (any case); nothing when it is not there or bad.
			static std::shared_ptr<const NavMesh> LoadNavMesh(std::string_view name);
			// The objectives the level's LevelObjectives asset lists (Level +0x64, <levelObjectives>), in
			// its order. The affix pools that follow them are not read.
			const std::vector<std::string>& GetObjectiveNames() const;

		private:
			std::unordered_map<uint32_t, Markerset> mMarkersets;
			std::vector<MarkersetEntry> mMarkersetEntries;
			std::vector<std::string> mObjectiveNames;

			LevelConfig mConfig;
			LevelConfig mFirstTimeConfig;
			LevelConfig mPlanetConfig;

			std::shared_ptr<const NavMesh> mNavMesh;
	};
}

#endif
