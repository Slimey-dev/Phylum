
// Include
#include "lua.h"
#include "deathrules.h"

#include "instance.h"
#include "config.h"
#include "herowalker.h"
#include "behaviorrunner.h"
#include "objectmanager.h"
#include "castpayment.h"
#include "damageevents.h"
#include "actionevents.h"
#include "serverevent.h"
#include "notifyevent.h"
#include "scripttriggervolumes.h"
#include "finitevector.h"
#include "hitdescriptors.h"
#include "rangepoint.h"
#include "linepoint.h"
#include "facing.h"
#include "projectilerange.h"
#include "navigation.h"

#include "utils/casepath.h"
#include "utils/functions.h"
#include "utils/log.h"

#include <glm/gtc/constants.hpp>
#include <glm/gtx/norm.hpp>
#include <glm/gtx/compatibility.hpp>
#include <glm/gtx/quaternion.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>

// Helpers
namespace {
	auto& LuaGetGame(sol::this_state L) {
		Game::Instance& game = sol::state_view(L)["Game"]["Instance"];
		return game;
	}

	// A cast's thread has its ability in its own globals. A raw read, so a thread with none
	// (a modifier's) is not counted as a missing script function.
	Game::Ability* LuaGetAbility(sol::this_state L) {
		sol::optional<Game::Ability*> ability = sol::state_view(L).globals().raw_get<sol::optional<Game::Ability*>>("_ABILITY");
		return ability.value_or(nullptr);
	}

	auto LuaGetPlayer(const Game::Instance& instance, sol::object& value) {
		Game::PlayerPtr result;
		if (value.valid()) {
			// Scripts can pass a pointer or an id, and an unchecked cast of the wrong one crashes.
			if (value.is<Game::PlayerPtr>()) {
				result = value.as<Game::PlayerPtr>();
			} else if (value.is<uint8_t>()) {
				result = instance.GetPlayerByIndex(value.as<uint8_t>());
			}
		}
		return result;
	}

	auto LuaGetObject(const Game::ObjectManager& objectManager, sol::object& value) {
		Game::ObjectPtr result;
		if (value.valid()) {
			// Scripts can pass a pointer or an id, and an unchecked cast of the wrong one crashes.
			if (value.is<Game::ObjectPtr>()) {
				result = value.as<Game::ObjectPtr>();
			} else if (value.is<uint32_t>()) {
				result = objectManager.Get(value.as<uint32_t>());
			}
		}
		return result;
	}

	// What the client keeps on a combatant (+0x2cc) that the server's Object has no field for yet: the
	// last hit's direction (+0x1c, GetHitDirection 0xa0b950) and descriptors (+0x28, GetHitDescriptors
	// 0xa03ad0), whether its corpse is fading away (+0x34, IsCorpseFadingAway 0xa02b40,
	// SetCorpseFadingAway 0xa02b10) and its death timer (+0x48, SetDeathTimer 0xa03740 -> 0x9d9030).
	// They live in the object's private table, which goes with the object (ObjectManager).
	constexpr const char* hitDirectionKey = "hitDirection";
	constexpr const char* hitDescriptorsKey = Game::HitDescriptors::privateKey;
	constexpr const char* corpseFadingKey = "corpseFadingAway";
	// The game time the death timer runs out, kept instead of the client's countdown; 0 is none.
	constexpr const char* deathTimerKey = "deathTimerEndMs";

	// A corpse that something claimed (ConsumeCorpse) or that is on its way out is not repaired, eaten
	// or waited on any more. Approximate: the server removes bodies without a fade (Instance's corpse
	// list, a critical kill at once), so one marked for deletion counts as fading too.
	bool LuaIsCorpseFading(const Game::Lua& lua, const Game::Object& object) {
		const sol::table data = lua.GetPrivateTable(object.GetId());
		return (data.valid() && data.get_or(corpseFadingKey, false)) || (object.GetHealth() <= 0 && object.IsMarkedForDeletion());
	}

	// A time of 0 or less sets no timer, as a player's death waits for hit points alone.
	void LuaSetDeathTimer(Game::Lua& lua, uint32_t id, uint64_t now, float seconds) {
		lua.CreatePrivateTable(id)[deathTimerKey] = seconds > 0 ? now + static_cast<uint64_t>(seconds * 1000.f) : uint64_t { 0 };
	}

	bool LuaDeathTimerRanOut(const Game::Lua& lua, uint32_t id, uint64_t now) {
		const sol::table data = lua.GetPrivateTable(id);
		const uint64_t end = data.valid() ? data.get_or<uint64_t>(deathTimerKey, 0) : 0;
		return end != 0 && now >= end;
	}

	auto LuaGetTrigger(const Game::ObjectManager& objectManager, sol::object& value) {
		Game::TriggerVolumePtr result;
		if (value.valid()) {
			// Scripts can pass a pointer or an id, and an unchecked cast of the wrong one crashes.
			if (value.is<Game::TriggerVolumePtr>()) {
				result = value.as<Game::TriggerVolumePtr>();
			} else if (value.is<uint32_t>()) {
				result = objectManager.GetTrigger(value.as<uint32_t>());
			}
		}
		return result;
	}

	// A script's notify table as a ServerEvent, read as the client's nEvent.Notify reads it (notifyevent.h):
	// keys of any case, and no effect slot taken. Ids stay as the table gives them, also for an object
	// that is gone (INFERRED: the client's Notify copies the table as it is; its receiver then plays the
	// effect at the event's position, 0x506d90).
	Game::ServerEvent LuaReadNotify(const sol::table& table) {
		Game::NotifyReaders readers;
		// Phylum's own bindings hand scripts Objects and vectors as userdata.
		readers.id = [](lua_State* L, int index) -> std::optional<uint32_t> {
			sol::object value(L, index);
			if (value.is<Game::ObjectPtr>()) {
				const auto object = value.as<Game::ObjectPtr>();
				return object ? object->GetId() : 0;
			}
			return std::nullopt;
		};
		readers.point = [](lua_State* L, int index) -> std::optional<glm::vec3> {
			sol::object value(L, index);
			if (value.is<glm::vec3>()) {
				return value.as<glm::vec3>();
			}
			return std::nullopt;
		};

		lua_State* L = table.lua_state();
		table.push();
		const auto fields = Game::ReadNotifyTable(L, -1, readers);
		lua_pop(L, 1);

		Game::ServerEvent serverEvent;
		serverEvent.mServerEventDef = fields.asset;
		serverEvent.mSimpleSwarmEffectId = fields.simpleSwarmEffectId;
		serverEvent.mObjectId = fields.objectId;
		serverEvent.mSecondaryObjectId = fields.secondaryObjectId;
		serverEvent.mAttackerId = fields.attackerId;
		serverEvent.mClientEventId = fields.clientEventId;
		serverEvent.mPosition = fields.position;
		serverEvent.mFacing = fields.facing;
		serverEvent.mTargetPoint = fields.targetPoint;
		serverEvent.mTextValue = fields.textValue;
		serverEvent.mEffectIndex = fields.objectFxIndex;
		serverEvent.mRemove = fields.remove;
		serverEvent.mHardStop = fields.hardStop;
		serverEvent.mForceAttach = fields.forceAttach;
		serverEvent.mCritical = fields.critical;
		serverEvent.SetIgnoredPlayerBits(fields.clientIgnoreFlags);
		return serverEvent;
	}

	auto LuaGetProjectileParameters(const sol::table& value) {
		Game::ProjectileParameters parameters;

		// Scripts give a direction as a plain list of three numbers
		if (sol::optional<sol::table> direction = value["mDirection"]; direction) {
			parameters.mDirection = glm::vec3(direction->get_or<float>(1, 0), direction->get_or<float>(2, 0), direction->get_or<float>(3, 0));
		}

		parameters.mJinkInfo = value.get_or<uint32_t>("mJinkInfo", 0);

		parameters.mSpeed = value.get_or<float>("mSpeed", 0);
		parameters.mAcceleration = value.get_or<float>("mAcceleration", 0);
		parameters.mRange = value.get_or<float>("mRange", 0);
		parameters.mSpinRate = value.get_or<float>("mSpinRate", 0);
		parameters.mHomingDelay = value.get_or<float>("mHomingDelay", 0);
		parameters.mTurnRate = value.get_or<float>("mTurnRate", 0);
		parameters.mTurnAcceleration = value.get_or<float>("mTurnAcceleration", 0);
		parameters.mEccentricity = value.get_or<float>("mEccentricity", 0);
		parameters.mCombatantSweepHeight = value.get_or<float>("mCombatantSweepHeight", 0);

		parameters.mProjectileFlags = value.get_or<uint8_t>("mProjectileFlags", 0);

		parameters.mPiercing = value.get_or<bool>("mPiercing", 0);
		parameters.mIgnoreGroundCollide = value.get_or<bool>("mIgnoreGroundCollide", 0);
		parameters.mIgnoreCreatureCollide = value.get_or<bool>("mIgnoreCreatureCollide", 0);

		return parameters;
	}
}

// LuaFunction
namespace LuaFunction {
	// nMathUtil
	namespace nMathUtil {
		auto TransformVector(const glm::vec3& v, const glm::quat& q) {
			return q * v;
		}

		auto RotateVectorByAxisAngle(const glm::vec3& v, const glm::vec3& axis, float angle) {
			return v * glm::angleAxis(angle, axis);
		}

		auto CircleIntersectsArc(const glm::vec3& position, float radius, float arcX, float arcY, float arcFacingX, float arcFacingY, float arcLength, float arcAngle) {
			const auto somefunc = [](const glm::vec2& position, const glm::vec2& arc_position, glm::vec2 other) {
				auto delta = other - arc_position;
				auto something = (position - arc_position) * delta;

				auto var = something.x + something.y;
				auto var2 = glm::length2(something);
				if (var >= 0 && var2 >= var) {
					var /= var2;
					other = delta * var + arc_position;
				}

				return glm::length(position - other);
			};

			auto arcPosition = glm::vec2(arcX, arcY);
			auto delta = glm::vec2(position) - arcPosition;
			auto value = glm::length(delta);
			if (value < (arcLength + radius)) {

				delta = (1.f / value) * delta;
				delta.x *= arcFacingX;
				delta.y *= arcFacingY;

				arcAngle *= 0.5f;
				if (arcAngle <= glm::acos(delta.x + delta.y)) {
					glm::vec2 facingLength = glm::vec2(arcFacingX, arcFacingY) * arcLength;

					float arcCos = glm::cos(arcAngle);
					float arcSin = glm::sin(arcAngle);
					if (position.z <= somefunc(position, arcPosition, {
						(arcCos * facingLength.x) - (arcSin * facingLength.y) + arcX,
						(arcCos * facingLength.y) + (arcSin * facingLength.x) + arcY
					})) {
						float arcCosNeg = glm::cos(-arcAngle);
						float arcSinNeg = glm::sin(-arcAngle);
						if (position.z <= somefunc(position, arcPosition, {
							(arcCosNeg * facingLength.x) - (arcSinNeg * facingLength.y) + arcX,
							(arcCosNeg * facingLength.y) + (arcSinNeg * facingLength.x) + arcY
						})) {
							return false;
						}
					}
				}
				return true;

			}
			return false;
		}
	}

	// nObjectManager
	auto nObjectManager_GetObject(sol::this_state L, uint32_t id) {
		auto& game = LuaGetGame(L);
		return game.GetObjectManager().Get(id);
	}

	auto nObjectManager_CreateObject(sol::this_state L, uint32_t noun, glm::vec3 position) {
		auto& game = LuaGetGame(L);

		auto object = game.GetObjectManager().Create(noun);
		if (object) {
			object->SetPosition(position);
			game.SendObjectUpdate(object); // create and update the object
		}

		return object;
	}

	auto nObjectManager_GetTrigger(sol::this_state L, uint32_t id) {
		auto& game = LuaGetGame(L);
		return game.GetObjectManager().GetTrigger(id);
	}

	// Trigger volumes for scripts (ScriptTriggerVolumes). A missing callback comes as false.
	Game::ScriptTriggerCallbacks LuaTriggerCallbacks(const sol::object& enter, const sol::object& exit, const sol::object& stay) {
		auto callback = [](const sol::object& value) {
			return value.is<sol::function>() ? sol::main_function(value.as<sol::function>()) : sol::main_function();
		};
		return { callback(enter), callback(exit), callback(stay) };
	}

	uint32_t AddTriggerVolume(sol::this_state L, const Game::TriggerArea& shape, Game::ScriptTriggerCallbacks callbacks, uint32_t ownerId = 0) {
		auto* volumes = LuaGetGame(L).GetTriggerVolumes();
		return volumes ? volumes->Add(shape, std::move(callbacks), ownerId) : 0u;
	}

	// The volume's handle, or 0 when there is no such object.
	auto nObjectManager_AttachTriggerVolume(sol::this_state L, uint32_t ownerId, float radius, sol::object enter, sol::object exit, sol::object stay) {
		const auto owner = LuaGetGame(L).GetObjectManager().Get(ownerId);
		if (!owner) {
			return 0u;
		}
		const auto shape = Game::TriggerArea::Sphere(owner->GetPosition(), radius);
		return AddTriggerVolume(L, shape, LuaTriggerCallbacks(enter, exit, stay), ownerId);
	}

	auto nObjectManager_CreateTriggerVolume(sol::this_state L, glm::vec3 position, float radius, sol::object enter, sol::object exit, sol::object stay) {
		return AddTriggerVolume(L, Game::TriggerArea::Sphere(position, radius), LuaTriggerCallbacks(enter, exit, stay));
	}

	auto nObjectManager_CreateTriggerVolumeBox(sol::this_state L, glm::vec3 position, glm::vec3 halfSize, glm::vec3 facing, sol::object enter, sol::object exit, sol::object stay) {
		return AddTriggerVolume(L, Game::TriggerArea::Box(position, halfSize, facing), LuaTriggerCallbacks(enter, exit, stay));
	}

	auto nObjectManager_DestroyTriggerVolume(sol::this_state L, uint32_t volume) {
		auto* volumes = LuaGetGame(L).GetTriggerVolumes();
		return volumes && volumes->Remove(volume);
	}

	auto nObjectManager_GetObjectsInRadius(sol::this_state L, glm::vec3 position, float radius, sol::table objectTypes) {
		auto& game = LuaGetGame(L);

		std::vector<Game::NounType> types;
		for (const auto& entry : objectTypes) {
			types.push_back(static_cast<Game::NounType>(entry.second.as<uint32_t>()));
		}

		auto objects = game.GetObjectManager().GetObjectsInRadius(Game::BoundingSphere(position, radius), types, true);
		auto objectCount = static_cast<int>(objects.size());

		auto result = sol::state_view(L).create_table(objectCount, 0);
		for (int i = 0; i < objectCount; ++i) {
			result[i + 1] = objects[i];
		}

		return result;
	}

	// Nearest first, so a beam that stops at the first hit can take the first entry.
	auto nObjectManager_GetObjectsAlongLine(sol::this_state L, glm::vec3 from, glm::vec3 to, float radius, sol::table objectTypes) {
		auto& game = LuaGetGame(L);
		const auto& objectManager = game.GetObjectManager();

		std::vector<Game::NounType> types;
		for (const auto& entry : objectTypes) {
			types.push_back(static_cast<Game::NounType>(entry.second.as<uint32_t>()));
		}

		const auto hits = objectManager.SweepObjects(from, to, glm::vec3(std::max(0.f, radius)), types, 0, nullptr);
		auto result = sol::state_view(L).create_table(static_cast<int>(hits.size()), 0);
		int index = 0;
		for (const auto& hit : hits) {
			if (auto object = objectManager.Get(hit.id)) {
				result[++index] = object;
			}
		}

		return result;
	}

	// The new creature's id, or 0. A direction turns it to face that way, taking +Y as forward
	// (approximate); without one it keeps the default orientation.
	auto nObjectManager_CreateCreature(sol::this_state L, uint32_t nounId, glm::vec3 position, sol::optional<glm::vec3> direction) {
		auto& game = LuaGetGame(L);

		glm::quat orientation = glm::identity<glm::quat>();
		if (direction) {
			const glm::vec3 flat(direction->x, direction->y, 0.f);
			if (glm::length(flat) > 0.0001f) {
				orientation = glm::rotation(glm::vec3(0.f, 1.f, 0.f), glm::normalize(flat));
			}
		}

		const auto object = game.SpawnCreature(nounId, position, orientation);
		return object ? object->GetId() : 0u;
	}

	auto nObjectManager_GetObjectsInRadius_SortedByDistance(sol::this_state L, glm::vec3 position, float radius, sol::table objectTypes) {
		auto& game = LuaGetGame(L);

		std::vector<Game::NounType> types;
		for (const auto& entry : objectTypes) {
			types.push_back(static_cast<Game::NounType>(entry.second.as<uint32_t>()));
		}

		auto objects = game.GetObjectManager().GetObjectsInRadius(Game::BoundingSphere(position, radius), types, true);
		auto objectCount = static_cast<int>(objects.size());
		std::sort(objects.begin(), objects.end(), [&position](const auto& lhs, const auto& rhs) {
			return glm::distance(position, lhs->GetPosition()) < glm::distance(position, rhs->GetPosition());
		});

		auto result = sol::state_view(L).create_table(objectCount, 0);
		for (int i = 0; i < objectCount; ++i) {
			result[i + 1] = objects[i];
		}

		return result;
	}

	// Locomotion
	namespace Locomotion {
		auto On(sol::this_state L, sol::object objectValue, sol::variadic_args args) {
			auto& game = LuaGetGame(L);
			auto object = LuaGetObject(game.GetObjectManager(), objectValue);
			if (object && object->HasLocomotionData()) {

			}
		}

		// The client's move-goal setters raise StartedNewAction on the mover (0xa148c0, 0xa149c0):
		// MoveToObject, MoveToCircleEdge and MoveToPointWithinRange. Sleeping Cloud's channel ends on it.
		void RaiseStartedNewAction(Game::Instance& game, const Game::ObjectPtr& object) {
			if (auto events = game.GetActionEvents()) {
				events->StartedNewAction(object->GetId());
			}
		}

		// What a script's stop or teleport came from, for the trace: the function, and the behavior
		// (nBehavior_Wander's exit stops its agent) or ability whose thread called it.
		std::string ScriptCause(sol::this_state L, Game::Instance& game, std::string_view function) {
			auto& lua = game.GetLua();
			std::string cause(function);
			if (auto* thread = lua.GetThread(L)) {
				if (const sol::object behavior = thread->get_value(Game::BehaviorRunner::nameKey); behavior.get_type() == sol::type::string) {
					return cause + ":" + behavior.as<std::string>();
				}
				const sol::table context = lua.GetCastContext(thread);
				if (context.valid()) {
					const sol::optional<sol::table> ability = context["ability"];
					if (ability) {
						return cause + ":ability=" + std::to_string(ability->get_or<uint32_t>("id", 0));
					}
				}
			}
			return cause;
		}

		// A position a script worked out that is not a number moves nothing (see finitevector.h). It is
		// traced with the script's stack, so the script that made it can be found.
		bool AcceptScriptPosition(sol::this_state L, Game::Instance& game, const char* function, const Game::ObjectPtr& object, const glm::vec3& position) {
			if (Game::IsFinite(position)) {
				return true;
			}

			std::string stack;
			sol::protected_function traceback = sol::state_view(L)["debug"]["traceback"];
			if (traceback.valid()) {
				if (auto result = traceback(); result.valid() && result.get_type() == sol::type::string) {
					stack = result.get<std::string>();
					std::replace(stack.begin(), stack.end(), '\n', '|');
				}
			}

			game.GetLua().Trace(std::format("BAD POSITION {} object={} at={},{},{} {}", function, object->GetId(), position.x, position.y, position.z, stack));
			return false;
		}

		// Darkspore.exe 0xa099c0: a position, then the direction to face from there.
		auto TeleportAndFace(sol::this_state L, sol::object objectValue, glm::vec3 position, glm::vec3 direction) {
			auto& game = LuaGetGame(L);
			auto object = LuaGetObject(game.GetObjectManager(), objectValue);
			if (object && object->HasLocomotionData()) {
				if (!AcceptScriptPosition(L, game, "TeleportAndFace", object, position)) {
					return;
				}

				object->SetInputSyncStamp(object->GetInputSyncStamp() + 1);

				// SetFacing used to follow SetGoalPosition here and put the goal back where the object
				// stood, so it never moved.
				const auto& locomotion = object->GetLocomotionData();
				locomotion->TeleportAndFace(position, direction);
				game.MoveObject(object, *locomotion, Game::Instance::MoveOrigin::Server, ScriptCause(L, game, "TeleportAndFace"));
			}
		}

		auto TeleportObject(sol::this_state L, sol::object objectValue, glm::vec3 position, sol::optional<bool> keepFacing) {
			auto& game = LuaGetGame(L);
			auto object = LuaGetObject(game.GetObjectManager(), objectValue);
			if (object && object->HasLocomotionData()) {
				if (!AcceptScriptPosition(L, game, "TeleportObject", object, position)) {
					return;
				}

				// The client breaks the object's roots before it moves (0xa09a90 raises BreakRoot at
				// 0xa09b2c). TeleportAndFace does not.
				if (auto events = game.GetActionEvents()) {
					events->BreakRoot(object->GetId());
				}

				// 0xa09b39: inc [object+0x58].
				object->SetInputSyncStamp(object->GetInputSyncStamp() + 1);

				const auto& locomotion = object->GetLocomotionData();
				const glm::vec3 direction = position - object->GetPosition();

				// As the client: it stops (0xa14d70), places the object (0x9d9690) and sends ObjectTeleport
				// to every client, the mover's own included (0xa20110), which the hero's client takes
				// (0x5392f0). Stop alone keeps its goal where the object stood, and the next update sent a
				// hero's own client that goal (0x020 at the old spot), so a hero never left a teleporter.
				// TeleportAndFace sets the goal to the destination first; with no direction it keeps the
				// orientation, as the client does.
				locomotion->TeleportAndFace(position, glm::vec3(0.f));
				game.MoveObject(object, *locomotion, Game::Instance::MoveOrigin::Server, ScriptCause(L, game, "TeleportObject"));

				if (keepFacing.value_or(false)) {
					// 0xa09b9a: then it faces the way it went. Only after the move: SetFacing replaces the
					// teleport flag, and before MoveObject it would turn the teleport into a walk. It goes
					// out with the next locomotion update.
					locomotion->SetFacing(object->GetPosition() + direction);
				}
			}
		}

		// As the client reads it (Darkspore.exe 0xa09c50): direction, distance, speed, facing, the
		// lowest and highest jump and the distance that reaches the highest. True when it starts.
		auto JumpInDirection(sol::this_state L, sol::object objectValue, glm::vec3 direction, float distance, float speed,
			sol::optional<float> faceX, sol::optional<float> faceY, sol::optional<float> faceZ,
			sol::optional<float> minHeight, sol::optional<float> maxHeight, sol::optional<float> rangeToHitMaxHeight
		) {
			auto& game = LuaGetGame(L);
			auto object = LuaGetObject(game.GetObjectManager(), objectValue);
			if (!object || !object->HasLocomotionData() || !AcceptScriptPosition(L, game, "JumpInDirection", object, direction * distance)) {
				return false;
			}

			// The client takes both ends on the ground (GetGroundPosition 0xa0aff0, and its jump 0xa15240
			// snaps to it), so a jump goes across the ground. The server has no ground, and a knockback
			// from a caster standing higher pointed down and threw the creature under the floor.
			glm::vec3 across(direction.x, direction.y, 0.f);
			const glm::vec3 facing = faceX ? glm::vec3(*faceX, faceY.value_or(0.f), faceZ.value_or(0.f)) : across;
			const auto& locomotion = object->GetLocomotionData();
			// From where a walking hero is now (Jump catches the walk up too, after this): else the arc, built
			// from the newer spot, missed the landing found on the mesh by up to a tick's walk.
			locomotion->CatchUpWalk();
			// HJUMP: how far that spot is from the hero's last stamp (the client flies its hero to a landing
			// built from it, absolute in ObjectJump).
			game.GetHeroWalker().TraceJumpStart(object, "jump", object->GetPosition());
			// A hero's lands on the mesh (HERO_MESH_MOVES, 0xa15240): the distance to where it comes down, and
			// no jump when no mesh is found along the way (0xa15240 returns false, no ObjectJump).
			if (const float along = glm::length(across); along > 0.0001f && distance > 0) {
				const auto target = object->GetPosition() + across / along * distance;
				const auto landed = game.GetHeroWalker().LandJump(object, target);
				if (!landed) {
					return false;
				}
				// Toward the spot on the mesh, which may lie a little to the side of the line.
				const glm::vec3 toLanding(landed->x - object->GetPosition().x, landed->y - object->GetPosition().y, 0.f);
				distance = glm::length(toLanding);
				if (distance > 0.0001f) {
					across = toLanding / distance;
				}
			}
			const auto* arc = locomotion->Jump(across, distance, speed, facing,
				minHeight.value_or(0.f), maxHeight.value_or(0.f), rangeToHitMaxHeight.value_or(0.f), true);
			if (!arc) {
				return false;
			}

			// A knockback faces its target back at the attacker while it flies (the script's -dir).
			game.SendObjectJump(object, *arc, facing, speed, minHeight.value_or(0.f), maxHeight.value_or(0.f), rangeToHitMaxHeight.value_or(0.f));
			return true;
		}

		// A jump with no height (Darkspore.exe 0xa09bb0).
		auto SlideToPoint(sol::this_state L, sol::object objectValue, glm::vec3 position, float speed) {
			auto& game = LuaGetGame(L);
			auto object = LuaGetObject(game.GetObjectManager(), objectValue);
			if (!object || !object->HasLocomotionData() || !AcceptScriptPosition(L, game, "SlideToPoint", object, position)) {
				return false;
			}

			// A hero's lands on the mesh (HERO_MESH_MOVES, 0xa15240), searched back toward where a walking
			// hero is now; none found, no slide.
			object->GetLocomotionData()->CatchUpWalk();
			game.GetHeroWalker().TraceJumpStart(object, "slide", object->GetPosition());
			const auto landed = game.GetHeroWalker().LandJump(object, position);
			if (!landed) {
				return false;
			}
			const auto* arc = object->GetLocomotionData()->SlideToPoint(*landed, speed);
			if (!arc) {
				return false;
			}

			game.SendObjectJump(object, *arc, arc->GetDirection(), speed, 0.f, 0.f, 0.f);
			return true;
		}

		// Whether the script controls the agent, as the client answers (0xa09dc0 pushes its control check
		// 0x9ffa90 as a boolean). Control is not shared out on the server, so it is whether the walk was
		// given. Fear's GoToPoint waits for the walk only on true: on nothing it planned a new one every
		// update, about 40 a tick for each corpse Death's Embrace feared.
		auto MoveToPointExact(sol::this_state L, sol::object objectValue, glm::vec3 position, sol::optional<bool> setSomeFlag) {
			auto& game = LuaGetGame(L);
			auto object = LuaGetObject(game.GetObjectManager(), objectValue);
			if (!object || !object->HasLocomotionData() || !AcceptScriptPosition(L, game, "MoveToPointExact", object, position)) {
				return false;
			}

			const auto& locomotion = object->GetLocomotionData();
			locomotion->SetGoalPosition(position);

			if (setSomeFlag.value_or(false)) {
				locomotion->SetGoalFlags(locomotion->GetGoalFlags() | 0x800);
			}

			game.MoveObject(object, *locomotion);
			return true;
		}

		auto MoveToCircleEdge(sol::this_state L, sol::object objectValue, glm::vec3 position, float distance, sol::optional<bool> setSomeFlag) {
			auto& game = LuaGetGame(L);
			auto object = LuaGetObject(game.GetObjectManager(), objectValue);
			if (object && object->HasLocomotionData() && AcceptScriptPosition(L, game, "MoveToCircleEdge", object, position)) {
				const auto& locomotion = object->GetLocomotionData();
				locomotion->SetGoalPositionWithDistance(position, distance);

				if (setSomeFlag.value_or(false)) {
					locomotion->SetGoalFlags(locomotion->GetGoalFlags() | 0x800);
				}

				game.MoveObject(object, *locomotion);
				RaiseStartedNewAction(game, object);
			}
		}

		// Darkspore.exe 0xa09fd0: the walk (0xa148c0, stopping the footprint plus the distance short), then
		// a wait (registered yielding, as the client yields at 0x8f3fe0) until its continuation 0xa08740
		// lets the thread go on: the object is gone, its mover arrived (+0x1a8, which 0x9ea1a0 sets once
		// the walk is over, cut short too), or its centre is closer than the footprint plus the distance
		// to the point, in 3D. ability_flee's last move waits there before its Deactivate stops the mob,
		// and Behavior_MoveToRange's before it asks for the ability. It used to return at once, with the
		// wait left on the finished thread: pooled and still queued, it ran its script again from the
		// start once that came true, or held whatever used the thread next.
		auto MoveToPointWithinRange(sol::this_state L, sol::object objectValue, glm::vec3 position, float distance, sol::optional<bool> setSomeFlag) {
			auto& game = LuaGetGame(L);
			auto& lua = game.GetLua();

			auto thread = lua.GetThread(L);
			if (!thread) {
				return;
			}

			auto& objectManager = game.GetObjectManager();
			auto object = LuaGetObject(objectManager, objectValue);
			if (object && object->HasLocomotionData() && AcceptScriptPosition(L, game, "MoveToPointWithinRange", object, position)) {
				const auto& locomotion = object->GetLocomotionData();
				locomotion->SetGoalPositionWithDistance(position, distance);

				if (setSomeFlag.value_or(false)) {
					locomotion->SetGoalFlags(locomotion->GetGoalFlags() | 0x800);
				}

				game.MoveObject(object, *locomotion);
				RaiseStartedNewAction(game, object);

				thread->set_resume_condition([&objectManager, objectId = object->GetId(), position, distance](lua_State* L, sol::variadic_results& results) {
					auto object = objectManager.Get(objectId);
					if (!object) {
						return true;
					}

					// Over (arrived, stopped, ended at the mesh's height on a slope), or held and still to go.
					// A hero's own walk in its place (a player's move replaced the scripted one, HERO_WALK) is over
					// too: before HERO_WALK that move was an untracked walk of no length, and the script went on at
					// once. INFERRED: what the native server's script saw there.
					const auto& locomotion = object->GetLocomotionData();
					if (!locomotion || !locomotion->IsWalking() || locomotion->IsPlayerWalk()) {
						return true;
					}
					return glm::distance(object->GetPosition(), position) < object->GetFootprintRadius() + distance;
				});
			}

			// Yielded in any case (sol::yielding), so the thread is queued even when nothing walks: it goes
			// on at the next update.
			lua.YieldThread(thread);
		}

		auto MoveToObject(sol::this_state L, sol::object objectValue, sol::object targetValue, sol::optional<float> distance, sol::optional<bool> setSomeFlag) {
			auto& game = LuaGetGame(L);
			auto& objectManager = game.GetObjectManager();

			auto object = LuaGetObject(objectManager, objectValue);
			if (object && object->HasLocomotionData()) {
				auto target = LuaGetObject(objectManager, targetValue);
				if (!target) {
					return;
				}

				const auto& locomotion = object->GetLocomotionData();
				// The client's binding (0xa00430) adds the target's radius, and its setter (0xa149c0) adds
				// both radii again, so the target's counts twice. The charge template passes minus its own
				// radius, which leaves two target radii: Roar stopped 1.4 short of that, inside a body it
				// could never reach, and ran in place; Wild Charge's last Stop put the hero inside the mob.
				const float stop = distance.value_or(0.f) + object->GetFootprintRadius() + 2.f * target->GetFootprintRadius();
				locomotion->SetGoalObject(target, stop, false, false);

				if (setSomeFlag.value_or(false)) {
					locomotion->SetGoalFlags(locomotion->GetGoalFlags() | 0x800);
				}

				game.MoveObject(object, *locomotion);
				RaiseStartedNewAction(game, object);
			}
		}

		// nThread.MoveTowardPoint(agent, x, y, z, [distance]) (client 0xa08ea0): the plain walk to the point
		// (setter 0xa147d0, MoveToPointExact's), then the thread sleeps until the walk is over or the agent's
		// centre is closer to the point than its footprint plus the distance, in 3D (wake test 0xa08740: the
		// same test as MoveToPointWithinRange's). Only ability_nomadspacetimeagent_blink calls it.
		auto MoveTowardPoint(sol::this_state L, sol::object objectValue, glm::vec3 position, sol::optional<float> distanceValue) {
			auto& game = LuaGetGame(L);
			auto& lua = game.GetLua();

			auto thread = lua.GetThread(L);
			if (!thread) {
				return;
			}

			auto& objectManager = game.GetObjectManager();
			auto object = LuaGetObject(objectManager, objectValue);
			if (object && object->HasLocomotionData() && AcceptScriptPosition(L, game, "MoveTowardPoint", object, position)) {
				const float distance = distanceValue.value_or(0.f);
				const auto& locomotion = object->GetLocomotionData();
				locomotion->SetGoalPosition(position);
				game.MoveObject(object, *locomotion);

				thread->set_resume_condition([&objectManager, objectId = object->GetId(), position, distance](lua_State* L, sol::variadic_results& results) {
					auto object = objectManager.Get(objectId);
					if (!object) {
						return true;
					}
					// As MoveToPointWithinRange: over, or a hero's own walk took its place.
					const auto& locomotion = object->GetLocomotionData();
					if (!locomotion || !locomotion->IsWalking() || locomotion->IsPlayerWalk()) {
						return true;
					}
					return glm::distance(object->GetPosition(), position) < object->GetFootprintRadius() + distance;
				});
			}

			lua.YieldThread(thread);
		}

		// nThread.MoveTowardObject(agent, target, distance, face, flag, timeout, flag800, stuck) (client
		// 0xa08fd0). It sets the walk at the target through the setter MoveToObject uses (0xa149c0, which
		// adds both footprints to the distance; its two flags are goal flags 0x040 and 0x080), adds goal
		// flag 0x800 when asked, sends the move, and the thread sleeps until its wake test (0xa08830) says:
		//   false: the agent or the target is gone, the target is dead (0x9e3aa0), or the timeout, when it
		//          is above 0, ran out;
		//   true:  the agent's centre is within both footprints plus the distance of the target's, in 3D
		//          (0xa15170), and with `face` it also faces the target (dot above 0.99), or the client's
		//          mover says it is done (+0x1a8).
		// Here the walk being over stands for that mover flag, and then the answer is whether the agent
		// is within reach (INFERRED: the flag's meaning; a walk cut short by a closed door would otherwise
		// wait for good). A hero's own walk in its place ends the wait too, as in MoveToPointWithinRange.
		// Not modelled: `stuck` (the client gives up after two steps without speed, only when asked; no
		// shipped script asks), the thread losing its agent (0x9ffae0), and 0x9e4970, which forces `flag`
		// on for some agents.
		// Charges and pounces wait on it: ability_swipe, ability_nomadspecialone_charge,
		// ability_verdanthbasicpicky_charge, ability_nocturnaspecialhaunt_lockdown, the two boss charges,
		// ability_pickupweapon, ability_circle_target, ability_followowner. Before it existed each of
		// them ended in a Lua error at this call.
		auto MoveTowardObject(sol::this_state L, sol::object objectValue, sol::object targetValue, float distance, bool face, bool flag,
			float timeout, bool flag800, bool stuck) {
			// The walk ends right at the reach, so a little past it still counts (Pursuit::insideReach).
			constexpr float reachSlack = 0.05f;
			constexpr float facingDot = 0.99f;

			auto& game = LuaGetGame(L);
			auto& lua = game.GetLua();

			auto thread = lua.GetThread(L);
			if (!thread) {
				return;
			}

			auto& objectManager = game.GetObjectManager();
			auto object = LuaGetObject(objectManager, objectValue);
			auto target = LuaGetObject(objectManager, targetValue);
			const bool started = object && target && object->HasLocomotionData();
			if (started) {
				const auto& locomotion = object->GetLocomotionData();
				locomotion->SetGoalObject(target, distance + object->GetFootprintRadius() + target->GetFootprintRadius(), face, flag);
				if (flag800) {
					locomotion->SetGoalFlags(locomotion->GetGoalFlags() | 0x800);
				}
				game.MoveObject(object, *locomotion);
				RaiseStartedNewAction(game, object);
			}

			thread->set_resume_condition([&game, &objectManager, started, objectId = object ? object->GetId() : 0u,
				targetId = target ? target->GetId() : 0u, distance, face, timeout, startedAt = game.GetTime()](lua_State* L, sol::variadic_results& results) {
				const auto done = [&](bool reached) {
					results.push_back({ L, sol::in_place, reached });
					return true;
				};
				if (!started) {
					return done(false);
				}
				auto object = objectManager.Get(objectId);
				auto target = objectManager.Get(targetId);
				if (!object || !target || (target->HasCombatantData() && target->GetHealth() <= 0)) {
					return done(false);
				}
				if (timeout > 0.f && static_cast<float>(game.GetTime() - startedAt) >= timeout * 1000.f) {
					return done(false);
				}

				const auto toTarget = target->GetPosition() - object->GetPosition();
				const float reach = distance + object->GetFootprintRadius() + target->GetFootprintRadius();
				const bool within = glm::length(toTarget) <= reach + reachSlack;
				const auto& locomotion = object->GetLocomotionData();
				if (!locomotion || !locomotion->IsWalking() || locomotion->IsPlayerWalk()) {
					return done(within);
				}
				if (!within) {
					return false;
				}
				if (!face) {
					return done(true);
				}
				const auto ahead = object->GetOrientation() * glm::vec3(0.f, 1.f, 0.f);
				const float length = glm::length(toTarget);
				return length <= 0.0001f || glm::dot(ahead, toTarget / length) > facingDot ? done(true) : false;
			});

			lua.YieldThread(thread);
		}

		auto FollowAsPet(sol::this_state L, sol::object objectValue, sol::object targetValue, sol::optional<float> distance) {
			auto& game = LuaGetGame(L);
			auto& objectManager = game.GetObjectManager();

			auto object = LuaGetObject(objectManager, objectValue);
			if (object && object->HasLocomotionData()) {
				auto target = LuaGetObject(objectManager, targetValue);
				if (!target) {
					return false;
				}

				// The client's distance defaults to almost nothing, plus the target's radius (0xa00550).
				const auto& locomotion = object->GetLocomotionData();
				const float stopDistance = distance.value_or(0.000015f) + target->GetFootprintRadius();
				if (locomotion->Follow(target, stopDistance)) {
					game.GetLua().Trace(std::format("FOLLOW object={} target={} distance={:.1f}", object->GetId(), target->GetId(), stopDistance));
					game.MoveObject(object, *locomotion);
				}
				return true;
			}
			return false;
		}

		auto ApplyExternalVelocity(sol::this_state L, sol::object objectValue, glm::vec3 velocity) {
			auto& game = LuaGetGame(L);
			auto& objectManager = game.GetObjectManager();

			auto object = LuaGetObject(objectManager, objectValue);
			if (object && object->HasLocomotionData()) {
				const auto& locomotion = object->GetLocomotionData();
				locomotion->ApplyExternalVelocity(velocity);

				game.MoveObject(object, *locomotion);
			}
		}

		auto ClearExternalVelocity(sol::this_state L, sol::object objectValue) {
			auto& game = LuaGetGame(L);
			auto& objectManager = game.GetObjectManager();

			auto object = LuaGetObject(objectManager, objectValue);
			if (object && object->HasLocomotionData()) {
				const auto& locomotion = object->GetLocomotionData();
				locomotion->ClearExternalVelocity();

				game.MoveObject(object, *locomotion, Game::Instance::MoveOrigin::Server, ScriptCause(L, game, "ClearExternalVelocity"));
			}
		}

		auto ClearTargetObject(sol::this_state L, sol::object objectValue) {
			auto& game = LuaGetGame(L);
			auto& objectManager = game.GetObjectManager();

			auto object = LuaGetObject(objectManager, objectValue);
			if (object && object->HasLocomotionData()) {
				// The client only clears the target and sends the movement data (0xa006e0 -> 0xa20210);
				// nothing walks. MoveObject placed a hero that had not moved yet at its unset goal, 0,0,0
				// (QuantumBlink then slid it back from there through the air).
				object->GetLocomotionData()->ClearTargetObject();
			}
		}

		auto FaceObjectDuringMove(sol::this_state L, sol::object objectValue, sol::object targetValue) {
			auto& game = LuaGetGame(L);
			auto& objectManager = game.GetObjectManager();

			auto object = LuaGetObject(objectManager, objectValue);
			if (object && object->HasLocomotionData()) {
				auto target = LuaGetObject(objectManager, targetValue);
				if (!target) {
					return;
				}

				const auto& locomotion = object->GetLocomotionData();
				locomotion->FaceObjectDuringMove(target);

				game.MoveObject(object, *locomotion);
			}
		}

		auto TurnToFace(sol::this_state L, sol::object objectValue, glm::vec3 position, sol::optional<bool> setSomeFlag) {
			auto& game = LuaGetGame(L);
			auto& objectManager = game.GetObjectManager();

			auto object = LuaGetObject(objectManager, objectValue);
			// The point goes to every client for a walker's turn (0x91 0x042, +0x1ac), and the client faces
			// it every frame (0x9e6400 -> 0x9f9340), so one that is not a number turns nothing.
			if (object && object->HasLocomotionData() && AcceptScriptPosition(L, game, "TurnToFace", object, position)) {
				const auto& locomotion = object->GetLocomotionData();
				locomotion->SetFacing(position);

				if (setSomeFlag.value_or(false)) {
					locomotion->SetGoalFlags(locomotion->GetGoalFlags() | 0x800);
				}

				// A walker's turn goes now, ahead of what the script does next (an attack's animation);
				// a hero's goes with the update.
				if (object->IsNpcWalker()) {
					game.MoveObject(object, *locomotion);
				}
			}
		}

		auto TurnToFaceTargetObject(sol::this_state L, sol::object objectValue, sol::object targetValue) {
			auto& game = LuaGetGame(L);
			auto& objectManager = game.GetObjectManager();

			auto object = LuaGetObject(objectManager, objectValue);
			if (object && object->HasLocomotionData()) {
				auto target = LuaGetObject(objectManager, targetValue);
				if (!target) {
					return;
				}

				const auto& locomotion = object->GetLocomotionData();
				locomotion->TurnToFaceTargetObject(target);
				if (object->IsNpcWalker()) {
					game.MoveObject(object, *locomotion);
				}
			}
		}

		auto MoveToPointWhileFacingTarget(sol::this_state L, sol::object objectValue, glm::vec3 position, sol::object targetValue) {
			auto& game = LuaGetGame(L);
			auto& objectManager = game.GetObjectManager();

			auto object = LuaGetObject(objectManager, objectValue);
			if (object && object->HasLocomotionData() && AcceptScriptPosition(L, game, "MoveToPointWhileFacingTarget", object, position)) {
				auto target = LuaGetObject(objectManager, targetValue);
				if (!target) {
					return;
				}

				const auto& locomotion = object->GetLocomotionData();
				locomotion->MoveToPointWhileFacingTarget(position, target);

				game.MoveObject(object, *locomotion);
			}
		}

		auto Stop(sol::this_state L, sol::object objectValue) {
			auto& game = LuaGetGame(L);
			auto object = LuaGetObject(game.GetObjectManager(), objectValue);
			if (object && object->HasLocomotionData()) {
				// A pet's behavior stops it on every update while it waits; one that stands still
				// already has nothing to send. A hero's goal comes from its client, so it always is.
				const auto& locomotion = object->GetLocomotionData();
				if (!object->IsPlayerControlled() && locomotion->IsStopped()) {
					return;
				}
				locomotion->Stop();

				game.MoveObject(object, *locomotion, Game::Instance::MoveOrigin::Server, ScriptCause(L, game, "Stop"));
			}
		}

		auto GetTargetPosition(sol::this_state L, sol::object objectValue) {
			auto& game = LuaGetGame(L);
			auto object = LuaGetObject(game.GetObjectManager(), objectValue);
			if (object && object->HasLocomotionData()) {
				const auto& locomotion = object->GetLocomotionData();
				return locomotion->GetTargetPosition();
			}

			return glm::zero<glm::vec3>();
		}

		auto SetTargetPosition(sol::this_state L, sol::object objectValue, glm::vec3 position) {
			auto& game = LuaGetGame(L);
			auto object = LuaGetObject(game.GetObjectManager(), objectValue);
			if (object && object->HasLocomotionData()) {
				const auto& locomotion = object->GetLocomotionData();
				locomotion->SetTargetPosition(position);
			}
		}
	}

	// Object
	namespace Object {
		auto IsValid(sol::this_state L, sol::object objectValue) {
			// object:IsValid() could be useful later.
			if (objectValue.is<Game::ObjectPtr>()) {
				return objectValue.is<Game::ObjectPtr>() && objectValue.as<Game::ObjectPtr>() != nullptr;
			}
			return false;
		}

		auto GetName(sol::this_state L, sol::object objectValue) {
			std::string result;

			auto& game = LuaGetGame(L);
			auto object = LuaGetObject(game.GetObjectManager(), objectValue);
			if (object) {
				const auto& noun = object->GetNoun();
				if (noun) {
					result = noun->GetName();
				}
			}

			return result;
		}

		auto GetPrivateTable(sol::this_state L, sol::object objectValue) {
			auto& game = LuaGetGame(L);
			auto object = LuaGetObject(game.GetObjectManager(), objectValue);
			if (object) {
				return game.GetLua().CreatePrivateTable(object->GetId());
			}
			return sol::table(sol::nil);
		}

		auto GetFacing(sol::this_state L, sol::object objectValue) {
			auto& game = LuaGetGame(L);
			auto object = LuaGetObject(game.GetObjectManager(), objectValue);
			if (!object) {
				return glm::zero<glm::vec3>();
			}
			if (object->HasLocomotionData()) {
				const auto& facing = object->GetLocomotionData()->GetFacing();
				if (glm::length(facing) > 0.000001f) {
					return facing;
				}
			}
			// No facing move sent yet: the way it is turned, forward being +Y (as GetRightDirection).
			// Zero here put Sage's saplings right on top of Sage instead of 5 away in a random direction.
			const auto forward = object->GetOrientation() * glm::vec3(0.f, 1.f, 0.f);
			const float length = glm::length(forward);
			return length > 0.000001f ? forward / length : glm::vec3(0.f, 1.f, 0.f);
		}

		// The object's right, its orientation turning the right axis (client 0xa01090 -> 0xa177e0);
		// the axis itself when the turn gives no length. Forward is +Y, so right is +X.
		auto GetRightDirection(sol::this_state L, sol::object objectValue) {
			auto& game = LuaGetGame(L);
			auto object = LuaGetObject(game.GetObjectManager(), objectValue);
			constexpr glm::vec3 axis(1.f, 0.f, 0.f);
			glm::vec3 right = axis;
			if (object) {
				right = object->GetOrientation() * axis;
				const float length = glm::length(right);
				right = length > 0.000001f ? right / length : axis;
			}
			return std::make_tuple(right.x, right.y, right.z);
		}

		// The turn from the object's facing to the direction of another object, in degrees from 0 to
		// 360, counterclockwise (client 0xa0db10). Nothing when either is missing.
		auto GetObjectAngleDeg(sol::this_state L, sol::object objectValue, sol::object otherValue) -> sol::object {
			auto& game = LuaGetGame(L);
			auto& objectManager = game.GetObjectManager();
			auto object = LuaGetObject(objectManager, objectValue);
			auto other = LuaGetObject(objectManager, otherValue);
			if (!object || !other) {
				return sol::lua_nil;
			}

			const auto delta = other->GetPosition() - object->GetPosition();
			const float length = glm::length(delta);
			const glm::vec3 facing = object->GetOrientation() * glm::vec3(0.f, 1.f, 0.f);
			if (length <= 0.000001f || glm::length(facing) <= 0.000001f) {
				return sol::make_object(L, 0.0);
			}

			const auto direction = delta / length;
			const auto forward = glm::normalize(facing);
			float angle = std::acos(std::clamp(glm::dot(forward, direction), -1.f, 1.f));
			if (glm::cross(forward, direction).z < 0) {
				angle = glm::two_pi<float>() - angle;
			}
			return sol::make_object(L, static_cast<double>(glm::degrees(angle)));
		}

		auto GetFootprintRadius(sol::this_state L, sol::object objectValue) {
			auto& game = LuaGetGame(L);
			auto object = LuaGetObject(game.GetObjectManager(), objectValue);
			if (object) {
				return object->GetFootprintRadius();
			}
			return 0.f;
		}

		auto Move(sol::this_state L, sol::object objectValue, glm::vec3 position, bool teleport) {
			auto& game = LuaGetGame(L);
			auto object = LuaGetObject(game.GetObjectManager(), objectValue);
			if (object && object->HasLocomotionData()) {
				const auto& locomotionData = object->GetLocomotionData();
				if (teleport) {
					// A teleport, not a stop: MoveObject only moves the client's object for one.
					locomotionData->TeleportAndFace(position, glm::vec3(0.f));
				} else {
					locomotionData->SetGoalPosition(position);
				}
				game.MoveObject(object, *locomotionData);
			}
		}

		// The rate a cast's animation plays at: a basic's attack speed (game/heroaction.h). agent: the
		// cast's own object, whose attack speed it is, whatever object the animation is for.
		float CastAnimationRate(const Game::Ability* ability, const Game::ObjectPtr& agent) {
			if (!ability || !agent) {
				return 1.f;
			}
			return Game::HeroAction::AnimationRate(ability->IsBasic(), agent->GetAttributeValue(Game::AttributeType::AttackSpeedScale));
		}

		// nGameObject.SetAnimationState's rate inside an ability, as native 0xa01670 sets it: only on the
		// instance's own thread (its type +0xdc is 1), from the instance's agent (+0x34, its attack speed at
		// +0x78), for a basic. A thread the cast started (type 2: a shot in flight, nThread.Create) plays at 1,
		// and so does a cast animating its target or a summon at its own speed. Here the cast's own thread is
		// the one its cast context sits on (WatchCastEnd); the agent's attributes stand in for the snapshot,
		// as nAbility.GetAgentAttributeSnapshot does.
		float ThreadAnimationRate(sol::this_state L, Game::Instance& game) {
			const auto ability = LuaGetAbility(L);
			const auto thread = game.GetLua().GetThread(L);
			if (!ability || !thread) {
				return 1.f;
			}
			const sol::table context = game.GetLua().GetCastContext(thread);
			if (!context.valid()) {
				return 1.f;
			}
			sol::object agentValue = context["object"];
			return CastAnimationRate(ability, LuaGetObject(game.GetObjectManager(), agentValue));
		}

		auto SetAnimationState(sol::this_state L, sol::object objectValue, uint32_t animationState, sol::optional<bool> overlay, sol::optional<float> scale) {
			if (animationState == 0) {
				return;
			}

			auto& game = LuaGetGame(L);
			const auto object = LuaGetObject(game.GetObjectManager(), objectValue);
			// Inside a basic's cast at its agent's attack speed, as native nGameObject.SetAnimationState does
			// there (0xa01670, ThreadAnimationRate); gate 0 there too.
			const float rate = scale.value_or(ThreadAnimationRate(L, game));
			game.SendAnimationState(object, animationState, overlay.value_or(false), rate);
			if (const auto thread = game.GetLua().GetThread(L); object && thread) {
				object->SetAnimationScriptStart(thread->started_ms());
			}
		}

		// nAbility.PlayAnimationSequence's step (scriptapi.cpp), as native 0xa66a50 sends it: gated with the
		// sync byte of the player's request the cast answers (0 for anyone else's cast), at the basic's
		// attack-speed rate, so that the hero's own client keeps the animation it predicted (0x53a1f0).
		auto PlayCastAnimation(sol::this_state L, sol::object objectValue, uint32_t animationState, uint32_t abilityId, sol::optional<uint32_t> gate) {
			if (animationState == 0) {
				return;
			}

			auto& game = LuaGetGame(L);
			const auto object = LuaGetObject(game.GetObjectManager(), objectValue);
			const auto& ability = game.GetLua().GetAbility(abilityId);
			game.SendAnimationState(object, animationState, false, CastAnimationRate(ability ? ability.get() : LuaGetAbility(L), object), gate.value_or(0));
			if (const auto thread = game.GetLua().GetThread(L); object && thread) {
				object->SetAnimationScriptStart(thread->started_ms());
			}
		}

		auto ResetAnimationState(sol::this_state L, sol::object objectValue) {
			// State zero sends the object back to what it was doing.
			auto& game = LuaGetGame(L);
			const auto object = LuaGetObject(game.GetObjectManager(), objectValue);

			// A script started before the one that set the current animation leaves it alone.
			// Lightning Tempest's active lets go of its hero at 2 s and resets it on every shot for
			// 10 s more, which cut a Meteor Strike cast in between at 0.19 s. Darkspin resets that
			// ability's hero once, at its release (gameplay/ability_burst.go).
			if (const auto thread = game.GetLua().GetThread(L);
				object && thread && object->GetAnimationScriptStart() > thread->started_ms()) {
				return;
			}
			game.SendAnimationState(object, 0);
		}

		// The death the killing hit calls for (0xa018d0, HitDescriptors::DeathAnimations). Only a
		// combatant with character animations plays one.
		auto SetAnimationStateToDeath(sol::this_state L, sol::object objectValue) {
			auto& game = LuaGetGame(L);
			const auto object = LuaGetObject(game.GetObjectManager(), objectValue);
			if (!object || !object->HasCombatantData() || !object->GetNoun()) {
				return;
			}

			const auto& animations = object->GetNoun()->GetCharacterAnimation();
			if (!animations) {
				return;
			}

			const sol::table data = game.GetLua().GetPrivateTable(object->GetId());
			const uint32_t hit = data.valid() ? data.get_or<uint32_t>(hitDescriptorsKey, 0) : 0;

			uint32_t state = Game::HitDescriptors::fallbackDeathState;
			for (const auto type : Game::HitDescriptors::DeathAnimations(hit)) {
				if (const auto [death, _] = animations->GetAnimationData(type); death != 0) {
					state = death;
					break;
				}
			}
			// The death the server sent at the moment of death (Instance::OnObjectDeath picks it from the same
			// hit) is not sent again by nBehavior_Death 50 ms later: a second one restarts a death whose
			// shouldInterruptSelf is set (the repair bot's zlm_minn_tc_2_death_melee, random playback) with
			// another clip (0x4d8e70). INFERRED: native 0xa018d0 always sends, but there it is the only send;
			// skipping a repeat of the playing state stands in for that. A revive's exit step sets state 0, so
			// a later death still goes.
			if (object->GetLastAnimationState() == state) {
				return;
			}
			game.SendDeathAnimation(object, state);
		}

		// Plays the noun's animation of that type when it has one, and gives its duration (0 if none).
		float PlayCharacterAnimation(sol::this_state L, sol::object& objectValue, Game::CharacterAnimationType type) {
			auto& game = LuaGetGame(L);
			const auto object = LuaGetObject(game.GetObjectManager(), objectValue);
			const auto& noun = object ? object->GetNoun() : nullptr;
			const auto& animations = noun ? noun->GetCharacterAnimation() : nullptr;
			if (!animations) {
				return 0.f;
			}

			const auto [state, duration] = animations->GetAnimationData(type);
			if (state == 0) {
				return 0.f;
			}
			game.SendAnimationState(object, state);
			return duration;
		}

		// 0xa02060: the dance state of the object's noun (its CharacterAnimation's danceEmoteAnimState, the
		// record's +0x144), 0 when it has none. ability_dance plays it.
		uint32_t GetDanceEmoteAnimationState(sol::this_state L, sol::object objectValue) {
			auto& game = LuaGetGame(L);
			const auto object = LuaGetObject(game.GetObjectManager(), objectValue);
			const auto& noun = object ? object->GetNoun() : nullptr;
			const auto& animations = noun ? noun->GetCharacterAnimation() : nullptr;
			return animations ? std::get<0>(animations->GetAnimationData(Game::CharacterAnimationType::Dance)) : 0u;
		}

		// Repair bots shut down with it as their passive idle starts (nBehavior_IdleWithIntro): the
		// enterPassiveIdle animation, and its duration, else 0 (0xa01cd0).
		auto SetAnimationStateToEnterPassiveIdle(sol::this_state L, sol::object objectValue) {
			return PlayCharacterAnimation(L, objectValue, Game::CharacterAnimationType::EnterPassiveIdle);
		}

		// The preAggro animation when the noun has one; it gives nothing back (0xa01e00).
		auto SetAnimationStateToPreAggroIdle(sol::this_state L, sol::object objectValue) {
			PlayCharacterAnimation(L, objectValue, Game::CharacterAnimationType::PreAggro);
		}

		// The last hit's nHitDescriptors, 0 before any (0xa03ad0). On a corpse that is its killing hit.
		// Approximate: weapon hits with no script (Instance::WeaponAttack) are not counted.
		auto GetHitDescriptors(sol::this_state L, sol::object objectValue) {
			auto& game = LuaGetGame(L);
			const auto object = LuaGetObject(game.GetObjectManager(), objectValue);
			if (!object) {
				return 0u;
			}
			const sol::table data = game.GetLua().GetPrivateTable(object->GetId());
			return data.valid() ? data.get_or<uint32_t>(hitDescriptorsKey, 0) : 0u;
		}

		// The last hit's direction as three numbers, 0 before any (0xa0b950). Behavior_Death turns a
		// corpse knocked back toward it.
		auto GetHitDirection(sol::this_state L, sol::object objectValue) {
			auto& game = LuaGetGame(L);
			const auto object = LuaGetObject(game.GetObjectManager(), objectValue);
			const sol::table data = object ? game.GetLua().GetPrivateTable(object->GetId()) : sol::table();
			const sol::optional<glm::vec3> direction = data.valid() ? data.get<sol::optional<glm::vec3>>(hitDirectionKey) : sol::nullopt;
			const auto value = direction.value_or(glm::vec3(0.f));
			return std::make_tuple(value.x, value.y, value.z);
		}

		// (0xa02b40, LuaIsCorpseFading.)
		auto IsCorpseFadingAway(sol::this_state L, sol::object objectValue) {
			auto& game = LuaGetGame(L);
			const auto object = LuaGetObject(game.GetObjectManager(), objectValue);
			return object && LuaIsCorpseFading(game.GetLua(), *object);
		}

		// A repair keeps the corpse it works on (modifier_beingrepaired: 10 s): the death behavior's
		// WaitForHitpointsAbove gives up when the timer runs out (0xa03740, 0x9ffb20).
		auto SetDeathTimer(sol::this_state L, sol::object objectValue, float seconds) {
			auto& game = LuaGetGame(L);
			if (const auto object = LuaGetObject(game.GetObjectManager(), objectValue)) {
				LuaSetDeathTimer(game.GetLua(), object->GetId(), game.GetTime(), seconds);
			}
		}

		// Approximate: only the server's scripts hear it; the client's flag (CombatantData) is not sent.
		auto SetCorpseFadingAway(sol::this_state L, sol::object objectValue) {
			auto& game = LuaGetGame(L);
			if (const auto object = LuaGetObject(game.GetObjectManager(), objectValue)) {
				game.GetLua().CreatePrivateTable(object->GetId())[corpseFadingKey] = true;
			}
		}

		// The NPC's rank, which its scripts scale by (GetRankedValueNPC; ShouldRepair's DontRepair). The
		// client reads NonPlayerClass.npcRank, adds 1 while a certain ability runs and stops at 3; with no
		// NPC class it is 1 (0xa02340, 0x9e4b50, 0xa17630). Approximate: the +1 is not ported. 1-1's
		// minions and specials are rank 1, its captain (Illust the Accelerator) 3.
		auto GetNPCRank(sol::this_state L, sol::object objectValue) {
			constexpr int32_t lowestRank = 1;
			constexpr int32_t highestRank = 3;
			auto& game = LuaGetGame(L);
			const auto object = LuaGetObject(game.GetObjectManager(), objectValue);
			const auto& noun = object ? object->GetNoun() : nullptr;
			const auto& npcClass = noun ? noun->GetNonPlayerClassData() : nullptr;
			return npcClass ? std::clamp(npcClass->GetNpcRank(), lowestRank, highestRank) : lowestRank;
		}

		// A random point within range of the centre object (RangePoint), as three numbers.
		auto GetPositionWithinRange(sol::this_state L, sol::object centerValue, float range, bool radial) {
			auto& game = LuaGetGame(L);
			const auto center = LuaGetObject(game.GetObjectManager(), centerValue);
			if (!center) {
				return glm::vec3(0.f);
			}
			return Game::RangePoint::Pick(center->GetPosition(), center->GetOrientation(), range, radial,
				utils::random::get<float>(0.f, 1.f), utils::random::get<float>(0.f, 1.f));
		}

		auto SetAnimationStateToAggro(sol::this_state L, sol::object objectValue, sol::optional<bool> subsequent) {
			float duration = 0;

			auto& game = LuaGetGame(L);
			auto object = LuaGetObject(game.GetObjectManager(), objectValue);
			if (!object) {
				return duration;
			}

			const auto& noun = object->GetNoun();
			if (!noun) {
				return duration;
			}

			const auto& animations = noun->GetCharacterAnimation();
			if (!animations) {
				return duration;
			}

			uint32_t state;
			if (subsequent.value_or(false)) {
				std::tie(state, duration) = animations->GetAnimationData(Game::CharacterAnimationType::SubsequentAggro);
			} else {
				std::tie(state, duration) = animations->GetAnimationData(Game::CharacterAnimationType::Aggro);
			}

			game.SendAnimationState(object, state);
			return duration;
		}

		auto SetGraphicsState(sol::this_state L, sol::object objectValue, uint32_t graphicsState) {
			if (graphicsState == 0) {
				return;
			}

			auto& game = LuaGetGame(L);
			game.SendObjectGfxState(LuaGetObject(game.GetObjectManager(), objectValue), graphicsState);
		}

		auto GetAttributeSnapshot(sol::this_state L, sol::object objectValue) {
			const auto& game = LuaGetGame(L);
			const auto& object = LuaGetObject(game.GetObjectManager(), objectValue);

			if (object && object->GetAttributeSnapshot()) {
				return object->GetAttributeSnapshot();
			}

			Game::AttributesPtr attributes;
			if (object && object->HasAttributeData()) {
				attributes = std::make_shared<Game::Attributes>(*object->GetAttributeData());
				attributes->SetOwnerObject(object);
				// Whose it is, as the client's snapshot keeps it (0x9e3140): a pet's is its owner's.
				attributes->SetSourcePlayerIndex(object->GetSourcePlayerIndex());
			}

			return attributes;
		}

		auto SetAttributeSnapshot(sol::this_state L, sol::object objectValue, sol::object attributeSnapshotValue) {
			auto& game = LuaGetGame(L);

			const auto& object = LuaGetObject(game.GetObjectManager(), objectValue);
			if (object && attributeSnapshotValue.is<Game::AttributesPtr>()) {
				object->SetAttributeSnapshot(attributeSnapshotValue.as<Game::AttributesPtr>());
			}
		}

		auto GetWeaponDamage(sol::this_state L, sol::object objectValue) {
			auto& game = LuaGetGame(L);
			auto object = LuaGetObject(game.GetObjectManager(), objectValue);

			sol::table damageRange = sol::state_view(L).create_table(2);
			if (object && object->HasAttributeData()) {
				const auto& weaponDamage = object->GetAttributeData()->GetWeaponDamage();
				damageRange[1] = std::get<0>(weaponDamage);
				damageRange[2] = std::get<1>(weaponDamage);
			}

			return damageRange;
		}

		auto IsCombatant(sol::this_state L, sol::object objectValue) {
			auto& game = LuaGetGame(L);
			auto object = LuaGetObject(game.GetObjectManager(), objectValue);
			if (object) {
				return object->HasCombatantData();
			}
			return false;
		}

		void SendCooldown(Game::Instance& game, const Game::ObjectPtr& object, uint32_t abilityId, const Game::CooldownSpan& span) {
			game.SendCooldownUpdate(object, abilityId, span.start, span.Duration());
		}

		void SendCooldowns(Game::Instance& game, const Game::ObjectPtr& object, const Game::CooldownTable::Changes& changes) {
			for (const auto& [abilityId, span] : changes) {
				SendCooldown(game, object, abilityId, span);
			}
		}

		// nAbility.ResetAbilityCooldown: the ability's full cooldown at that rank, from now
		auto RestartCooldown(sol::this_state L, sol::object objectValue, uint32_t abilityId, sol::optional<int32_t> rank) {
			auto& game = LuaGetGame(L);
			auto object = LuaGetObject(game.GetObjectManager(), objectValue);
			const auto& ability = game.GetLua().GetAbility(abilityId);
			if (object && ability) {
				const auto milliseconds = Game::CastPayment(*object, *ability, abilityId, rank.value_or(1)).GetCost().cooldownMs;
				SendCooldown(game, object, abilityId, object->GetCooldowns().Start(abilityId, game.GetTime(), milliseconds));
			}
		}

		// nAbility.AddCooldownTime, in milliseconds
		auto ShiftCooldown(sol::this_state L, sol::object objectValue, uint32_t abilityId, double milliseconds) {
			auto& game = LuaGetGame(L);
			auto object = LuaGetObject(game.GetObjectManager(), objectValue);
			if (object) {
				if (const auto span = object->GetCooldowns().Shift(abilityId, static_cast<int64_t>(milliseconds))) {
					SendCooldown(game, object, abilityId, *span);
				}
			}
		}

		// nAbility.RemoveCooldownTime: one ability's cooldown, or every one without an ability
		auto ClearCooldown(sol::this_state L, sol::object objectValue, sol::optional<uint32_t> abilityId) {
			auto& game = LuaGetGame(L);
			auto object = LuaGetObject(game.GetObjectManager(), objectValue);
			if (!object) {
				return;
			}
			auto& cooldowns = object->GetCooldowns();
			if (!abilityId) {
				SendCooldowns(game, object, cooldowns.ClearAll(game.GetTime()));
			} else if (const auto span = cooldowns.Clear(*abilityId, game.GetTime())) {
				SendCooldown(game, object, *abilityId, *span);
			}
		}

		// nAbility.ScaleCooldownTime: one ability's cooldown, or every one without an ability
		auto ScaleCooldown(sol::this_state L, sol::object objectValue, float scale, sol::optional<uint32_t> abilityId) {
			auto& game = LuaGetGame(L);
			auto object = LuaGetObject(game.GetObjectManager(), objectValue);
			if (!object) {
				return;
			}
			auto& cooldowns = object->GetCooldowns();
			if (!abilityId) {
				SendCooldowns(game, object, cooldowns.ScaleAll(game.GetTime(), scale));
			} else if (const auto span = cooldowns.Scale(*abilityId, game.GetTime(), scale)) {
				SendCooldown(game, object, *abilityId, *span);
			}
		}

		auto GetAbilityAttributeValue(sol::this_state L, sol::object objectValue, uint32_t abilityId) {
			auto& game = LuaGetGame(L);
			auto object = LuaGetObject(game.GetObjectManager(), objectValue);
			const auto& ability = game.GetLua().GetAbility(abilityId);
			return object && ability ? object->GetAbilityAttributeValue(*ability) : 0.f;
		}

		// For an ability whose script says when it is paid (nAbility.PayCooldownAndMana)
		auto PayForCast(sol::this_state L, sol::object objectValue, uint32_t abilityId, sol::optional<int32_t> rank) {
			auto& game = LuaGetGame(L);
			auto object = LuaGetObject(game.GetObjectManager(), objectValue);
			const auto& ability = game.GetLua().GetAbility(abilityId);
			if (object && ability) {
				const auto span = Game::CastPayment(*object, *ability, abilityId, rank.value_or(1)).Pay();
				if (span.Duration() > 0) {
					SendCooldown(game, object, abilityId, span);
				}
			}
		}

		auto TakeDamage(sol::this_state L,
			sol::object objectValue,
			sol::object attackerValue,
			sol::object attributeSnapshotValue,
			sol::table damageRange,
			Game::DamageType damageType,
			Game::DamageSource damageSource,
			float damageCoefficient,
			Game::Descriptors descriptors,
			sol::optional<float> damageMultiplier,
			sol::optional<glm::vec3> direction
		) {
			auto& game = LuaGetGame(L);
			const auto& objectManager = game.GetObjectManager();

			auto object = LuaGetObject(objectManager, objectValue);
			// The level's scenery cannot be hit (LEVEL_DESTRUCTIBLES): a script that names a machine a hero
			// clicked gets no hit, and the client no damage number over it. A breakable one can
			// (LEVEL_BREAKABLES).
			if (object && (!object->IsLevelScenery() || object->IsBreakable())) {
				auto attacker = LuaGetObject(objectManager, attackerValue);

				Game::AttributesPtr attributes;
				if (attributeSnapshotValue.is<Game::AttributesPtr>()) {
					attributes = attributeSnapshotValue.as<Game::AttributesPtr>();
				}

				Game::CombatEvent combatEvent;
				combatEvent.mTargetId = object->GetId();
				combatEvent.mDirection = direction.value_or(glm::zero<glm::vec3>());

				const auto range = Game::ScaleForAttacker(game,
					attacker.get(), attributes, std::make_tuple(damageRange.raw_get_or(1, 0.f), damageRange.raw_get_or(2, 0.f)),
					damageType, damageSource, damageCoefficient, descriptors);
				const float healthBefore = object->GetHealth();
				const bool wasAlive = healthBefore > 0;
				const auto& result = object->TakeDamage(
					attributes,
					range,
					damageType,
					damageSource,
					damageCoefficient,
					descriptors,
					damageMultiplier.value_or(1.0f),
					combatEvent.mDirection
				);

				// The victim keeps its last hit (GetHitDescriptors), so a corpse keeps the one that killed it:
				// Zelem repair bots leave critically killed robots alone. Knockback is not known here; a
				// knockback is a modifier of its own.
				if (result.landed && wasAlive) {
					auto data = game.GetLua().CreatePrivateTable(object->GetId());
					data[hitDescriptorsKey] = Game::HitDescriptors::Of(result.critical, damageSource, damageType, descriptors, false);
					data[hitDirectionKey] = combatEvent.mDirection;
				}

				// Who dealt it: the client's own hits get its "damage done by me" text and hit sound (0x4e3286).
				// A modifier's or a DoT's hit names its snapshot's owner.
				if (attacker) {
					combatEvent.mSourceId = attacker->GetId();
				} else if (const auto owner = attributes ? attributes->GetOwnerObject() : nullptr) {
					combatEvent.mSourceId = owner->GetId();
				}
				combatEvent.mDeltaHealth = result.damage;
				// The health it lost in whole points, so a killing blow shows what the target had left, not
				// the whole roll ("Crit! -52" on a 22 HP robot). INFERRED from the native heal, which counts
				// int(HP before) - int(HP after) (0x9e5e80, 0x9e5ec3); the client has no damage sender.
				combatEvent.mIntegerHpChange = static_cast<int32_t>(healthBefore) - static_cast<int32_t>(object->GetHealth());
				combatEvent.mFlags = Game::CombatFlagsFor(result, object->GetHealth() <= 0);

				game.SendCombatEvent(combatEvent);

				// Which ability or modifier dealt it is not passed in, so those slots stay unknown.
				Game::DamageReport hit;
				hit.victim = object->GetId();
				hit.attacker = attacker ? attacker->GetId() : 0;
				hit.amount = result.damage;
				hit.descriptors = static_cast<uint32_t>(descriptors);
				hit.damageType = static_cast<uint32_t>(damageType);
				hit.damageSource = static_cast<uint32_t>(damageSource);
				game.ReportDamage(hit);
				if (result.outcome == Game::HitOutcome::Dodged) {
					game.ReportDodge(hit.victim, hit.attacker);
				}
				return std::make_tuple(result.landed, result.damage, result.critical);
			}

			return std::make_tuple(false, 0.f, false);
		}

		auto Heal(sol::this_state L,
			sol::object objectValue,
			sol::object attackerValue,
			sol::object attributeSnapshotValue,
			sol::table healRange,
			float healCoefficient,
			sol::optional<Game::Descriptors> descriptors,
			sol::optional<bool> critical,
			sol::optional<bool> canResurrect
		) {
			auto& game = LuaGetGame(L);
			const auto& objectManager = game.GetObjectManager();

			auto object = LuaGetObject(objectManager, objectValue);
			if (object && !object->IsLevelScenery()) {
				auto attacker = LuaGetObject(objectManager, attackerValue);

				Game::AttributesPtr attributes;
				if (attributeSnapshotValue.is<Game::AttributesPtr>()) {
					attributes = attributeSnapshotValue.as<Game::AttributesPtr>();
				}

				Game::CombatEvent combatEvent;
				combatEvent.mTargetId = object->GetId();
				combatEvent.mSourceId = attacker ? attacker->GetId() : 0;

				const float healthBefore = object->GetHealth();
				const auto& result = object->Heal(
					attributes,
					std::make_tuple(healRange.raw_get_or(1, 0.f), healRange.raw_get_or(2, 0.f)),
					healCoefficient,
					descriptors.value_or(Game::Descriptors::IsBasic),
					critical.value_or(false),
					false
				);

				// As the native heal sends it (0x9e5e80 -> 0x9e5800 -> 0x9e4d90): nothing for no amount, else
				// the amount below 0 with the Heal flag, and the whole points gained as int(HP before) -
				// int(HP after), also below 0. The client tells a heal from damage by that sign alone
				// (0x4e323d): sent above 0, a Reparatron's revive showed "-10" over the robot.
				const float healed = std::get<0>(result);
				if (healed > 0) {
					using Flags = utils::enum_helper<Game::CombatEventFlags>;
					combatEvent.mDeltaHealth = -healed;
					combatEvent.mIntegerHpChange = static_cast<int32_t>(healthBefore) - static_cast<int32_t>(object->GetHealth());
					combatEvent.mFlags = Game::CombatEventFlags::Heal;
					if (std::get<1>(result)) {
						combatEvent.mFlags = Flags::bor(combatEvent.mFlags, Game::CombatEventFlags::Critical);
					}
					game.SendCombatEvent(combatEvent);

					// One that was dead is told it is back ("Resurrected!"), as 0x9e5870 does after a heal
					// of a target at 0 health (0x9e5d49, 0x9e5f11).
					if (healthBefore <= 0 && object->GetHealth() > 0) {
						Game::CombatEvent resurrected;
						resurrected.mTargetId = object->GetId();
						resurrected.mSourceId = combatEvent.mSourceId;
						resurrected.mFlags = Game::CombatEventFlags::Resurrected;
						game.SendCombatEvent(resurrected);
					}
				}
				return result;
			}

			return std::make_tuple(0.f, false);
		}

		auto AddEffect(sol::this_state L, sol::object objectValue, sol::object serverEventDef, sol::optional<sol::object> secondaryObjectValue, sol::optional<glm::vec3> targetPointValue) {
			auto& game = LuaGetGame(L);
			const auto& objectManager = game.GetObjectManager();

			auto object = LuaGetObject(objectManager, objectValue);
			if (object) {
				uint32_t effect;
				if (serverEventDef.is<uint32_t>()) {
					effect = serverEventDef.as<uint32_t>();
				} else if (serverEventDef.is<std::string>()) {
					effect = utils::hash_id(serverEventDef.as<std::string>());
				} else {
					effect = 0;
				}

				uint8_t evicted = 0;
				uint32_t evictedEffect = 0;
				auto index = object->AddEffect(effect, &evicted, &evictedEffect);
				if (evicted != 0) {
					// All 16 client slots were held, so an old copy makes room (EffectList::Add). Its
					// remove goes first: the client's add overwrites the slot without stopping the old
					// copy, which would then play on until that index is removed again, and that remove
					// (0x506c40 stops every effect tagged with the index) would take the new copy too.
					game.GetLua().Trace(std::format("EFFECT evicted object={} index={} effect={} for={}",
						object->GetId(), evicted, evictedEffect, effect));
					Game::ServerEvent removal;
					removal.mObjectId = object->GetId();
					removal.mEffectIndex = evicted;
					removal.mRemove = true;
					removal.mHardStop = true;
					game.SendServerEvent(removal);
				}
				if (index == 0) {
					return index;
				}

				Game::ServerEvent serverEvent;
				serverEvent.mServerEventDef = effect;
				serverEvent.mEffectIndex = index;
				serverEvent.mForceAttach = true;
				serverEvent.mObjectId = object->GetId();

				if (targetPointValue.has_value()) {
					serverEvent.mTargetPoint = targetPointValue.value();
				} else {
					serverEvent.mTargetPoint = object->GetPosition();
				}

				// serverEvent.SetIgnoredPlayerBits(ignoredPlayerBits);
				if (secondaryObjectValue) {
					auto secondaryObject = LuaGetObject(objectManager, *secondaryObjectValue);
					if (secondaryObject) {
						serverEvent.mSecondaryObjectId = secondaryObject->GetId();
					}
				}

				game.SendServerEvent(serverEvent);
				return serverEvent.mEffectIndex;
			}

			return static_cast<uint8_t>(0);
		}

		// 1 when an effect was removed, else 0: scripts loop on it to clear stacked copies of an effect
		// and spend one per call (LightningRogueSupport's orbs: "while RemoveEffect(...) == 1").
		auto RemoveEffect(sol::this_state L, sol::object objectValue, sol::object effectValue, sol::optional<bool> hardStop) {
			uint32_t effect;
			if (effectValue.is<uint32_t>()) {
				effect = effectValue.as<uint32_t>();
			} else if (effectValue.is<std::string>()) {
				effect = utils::hash_id(effectValue.as<std::string>());
			} else {
				return 0;
			}

			auto& game = LuaGetGame(L);
			auto object = LuaGetObject(game.GetObjectManager(), objectValue);
			if (object) {
				auto index = object->RemoveEffect(effect);
				if (index != 0) {
					Game::ServerEvent serverEvent;
					serverEvent.mObjectId = object->GetId();
					serverEvent.mEffectIndex = index;
					serverEvent.mRemove = true;
					serverEvent.mHardStop = hardStop.value_or(true);
					// serverEvent.SetIgnoredPlayerBits(ignoredPlayerBits);

					game.SendServerEvent(serverEvent);
					return 1;
				}
			}
			return 0;
		}

		auto RemoveEffectIndex(sol::this_state L, sol::object objectValue, uint8_t index, sol::optional<bool> hardStop) {
			if (index == 0) {
				return;
			}

			auto& game = LuaGetGame(L);
			auto object = LuaGetObject(game.GetObjectManager(), objectValue);
			if (object) {
				auto removed = object->RemoveEffectByIndex(index);
				if (removed) {
					Game::ServerEvent serverEvent;
					serverEvent.mObjectId = object->GetId();
					serverEvent.mEffectIndex = index;
					serverEvent.mRemove = true;
					serverEvent.mHardStop = hardStop.value_or(true);
					// serverEvent.SetIgnoredPlayerBits(ignoredPlayerBits);

					game.SendServerEvent(serverEvent);
				}
			}
		}

		auto UseAbility(sol::this_state L, sol::object objectValue, uint32_t abilityId, sol::object targetObjectValue, glm::vec3 targetPosition, sol::optional<int32_t> rank) {
			auto& game = LuaGetGame(L);

			const auto& ability = game.GetLua().GetAbility(abilityId);
			if (ability) {
				const auto& objectManager = game.GetObjectManager();

				auto object = LuaGetObject(objectManager, objectValue);
				// A script's request of an ability that needs its agent is queued on the agent's brain
				// (0xa67920 -> 0x9e1540 -> 0xa20c30), which a dead mob's never serves: its death leaf comes
				// first, and the request's stimulus is cleared after each think (0xa21800). One that does not
				// need its agent starts at once on a corpse in the client too (0x9e1540 -> 0x9e0ae0).
				// A death ability (AIDefinition deathAbility, 0xa21aa0) would start through the tree, not
				// here; the server has none yet. INFERRED: a hero's summon (pet) is gated as a mob, since
				// 0x9d6860 gives it the creature tree too; not stepped.
				if (object && !object->IsPlayerControlled() && object->HasCombatantData() && object->GetHealth() <= 0 &&
					object->GetNoun() && object->GetNoun()->IsCreature() &&
					Game::EndsWithAgentDeath(ability->RequiresAgent(), ability->FinishOnDeath())) {
					game.GetLua().Trace(std::format("CAST refused dead agent ability={} object={}", abilityId, object->GetId()));
				} else if (object) {
					auto targetObject = LuaGetObject(objectManager, targetObjectValue);
					ability->Tick(object, targetObject, targetPosition, std::max(1, rank.value_or(1)));
				}
			}
		}

		auto DropLoot(sol::this_state L, sol::object objectValue, sol::object targetObjectValue, Game::DropType dropType) {
			auto& game = LuaGetGame(L);
			const auto& objectManager = game.GetObjectManager();

			auto object = LuaGetObject(objectManager, objectValue);
			auto targetObject = LuaGetObject(objectManager, targetObjectValue);
			if (object && targetObject) {
				game.DropLoot(object, targetObject, dropType);
			}
		}

		auto GetSharedAbilityOffset(sol::this_state L, sol::object objectValue) {
			auto& game = LuaGetGame(L);
			auto object = LuaGetObject(game.GetObjectManager(), objectValue);

			glm::vec3 offset {};
			if (object) {
				const auto& noun = object->GetNoun();
				if (noun) {
					const auto& playerClassData = noun->GetPlayerClassData();
					if (playerClassData) {
						offset = playerClassData->GetSharedAbilityOffset();
					}
				}
			}

			// Three numbers, as the projectile template reads them (a squad ability's shot offset).
			return std::make_tuple(offset.x, offset.y, offset.z);
		}

		auto IncrementNumTimesUsed(sol::this_state L, sol::object objectValue) {
			auto& game = LuaGetGame(L);
			auto object = LuaGetObject(game.GetObjectManager(), objectValue);

			if (object) {
				const auto& interactableData = object->GetInteractableData();
				if (interactableData) {
					interactableData->SetTimesUsed(interactableData->GetTimesUsed() + 1);
				}
			}
		}

		auto GetTeleporterDestination(sol::this_state L, sol::object objectValue) {
			auto& game = LuaGetGame(L);
			auto object = LuaGetObject(game.GetObjectManager(), objectValue);

			glm::vec3 destination {};
			if (object) {
				const auto& marker = game.GetMarker(object->GetMarkerId());
				if (marker) {
					const auto& teleporterData = marker->GetTeleporterData();
					if (teleporterData) {
						const auto& destinationMarker = game.GetMarker(teleporterData->GetDestinationId());
						if (destinationMarker) {
							destination = destinationMarker->GetPosition();
						}
					}
				}
			}

			return destination;
		}

		auto IsStealthed(sol::this_state L, sol::object objectValue) {
			auto& game = LuaGetGame(L);
			auto object = LuaGetObject(game.GetObjectManager(), objectValue);
			if (object) {
				return object->GetStealthType() != Game::StealthType::None;
			}
			return false;
		}
	}

	// nPlayer
	auto nPlayerPickupCrystal() {

	}
}

// Game
namespace Game {
	// LuaBase
	void LuaBase::RegisterFunctions() {
		// os
		auto osTable = mState.create_named_table("os");
		osTable["mtime"] = &utils::get_milliseconds;

		// glm
		{
			mState.new_usertype<glm::vec3>("vec3",
				sol::constructors<glm::vec3(), glm::vec3(float, float, float)>(),

				sol::meta_function::to_string, [](const glm::vec3& v) { return std::format("vec3<{}, {}, {}>", v.x, v.y, v.z); },
				sol::meta_function::addition, [](const glm::vec3& v1, const glm::vec3& v2) -> glm::vec3 { return v1 + v2; },
				sol::meta_function::subtraction, [](const glm::vec3& v1, const glm::vec3& v2) -> glm::vec3 { return v1 - v2; },
				sol::meta_function::multiplication, sol::overload(
					[](const glm::vec3& v1, const glm::vec3& v2) -> glm::vec3 { return v1 * v2; },
					[](const glm::vec3& v1, float f) -> glm::vec3 { return v1 * f; },
					[](float f, const glm::vec3& v1) -> glm::vec3 { return f * v1; }
				),
				sol::meta_function::division, sol::overload(
					[](const glm::vec3& v1, const glm::vec3& v2) -> glm::vec3 { return v1 / v2; },
					[](const glm::vec3& v1, float f) -> glm::vec3 { return v1 / f; },
					[](float f, const glm::vec3& v1) -> glm::vec3 { return f / v1; }
				),
				
				"x", &glm::vec3::x,
				"y", &glm::vec3::y,
				"z", &glm::vec3::z,
					
				"dot", [](const glm::vec3& v1, const glm::vec3& v2) -> float { return glm::dot(v1, v2); },
				"len", [](const glm::vec3& v) -> float { return glm::length(v); },
				"sqrlen", [](const glm::vec3& v) -> float { return glm::length2(v); },
				"distance", [](const glm::vec3& v1, const glm::vec3& v2) -> float { return glm::distance(v1, v2); },
				"distance2", [](const glm::vec3& v1, const glm::vec3& v2) -> float { return glm::distance2(v1, v2); },
				"normalize", [](const glm::vec3& v) -> glm::vec3 { return glm::normalize(v); },
				"cross", [](const glm::vec3& v1, const glm::vec3& v2) -> glm::vec3 { return glm::cross(v1, v2); },
				"direction", [](const glm::vec3& v1, const glm::vec3& v2) -> glm::vec3 { return glm::normalize(v1 - v2); },
				"lerp", [](const glm::vec3& v1, const glm::vec3& v2, float a) -> glm::vec3 { return glm::lerp(v1, v2, a); },
				"scale", [](const glm::vec3& v, float scale) -> glm::vec3 { return v * scale; }
			);

			mState.new_usertype<glm::quat>("quat",
				sol::constructors<glm::quat(), glm::quat(float, float, float, float)>(),

				sol::meta_function::to_string, [](const glm::quat& q) { return std::format("quat<{}, {}, {}, {}>", q.x, q.y, q.z, q.w); },

				"x", &glm::quat::x,
				"y", &glm::quat::y,
				"z", &glm::quat::z,
				"w", &glm::quat::w
			);
		}

		RegisterMath();
		RegisterUtil();
		RegisterClient();
		RegisterAbility();
		RegisterPhysics();
		RegisterGameObject();
		RegisterAbilityAnimationSelection();
		RegisterDebug();
		RegisterNPCType();
		RegisterTuning();
		RegisterPlayer();
		RegisterLocomotion();
	}

	void LuaBase::RegisterMath() {
		auto mathUtil = mState.create_named_table("nMathUtil");
		mathUtil["TransformVector"] = &LuaFunction::nMathUtil::TransformVector;
		mathUtil["RotateVectorByAxisAngle"] = &LuaFunction::nMathUtil::RotateVectorByAxisAngle;
		mathUtil["CircleIntersectsArc"] = &LuaFunction::nMathUtil::CircleIntersectsArc;
		// 0xa0c490 and 0xa0c570 (game/linepoint.h): nine numbers, the point, then the segment's start and end.
		// For nMathUtil.GetQuaternionFromFacingAndPosition: a facing with no length across the ground keeps
		// the plain orientation.
		mathUtil["OrientationFromFacing"] = [](const glm::vec3& facing) {
			return Game::OrientationFromDirection(facing).value_or(glm::quat(1.f, 0.f, 0.f, 0.f));
		};
		mathUtil["DistanceToLine"] = [](float x, float y, float z, float startX, float startY, float startZ, float endX, float endY, float endZ) {
			return Game::LinePoint::Distance({ x, y, z }, { startX, startY, startZ }, { endX, endY, endZ });
		};
		mathUtil["ClosestPointOnLine"] = [](float x, float y, float z, float startX, float startY, float startZ, float endX, float endY, float endZ) {
			const glm::vec3 closest = Game::LinePoint::Closest({ x, y, z }, { startX, startY, startZ }, { endX, endY, endZ });
			return std::make_tuple(closest.x, closest.y, closest.z);
		};
	}

	void LuaBase::RegisterUtil() {
		auto util = mState.create_named_table("nUtil");

		util["SPID"] = [](std::string value) {
			return utils::hash_id(value);
		};

		util["ToGUID"] = [](std::string value) {
			return utils::to_number<uint64_t>(value, 0);
		};

		util["GetAsset"] = [this](std::string value) {
			return mAssets[value];
		};
	}

	void LuaBase::RegisterClient() {
		auto client = mState.create_named_table("nClient");
		
	}

	void LuaBase::RegisterAbility() {
		auto ability = mState.create_named_table("nAbility");
		
	}

	void LuaBase::RegisterPhysics() {
		auto physics = mState.create_named_table("nPhysics");
		
	}

	void LuaBase::RegisterGameObject() {
		auto gameObject = mState.create_named_table("nGameObject");
		
	}

	void LuaBase::RegisterAbilityAnimationSelection() {
		auto abilityAnimationSelection = mState.create_named_table("nAbilityAnimationSelection");
		
	}

	void LuaBase::RegisterDebug() {
		auto debug = mState.create_named_table("nDebug");
		
	}

	void LuaBase::RegisterNPCType() {
		auto npcType = mState.create_named_table("nNPCType");
		
	}

	void LuaBase::RegisterTuning() {
		auto tuning = mState.create_named_table("nTuning");
		
	}

	void LuaBase::RegisterPlayer() {
		auto player = mState.create_named_table("nPlayer");
		
	}

	void LuaBase::RegisterLocomotion() {
		auto locomotion = mState.create_named_table("nLocomotion");
		
	}

	void LuaBase::LoadAssetsCatalog() {
		std::string filepath = "data/assets_catalog.xml";

		pugi::xml_document document;
		if (!document.load_file(filepath.c_str())) {
			return;
		}

		if (auto catalog = document.child("catalog")) {
			for (const auto& entry : catalog.child("entry")) {
				auto asset = utils::xml_get_text_node(entry, "asset");
				auto sourceFilePath = utils::xml_get_text_node(entry, "source_file");
				std::vector<std::string> sourceFilePathComps = utils::explode_string(sourceFilePath, ".");

				if (sourceFilePathComps.size() == 2) {
					std::string folderName = utils::string_tolower(sourceFilePathComps[1]);
					std::string sourceFileFullPath = utils::find_path_ignoring_case("data/serverdata/" + folderName + "/" + sourceFilePath + ".xml").string();
					if (!sourceFileFullPath.empty()) {
						std::string sourceFile = utils::get_file_text(sourceFileFullPath);
						mAssets.insert(std::make_pair(asset, sourceFile));
					}
					else
					{
						std::cout << "Asset " << sourceFilePath << " not found inside serverdata folder" << std::endl;
					}
				}
			}
		}
	}

	// Lua
	uint64_t Lua::GetDeathTimerEndMs(uint32_t id) const {
		const sol::table data = GetPrivateTable(id);
		return data.valid() ? data.get_or<uint64_t>(deathTimerKey, 0) : 0;
	}

	void Lua::RegisterEnums() {
		// Attribute
		mState.new_enum<AttributeType>("Attribute", {
			{ "Strength", AttributeType::Strength },
			{ "Dexterity", AttributeType::Dexterity },
			{ "Mind", AttributeType::Mind },
			{ "MaxHealthIncrease", AttributeType::MaxHealthIncrease },
			{ "MaxHealth", AttributeType::MaxHealth },
			{ "MaxMana", AttributeType::MaxMana },
			{ "DamageReduction", AttributeType::DamageReduction },
			{ "PhysicalDefense", AttributeType::PhysicalDefense },
			{ "PhysicalDamageReduction", AttributeType::PhysicalDamageReduction },
			{ "EnergyDefense", AttributeType::EnergyDefense },
			{ "CriticalRating", AttributeType::CriticalRating },
			{ "NonCombatSpeed", AttributeType::NonCombatSpeed },
			{ "CombatSpeed", AttributeType::CombatSpeed },
			{ "DamageBuff", AttributeType::DamageBuff },
			{ "Silence", AttributeType::Silence },
			{ "Immobilized", AttributeType::Immobilized },
			{ "DefenseBoostBasicDamage", AttributeType::DefenseBoostBasicDamage },
			{ "PhysicalDamageIncrease", AttributeType::PhysicalDamageIncrease },
			{ "PhysicalDamageIncreaseFlat", AttributeType::PhysicalDamageIncreaseFlat },
			{ "AutoCrit", AttributeType::AutoCrit },
			{ "BehindDirectDamageIncrease", AttributeType::BehindDirectDamageIncrease },
			{ "BehindOrSideDirectDamageIncrease", AttributeType::BehindOrSideDirectDamageIncrease },
			{ "CriticalDamageIncrease", AttributeType::CriticalDamageIncrease },
			{ "AttackSpeedScale", AttributeType::AttackSpeedScale },
			{ "CooldownScale", AttributeType::CooldownScale },
			{ "Frozen", AttributeType::Frozen },
			{ "ProjectileSpeedIncrease", AttributeType::ProjectileSpeedIncrease },
			{ "AoEResistance", AttributeType::AoEResistance },
			{ "EnergyDamageBuff", AttributeType::EnergyDamageBuff },
			{ "Intangible", AttributeType::Intangible },
			{ "HealingReduction", AttributeType::HealingReduction },
			{ "EnergyDamageIncrease", AttributeType::EnergyDamageIncrease },
			{ "EnergyDamageIncreaseFlat", AttributeType::EnergyDamageIncreaseFlat },
			{ "Immune", AttributeType::Immune },
			{ "StealthDetection", AttributeType::StealthDetection },
			{ "LifeSteal", AttributeType::LifeSteal },
			{ "RejectModifier", AttributeType::RejectModifier },
			{ "AoEDamage", AttributeType::AoEDamage },
			{ "TechnologyTypeDamage", AttributeType::TechnologyTypeDamage },
			{ "SpacetimeTypeDamage", AttributeType::SpacetimeTypeDamage },
			{ "LifeTypeDamage", AttributeType::LifeTypeDamage },
			{ "ElementsTypeDamage", AttributeType::ElementsTypeDamage },
			{ "SupernaturalTypeDamage", AttributeType::SupernaturalTypeDamage },
			{ "TechnologyTypeResistance", AttributeType::TechnologyTypeResistance },
			{ "SpacetimeTypeResistance", AttributeType::SpacetimeTypeResistance },
			{ "LifeTypeResistance", AttributeType::LifeTypeResistance },
			{ "ElementsTypeResistance", AttributeType::ElementsTypeResistance },
			{ "SupernaturalTypeResistance", AttributeType::SupernaturalTypeResistance },
			{ "MovementSpeedBuff", AttributeType::MovementSpeedBuff },
			{ "ImmuneToDebuffs", AttributeType::ImmuneToDebuffs },
			{ "BuffDuration", AttributeType::BuffDuration },
			{ "DebuffDuration", AttributeType::DebuffDuration },
			{ "ManaSteal", AttributeType::ManaSteal },
			{ "DebuffDurationIncrease", AttributeType::DebuffDurationIncrease },
			{ "EnergyDamageReduction", AttributeType::EnergyDamageReduction },
			{ "Incorporeal", AttributeType::Incorporeal },
			{ "DoTDamageIncrease", AttributeType::DoTDamageIncrease },
			{ "MindControlled", AttributeType::MindControlled },
			{ "SwapDisabled", AttributeType::SwapDisabled },
			{ "ImmuneToRandomTeleport", AttributeType::ImmuneToRandomTeleport },
			{ "ImmuneToBanish", AttributeType::ImmuneToBanish },
			{ "ImmuneToKnockback", AttributeType::ImmuneToKnockback },
			{ "AoeRadius", AttributeType::AoeRadius },
			{ "PetDamage", AttributeType::PetDamage },
			{ "PetHealth", AttributeType::PetHealth },
			{ "CrystalFind", AttributeType::CrystalFind },
			{ "DNADropped", AttributeType::DNADropped },
			{ "RangeIncrease", AttributeType::RangeIncrease },
			{ "OrbEffectiveness", AttributeType::OrbEffectiveness },
			{ "OverdriveBuildup", AttributeType::OverdriveBuildup },
			{ "OverdriveDuration", AttributeType::OverdriveDuration },
			{ "LootFind", AttributeType::LootFind },
			{ "Surefooted", AttributeType::Surefooted },
			{ "ImmuneToStunned", AttributeType::ImmuneToStunned },
			{ "ImmuneToSleep", AttributeType::ImmuneToSleep },
			{ "ImmuneToTerrified", AttributeType::ImmuneToTerrified },
			{ "ImmuneToSilence", AttributeType::ImmuneToSilence },
			{ "ImmuneToCursed", AttributeType::ImmuneToCursed },
			{ "ImmuneToPoisonOrDisease", AttributeType::ImmuneToPoisonOrDisease },
			{ "ImmuneToBurning", AttributeType::ImmuneToBurning },
			{ "ImmuneToRooted", AttributeType::ImmuneToRooted },
			{ "ImmuneToSlow", AttributeType::ImmuneToSlow },
			{ "ImmuneToPull", AttributeType::ImmuneToPull },
			{ "DoTDamageDoneIncrease", AttributeType::DoTDamageDoneIncrease },
			{ "AggroIncrease", AttributeType::AggroIncrease },
			{ "AggroDecrease", AttributeType::AggroDecrease },
			{ "PhysicalDamageDoneIncrease", AttributeType::PhysicalDamageDoneIncrease },
			{ "PhysicalDamageDoneByAbilityIncrease", AttributeType::PhysicalDamageDoneByAbilityIncrease },
			{ "EnergyDamageDoneIncrease", AttributeType::EnergyDamageDoneIncrease },
			{ "EnergyDamageDoneByAbilityIncrease", AttributeType::EnergyDamageDoneByAbilityIncrease },
			{ "ChannelTimeDecrease", AttributeType::ChannelTimeDecrease },
			{ "CrowdControlDurationDecrease", AttributeType::CrowdControlDurationDecrease },
			{ "DoTDurationDecrease", AttributeType::DoTDurationDecrease },
			{ "AoEDurationIncrease", AttributeType::AoEDurationIncrease },
			{ "HealIncrease", AttributeType::HealIncrease },
			{ "OnLockdown", AttributeType::OnLockdown },
			{ "HoTDoneIncrease", AttributeType::HoTDoneIncrease },
			{ "ProjectileDamageIncrease", AttributeType::ProjectileDamageIncrease },
			{ "DeployBonusInvincibilityTime", AttributeType::DeployBonusInvincibilityTime },
			{ "PhysicalDamageDecreaseFlat", AttributeType::PhysicalDamageDecreaseFlat },
			{ "EnergyDamageDecreaseFlat", AttributeType::EnergyDamageDecreaseFlat },
			{ "MinWeaponDamage", AttributeType::MinWeaponDamage },
			{ "MaxWeaponDamage", AttributeType::MaxWeaponDamage },
			{ "MinWeaponDamagePercent", AttributeType::MinWeaponDamagePercent },
			{ "MaxWeaponDamagePercent", AttributeType::MaxWeaponDamagePercent },
			{ "DirectAttackDamage", AttributeType::DirectAttackDamage },
			{ "DirectAttackDamagePercent", AttributeType::DirectAttackDamagePercent },
			{ "GetHitAnimDisabled", AttributeType::GetHitAnimDisabled },
			{ "XPBoost", AttributeType::XPBoost },
			{ "InvisibleToSecurityTeleporters", AttributeType::InvisibleToSecurityTeleporters },
			{ "BodyScale", AttributeType::BodyScale }
		});

		// NounType
		mState.new_enum<NounType>("NounType", {
			{ "None", NounType::None },
			{ "Creature", NounType::Creature },
			{ "Vehicle", NounType::Vehicle },
			{ "Obstacle", NounType::Obstacle },
			{ "SpawnPoint", NounType::SpawnPoint },
			{ "PathPoint", NounType::PathPoint },
			{ "Trigger", NounType::Trigger },
			{ "PointLight", NounType::PointLight },
			{ "SpotLight", NounType::SpotLight },
			{ "LineLight", NounType::LineLight },
			{ "ParallelLight", NounType::ParallelLight },
			{ "HemisphereLight", NounType::HemisphereLight },
			{ "Animator", NounType::Animator },
			{ "Animated", NounType::Animated },
			{ "GraphicsControl", NounType::GraphicsControl },
			{ "Material", NounType::Material },
			{ "Flora", NounType::Flora },
			{ "LevelshopObject", NounType::LevelshopObject },
			{ "Terrain", NounType::Terrain },
			{ "Weapon", NounType::Weapon },
			{ "Building", NounType::Building },
			{ "Handle", NounType::Handle },
			{ "HealthOrb", NounType::HealthOrb },
			{ "ManaOrb", NounType::ManaOrb },
			{ "ResurrectOrb", NounType::ResurrectOrb },
			{ "Movie", NounType::Movie },
			{ "Loot", NounType::Loot },
			{ "PlacableEffect", NounType::PlacableEffect },
			{ "LuaJob", NounType::LuaJob },
			{ "AbilityObject", NounType::AbilityObject },
			{ "LevelExitPoint", NounType::LevelExitPoint },
			{ "Decal", NounType::Decal },
			{ "Water", NounType::Water },
			{ "Grass", NounType::Grass },
			{ "Door", NounType::Door },
			{ "Crystal", NounType::Crystal },
			{ "Interactable", NounType::Interactable },
			{ "Projectile", NounType::Projectile },
			{ "DestructibleOrnament", NounType::DestructibleOrnament },
			{ "MapCamera", NounType::MapCamera },
			{ "Occluder", NounType::Occluder },
			{ "SplineCamera", NounType::SplineCamera },
			{ "SplineCameraNode", NounType::SplineCameraNode },
			{ "BossPortal", NounType::BossPortal }
		});

		// ClientEventID
		mState.new_enum<ClientEventID>("ClientEventID", {
			{ "AbilityRequiresTarget", ClientEventID::AbilityRequiresTarget },
			{ "AbilityNotReady", ClientEventID::AbilityNotReady },
			{ "SquadAbilityUnavailable", ClientEventID::SquadAbilityUnavailable },
			{ "OverdriveNotCharged", ClientEventID::OverdriveNotCharged },
			{ "OverdriveReady", ClientEventID::OverdriveReady },
			{ "PlayerReady", ClientEventID::PlayerReady },
			{ "PlayerCashOut", ClientEventID::PlayerCashOut },
			{ "PlayerDeath", ClientEventID::PlayerDeath },
			{ "PlayerFreed", ClientEventID::PlayerFreed },
			{ "PlayerLeftGame", ClientEventID::PlayerLeftGame },
			{ "PlayerTrapped", ClientEventID::PlayerTrapped },
			{ "PlayerUnlockedSecondCreature", ClientEventID::PlayerUnlockedSecondCreature },
			{ "PlayerEnteredTunnel", ClientEventID::PlayerEnteredTunnel },
			{ "PlayerExitedTunnel", ClientEventID::PlayerExitedTunnel },
			{ "GameOver", ClientEventID::GameOver },
			{ "LootRoll", ClientEventID::LootRoll },
			{ "LootPickup", ClientEventID::LootPickup },
			{ "LootPlayerDrop", ClientEventID::LootPlayerDrop },
			{ "CatalystPickup", ClientEventID::CatalystPickup },
			{ "TeleportersDeactivated", ClientEventID::TeleportersDeactivated },
			{ "SwitchUnavailable", ClientEventID::SwitchUnavailable },
			{ "InvalidTargetArea", ClientEventID::InvalidTargetArea },
			{ "CannotSwitchHeroPerished", ClientEventID::CannotSwitchHeroPerished },
			{ "WarningFinalHero", ClientEventID::WarningFinalHero },
			{ "SwitchOnCooldown", ClientEventID::SwitchOnCooldown },
			{ "AllyReconnected", ClientEventID::AllyReconnected },
			{ "AllyDisconnected", ClientEventID::AllyDisconnected },
			{ "NotEnoughMana", ClientEventID::NotEnoughMana },
			{ "HealthLow", ClientEventID::HealthLow },
			{ "ManaLow", ClientEventID::ManaLow },
			{ "HordeIncoming", ClientEventID::HordeIncoming },
			{ "HordeDefeated", ClientEventID::HordeDefeated }
		});

		// StealthType
		mState.new_enum<StealthType>("StealthType", {
			{ "None", StealthType::None },
			{ "Technology", StealthType::Technology },
			{ "Supernatural", StealthType::Supernatural },
			{ "FullyInvisible", StealthType::FullyInvisible }
		});

		// DamageSource
		mState.new_enum<DamageSource>("DamageSource", {
			{ "Physical", DamageSource::Physical },
			{ "Energy", DamageSource::Energy }
		});

		// DamageType
		mState.new_enum<DamageType>("DamageType", {
			{ "Technology", DamageType::Technology },
			{ "Spacetime", DamageType::Spacetime },
			{ "Life", DamageType::Life },
			{ "Elements", DamageType::Elements },
			{ "Supernatural", DamageType::Supernatural },
			{ "Generic", DamageType::Generic }
		});

		// Descriptor
		mState.new_enum<Descriptors>("Descriptors", {
			{ "IsMelee", Descriptors::IsMelee },
			{ "IsBasic", Descriptors::IsBasic },
			{ "IsDoT", Descriptors::IsDoT },
			{ "IsAoE", Descriptors::IsAoE },
			{ "IsBuff", Descriptors::IsBuff },
			{ "IsDebuff", Descriptors::IsDebuff },
			{ "IsPhysicalDamage", Descriptors::IsPhysicalDamage },
			{ "IsEnergyDamage", Descriptors::IsEnergyDamage },
			{ "IsCosmetic", Descriptors::IsCosmetic },
			{ "IsHaste", Descriptors::IsHaste },
			{ "IsChannel", Descriptors::IsChannel },
			{ "HitReactNone", Descriptors::HitReactNone },
			{ "IsHoT", Descriptors::IsHoT },
			{ "IsProjectile", Descriptors::IsProjectile },
			{ "IgnorePlayerCount", Descriptors::IgnorePlayerCount },
			{ "IgnoreDifficulty", Descriptors::IgnoreDifficulty },
			{ "IsSelfResurrect", Descriptors::IsSelfResurrect },
			{ "IsInteract", Descriptors::IsInteract },
			{ "IsThorns", Descriptors::IsThorns }
		});

		// NpcType
		mState.new_enum<NpcType>("NpcType", {
			{ "Invalid", NpcType::Invalid },
			{ "Minion", NpcType::Minion },
			{ "Special", NpcType::Special },
			{ "Boss", NpcType::Boss },
			{ "Destructible", NpcType::Destructible },
			{ "Interactable", NpcType::Interactable },
			{ "Agent", NpcType::Agent },
			{ "Victim", NpcType::Victim },
			{ "Captain", NpcType::Captain }
		});

		// DropType
		mState.new_enum<DropType>("DropType", {
			{ "None", DropType::None },
			{ "Orbs", DropType::Orbs },
			{ "Catalysts", DropType::Catalysts },
			{ "Loot", DropType::Loot },
			{ "DNA", DropType::DNA }
		});
	}

	void Lua::RegisterFunctions() {
		// global functions
		// AddEvent (a Phylum global; no game script calls it): the scheduler's task and the server task it
		// queues carry only plain numbers. The callback stays in mEvents on the game thread, and a task
		// whose Lua state is gone (a level change) finds nothing (game/luaevents.h).
		mState["AddEvent"] = [this](sol::this_state L, sol::protected_function callback, uint32_t delay, sol::variadic_args args) {
			if (delay > 0) {
				auto& game = mGame;
				const uint64_t generation = mEvents.Generation();
				const uint32_t eventId = mEvents.Add(EventCall { std::move(callback), std::vector<sol::object>(args.begin(), args.end()) });
				const uint32_t task = game.AddTask(delay, [&game, generation, eventId](uint32_t taskId) {
					game.AddServerTask([&game, generation, eventId, taskId] {
						game.CancelTask(taskId);
						game.FireLuaEvent(generation, eventId);
					});
				});
				mEvents.SetTask(eventId, task);
				return eventId;
			} else {
				callback.call<void>(args);
				return static_cast<uint32_t>(0);
			}
		};

		mState["StopEvent"] = [this](sol::this_state L, uint32_t id) {
			if (const auto task = mEvents.Cancel(id); task && *task) {
				mGame.CancelTask(*task);
			}
		};

		RegisterThread();
		RegisterGame();
		RegisterObjectManager();
		RegisterLocomotion();
		RegisterPlayer();
		RegisterAttributes();
		RegisterObject();
		RegisterAbility();
		RegisterObjective();
		RegisterTriggerVolume();
	}

	void Lua::RegisterThread() {
		auto thread = mState.create_named_table("nThread");

		// nThread.Create(owner, callback, ...)
		thread["Create"] = [this](sol::this_state L, sol::object objectValue, sol::protected_function callback, sol::variadic_args args) {
			LuaThread* thread;

			auto& objectManager = mGame.GetObjectManager();
			auto object = LuaGetObject(objectManager, objectValue);
			if (object) {
				// Whatever the object is running stays the one that a cancel stops: a cast waiting,
				// or the cast making this call before its first wait (as the missile tempest does).
				thread = object->GetLuaThread();
				if (thread && (thread->is_waiting() || thread->lua_state() == L.lua_state())) {
					thread = SpawnThread();
				} else {
					thread = SpawnThreadFor(object);
				}
			} else {
				thread = SpawnThread();
			}

			// A thread a cast starts (a shot in flight, an orb) still belongs to that cast's ability,
			// so its waits get the ability's attack speed and channel time.
			if (const auto ability = LuaGetAbility(L)) {
				const sol::function function = callback;
				thread->call<void>(ability->GetEnvironment(), function, args);
			} else {
				thread->call<void>(callback, args);
			}
		};

		thread["GetValue"] = [this](sol::this_state L, std::string key) {
			auto thread = GetThread(L);
			return (thread != nullptr) ? thread->get_value(key) : sol::make_object(L, sol::lua_nil);
		};

		thread["SetValue"] = [this](sol::this_state L, std::string key, sol::object value) {
			auto thread = GetThread(L);
			if (thread) {
				thread->set_value(key, std::move(value));
			}
		};

		thread["Sleep"] = sol::yielding([this](sol::this_state L, int32_t milliseconds) {
			auto thread = GetThread(L);
			if (!thread) {
				return;
			}

			if (milliseconds > 0) {
				uint64_t time = utils::get_milliseconds() + milliseconds;
				thread->set_resume_condition([time](lua_State* L, sol::variadic_results& results) { return utils::get_milliseconds() >= time; });
			}

			YieldThread(thread);
		});

		// Only stopping the thread ends this wait.
		thread["WaitForever"] = sol::yielding([this](sol::this_state L) {
			auto thread = GetThread(L);
			if (!thread) {
				return;
			}

			thread->set_resume_condition([](lua_State* L, sol::variadic_results& results) { return false; });
			YieldThread(thread);
		});

		thread["WaitForCallback"] = sol::yielding([this](sol::this_state L, sol::function callback) {
			auto thread = GetThread(L);
			if (!thread) {
				return;
			}

			thread->set_resume_condition([callback](lua_State* L, sol::variadic_results& results) {
				return callback.call<bool>();
			});

			YieldThread(thread);
		});

		// WaitForHitpointsAbove(object, hitpoints, deathTimer) (0x9ffe60): until the object has more hit
		// points than that, is gone, or its corpse fades away, or its death timer runs out (0x9ffb20).
		// The wait sets that timer, and SetDeathTimer sets it again; 0 waits for hit points alone, as a
		// player's death does. Behavior_Death gives a corpse 10 s this way before it fades.
		thread["WaitForHitpointsAbove"] = sol::yielding([this](sol::this_state L, sol::object objectValue, float value, sol::optional<float> deathTimer) {
			auto thread = GetThread(L);
			if (!thread) {
				return;
			}

			auto& objectManager = mGame.GetObjectManager();
			auto object = LuaGetObject(objectManager, objectValue);
			if (object) {
				LuaSetDeathTimer(*this, object->GetId(), mGame.GetTime(), deathTimer.value_or(0.f));
				thread->set_resume_condition([this, &objectManager, objectId = object->GetId(), value](lua_State* L, sol::variadic_results& results) {
					auto object = objectManager.Get(objectId);
					if (!object || LuaIsCorpseFading(*this, *object) || LuaDeathTimerRanOut(*this, objectId, mGame.GetTime())) {
						return true;
					}
					return object->GetHealth() > value;
				});
			}

			YieldThread(thread);
		});

		thread["WaitForXSeconds"] = sol::yielding([this](sol::this_state L, double seconds, sol::optional<sol::object> attributesSnapshotValue, sol::optional<bool> channeling) {
			auto thread = GetThread(L);
			if (!thread) {
				return;
			}

			if (seconds > 0) {
				auto ability = LuaGetAbility(L);
				if (ability && attributesSnapshotValue && attributesSnapshotValue->is<Game::AttributesPtr>()) {
					const auto descriptors = ability->GetDescriptors();
					const auto& attributes = attributesSnapshotValue->as<Game::AttributesPtr>();

					if (utils::enum_helper<Game::Descriptors>::test(descriptors, Game::Descriptors::IsBasic)) {
						seconds /= std::max(-0.9f, attributes->GetValue(Game::AttributeType::AttackSpeedScale)) + 1;
					}

					if (utils::enum_helper<Game::Descriptors>::test(descriptors, Game::Descriptors::IsChannel) && channeling.value_or(false)) {
						seconds *= 1.f - attributes->GetValue(Game::AttributeType::ChannelTimeDecrease);
						seconds = std::max(0.05, seconds);
					}
				}
			}

			if (seconds > 0) {
				uint64_t time = utils::get_milliseconds() + static_cast<uint64_t>(seconds * 1000);
				thread->set_resume_condition([time](lua_State* L, sol::variadic_results& results) { return utils::get_milliseconds() >= time; });
			}

			YieldThread(thread);
		});

		thread["WaitUntilTime"] = sol::yielding([this](sol::this_state L, double seconds, sol::optional<sol::object> attributesSnapshotValue, sol::optional<bool> channeling) {
			auto thread = GetThread(L);
			if (!thread) {
				return;
			}

			if (seconds > 0) {
				auto ability = LuaGetAbility(L);
				if (ability && attributesSnapshotValue && attributesSnapshotValue->is<Game::AttributesPtr>()) {
					const auto descriptors = ability->GetDescriptors();
					const auto& attributes = attributesSnapshotValue->as<Game::AttributesPtr>();

					if (utils::enum_helper<Game::Descriptors>::test(descriptors, Game::Descriptors::IsBasic)) {
						seconds /= std::max(-0.9f, attributes->GetValue(Game::AttributeType::AttackSpeedScale)) + 1;
					}

					if (utils::enum_helper<Game::Descriptors>::test(descriptors, Game::Descriptors::IsChannel) && channeling.value_or(false)) {
						seconds *= 1.f - attributes->GetValue(Game::AttributeType::ChannelTimeDecrease);
						seconds = std::max(0.05, seconds);
					}
				}
			}

			// A time since the thread started, not a delay: a cast's later waits name the moment of
			// their step (Swipe hits at 0.73 and lets go at 2.23). One already past waits one update.
			if (seconds > 0) {
				// Capped at a day: a larger number does not fit the cast below.
				uint64_t time = thread->started_ms() + static_cast<uint64_t>(std::min(seconds, 86400.0) * 1000);
				thread->set_resume_condition([time](lua_State* L, sol::variadic_results& results) { return utils::get_milliseconds() >= time; });
			}

			YieldThread(thread);
		});

		thread["WaitForProjectile"] = sol::yielding([this](sol::this_state L,
			sol::object projectileObjectValue,
			sol::table projectileParametersTable,
			sol::optional<sol::object> targetValue,
			sol::optional<sol::protected_function> callbackValue
		) {
			const auto CalculateExpectedGeoCollision = [=](const auto& locomotion, const auto& parameters) {
				locomotion->SetHasCollidedWithCreature(false);
				locomotion->SetHasCollided(false);
				locomotion->SetReflectedLastUpdate(1000);

				// *(undefined*)&object->locomotion->field_0x10 = 0;
				// *(undefined4*)&object->locomotion->field_0x14 = 0;

				auto something = parameters.mDirection * parameters.mRange;
				/*
				pLVar1 = object->locomotion;
				local_28.z = (pLVar1->projectile_parameters).range;
				local_28.x = local_28.z * (pLVar1->projectile_parameters).direction.x;
				local_28.y = (pLVar1->projectile_parameters).direction.y * local_28.z;
				local_28.z = (pLVar1->projectile_parameters).direction.z * local_28.z;
				bVar2 = FUN_00a33800(&local_1c, object, &local_28);
				*/
				// Ground collision needs the level's geometry, which the server cannot test yet. Shots end at their range.
			};

			const auto ProjectileFlagsOne = [=](const Game::ObjectPtr& projectile, const Game::ObjectPtr& target) {
				const auto& projectileLocomotion = projectile->GetLocomotionData();
				if (!projectileLocomotion) {
					return;
				}

				projectileLocomotion->SetHasCollidedWithCreature(false);
				projectileLocomotion->SetHasCollided(false);
				projectileLocomotion->SetReflectedLastUpdate(1000);

				uint32_t targetId;
				if (target) {
					targetId = target->GetId();
				} else {
					targetId = 0;
				}

				projectileLocomotion->SetTargetId(targetId);
				projectile->SetMovementType(Game::MovementType::HomingProjectile);

				auto& parameters = projectileLocomotion->GetProjectileParameters();
				if (parameters.mEccentricity > 0) {
					parameters.mJinkInfo = utils::random::get<uint8_t>(0, 0xFF) | std::clamp<uint8_t>(static_cast<uint8_t>(parameters.mEccentricity * 255.f), 0, 0xFF);
				}

				projectileLocomotion->SetInitialDirection(parameters.mDirection);
				if (target) {
					const auto& projectileCenter = projectile->GetCenterPoint();
					const auto& targetCenter = target->GetCenterPoint();

					auto delta = targetCenter - projectileCenter;
					auto deltaLength = glm::length(delta);

					projectile->SetLinearVelocity(glm::normalize(delta) * parameters.mSpeed);

					// What?
					float jinkValue = deltaLength * 0.75f;
					if (2.f < (deltaLength - jinkValue)) {
						jinkValue = deltaLength - 2.f;
					}

					parameters.mJinkInfo |= (static_cast<uint32_t>(jinkValue * 10.f) << 16);
				} else {
					auto newDirection = glm::normalize(glm::vec3(parameters.mDirection.x, parameters.mDirection.y, 0));
					parameters.mDirection = newDirection;

					projectile->SetLinearVelocity(newDirection * parameters.mSpeed);

					CalculateExpectedGeoCollision(projectileLocomotion, parameters);
					// *(undefined4*)&object->locomotion->field_0xd0 = 0x7f7fffff;
				}

				/*
				pLVar5 = object->locomotion;
				bVar4 = *(byte *)((int)&(pLVar5->projectile_parameters).jink_info + 2);
				uVar3 = *(undefined *)((int)&(pLVar5->projectile_parameters).jink_info + 1);
				*(undefined *)&pLVar5->field_0xc5 = *(undefined *)&(pLVar5->projectile_parameters).jink_info;
				*(undefined *)&pLVar5->field_0xc6 = uVar3;
				*(float *)&pLVar5->field_0xd0 = (float)(uint)bVar4 * 0.1;
				*/
			};

			auto thread = GetThread(L);
			if (!thread) {
				return;
			}

			auto& objectManager = mGame.GetObjectManager();
			auto projectile = LuaGetObject(objectManager, projectileObjectValue);
			if (projectile && projectile->HasLocomotionData()) {
				const auto& locomotion = projectile->GetLocomotionData();

				auto& parameters = locomotion->GetProjectileParameters();
				parameters = LuaGetProjectileParameters(projectileParametersTable);
				locomotion->BeginFlight(projectile->GetPosition());

				projectile->SetLinearVelocity(parameters.mDirection * parameters.mSpeed);
				projectile->SetAngularVelocity(parameters.mDirection * parameters.mSpinRate);

				auto dot = glm::dot(parameters.mDirection, parameters.mDirection);
				if (dot < 0) {
					parameters.mDirection = projectile->GetLocomotionData()->GetFacing();
					dot = glm::length(parameters.mDirection);
				}

				/* dunno what this does
				if (dot > 0) {
					piVar7 = (int*)FUN_009c1050();
					pvVar6 = (vec3*)(**(code**)(*piVar7 + 0x10))(&local_1c, &projectile->position);
					pqVar8 = FUN_007b69f0(&qStack16, pvVar1, pvVar6);
					(projectile->orientation).x = pqVar8->x;
					(projectile->orientation).y = pqVar8->y;
					(projectile->orientation).z = pqVar8->z;
					(projectile->orientation).w = pqVar8->w;
				}
				*/

				if (parameters.mProjectileFlags & 1) {
					Game::ObjectPtr target;
					if (targetValue.has_value()) {
						target = LuaGetObject(objectManager, *targetValue);
					}
					ProjectileFlagsOne(projectile, target);
				} else {
					CalculateExpectedGeoCollision(locomotion, parameters);
				}

				// Scripts take one result at a time: the creature hit or 0, whether the shot hit
				// the ground, where it is, and how much range it has left.
				thread->set_resume_condition([&objectManager, id = projectile->GetId(), position = projectile->GetPosition(), range = parameters.mRange](lua_State* L, sol::variadic_results& results) {
					const auto finish = [&](uint32_t hitId, bool hitGround, const glm::vec3& at, float remaining) {
						results.push_back({ L, sol::in_place, hitId });
						results.push_back({ L, sol::in_place, hitGround });
						results.push_back({ L, sol::in_place, at });
						results.push_back({ L, sol::in_place, std::max(remaining, 0.f) });
						return true;
					};

					const Game::ObjectPtr& object = objectManager.Get(id);
					if (!object) {
						return finish(0, false, position, 0);
					}

					// A rounding rest of the range is no range (kProjectileRangeTolerance): the shot ends
					// as a miss at its range end, and a hit or ground contact there reports 0 left, so a
					// piercing shot's script starts no flight with nothing to fly.
					const auto& locomotionData = object->GetLocomotionData();
					const float remaining = range > 0
						? Game::ProjectileRangeLeft(range, position, object->GetPosition())
						: range - glm::length(position - object->GetPosition());

					Game::SweepHit hit;
					if (locomotionData->TakeProjectileHit(hit)) {
						return finish(hit.id, false, hit.position, remaining);
					}

					if (locomotionData->HasCollided()) {
						// Only nGameObject.TriggerFalseCollision sets it: the shot stops where it is.
						object->SetLinearVelocity(glm::zero<glm::vec3>());
						return finish(0, true, object->GetPosition(), remaining);
					}

					if (remaining > 0) {
						return false;
					}

					object->SetLinearVelocity(glm::zero<glm::vec3>());
					return finish(0, false, object->GetPosition(), 0);
				});
			}

			YieldThread(thread);
		});

		thread["WaitForLobbedProjectile"] = sol::yielding([this](sol::this_state L,
			sol::object projectileObjectValue,
			glm::vec3 destination,
			float height,
			float flightTime,
			float speed,
			bool groundCollisionOnly,
			int32_t bounces,
			float restitution,
			bool stopBounceOnCreatures
		) {
			auto thread = GetThread(L);
			if (!thread) {
				return;
			}

			auto& objectManager = mGame.GetObjectManager();
			auto projectile = LuaGetObject(objectManager, projectileObjectValue);
			if (!projectile || !projectile->HasLocomotionData()) {
				return;
			}

			// A lob with no ground to cover lands straight away.
			auto arc = Game::LobArc::Build(projectile->GetPosition(), destination, height, flightTime, speed);
			if (arc) {
				arc->AddBounces(bounces, restitution);
				projectile->SetMovementType(Game::MovementType::Lobbed);
				projectile->SetLinearVelocity(arc->GetInitialVelocity());
				projectile->GetLocomotionData()->StartLob(*arc, mGame.GetTime(), groundCollisionOnly, stopBounceOnCreatures);
			}

			thread->set_resume_condition([&objectManager, id = projectile->GetId(), landing = arc ? arc->GetLanding() : destination](lua_State* L, sol::variadic_results& results) {
				const Game::ObjectPtr& object = objectManager.Get(id);
				if (object && !object->GetLocomotionData()->HasLobFinished()) {
					return false;
				}

				results.push_back({ L, sol::in_place, landing });
				return true;
			});

			YieldThread(thread);
		});
	}

	void Lua::RegisterGame() {
		auto gameMetatable = mState.create_table_with();

		// variables
		gameMetatable["Instance"] = &mGame;
		gameMetatable["Level"] = mGame.GetChainData().GetLevelIndex();

		// functions
		gameMetatable["GetPlayer"] = [this](sol::this_state L, uint8_t index) {
			return mGame.GetPlayerByIndex(index);
		};

		// The damage an object took in the last seconds, at most cap.
		gameMetatable["GetRecentDamage"] = [this](uint32_t victim, float cap, float seconds) {
			return mGame.GetRecentDamage(victim, cap, seconds);
		};

		// The nLocomotion queries on the level's navmesh (game/navigation.h, which says what each
		// gives without one). The agent's layer comes from its footprint radius; with no agent the
		// client asks layer 0 (0x9e8d50).
		const auto navAgent = [this](uint32_t agentId) -> std::pair<Game::ObjectPtr, uint32_t> {
			auto agent = agentId != 0 ? mGame.GetObjectManager().Get(agentId) : nullptr;
			const auto* mesh = mGame.GetNavMesh();
			const uint32_t layer = agent && mesh ? mesh->LayerForRadius(agent->GetFootprintRadius()) : 0;
			return { std::move(agent), layer };
		};
		// found, x, y, z: GetClosestPosition (agent) and GetClosestPositionFromPoint (agent 0, the
		// second to last layer, 0x9e8dc0).
		gameMetatable["NavClosestPosition"] = [this, navAgent](uint32_t agentId, float x, float y, float z) {
			const auto* mesh = mGame.GetNavMesh();
			const uint32_t layer = agentId == 0 ? (mesh ? mesh->LayerForPoint() : 0) : navAgent(agentId).second;
			const auto found = Game::ClosestPosition(mesh, layer, { x, y, z });
			const auto point = found.value_or(glm::vec3(x, y, z));
			return std::make_tuple(found.has_value(), point.x, point.y, point.z);
		};
		gameMetatable["NavIsPositionReachable"] = [this, navAgent](uint32_t agentId, float x, float y, float z) {
			const auto [agent, layer] = navAgent(agentId);
			return agent && Game::IsPositionReachable(mGame.GetNavMesh(), layer, agent->GetPosition(), { x, y, z });
		};
		gameMetatable["NavClosestReachablePosition"] = [this, navAgent](uint32_t agentId, float x, float y, float z) {
			const auto [agent, layer] = navAgent(agentId);
			const auto point = agent ? Game::ClosestReachablePosition(mGame.GetNavMesh(), layer, agent->GetPosition(), { x, y, z })
				: glm::vec3(x, y, z);
			return std::make_tuple(point.x, point.y, point.z);
		};
		gameMetatable["NavBallRollPosition"] = [this, navAgent](uint32_t agentId, float x, float y, float z) {
			const auto [agent, layer] = navAgent(agentId);
			const auto point = agent ? Game::BallRollPosition(mGame.GetNavMesh(), layer, agent->GetPosition(), { x, y, z })
				: glm::vec3(x, y, z);
			return std::make_tuple(point.x, point.y, point.z);
		};
		gameMetatable["NavDistanceToObstacle"] = [this, navAgent](uint32_t agentId, float x, float y, float z) {
			const auto [agent, layer] = navAgent(agentId);
			return agent ? Game::DistanceToObstacle(mGame.GetNavMesh(), layer, agent->GetPosition(), { x, y, z }) : 0.f;
		};
		gameMetatable["NavWalkingDistance"] = [this, navAgent](uint32_t agentId, float x, float y, float z) {
			const auto [agent, layer] = navAgent(agentId);
			return agent ? Game::WalkingDistance(mGame.GetNavMesh(), layer, agent->GetPosition(), { x, y, z }) : 0.f;
		};

		gameMetatable["Notify"] = [this](sol::this_state L, sol::table serverEventTable) {
			mGame.SendServerEvent(LuaReadNotify(serverEventTable));
		};

		// meta
		gameMetatable[sol::meta_function::new_index] = [](lua_State* L) { return luaL_error(L, "You may not edit the Game table."); };
		gameMetatable[sol::meta_function::index] = gameMetatable;

		mState.create_named_table("Game")[sol::metatable_key] = gameMetatable;
	}

	void Lua::RegisterObjectManager() {
		auto objectManager = mState.create_named_table("nObjectManager");
		objectManager["GetObject"] = &LuaFunction::nObjectManager_GetObject;
		objectManager["GetObjectsOfOwner"] = [this](sol::this_state L, uint32_t ownerId) {
			auto ids = sol::state_view(L).create_table();
			for (const auto& object : mGame.GetObjectManager().GetObjectsOfOwner(ownerId)) {
				ids.add(object->GetId());
			}
			return ids;
		};
		// 0xa10060 (a type, or a table of types): the ids of every object whose noun is of one of the types,
		// 516 at most (the client's buffer, 0xa10187). The enemy affix scripts go through every creature with
		// it, the Scaldron boss through the level's markers of a type.
		objectManager["GetObjectsOfType"] = [this](sol::this_state L, sol::object typeValue) {
			std::vector<uint32_t> types;
			if (typeValue.is<sol::table>()) {
				for (const auto& [_, value] : typeValue.as<sol::table>()) {
					if (value.is<uint32_t>()) {
						types.push_back(value.as<uint32_t>());
					}
				}
			} else if (typeValue.is<uint32_t>()) {
				types.push_back(typeValue.as<uint32_t>());
			}
			auto ids = sol::state_view(L).create_table();
			for (const auto& object : mGame.GetObjectManager().GetObjectsOfType(types)) {
				ids.add(object->GetId());
			}
			return ids;
		};
		objectManager["CreateObject"] = &LuaFunction::nObjectManager_CreateObject;

		objectManager["GetTrigger"] = &LuaFunction::nObjectManager_GetTrigger;
		objectManager["AttachTriggerVolume"] = &LuaFunction::nObjectManager_AttachTriggerVolume;
		objectManager["CreateTriggerVolume"] = &LuaFunction::nObjectManager_CreateTriggerVolume;
		objectManager["CreateTriggerVolumeBox"] = &LuaFunction::nObjectManager_CreateTriggerVolumeBox;
		objectManager["DestroyTriggerVolume"] = &LuaFunction::nObjectManager_DestroyTriggerVolume;

		objectManager["GetObjectsInRadius"] = &LuaFunction::nObjectManager_GetObjectsInRadius;
		objectManager["GetObjectsAlongLine"] = &LuaFunction::nObjectManager_GetObjectsAlongLine;
		objectManager["CreateCreature"] = &LuaFunction::nObjectManager_CreateCreature;
		objectManager["GetObjectsInRadius_SortedByDistance"] = &LuaFunction::nObjectManager_GetObjectsInRadius_SortedByDistance;
	}

	void Lua::RegisterLocomotion() {
		auto locomotion = mState.create_named_table("Locomotion");

		// event functions
		locomotion["On"] = &LuaFunction::Locomotion::On;

		// object functions (object as arg0)
		locomotion["TeleportAndFace"] = &LuaFunction::Locomotion::TeleportAndFace;
		locomotion["TeleportObject"] = &LuaFunction::Locomotion::TeleportObject;
		locomotion["JumpInDirection"] = &LuaFunction::Locomotion::JumpInDirection;
		locomotion["SlideToPoint"] = &LuaFunction::Locomotion::SlideToPoint;
		locomotion["MoveToPointExact"] = &LuaFunction::Locomotion::MoveToPointExact;
		locomotion["MoveToCircleEdge"] = &LuaFunction::Locomotion::MoveToCircleEdge;
		locomotion["MoveToPointWithinRange"] = sol::yielding(&LuaFunction::Locomotion::MoveToPointWithinRange);
		locomotion["MoveToObject"] = &LuaFunction::Locomotion::MoveToObject;
		locomotion["MoveTowardPoint"] = sol::yielding(&LuaFunction::Locomotion::MoveTowardPoint);
		locomotion["MoveTowardObject"] = sol::yielding(&LuaFunction::Locomotion::MoveTowardObject);
		locomotion["FollowAsPet"] = &LuaFunction::Locomotion::FollowAsPet;

		locomotion["ApplyExternalVelocity"] = &LuaFunction::Locomotion::ApplyExternalVelocity;
		locomotion["ClearExternalVelocity"] = &LuaFunction::Locomotion::ClearExternalVelocity;
		locomotion["ClearTargetObject"] = &LuaFunction::Locomotion::ClearTargetObject;

		locomotion["FaceObjectDuringMove"] = &LuaFunction::Locomotion::FaceObjectDuringMove;
		locomotion["TurnToFace"] = &LuaFunction::Locomotion::TurnToFace;
		locomotion["TurnToFaceTargetObject"] = &LuaFunction::Locomotion::TurnToFaceTargetObject;
		locomotion["MoveToPointWhileFacingTarget"] = &LuaFunction::Locomotion::MoveToPointWhileFacingTarget;

		locomotion["Stop"] = &LuaFunction::Locomotion::Stop;

		// position functions (vec3 as arg0)

		locomotion["GetTargetPosition"] = &LuaFunction::Locomotion::GetTargetPosition;
		locomotion["SetTargetPosition"] = &LuaFunction::Locomotion::SetTargetPosition;
	}

	// The game scripts' nEvent, as the client registers it (0xa11670). Notify (0xa11560) sends its table
	// as one ServerEvent to every player; NotifyPlayer (0xa115d0) to one (the client sets clientIgnoreFlags
	// to every other player's bit, ~(1 << round(arg 2)); here it goes to that player's client alone).
	// Neither takes an effect slot: one-shot effects such as Zeta Beam's beam and hit sparks, a melee
	// hit, a projectile's muzzle and impact. NotifyObjects and NotifyOptionalInteractibleEvent are not
	// bound yet.
	void Lua::RegisterEvent() {
		sol::table event = mState["nEvent"].get_or_create<sol::table>();
		event["Notify"] = [this](sol::table serverEventTable) {
			mGame.SendServerEvent(LuaReadNotify(serverEventTable));
		};
		event["NotifyPlayer"] = [this](sol::table serverEventTable, sol::object playerValue) {
			Game::PlayerPtr player;
			if (playerValue.get_type() == sol::type::number) {
				const auto index = std::lround(playerValue.as<double>());
				if (index >= 0 && index <= 0xFF) {
					player = mGame.GetPlayerByIndex(static_cast<uint8_t>(index));
				}
			} else {
				player = LuaGetPlayer(mGame, playerValue);
			}
			if (player) {
				mGame.SendServerEvent(player, LuaReadNotify(serverEventTable));
			}
		};
	}

	void Lua::RegisterPlayer() {
		auto player = mState.new_usertype<Player>("Player", sol::no_constructor);
		player["GetCharacter"] = &Player::GetCharacterObject;
		player["GetDeployedCharacter"] = &Player::GetDeployedCharacterObject;

		player["Notify"] = [this](sol::this_state L, sol::object playerValue, sol::table serverEventTable) {
			auto player = LuaGetPlayer(mGame, playerValue);
			if (player) {
				mGame.SendServerEvent(player, LuaReadNotify(serverEventTable));
			}
		};

		// A player id is the player's slot, 0 to 3: scripts walk GetPlayerIds() from 0 to its length - 1.
		constexpr uint8_t playerSlots = 4;
		const auto players = [this] {
			std::vector<PlayerPtr> found;
			for (uint8_t slot = 0; slot < playerSlots; ++slot) {
				if (auto player = mGame.GetPlayerByIndex(slot)) {
					found.push_back(std::move(player));
				}
			}
			return found;
		};

		auto nPlayer = mState["nPlayer"].get_or_create<sol::table>();
		nPlayer["GetPlayerIds"] = [players](sol::this_state L) {
			auto ids = sol::state_view(L).create_table();
			for (const auto& player : players()) {
				ids.add(player->GetId());
			}
			return ids;
		};
		nPlayer["GetTotalNumberOfPlayers"] = [players]() {
			return static_cast<uint32_t>(players().size());
		};
		// Like the client: an object no player controls gives player 0.
		nPlayer["GetPlayerIdForObject"] = [this](uint32_t id) -> uint32_t {
			const auto object = mGame.GetObjectManager().Get(id);
			return object && object->IsPlayerControlled() ? object->GetPlayerIndex() : 0;
		};
		nPlayer["GetPlayerControlledObjectID"] = [this](uint32_t playerId) -> uint32_t {
			const auto player = playerId < playerSlots ? mGame.GetPlayerByIndex(static_cast<uint8_t>(playerId)) : nullptr;
			const auto object = player ? player->GetDeployedCharacterObject() : nullptr;
			return object ? object->GetId() : 0;
		};
		nPlayer["GetPlayerControlledObjects"] = [players](sol::this_state L) {
			auto ids = sol::state_view(L).create_table();
			for (const auto& player : players()) {
				if (const auto object = player->GetDeployedCharacterObject()) {
					ids.add(object->GetId());
				}
			}
			return ids;
		};
		// The deployed hero's place in the squad, from 0.
		nPlayer["GetCurrentDeckIndex"] = [this](uint32_t playerId) -> uint32_t {
			const auto player = playerId < playerSlots ? mGame.GetPlayerByIndex(static_cast<uint8_t>(playerId)) : nullptr;
			return player ? player->GetCurrentDeckIndex() : 0;
		};
		// Each squad hero's passive modifier in squad order, 0 for an empty place (Soul Link starts the
		// other heroes' passives on the caster, skipping its own place).
		nPlayer["GetSquadPassiveGUIDs"] = [this](sol::this_state L, uint32_t playerId) {
			auto guids = sol::state_view(L).create_table();
			const auto player = playerId < playerSlots ? mGame.GetPlayerByIndex(static_cast<uint8_t>(playerId)) : nullptr;
			for (uint8_t index = 0; player && index < 3; ++index) {
				const auto playerClass = player->GetCreatureClass(index);
				guids.add(playerClass ? playerClass->GetPassiveModifier() : 0u);
			}
			return guids;
		};

		// The client sets the player's mLockCamera flag (Darkspore.exe 0xa05020, 0xa05070).
		const auto lockCamera = [this](uint32_t playerId, bool locked) {
			if (const auto player = playerId < playerSlots ? mGame.GetPlayerByIndex(static_cast<uint8_t>(playerId)) : nullptr) {
				player->SetCameraLocked(locked);
			}
		};
		nPlayer["LockCamera"] = [lockCamera](uint32_t playerId) { lockCamera(playerId, true); };
		nPlayer["UnlockCamera"] = [lockCamera](uint32_t playerId) { lockCamera(playerId, false); };

		// 0xa05280 and 0xa05310 (player, place in the squad from 0): the hero's health and its most, as whole
		// numbers. The deployed hero's are its object's (0x9c2470, 0x9c24c0), another's those kept with the
		// squad; 0 past the third place. The Lightspeed Tempest passive's tooltip reads them.
		const auto deckHealth = [this](uint32_t playerId, uint32_t deckIndex, bool most) -> int32_t {
			const auto player = playerId < playerSlots ? mGame.GetPlayerByIndex(static_cast<uint8_t>(playerId)) : nullptr;
			if (!player || deckIndex > 2) {
				return 0;
			}
			if (deckIndex == player->GetCurrentDeckIndex()) {
				if (const auto object = player->GetDeployedCharacterObject()) {
					return static_cast<int32_t>(most ? object->GetMaxHealth() : object->GetHealth());
				}
			}
			const auto& character = player->GetCharacter(deckIndex);
			return static_cast<int32_t>(most ? character.GetMaxHealth() : character.GetHealth());
		};
		// An argument that is missing or no number counts as 0, as the client's number read gives.
		// A missing argument or one that is no number counts as 0, as the client's number read gives.
		static const auto number = [](const sol::variadic_args& arguments, int index) {
			return static_cast<int>(arguments.size()) > index && arguments[index].is<uint32_t>() ? arguments[index].as<uint32_t>() : 0u;
		};
		nPlayer["GetHealthOfCreatureAtDeckIndex"] = [deckHealth](sol::variadic_args arguments) {
			return deckHealth(number(arguments, 0), number(arguments, 1), false);
		};
		nPlayer["GetMaxHealthOfCreatureAtDeckIndex"] = [deckHealth](sol::variadic_args arguments) {
			return deckHealth(number(arguments, 0), number(arguments, 1), true);
		};
		// 0xa050c0: the player's count of squad places open (cPlayer +0x1378, the client's mLockedDeckIndexMin)
		// goes up by one while it is 1 or less. The tutorial's second-hero script calls it for every player.
		nPlayer["UnlockSecondCreature"] = [this](sol::variadic_args arguments) {
			const uint32_t playerId = arguments.size() > 0 && arguments[0].is<uint32_t>() ? arguments[0].as<uint32_t>() : 0xFFu;
			if (const auto player = playerId < playerSlots ? mGame.GetPlayerByIndex(static_cast<uint8_t>(playerId)) : nullptr) {
				player->UnlockSecondCreature();
			}
		};

		// Overdrive starts by itself once the bar is full, so charged is active.
		nPlayer["IsOverdriveActive"] = [this](uint32_t playerId) {
			const auto player = playerId < playerSlots ? mGame.GetPlayerByIndex(static_cast<uint8_t>(playerId)) : nullptr;
			return player != nullptr && player->IsOverdriveCharged();
		};
	}

	void Lua::RegisterAttributes() {
		auto attributes = mState.new_usertype<Game::Attributes>("Attributes", sol::no_constructor);
		attributes["GetValue"] = sol::resolve<float(uint8_t) const>(&Game::Attributes::GetValue);
		attributes["SetValue"] = sol::resolve<void(uint8_t, float)>(&Game::Attributes::SetValue);

		attributes["GetOwnerObject"] = &Game::Attributes::GetOwnerObject;
	}

	void Lua::RegisterObject() {
		auto object = mState.new_usertype<Object>("Object", sol::no_constructor);
		object["IsValid"] = &LuaFunction::Object::IsValid;

		object["GetId"] = &Object::GetId;
		object["MirrorBaseAttributes"] = &Object::MirrorBaseAttributes;
		object["GetName"] = &LuaFunction::Object::GetName;
		object["GetPrivateTable"] = &LuaFunction::Object::GetPrivateTable;

		object["GetPosition"] = &Object::GetPosition;
		object["SetPosition"] = &Object::SetPosition;

		object["GetOrientation"] = &Object::GetOrientation;
		object["SetOrientation"] = &Object::SetOrientation;

		object["GetExtent"] = &Object::GetExtent;
		object["SetExtent"] = &Object::SetExtent;

		object["GetType"] = &Object::GetType;
		object["GetNpcType"] = &Object::GetNpcType;

		object["GetFacing"] = &LuaFunction::Object::GetFacing;
		object["GetObjectAngleDeg"] = &LuaFunction::Object::GetObjectAngleDeg;
		object["GetFootprintRadius"] = &Object::GetFootprintRadius;
		object["GetCreatureType"] = &Object::GetCreatureType;
		object["GetRightDirection"] = &LuaFunction::Object::GetRightDirection;
		object["GetCenterPoint"] = &Object::GetCenterPoint;

		object["SetTickOverride"] = sol::resolve<void(sol::protected_function)>(&Object::SetTickOverride);

		object["Move"] = &LuaFunction::Object::Move;

		object["GetHealth"] = &Object::GetHealth;
		object["GetMaxHealth"] = &Object::GetMaxHealth;
		object["SetHealth"] = &Object::SetHealth;
		object["Kill"] = &Object::Kill;

		object["GetMana"] = &Object::GetMana;
		object["GetMaxMana"] = &Object::GetMaxMana;
		object["SetMana"] = &Object::SetMana;

		object["GetOwnerObject"] = &Object::GetOwnerObject;
		object["IsCreature"] = &Object::IsCreature;
		object["SetOwnerObject"] = &Object::SetOwnerObject;
		object["SetSpawnModifier"] = &Object::SetSpawnModifier;
		object["SetBodyCollidable"] = &Object::SetBodyCollidable;

		object["PlayAnimationSequence"] = [this](sol::this_state L, sol::object objectValue, sol::table sequenceTable) {
			auto ability = LuaGetAbility(L);
			if (!ability) {
				LogError(L, "Object.PlayAnimationSequence", "You may not call this function outside of an ability");
				return;
			}

			auto object = LuaGetObject(mGame.GetObjectManager(), objectValue);
			if (object) {

			}
		};

		object["SetAnimationState"] = &LuaFunction::Object::SetAnimationState;
		object["GetDanceEmoteAnimationState"] = &LuaFunction::Object::GetDanceEmoteAnimationState;
		object["PlayCastAnimation"] = &LuaFunction::Object::PlayCastAnimation;
		object["ResetAnimationState"] = &LuaFunction::Object::ResetAnimationState;
		object["SetAnimationStateToDeath"] = &LuaFunction::Object::SetAnimationStateToDeath;
		object["SetAnimationStateToAggro"] = &LuaFunction::Object::SetAnimationStateToAggro;
		object["SetAnimationStateToEnterPassiveIdle"] = &LuaFunction::Object::SetAnimationStateToEnterPassiveIdle;
		object["SetAnimationStateToPreAggroIdle"] = &LuaFunction::Object::SetAnimationStateToPreAggroIdle;
		object["SetGraphicsState"] = &LuaFunction::Object::SetGraphicsState;

		object["GetAttributeSnapshot"] = &LuaFunction::Object::GetAttributeSnapshot;
		object["SetAttributeSnapshot"] = &LuaFunction::Object::SetAttributeSnapshot;

		object["GetAttributeValue"] = sol::resolve<float(uint8_t) const>(&Object::GetAttributeValue);
		object["SetAttributeValue"] = sol::resolve<void(uint8_t, float)>(&Object::SetAttributeValue);

		object["GetPrimaryAttributeValue"] = &Object::GetPrimaryAttributeValue;
		object["GetWeaponDamage"] = &LuaFunction::Object::GetWeaponDamage;

		object["GetMarkerId"] = &Object::GetMarkerId;
		object["SetMarkerId"] = &Object::SetMarkerId;

		object["GetScale"] = &Object::GetScale;
		object["SetScale"] = &Object::SetScale;

		object["GetTeam"] = &Object::GetTeam;
		object["SetTeam"] = &Object::SetTeam;

		object["IsPlayerControlled"] = &Object::IsPlayerControlled;
		object["GetPlayerIndex"] = &Object::GetPlayerIndex;

		object["IsVisible"] = &Object::IsVisible;
		object["SetVisible"] = &Object::SetVisible;
		object["GetModifiedMovementSpeed"] = &Object::GetModifiedMovementSpeed;
		object["GetCurrentSpeed"] = &Object::GetCurrentSpeed;
		object["GetBodyRadius"] = &Object::GetBodyRadius;
		// nGameObject.GetLinearVelocity (HERO_VELOCITY): a player's hero's walk velocity, zero for anything else.
		// INFERRED: that the native call gave the mover's walk velocity in m/s (heading times speed, 0 in a
		// jump). The native server would give NPCs one too, as it walks them; here they keep 0, so a hero's
		// leadTarget shot at a walking mob does not lead (as before).
		object["GetWalkVelocity"] = [](const Object& self) {
			if (!Config::GetBool(ConfigKey::CONFIG_HERO_VELOCITY) || !self.IsPlayerControlled() || !self.HasLocomotionData()) {
				return glm::vec3(0.f);
			}
			return self.GetLocomotionData()->GetWalkVelocity();
		};
		object["GetWalkDistanceLeft"] = [](const Object& self) {
			return self.HasLocomotionData() ? self.GetLocomotionData()->GetWalkDistanceLeft() : 0.f;
		};
		object["IsJumping"] = [](const Object& self) {
			return self.HasLocomotionData() && self.GetLocomotionData()->IsJumping();
		};

		object["IsMarkedForDeletion"] = &Object::IsMarkedForDeletion;
		// The client's name for it (0xa02930, obj+0x5d), as nGameObject.IsMarkedForDelete.
		object["IsMarkedForDelete"] = &Object::IsMarkedForDeletion;
		// nGameObject.MarkCantDropLoot(id) reaches this through nGameObject's by-name lookup.
		object["MarkCantDropLoot"] = &Object::MarkCantDropLoot;
		object["CanDropLoot"] = &Object::CanDropLoot;
		// By nGameObject's by-name lookup: SetGravityForce(id, x, y, z), TriggerFalseCollision(id).
		object["SetGravityForce"] = &Object::SetGravityForce;
		object["GetGravityForce"] = &Object::GetGravityForce;
		object["TriggerFalseCollision"] = &Object::TriggerFalseCollision;
		object["ForceClientUpdate"] = &Object::ForceClientUpdate;
		object["SetOverlayAnimationState"] = &Object::SetOverlayAnimationState;
		object["GetAssetIdText"] = &Object::GetAssetIdText;
		object["IsVaporized"] = &Object::IsVaporized;
		object["SetOverrideMoveAnimationState"] = &Object::SetOverrideMoveAnimationState;
		object["GetOverrideMoveAnimationState"] = &Object::GetOverrideMoveAnimationState;
		// nGameObject.MarkNotWorthXP(id), by the same lookup.
		object["MarkNotWorthXP"] = &Object::MarkNotWorthXP;
		object["IsWorthXP"] = &Object::IsWorthXP;
		object["MarkForDeletion"] = &Object::MarkForDeletion;

		object["GetHitDescriptors"] = &LuaFunction::Object::GetHitDescriptors;
		object["GetHitDirection"] = &LuaFunction::Object::GetHitDirection;
		object["IsCorpseFadingAway"] = &LuaFunction::Object::IsCorpseFadingAway;
		object["SetCorpseFadingAway"] = &LuaFunction::Object::SetCorpseFadingAway;
		object["SetDeathTimer"] = &LuaFunction::Object::SetDeathTimer;
		object["GetNPCRank"] = &LuaFunction::Object::GetNPCRank;
		object["GetPositionWithinRange"] = &LuaFunction::Object::GetPositionWithinRange;

		object["IsCombatant"] = &LuaFunction::Object::IsCombatant;

		object["RestartCooldown"] = &LuaFunction::Object::RestartCooldown;
		object["ShiftCooldown"] = &LuaFunction::Object::ShiftCooldown;
		object["ClearCooldown"] = &LuaFunction::Object::ClearCooldown;
		object["PayForCast"] = &LuaFunction::Object::PayForCast;
		object["GetAbilityAttributeValue"] = &LuaFunction::Object::GetAbilityAttributeValue;
		object["ScaleCooldown"] = &LuaFunction::Object::ScaleCooldown;

		object["TakeDamage"] = &LuaFunction::Object::TakeDamage;
		object["Heal"] = &LuaFunction::Object::Heal;
		
		object["RequestAbility"] = [this](sol::this_state L, sol::object objectValue, sol::object attackerValue, uint32_t abilityId, int32_t rank) {
			// darkspore original = object.request_ability(ability, object, target, position, ...)
			const auto& ability = GetAbility(abilityId);
			if (!ability) {
				return;
			}

			const auto& objectManager = mGame.GetObjectManager();

			auto object = LuaGetObject(objectManager, objectValue);
			if (!object) {
				return;
			}
		};

		object["RequestModifier"] = [this](sol::this_state L, sol::object objectValue, sol::object attackerValue, uint32_t abilityId, int32_t rank) {
			//
		};

		object["AddEffect"] = &LuaFunction::Object::AddEffect;
		object["RemoveEffect"] = &LuaFunction::Object::RemoveEffect;
		object["RemoveEffectIndex"] = &LuaFunction::Object::RemoveEffectIndex;

		object["UseAbility"] = &LuaFunction::Object::UseAbility;
		object["DropLoot"] = &LuaFunction::Object::DropLoot;

		object["GetSharedAbilityOffset"] = &LuaFunction::Object::GetSharedAbilityOffset;

		// Interactable data
		object["HasInteractableUsesLeft"] = &Object::HasInteractableUsesLeft;
		object["IncrementNumTimesUsed"] = &LuaFunction::Object::IncrementNumTimesUsed;

		// Agent blackboard
		object["GetTargetId"] = &Object::GetTargetId;
		object["SetTargetId"] = &Object::SetTargetId;
		// The client's names: SetTargetID sets the blackboard target (0xa023d0 -> 0x9e3dc0, +0x550),
		// SetIsTargetable its targetable flag (0xa03350 -> 0x9e3b10, +0x578). The Invincitron's drone
		// is made untargetable this way.
		object["SetTargetID"] = &Object::SetTargetId;
		object["SetIsTargetable"] = &Object::SetTargetable;

		object["IsStealthed"] = &LuaFunction::Object::IsStealthed;
		object["GetStealthType"] = &Object::GetStealthType;
		object["SetStealthType"] = &Object::SetStealthType;

		object["IsInCombat"] = &Object::IsInCombat;
		object["SetInCombat"] = &Object::SetInCombat;

		object["IsTargetable"] = &Object::IsTargetable;
		object["SetTargetable"] = &Object::SetTargetable;

		// Markers
		object["GetTeleporterDestination"] = &LuaFunction::Object::GetTeleporterDestination;
	}

	void Lua::RegisterAbility() {
		auto ability = mState.create_named_table("Ability");
		ability["Register"] = [this](sol::this_state L, sol::table ability) {
			// TODO: validate ability
			if (ability == sol::nil) {
				LogError(L, "Ability.Register", "ability is nil");
				return;
			}

			const auto& nameOption = ability["name"].get<sol::optional<std::string>>();
			if (!nameOption) {
				LogError(L, "Ability.Register", "ability has no name");
				return;
			}
			
			const auto& name = nameOption.value();
			if (auto [it, inserted] = mAbilities.try_emplace(utils::hash_id(name)); inserted) {
				ability["id"] = it->first;
				it->second = std::make_shared<Ability>(*this, std::move(ability), name, it->first);
			} else {
				LogError(L, "Ability.Register", "trying to register " + name + " when it already exists");
			}
		};

		ability["TargetInRangeAtStart"] = [this](sol::this_state L) -> bool {
			auto ability = LuaGetAbility(L);
			if (!ability) {
				LogError(L, "Ability.TargetInRangeAtStart", "You may not call this function outside of an ability");
				return false;
			}
			return true;
		};
	}

	void Lua::RegisterObjective() {
		auto objective = mState.create_named_table("Objective");
		objective["Register"] = [this](sol::this_state L, sol::table objective) {
			return LogError(L, "Objective.Register", "this function has not been implemented yet");
		};

		/*
		local_a8 = "RegisterObjective";
		local_a4 = &LAB_00a0c340;
		local_a0 = "SetObjectiveIntData";
		local_9c = &LAB_00a009a0;
		local_98 = "SetObjectiveIntDataFromSPID";
		local_94 = &LAB_00a00a90;
		local_90 = "GetObjectiveIntData";
		local_8c = FUN_00a00bc0;
		local_88 = "SetObjectiveFloatData";
		local_84 = FUN_00a00c60;
		local_80 = "SetObjectiveFloatDataFromSPID";
		local_7c = FUN_00a00d40;
		local_78 = "GetObjectiveFloatData";
		local_74 = FUN_00a00e60;
		local_70 = "SetObjectiveGUIDData";
		local_6c = FUN_00a00f10;
		local_68 = "SetObjectiveGUIDDataFromSPID";
		local_64 = &LAB_00a01020;
		local_60 = "GetObjectiveGUIDData";
		local_5c = FUN_00a01170;
		*/

		/*
		local_58 = "CreateObjectiveEvent";
		local_54 = FUN_00a01220;
		local_50 = "SendObjectiveEvent";
		local_4c = FUN_00a01280;
		local_48 = "DestroyObjectiveEvent";
		local_44 = FUN_00a012f0;
		local_40 = "SetObjectiveEventIntData";
		local_3c = FUN_00a01360;
		local_38 = "GetObjectiveEventIntData";
		local_34 = FUN_00a01440;
		local_30 = "SetObjectiveEventFloatData";
		local_2c = FUN_00a01520;
		local_28 = "GetObjectiveEventFloatData";
		local_24 = FUN_00a015e0;
		local_20 = "SetObjectiveEventGUIDData";
		local_1c = FUN_00a016b0;
		local_18 = "GetObjectiveEventGUIDData";
		local_14 = FUN_00a017b0;
		local_8 = "GetRegisteredDestructibles";
		local_4 = &LAB_00a01890;
		*/
	}

	void Lua::RegisterTriggerVolume() {
		auto triggerVolume = mState.new_usertype<TriggerVolume>("TriggerVolume", sol::no_constructor, sol::base_classes, sol::bases<Object>());

		triggerVolume["Attach"] = [this](sol::this_state L, sol::object triggerValue, sol::object objectValue) {
			const auto& objectManager = mGame.GetObjectManager();

			auto trigger = LuaGetTrigger(objectManager, triggerValue);
			auto object = LuaGetObject(objectManager, objectValue);
			if (trigger && object) {
				trigger->Attach(object);
			}
		};

		triggerVolume["Detach"] = [this](sol::this_state L, sol::object triggerValue, sol::object objectValue) {
			const auto& objectManager = mGame.GetObjectManager();

			auto trigger = LuaGetTrigger(objectManager, triggerValue);
			auto object = LuaGetObject(objectManager, objectValue);
			if (trigger && object) {
				trigger->Detach(object);
			}
		};

		triggerVolume["SetOnEnterCallback"] = &TriggerVolume::SetOnEnterCallback;
		triggerVolume["SetOnExitCallback"] = &TriggerVolume::SetOnExitCallback;
		triggerVolume["SetOnStayCallback"] = &TriggerVolume::SetOnStayCallback;
	}
}
