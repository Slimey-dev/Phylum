
// Include
#include "modifiercheck.h"

#include "actionevents.h"
#include "bindingdestructors.h"
#include "captainaffixes.h"
#include "damageevents.h"
#include "facing.h"
#include "finitevector.h"
#include "gambitrunner.h"
#include "hitdescriptors.h"
#include "conditionregistry.h"
#include "config.h"
#include "director.h"
#include "hordeencounter.h"
#include "instance.h"
#include "level.h"
#include "levelencounters.h"
#include "levelexit.h"
#include "levelobjectives.h"
#include "lua.h"
#include "objectivepackets.h"
#include "modifiersystem.h"
#include "noun.h"
#include "object.h"
#include "objectmanager.h"
#include "player.h"
#include "locomotion.h"
#include "navmesh.h"
#include "passivemodifiers.h"
#include "pursuit.h"
#include "scripttriggervolumes.h"

#include "raknet/client.h"
#include "raknet/server.h"
#include "sporenet/room.h"
#include "sporenet/user.h"

#include "utils/casepath.h"
#include "utils/functions.h"

#include <pugixml.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <format>
#include <fstream>
#include <functional>
#include <iostream>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <pugixml.hpp>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace {
	// Requests run in a thread, as they do when an ability asks for a modifier.
	constexpr const char* helpers = R"lua(
		function ModifierCheckRequest(agent, initiator, guid, rank, result)
			nThread.Create(initiator, function()
				result.id = nModifier.RequestModifier(agent, initiator, guid, nil, rank)
			end)
		end

		-- A modifier for the checks: its deactivate does what real ones do.
		ModifierCheckHelper = { objects = {}, stops = 0 }
		nModifier.RegisterModifier("ModifierCheckHelper", {
			activationType = nActivationType.Unique,
			deactivate = function()
				local helper = ModifierCheckHelper
				helper.stops = helper.stops + 1
				for _, id in ipairs(helper.objects) do
					nGameObject.MarkForDelete(id)
				end
				helper.objects = {}
				if helper.requestAgain and helper.stops < 5 then
					nModifier.RequestModifier(helper.requestAgain, helper.requestAgain, nUtil.SPID("ModifierCheckHelper"))
				end
			end
		})

		-- Runs after the helper's deactivate has marked its object, and looks back at the first object.
		nModifier.RegisterModifier("ModifierCheckWitness", {
			activationType = nActivationType.Unique,
			deactivate = function()
				ModifierCheckHelper.sawFirst = nObjectManager.IsValidObject(ModifierCheckHelper.first)
			end
		})

		function ModifierCheckWitnessGuid()
			return nUtil.SPID("ModifierCheckWitness")
		end

		-- A script asking a mob to cast, as a summon or a charge's hit does.
		function ModifierCheckRequestAbility(name, agent, target)
			nAbility.RequestAbility(nUtil.SPID(name), agent, target, 0, 0, 0)
		end

		-- What BeingRepairedModifier's last stack does to a dead robot: a heal that raises it, then its
		-- get-up (modifier_beingrepaired).
		function ModifierCheckRepairRevive(id)
			nGameObject.HealDamage(false, id, 500, 0, 0, false, true)
			nAbility.RequestAbility(nUtil.SPID("RepairResurrected"), id, kObjIDNone, 0, 0, 0)
		end

		-- Reads a property of its own request, as modifier_pushpullboss does.
		nModifier.RegisterModifier("ModifierCheckProperty", {
			CanUseModifier = function()
				ModifierCheckHelper.sawProperty = nModifier.GetFloatProperty(nil, 0)
				return true
			end
		})

		function ModifierCheckPropertyRequest(agent, result)
			nThread.Create(agent, function()
				local caller = { instanceId = 0 }
				CastContext.Set(caller)
				nModifier.RequestModifier(agent, agent, nUtil.SPID("ModifierCheckProperty"), nil, 1, 7)
				result.restored = CastContext.Get() == caller
			end)
		end

		-- Not in a thread, where coroutine.running gives nil.
		function ModifierCheckPropertyRequestOnMain(agent)
			nModifier.RequestModifier(agent, agent, nUtil.SPID("ModifierCheckProperty"), nil, 1, 8)
		end

		-- Abilities for the checks, set up the way scripts with no template do it.
		ModifierCheckCast = { casts = 0, stopped = 0 }
		local waits = {}
		nAbility.RegisterAbility("ModifierCheckWaits", waits)
		waits[nAbilityFns.Tick] = function()
			ModifierCheckCast.casts = ModifierCheckCast.casts + 1
			nThread.WaitForXSeconds(0.05)
		end

		local fails = {}
		nAbility.RegisterAbility("ModifierCheckFails", fails)
		fails[nAbilityFns.Tick] = function()
			error("this ability fails on purpose")
		end
		fails[nAbilityFns.Deactivate] = function()
			ModifierCheckCast.stopped = nAbility.GetAgentID()
		end

		-- A cast that stealths its own caster, as ShadowRavagerSupport does before its first wait.
		local stealthCast = {}
		nAbility.RegisterAbility("ModifierCheckStealthCast", stealthCast)
		stealthCast[nAbilityFns.Tick] = function()
			local agent = nAbility.GetAgentID()
			nModifier.RequestModifier(agent, agent, nUtil.SPID("StealthModifier"))
			nThread.WaitForXSeconds(100)
		end

		-- A cast that raises a stat for as long as it runs, as charges and channels do.
		ModifierCheckCancel = {}
		local cancelled = {}
		nAbility.RegisterAbility("ModifierCheckCancelled", cancelled)
		cancelled[nAbilityFns.Activate] = function()
			nThreadData.CreatePrivateTable().boost = nAttribute.AddAttributeModifier(nAbility.GetAgentID(), nAttributeType.Strength, 5)
		end
		cancelled[nAbilityFns.Tick] = function()
			nThread.WaitForXSeconds(100)
		end
		cancelled[nAbilityFns.Deactivate] = function()
			nAttribute.RemoveAttributeModifier(nAbility.GetAgentID(), nThreadData.GetPrivateTable().boost)
			ModifierCheckCancel.ended = true
		end

		-- The same, starting a thread that ends at once before its first wait, as the missile
		-- tempest starts its launches.
		local withChild = {}
		nAbility.RegisterAbility("ModifierCheckCancelledWithChild", withChild)
		withChild[nAbilityFns.Activate] = cancelled[nAbilityFns.Activate]
		withChild[nAbilityFns.Deactivate] = cancelled[nAbilityFns.Deactivate]
		withChild[nAbilityFns.Tick] = function()
			nThread.Create(nAbility.GetAgentID(), function() end)
			nThread.WaitForXSeconds(100)
		end

		-- A cast that leaves its change to the engine and whose Deactivate dies.
		local deactivateFails = {}
		nAbility.RegisterAbility("ModifierCheckDeactivateFails", deactivateFails)
		deactivateFails[nAbilityFns.Activate] = function()
			nAttribute.AddAttributeModifier(nAbility.GetAgentID(), nAttributeType.Strength, 5)
		end
		deactivateFails[nAbilityFns.Tick] = cancelled[nAbilityFns.Tick]
		deactivateFails[nAbilityFns.Deactivate] = function()
			error("this deactivate fails on purpose")
		end

		-- A modifier whose script dies at start. It has no duration, so only the failure can end it.
		ModifierCheckBroken = { stops = 0 }
		nModifier.RegisterModifier("ModifierCheckBroken", {
			activationType = nActivationType.Unique,
			activate = function()
				error("this modifier fails on purpose")
			end,
			deactivate = function()
				ModifierCheckBroken.stops = ModifierCheckBroken.stops + 1
			end
		})

		-- Two threads one after the other: the second usually gets the first one's pooled
		-- Lua thread, and must not find the first one's cast.
		function ModifierCheckStaleCast(object, result)
			nThread.Create(object, function()
				result.first = coroutine.running()
				CastContext.Set({ stale = true })
			end)
			nThread.Create(object, function()
				result.reused = coroutine.running() == result.first
				result.stale = CastContext.Get() ~= nil
			end)
		end

		-- An ability that ends at once, so its thread goes straight back to the pool.
		local finishes = {}
		nAbility.RegisterAbility("ModifierCheckFinishes", finishes)
		finishes[nAbilityFns.Tick] = function()
			ModifierCheckCast.finishedOn = coroutine.running()
		end

		-- Runs after that cast, usually on the same pooled thread, which must have the plain globals again.
		function ModifierCheckThreadGlobals(object, result)
			nThread.Create(object, function()
				result.reused = coroutine.running() == ModifierCheckCast.finishedOn
				result.plain = getfenv(0) == _G
			end)
		end

		-- Starts a thread that runs forever, as modifier_cryosboss_passive's spawner does.
		ModifierCheckParent = { ticks = 0 }
		nModifier.RegisterModifier("ModifierCheckParent", {
			activationType = nActivationType.Unique,
			activate = function()
				nThread.CreateThreadForObject(nAbility.GetAgentID(), function()
					while true do
						ModifierCheckParent.ticks = ModifierCheckParent.ticks + 1
						nThread.WaitForXSeconds(0.02)
					end
				end)
			end
		})

		function ModifierCheckParentGuid()
			return nUtil.SPID("ModifierCheckParent")
		end

		-- Writes down every damage event it is given.
		ModifierCheckListener = { heard = {} }
		nModifier.RegisterModifier("ModifierCheckListener", {
			activationType = nActivationType.Unique,
			handledEvents = nBit.Or(nAbilityEventFlags.TookDamage, nAbilityEventFlags.DealtDamage),
			[nAbilityFns.HandleEvent] = function(event)
				local heard = ModifierCheckListener.heard
				heard[#heard + 1] = {
					type = nAbility.GetAbilityEventType(event),
					other = nAbility.GetAbilityEventGUIDData(event, 1),
					amount = nAbility.GetAbilityEventFloatData(event, 2)
				}
				return true
			end
		})

		function ModifierCheckListenerGuid()
			return nUtil.SPID("ModifierCheckListener")
		end

		function ModifierCheckHeard(index, field)
			local entry = ModifierCheckListener.heard[index]
			return entry and entry[field] or 0
		end

		-- A cast that counts the hits it hears in its private table the way PlasmaSentinelActive does:
		-- it makes the table, with its count at 0, only when GetPrivateTable gives nil (0x9ff350).
		-- Its Activate notes that a new cast has no private table, also after SetInt.
		ModifierCheckPrivate = {}
		local countsHits = { handledEvents = nAbilityEventFlags.TookDamage, stackCount = 2 }
		nAbility.RegisterAbility("ModifierCheckCountsHits", countsHits)
		countsHits[nAbilityFns.Activate] = function()
			local private = ModifierCheckPrivate
			private.nilAtStart = nThreadData.GetPrivateTable() == nil
			nThreadData.SetInt(3, 7)
			private.nilAfterSetInt = nThreadData.GetPrivateTable() == nil
			private.intKept = nThreadData.GetInt(3)
		end
		countsHits[nAbilityFns.Tick] = function()
			nThread.WaitForXSeconds(100)
		end
		countsHits[nAbilityFns.HandleEvent] = function(event)
			local t = nThreadData.GetPrivateTable()
			if t == nil then
				t = nThreadData.CreatePrivateTable()
				t.modifierCount = 0
			end
			if nAbility.GetAbilityEventType(event) == nAbilityEventFlags.TookDamage and t.modifierCount < countsHits.stackCount then
				t.modifierCount = t.modifierCount + 1
				ModifierCheckPrivate.count = t.modifierCount
			end
			return true
		end

		-- A modifier's thread has no private table either until it makes one, and making one again
		-- gives a new table (0x9ff2b0).
		nModifier.RegisterModifier("ModifierCheckPrivateModifier", {
			activationType = nActivationType.Unique,
			handledEvents = nAbilityEventFlags.TookDamage,
			[nAbilityFns.HandleEvent] = function()
				return true
			end,
			activate = function()
				local private = ModifierCheckPrivate
				private.modifierNilAtStart = nThreadData.GetPrivateTable() == nil
				local made = nThreadData.CreatePrivateTable()
				private.modifierGetsMade = nThreadData.GetPrivateTable() == made
				local again = nThreadData.CreatePrivateTable()
				private.modifierMadeAgain = again ~= made and nThreadData.GetPrivateTable() == again
				private.unmadeNameNil = nThreadData.GetPrivateTable("ModifierCheckUnmade") == nil
			end
		})

		function ModifierCheckPrivateModifierGuid()
			return nUtil.SPID("ModifierCheckPrivateModifier")
		end

		-- A cast and a modifier that hear InterruptModifier and answer what ModifierCheckEvents.answer
		-- holds: nil keeps them running, false ends them. order shows who heard it first.
		ModifierCheckEvents = { order = "", castEnded = 0, modifierEnded = 0 }
		local interrupt = nAbilityEventFlags.InterruptModifier
		local listens = { handledEvents = interrupt }
		nAbility.RegisterAbility("ModifierCheckListensCast", listens)
		listens[nAbilityFns.Tick] = function()
			nThread.WaitForXSeconds(100)
		end
		listens[nAbilityFns.HandleEvent] = function(event)
			ModifierCheckEvents.order = ModifierCheckEvents.order .. "c"
			return ModifierCheckEvents.answer
		end
		listens[nAbilityFns.Deactivate] = function()
			ModifierCheckEvents.castEnded = ModifierCheckEvents.castEnded + 1
		end

		nModifier.RegisterModifier("ModifierCheckListensModifier", {
			activationType = nActivationType.Unique,
			handledEvents = interrupt,
			[nAbilityFns.HandleEvent] = function(event)
				ModifierCheckEvents.order = ModifierCheckEvents.order .. "m"
				return ModifierCheckEvents.answer
			end,
			deactivate = function()
				ModifierCheckEvents.modifierEnded = ModifierCheckEvents.modifierEnded + 1
			end
		})

		function ModifierCheckListensModifierGuid()
			return nUtil.SPID("ModifierCheckListensModifier")
		end

		-- Ends on BreakRoot, as nModifier_Root_Template's handleEvent answers. The game's roots never
		-- do: each sets a numbered HandleEvent that calls handleEvent and drops its answer.
		nModifier.RegisterModifier("ModifierCheckBreaksOnTeleport", {
			activationType = nActivationType.Unique,
			handledEvents = nAbilityEventFlags.BreakRoot,
			[nAbilityFns.HandleEvent] = function(event)
				return nAbility.GetAbilityEventType(event) ~= nAbilityEventFlags.BreakRoot
			end
		})

		-- A channel set up as Sleeping Cloud's (nAbility_SleepingCloud): it needs its agent and ends
		-- on the agent's next action.
		ModifierCheckChannel = { ended = 0 }
		local channel = { requiresAgent = true, handledEvents = nAbilityEventFlags.StartedNewAction }
		nAbility.RegisterAbility("ModifierCheckChannel", channel)
		channel[nAbilityFns.Tick] = function()
			nThread.WaitForXSeconds(100)
		end
		channel[nAbilityFns.HandleEvent] = function(event)
			return nAbility.GetAbilityEventType(event) ~= nAbilityEventFlags.StartedNewAction
		end
		channel[nAbilityFns.Deactivate] = function()
			ModifierCheckChannel.ended = ModifierCheckChannel.ended + 1
		end

		-- A mob's cast with a long windup, as ZelemBasicRanged_Blink's 3.2 s (InstantCast's WaitUntilTime, then
		-- its BeforeRelease teleports and attacks), and one that says finishOnDeath. No ability in the game
		-- data sets that flag (only modifiers do); the second one checks the exemption the code keeps for it.
		ModifierCheckCorpseCast = { ended = 0, released = 0, finished = 0 }
		local corpseCast = { requiresAgent = true, descriptors = 0 }
		nAbility.RegisterAbility("ModifierCheckCorpseCast", corpseCast)
		corpseCast[nAbilityFns.Tick] = function()
			nThread.WaitForXSeconds(1.0)
			ModifierCheckCorpseCast.released = ModifierCheckCorpseCast.released + 1
		end
		corpseCast[nAbilityFns.Deactivate] = function()
			ModifierCheckCorpseCast.ended = ModifierCheckCorpseCast.ended + 1
		end
		local finishCast = { finishOnDeath = true, descriptors = 0 }
		nAbility.RegisterAbility("ModifierCheckFinishOnDeath", finishCast)
		finishCast[nAbilityFns.Tick] = function()
			nThread.WaitForXSeconds(0.5)
			ModifierCheckCorpseCast.finished = ModifierCheckCorpseCast.finished + 1
		end

		-- A player's channel, set up as Missile Tempest's (ability_missiletempestactive.lua): it needs its
		-- agent, is channelled and lets go at its release; minimumChannelTimeMs is shorter than the game's
		-- 1500, for a quick check. The client counts its hero free once that has passed (0x4dec20).
		local heroChannel = { requiresAgent = true, channelled = true, minimumChannelTimeMs = 300, timetorelease = 1.0, descriptors = 0 }
		nAbility.RegisterAbility("ModifierCheckHeroChannel", heroChannel)
		heroChannel[nAbilityFns.Tick] = function()
			nThread.WaitForXSeconds(1.0)
		end

		-- A hero's active (slot 2) or squad ability: it needs its agent and lets go at its release.
		local heroActive = { requiresAgent = true, timetorelease = 0.3, descriptors = 0 }
		nAbility.RegisterAbility("ModifierCheckHeroActive", heroActive)
		heroActive[nAbilityFns.Tick] = function()
			nThread.WaitForXSeconds(0.3)
		end

		-- A basic (no descriptors reads as IsBasic) that animates its target, and its agent from a thread it
		-- starts, as a basic's shot in flight would. The states are set by the check.
		ModifierCheckHeroAnimates = {}
		local heroAnimates = { requiresAgent = true, timetorelease = 0.2 }
		nAbility.RegisterAbility("ModifierCheckHeroAnimates", heroAnimates)
		heroAnimates[nAbilityFns.Tick] = function()
			local agent = nAbility.GetAgentID()
			nGameObject.SetAnimationState(nAbility.GetTargetID(), ModifierCheckHeroAnimates.targetState)
			nThread.Create(agent, function()
				nGameObject.SetAnimationState(agent, ModifierCheckHeroAnimates.threadState)
			end)
			nThread.WaitForXSeconds(0.2)
		end

		-- Ends when its agent loses the modifier it watches, as Stealth Attack (nAbility_StealthAttack)
		-- ends when its stealth goes. watched is set by the check; heard counts the other GUIDs.
		ModifierCheckWatcher = { ended = 0, heard = 0 }
		local watcher = { handledEvents = nAbilityEventFlags.LostModifierOfType }
		nAbility.RegisterAbility("ModifierCheckWatcher", watcher)
		watcher[nAbilityFns.Tick] = function()
			nThread.WaitForXSeconds(100)
		end
		watcher[nAbilityFns.HandleEvent] = function(event)
			ModifierCheckWatcher.heard = ModifierCheckWatcher.heard + 1
			return nAbility.GetAbilityEventGUIDData(event, 1) ~= ModifierCheckWatcher.watched
		end
		watcher[nAbilityFns.Deactivate] = function()
			ModifierCheckWatcher.ended = ModifierCheckWatcher.ended + 1
		end

		function ModifierCheckBreaksOnTeleportGuid()
			return nUtil.SPID("ModifierCheckBreaksOnTeleport")
		end

		-- Sends the event to its own agent and ends itself on it, as a cast that breaks its own
		-- root would if it handled BreakRoot: it is running then, so it ends at its next wait.
		local selfSend = { handledEvents = interrupt }
		nAbility.RegisterAbility("ModifierCheckSendsToItself", selfSend)
		selfSend[nAbilityFns.Tick] = function()
			nAbility.SendAbilityEvent(nAbility.CreateAbilityEvent(interrupt), nAbility.GetAgentID())
			ModifierCheckEvents.afterSend = true
			nThread.WaitForXSeconds(100)
			ModifierCheckEvents.resumed = true
		end
		selfSend[nAbilityFns.HandleEvent] = function()
			return false
		end
		selfSend[nAbilityFns.Deactivate] = function()
			ModifierCheckEvents.selfEnded = true
		end

		-- Reads where it was cast only after a wait, as Quantum Blink does after its wind-up.
		local readsLater = {}
		nAbility.RegisterAbility("ModifierCheckReadsTargetLater", readsLater)
		readsLater[nAbilityFns.Tick] = function()
			nThread.WaitForXSeconds(0.05)
			ModifierCheckEvents.targetX, ModifierCheckEvents.targetY, ModifierCheckEvents.targetZ = nAbility.GetTargetPosition()
		end

		function ModifierCheckBrokenGuid()
			return nUtil.SPID("ModifierCheckBroken")
		end

		function ModifierCheckHelperGuid()
			return nUtil.SPID("ModifierCheckHelper")
		end

		function ModifierCheckForgetHelper()
			nModifier.registered[nUtil.SPID("ModifierCheckHelper")] = nil
			nModifier.registered[nUtil.SPID("ModifierCheckWitness")] = nil
			nModifier.registered[nUtil.SPID("ModifierCheckProperty")] = nil
			nModifier.registered[nUtil.SPID("ModifierCheckBroken")] = nil
			nModifier.registered[nUtil.SPID("ModifierCheckParent")] = nil
			nModifier.registered[nUtil.SPID("ModifierCheckListener")] = nil
			nModifier.registered[nUtil.SPID("ModifierCheckListensModifier")] = nil
			nModifier.registered[nUtil.SPID("ModifierCheckBreaksOnTeleport")] = nil
			nModifier.registered[nUtil.SPID("ModifierCheckPrivateModifier")] = nil
			nAbility.scripts.ModifierCheckCountsHits = nil
			nAbility.scripts.ModifierCheckListensCast = nil
			nAbility.scripts.ModifierCheckSendsToItself = nil
			nAbility.scripts.ModifierCheckReadsTargetLater = nil
			nAbility.scripts.ModifierCheckChannel = nil
			nAbility.scripts.ModifierCheckHeroChannel = nil
			nAbility.scripts.ModifierCheckHeroActive = nil
			nAbility.scripts.ModifierCheckHeroAnimates = nil
			nAbility.scripts.ModifierCheckCorpseCast = nil
			nAbility.scripts.ModifierCheckFinishOnDeath = nil
			nAbility.scripts.ModifierCheckWatcher = nil
			nAbility.scripts.ModifierCheckWaits = nil
			nAbility.scripts.ModifierCheckFails = nil
			nAbility.scripts.ModifierCheckCancelled = nil
			nAbility.scripts.ModifierCheckDeactivateFails = nil
			nAbility.scripts.ModifierCheckStealthCast = nil
			nAbility.scripts.ModifierCheckCancelledWithChild = nil
			nAbility.scripts.ModifierCheckFinishes = nil
			-- RegisterAbility also lists an ability as a modifier (one registry, as in the client)
			for _, name in ipairs({ "ModifierCheckWaits", "ModifierCheckFails", "ModifierCheckCancelled", "ModifierCheckDeactivateFails",
				"ModifierCheckStealthCast", "ModifierCheckCancelledWithChild", "ModifierCheckFinishes",
				"ModifierCheckListensCast", "ModifierCheckSendsToItself", "ModifierCheckChannel", "ModifierCheckWatcher",
				"ModifierCheckReadsTargetLater", "ModifierCheckHeroChannel", "ModifierCheckHeroActive", "ModifierCheckHeroAnimates",
				"ModifierCheckCorpseCast", "ModifierCheckFinishOnDeath", "ModifierCheckCountsHits" }) do
				nModifier.registered[nUtil.SPID(name)] = nil
			end
		end

		-- An ability has an instance number of its own, which can equal a modifier's id.
		function ModifierCheckAbilityChange(agent, abilityInstance)
			nThread.Create(agent, function()
				CastContext.Set({ instanceId = abilityInstance })
				nAttribute.AddAttributeModifier(agent, nAttributeType.Strength, 5)
			end)
		end

		function ModifierCheckMarkNothing(agent, running)
			nThread.Create(agent, function()
				CastContext.Set(ModifierEngine.GetContext(running))
				nModifier.MarkForDelete(agent, nModifier.GetFirstModifierByGUID(agent, 1))
			end)
		end

		-- Only a running modifier's id runs the function, inside that modifier.
		function ModifierCheckCallInContext(agent, running, ended, result)
			nThread.Create(agent, function()
				local calls = 0
				local function count()
					calls = calls + 1
				end
				local before = CastContext.Get()
				nModifier.CallFunctionInContext(kObjIDNone, count)
				nModifier.CallFunctionInContext(nil, count)
				nModifier.CallFunctionInContext(ended, count)
				result.skipped = calls == 0
				result.agent = nModifier.CallFunctionInContext(running, nModifier.GetMyAgentID)
				result.restored = CastContext.Get() == before
			end)
		end

		function ModifierCheckChangeInside(running, object)
			nThread.Create(object, function()
				CastContext.Set(ModifierEngine.GetContext(running))
				nAttribute.AddAttributeModifier(object, nAttributeType.Strength, 5)
			end)
		end

		function ModifierCheckImmunityDetails(agent, guid)
			local modifier = nModifier.registered[guid]
			return "number=" .. tostring(nAttributeType.ImmuneToSlow)
				.. " seen=" .. tostring(nAttribute.GetAttributeValue(agent, nAttributeType.ImmuneToSlow))
				.. " canUse=" .. tostring(modifier.CanUseModifier and modifier.CanUseModifier(agent, agent, 1))
				.. " descriptors=" .. tostring(modifier.descriptors)
		end

		function ModifierCheckFindStacking()
			for guid, modifier in pairs(nModifier.registered) do
				if modifier.activationType == nActivationType.Stacks and modifier[nAbilityFns.HandleEvent] then
					return guid
				end
			end
		end

		-- What InteractWithObelisk raises when a hero touches a boss obelisk.
		function ModifierCheckTouchObelisk(obelisk)
			local event = nObjective.CreateObjectiveEvent(nObjectiveEvents.TouchedObelisk)
			nObjective.SetObjectiveEventGUIDData(event, 0, obelisk)
			nObjective.SendObjectiveEvent(event)
			nObjective.DestroyObjectiveEvent(event)
		end

		function ModifierCheckAll()
			local guids = {}
			for guid in pairs(nModifier.registered) do
				guids[#guids + 1] = guid
			end
			table.sort(guids)
			return guids
		end

		-- Walks within range of a point in a thread, as ability_flee does, and notes when the wait ends.
		function ModifierCheckWithinRange(agent, x, y, z, distance, result)
			nThread.Create(agent, function()
				nLocomotion.MoveToPointWithinRange(agent, x, y, z, distance)
				result.resumed = true
			end)
		end

		-- WaitForNearGoal on an object that is gone, then on one already at its goal (it stands).
		function ModifierCheckNearGoalWaits(owner, gone, here, result)
			nThread.Create(owner, function()
				result.gone = nThread.WaitForNearGoal(gone, 1, 0.95, 5)
				result.goneDone = true
				result.here = nThread.WaitForNearGoal(here, 1)
				result.hereDone = true
			end)
		end

		-- A tick that counts itself, and one that makes count objects of noun in its first tick (as a kill
		-- from a passive's tick drops orbs), keeping their ids in made.
		function ModifierCheckCountTicks(counts, id)
			return function()
				counts[id] = (counts[id] or 0) + 1
			end
		end

		function ModifierCheckSpawnOnTick(noun, count, made)
			return function()
				if made.done then
					return
				end
				made.done = true
				for i = 1, count do
					made[i] = nObjectManager.CreateObject(noun, 0, 0, 0)
				end
			end
		end

		-- ConsumeCorpse's loop at a corpse it may not eat: WaitForNearGoal is its only wait. Bounded, and
		-- it stops once result.stop is set.
		function ModifierCheckNearGoalLoop(owner, here, result)
			result.turns = 0
			nThread.Create(owner, function()
				while not result.stop and result.turns < 1000 do
					result.turns = result.turns + 1
					nThread.WaitForNearGoal(here, 1)
				end
				result.ended = true
			end)
		end

		-- Scripts that never wait: from their start, and after a first wait.
		function ModifierCheckSpins()
			while true do end
		end

		function ModifierCheckSpinsAfterAWait()
			nThread.Sleep(0)
			while true do end
		end

		-- A script's hit with its attacker, as nGameObject.TakeDamage gives the caster.
		function ModifierCheckHit(attackerId, targetId, amount)
			local target = nObjectManager.GetObject(targetId)
			return target:TakeDamage(nObjectManager.GetObject(attackerId), false, { amount, amount }, 0, 0, 0, 0)
		end

		-- A hit as an ability script makes it: the source's snapshot, through nGameObject.TakeDamage
		-- (the melee, projectile and ranged templates pass their agent's snapshot). Outside a cast
		-- there is no attacker.
		function ModifierCheckSnapshotHit(sourceId, targetId, amount)
			local snapshot = nAttribute.CreateAttributeSnapshot_FromObject(sourceId)
			return nGameObject.TakeDamage(snapshot, targetId, { amount, amount }, 0, 0, 0, 0)
		end

		function ModifierCheckSnapshotOf(id)
			return nAttribute.CreateAttributeSnapshot_FromObject(id)
		end

		-- What fear's GoToPoint reads from its walk.
		function ModifierCheckMoveExact(id, x, y, z)
			return nLocomotion.MoveToPointExact(id, x, y, z)
		end
	)lua";

	// The checks' own guard on a script that never waits: it stops it and notes it, so a missing
	// watchdog or a spinning cast fails its check instead of hanging the whole run.
	bool gRanAway = false;

	void StopRanAway(lua_State* L, lua_Debug*) {
		gRanAway = true;
		lua_sethook(L, StopRanAway, LUA_MASKCOUNT, 1);
		luaL_error(L, "ran away");
	}

	constexpr const char* mobNounName = "ZelemBasicHybrid.Noun";
	// Its AI definition names ZelemBasicMeleePassive, which needs no function the server lacks.
	constexpr const char* passiveNounName = "ZelemBasicMelee.Noun";
	// A hero's pet whose gambits pick their own target (PetTargeting) and bite.
	constexpr const char* petNounName = "BeastSentinelPet.Noun";
	constexpr int longestSlowMs = 15000;
	constexpr float mobHealth = 100000;

	class Checker {
		public:
			Checker(Game::Instance& game, Game::Lua& lua, std::ostream& report) :
				mGame(game), mLua(lua), mReport(report), mState(lua.GetState()), mPackets(std::make_shared<std::vector<std::string>>()) {
				const auto packets = mPackets;
				mGame.StartOffline(std::make_shared<SporeNet::User>("modifier-check"), [packets](std::string_view packet) {
					packets->emplace_back(packet);
				});
			}

			void RunAll() {
				// The orb drops are held off but in the orb checks, so the other checks run as before them.
				mGame.SetOrbDropsForCheck(false);
				const auto slow = utils::hash_id("QuantumSlowModifier");
				CheckSlowAppliesAndExpires(slow);
				CheckImmunityRefuses(slow);
				CheckStacking();
				CheckDeathEndsIt(slow);
				CheckScriptCanEndIt(slow);
				CheckDestroyedAgentLeavesNothing(slow);
				CheckAbilityChangeOutlivesModifier(slow);
				CheckMissingIdMarksNothing(slow);
				CheckCallInContextNeedsARunningModifier(slow);
				CheckFullyResistedIsRefused(slow);
				CheckReusedIdKeepsItsChanges(slow);
				CheckResetAnimationReachesTheClient();
				CheckPrimaryAttributeCanBeRead();
				CheckHashedModulesLoad();
				CheckSecondCastRuns();
				CheckDistanceCanBeRead();
				CheckMeleeArcFindsTargets();
				CheckFailedCastRunsDeactivate();
				CheckFailedDeactivateUndoesItsChanges();
				CheckDeactivateCanDeleteObjects(slow);
				CheckDeactivateCanRequestItself();
				CheckMarkedObjectsOutlastDeactivate();
				CheckCanUseReadsItsOwnContext();
				CheckFailedStartEndsIt();
				CheckReusedThreadForgetsItsCast();
				CheckReusedThreadHasPlainGlobals();
				CheckChildThreadEndsWithIt();
				CheckDamageReachesHandlers();
				CheckEventAnswersEndOrKeep();
				CheckPrivateTableNilUntilCreated();
				CheckCastEndedFromItselfEndsAtItsWait();
				CheckCastKeepsItsTargetPoint();
				CheckTeleportBreaksRoot();
				CheckTeleportMovesAndIsSent(false);
				CheckTeleportMovesAndIsSent(true);
				CheckHealDoesNotRaiseTheDead();
				CheckHealIsSentAsHeal();
				CheckDamageEventNamesAttackerAndKill();
				CheckNearGoalWaitAlwaysYields();
				CheckRemovedCasterEndsItsCast();
				CheckDeadCasterCastEnds();
				CheckDeadRepairerRepairsNothing();
				CheckReleasedCastOutlivesAgent();
				CheckReKillCountsOnce();
				CheckDeadAgentRefusesRequestedCast();
				CheckReviveClearsDeadState();
				CheckRevivePlaysResurrected();
				CheckCritCorpseStays();
				CheckCorpseOutlastsDeathTimer();
				CheckNpcDeathEndsCasts();
				CheckNpcDeathAnimatesOnce();
				CheckRunawayThreadIsStopped();
				CheckFearOnCorpsePlansOnce();
				CheckFearRunsFromPointToPoint();
				CheckHeroNounsHaveAssetIds();
				CheckDeathStopsWithoutTeleport();
				CheckCreateSendsWalkSpeeds();
				CheckWalkerStaysOnItsLine();
				CheckMobPursuitSendsOneCommand();
				CheckSummonPursuitCastsInReach();
				CheckTurnIsSent();
				CheckWalkerGoesAroundWall();
				CheckNavQueriesUseMesh();
				CheckWalkAfterObjectKeepsAfterIt();
				CheckImmobilizedWalkerHolds();
				CheckImmobilizedSummonWaitsToPursue();
				CheckPursuitGoesAgainAfterKnockback();
				CheckJumpSendsLandingSpot();
				CheckWalkInAirStartsAtLanding();
				CheckLuaWalkKeepsWalkedTime();
				CheckTurnRefusesBadPoint();
				CheckWithinRangeWaitEndsWithWalk();
				CheckSpeedlessWalkerStaysPut();
				CheckWalkerTeleportAndFaceTurns();
				CheckChannelEndsOnNewAction();
				CheckLostModifierEndsWatcher(slow);
				CheckSwapEndsFieldMedicBuff();
				CheckThornsHitsMeleeAttackerBack();
				CheckMobPassiveStartsOnce();
				CheckKillObjectEndsPassive();
				CheckDronePassiveSpawnsDrone();
				CheckAuraSlowsEnemyInside();
				CheckWreathOrbsStrikeAndEnd();
				CheckStealthEndsOnUsedAbility();
				CheckStealthCastKeepsItsStealth();
				CheckTimeBubbleEnds();
				CheckElectronSphereFlies();
				CheckZetaBeamShows();
				CheckCancelledCastUndoesItsChanges("ModifierCheckCancelled", "cancelled-cast-undoes-its-changes");
				CheckCancelledCastUndoesItsChanges("ModifierCheckCancelledWithChild", "cancelled-cast-with-child-undoes-its-changes");
				CheckJumpLandsWhereItAimed();
				CheckLineFindsMobOnIt();
				CheckHeroRequests();
				CheckHeroChannelFreesAtMinimum();
				CheckHeroActiveWaitsForSwing();
				CheckHeroUnpaidSwingClearsCooldown();
				CheckHeroCancelAnswersReadyRequest();
				CheckHeroBasicAnimatesAtAgentSpeed();
				CheckHeroRequestRefusedOutOfWorld();
				CheckLockedIndexIsRefused();
				CheckResendOfAcceptedIsIgnored();
				CheckInteractAnswersRequest();
				CheckStaleCommandResendsStamp();
				CheckHeroDuplicateRetryIgnored();
				CheckHeldRetryCopyDropped();
				CheckCancelKeepsChase();
				CheckMoveKeepsChaseForRetry();
				CheckRetryUsesChasedAbility();
				CheckStopNotEchoedToOwner();
				CheckHeroScriptStopNoTeleport();
				CheckSquadStartRunsOnePassive();
				CheckEnemyScalingHealthAndHits();
				CheckOrbDrops();
				// The level's checks share one instance, whose level ends once: the horde first, while no
				// boss is dead; the objectives and their level end; then the boss arena, which starts the
				// level's end over and plays it from the fight's end to LevelComplete.
				auto reliability = std::make_shared<std::map<uint8_t, std::array<size_t, 2>>>();
				auto updates = std::make_shared<std::vector<std::pair<uint32_t, bool>>>();
				mGame.ObservePacketReliability([reliability, updates](uint8_t id, const std::vector<uint8_t>& bytes, bool reliable) {
					++(*reliability)[id][reliable ? 1 : 0];
					if (id == static_cast<uint8_t>(RakNet::PacketID::ObjectUpdate) && bytes.size() >= 4) {
						updates->emplace_back(Field<uint32_t>(bytes, 0), reliable);
					}
				});
				CheckLevelDataNamesTheBoss();
				CheckHordeRunsItsWaves();
				CheckLevelObjectivesAndEnd();
				CheckLevelPacketLayouts();
				CheckCashOutRequestKeepsState();
				CheckBossArenaSpawnsTheCaptain();
				mGame.ObservePacketReliability(nullptr);
				CheckLevelStateGoesReliably(*reliability, *updates);
				CheckUnlockZoneUnlocksAbilityTwo();
				CheckSupportZoneUnlocksSquadAbilities();
				// The encounter checks watch the trace; nothing may call into this checker after it.
				mLua.SetTraceObserver({});

				sol::protected_function forget = mState["ModifierCheckForgetHelper"];
				forget();
				RunEveryScript();

				// After every other check, so their objects and rolls stay as they were.
				CheckBindingsKeepTheirOwnDestructor();
				CheckHelperLuaRunsNoGameScript();
				CheckMarkerObjectsFaceTheirDegrees();
				CheckNpcAnimationIsTraced();
				CheckDroppedRoomKeepsItsSuccessor();
				CheckObjectsMadeInATickWaitTheirTurn();
				// Last: its pets stay until their own time runs out.
				CheckPlasmaSentinelSpawnsPets();
				// The orb drops were held off for every check but CheckOrbDrops.
				mGame.SetOrbDropsForCheck(true);
				mGame.SetOrbRandomForCheck(nullptr);
			}

		private:
			Game::ObjectPtr Spawn() {
				auto object = mGame.GetObjectManager().Create(utils::hash_id(mobNounName));
				if (object) {
					object->SetAttributeValue(Game::AttributeType::MaxHealth, mobHealth);
					object->SetHealth(mobHealth);
				}
				return object;
			}

			uint32_t Request(const Game::ObjectPtr& agent, const Game::ObjectPtr& initiator, uint32_t guid, int rank = 1) {
				sol::table result = mState.create_table();
				sol::protected_function request = mState["ModifierCheckRequest"];
				sol::protected_function_result called = request(agent->GetId(), initiator->GetId(), guid, rank, result);
				if (!called.valid()) {
					sol::error error = called;
					std::cout << "Modifier request failed: " << error.what() << std::endl;
					return 0;
				}
				return result.get_or("id", 0u);
			}

			void Wait(int milliseconds) {
				for (int waited = 0; waited < milliseconds; waited += 20) {
					std::this_thread::sleep_for(std::chrono::milliseconds(20));
					mGame.Update();
				}
			}

			bool Saw(std::string_view packet) const {
				return std::find(mPackets->begin(), mPackets->end(), packet) != mPackets->end();
			}

			void Report(const char* name, bool good, const std::string& details) {
				mReport << "MODIFIER " << name << (good ? " good " : " wrong ") << details << "\n";
			}

			const Game::ModifierManager& Manager() {
				return mGame.GetModifiers().GetManager();
			}

			void CheckSlowAppliesAndExpires(uint32_t slow) {
				using Game::AttributeType;

				auto agent = Spawn();
				auto caster = Spawn();
				const float before = agent->GetAttributeValue(AttributeType::MovementSpeedBuff);

				mPackets->clear();
				const auto id = Request(agent, caster, slow);
				// The slow changes speed in its Tick, which starts on the next update (as in the client).
				mGame.GetLua().Update();
				const float during = agent->GetAttributeValue(AttributeType::MovementSpeedBuff);
				const auto remaining = Manager().GetRemainingMs(id, mGame.GetTime());
				Report("slow-lowers-speed", id != 0 && during < before && Saw("ModifierCreated"),
					"before=" + std::to_string(before) + " during=" + std::to_string(during) + " remainingMs=" + std::to_string(remaining));

				int waited = 0;
				for (; waited < longestSlowMs && Manager().Get(id); waited += 100) {
					Wait(100);
				}

				const float after = agent->GetAttributeValue(AttributeType::MovementSpeedBuff);
				Report("slow-expires-and-restores", !Manager().Get(id) && after == before && Saw("ModifierDeleted"),
					"after=" + std::to_string(after) + " waitedMs=" + std::to_string(waited));
			}

			void CheckImmunityRefuses(uint32_t slow) {
				auto agent = Spawn();
				auto caster = Spawn();
				agent->SetAttributeValue(Game::AttributeType::ImmuneToSlow, 1);

				const float before = agent->GetAttributeValue(Game::AttributeType::MovementSpeedBuff);

				sol::protected_function describe = mState["ModifierCheckImmunityDetails"];
				const std::string details = describe(agent->GetId(), slow).get<std::string>();

				Request(agent, caster, slow);

				const auto running = Manager().GetAll(agent->GetId()).size();
				const float after = agent->GetAttributeValue(Game::AttributeType::MovementSpeedBuff);
				Report("immunity-refuses-slow", running == 0 && after == before,
					"running=" + std::to_string(running) + " after=" + std::to_string(after) + " " + details);
			}

			void CheckStacking() {
				sol::protected_function find = mState["ModifierCheckFindStacking"];
				sol::optional<uint32_t> guid = find();
				if (!guid) {
					Report("stacks-through-script", false, "no stacking modifier found");
					return;
				}

				auto agent = Spawn();
				auto caster = Spawn();

				mPackets->clear();
				const auto first = Request(agent, caster, *guid);
				const auto second = Request(agent, caster, *guid);

				const auto instance = Manager().Get(first);
				const auto stacks = instance ? instance->stackCount : 0;
				Report("stacks-through-script", first != 0 && first == second && stacks == 2 && Saw("ModifierUpdated"),
					"guid=" + std::to_string(*guid) + " stacks=" + std::to_string(stacks));
			}

			void CheckDeathEndsIt(uint32_t slow) {
				auto agent = Spawn();
				auto caster = Spawn();
				const float before = agent->GetAttributeValue(Game::AttributeType::MovementSpeedBuff);

				const auto id = Request(agent, caster, slow);
				mGame.GetModifiers().OnAgentDeath(agent->GetId());
				mGame.GetModifiers().Update();

				Report("death-ends-modifier", id != 0 && !Manager().Get(id) &&
					agent->GetAttributeValue(Game::AttributeType::MovementSpeedBuff) == before, "");
			}

			void CheckScriptCanEndIt(uint32_t slow) {
				auto agent = Spawn();
				auto caster = Spawn();

				const auto id = Request(agent, caster, slow);
				sol::protected_function mark = mState["nModifier"]["MarkForDelete"];
				mark(agent->GetId(), id);
				const bool stillThere = Manager().Get(id) != nullptr;
				mGame.GetModifiers().Update();

				Report("mark-for-delete-ends-next-update", id != 0 && stillThere && !Manager().Get(id), "");
			}

			void CheckDestroyedAgentLeavesNothing(uint32_t slow) {
				auto agent = Spawn();
				auto caster = Spawn();

				const auto agentId = agent->GetId();
				const auto id = Request(agent, caster, slow);

				agent->MarkForDeletion();
				agent.reset();
				Wait(120);

				Report("destroyed-agent-leaves-nothing", id != 0 && !Manager().Get(id) && Manager().GetAll(agentId).empty(), "");
			}

			void CheckDeactivateCanDeleteObjects(uint32_t slow) {
				auto agent = Spawn();
				auto caster = Spawn();

				sol::protected_function helperGuid = mState["ModifierCheckHelperGuid"];
				const uint32_t guid = helperGuid();

				// Enough that adding them moves the list being walked to a new block of memory.
				std::vector<uint32_t> ids;
				sol::table objects = mState["ModifierCheckHelper"]["objects"];
				for (int index = 1; index <= 64; ++index) {
					const auto object = Spawn();
					objects[index] = object->GetId();
					ids.push_back(object->GetId());
				}

				// An object deleted during cleanup needs cleaning up too.
				const auto carrierId = ids.front();
				Request(mGame.GetObjectManager().Get(carrierId), caster, slow);

				const auto agentId = agent->GetId();
				const auto id = Request(agent, caster, guid);
				agent->MarkForDeletion();
				agent.reset();
				mGame.GetObjectManager().Update(0.05f);

				const auto left = std::count_if(ids.begin(), ids.end(), [this](uint32_t object) {
					return mGame.GetObjectManager().Get(object) != nullptr;
				});
				const auto leaked = Manager().GetAll(carrierId).size();
				Report("deactivate-can-delete-objects", id != 0 && left == 0 && leaked == 0 && Manager().GetAll(agentId).empty(),
					"left=" + std::to_string(left) + " leaked=" + std::to_string(leaked));
			}

			void EndNow(uint32_t id) {
				mGame.GetModifiers().MarkForDelete(id);
				mGame.GetModifiers().Update();
			}

			float Strength(const Game::ObjectPtr& object) {
				return object->GetAttributeValue(Game::AttributeType::Strength);
			}

			void CheckAbilityChangeOutlivesModifier(uint32_t slow) {
				auto agent = Spawn();
				auto caster = Spawn();
				const float before = Strength(agent);

				const auto id = Request(agent, caster, slow);
				sol::protected_function change = mState["ModifierCheckAbilityChange"];
				change(agent->GetId(), id);
				EndNow(id);

				Report("ability-change-outlives-modifier", id != 0 && Strength(agent) == before + 5,
					"before=" + std::to_string(before) + " after=" + std::to_string(Strength(agent)));
			}

			void CheckMissingIdMarksNothing(uint32_t slow) {
				auto agent = Spawn();
				auto caster = Spawn();

				const auto id = Request(agent, caster, slow);
				sol::protected_function mark = mState["ModifierCheckMarkNothing"];
				mark(agent->GetId(), id);
				mGame.GetModifiers().Update();

				Report("missing-id-marks-nothing", id != 0 && Manager().Get(id), "");
				EndNow(id);
			}

			void CheckCallInContextNeedsARunningModifier(uint32_t slow) {
				auto agent = Spawn();
				auto other = Spawn();
				auto caster = Spawn();

				const auto running = Request(agent, caster, slow);
				const auto ended = Request(other, caster, slow);
				EndNow(ended);

				sol::table result = mState.create_table();
				sol::protected_function call = mState["ModifierCheckCallInContext"];
				call(agent->GetId(), running, ended, result);

				const bool skipped = result.get_or("skipped", false);
				const bool restored = result.get_or("restored", false);
				const double seen = result.get_or("agent", 0.0);
				Report("call-in-context-needs-a-running-modifier",
					running != 0 && ended != 0 && skipped && restored && seen == agent->GetId(),
					"skipped=" + std::to_string(skipped) + " restored=" + std::to_string(restored) + " agent=" + std::to_string(seen));
				EndNow(running);
			}

			void CheckFullyResistedIsRefused(uint32_t slow) {
				auto agent = Spawn();
				auto caster = Spawn();
				agent->SetAttributeValue(Game::AttributeType::DebuffDuration, 1);
				agent->SetAttributeValue(Game::AttributeType::CrowdControlDurationDecrease, 1);

				const auto id = Request(agent, caster, slow);
				const auto running = Manager().GetAll(agent->GetId()).size();

				Report("fully-resisted-is-refused", id == 0 && running == 0, "running=" + std::to_string(running));
				for (uint32_t left : Manager().GetAll(agent->GetId())) {
					EndNow(left);
				}
			}

			void CheckReusedThreadForgetsItsCast() {
				auto object = Spawn();
				sol::table result = mState.create_table();
				sol::protected_function check = mState["ModifierCheckStaleCast"];
				check(object->GetId(), result);

				const bool reused = result.get_or("reused", false);
				const bool stale = result.get_or("stale", true);
				Report("reused-thread-forgets-its-cast", reused && !stale,
					"reused=" + std::to_string(reused) + " stale=" + std::to_string(stale));
			}

			// A cast gives its thread the ability's environment. The thread is renewed when it is
			// freed, so "reused" is expected to be false: the point is that the globals are plain.
			void CheckReusedThreadHasPlainGlobals() {
				auto agent = Spawn();
				const auto ability = mLua.GetAbility(utils::hash_id("ModifierCheckFinishes"));
				ability->FindNumberedTick();
				ability->Tick(agent, nullptr, glm::vec3(0.f), 1);

				sol::table result = mState.create_table();
				sol::protected_function check = mState["ModifierCheckThreadGlobals"];
				check(agent->GetId(), result);

				const bool reused = result.get_or("reused", false);
				const bool plain = result.get_or("plain", false);
				Report("reused-thread-has-plain-globals", plain, "reused=" + std::to_string(reused) + " plain=" + std::to_string(plain));
			}

			void CheckChildThreadEndsWithIt() {
				auto agent = Spawn();
				auto caster = Spawn();

				sol::protected_function parentGuid = mState["ModifierCheckParentGuid"];
				const uint32_t guid = parentGuid();
				const auto id = Request(agent, caster, guid);
				Wait(100);

				const int whileRunning = mState["ModifierCheckParent"]["ticks"];
				EndNow(id);
				const int atEnd = mState["ModifierCheckParent"]["ticks"];
				Wait(100);
				const int later = mState["ModifierCheckParent"]["ticks"];

				Report("child-thread-ends-with-it", id != 0 && whileRunning > 1 && later == atEnd,
					"whileRunning=" + std::to_string(whileRunning) + " atEnd=" + std::to_string(atEnd) + " later=" + std::to_string(later));
			}

			void CheckDamageReachesHandlers() {
				auto victim = Spawn();
				auto attacker = Spawn();

				sol::protected_function listenerGuid = mState["ModifierCheckListenerGuid"];
				const uint32_t guid = listenerGuid();
				Request(victim, victim, guid);
				Request(attacker, attacker, guid);

				Game::DamageReport hit;
				hit.victim = victim->GetId();
				hit.attacker = attacker->GetId();
				hit.amount = 25.f;
				mGame.ReportDamage(hit);

				sol::protected_function heard = mState["ModifierCheckHeard"];
				const uint32_t firstType = heard(1, "type");
				const uint32_t firstOther = heard(1, "other");
				const float firstAmount = heard(1, "amount");
				const uint32_t secondType = heard(2, "type");
				const uint32_t secondOther = heard(2, "other");

				const bool good = firstType == 1 && firstOther == attacker->GetId() && firstAmount == 25.f &&
					secondType == 8192 && secondOther == victim->GetId();
				Report("damage-reaches-handlers", good,
					"took=" + std::to_string(firstType) + "/" + std::to_string(firstOther) + "/" + std::to_string(firstAmount) +
					" dealt=" + std::to_string(secondType) + "/" + std::to_string(secondOther));
			}

			// A cast's and a modifier's private table is nil until the script makes it (0x9ff350, 0x9ff2b0), and
			// SetInt does not make it. A handler that counts its hits the way PlasmaSentinelActive does makes
			// its table on the first hit and counts the next ones in it, with no error. In 1-1 the tank's
			// sentinel threw "attempt to compare nil with number" on every hit and never summoned its pets.
			void CheckPrivateTableNilUntilCreated() {
				auto agent = Spawn();
				auto attacker = Spawn();
				const auto castId = utils::hash_id("ModifierCheckCountsHits");
				mLua.GetAbility(castId)->FindNumberedTick();
				sol::protected_function modifierGuid = mState["ModifierCheckPrivateModifierGuid"];
				const uint32_t guid = modifierGuid();
				uint32_t modifierId = 0;

				RakNet::CombatData cast {};
				cast.abilityId = castId;
				cast.abilityRank = 1;
				const auto lines = TraceWith({ "ERROR", "CAST ability=", "EVENT type=" }, [&] {
					modifierId = Request(agent, agent, guid);
					mGame.UseAbility(agent, cast);
					Wait(100);
					for (int hit = 0; hit < 3; ++hit) {
						Game::DamageReport report;
						report.victim = agent->GetId();
						report.attacker = attacker->GetId();
						report.amount = 10.f;
						mGame.ReportDamage(report);
						Wait(20);
					}
				});
				// The EVENT lines name the cast's ability and agent, or the modifier's guid and agent: cast numbers
				// and modifier ids are counted apart and can be equal (in 1-1 the tank's 12th cast read as the
				// BossSecurityTeleporter's passive, modifier 12). The CAST line gives the number as id=.
				const auto agentId = std::to_string(agent->GetId());
				std::vector<std::string> errorLines;
				std::string castNumber;
				std::string castEvent;
				std::string modifierEvent;
				for (const auto& line : lines) {
					if (line.starts_with("ERROR")) {
						errorLines.push_back(line);
					} else if (line.starts_with("CAST ability=" + std::to_string(castId) + " ") && TraceField(line, " object=") == agentId) {
						castNumber = TraceField(line, " id=");
					} else if (castEvent.empty() && line.starts_with("EVENT ") && !castNumber.empty() && TraceField(line, " cast=") == castNumber) {
						castEvent = line;
					} else if (modifierEvent.empty() && line.starts_with("EVENT ") && TraceField(line, " modifier=") == std::to_string(modifierId)) {
						modifierEvent = line;
					}
				}
				const size_t errors = errorLines.size();

				sol::table private_ = mState["ModifierCheckPrivate"];
				const bool nilAtStart = private_.get_or("nilAtStart", false);
				const bool nilAfterSetInt = private_.get_or("nilAfterSetInt", false);
				const int intKept = private_.get_or("intKept", 0);
				const int count = private_.get_or("count", 0);
				Report("cast-private-table-nil-until-created", nilAtStart && nilAfterSetInt && intKept == 7,
					std::format("nilAtStart={} nilAfterSetInt={} intKept={}", nilAtStart, nilAfterSetInt, intKept));
				Report("hit-counter-creates-its-table-once", count == 2 && errors == 0,
					std::format("count={} errors={}{}", count, errors, errors ? " first=" + errorLines.front() : std::string()));

				const bool modifierNil = private_.get_or("modifierNilAtStart", false);
				const bool getsMade = private_.get_or("modifierGetsMade", false);
				const bool madeAgain = private_.get_or("modifierMadeAgain", false);
				const bool unmadeNil = private_.get_or("unmadeNameNil", false);
				Report("modifier-private-table-nil-until-created", modifierId != 0 && modifierNil && getsMade && madeAgain && unmadeNil,
					std::format("modifier={} nilAtStart={} getsMade={} madeAgain={} unmadeNameNil={}", modifierId, modifierNil, getsMade,
						madeAgain, unmadeNil));

				const bool castGood = !castNumber.empty() && TraceField(castEvent, " cast=") == castNumber &&
					TraceField(castEvent, " ability=") == std::to_string(castId) && TraceField(castEvent, " agent=") == agentId;
				const bool modifierGood = modifierId != 0 && TraceField(modifierEvent, " modifier=") == std::to_string(modifierId) &&
					TraceField(modifierEvent, " guid=") == std::to_string(guid) && TraceField(modifierEvent, " agent=") == agentId;
				Report("event-trace-names-its-script", castGood && modifierGood,
					std::format("castNumber={} cast=[{}] modifier=[{}]", castNumber, castEvent, modifierEvent));
				agent->MarkForDeletion();
				attacker->MarkForDeletion();
				Wait(60);
			}

			// An event reaches the agent's running cast first, then its modifiers (0x9deca0). A handler
			// that returns nothing keeps both running; an explicit false ends both.
			void CheckEventAnswersEndOrKeep() {
				auto agent = Spawn();
				const auto castId = utils::hash_id("ModifierCheckListensCast");
				mLua.GetAbility(castId)->FindNumberedTick();
				sol::protected_function modifierGuid = mState["ModifierCheckListensModifierGuid"];
				const auto modifierId = Request(agent, agent, modifierGuid());

				RakNet::CombatData cast {};
				cast.abilityId = castId;
				cast.abilityRank = 1;
				mGame.UseAbility(agent, cast);
				Wait(100);

				sol::table events = mState["ModifierCheckEvents"];
				const auto interrupt = Game::AbilityEvent(Game::AbilityEventType::InterruptModifier);
				const auto& modifiers = mGame.GetModifiers().GetManager();

				events["answer"] = sol::lua_nil;
				mGame.SendAbilityEvent(agent->GetId(), interrupt);
				Wait(100);
				const std::string keptOrder = events.get_or<std::string>("order", "");
				const bool castKept = agent->GetLuaThread() != nullptr && events.get_or("castEnded", 0) == 0;
				const bool modifierKept = modifiers.Get(modifierId) != nullptr && events.get_or("modifierEnded", 0) == 0;
				Report("event-nil-keeps-cast-and-modifier", modifierId != 0 && keptOrder == "cm" && castKept && modifierKept,
					"order=" + keptOrder + " cast=" + std::to_string(castKept) + " modifier=" + std::to_string(modifierKept));

				events["answer"] = false;
				mGame.SendAbilityEvent(agent->GetId(), interrupt);
				Wait(100);
				const std::string endedOrder = events.get_or<std::string>("order", "");
				const bool castEnded = agent->GetLuaThread() == nullptr && events.get_or("castEnded", 0) == 1;
				const bool modifierEnded = modifiers.Get(modifierId) == nullptr && events.get_or("modifierEnded", 0) == 1;
				Report("event-false-ends-cast-and-modifier", endedOrder == "cmcm" && castEnded && modifierEnded,
					"order=" + endedOrder + " cast=" + std::to_string(castEnded) + " modifier=" + std::to_string(modifierEnded));

				// Ended, so they hear no more.
				mGame.SendAbilityEvent(agent->GetId(), interrupt);
				const std::string afterOrder = events.get_or<std::string>("order", "");
				Report("ended-scripts-hear-no-more-events", afterOrder == "cmcm", "order=" + afterOrder);
			}

			// A cast that sends an event to its own agent and ends on it is running then, so it ends at
			// its next wait instead of going on (the client defers it, 0x9de9c0).
			void CheckCastEndedFromItselfEndsAtItsWait() {
				auto agent = Spawn();
				const auto castId = utils::hash_id("ModifierCheckSendsToItself");
				mLua.GetAbility(castId)->FindNumberedTick();

				RakNet::CombatData cast {};
				cast.abilityId = castId;
				cast.abilityRank = 1;
				mGame.UseAbility(agent, cast);
				Wait(200);

				sol::table events = mState["ModifierCheckEvents"];
				const bool sent = events.get_or("afterSend", false);
				const bool ended = events.get_or("selfEnded", false);
				const bool resumed = events.get_or("resumed", false);
				Report("cast-ended-from-itself-ends-at-its-wait", sent && ended && !resumed && agent->GetLuaThread() == nullptr,
					"sent=" + std::to_string(sent) + " ended=" + std::to_string(ended) + " resumed=" + std::to_string(resumed));
			}

			// A cast keeps the point it was cast at for its whole run, also after it first waits.
			void CheckCastKeepsItsTargetPoint() {
				auto agent = Spawn();
				const auto castId = utils::hash_id("ModifierCheckReadsTargetLater");
				mLua.GetAbility(castId)->FindNumberedTick();

				RakNet::CombatData cast {};
				cast.abilityId = castId;
				cast.abilityRank = 1;
				cast.cursorPosition = glm::vec3(12.5f, -7.25f, 3.f);
				mGame.UseAbility(agent, cast);
				Wait(200);

				sol::table events = mState["ModifierCheckEvents"];
				const float x = events.get_or("targetX", 0.f);
				const float y = events.get_or("targetY", 0.f);
				const float z = events.get_or("targetZ", 0.f);
				Report("cast-keeps-its-target-point", x == 12.5f && y == -7.25f && z == 3.f,
					std::format("read={},{},{}", x, y, z));
			}

			// A teleport raises BreakRoot before the object moves (0xa09b2c); TeleportAndFace raises
			// none. The game's EntangleModifier hears it but stays, as in the client: its numbered
			// HandleEvent drops the template's false.
			void CheckTeleportBreaksRoot() {
				auto agent = Spawn();
				sol::protected_function spid = mState["nUtil"]["SPID"];
				sol::protected_function breaksGuid = mState["ModifierCheckBreaksOnTeleportGuid"];
				const auto breaks = Request(agent, agent, breaksGuid());
				const auto entangle = Request(agent, agent, spid("EntangleModifier"));
				Wait(100);
				const auto& modifiers = mGame.GetModifiers().GetManager();
				const bool started = breaks != 0 && entangle != 0 && modifiers.Get(breaks) && modifiers.Get(entangle);

				const auto at = agent->GetPosition();
				sol::protected_function teleportAndFace = mState["nLocomotion"]["TeleportAndFace"];
				teleportAndFace(agent->GetId(), at.x + 1.f, at.y, at.z, 1.f, 0.f, 0.f);
				const bool keptByFace = modifiers.Get(breaks) != nullptr;

				sol::protected_function teleport = mState["nLocomotion"]["TeleportObject"];
				teleport(agent->GetId(), at.x + 2.f, at.y, at.z);
				const bool broken = modifiers.Get(breaks) == nullptr;
				const bool entangleStays = modifiers.Get(entangle) != nullptr;

				Report("teleport-breaks-root", started && keptByFace && broken && entangleStays,
					"started=" + std::to_string(started) + " keptByFace=" + std::to_string(keptByFace) +
					" broken=" + std::to_string(broken) + " entangleStays=" + std::to_string(entangleStays));
			}

			// The client's TeleportObject (0xa09a90) places the object and sends ObjectTeleport to every
			// client at once, the mover's own included (0xa20110). Its locomotion goal has to be the
			// destination too: a hero's own client also takes the next locomotion update (0x539900), and
			// one that still held the old spot kept heroes standing on the teleporter pad. A hero is
			// player-controlled, so MoveObject also sends it a LocomotionDataUpdate.
			void CheckTeleportMovesAndIsSent(bool playerControlled) {
				const char* name = playerControlled ? "teleport-moves-hero-and-is-sent" : "teleport-moves-and-is-sent";
				auto agent = Spawn();
				if (!agent || !agent->HasLocomotionData()) {
					Report(name, false, "no agent");
					return;
				}
				if (playerControlled) {
					agent->SetPlayerIndex(0);
				}

				const auto to = agent->GetPosition() + glm::vec3(5.f, -3.f, 0.f);
				mPackets->clear();
				sol::protected_function teleport = mState["nLocomotion"]["TeleportObject"];
				const auto traced = TraceWith({ std::format("TELEPORT object={} ", agent->GetId()) }, [&] {
					teleport(agent->GetId(), to.x, to.y, to.z);
				});
				if (playerControlled) {
					// A hero's teleport is traced as a walker's is, so a play test shows the pad, Blitz and
					// exit teleports without lining server.log up against the trace.
					const bool cause = traced.size() == 1 && traced[0].find("cause=TeleportObject") != std::string::npos;
					Report("hero-teleport-is-traced", cause, std::format("lines={}", traced.size()));
				}

				const bool placed = glm::distance(agent->GetPosition(), to) < 0.01f;
				const bool goal = glm::distance(agent->GetLocomotionData()->GetGoalPosition(), to) < 0.01f;
				const bool teleportSent = Saw("ObjectTeleport");
				const bool updateSent = !playerControlled || Saw("LocomotionDataUpdate");
				Report(name, placed && goal && teleportSent && updateSent,
					std::format("placed={} goal={} teleportSent={} updateSent={}", placed, goal, teleportSent, updateSent));

				// A player-controlled object left in the world changes the checks after this one.
				agent->SetPlayerIndex(0xFF);
				agent->MarkForDeletion();
			}

			// A mob that dies mid-walk is stopped where the client has it (ObjectPlayerMove 0x020), not
			// teleported to the server's spot: every corpse snapped across the floor.
			// The level's objectives run the game's own scripts (docs/objectives.md), and its end leaves
			// LevelExitPoint's gambit shut unless EXIT_CIRCLE is on. One pass, in play order: the level can
			// only end once.
			void CheckLevelObjectivesAndEnd() {
				auto* objectives = mGame.GetLevelObjectives();
				auto* exits = mGame.GetLevelExit();
				if (!objectives || !exits) {
					Report("objectives-start-from-scripts", false, "no objectives");
					return;
				}
				const auto& system = objectives->GetSystem();
				const auto finish = utils::hash_id("FinishLevelQuickly");
				const auto monsters = utils::hash_id("DefeatAllMonsters");
				const auto obelisks = utils::hash_id("TouchAllObelisks");
				const auto healthObelisks = utils::hash_id("DontUseHealthObelisks");
				const auto stayAlive = utils::hash_id("StayAlive");

				// Three boss obelisks and two health obelisks, as zelems_1_Obelisk_1 places them.
				const auto interactable = [this](const char* ability) {
					auto object = Spawn();
					if (object) {
						const auto& data = object->CreateInteractableData();
						data->SetAbility(utils::hash_id(ability));
						data->SetUsesAllowed(1);
						data->SetTimesUsed(0);
					}
					return object;
				};
				std::vector<Game::ObjectPtr> placed;
				for (int i = 0; i < 3; ++i) {
					placed.push_back(interactable("InteractWithObelisk"));
				}
				for (int i = 0; i < 2; ++i) {
					placed.push_back(interactable("InteractHealthObelisk"));
				}

				// TouchAllObelisks counts its obelisks in Init only because an objective's private table
				// is nil until it makes one (0x9ff350); with a table always there it stays nil and fails.
				mGame.StartLevelClock();
				mPackets->clear();
				mGame.StartObjectives({ "FinishLevelQuickly", "DefeatAllMonsters", "TouchAllObelisks", "DontUseHealthObelisks", "StayAlive" });
				const auto running = system.GetRunning().size();
				const auto total = system.GetInt(obelisks, 0, 1);
				const auto left = system.GetInt(obelisks, 3, 2);
				const auto healthTotal = system.GetInt(healthObelisks, 0, 1);
				const auto goal = system.GetInt(monsters, 0, 1);
				// Init sends nothing: every 1-1 Init writes with send false.
				const bool quiet = !Saw("ObjectiveUpdated");
				Report("objectives-start-from-scripts", running == 5 && total == 3 && left == 3 && healthTotal == 2 && goal == 95 && quiet,
					std::format("running={} obelisks={} left={} healthObelisks={} goal={} quiet={}", running, total, left, healthTotal, goal, quiet));

				// A touch, as InteractWithObelisk raises it: counted once, then the obelisk has no uses left.
				sol::protected_function touch = mState["ModifierCheckTouchObelisk"];
				mPackets->clear();
				touch(placed[0]->GetId());
				const auto touched = system.GetInt(obelisks, 0, 0);
				const auto leftAfter = system.GetInt(obelisks, 2, 2);
				const bool shown = Saw("ObjectiveUpdated");
				const bool usedUp = !placed[0]->HasInteractableUsesLeft();
				touch(placed[0]->GetId());
				const auto touchedAgain = system.GetInt(obelisks, 0, 0);
				Report("obelisk-touch-counts-once", touched == 1 && leftAfter == 2 && shown && usedUp && touchedAgain == 1,
					std::format("touched={} left={} shown={} usedUp={} again={}", touched, leftAfter, shown, usedUp, touchedAgain));

				// A hero's death is StayAlive's (Death: GUID 1 the dead), with its player's slot sent.
				auto hero = Spawn();
				hero->SetPlayerIndex(0);
				mPackets->clear();
				hero->Kill();
				const auto deaths = system.GetInt(stayAlive, 0, 0);
				const auto others = system.GetInt(stayAlive, 1, 0);
				const bool deathSent = Saw("ObjectiveUpdated");
				Report("hero-death-counts-for-stay-alive", deaths == 1 && others == 0 && deathSent,
					std::format("deaths={} otherPlayer={} sent={}", deaths, others, deathSent));

				// Kill percent over the director's spawns: one of two killed, reported at the 25 % step.
				auto first = Spawn();
				auto second = Spawn();
				mGame.GetKillTally().AddSpawn(first->GetId());
				mGame.GetKillTally().AddSpawn(second->GetId());
				first->Kill();
				const auto fraction = mGame.GetKillTally().GetKillFraction();
				const auto reported = system.GetInt(monsters, 0, 0);
				Report("kill-percent-moves-defeat-all-monsters", fraction == 0.5f && reported == 25,
					std::format("fraction={} reported={}", fraction, reported));

				// A killed spawn a Zelem repair brings back (a heal that may resurrect) is alive again, and its
				// second death counts once more: 2 of 3, 1 of 3, then 2 of 3. It stayed counted as killed while
				// it fought again. Left at 2 of 3, which is still Bronze for the level's end below.
				auto revived = Spawn();
				auto& tally = mGame.GetKillTally();
				tally.AddSpawn(revived->GetId());
				revived->Kill();
				const auto killedBefore = tally.GetKilled();
				sol::protected_function repair = mState["nGameObject"]["HealDamage"];
				repair(false, revived->GetId(), 500.f, 0.f, 0, false, true);
				const bool backUp = revived->GetHealth() > 0;
				const auto killedAfter = tally.GetKilled();
				const auto aliveAfter = tally.GetAlive();
				revived->Kill();
				const auto killedAgain = tally.GetKilled();
				Report("revived-spawn-is-not-counted-killed",
					killedBefore == 2 && backUp && killedAfter == 1 && aliveAfter == 2 && killedAgain == 2,
					std::format("killedBefore={} backUp={} killedAfter={} aliveAfter={} killedAgain={}", killedBefore, backUp,
						killedAfter, aliveAfter, killedAgain));

				// The boss's death tells the client (DirectorState) and leaves the exit shut: the shipped
				// Condition_BossDead.lua answers false, so LevelExitPoint's BeamOut never puts its circle down
				// (EXIT_CIRCLE off, the default; RETURN TO SHIP is the way out). The exit is never sent.
				const glm::vec3 exitAt { 941.f, 672.3f, 0.2f };
				auto exit = mGame.GetObjectManager().Create(utils::hash_id("LevelExitPoint.Noun"));
				if (!exit) {
					Report("exit-stays-closed-after-boss", false, "no exit");
					return;
				}
				exit->SetPosition(exitAt);
				exits->Add(exit);
				const auto bossDead = [&] {
					return mLua.GetConditions().Evaluate(utils::hash_id("BossDead"), {}, exit->GetId()).passed;
				};
				const auto findCircle = [&] {
					Game::ObjectPtr found;
					for (const auto& object : mGame.GetObjectManager().GetActiveObjects()) {
						const auto& noun = object->GetNoun();
						if (noun && noun->GetId() == utils::hash_id("BeamOutCircleEffect.Noun") && glm::distance(object->GetPosition(), exitAt) < 1.f) {
							found = object;
						}
					}
					return found;
				};
				const bool closedBefore = !bossDead();
				Wait(1100);
				const bool waitedBefore = !exits->HasCast();

				auto boss = Spawn();
				mGame.SetBossId(boss->GetId());
				mPackets->clear();
				boss->Kill();
				Wait(1100);
				// DirectorState goes out with the hordes' on the next update (Instance::UpdateEncounters).
				const bool told = Saw("DirectorState") && mGame.GetDirectorState().bossComplete;
				const bool shut = !bossDead();
				const bool castShut = exits->HasCast();
				const bool circleShut = findCircle() != nullptr;
				const bool hidden = !exit->IsCreated();
				Report("exit-stays-closed-after-boss", closedBefore && waitedBefore && told && shut && !castShut && !circleShut && hidden,
					std::format("closedBefore={} waitedBefore={} told={} bossDeadCondition={} cast={} circle={} hidden={}",
						closedBefore, waitedBefore, told, !shut, castShut, circleShut, hidden));

				// EXIT_CIRCLE on (INFERRED behaviour, for play tests): the engine answers BossDead from the
				// boss flag, and LevelExitPoint's BeamOut puts its circle down at the exit.
				const auto exitCircleKey = Game::Config::Get(Game::ConfigKey::CONFIG_EXIT_CIRCLE);
				Game::Config::Set(Game::ConfigKey::CONFIG_EXIT_CIRCLE, "true");
				mLua.SetExitOpensOnBossDeath(true);
				Wait(1100);
				const bool open = bossDead();
				const bool cast = exits->HasCast();
				const auto circle = findCircle();
				Game::Config::Set(Game::ConfigKey::CONFIG_EXIT_CIRCLE, exitCircleKey);
				mLua.SetExitOpensOnBossDeath(Game::Config::GetBool(Game::ConfigKey::CONFIG_EXIT_CIRCLE));
				Report("exit-circle-opens-when-switched-on", open && cast && circle && !exit->IsCreated(),
					std::format("open={} cast={} circle={} hidden={}", open, cast, circle != nullptr, !exit->IsCreated()));

				// BeamOut's modifier on a hero in the circle: it holds still, plays the beam-out and leaves the
				// world (nGameObject.UndeployPlayerObject) half a second later.
				auto leaving = Spawn();
				leaving->SetPlayerIndex(0);
				const auto beamOut = Request(leaving, exit, utils::hash_id("BeamOutModifier"));
				Wait(800);
				const bool held = leaving->GetAttributeValue(Game::AttributeType::Immobilized) > 0;
				const bool gone = !leaving->IsVisible() && leaving->IsInSquadReserve();
				Report("beam-out-modifier-undeploys-the-hero", beamOut != 0 && held && gone,
					std::format("modifier={} held={} gone={}", beamOut, held, gone));

				// LevelComplete: the clock stops, every objective is scored, and the client is sent the
				// medals and then on to the vote.
				mPackets->clear();
				auto completeBytes = std::make_shared<std::vector<uint8_t>>();
				mGame.ObservePacketBytes([completeBytes](uint8_t id, const std::vector<uint8_t>& bytes) {
					if (id == static_cast<uint8_t>(RakNet::PacketID::ObjectivesComplete)) {
						*completeBytes = bytes;
					}
				});
				sol::protected_function complete = mState["nGameSimulator"]["LevelComplete"];
				complete();
				mGame.ObservePacketBytes(nullptr);
				const auto stoppedAt = mGame.GetObjectiveTimeMs();
				Wait(100);
				const bool stopped = mGame.GetObjectiveTimeMs() == stoppedAt;
				const bool medalsSent = Saw("ObjectivesComplete");
				const bool vote = Saw("ChainGameMsgs");
				const auto medal = [&system](uint32_t id) {
					return static_cast<uint32_t>(system.GetState(id, 0));
				};
				// Gold (4) inside ten minutes; Bronze (2) at half the spawns killed; Bronze for one obelisk
				// of three; Gold for no health obelisk used; Silver (3) for one death.
				const bool medals = medal(finish) == 4 && medal(monsters) == 2 && medal(obelisks) == 2 && medal(healthObelisks) == 4 && medal(stayAlive) == 3;
				Report("level-complete-scores-and-goes-to-vote", stopped && medalsSent && vote && medals && mGame.GetLevelEnd().IsOver(),
					std::format("stopped={} medalsSent={} vote={} medals={},{},{},{},{}", stopped, medalsSent, vote,
						medal(finish), medal(monsters), medal(obelisks), medal(healthObelisks), medal(stayAlive)));

				// ObjectivesComplete ends with four bytes per player; the vote's end-of-level panel shows the
				// last three as that player's medal columns (0x43ed00). Player 0 won 2 gold, 1 silver and
				// 2 bronze above. They were sent as zeros, so every row showed 0 medals.
				std::string resultBytes;
				std::array<uint8_t, Game::ObjectivePackets::resultBytesPerPlayer> playerZero {};
				if (completeBytes->size() >= Game::ObjectivePackets::resultBytes) {
					const auto results = completeBytes->end() - Game::ObjectivePackets::resultBytes;
					std::copy(results, results + playerZero.size(), playerZero.begin());
					for (auto it = results; it != completeBytes->end(); ++it) {
						resultBytes += std::format("{}{}", it == results ? "" : ",", *it);
					}
				}
				Report("vote-panel-gets-each-players-medals", playerZero == std::array<uint8_t, 4> { 0, 2, 1, 2 },
					std::format("resultBytes={}", resultBytes));

				// This exit's BeamOut still waits for heroes at its circle, which is where the boss arena's
				// own exit stands; ending it (its Deactivate deletes the circle) keeps it from taking the
				// hero of the boss arena check.
				for (const auto& entry : mLua.GetRunningCasts().Of(exit->GetId())) {
					mLua.EndCast(entry.thread);
				}
				if (circle) {
					circle->MarkForDeletion();
				}
				for (const auto& object : placed) {
					object->MarkForDeletion();
				}
				for (const auto& object : { hero, first, second, revived, boss, leaving, exit }) {
					object->MarkForDeletion();
				}
			}

			// The objective packets are built as raw little-endian bytes (objectivepackets.h) and copied into
			// the stream; the server's own Write must give the same order. The cash-out goes as 0xAB, its
			// subtype and 712 bytes (0x4499d0).
			// ChainPlayerMsgs subtype 4 is the client's cash-out state asking for the data (0x449850), after
			// subtype 2 has put the server's client in ChainCashOut. Setting that state again was refused and
			// logged "Invalid state change from ChainCashOut to ChainCashOut"; the answer must still go.
			void CheckCashOutRequestKeepsState() {
				const auto client = mGame.GetServer().GetClient(uint8_t { 0 });
				if (!client) {
					Report("cash-out-request-keeps-state", false, "no client");
					return;
				}
				const auto stateBefore = client->GetGameState();
				client->SetGameState(GameState::Login);
				client->SetGameState(GameState::ChainVoting);
				const bool inCashOut = client->SetGameState(GameState::ChainCashOut);

				const auto sentBefore = std::count(mPackets->begin(), mPackets->end(), "ChainCashOutMsgs");
				std::ostringstream log;
				auto* const coutBuffer = std::cout.rdbuf(log.rdbuf());
				mGame.GetServer().OnCashOutRequest(client);
				std::cout.rdbuf(coutBuffer);
				const auto sent = std::count(mPackets->begin(), mPackets->end(), "ChainCashOutMsgs") - sentBefore;
				const bool stillCashOut = client->GetGameState() == GameState::ChainCashOut;
				const bool invalidLogged = log.str().find("Invalid state change") != std::string::npos;

				client->SetGameState(GameState::Login);
				client->SetGameState(stateBefore);
				Report("cash-out-request-keeps-state", inCashOut && stillCashOut && sent == 1 && !invalidLogged,
					std::format("inCashOut={} stillCashOut={} sent={} invalidLogged={}", inCashOut, stillCashOut, sent, invalidLogged));
			}

			void CheckLevelPacketLayouts() {
				Game::ObjectiveRecord record;
				record.id = 0x61c07561;
				const auto bytes = Game::ObjectivePackets::Add(record);
				RakNet::BitStream written(8);
				RakNet::Write<uint32_t>(written, record.id);
				const auto* data = reinterpret_cast<const uint8_t*>(written.GetData());
				const bool sameOrder = written.GetNumberOfBytesUsed() == 4 && std::equal(bytes.begin(), bytes.begin() + 4, data);

				RakNet::BitStream cashOut(8);
				cashOut.Write(RakNet::PacketID::ChainCashOutMsgs);
				RakNet::Write<uint8_t>(cashOut, 0);
				mGame.GetCashOutData().WriteTo(cashOut);
				const auto cashOutBytes = cashOut.GetNumberOfBytesUsed();
				Report("level-packets-have-the-client-layout", sameOrder && cashOutBytes == 1 + 1 + 712,
					std::format("sameOrder={} cashOutBytes={}", sameOrder, cashOutBytes));

				// The cash-out block is written whole: RakNet never zeroes a stream's new space, and the bytes
				// WriteTo skipped went out as old memory, which the client read as XP before and after
				// (0x14/0x24), the player's presence (roll 0's rigblock at 0x90, 0x407ec9) and the item
				// records (0x406c90). Written into a stream that already holds 0xCD, the padding (0x88-0x8f
				// and the last 8 bytes of each 0x24 record) must come out 0. CompleteLevel ran above, so
				// player 0 must be there with DNA as an int (not float 50.0), XP the client's level table
				// can hold (at most 2,410,500; 0x9cea00 calls anything above level 1) and four items.
				{
					RakNet::BitStream dirty(8);
					const std::vector<char> fill(2 + 0x2C8 + 16, static_cast<char>(0xCD));
					dirty.Write(fill.data(), static_cast<unsigned int>(fill.size()));
					dirty.SetWriteOffset(0);
					dirty.Write(RakNet::PacketID::ChainCashOutMsgs);
					RakNet::Write<uint8_t>(dirty, 0);
					mGame.GetCashOutData().WriteTo(dirty);
					const auto* block = reinterpret_cast<const uint8_t*>(dirty.GetData()) + 2;
					const auto dword = [block](size_t offset) {
						uint32_t value = 0;
						std::memcpy(&value, block + offset, sizeof(value));
						return value;
					};
					size_t staleBytes = 0;
					for (size_t i = 0x88; i < 0x90; ++i) {
						staleBytes += block[i] != 0;
					}
					for (size_t record = 0; record < 15; ++record) {
						for (size_t i = 0x1c; i < 0x24; ++i) {
							staleBytes += block[0x90 + 0x24 * record + i] != 0;
						}
					}
					const auto dna = dword(0x04);
					const auto xpBefore = dword(0x14);
					const auto xpAfter = dword(0x24);
					size_t items = 0;
					bool rollsInRange = true;
					for (size_t slot = 0; slot < 4; ++slot) {
						items += dword(0x90 + 0x24 * slot) != 0;
						const auto roll = dword(0x90 + 0x24 * slot + 0x18);
						const auto rarity = dword(0x90 + 0x24 * slot + 0x14);
						rollsInRange = rollsInRange && roll >= 1 && roll <= 100 && rarity <= 6;
					}
					Report("cash-out-block-is-whole-and-sane",
						staleBytes == 0 && dna == 50 && xpBefore <= 2410500 && xpAfter <= 2410500 && xpBefore <= xpAfter &&
							items == 4 && rollsInRange,
						std::format("staleBytes={} dna={:#x} xpBefore={} xpAfter={} items={} rollsInRange={}", staleBytes, dna,
							xpBefore, xpAfter, items, rollsInRange));
				}

				// The vote's end-of-level panel names row p after the player whose index is at 0x75+0x19p of
				// the vote data, and reads that row's kills at 0x76+0x19p (0x43e9a0). The index went last in
				// each row, at the next row's index byte, so row 1 was named after player 0. Both row paths
				// are read: the level's own results, and the stand-in rows (10+10p kills) sent when there
				// are none, as on the BeamOut path with LEVEL_END off.
				const auto readRows = [](const RakNet::ChainVoteData& vote, uint32_t firstKills, uint32_t killStep,
					std::string& rowsSeen) {
					RakNet::BitStream voteData(8);
					vote.WriteTo(voteData);
					const auto* voteBytes = reinterpret_cast<const uint8_t*>(voteData.GetData());
					bool rowsNamed = voteData.GetNumberOfBitsAllocated() >= 0x151 * 8;
					for (uint32_t p = 0; p < 4 && rowsNamed; ++p) {
						const uint8_t index = voteBytes[0x75 + 0x19 * p];
						uint32_t kills = 0;
						std::memcpy(&kills, voteBytes + 0x76 + 0x19 * p, sizeof(kills));
						rowsSeen += std::format(" {}:{}", index, kills);
						rowsNamed = index == p && kills == firstKills + killStep * p;
					}
					return rowsNamed;
				};

				RakNet::ChainVoteData vote;
				vote.SetCompleted(true);
				std::array<RakNet::PlanetData, 4> rows {};
				for (uint32_t p = 0; p < rows.size(); ++p) {
					rows[p].kills = 100 + p;
				}
				vote.SetLevelResults(rows);
				std::string rowsSeen;
				const bool resultRowsNamed = readRows(vote, 100, 1, rowsSeen);

				RakNet::ChainVoteData standIn;
				standIn.SetCompleted(true);
				std::string standInSeen;
				const bool standInRowsNamed = readRows(standIn, 10, 10, standInSeen);

				Report("vote-rows-name-their-player", resultRowsNamed && standInRowsNamed,
					std::format("results index:kills{} stand-in index:kills{}", rowsSeen, standInSeen));
			}

			void CheckDeathStopsWithoutTeleport() {
				auto agent = Spawn();
				if (!agent || !agent->HasLocomotionData()) {
					Report("death-stops-without-teleport", false, "no agent");
					return;
				}

				const auto& locomotion = agent->GetLocomotionData();
				locomotion->SetGoalPosition(agent->GetPosition() + glm::vec3(20.f, 0.f, 0.f));
				mGame.MoveObject(agent, *locomotion);
				Wait(100);

				mPackets->clear();
				agent->Kill();
				Wait(60);
				const bool stopSent = Saw("ObjectPlayerMove");
				const bool teleportSent = Saw("ObjectTeleport");
				const bool stopped = (locomotion->GetGoalFlags() & 0x020) != 0;
				Report("death-stops-without-teleport", stopSent && !teleportSent && stopped,
					std::format("stopSent={} teleportSent={} stopped={}", stopSent, teleportSent, stopped));
				agent->MarkForDeletion();
			}

			// Runs something and gives the trace lines it wrote about one object.
			std::vector<std::string> TraceOf(const Game::ObjectPtr& object, const std::function<void()>& run) {
				auto lines = std::make_shared<std::vector<std::string>>();
				const auto tag = std::format("object={} ", object->GetId());
				mLua.SetTraceObserver([lines, tag](const std::string& line) {
					if (line.find(tag) != std::string::npos) {
						lines->push_back(line);
					}
				});
				run();
				mLua.SetTraceObserver(nullptr);
				return *lines;
			}

			static size_t CountLines(const std::vector<std::string>& lines, std::string_view prefix) {
				return std::count_if(lines.begin(), lines.end(), [prefix](const std::string& line) { return line.starts_with(prefix); });
			}

			// A mob's client walks it at (InCombat ? CombatSpeed 12 : NonCombatSpeed 11) * (1 + 48)
			// (0x9e49d0), so the create must carry both speeds, as Darkspin's spawns do (spawn.go).
			// The AttributeDataUpdate right after the create sends every attribute set so far.
			void CheckCreateSendsWalkSpeeds() {
				using Game::AttributeType;
				mPackets->clear();
				auto agent = Spawn();
				if (!agent || !agent->GetAttributeData()) {
					Report("create-sends-walk-speeds", false, "no agent");
					return;
				}
				Wait(100);
				const auto& bits = agent->GetAttributeData()->GetDataBits();
				const float nonCombat = agent->GetAttributeValue(AttributeType::NonCombatSpeed);
				const float combat = agent->GetAttributeValue(AttributeType::CombatSpeed);
				const bool marked = bits.test(static_cast<size_t>(AttributeType::NonCombatSpeed)) &&
					bits.test(static_cast<size_t>(AttributeType::CombatSpeed));
				const bool sent = Saw("ObjectCreate") && Saw("AttributeDataUpdate");
				Report("create-sends-walk-speeds", nonCombat > 0 && combat > 0 && marked && sent,
					std::format("nonCombat={} combat={} marked={} sent={}", nonCombat, combat, marked, sent));
				agent->MarkForDeletion();
			}

			// The server walks an NPC as its client does, rather than putting it on its goal at once
			// (from there it cast up to 20 units from where its client had it). After 500 ms it is on its
			// line, as far along as its speed took it, and no ObjectUpdate carries its position.
			void CheckWalkerStaysOnItsLine() {
				auto agent = Spawn();
				if (!agent || !agent->HasLocomotionData()) {
					Report("walker-stays-on-its-line", false, "no agent");
					return;
				}
				Wait(100);

				const auto& locomotion = agent->GetLocomotionData();
				const auto from = agent->GetPosition();
				const auto to = from + glm::vec3(20.f, 0.f, 0.f);
				const float speed = agent->GetWalkSpeed();
				mPackets->clear();
				const auto started = utils::get_milliseconds();
				locomotion->SetGoalPosition(to);
				mGame.MoveObject(agent, *locomotion);
				Wait(500);
				const float seconds = static_cast<float>(utils::get_milliseconds() - started) / 1000.f;

				const auto at = agent->GetPosition();
				const float offLine = std::abs(at.y - from.y) + std::abs(at.z - from.z);
				const float walked = at.x - from.x;
				// Within 100 ms of the time it had: the last update may be up to a tick (50 ms) behind.
				const bool onLine = offLine < 0.01f && std::abs(walked - speed * seconds) <= speed * 0.1f;
				const bool notAtGoal = glm::distance(at, to) > 10.f && locomotion->IsWalking();
				const bool told = Saw("ObjectPlayerMove") && Saw("LocomotionDataUnreliableUpdate");
				const bool noPosition = !Saw("ObjectUpdate") && !Saw("ObjectTeleport");
				Report("walker-stays-on-its-line", speed > 0 && onLine && notAtGoal && told && noPosition,
					std::format("speed={:.2f} seconds={:.2f} walked={:.2f} offLine={:.3f} left={:.2f} told={} noPosition={}",
						speed, seconds, walked, offLine, locomotion->GetWalkDistanceLeft(), told, noPosition));
				agent->MarkForDeletion();
			}

			// A mob after a target that keeps walking gets one ObjectPlayerMove, then only partial goals
			// (0x95): a stream of whole commands stalled the client's mover. Its goal moves with the
			// target instead of spinning around it (docs/sync.md cause 1). Pursued as AI::Pursue does it:
			// the Pursuit's goal, a walk to it, MoveObject.
			void CheckMobPursuitSendsOneCommand() {
				auto agent = Spawn();
				auto target = Spawn();
				if (!agent || !target || !agent->HasLocomotionData()) {
					Report("mob-pursuit-sends-one-command", false, "no agent");
					return;
				}
				target->SetPosition(agent->GetPosition() + glm::vec3(30.f, 0.f, 0.f));
				Wait(100);

				const auto& locomotion = agent->GetLocomotionData();
				const float distance = agent->GetFootprintRadius() + target->GetFootprintRadius() + 1.12f;
				Game::Pursuit pursuit;
				size_t sent = 0;
				float worstHop = 0.f;
				glm::vec3 lastGoal {};
				glm::vec3 lastTarget {};
				const auto lines = TraceOf(agent, [&] {
					for (int step = 0; step < 8; ++step) {
						const auto& targetAt = target->GetPosition();
						const auto goal = pursuit.Next(target->GetId(), agent->GetPosition(), targetAt, distance, 0.f,
							locomotion->IsWalking(), mGame.GetTime());
						if (goal) {
							// How much further the goal hopped than the target walked.
							if (sent > 0) {
								const float hop = glm::length(glm::vec2(*goal - lastGoal));
								const float walked = glm::length(glm::vec2(targetAt - lastTarget));
								worstHop = std::max(worstHop, hop - walked);
							}
							lastGoal = *goal;
							lastTarget = targetAt;
							++sent;
							locomotion->SetGoalPosition(*goal);
							mGame.MoveObject(agent, *locomotion);
						}
						Wait(260);
						// The target walks sideways at about 4 units a second, faster than the mob.
						target->SetPositionSimulated(target->GetPosition() + glm::vec3(0.f, 1.f, 0.f));
					}
				});

				const auto commands = CountLines(lines, "COMMAND ");
				const auto partials = CountLines(lines, "PARTIAL ");
				Report("mob-pursuit-sends-one-command", sent >= 4 && commands == 1 && partials >= 3 && worstHop < 0.5f,
					std::format("pursuits={} commands={} partials={} worstHop={:.2f}", sent, commands, partials, worstHop));
				agent->MarkForDeletion();
				target->MarkForDeletion();
			}

			// A hero's summon out of reach of an enemy walks up to it (AI::Pursue, through its gambits)
			// and casts as soon as the server has walked it into reach, on its way there. It used to be
			// put on its goal at once and wait for its client's walk; mobs did the same with AI_MOBS on.
			void CheckSummonPursuitCastsInReach() {
				// Tork's pet: PetTargeting picks an enemy in the circle around its owner, and its attack bites.
				auto hero = Spawn();
				auto summon = mGame.GetObjectManager().Create(utils::hash_id(petNounName));
				auto enemy = Spawn();
				if (!hero || !summon || !enemy || !summon->HasLocomotionData()) {
					Report("summon-pursuit-casts-in-reach", false, "no agent");
					return;
				}
				// Away from the origin, where other checks' creatures may still stand (the pet bit one).
				const glm::vec3 base(400.f, -400.f, 0.f);
				hero->SetPosition(base);
				hero->SetPlayerIndex(0);
				hero->SetTeam(1);
				summon->SetTeam(1);
				summon->SetPosition(base + glm::vec3(2.f, 0.f, 0.f));
				summon->SetOwnerObject(hero);
				enemy->SetTeam(2);
				// Well out of the bite, inside the pet's circle of 18 around its owner.
				enemy->SetPosition(base + glm::vec3(12.f, 0.f, 0.f));
				const auto start = summon->GetPosition();

				bool pursued = false;
				bool reached = false;
				float gapAtCast = -100.f;
				float rangeAtCast = -1.f;
				float leftAtCast = -1.f;
				const auto tag = std::format("object={} ", summon->GetId());
				mLua.SetTraceObserver([&](const std::string& line) {
					if (line.find(tag) == std::string::npos) {
						return;
					}
					if (line.starts_with("PURSUIT ")) {
						pursued = true;
					} else if (line.starts_with("REACH ") && pursued && !reached) {
						reached = true;
						const auto at = line.find("gap=");
						gapAtCast = at != std::string::npos ? std::stof(line.substr(at + 4)) : -100.f;
						const auto range = line.find("range=");
						rangeAtCast = range != std::string::npos ? std::stof(line.substr(range + 6)) : -1.f;
						leftAtCast = summon->GetLocomotionData()->GetWalkDistanceLeft();
					}
				});
				for (int waited = 0; waited < 3000 && !reached; waited += 100) {
					Wait(100);
				}
				mLua.SetTraceObserver(nullptr);
				const float walked = glm::length(glm::vec2(summon->GetPosition() - start));

				// The bite runs to its end before the three go: its script read the enemy after a wait,
				// and found nothing (FindBestTargetInArc failed in the report).
				for (int waited = 0; waited < 3000 && summon->GetLuaThread(); waited += 100) {
					Wait(100);
				}
				// In reach where the server has it (the gap the cast was judged by), after walking up.
				Report("summon-pursuit-casts-in-reach", pursued && reached && gapAtCast <= rangeAtCast && walked > 1.f,
					std::format("pursued={} cast={} gap={:.2f} range={:.2f} walked={:.2f} walkLeft={:.2f}", pursued, reached, gapAtCast,
						rangeAtCast, walked, leftAtCast));

				hero->SetPlayerIndex(0xFF);
				hero->MarkForDeletion();
				summon->MarkForDeletion();
				enemy->MarkForDeletion();
			}

			// A walker's turn (CombatIdle's nLocomotion.TurnToFace) reaches its clients as ObjectPlayerMove
			// 0x042 with a facing of length 1 and the point to face (0x9e6400 faces +0x1ac for 0x040). It
			// ends the walk where the server has it, and the partial goal goes there too: without 0x020
			// the clients walk a creature on to its partial goal every frame (0x9ea1a0).
			void CheckTurnIsSent() {
				auto agent = Spawn();
				if (!agent || !agent->HasLocomotionData()) {
					Report("turn-sends-player-move-0x42", false, "no agent");
					return;
				}
				Wait(100);

				const auto& locomotion = agent->GetLocomotionData();
				locomotion->SetGoalPosition(agent->GetPosition() + glm::vec3(20.f, 0.f, 0.f));
				mGame.MoveObject(agent, *locomotion);
				Wait(300);

				mPackets->clear();
				glm::vec3 turnedAt {};
				const auto lines = TraceOf(agent, [&] {
					const auto point = agent->GetPosition() + glm::vec3(0.f, 20.f, 0.f);
					sol::protected_function turn = mState["nLocomotion"]["TurnToFace"];
					turn(agent->GetId(), point.x, point.y, point.z);
					// Where the turn ended the walk: the walk went on to the moment of the turn first, not
					// only to the last update.
					turnedAt = agent->GetPosition();
					Wait(200);
				});

				const auto command = std::find_if(lines.begin(), lines.end(), [](const std::string& line) {
					return line.starts_with("COMMAND ") && line.find("flags=0x042") != std::string::npos;
				});
				const auto& facing = locomotion->GetFacing();
				const bool facingUp = std::abs(glm::length(facing) - 1.f) < 0.001f && facing.y > 0.999f;
				const bool stayed = !locomotion->IsWalking() && glm::distance(agent->GetPosition(), turnedAt) < 0.01f;
				const auto& partial = locomotion->GetSends().GetLastPartial();
				const bool partialThere = partial && glm::distance(*partial, turnedAt) < 0.01f;
				const bool sent = command != lines.end() && Saw("ObjectPlayerMove");
				Report("turn-sends-player-move-0x42", sent && facingUp && stayed && partialThere,
					std::format("sent={} facing={:.2f},{:.2f} stayed={} partialThere={}", sent, facing.x, facing.y, stayed, partialThere));
				agent->MarkForDeletion();
			}

			// The x, y, z after "at=" in a trace line.
			static std::optional<glm::vec3> TracedPointAt(const std::string& line) {
				const auto at = line.find(" at=");
				glm::vec3 point;
				if (at == std::string::npos || std::sscanf(line.c_str() + at + 4, "%f,%f,%f", &point.x, &point.y, &point.z) != 3) {
					return std::nullopt;
				}
				return point;
			}

			// On zelems_1's navmesh an NPC walks around what stands between it and its goal, as its
			// client's mover does (docs/sync.md, item 7): every position the server has it at, and every
			// partial goal its clients walk to, is on the mesh, while the straight line leaves it. The
			// spots are walks from the play traces (tests/navmesh_test.cpp). The check level has no mesh
			// of its own, so this one is loaded for the check and taken away after.
			void CheckWalkerGoesAroundWall() {
				const auto mesh = Game::Level::LoadNavMesh("zelems_1");
				auto agent = Spawn();
				if (!mesh || !agent || !agent->HasLocomotionData()) {
					Report("walker-goes-around-wall", false, mesh ? "no agent" : "no zelems_1 navmesh in data/serverdata/navmesh");
					if (agent) {
						agent->MarkForDeletion();
					}
					return;
				}

				const uint32_t layer = mesh->LayerForRadius(agent->GetFootprintRadius());
				const std::pair<glm::vec3, glm::vec3> walks[] = {
					{ { -174.9f, 70.6f, 0 }, { -167.4f, 73.7f, 0 } },
					{ { -184.5f, -59.3f, 0 }, { -164.6f, -66.7f, 0 } },
					{ { -160.5f, -84.0f, 0 }, { -151.5f, -85.9f, 0 } },
					{ { -189.5f, -50.5f, 0 }, { -175.5f, -66.7f, 0 } },
				};
				// The walk whose straight line leaves the agent's layer, with the longest way around.
				glm::vec3 from {}, to {};
				float bestRatio = 1.05f;
				for (const auto& [start, goal] : walks) {
					const auto path = mesh->FindPath(start, goal, layer);
					const float straight = glm::length(glm::vec2(goal - start));
					if (path.size() < 3 || straight <= 0 || mesh->WalkLine(start, goal, layer).reachedEnd) {
						continue;
					}
					const float ratio = Game::NavMesh::PathLength(path) / straight;
					if (ratio > bestRatio) {
						bestRatio = ratio;
						from = path.front();
						to = path.back();
					}
				}
				if (bestRatio <= 1.05f) {
					Report("walker-goes-around-wall", false, std::format("no walk on layer {} goes around anything", layer));
					agent->MarkForDeletion();
					return;
				}

				// Quicker than a Hybrid walks, so the check takes a few seconds.
				agent->SetAttributeValue(Game::AttributeType::NonCombatSpeed, 6.f);
				mGame.SetNavMesh(mesh);
				agent->SetPosition(from);
				Wait(100);

				const auto& locomotion = agent->GetLocomotionData();
				bool onMesh = true;
				float offLine = 0.f;
				float worstOff = 0.f;
				int samples = 0;
				const auto offStraight = [&](const glm::vec3& point) {
					const glm::vec2 leg(to - from);
					const float t = std::clamp(glm::dot(glm::vec2(point - from), leg) / glm::dot(leg, leg), 0.f, 1.f);
					return glm::length(glm::vec2(point - from) - leg * t);
				};
				const auto lines = TraceOf(agent, [&] {
					locomotion->SetGoalPosition(to);
					mGame.MoveObject(agent, *locomotion);
					for (int waited = 0; waited < 10000 && locomotion->IsWalking(); waited += 100) {
						Wait(100);
						const auto& at = agent->GetPosition();
						const auto found = mesh->Locate(at, layer, 0.05f);
						worstOff = std::max(worstOff, found ? found->distance : 99.f);
						onMesh = onMesh && found.has_value();
						offLine = std::max(offLine, offStraight(at));
						++samples;
					}
				});
				mGame.SetNavMesh(nullptr);

				bool partialsOnMesh = true;
				size_t partials = 0;
				for (const auto& line : lines) {
					if (line.starts_with("PARTIAL ")) {
						const auto point = TracedPointAt(line);
						partialsOnMesh = partialsOnMesh && point && mesh->Locate(*point, layer, 0.05f).has_value();
						++partials;
					}
				}
				const auto nav = std::find_if(lines.begin(), lines.end(), [](const std::string& line) { return line.starts_with("NAV "); });
				const bool routed = nav != lines.end() && nav->find("route=mesh") != std::string::npos;
				const bool arrived = !locomotion->IsWalking() && glm::length(glm::vec2(agent->GetPosition() - to)) < 0.1f;
				const auto commands = CountLines(lines, "COMMAND ");
				// Around: at some point more than a unit off the straight line, which leaves the mesh. The
				// partial goals go corner by corner (a leg shorter than the lookahead gives the next corner).
				Report("walker-goes-around-wall", routed && onMesh && partialsOnMesh && arrived && offLine > 1.f && commands == 1 && partials >= 2,
					std::format("layer={} ratio={:.2f} routed={} samples={} onMesh={} worstOff={:.3f} offLine={:.2f} partials={} onMesh={} commands={} arrived={}",
						layer, bestRatio, routed, samples, onMesh, worstOff, offLine, partials, partialsOnMesh, commands, arrived));
				agent->MarkForDeletion();
			}

			// The nLocomotion queries answer on the mesh: a random point (global.lua's wander point goes
			// through GetClosestPosition) lands on the agent's layer, and a point in no walkable place
			// is not reachable. Without a mesh they give the point back, as before.
			void CheckNavQueriesUseMesh() {
				const auto mesh = Game::Level::LoadNavMesh("zelems_1");
				auto agent = Spawn();
				if (!mesh || !agent) {
					Report("nav-queries-use-mesh", false, mesh ? "no agent" : "no zelems_1 navmesh in data/serverdata/navmesh");
					if (agent) {
						agent->MarkForDeletion();
					}
					return;
				}

				const uint32_t layer = mesh->LayerForRadius(agent->GetFootprintRadius());
				const glm::vec3 standing = *mesh->Project({ -174.9f, 70.6f, 0 }, layer, 10.f);
				agent->SetPositionSimulated(standing);
				// 30 units out in every direction, so at least one lands off the mesh.
				sol::protected_function closest = mState["nLocomotion"]["GetClosestPosition"];
				sol::protected_function reachable = mState["nLocomotion"]["IsPositionReachable"];
				mGame.SetNavMesh(mesh);
				bool allOnMesh = true;
				int moved = 0;
				for (int step = 0; step < 8; ++step) {
					const float angle = step * 0.785398f;
					const glm::vec3 point = standing + glm::vec3(std::cos(angle), std::sin(angle), 0.f) * 30.f;
					sol::protected_function_result result = closest(agent->GetId(), point.x, point.y, point.z);
					if (!result.valid() || result.return_count() != 3) {
						allOnMesh = false;
						continue;
					}
					const glm::vec3 answer(result.get<float>(0), result.get<float>(1), result.get<float>(2));
					allOnMesh = allOnMesh && mesh->Locate(answer, layer, 0.01f).has_value();
					moved += glm::distance(answer, point) > 0.1f ? 1 : 0;
				}
				sol::protected_function_result inVoid = reachable(agent->GetId(), standing.x + 500.f, standing.y, standing.z);
				const bool voidRefused = inVoid.valid() && !inVoid.get<bool>();
				mGame.SetNavMesh(nullptr);

				const glm::vec3 far = standing + glm::vec3(500.f, 0.f, 0.f);
				sol::protected_function_result plain = closest(agent->GetId(), far.x, far.y, far.z);
				const bool plainBack = plain.valid() && std::abs(plain.get<float>(0) - far.x) < 0.01f;
				Report("nav-queries-use-mesh", allOnMesh && moved > 0 && voidRefused && plainBack,
					std::format("layer={} onMesh={} moved={} voidRefused={} noMeshGivesPoint={}", layer, allOnMesh, moved, voidRefused, plainBack));
				agent->MarkForDeletion();
			}

			// A walk after an object (MoveToObject's setter, 0xa149c0) keeps after it as it moves, as the
			// retail mover planned to the object every frame: the goal follows, re-planned every 0.2-0.3 s,
			// with one ObjectPlayerMove for the whole walk. It used to walk to where the object had been.
			void CheckWalkAfterObjectKeepsAfterIt() {
				auto agent = Spawn();
				auto target = Spawn();
				if (!agent || !target || !agent->HasLocomotionData()) {
					Report("walk-after-object-keeps-after-it", false, "no agent");
					return;
				}
				target->SetPosition(agent->GetPosition() + glm::vec3(20.f, 0.f, 0.f));
				Wait(100);

				const auto& locomotion = agent->GetLocomotionData();
				const auto lines = TraceOf(agent, [&] {
					locomotion->SetGoalObject(target, 2.f, false, false);
					mGame.MoveObject(agent, *locomotion);
					// The target walks sideways, 1 unit every 200 ms.
					for (int step = 0; step < 10; ++step) {
						Wait(200);
						target->SetPositionSimulated(target->GetPosition() + glm::vec3(0.f, 1.f, 0.f));
					}
					Wait(300);
				});

				const auto& goal = locomotion->GetWalkGoal();
				const float behind = glm::length(glm::vec2(goal - target->GetPosition()));
				const auto commands = CountLines(lines, "COMMAND ");
				const auto replans = CountLines(lines, "GOAL ");
				Report("walk-after-object-keeps-after-it", behind < 1.5f && commands == 1 && replans >= 4,
					std::format("goalBehindTarget={:.2f} commands={} plans={} walking={}", behind, commands, replans, locomotion->IsWalking()));
				agent->MarkForDeletion();
				target->MarkForDeletion();
			}

			// The x, y, z after `key` in a trace line.
			static std::optional<glm::vec3> TracedPoint(const std::string& line, std::string_view key) {
				const auto at = line.find(key);
				glm::vec3 point;
				if (at == std::string::npos || std::sscanf(line.c_str() + at + key.size(), "%f,%f,%f", &point.x, &point.y, &point.z) != 3) {
					return std::nullopt;
				}
				return point;
			}

			static float Ground(const glm::vec3& a, const glm::vec3& b) {
				return glm::length(glm::vec2(a.x - b.x, a.y - b.y));
			}

			// A walker that is stunned, rooted or caged (Immobilized above 0) holds where it is, as its
			// client's frozen mover does (0x9ea1a0 -> 0x9e4a90, 0x9f8f70 -> Mover::FreezeTranslation): the
			// walk waits, and the partial goal its clients get falls back onto it. It walked on at full
			// speed on the server and bit from where no client had it. Once free, it walks on.
			void CheckImmobilizedWalkerHolds() {
				auto agent = Spawn();
				if (!agent || !agent->HasLocomotionData()) {
					Report("immobilized-walker-holds", false, "no agent");
					return;
				}
				agent->SetPosition(glm::vec3(600.f, 600.f, 0.f));
				Wait(100);

				const auto& locomotion = agent->GetLocomotionData();
				locomotion->SetGoalPosition(agent->GetPosition() + glm::vec3(20.f, 0.f, 0.f));
				mGame.MoveObject(agent, *locomotion);
				Wait(300);

				agent->SetAttributeValue(Game::AttributeType::Immobilized, 1.f);
				Wait(60);
				const auto heldAt = agent->GetPosition();
				Wait(500);
				const float drift = glm::distance(agent->GetPosition(), heldAt);
				const bool stillWalking = locomotion->IsWalking();
				const auto& partial = locomotion->GetSends().GetLastPartial();
				const bool partialOnIt = partial && glm::distance(*partial, agent->GetPosition()) < 0.01f;
				agent->SetAttributeValue(Game::AttributeType::Immobilized, 0.f);
				Wait(300);
				const float walkedAfter = glm::distance(agent->GetPosition(), heldAt);
				Report("immobilized-walker-holds", drift < 0.01f && stillWalking && partialOnIt && walkedAfter > 0.5f,
					std::format("drift={:.3f} stillWalking={} partialOnIt={} walkedAfter={:.2f}", drift, stillWalking, partialOnIt, walkedAfter));
				agent->MarkForDeletion();
			}

			// Behavior_MoveToRange walks up to nothing while its agent is Immobilized (its update returns
			// first), so a held summon does not start a pursuit: Tork's pet, held by its 1.4 s spawn cast,
			// ran up to its target on the server and bit early. Once free it goes after the target.
			void CheckImmobilizedSummonWaitsToPursue() {
				auto hero = Spawn();
				auto summon = mGame.GetObjectManager().Create(utils::hash_id(petNounName));
				auto enemy = Spawn();
				if (!hero || !summon || !enemy || !summon->HasLocomotionData()) {
					Report("immobilized-summon-waits-to-pursue", false, "no agent");
					return;
				}
				// As summon-pursuit-casts-in-reach, somewhere else.
				const glm::vec3 base(800.f, -800.f, 0.f);
				hero->SetPosition(base);
				hero->SetPlayerIndex(0);
				hero->SetTeam(1);
				summon->SetTeam(1);
				summon->SetPosition(base + glm::vec3(2.f, 0.f, 0.f));
				summon->SetOwnerObject(hero);
				summon->SetAttributeValue(Game::AttributeType::Immobilized, 1.f);
				enemy->SetTeam(2);
				enemy->SetPosition(base + glm::vec3(12.f, 0.f, 0.f));
				const auto start = summon->GetPosition();

				bool freed = false;
				bool pursuedHeld = false;
				bool pursuedFree = false;
				const auto tag = std::format("object={} ", summon->GetId());
				mLua.SetTraceObserver([&](const std::string& line) {
					if (line.find(tag) != std::string::npos && line.starts_with("PURSUIT ")) {
						(freed ? pursuedFree : pursuedHeld) = true;
					}
				});
				Wait(1000);
				const float heldMoved = Ground(summon->GetPosition(), start);
				freed = true;
				summon->SetAttributeValue(Game::AttributeType::Immobilized, 0.f);
				for (int waited = 0; waited < 2000 && !pursuedFree; waited += 100) {
					Wait(100);
				}
				mLua.SetTraceObserver(nullptr);
				// Its bite runs to its end before the three go (as in summon-pursuit-casts-in-reach).
				for (int waited = 0; waited < 3000 && summon->GetLuaThread(); waited += 100) {
					Wait(100);
				}
				Report("immobilized-summon-waits-to-pursue", !pursuedHeld && heldMoved < 0.01f && pursuedFree,
					std::format("pursuedWhileHeld={} movedWhileHeld={:.3f} pursuedOnceFree={}", pursuedHeld, heldMoved, pursuedFree));
				hero->SetPlayerIndex(0xFF);
				hero->MarkForDeletion();
				summon->MarkForDeletion();
				enemy->MarkForDeletion();
			}

			// A mob knocked back out of reach of a target that stands still goes after it again: its walk
			// ended short of the goal, and the pursuit used to send nothing until the target moved. Driven
			// as AI::Pursue does it (the brain needs AI_MOBS), waiting while the mob is in the air.
			void CheckPursuitGoesAgainAfterKnockback() {
				auto agent = Spawn();
				auto target = Spawn();
				if (!agent || !target || !agent->HasLocomotionData()) {
					Report("pursuit-goes-again-after-knockback", false, "no agent");
					return;
				}
				agent->SetPosition(glm::vec3(-900.f, -900.f, 0.f));
				target->SetPosition(agent->GetPosition() + glm::vec3(30.f, 0.f, 0.f));
				// Quicker than a Hybrid walks, so the check takes a few seconds.
				agent->SetAttributeValue(Game::AttributeType::NonCombatSpeed, 6.f);
				Wait(100);

				const auto& locomotion = agent->GetLocomotionData();
				const float distance = agent->GetFootprintRadius() + target->GetFootprintRadius() + 1.12f;
				Game::Pursuit pursuit;
				const auto pursue = [&] {
					if (locomotion->IsJumping()) {
						return false;
					}
					const auto goal = pursuit.Next(target->GetId(), agent->GetPosition(), target->GetPosition(), distance, 0.f,
						locomotion->IsWalking(), mGame.GetTime());
					if (goal) {
						locomotion->SetGoalPosition(*goal);
						mGame.MoveObject(agent, *locomotion);
					}
					return goal.has_value();
				};
				pursue();
				for (int step = 0; step < 4; ++step) {
					Wait(250);
					pursue();
				}

				// Thrown 8 units back along -X at 16 a second, as template_modifier_knockback does it.
				sol::protected_function jump = mState["nLocomotion"]["JumpInDirection"];
				jump(agent->GetId(), -1, 0, 0, 8, 16, 1, 0, 0, 0, 1, 8);
				for (int waited = 0; waited < 2000 && locomotion->IsJumping(); waited += 20) {
					Wait(20);
				}
				const float landed = Ground(agent->GetPosition(), target->GetPosition());
				int resends = 0;
				for (int step = 0; step < 6; ++step) {
					resends += pursue() ? 1 : 0;
					Wait(250);
				}
				const float after = Ground(agent->GetPosition(), target->GetPosition());
				const bool walking = locomotion->IsWalking();
				// The target never moved: only the walk that ended short sends it again.
				Report("pursuit-goes-again-after-knockback", resends >= 1 && after < landed - 1.f,
					std::format("gapLanded={:.2f} resends={} gapAfter={:.2f} walking={}", landed, resends, after, walking));
				agent->MarkForDeletion();
				target->MarkForDeletion();
			}

			// A knockback (a jump) cuts a walk. No partial goal of the cut walk goes out while it flies
			// (its end did, and the clients walked the creature back toward its target after landing),
			// and once it lands its clients get the landing spot as their partial goal: ObjectJump leaves
			// their command as it was, and the retail server streamed its stopped mover's position.
			void CheckJumpSendsLandingSpot() {
				auto agent = Spawn();
				if (!agent || !agent->HasLocomotionData()) {
					Report("jump-sends-landing-spot", false, "no agent");
					return;
				}
				agent->SetPosition(glm::vec3(600.f, -600.f, 0.f));
				Wait(100);

				const auto& locomotion = agent->GetLocomotionData();
				const auto walkEnd = agent->GetPosition() + glm::vec3(20.f, 0.f, 0.f);
				locomotion->SetGoalPosition(walkEnd);
				mGame.MoveObject(agent, *locomotion);
				Wait(300);

				sol::protected_function jump = mState["nLocomotion"]["JumpInDirection"];
				glm::vec3 landing {};
				const auto lines = TraceOf(agent, [&] {
					// 6 along +Y at 12 a second: half a second in the air.
					jump(agent->GetId(), 0, 1, 0, 6, 12, 0, 1, 0, 0, 1, 6);
					// Where it lands (a jump in flight; else it did not start).
					landing = locomotion->GetWalkStart();
					for (int waited = 0; waited < 2000 && locomotion->IsJumping(); waited += 20) {
						Wait(20);
					}
					Wait(300);
				});

				size_t partials = 0;
				bool allAtLanding = true;
				bool staleEnd = false;
				for (const auto& line : lines) {
					if (const auto point = line.starts_with("PARTIAL ") ? TracedPoint(line, " at=") : std::nullopt) {
						++partials;
						allAtLanding = allAtLanding && glm::distance(*point, landing) < 0.05f;
						staleEnd = staleEnd || glm::distance(*point, walkEnd) < 0.05f;
					}
				}
				const bool landed = !locomotion->IsJumping() && glm::distance(agent->GetPosition(), landing) < 0.05f;
				const bool standing = !locomotion->IsWalking();
				Report("jump-sends-landing-spot", partials >= 1 && allAtLanding && !staleEnd && landed && standing,
					std::format("partials={} allAtLanding={} staleEnd={} landed={} standing={}", partials, allAtLanding, staleEnd, landed, standing));
				agent->MarkForDeletion();
			}

			// A walk asked for while the creature is in the air (Wander's next leg, a pursuit) waits for
			// the landing and starts there, as the client walks only once its jump is over (0x9ea1a0 ->
			// 0x9e9a30): it took over the server's position mid-flight and slid the creature along the
			// ground under its jump.
			void CheckWalkInAirStartsAtLanding() {
				auto agent = Spawn();
				if (!agent || !agent->HasLocomotionData()) {
					Report("walk-in-air-starts-at-landing", false, "no agent");
					return;
				}
				agent->SetPosition(glm::vec3(-600.f, -600.f, 0.f));
				Wait(100);

				const auto& locomotion = agent->GetLocomotionData();
				const auto start = agent->GetPosition();
				const auto landing = start + glm::vec3(0.f, 6.f, 0.f);
				const auto goal = landing + glm::vec3(20.f, 0.f, 0.f);
				sol::protected_function jump = mState["nLocomotion"]["JumpInDirection"];
				sol::protected_function moveExact = mState["nLocomotion"]["MoveToPointExact"];
				jump(agent->GetId(), 0, 1, 0, 6, 12, 0, 1, 0, 0, 1, 6);
				Wait(100);

				glm::vec3 midAir {};
				const auto lines = TraceOf(agent, [&] {
					moveExact(agent->GetId(), goal.x, goal.y, goal.z);
					Wait(150);
					midAir = agent->GetPosition();
					for (int waited = 0; waited < 2000 && locomotion->IsJumping(); waited += 20) {
						Wait(20);
					}
					Wait(300);
				});
				const auto& after = agent->GetPosition();

				const auto planned = std::find_if(lines.begin(), lines.end(), [](const std::string& line) { return line.starts_with("GOAL "); });
				const auto from = planned != lines.end() ? TracedPoint(*planned, " from=") : std::nullopt;
				const bool fromLanding = from && glm::distance(*from, landing) < 0.02f;
				const bool onJump = std::abs(midAir.x - start.x) < 0.01f && midAir.y > start.y + 0.5f && midAir.y < landing.y;
				const bool walkedOn = std::abs(after.y - landing.y) < 0.01f && after.x > landing.x + 0.5f && locomotion->IsWalking();
				const auto commands = CountLines(lines, "COMMAND ");
				Report("walk-in-air-starts-at-landing", fromLanding && onJump && walkedOn && commands == 1,
					std::format("fromLanding={} midAir={:.2f},{:.2f},{:.2f} after={:.2f},{:.2f} commands={}", fromLanding,
						midAir.x - start.x, midAir.y - start.y, midAir.z - start.z, after.x - landing.x, after.y - landing.y, commands));
				agent->MarkForDeletion();
			}

			// A redirect or a turn from a Lua thread, between two 50 ms updates, starts or ends the walk
			// where the walker is now: it planned from where the last update left it and reset the walk's
			// clock, so every one lost up to 50 ms of the walk its clients walk. Asked 40 ms after an
			// update, the walker is as far along as the real time took it.
			void CheckLuaWalkKeepsWalkedTime() {
				auto agent = Spawn();
				if (!agent || !agent->HasLocomotionData()) {
					Report("lua-walk-keeps-walked-time", false, "no agent");
					return;
				}
				agent->SetPosition(glm::vec3(-600.f, 600.f, 0.f));
				Wait(100);

				const auto& locomotion = agent->GetLocomotionData();
				const auto from = agent->GetPosition();
				const float speed = agent->GetWalkSpeed();
				locomotion->SetGoalPosition(from + glm::vec3(40.f, 0.f, 0.f));
				const auto started = utils::get_milliseconds();
				mGame.MoveObject(agent, *locomotion);
				Wait(100);

				// No update in between.
				std::this_thread::sleep_for(std::chrono::milliseconds(40));
				const auto redirected = utils::get_milliseconds();
				sol::protected_function moveExact = mState["nLocomotion"]["MoveToPointExact"];
				const auto bend = from + glm::vec3(40.f, 2.f, 0.f);
				moveExact(agent->GetId(), bend.x, bend.y, bend.z);
				const auto atRedirect = agent->GetPosition();
				const float redirectLag = speed * static_cast<float>(redirected - started) / 1000.f - Ground(atRedirect, from);
				Wait(100);

				std::this_thread::sleep_for(std::chrono::milliseconds(40));
				const auto turned = utils::get_milliseconds();
				sol::protected_function turn = mState["nLocomotion"]["TurnToFace"];
				const auto point = agent->GetPosition() + glm::vec3(0.f, 20.f, 0.f);
				turn(agent->GetId(), point.x, point.y, point.z);
				const float walked = Ground(atRedirect, from) + Ground(agent->GetPosition(), atRedirect);
				const float turnLag = speed * static_cast<float>(turned - started) / 1000.f - walked;

				// Within 10 ms of walk; without it, 40 ms or more behind.
				const float allowed = speed * 0.01f;
				Report("lua-walk-keeps-walked-time", speed > 0 && std::abs(redirectLag) < allowed && std::abs(turnLag) < allowed,
					std::format("speed={:.2f} redirectLag={:.3f} turnLag={:.3f} allowed={:.3f}", speed, redirectLag, turnLag, allowed));
				agent->MarkForDeletion();
			}

			// TurnToFace and MoveToPointWhileFacingTarget take no point that is not a number: a walker's
			// turn now goes to every client (0x91 0x042, +0x1ac), whose client faces it every frame
			// (0x9e6400 -> 0x9f9340), as a NaN mover input crashed the client before (finitevector.h).
			void CheckTurnRefusesBadPoint() {
				auto agent = Spawn();
				auto target = Spawn();
				if (!agent || !target || !agent->HasLocomotionData()) {
					Report("turn-refuses-bad-point", false, "no agent");
					return;
				}
				Wait(100);

				const auto& locomotion = agent->GetLocomotionData();
				const float nan = std::numeric_limits<float>::quiet_NaN();
				const auto flags = locomotion->GetGoalFlags();
				sol::protected_function turn = mState["nLocomotion"]["TurnToFace"];
				sol::protected_function facing = mState["nLocomotion"]["MoveToPointWhileFacingTarget"];
				mPackets->clear();
				const auto lines = TraceOf(agent, [&] {
					turn(agent->GetId(), nan, 0.f, 0.f);
					facing(agent->GetId(), glm::vec3(nan, 0.f, 0.f), target->GetId());
					Wait(100);
				});
				const auto refused = CountLines(lines, "BAD POSITION ");
				const bool unsent = CountLines(lines, "COMMAND ") == 0 && !Saw("ObjectPlayerMove");
				const bool unchanged = locomotion->GetGoalFlags() == flags && Game::IsFinite(locomotion->GetTargetPosition()) &&
					Game::IsFinite(locomotion->GetGoalPosition());
				Report("turn-refuses-bad-point", refused == 2 && unsent && unchanged,
					std::format("refused={} unsent={} unchanged={}", refused, unsent, unchanged));
				agent->MarkForDeletion();
				target->MarkForDeletion();
			}

			// nLocomotion.MoveToPointWithinRange waits for its walk. Cut short (a knockback's Stop), the
			// walk never came within the range, and the thread waited for good (ability_flee then held its
			// mob for 10 s); it goes on once the walk is no longer under way.
			void CheckWithinRangeWaitEndsWithWalk() {
				auto agent = Spawn();
				if (!agent || !agent->HasLocomotionData()) {
					Report("within-range-wait-ends-with-walk", false, "no agent");
					return;
				}
				agent->SetPosition(glm::vec3(900.f, 900.f, 0.f));
				Wait(100);

				const auto goal = agent->GetPosition() + glm::vec3(25.f, 0.f, 0.f);
				sol::table result = mState.create_table();
				sol::protected_function withinRange = mState["ModifierCheckWithinRange"];
				bool waiting = false;
				const auto lines = TraceOf(agent, [&] {
					withinRange(agent->GetId(), goal.x, goal.y, goal.z, 1.5f, result);
					Wait(200);
					waiting = !result.get_or("resumed", false) && agent->GetLocomotionData()->IsWalking();

					sol::protected_function stop = mState["nLocomotion"]["Stop"];
					stop(agent->GetId());
					Wait(200);
				});
				const bool resumed = result.get_or("resumed", false);
				// One walk: the thread went on past its wait once, and did not run its script again (the
				// wait never yielded, and the finished thread, still queued, ran it from the start when the
				// condition came true).
				const auto walks = CountLines(lines, "GOAL ");
				Report("within-range-wait-ends-with-walk", waiting && resumed && walks == 1,
					std::format("waitedWhileWalking={} resumedAfterStop={} walks={}", waiting, resumed, walks));
				agent->MarkForDeletion();
			}

			// A creature with no speed (the VerdanthBasicRanged plant, both speeds 0) never walks on its
			// client: a walk asked of it leaves it where it is, and its gambit out of range is no walk up
			// (GambitRunner, AI::Pursue). The server put it beside its target and it fired from there.
			void CheckSpeedlessWalkerStaysPut() {
				auto plant = mGame.GetObjectManager().Create(utils::hash_id("VerdanthBasicRanged.Noun"));
				auto enemy = Spawn();
				if (!plant || !enemy || !plant->HasLocomotionData() || !plant->GetNoun()->GetAIDefinition()) {
					Report("speedless-walker-stays-put", false, "no VerdanthBasicRanged");
					if (plant) {
						plant->MarkForDeletion();
					}
					if (enemy) {
						enemy->MarkForDeletion();
					}
					return;
				}
				const glm::vec3 base(-900.f, 900.f, 0.f);
				plant->SetPosition(base);
				plant->SetTeam(2);
				enemy->SetTeam(1);
				enemy->SetPosition(base + glm::vec3(5.f, 0.f, 0.f));
				Wait(100);

				const bool noSpeed = !plant->HasWalkSpeed();
				const auto& locomotion = plant->GetLocomotionData();
				locomotion->SetGoalPosition(base + glm::vec3(300.f, 0.f, 0.f));
				mGame.MoveObject(plant, *locomotion);
				Wait(100);
				const bool stayed = glm::distance(plant->GetPosition(), base) < 0.01f && !locomotion->IsWalking();

				const Game::Phase* phase = nullptr;
				for (const auto& node : plant->GetNoun()->GetAIDefinition()->GetNodes()) {
					if (node.GetPhaseData()) {
						phase = node.GetPhaseData().get();
						break;
					}
				}
				bool nearCast = false;
				bool farWalk = true;
				if (phase) {
					const Game::GambitRunner runner(*plant, mLua, [enemy] { return enemy; });
					uint8_t cursor = 0;
					const auto near = runner.Choose(*phase, cursor);
					nearCast = near && near->inReach;
					enemy->SetPosition(base + glm::vec3(300.f, 0.f, 0.f));
					cursor = 0;
					const auto far = runner.Choose(*phase, cursor);
					farWalk = far && !far->inReach;
				}
				Report("speedless-walker-stays-put", noSpeed && stayed && nearCast && !farWalk,
					std::format("noSpeed={} stayed={} castsInReach={} walksUpOutOfReach={}", noSpeed, stayed, nearCast, farWalk));
				plant->MarkForDeletion();
				enemy->MarkForDeletion();
			}

			// nLocomotion.TeleportAndFace on an NPC walker turns it before the ObjectTeleport goes, which
			// carries the orientation: the walker's facing was applied only by MoveWalker, which a teleport
			// never reaches, and it arrived facing its old way.
			void CheckWalkerTeleportAndFaceTurns() {
				auto agent = Spawn();
				if (!agent || !agent->HasLocomotionData()) {
					Report("walker-teleport-and-face-turns", false, "no agent");
					return;
				}
				Wait(100);

				const auto to = agent->GetPosition() + glm::vec3(5.f, 5.f, 0.f);
				const auto expected = *Game::OrientationFromDirection(glm::vec3(-1.f, 0.f, 0.f));
				mPackets->clear();
				sol::protected_function teleportAndFace = mState["nLocomotion"]["TeleportAndFace"];
				teleportAndFace(agent->GetId(), to.x, to.y, to.z, -1.f, 0.f, 0.f);
				const bool placed = glm::distance(agent->GetPosition(), to) < 0.01f;
				const float off = Game::AngleBetween(agent->GetOrientation(), expected);
				const bool sent = Saw("ObjectTeleport");
				Report("walker-teleport-and-face-turns", placed && off < 0.01f && sent,
					std::format("placed={} offRadians={:.3f} teleportSent={}", placed, off, sent));
				agent->MarkForDeletion();
			}

			// A heal reaches the dead only when its script says it may resurrect (HealDamage's last
			// argument, which modifier_resurrect passes): a Zelem repair minion's heals raised killed
			// minions.
			void CheckHealDoesNotRaiseTheDead() {
				auto agent = Spawn();
				if (!agent) {
					Report("heal-does-not-raise-the-dead", false, "no agent");
					return;
				}

				agent->Kill();
				sol::protected_function heal = mState["nGameObject"]["HealDamage"];
				std::string errors;
				const auto called = [&errors](sol::protected_function_result result) {
					if (!result.valid()) {
						sol::error error = result;
						errors += std::string(" error=") + error.what();
					}
				};
				called(heal(false, agent->GetId(), 500.f, 0.f, 0, false));
				const float afterHeal = agent->GetHealth();
				called(heal(false, agent->GetId(), 500.f, 0.f, 0, false, true));
				const float afterResurrect = agent->GetHealth();

				Report("heal-does-not-raise-the-dead", afterHeal <= 0.f && afterResurrect > 0.f && errors.empty(),
					std::format("afterHeal={} afterResurrect={}{}", afterHeal, afterResurrect, errors));
				agent->MarkForDeletion();
			}

			// The COMBAT lines traced for one target while run() goes.
			std::vector<std::string> CombatOf(const Game::ObjectPtr& target, const std::function<void()>& run) {
				auto lines = std::make_shared<std::vector<std::string>>();
				const auto tag = std::format("COMBAT target={} ", target->GetId());
				mLua.SetTraceObserver([lines, tag](const std::string& line) {
					if (line.starts_with(tag)) {
						lines->push_back(line);
					}
				});
				run();
				mLua.SetTraceObserver(nullptr);
				return *lines;
			}

			// A heal goes out below 0 with the Heal flag, as the native heal sends it (0x9e5e80 -> 0x9e5800):
			// the client tells a heal from damage by that sign alone, and a Reparatron's revive showed "-10"
			// over the robot. The whole points are int(HP before) - int(HP after), a heal of nothing sends
			// nothing, and one that brings the dead back also sends Resurrected (0x9e5870).
			void CheckHealIsSentAsHeal() {
				auto agent = Spawn();
				if (!agent) {
					Report("heal-is-sent-as-heal", false, "no agent");
					return;
				}
				agent->SetAttributeValue(Game::AttributeType::MaxHealth, 18.f);
				agent->SetHealth(18.f);
				agent->Kill();

				sol::protected_function heal = mState["nGameObject"]["HealDamage"];
				const auto lines = CombatOf(agent, [&] {
					// BeingRepairedModifier's 60% of 18, which may raise the dead.
					heal(false, agent->GetId(), 10.8f, 0.f, 0, false, true);
					heal(false, agent->GetId(), 0.f, 0.f, 0, false);
				});
				const auto id = agent->GetId();
				const bool heal10 = lines.size() >= 1 && lines[0] == std::format("COMBAT target={} source={} delta=-10.80 hp=-10 flags=0x2", id, id);
				const bool raised = lines.size() >= 2 && lines[1] == std::format("COMBAT target={} source={} delta=0.00 hp=0 flags=0x100", id, id);
				std::string seen;
				for (const auto& line : lines) {
					seen += " [" + line + "]";
				}
				Report("heal-is-sent-as-heal", heal10 && raised && lines.size() == 2, std::format("events={}{}", lines.size(), seen));
				agent->MarkForDeletion();
			}

			// A script's hit names its attacker (the client's own hits get its "damage done by me" text,
			// 0x4e3286), sets Damage and, when it kills, KillingBlow, as the native builder does (0x9e4d90),
			// and counts the whole points the target lost: a killing blow shows what it had left.
			void CheckDamageEventNamesAttackerAndKill() {
				auto attacker = Spawn();
				auto target = Spawn();
				if (!attacker || !target) {
					Report("damage-event-names-attacker-and-kill", false, "no agent");
					return;
				}
				target->SetAttributeValue(Game::AttributeType::MaxHealth, 22.f);
				target->SetHealth(22.f);

				sol::protected_function hit = mState["ModifierCheckHit"];
				float afterFirst = 0.f;
				const auto lines = CombatOf(target, [&] {
					hit(attacker->GetId(), target->GetId(), 7.6f);
					afterFirst = target->GetHealth();
					target->SetHealth(5.f);
					hit(attacker->GetId(), target->GetId(), 50.f);
				});

				const auto field = [](const std::string& line, std::string_view key) {
					const auto at = line.find(key);
					return at == std::string::npos ? std::string() : line.substr(at + key.size(), line.find(' ', at) - at - key.size());
				};
				const auto source = std::to_string(attacker->GetId());
				const bool first = lines.size() >= 1 && field(lines[0], "source=") == source && field(lines[0], "flags=") == "0x1" &&
					field(lines[0], "hp=") == std::to_string(22 - static_cast<int32_t>(afterFirst));
				const bool killing = lines.size() >= 2 && field(lines[1], "source=") == source && field(lines[1], "flags=") == "0x5" &&
					field(lines[1], "hp=") == "5" && target->GetHealth() <= 0.f;
				std::string seen;
				for (const auto& line : lines) {
					seen += " [" + line + "]";
				}
				Report("damage-event-names-attacker-and-kill", first && killing && lines.size() == 2,
					std::format("afterFirst={:.2f} events={}{}", afterFirst, lines.size(), seen));
				attacker->MarkForDeletion();
				target->MarkForDeletion();
			}

			// WaitForNearGoal always waits a game step (50 ms) first, as the client's does (0xa08d40 ends in
			// lua_yield; its scheduler 0x8f10c0 wakes a thread once a sim step), also for an object that is gone
			// or already at its goal. It gave false at once for a gone one, and a Repair cast whose caster had
			// been removed looped on it inside one resume: the 1-1 freeze. Waiting one Lua update (about 1 ms)
			// instead let ConsumeCorpse's loop plan a walk some 1000 times a second.
			void CheckNearGoalWaitAlwaysYields() {
				auto owner = Spawn();
				auto here = Spawn();
				auto gone = Spawn();
				if (!owner || !here || !gone) {
					Report("near-goal-wait-always-yields", false, "no agent");
					return;
				}
				const auto goneId = gone->GetId();
				gone->MarkForDeletion();
				gone.reset();
				Wait(100);

				// The next Lua update comes about 1 ms later; the game step 50 ms later.
				const auto step = [this] {
					std::this_thread::sleep_for(std::chrono::milliseconds(60));
					mLua.Update();
				};
				sol::table result = mState.create_table();
				sol::protected_function waits = mState["ModifierCheckNearGoalWaits"];
				waits(owner->GetId(), goneId, here->GetId(), result);
				const bool waitedForGone = !result.get_or("goneDone", false);
				mLua.Update();
				const bool goneWaitsAStep = !result.get_or("goneDone", false);
				step();
				const bool goneAfterOne = result.get_or("goneDone", false) && !result.get_or("gone", true);
				const bool waitedForHere = !result.get_or("hereDone", false);
				mLua.Update();
				const bool hereWaitsAStep = !result.get_or("hereDone", false);
				step();
				const bool hereAfterTwo = result.get_or("hereDone", false) && result.get_or("here", false);
				Report("near-goal-wait-always-yields",
					waitedForGone && goneWaitsAStep && goneAfterOne && waitedForHere && hereWaitsAStep && hereAfterTwo,
					std::format("waitedForGone={} goneWaitsAStep={} goneAfterOne={} waitedForHere={} hereWaitsAStep={} hereAfterTwo={}",
						waitedForGone, goneWaitsAStep, goneAfterOne, waitedForHere, hereWaitsAStep, hereAfterTwo));

				// A loop whose only wait is WaitForNearGoal, at its goal, turns once a game step: about 10 times
				// in 500 ms of Lua updates every millisecond, where one update a turn gave some 500.
				sol::table loop = mState.create_table();
				sol::protected_function loops = mState["ModifierCheckNearGoalLoop"];
				loops(owner->GetId(), here->GetId(), loop);
				const auto start = std::chrono::steady_clock::now();
				while (std::chrono::steady_clock::now() - start < std::chrono::milliseconds(500)) {
					std::this_thread::sleep_for(std::chrono::milliseconds(1));
					mLua.Update();
				}
				const auto turns = loop.get_or("turns", 0);
				loop["stop"] = true;
				step();
				const bool ended = loop.get_or("ended", false);
				Report("near-goal-loop-turns-once-a-step", turns >= 5 && turns <= 12 && ended,
					std::format("turns={} ended={}", turns, ended));
				owner->MarkForDeletion();
				here->MarkForDeletion();
			}

			// A cast ends when its caster is removed, as the client's removal ends the agent's ability
			// instances (0x9d1b30 -> 0x9dea80). A repair bot killed mid-repair, whose body went at once, kept
			// its Repair cast, which looped on WaitForNearGoal with no agent and froze the server in 1-1.
			// The check's guard stops a spinning cast, so a missing fix fails here rather than hanging.
			void CheckRemovedCasterEndsItsCast() {
				auto caster = Spawn();
				auto corpse = Spawn();
				const auto ability = mLua.GetAbility(utils::hash_id("Repair"));
				if (!caster || !corpse || !ability) {
					Report("removed-caster-ends-its-cast", false, ability ? "no agent" : "no Repair ability");
					return;
				}
				caster->SetPosition(glm::vec3(700.f, -700.f, 0.f));
				corpse->SetPosition(glm::vec3(701.f, -700.f, 0.f));
				corpse->Kill();
				Wait(60);

				ability->FindNumberedTick();
				ability->Tick(caster, corpse, corpse->GetPosition(), 1);
				gRanAway = false;
				if (auto* thread = caster->GetLuaThread()) {
					lua_sethook(thread->lua_state(), StopRanAway, LUA_MASKCOUNT, 10'000'000);
				}

				// Past its 1.17 s alert, into its 3.23 s repair.
				const auto casterId = caster->GetId();
				const auto& casts = mLua.GetRunningCasts();
				Wait(2000);
				const bool repairing = casts.Any(casterId);
				caster->MarkForDeletion();
				caster.reset();
				Wait(100);
				const bool endedAtRemoval = !casts.Any(casterId);
				// Past the end of the repair's wait, where the cast would go round its loop again.
				Wait(3000);
				const bool ranAway = gRanAway;
				gRanAway = false;
				Report("removed-caster-ends-its-cast", repairing && endedAtRemoval && !ranAway,
					std::format("repairing={} endedAtRemoval={} ranAway={} stillRunning={}", repairing, endedAtRemoval, ranAway, casts.Any(casterId)));
				corpse->MarkForDeletion();
				Wait(60);
			}

			Game::ObjectPtr SpawnNoun(const char* noun) {
				auto object = mGame.GetObjectManager().Create(utils::hash_id(noun));
				if (object) {
					object->SetAttributeValue(Game::AttributeType::MaxHealth, mobHealth);
					object->SetHealth(mobHealth);
				}
				return object;
			}

			// The trace lines that contain any of the tags while run() goes.
			std::vector<std::string> TraceWith(const std::vector<std::string>& tags, const std::function<void()>& run) {
				auto lines = std::make_shared<std::vector<std::string>>();
				mLua.SetTraceObserver([lines, tags](const std::string& line) {
					for (const auto& tag : tags) {
						if (line.find(tag) != std::string::npos) {
							lines->push_back(line);
							return;
						}
					}
				});
				run();
				mLua.SetTraceObserver(nullptr);
				return *lines;
			}

			static std::string TraceField(const std::string& line, std::string_view key) {
				const auto at = line.find(key);
				if (at == std::string::npos) {
					return {};
				}
				const auto start = at + key.size();
				const auto end = line.find(' ', start);
				return line.substr(start, end == std::string::npos ? std::string::npos : end - start);
			}

			// A dead mob's cast that needs it ends at its death, as the client's death leaf stops the ability
			// its brain started (0xa21160, 0xa20dd0 -> 0x9e12d0). In 1-1, 14 ranged Zelems killed during their
			// 3.2 s Blink teleported 0.45-3.2 s after dying, played their attack and fired; 8 shots hit.
			void CheckDeadCasterCastEnds() {
				auto caster = SpawnNoun("ZelemBasicRanged.Noun");
				auto target = Spawn();
				const auto blink = mLua.GetAbility(utils::hash_id("ZelemBasicRanged_Blink"));
				if (!caster || !target || !blink) {
					Report("dead-caster-cast-ends", false, blink ? "no agent" : "no Blink ability");
					return;
				}
				caster->SetPosition(glm::vec3(760.f, -760.f, 0.f));
				target->SetPosition(glm::vec3(770.f, -760.f, 0.f));
				Wait(60);

				const auto id = caster->GetId();
				const auto& casts = mLua.GetRunningCasts();
				blink->FindNumberedTick();
				blink->Tick(caster, target, target->GetPosition(), 1);
				Wait(500);
				const bool blinking = casts.Any(id);

				bool endedAtDeath = false;
				const auto tag = std::format("object={} ", id);
				const auto lines = TraceWith({ tag }, [&] {
					caster->Kill();
					endedAtDeath = !casts.Any(id);
					// Past the Blink's 3.2 s hit, where the corpse teleported and cast its shot.
					Wait(3500);
				});
				size_t teleports = 0;
				size_t shots = 0;
				for (const auto& line : lines) {
					teleports += line.starts_with("TELEPORT ") ? 1 : 0;
					shots += line.starts_with("CAST ability=2401835763 ") ? 1 : 0;
				}
				Report("dead-caster-cast-ends", blinking && endedAtDeath && teleports == 0 && shots == 0,
					std::format("blinking={} endedAtDeath={} teleports={} shots={} stillRunning={}", blinking, endedAtDeath,
						teleports, shots, casts.Any(id)));
				caster->MarkForDeletion();
				target->MarkForDeletion();
				Wait(60);
			}

			// A Reparatron killed in its repair's wait repairs nothing: its Repair ends with it. In 1-1 the dead
			// 300 went on and gave the corpse 299 both stacks of BeingRepairedModifier, which raised it again.
			void CheckDeadRepairerRepairsNothing() {
				auto repairer = SpawnNoun("ZelemBasicRepair.Noun");
				auto corpse = SpawnNoun("ZelemBasicRepair.Noun");
				const auto ability = mLua.GetAbility(utils::hash_id("Repair"));
				if (!repairer || !corpse || !ability) {
					Report("dead-repairer-repairs-nothing", false, ability ? "no agent" : "no Repair ability");
					return;
				}
				repairer->SetPosition(glm::vec3(760.f, 760.f, 0.f));
				corpse->SetPosition(glm::vec3(761.f, 760.f, 0.f));
				corpse->Kill();
				Wait(60);

				ability->FindNumberedTick();
				ability->Tick(repairer, corpse, corpse->GetPosition(), 1);
				gRanAway = false;
				if (auto* thread = repairer->GetLuaThread()) {
					lua_sethook(thread->lua_state(), StopRanAway, LUA_MASKCOUNT, 10'000'000);
				}
				// Past its 1.17 s alert, into its 3.23 s wait.
				Wait(2000);
				const auto repairerId = repairer->GetId();
				const auto& casts = mLua.GetRunningCasts();
				const bool repairing = casts.Any(repairerId);

				bool endedAtDeath = false;
				const auto lines = TraceWith({ "guid=3025391257 ", std::format("ANIM object={} ", repairerId) }, [&] {
					repairer->Kill();
					endedAtDeath = !casts.Any(repairerId);
					// Past the end of the wait, and past a second round of the repair's loop.
					Wait(5000);
				});
				size_t repairs = 0;
				size_t animations = 0;
				for (const auto& line : lines) {
					repairs += line.starts_with("MODIFIER ") ? 1 : 0;
					// The death animation is sent by the kill itself.
					animations += line.starts_with("ANIM ") && TraceField(line, "state=") != "0" ? 1 : 0;
				}
				const bool stillDead = corpse->GetHealth() <= 0.f;
				const bool ranAway = gRanAway;
				gRanAway = false;
				Report("dead-repairer-repairs-nothing", repairing && endedAtDeath && repairs == 0 && stillDead && animations <= 1 && !ranAway,
					std::format("repairing={} endedAtDeath={} repairs={} stillDead={} animations={} ranAway={}", repairing, endedAtDeath,
						repairs, stillDead, animations, ranAway));
				repairer->MarkForDeletion();
				corpse->MarkForDeletion();
				Wait(60);
			}

			// A cast that let go of its agent (nAbility.ReleaseAgent, 0xa65360 clears the instance's +0x2c) runs
			// on after the agent dies, as the death leaf's stop skips it (0xa20dd0); one killed before its
			// release ends. FourShotHail releases at 0.17 s, then hits every 2 s (numticks 5 over 10 s).
			void CheckReleasedCastOutlivesAgent() {
				const auto hail = mLua.GetAbility(utils::hash_id("FourShotHail"));
				if (!hail) {
					Report("released-cast-outlives-agent", false, "no FourShotHail ability");
					return;
				}
				hail->FindNumberedTick();
				const auto& casts = mLua.GetRunningCasts();

				// Whether the dead caster's hail still hit, and whether its cast survived the kill.
				const auto run = [&](const glm::vec3& base, int killAfterMs, bool& runningAfterKill, size_t& hits) {
					auto caster = Spawn();
					auto target = Spawn();
					runningAfterKill = false;
					hits = 0;
					if (!caster || !target) {
						return false;
					}
					caster->SetTeam(2);
					target->SetTeam(1);
					caster->SetPosition(base);
					target->SetPosition(base + glm::vec3(4.f, 0.f, 0.f));
					Wait(60);
					const auto id = caster->GetId();
					hail->Tick(caster, target, target->GetPosition(), 1);
					if (killAfterMs > 0) {
						Wait(killAfterMs);
					}
					const auto tag = std::format("COMBAT target={} source={} ", target->GetId(), id);
					const auto lines = TraceWith({ tag }, [&] {
						caster->Kill();
						runningAfterKill = casts.Any(id);
						// Past the first hit at 0.17 + 2 s.
						Wait(2600);
					});
					for (const auto& line : lines) {
						hits += TraceField(line, "delta=").starts_with("-") ? 0 : 1;
					}
					caster->MarkForDeletion();
					target->MarkForDeletion();
					Wait(60);
					return true;
				};

				bool releasedRuns = false;
				size_t releasedHits = 0;
				bool heldRuns = false;
				size_t heldHits = 0;
				const bool ran = run(glm::vec3(-820.f, 820.f, 0.f), 400, releasedRuns, releasedHits) &&
					run(glm::vec3(-820.f, -820.f, 0.f), 0, heldRuns, heldHits);
				Report("released-cast-outlives-agent", ran && releasedRuns && releasedHits >= 1 && !heldRuns && heldHits == 0,
					std::format("killedAfterRelease running={} hits={} killedBeforeRelease running={} hits={}", releasedRuns,
						releasedHits, heldRuns, heldHits));
			}

			// A player's kill, a revive (a repair's heal) and a second kill count once on the end-of-level panel
			// (KillCredit, INFERRED: the client only shows the number the server sends).
			void CheckReKillCountsOnce() {
				auto hero = Spawn();
				auto mob = Spawn();
				if (!hero || !mob) {
					Report("re-kill-counts-once", false, "no agent");
					return;
				}
				hero->SetPlayerIndex(0);
				hero->SetTeam(1);
				mob->SetTeam(2);
				hero->SetPosition(glm::vec3(820.f, 820.f, 0.f));
				mob->SetPosition(glm::vec3(822.f, 820.f, 0.f));
				Wait(60);

				const auto before = mGame.GetKillsForCheck(0);
				mob->SetHealth(0.f);
				mGame.OnObjectDeath(mob, false, false, hero->GetId());
				const auto afterKill = mGame.GetKillsForCheck(0);
				Wait(60);
				sol::protected_function heal = mState["nGameObject"]["HealDamage"];
				heal(false, mob->GetId(), 500.f, 0.f, 0, false, true);
				const bool revived = mob->GetHealth() > 0.f;
				const auto afterRevive = mGame.GetKillsForCheck(0);
				Wait(60);
				mob->SetHealth(0.f);
				mGame.OnObjectDeath(mob, false, false, hero->GetId());
				const auto afterReKill = mGame.GetKillsForCheck(0);
				Report("re-kill-counts-once", revived && afterKill == before + 1 && afterRevive == before && afterReKill == before + 1,
					std::format("before={} afterKill={} revived={} afterRevive={} afterReKill={}", before, afterKill, revived,
						afterRevive, afterReKill));
				hero->MarkForDeletion();
				mob->MarkForDeletion();
				Wait(60);
			}

			// A script's request of an ability that needs its agent is not served for a dead mob (the brain's
			// queue, 0x9e1540 -> 0xa20c30), and is for a living one.
			void CheckDeadAgentRefusesRequestedCast() {
				auto dead = Spawn();
				auto living = Spawn();
				auto target = Spawn();
				if (!dead || !living || !target) {
					Report("dead-agent-refuses-requested-cast", false, "no agent");
					return;
				}
				dead->SetPosition(glm::vec3(-760.f, 760.f, 0.f));
				living->SetPosition(glm::vec3(-762.f, 760.f, 0.f));
				target->SetPosition(glm::vec3(-750.f, 760.f, 0.f));
				Wait(60);
				dead->Kill();

				sol::protected_function request = mState["ModifierCheckRequestAbility"];
				const auto& casts = mLua.GetRunningCasts();
				const auto called = request("ZelemBasicRanged_Blink", dead->GetId(), target->GetId());
				const bool deadRefused = called.valid() && !casts.Any(dead->GetId());
				request("ZelemBasicRanged_Blink", living->GetId(), target->GetId());
				const bool livingCasts = casts.Any(living->GetId());
				Report("dead-agent-refuses-requested-cast", deadRefused && livingCasts,
					std::format("deadRefused={} livingCasts={}", deadRefused, livingCasts));
				dead->MarkForDeletion();
				living->MarkForDeletion();
				target->MarkForDeletion();
				Wait(60);
			}

			// A revived mob is not left with what its death put on it: its collision comes back and the
			// "dead" graphics state is taken off (OnObjectDeath set both, and nothing undid them).
			void CheckReviveClearsDeadState() {
				auto agent = Spawn();
				if (!agent) {
					Report("revive-clears-dead-state", false, "no agent");
					return;
				}
				agent->SetPosition(glm::vec3(-760.f, -760.f, 0.f));
				Wait(60);
				agent->Kill();
				const bool lostCollision = !agent->HasCollision();
				Wait(60);
				mPackets->clear();
				sol::protected_function heal = mState["nGameObject"]["HealDamage"];
				heal(false, agent->GetId(), 500.f, 0.f, 0, false, true);
				const bool alive = agent->GetHealth() > 0.f;
				const bool collision = agent->HasCollision();
				const bool gfxSent = Saw("SetObjectGfxState");
				Report("revive-clears-dead-state", lostCollision && alive && collision && gfxSent,
					std::format("lostCollision={} alive={} collision={} gfxSent={}", lostCollision, alive, collision, gfxSent));
				agent->MarkForDeletion();
				Wait(60);
			}

			// A repaired robot plays its get-up animation (RepairResurrected's zlm_minn_tc_2_resurrected): the
			// death behavior is left at the revive, so its exit's ResetAnimationState comes before it. It came
			// an update after and cut the animation at 50 ms (1-1, object 299). Its brain's death and revive run
			// for this one mob, as with AI_MOBS on.
			void CheckRevivePlaysResurrected() {
				auto bot = SpawnNoun("ZelemBasicRepair.Noun");
				if (!bot || !bot->GetAI()) {
					Report("revive-plays-resurrected", false, "no agent");
					return;
				}
				bot->GetAI()->SetDeathBehaviorForCheck(true);
				bot->SetPosition(glm::vec3(780.f, 780.f, 0.f));
				Wait(60);

				const auto tag = std::format("object={} ", bot->GetId());
				bool dying = false;
				std::vector<std::string> animations;
				const auto lines = TraceWith({ tag }, [&] {
					bot->Kill();
					Wait(200);
					sol::protected_function revive = mState["ModifierCheckRepairRevive"];
					revive(bot->GetId());
					Wait(1000);
				});
				for (const auto& line : lines) {
					dying = dying || line.find("start=nBehavior_Death") != std::string::npos;
				}
				// The animations from the revive on: the last must be the get-up, with no reset after it.
				bool revived = false;
				for (const auto& line : lines) {
					revived = revived || line.starts_with("CAST ability=1763328248 ");
					if (revived && line.starts_with("ANIM ")) {
						animations.push_back(TraceField(line, "state="));
					}
				}
				const bool getsUp = !animations.empty() && animations.back() == "1980855751";
				std::string seen;
				for (const auto& state : animations) {
					seen += " " + state;
				}
				Report("revive-plays-resurrected", dying && revived && getsUp && bot->GetHealth() > 0.f,
					std::format("dying={} revived={} getsUp={} animations:{}", dying, revived, getsUp, seen));
				bot->MarkForDeletion();
				Wait(60);
			}

			// A mob killed by a critical hit keeps its body for nBehavior_Death's 0.1 s + 3 s, and gets one
			// death animation, the behavior's. The server deleted it on the next update and sent its own melee
			// death animation first, so the behavior's switched it 50 ms in (1-1: 25 crit kills, the captain).
			void CheckCritCorpseStays() {
				auto mob = Spawn();
				if (!mob || !mob->GetAI()) {
					Report("crit-corpse-stays", false, "no agent");
					return;
				}
				mob->GetAI()->SetDeathBehaviorForCheck(true);
				mob->SetPosition(glm::vec3(-780.f, 780.f, 0.f));
				Wait(60);

				const auto id = mob->GetId();
				const uint32_t critical = mState["nHitDescriptors"]["Critical"].get_or(1u);
				mLua.CreatePrivateTable(id)["hitDescriptors"] = critical;
				const auto& objects = mGame.GetObjectManager();
				const auto lines = TraceWith({ std::format("ANIM object={} ", id) }, [&] {
					mob->SetHealth(0.f);
					mGame.OnObjectDeath(mob, true, false, 0);
					Wait(100);
				});
				const auto deathAnimations = CountLines(lines, "ANIM ");
				Wait(2800);
				const bool presentAt3 = objects.Get(id) != nullptr;
				Wait(700);
				const bool goneBy = objects.Get(id) == nullptr;
				Report("crit-corpse-stays", deathAnimations == 1 && presentAt3 && goneBy,
					std::format("deathAnimations={} presentAt3={} goneBy3.6={}", deathAnimations, presentAt3, goneBy));
				if (objects.Get(id)) {
					mob->MarkForDeletion();
				}
				Wait(60);
			}

			// A mob's body lasts nBehavior_Death's 10 s wait and 5 s fade (Behavior_Death: npcFadeOut, fadeTime),
			// then the behavior removes it. The server's 10 s corpse list removed it just before the behavior's
			// wait ran out, so its fadeaway effect went out one update before the body went.
			void CheckCorpseOutlastsDeathTimer() {
				auto mob = Spawn();
				if (!mob || !mob->GetAI()) {
					Report("corpse-outlasts-death-timer", false, "no agent");
					return;
				}
				mob->GetAI()->SetDeathBehaviorForCheck(true);
				mob->SetPosition(glm::vec3(-780.f, -780.f, 0.f));
				Wait(60);

				const auto id = mob->GetId();
				const auto& objects = mGame.GetObjectManager();
				const auto killed = utils::get_milliseconds();
				mob->Kill();
				Wait(10600);
				const bool presentAt10 = objects.Get(id) != nullptr;
				// When the body goes, on the game's clock (wall time): the behavior's own MarkForDelete at
				// about 15.1 s, before the server's fallback at death + 16 s (ScriptedCorpseDeadline).
				uint64_t goneAfter = 0;
				while (objects.Get(id) && utils::get_milliseconds() - killed < 20000) {
					Wait(20);
				}
				if (!objects.Get(id)) {
					goneAfter = utils::get_milliseconds() - killed;
				}
				const uint64_t fallbackMs = Game::ScriptedCorpseDeadline(0, 0);
				const bool byBehavior = goneAfter >= 15000 && goneAfter < fallbackMs;
				Report("corpse-outlasts-death-timer", presentAt10 && byBehavior,
					std::format("presentAt10.6={} goneAfter={}ms fallback={}ms", presentAt10, goneAfter, fallbackMs));
				if (objects.Get(id)) {
					mob->MarkForDeletion();
				}
				Wait(60);
			}

			// A dead NPC's casts end at its death, but for one whose ability says finishOnDeath (+0x152, which
			// the client's death node waits for, 0xa21160). No ability in the game data sets it, so this only
			// keeps the exemption honest for a made-up one. Left to run, a ranged Zelem killed in its Blink
			// windup teleported its body and shot from it, and a killed repair bot went on repairing (play test 5).
			void CheckNpcDeathEndsCasts() {
				constexpr const char* names[] = { "npc-death-ends-casts", "dead-repair-bot-stops" };
				auto mob = Spawn();
				const auto castId = utils::hash_id("ModifierCheckCorpseCast");
				const auto finishId = utils::hash_id("ModifierCheckFinishOnDeath");
				const auto cast = mLua.GetAbility(castId);
				const auto finish = mLua.GetAbility(finishId);
				if (!mob || !cast || !finish) {
					for (const auto name : names) {
						Report(name, false, std::format("mob={} cast={} finish={}", mob != nullptr, cast != nullptr, finish != nullptr));
					}
					return;
				}
				cast->FindNumberedTick();
				finish->FindNumberedTick();
				mob->SetPosition(glm::vec3(740.f, -700.f, 0.f));
				sol::table counts = mState["ModifierCheckCorpseCast"];
				const auto& casts = mLua.GetRunningCasts();
				auto running = [&](uint32_t agent) {
					size_t count = 0;
					for (const auto& entry : casts.Of(agent)) {
						count += casts.IsRunning(entry);
					}
					return count;
				};

				RakNet::CombatData data {};
				data.abilityId = castId;
				data.abilityRank = 1;
				mGame.UseAbility(mob, data);
				data.abilityId = finishId;
				mGame.UseAbility(mob, data);
				Wait(100);
				const auto before = running(mob->GetId());
				mob->Kill();
				Wait(60);
				const auto after = running(mob->GetId());
				const int ended = counts.get_or("ended", 0);
				Wait(1300);
				const int released = counts.get_or("released", 0);
				const int finished = counts.get_or("finished", 0);
				Report(names[0], before == 2 && after == 1 && ended == 1 && released == 0 && finished == 1,
					std::format("before={} after={} ended={} released={} finished={}", before, after, ended, released, finished));
				mob->MarkForDeletion();

				// A repair bot killed while it repairs a dead ally stops (nAbility_Repair loops while its target
				// is dead and never looks at its own agent).
				auto repairer = Spawn();
				auto corpse = Spawn();
				const auto repair = mLua.GetAbility(utils::hash_id("Repair"));
				if (!repairer || !corpse || !repair) {
					Report(names[1], false, repair ? "no agent" : "no Repair ability");
					return;
				}
				repairer->SetPosition(glm::vec3(760.f, -700.f, 0.f));
				corpse->SetPosition(glm::vec3(761.f, -700.f, 0.f));
				corpse->Kill();
				Wait(60);
				repair->FindNumberedTick();
				repair->Tick(repairer, corpse, corpse->GetPosition(), 1);
				Wait(1500);
				const bool repairing = casts.Any(repairer->GetId());
				const auto lines = TraceOf(repairer, [&] {
					repairer->Kill();
					Wait(4000);
				});
				const bool stopped = !casts.Any(repairer->GetId());
				const auto walks = std::count_if(lines.begin(), lines.end(), [](const std::string& line) {
					return line.starts_with("COMMAND ") && line.find("flags=0x020") == std::string::npos;
				});
				Report(names[1], repairing && stopped && walks == 0 && corpse->GetHealth() <= 0,
					std::format("repairing={} stopped={} walks={} corpseHealth={:.0f}", repairing, stopped, walks, corpse->GetHealth()));
				repairer->MarkForDeletion();
				corpse->MarkForDeletion();
				Wait(60);
			}

			// An NPC's death animation goes once: the server sends the one SetAnimationStateToDeath picks from the
			// killing hit (0xa018d0), and nBehavior_Death's call of it 50 ms later sends nothing more. Twice, a
			// death whose shouldInterruptSelf is set restarted with another clip (0x4d8e70), and a critical kill
			// switched from a placeholder (the melee critical death) to its family's death.
			void CheckNpcDeathAnimatesOnce() {
				constexpr const char* name = "npc-death-animates-once";
				const char* kill = R"lua(
					return function(attackerId, targetId, source)
						local target = nObjectManager.GetObject(targetId)
						local snapshot = nAttribute.CreateAttributeSnapshot_FromObject(attackerId)
						target:TakeDamage(nObjectManager.GetObject(attackerId), snapshot, { 1000000, 1000000 }, 0, source, 0, 0)
						nGameObject.SetAnimationStateToDeath(targetId)
					end
				)lua";
				sol::protected_function_result made = mState.safe_script(kill, sol::script_pass_on_error);
				if (!made.valid()) {
					Report(name, false, "no kill script");
					return;
				}
				sol::protected_function killAndDie = made;

				auto sends = std::make_shared<std::map<uint32_t, std::vector<uint32_t>>>();
				mGame.ObservePacketBytes([sends](uint8_t id, const std::vector<uint8_t>& bytes) {
					if (id == static_cast<uint8_t>(RakNet::PacketID::SetAnimationState) && bytes.size() >= 8) {
						(*sends)[Field<uint32_t>(bytes, 0)].push_back(Field<uint32_t>(bytes, 4));
					}
				});
				auto attacker = Spawn();
				auto plain = Spawn();
				auto critical = Spawn();
				std::string details;
				bool good = attacker && plain && critical;
				if (good) {
					attacker->SetPosition(glm::vec3(780.f, -700.f, 0.f));
					plain->SetPosition(glm::vec3(781.f, -700.f, 0.f));
					critical->SetPosition(glm::vec3(781.f, -701.f, 0.f));
					Wait(60);
					sends->clear();
					// A plain physical kill, and a critical Technology energy one.
					// The hits as the victims keep them (a mob's own crit chance can make the first one critical too),
					// read before a critical kill's body goes with its private table.
					using Game::HitDescriptors;
					auto hitOf = [&](const Game::ObjectPtr& victim) {
						const sol::table data = mLua.GetPrivateTable(victim->GetId());
						return data.valid() ? data.get_or<uint32_t>(HitDescriptors::privateKey, 0) : 0u;
					};
					killAndDie(attacker->GetId(), plain->GetId(), 0);
					const auto plainHit = hitOf(plain);
					attacker->SetAttributeValue(Game::AttributeType::AutoCrit, 1.f);
					killAndDie(attacker->GetId(), critical->GetId(), 1);
					const auto criticalHit = hitOf(critical);
					Wait(60);
					const auto& plainSends = (*sends)[plain->GetId()];
					const auto& criticalSends = (*sends)[critical->GetId()];
					// What 0xa018d0 picks for each hit, from the noun's own deaths.
					auto pick = [&](uint32_t hit) {
						const auto& animations = plain->GetNoun() ? plain->GetNoun()->GetCharacterAnimation() : nullptr;
						for (const auto type : Game::HitDescriptors::DeathAnimations(hit)) {
							if (const auto [death, _] = animations ? animations->GetAnimationData(type) : Game::AnimationData { 0u, 0.f }; death != 0) {
								return death;
							}
						}
						return Game::HitDescriptors::fallbackDeathState;
					};
					const auto plainDeath = pick(plainHit);
					const auto criticalDeath = pick(criticalHit);
					good = plain->GetHealth() <= 0 && critical->GetHealth() <= 0 && (criticalHit & HitDescriptors::Critical) &&
						plainSends == std::vector<uint32_t> { plainDeath } && criticalSends == std::vector<uint32_t> { criticalDeath };
					auto list = [](const std::vector<uint32_t>& states) {
						std::string text;
						for (const auto state : states) {
							text += std::format("{}{:#x}", text.empty() ? "" : ",", state);
						}
						return text.empty() ? std::string("none") : text;
					};
					details = std::format("plain={} (hit {:#x} wants {:#x}) critical={} (hit {:#x} wants {:#x}) health={:.0f},{:.0f}", list(plainSends),
						plainHit, plainDeath, list(criticalSends), criticalHit, criticalDeath, plain->GetHealth(), critical->GetHealth());
				}
				mGame.ObservePacketBytes(nullptr);
				Report(name, good, details.empty() ? "no mobs" : details);
				for (const auto& object : { attacker, plain, critical }) {
					if (object) {
						object->MarkForDeletion();
					}
				}
				Wait(60);
			}

			// A script thread that runs on without waiting is stopped with an error after a set count of
			// instructions, from its start and after a wait. Lua::Update resumes threads on the game
			// thread, so one that never waits stopped every update and packet: the 1-1 freeze.
			void CheckRunawayThreadIsStopped() {
				auto stopped = std::make_shared<size_t>(0);
				mLua.SetTraceObserver([stopped](const std::string& line) {
					if (line.starts_with("ERROR ") && line.find("instructions without waiting") != std::string::npos) {
						++*stopped;
					}
				});
				// The threads print their errors.
				std::ostringstream output;
				auto* console = std::cout.rdbuf(output.rdbuf());
				gRanAway = false;
				const auto run = [this](const char* name) {
					auto* thread = mLua.SpawnThread();
					lua_sethook(thread->lua_state(), StopRanAway, LUA_MASKCOUNT, 400'000'000);
					const sol::function function = mState[name];
					return thread->call<void>(function);
				};
				const bool fromStartStopped = !run("ModifierCheckSpins");
				const bool waited = run("ModifierCheckSpinsAfterAWait");
				mLua.Update();
				std::cout.rdbuf(console);
				mLua.SetTraceObserver(nullptr);
				const bool ranAway = gRanAway;
				gRanAway = false;
				Report("runaway-thread-is-stopped", fromStartStopped && waited && *stopped == 2 && !ranAway,
					std::format("fromStartStopped={} waited={} stopped={} guardFired={}", fromStartStopped, waited, *stopped, ranAway));
			}

			// Fear's GoToPoint waits for its walk only when MoveToPointExact answers true, as the client's
			// does (0xa09dc0 pushes its control check). It answered nothing, so each update planned a new
			// walk: Death's Embrace on three dead repair bots planned some 12,700 walks in 5 s. The fear
			// itself (OnAgentDeath) is now refused on a corpse (CorpseRefusesModifier), so it plans none:
			// in 1-1 the killing hit's fear walked 12 corpses off their spot. fear-runs-from-point-to-point
			// checks the walks on a living mob.
			void CheckFearOnCorpsePlansOnce() {
				auto agent = Spawn();
				auto hero = Spawn();
				mLua.GetAbility(utils::hash_id("DeathsEmbrace"));
				if (!agent || !hero || !agent->HasLocomotionData()) {
					Report("fear-on-a-corpse-plans-once", false, "no agent");
					return;
				}
				agent->SetPosition(glm::vec3(-700.f, 700.f, 0.f));
				hero->SetPosition(glm::vec3(-690.f, 700.f, 0.f));
				Wait(100);
				agent->Kill();

				sol::protected_function move = mState["ModifierCheckMoveExact"];
				sol::protected_function_result toUnknown = move(0xFFFFFFF0u, 1.f, 2.f, 3.f);
				const bool unknownRefused = toUnknown.valid() && !toUnknown.get<sol::optional<bool>>().value_or(false);

				sol::protected_function spid = mState["nUtil"]["SPID"];
				uint32_t id = 0;
				const auto lines = TraceOf(agent, [&] {
					id = Request(agent, hero, spid("DeathsEmbraceDebuff"));
					Wait(500);
				});
				const auto goals = CountLines(lines, "GOAL ");
				const auto commands = CountLines(lines, "COMMAND ");
				// A fear (OnAgentDeath) is not started on a corpse at all now (ModifierSystem::Request): asked
				// for by the killing blow after the death, it walked the body for its full 5 s.
				Report("fear-on-a-corpse-plans-once", id == 0 && goals == 0 && commands == 0 && unknownRefused,
					std::format("id={} goals={} commands={} unknownRefused={}", id, goals, commands, unknownRefused));
				if (id != 0 && Manager().Get(id)) {
					mGame.GetModifiers().MarkForDelete(id);
				}
				agent->MarkForDeletion();
				hero->MarkForDeletion();
				Wait(60);
			}

			// A feared mob runs from point to point: GoToPoint waits for each walk and then picks the next
			// one. Given nothing back, it walked to the same point every update and stood there.
			void CheckFearRunsFromPointToPoint() {
				auto agent = Spawn();
				auto other = Spawn();
				if (!agent || !other || !agent->HasLocomotionData()) {
					Report("fear-runs-from-point-to-point", false, "no agent");
					return;
				}
				agent->SetPosition(glm::vec3(-700.f, -700.f, 0.f));
				other->SetPosition(glm::vec3(-690.f, -690.f, 0.f));
				// Quicker than a Hybrid walks, so each run is short: fear halves it.
				agent->SetAttributeValue(Game::AttributeType::NonCombatSpeed, 12.f);
				agent->SetAttributeValue(Game::AttributeType::CombatSpeed, 12.f);
				Wait(100);

				sol::protected_function move = mState["ModifierCheckMoveExact"];
				const auto& at = agent->GetPosition();
				sol::protected_function_result given = move(agent->GetId(), at.x, at.y, at.z);
				const bool answered = given.valid() && given.get<sol::optional<bool>>().value_or(false);

				sol::protected_function spid = mState["nUtil"]["SPID"];
				uint32_t id = 0;
				const auto lines = TraceOf(agent, [&] {
					id = Request(agent, other, spid("Fear"));
					Wait(3000);
				});
				std::set<std::string> goals;
				for (const auto& line : lines) {
					if (line.starts_with("GOAL ")) {
						const auto from = line.find("goal=");
						goals.insert(line.substr(from, line.find(' ', from) - from));
					}
				}
				const auto plans = CountLines(lines, "GOAL ");
				const auto commands = CountLines(lines, "COMMAND ");
				Report("fear-runs-from-point-to-point", answered && id != 0 && goals.size() >= 2 && plans <= 12 && commands <= 12,
					std::format("answered={} id={} plans={} goals={} commands={}", answered, id, plans, goals.size(), commands));
				if (id != 0 && Manager().Get(id)) {
					mGame.GetModifiers().MarkForDelete(id);
				}
				agent->MarkForDeletion();
				other->MarkForDeletion();
				Wait(60);
			}

			// Hero nouns carry their asset ids, written in hex. Read as decimal they were 0, every hero went
			// out with asset 0 in its labsCharacter, and the squad HUD drew no portrait (0x41f950 skips it).
			void CheckHeroNounsHaveAssetIds() {
				const auto& nouns = Game::NounDatabase::Instance();
				const std::array<std::pair<const char*, uint64_t>, 3> heroes { {
					{ "PC_EL_Rogue.Noun", 0xA93AFF21 }, { "PC_SN_Tank.Noun", 0x34740CA }, { "PC_TE_Tank2.Noun", 0x3A3A3AC }
				} };
				bool good = true;
				std::string details;
				for (const auto& [name, expected] : heroes) {
					const auto noun = nouns.Get(utils::hash_id(name));
					const uint64_t assetId = noun ? noun->GetAssetId() : 0;
					good = good && assetId == expected;
					details += std::format("{}=0x{:X} ", name, assetId);
				}
				Report("hero-nouns-carry-their-asset-ids", good, details);
			}

			// A squad goes out with no passive started; the deploy that follows (the swap to the middle hero,
			// Server's GameState::Dungeon) starts the deployed hero's. Wraith's Crushing Dread started at its
			// create and the swap ended it in the same update, before its Tick ran, so its Deactivate failed
			// on what the Tick stores: an ERROR at every level start.
			void CheckSquadStartRunsOnePassive() {
				const auto player = mGame.GetPlayerByIndex(0);
				if (!player) {
					Report("squad-start-runs-one-passive", false, "no player");
					return;
				}
				const std::array<const char*, 3> nouns { "PC_SN_Tank.Noun", "PC_TE_Tank2.Noun", "PC_EL_Rogue.Noun" };
				for (uint32_t i = 0; i < nouns.size(); ++i) {
					Game::Character character;
					character.SetNoun(utils::hash_id(nouns[i]));
					character.SetMaxHealth(200.f);
					character.SetHealth(200.f);
					character.SetMaxMana(200.f);
					character.SetMana(200.f);
					player->SetCharacter(std::move(character), i);
				}
				player->SwapCharacter(0);
				const auto wraith = player->GetCharacterObject(0);
				const auto goliath = player->GetCharacterObject(1);
				if (!wraith || !goliath) {
					Report("squad-start-runs-one-passive", false, "no heroes");
					return;
				}

				auto lines = std::make_shared<std::vector<std::string>>();
				mLua.SetTraceObserver([lines](const std::string& line) {
					lines->push_back(line);
				});
				mGame.SetScriptsReady(true);
				mGame.SendWorldTo(player);
				mGame.SwapCharacter(player, 1);
				Wait(200);
				mLua.SetTraceObserver(nullptr);

				const auto count = [&lines](const std::string& text) {
					return std::count_if(lines->begin(), lines->end(), [&text](const std::string& line) { return line.find(text) != std::string::npos; });
				};
				const auto errors = std::count_if(lines->begin(), lines->end(), [](const std::string& line) { return line.starts_with("ERROR "); });
				const auto wraithStarts = count(std::format("PASSIVE agent={} guid=1896811150 id=", wraith->GetId()));
				const auto goliathStarts = count(std::format("PASSIVE agent={} guid=4157342496 id=", goliath->GetId()));
				const auto goliathEnds = std::count_if(lines->begin(), lines->end(), [agent = std::format(" agent={} ", goliath->GetId())](const std::string& line) {
					return line.starts_with("MODIFIER ended guid=4157342496 ") && line.find(agent) != std::string::npos;
				});
				const bool deployed = player->GetDeployedCharacterObject() == goliath && !goliath->IsInSquadReserve() && wraith->IsInSquadReserve();
				Report("squad-start-runs-one-passive", errors == 0 && wraithStarts == 0 && goliathStarts == 1 && goliathEnds == 0 && deployed,
					std::format("errors={} wraithStarts={} goliathStarts={} goliathEnds={} deployed={}", errors, wraithStarts, goliathStarts,
						goliathEnds, deployed));

				// The other checks have no squad.
				mGame.SetScriptsReady(false);
				for (uint32_t i = 0; i < nouns.size(); ++i) {
					if (const auto hero = player->GetCharacterObject(i)) {
						mGame.GetModifiers().EndAll(hero->GetId());
						hero->MarkForDeletion();
					}
					player->SetCharacter(Game::Character(), i);
				}
				player->SwapCharacter(0);
				Wait(100);
			}

			// Enemies get the level's health and damage (NpcScaling, docs/damage.md): at 1-1 a Hybrid has 60
			// percent of its class's 22 and a Reparatron of its 18 (0x9e2d20), and their hits are as their
			// scripts give them. At 2-1 a hit is x1.39 (DamagePercentIncrease, as 0x9e5a20 scales an NPC's
			// heal), except a hero's, a hero's pet's and one that says IgnoreDifficulty; an NPC's heal is
			// x1.39 too. Whose hit it is comes from the snapshot when there is one (0x9e3140), as ability
			// scripts pass it. The check's game is at level 0, which scales nothing, so this one sets the
			// level and puts it back.
			void CheckEnemyScalingHealthAndHits() {
				auto& chain = mGame.GetChainData();
				const auto savedLevel = chain.GetLevelIndex();
				chain.SetLevelInstance(1);
				auto& objects = mGame.GetObjectManager();
				auto hybrid = objects.Create(utils::hash_id("ZelemBasicHybrid.Noun"));
				auto repair = objects.Create(utils::hash_id("ZelemBasicRepair.Noun"));
				auto pet = objects.Create(utils::hash_id(petNounName));
				auto hero = Spawn();
				auto target = Spawn();
				if (!hybrid || !repair || !pet || !hero || !target) {
					chain.SetLevelInstance(savedLevel);
					Report("enemy-scaling-health-and-hits", false, "no agent");
					return;
				}

				const auto near = [](float value, float expected) { return std::abs(value - expected) < 0.01f; };
				const bool health = near(hybrid->GetMaxHealth(), 13.2f) && near(hybrid->GetHealth(), hybrid->GetMaxHealth()) &&
					near(repair->GetMaxHealth(), 10.8f) && near(repair->GetHealth(), repair->GetMaxHealth());
				sol::protected_function multiplier = mState["nAttribute"]["GetHealthMultiplierForDifficulty"];
				sol::protected_function_result scriptValue = multiplier();
				const float scriptMultiplier = scriptValue.valid() ? scriptValue.get<float>() : 0.f;

				using Game::Descriptors;
				const auto melee = static_cast<Descriptors>(static_cast<uint32_t>(Descriptors::IsMelee) |
					static_cast<uint32_t>(Descriptors::IsBasic) | static_cast<uint32_t>(Descriptors::IsPhysicalDamage));
				const auto ignoring = static_cast<Descriptors>(static_cast<uint32_t>(melee) | static_cast<uint32_t>(Descriptors::IgnoreDifficulty));
				const auto range = [&](const Game::Object* attacker, const Game::AttributesPtr& snapshot, Descriptors descriptors) {
					return Game::ScaleForAttacker(mGame, attacker, snapshot, { 2.f, 6.f }, Game::DamageType::Spacetime,
						Game::DamageSource::Physical, 0.f, descriptors);
				};
				// Snapshots taken as scripts take them (nAttribute.CreateAttributeSnapshot_FromObject).
				sol::protected_function snapshotOf = mState["ModifierCheckSnapshotOf"];
				const auto snapshot = [&](const Game::ObjectPtr& object) -> Game::AttributesPtr {
					sol::protected_function_result result = snapshotOf(object->GetId());
					if (!result.valid() || !result.get<sol::object>().is<Game::AttributesPtr>()) {
						return nullptr;
					}
					return result.get<Game::AttributesPtr>();
				};

				// A hero with Tork's pet. The target takes the hits.
				hero->SetPlayerIndex(0);
				pet->SetOwnerObject(hero);
				pet->SetTeam(hero->GetTeam());
				hybrid->SetAttributeValue(Game::AttributeType::CriticalRating, 0.f);
				pet->SetAttributeValue(Game::AttributeType::CriticalRating, 0.f);
				const auto hybridSnapshot = snapshot(hybrid);
				const auto heroSnapshot = snapshot(hero);
				const auto petSnapshot = snapshot(pet);

				const auto at1 = range(hybrid.get(), nullptr, melee);
				chain.SetLevelInstance(5);
				const auto at5 = range(hybrid.get(), nullptr, melee);
				const auto ignored = range(hybrid.get(), nullptr, ignoring);
				const auto fromHero = range(hero.get(), nullptr, melee);
				const auto hybridSnap = range(nullptr, hybridSnapshot, melee);
				const auto heroSnap = range(hybrid.get(), heroSnapshot, melee);
				const auto petSnap = range(pet.get(), petSnapshot, melee);
				const auto petBare = range(pet.get(), nullptr, melee);
				// A snapshot keeps whose it is when its owner is gone: a Hybrid's is still an enemy's.
				const auto goneSnapshot = snapshot(hybrid);
				if (goneSnapshot) {
					goneSnapshot->SetOwnerObject(nullptr);
				}
				const auto goneSnap = range(nullptr, goneSnapshot, melee);

				// Script hits on a target that cannot dodge, with no critical: one with the Hybrid as the
				// attacker, one with the Hybrid's snapshot and no attacker, and one with the pet's snapshot.
				target->SetAttributeValue(Game::AttributeType::PhysicalDefense, 0.f);
				target->SetAttributeValue(Game::AttributeType::EnergyDefense, 0.f);
				sol::protected_function hit = mState["ModifierCheckHit"];
				sol::protected_function snapshotHit = mState["ModifierCheckSnapshotHit"];
				const auto dealtBy = [&](auto&& deal) {
					target->SetHealth(target->GetMaxHealth());
					const float before = target->GetHealth();
					deal();
					return before - target->GetHealth();
				};
				const float dealt = dealtBy([&] { hit(hybrid->GetId(), target->GetId(), 4.f); });
				const float dealtSnap = dealtBy([&] { snapshotHit(hybrid->GetId(), target->GetId(), 4.f); });
				const float dealtPet = dealtBy([&] { snapshotHit(pet->GetId(), target->GetId(), 4.f); });

				// The Hybrid's own melee (ZelemBasicHybridMelee), cast at the target as its brain casts it:
				// the melee template passes its agent's snapshot and the Hybrid is the attacker. Its damage
				// is 4 for this cast. Away from the origin, where other checks' creatures may stand.
				float dealtCast = -1.f;
				sol::optional<sol::table> meleeScript = mState["nAbility_Zelem_Basic_Hybrid_Melee_Attack"];
				if (meleeScript) {
					const sol::object savedDamage = (*meleeScript)["damage"];
					const auto four = [&] { return mState.create_table_with(1, 4.f, 2, 4.f); };
					(*meleeScript)["damage"] = mState.create_table_with(1, four(), 2, four(), 3, four());
					const glm::vec3 base(1200.f, -1200.f, 0.f);
					hybrid->SetPosition(base);
					target->SetPosition(base + glm::vec3(0.5f, 0.f, 0.f));
					hybrid->SetTeam(2);
					target->SetTeam(1);
					RakNet::CombatData cast {};
					cast.abilityId = utils::hash_id("ZelemBasicHybridMelee");
					cast.abilityRank = 1;
					cast.targetId = target->GetId();
					dealtCast = dealtBy([&] {
						mGame.UseAbility(hybrid, cast);
						for (int waited = 0; waited < 3000 && hybrid->GetLuaThread(); waited += 100) {
							Wait(100);
						}
					});
					(*meleeScript)["damage"] = savedDamage;
				}

				// A heal with no healer's snapshot counts as an NPC's (0x9e5d10): x1.39 too. A pet's does not.
				const auto heal = [&](const Game::AttributesPtr& from) {
					target->SetHealth(1.f);
					return std::get<0>(target->Heal(from, { 4.f, 4.f }, 0.f, Descriptors::IsBasic, true, true));
				};
				const float healed = heal(nullptr);
				const float healedPet = heal(petSnapshot);

				const auto same = [&](const std::tuple<float, float>& got, float low, float high) {
					return near(std::get<0>(got), low) && near(std::get<1>(got), high);
				};
				const auto text = [](const std::tuple<float, float>& got) { return std::format("{:.2f}-{:.2f}", std::get<0>(got), std::get<1>(got)); };
				const bool hits = same(at1, 2.f, 6.f) && same(at5, 2.78f, 8.34f) && same(ignored, 2.f, 6.f) && same(fromHero, 2.f, 6.f) &&
					near(dealt, 5.56f) && near(healed, 5.56f) && near(dealtCast, 5.56f);
				const bool snapshots = hybridSnapshot && heroSnapshot && petSnapshot && goneSnapshot && same(hybridSnap, 2.78f, 8.34f) &&
					same(goneSnap, 2.78f, 8.34f) && same(heroSnap, 2.f, 6.f) && same(petSnap, 2.f, 6.f) && same(petBare, 2.f, 6.f) &&
					near(dealtSnap, 5.56f) && near(dealtPet, 4.f) && near(healedPet, 4.f);
				Report("enemy-scaling-health-and-hits", health && hits && snapshots && near(scriptMultiplier, 0.6f),
					std::format("savedLevel={} hybrid={:.2f}/{:.2f} repair={:.2f}/{:.2f} script={:.2f} at1={} at5={} ignored={} fromHero={} "
						"dealt={:.2f} healed={:.2f} cast={:.2f} hybridSnap={} goneSnap={} heroSnap={} petSnap={} petBare={} "
						"dealtSnap={:.2f} dealtPet={:.2f} healedPet={:.2f}", savedLevel, hybrid->GetHealth(), hybrid->GetMaxHealth(),
						repair->GetHealth(), repair->GetMaxHealth(), scriptMultiplier, text(at1), text(at5), text(ignored), text(fromHero),
						dealt, healed, dealtCast, text(hybridSnap), text(goneSnap), text(heroSnap), text(petSnap), text(petBare),
						dealtSnap, dealtPet, healedPet));

				chain.SetLevelInstance(savedLevel);
				hero->SetPlayerIndex(0xFF);
				hybrid->MarkForDeletion();
				repair->MarkForDeletion();
				pet->MarkForDeletion();
				hero->MarkForDeletion();
				target->MarkForDeletion();
				Wait(100);
			}

			// The orb drops (docs/orbs.md), on a squad of three 200-health, 200-mana heroes, the first deployed.
			// H: while the checks hold the drops off, a kill draws nothing and drops nothing. A: a kill rolls
			// by its class's challenge (ZelemBasicHybrid 6, times 5: one roll at 30%), and the orb is health
			// when the squad is hurt, mana when it is not (0x9fb360). B: a deployed hero dies as in play and
			// the player swaps; its death is put 31 s back and 20 kills are added, so the mob's own death is
			// the 21st and its health orb is a resurrect orb with its noun's PickUpResurrectOrb. C: touching
			// it, with LEVEL_OBJECTIVES off, brings the dead hero back with half its health. D: a health orb
			// heals a hurt hero who walks into it and stays for a full one; hurt while still inside, the hero
			// takes it only when it comes back in. E: a health obelisk's touch drops by its marker's challenge
			// (100, times 5: five orbs). F: a dropped orb goes at its noun's lifetime (30 s).
			void CheckOrbDrops() {
				const auto player = mGame.GetPlayerByIndex(0);
				if (!player) {
					Report("kill-drops-health-orbs-for-the-hurt", false, "no player");
					return;
				}
				const glm::vec3 base(-900.f, 400.f, 0.f);
				const std::array<const char*, 3> nouns { "PC_SN_Tank.Noun", "PC_TE_Tank2.Noun", "PC_EL_Rogue.Noun" };
				const auto makeSquad = [&](float deadSlotHealth) {
					for (uint32_t i = 0; i < nouns.size(); ++i) {
						Game::Character character;
						character.SetNoun(utils::hash_id(nouns[i]));
						character.SetMaxHealth(200.f);
						character.SetHealth(i == 1 ? deadSlotHealth : 200.f);
						character.SetMaxMana(200.f);
						character.SetMana(200.f);
						player->SetCharacter(std::move(character), i);
						if (const auto hero = player->GetCharacterObject(i)) {
							hero->SetPosition(base);
							hero->SetInSquadReserve(i != 0);
						}
					}
					player->SwapCharacter(0);
				};
				const auto endSquad = [&] {
					for (uint32_t i = 0; i < nouns.size(); ++i) {
						if (const auto hero = player->GetCharacterObject(i)) {
							mGame.GetModifiers().EndAll(hero->GetId());
							hero->MarkForDeletion();
						}
						player->SetCharacter(Game::Character(), i);
					}
					player->SwapCharacter(0);
				};

				auto lines = std::make_shared<std::vector<std::string>>();
				mLua.SetTraceObserver([lines](const std::string& line) {
					if (line.starts_with("ORB ") || line.starts_with("RESURRECT ")) {
						lines->push_back(line);
					}
				});
				const auto orbsOf = [&](uint32_t objectId) {
					std::vector<Game::ObjectPtr> orbs;
					const auto prefix = std::format("ORB drop object={} orb=", objectId);
					for (const auto& line : *lines) {
						if (line.starts_with(prefix)) {
							const auto id = static_cast<uint32_t>(std::stoul(line.substr(prefix.size())));
							if (auto orb = mGame.GetObjectManager().Get(id)) {
								orbs.push_back(std::move(orb));
							}
						}
					}
					return orbs;
				};
				const auto nounOf = [](const Game::ObjectPtr& object) {
					return object && object->GetNoun() ? object->GetNoun()->GetId() : 0u;
				};
				const auto killMob = [&](float units, uint32_t below) {
					Game::ScriptedDirectorRandom random({ units }, { below });
					mGame.SetOrbRandomForCheck(&random);
					auto mob = Spawn();
					if (!mob) {
						mGame.SetOrbRandomForCheck(nullptr);
						return std::make_pair(std::vector<Game::ObjectPtr>(), false);
					}
					mob->SetTeam(2);
					mob->SetPosition(base + glm::vec3(10.f, 0.f, 0.f));
					mob->Kill();
					mGame.SetOrbRandomForCheck(nullptr);
					const bool allDrawn = random.UnitsLeft() == 0 && random.PicksLeft() == 0 && random.Overruns() == 0;
					return std::make_pair(orbsOf(mob->GetId()), allDrawn);
				};
				const auto healthOrb = utils::hash_id("HealthOrb.Noun");
				const auto manaOrb = utils::hash_id("ManaOrb.Noun");
				const auto resurrectOrb = utils::hash_id("ResurrectOrb.Noun");
				// The gate starts as at a level's start, whatever the other checks' deaths and kills did.
				mGame.GetResurrectOrbGate().Reset();

				// H: held off (RunAll), a kill whose draws would drop an orb draws nothing.
				{
					Game::ScriptedDirectorRandom random({ 0.f }, { 0 });
					mGame.SetOrbRandomForCheck(&random);
					auto mob = Spawn();
					size_t held = 0;
					bool undrawn = false;
					if (mob) {
						mob->SetTeam(2);
						mob->SetPosition(base + glm::vec3(10.f, 0.f, 0.f));
						mob->Kill();
						held = orbsOf(mob->GetId()).size();
						undrawn = random.UnitsLeft() == 1 && random.PicksLeft() == 1;
					}
					mGame.SetOrbRandomForCheck(nullptr);
					Report("orb-drops-held-for-other-checks", mob && held == 0 && undrawn, std::format("orbs={} undrawn={}", held, undrawn));
				}
				mGame.SetOrbDropsForCheck(true);

				// A: the deployed hero at 10%: (0.1 + 1 + 1) / 3 = 0.7 health, so health is 3.5 / 5.5 = 0.64 of
				// the weight and Unit 0.6 is a health orb; at full health it is 0.5, and the same draw is mana.
				makeSquad(200.f);
				const auto deployed = player->GetDeployedCharacterObject();
				if (!deployed) {
					Report("kill-drops-health-orbs-for-the-hurt", false, "no squad");
					mLua.SetTraceObserver(nullptr);
					endSquad();
					mGame.SetOrbDropsForCheck(false);
					return;
				}
				deployed->SetHealth(20.f);
				Wait(60);
				const auto [hurtOrbs, hurtDrawn] = killMob(0.6f, 0);
				deployed->SetHealth(200.f);
				Wait(60);
				const auto [fullOrbs, fullDrawn] = killMob(0.6f, 0);
				const auto [missOrbs, missDrawn] = killMob(0.f, 30);
				const bool hurtGood = hurtOrbs.size() == 1 && nounOf(hurtOrbs[0]) == healthOrb && hurtDrawn;
				const bool fullGood = fullOrbs.size() == 1 && nounOf(fullOrbs[0]) == manaOrb && fullDrawn;
				const float landed = hurtOrbs.empty() ? -1.f : glm::length(glm::vec2(hurtOrbs[0]->GetPosition() - (base + glm::vec3(10.f, 0.f, 0.f))));
				Report("kill-drops-health-orbs-for-the-hurt", hurtGood && fullGood && missOrbs.empty() && landed >= 2.4f && landed < 3.2f,
					std::format("hurt={} kind={} full={} kind={} at30={} landed={:.2f}m", hurtOrbs.size(), hurtOrbs.empty() ? 0 : nounOf(hurtOrbs[0]) == healthOrb,
						fullOrbs.size(), fullOrbs.empty() ? 0 : nounOf(fullOrbs[0]) == manaOrb, missOrbs.size(), landed));
				for (const auto& orb : hurtOrbs) {
					orb->MarkForDeletion();
				}
				for (const auto& orb : fullOrbs) {
					orb->MarkForDeletion();
				}
				endSquad();
				Wait(60);

				// B: slot 1's hero dies deployed (OnHeroDeath), and the player swaps back to slot 0. Unit 0 is not
				// mana, and the gate opens on the mob's own death: a resurrect orb.
				makeSquad(200.f);
				auto& gate = mGame.GetResurrectOrbGate();
				const auto droppedBefore = gate.Dropped();
				int64_t deathAgoMs = -1;
				if (const auto dying = player->GetCharacterObject(1), first = player->GetCharacterObject(0); dying && first) {
					player->SwapCharacter(1);
					dying->SetInSquadReserve(false);
					first->SetInSquadReserve(true);
					dying->Kill();
					if (gate.GetLastDeathMs() != 0) {
						deathAgoMs = static_cast<int64_t>(utils::get_milliseconds()) - static_cast<int64_t>(gate.GetLastDeathMs());
					}
					player->SwapCharacter(0);
					dying->SetInSquadReserve(true);
					first->SetInSquadReserve(false);
				}
				const float deadHealth = player->GetCharacter(1).GetHealth();
				gate.AgeDeathForCheck(31000);
				for (int i = 0; i < 20; ++i) {
					gate.OnKill();
				}
				Wait(60);
				// The mob's own death is the 21st kill since the hero's.
				const auto [resurrectOrbs, resurrectDrawn] = killMob(0.f, 0);
				const auto orb = resurrectOrbs.size() == 1 ? resurrectOrbs[0] : nullptr;
				const auto* orbData = orb ? orb->GetInteractableData().get() : nullptr;
				const bool resurrectGood = orb && nounOf(orb) == resurrectOrb && orbData && orbData->GetAbility() == utils::hash_id("PickUpResurrectOrb") &&
					orbData->GetUsesAllowed() == 1 && gate.Dropped() == droppedBefore + 1 && gate.GetLastDeathMs() == 0 && resurrectDrawn;
				const bool deathSeen = deathAgoMs >= 0 && deathAgoMs < 1000 && deadHealth <= 0.f;
				Report("dead-squad-member-makes-a-resurrect-orb", resurrectGood && deathSeen,
					std::format("deathAgo={}ms labs={:.0f} orbs={} resurrect={} ability={} uses={} dropped={} deathCleared={}", deathAgoMs, deadHealth,
						resurrectOrbs.size(), orb && nounOf(orb) == resurrectOrb,
						orbData ? orbData->GetAbility() == utils::hash_id("PickUpResurrectOrb") : false, orbData ? orbData->GetUsesAllowed() : -1,
						gate.Dropped() - droppedBefore, gate.GetLastDeathMs() == 0));

				// C: the deployed hero touches it (ACTION type 11), as the client sends it, with the level
				// objectives off: a resurrect orb is touched with the orb drops alone.
				{
					const auto hero = player->GetDeployedCharacterObject();
					const auto dead = player->GetCharacterObject(1);
					auto sent = std::make_shared<std::vector<SentPacket>>();
					mGame.ObservePacketBytes([sent](uint8_t id, const std::vector<uint8_t>& bytes) {
						sent->push_back({ id, bytes, utils::get_milliseconds() });
					});
					HeroRig rig;
					rig.sent = sent;
					bool revived = false;
					bool accepted = false;
					bool orbGone = false;
					float health = -1.f;
					if (orb && hero && dead) {
						hero->SetPosition(orb->GetPosition() + glm::vec3(0.5f, 0.f, 0.f));
						Wait(60);
						const std::string objectives = Game::Config::Get(Game::ConfigKey::CONFIG_LEVEL_OBJECTIVES);
						Game::Config::Set(Game::ConfigKey::CONFIG_LEVEL_OBJECTIVES, "false");
						auto touch = HeroCommand(hero, nullptr, RakNet::ActionCommand::UseInteractableObject, 121, 0);
						touch.value = orb->GetId();
						mGame.DriveActionCommand(hero, touch, 0);
						const auto reply = rig.Reply(1, 121);
						accepted = reply && Field<uint32_t>(reply->bytes, 0x04) == utils::hash_id("PickUpResurrectOrb");
						RunHero(2500, [&] { return rig.Reply(4, 121).has_value(); });
						Game::Config::Set(Game::ConfigKey::CONFIG_LEVEL_OBJECTIVES, objectives);
						Wait(100);
						health = dead->GetHealth();
						revived = std::abs(health - 100.f) <= 1.f && player->GetCharacter(1).GetHealth() > 99.f;
						orbGone = orb->IsMarkedForDeletion() || !mGame.GetObjectManager().Get(orb->GetId());
					}
					mGame.ObservePacketBytes(nullptr);
					const bool traced = std::any_of(lines->begin(), lines->end(), [](const std::string& line) {
						return line.starts_with("RESURRECT ") && line.ends_with(" slot=1 health=100");
					});
					Report("resurrect-orb-pickup-revives-the-hero", accepted && revived && orbGone && traced,
						std::format("accepted={} health={:.1f} labs={:.1f} orbGone={} traced={}", accepted, health, player->GetCharacter(1).GetHealth(), orbGone, traced));
				}
				endSquad();
				Wait(60);

				// D: a health orb on a hero at half health; then one on a full hero, who is then hurt inside it,
				// steps out and comes back in.
				makeSquad(200.f);
				{
					const auto hero = player->GetDeployedCharacterObject();
					bool healed = false;
					bool picked = false;
					bool kept = false;
					bool keptInside = false;
					bool takenOnEntry = false;
					size_t fulls = 0;
					float after = -1.f;
					float inside = -1.f;
					float reentered = -1.f;
					if (hero) {
						hero->SetHealth(100.f);
						auto first = mGame.GetObjectManager().Create(healthOrb);
						first->SetPosition(hero->GetPosition());
						Wait(150);
						after = hero->GetHealth();
						healed = std::abs(after - 120.f) <= 0.5f;
						picked = first->IsMarkedForDeletion() || !mGame.GetObjectManager().Get(first->GetId());

						hero->SetHealth(200.f);
						auto second = mGame.GetObjectManager().Create(healthOrb);
						second->SetPosition(hero->GetPosition());
						Wait(500);
						kept = !second->IsMarkedForDeletion() && hero->GetHealth() == 200.f;
						fulls = std::count_if(lines->begin(), lines->end(), [&](const std::string& line) {
							return line == std::format("ORB full object={} orb={}", hero->GetId(), second->GetId());
						});

						// Hurt while it stays inside: no pickup until it comes back in.
						hero->SetHealth(100.f);
						Wait(150);
						inside = hero->GetHealth();
						keptInside = !second->IsMarkedForDeletion() && std::abs(inside - 100.f) <= 0.5f;
						const auto at = hero->GetPosition();
						hero->SetPosition(at + glm::vec3(10.f, 0.f, 0.f));
						Wait(60);
						hero->SetPosition(at);
						Wait(150);
						reentered = hero->GetHealth();
						takenOnEntry = (second->IsMarkedForDeletion() || !mGame.GetObjectManager().Get(second->GetId())) && std::abs(reentered - 120.f) <= 0.5f;
						second->MarkForDeletion();
					}
					Report("health-orb-pickup-heals-and-full-keeps-it", healed && picked && kept && fulls == 1,
						std::format("health={:.1f} picked={} kept={} fulls={}", after, picked, kept, fulls));
					Report("full-hero-takes-the-orb-on-its-next-entry", keptInside && takenOnEntry,
						std::format("inside={:.1f} kept={} reentered={:.1f} taken={}", inside, keptInside, reentered, takenOnEntry));
				}

				// E: a health obelisk made from a marker as zelems_1_Obelisk_1 places it, touched. The hero is
				// full again after D, so it picks up none of the orbs that land by it before they are counted.
				{
					const auto hero = player->GetDeployedCharacterObject();
					if (hero) {
						hero->SetHealth(hero->GetMaxHealth());
					}
					const std::string xml =
						"<entry>"
							"<markerName>prefab_health_obelisk.Noun</markerName>"
							"<markerId>2561056523</markerId>"
							"<nounDef>prefab_health_obelisk.Noun</nounDef>"
							"<SharedComponentData><interactable>"
								"<numUsesAllowed>1</numUsesAllowed>"
								"<interactableAbility>InteractHealthObelisk</interactableAbility>"
								"<challengeValue>100</challengeValue>"
							"</interactable></SharedComponentData>"
						"</entry>";
					pugi::xml_document document;
					auto marker = std::make_shared<Game::Marker>();
					Game::ObjectPtr obelisk;
					if (document.load_string(xml.c_str())) {
						marker->Read(document.child("entry"));
						obelisk = mGame.GetObjectManager().Create(marker);
					}
					size_t drops = 0;
					bool accepted = false;
					int32_t challenge = -1;
					if (obelisk && hero) {
						challenge = obelisk->GetInteractableData() ? obelisk->GetInteractableData()->GetChallengeValue() : -1;
						obelisk->SetPosition(hero->GetPosition() + glm::vec3(0.f, 1.f, 0.f));
						auto sent = std::make_shared<std::vector<SentPacket>>();
						mGame.ObservePacketBytes([sent](uint8_t id, const std::vector<uint8_t>& bytes) {
							sent->push_back({ id, bytes, utils::get_milliseconds() });
						});
						HeroRig rig;
						rig.sent = sent;
						Game::ScriptedDirectorRandom random(std::vector<float>(5, 0.f), std::vector<uint32_t>(5, 0));
						mGame.SetOrbRandomForCheck(&random);
						auto touch = HeroCommand(hero, nullptr, RakNet::ActionCommand::UseInteractableObject, 122, 0);
						touch.value = obelisk->GetId();
						mGame.DriveActionCommand(hero, touch, 0);
						accepted = rig.Reply(1, 122).has_value();
						RunHero(2500, [&] { return rig.Reply(4, 122).has_value(); });
						Wait(100);
						mGame.SetOrbRandomForCheck(nullptr);
						mGame.ObservePacketBytes(nullptr);
						const auto orbs = orbsOf(obelisk->GetId());
						drops = orbs.size();
						for (const auto& dropped : orbs) {
							dropped->MarkForDeletion();
						}
						obelisk->MarkForDeletion();
					}
					Report("health-obelisk-drops-by-challenge", accepted && challenge == 100 && drops == 5,
						std::format("accepted={} challenge={} orbs={}", accepted, challenge, drops));
				}

				// F: a dropped orb, away from the hero, is still there at 29 s and gone at 30 s (the time is
				// put forward).
				{
					const auto [dropped, droppedDrawn] = killMob(0.f, 0);
					const auto lone = dropped.size() == 1 ? dropped[0] : nullptr;
					const auto goneNow = [&] {
						return lone && (lone->IsMarkedForDeletion() || !mGame.GetObjectManager().Get(lone->GetId()));
					};
					Wait(60);
					const bool first = lone && !goneNow();
					mGame.AgeOrbsForCheck(29000);
					Wait(60);
					const bool at29 = lone && !goneNow();
					mGame.AgeOrbsForCheck(1000);
					Wait(60);
					const bool at30 = goneNow();
					if (lone) {
						lone->MarkForDeletion();
					}
					Report("dropped-orb-goes-at-its-lifetime", first && at29 && at30 && droppedDrawn,
						std::format("orbs={} stays={} at29={} goneAt30={}", dropped.size(), first, at29, at30));
				}

				mLua.SetTraceObserver(nullptr);
				endSquad();
				Wait(100);
				mGame.SetOrbDropsForCheck(false);
			}

			// A channel that ends on StartedNewAction, as Sleeping Cloud's does, survives its own start,
			// ends when its agent casts again (an ability that needs its agent) and when it is given
			// somewhere to go (MoveToObject, 0xa149c0).
			void CheckChannelEndsOnNewAction() {
				auto agent = Spawn();
				auto target = Spawn();
				const auto channelId = utils::hash_id("ModifierCheckChannel");
				mLua.GetAbility(channelId)->FindNumberedTick();
				sol::table channel = mState["ModifierCheckChannel"];

				RakNet::CombatData cast {};
				cast.abilityId = channelId;
				cast.abilityRank = 1;
				mGame.UseAbility(agent, cast);
				Wait(100);
				const bool survivesStart = channel.get_or("ended", 0) == 0 && agent->GetLuaThread() != nullptr;

				mGame.UseAbility(agent, cast);
				Wait(100);
				const bool endsOnCast = channel.get_or("ended", 0) == 1 && agent->GetLuaThread() != nullptr;

				sol::protected_function moveTo = mState["Locomotion"]["MoveToObject"];
				moveTo(agent->GetId(), target->GetId());
				Wait(100);
				const bool endsOnMove = channel.get_or("ended", 0) == 2 && agent->GetLuaThread() == nullptr;

				Report("channel-ends-on-new-action", survivesStart && endsOnCast && endsOnMove,
					"survivesStart=" + std::to_string(survivesStart) + " endsOnCast=" + std::to_string(endsOnCast) +
					" endsOnMove=" + std::to_string(endsOnMove) + " ended=" + std::to_string(channel.get_or("ended", 0)));
			}

			// When the agent's last modifier of a GUID ends, its casts and modifiers hear
			// LostModifierOfType with that GUID (0x9e1261). A watcher that answers false on its GUID ends.
			void CheckLostModifierEndsWatcher(uint32_t slow) {
				auto agent = Spawn();
				const auto watcherId = utils::hash_id("ModifierCheckWatcher");
				mLua.GetAbility(watcherId)->FindNumberedTick();
				sol::table watcher = mState["ModifierCheckWatcher"];
				watcher["watched"] = slow;

				const auto id = Request(agent, agent, slow);
				RakNet::CombatData cast {};
				cast.abilityId = watcherId;
				cast.abilityRank = 1;
				mGame.UseAbility(agent, cast);
				Wait(100);
				const bool running = id != 0 && agent->GetLuaThread() != nullptr && watcher.get_or("ended", 0) == 0;

				mGame.GetModifiers().MarkForDelete(id);
				Wait(100);
				const bool ended = agent->GetLuaThread() == nullptr && watcher.get_or("ended", 0) == 1;

				Report("lost-modifier-ends-watcher", running && ended && watcher.get_or("heard", 0) == 1,
					"id=" + std::to_string(id) + " running=" + std::to_string(running) + " ended=" + std::to_string(ended) +
					" heard=" + std::to_string(watcher.get_or("heard", 0)));
			}

			// The game's FieldMedicHealthBuff ends when its hero leaves the field (PlayerSwap).
			void CheckSwapEndsFieldMedicBuff() {
				auto agent = Spawn();
				sol::protected_function spid = mState["nUtil"]["SPID"];
				const auto id = Request(agent, agent, spid("FieldMedicHealthBuff"));
				Wait(100);
				const auto& modifiers = mGame.GetModifiers().GetManager();
				const bool started = id != 0 && modifiers.Get(id) != nullptr;

				if (auto events = mGame.GetActionEvents()) {
					events->PlayerSwap(agent->GetId());
				}
				Wait(100);
				const bool ended = modifiers.Get(id) == nullptr;

				Report("swap-ends-field-medic-buff", started && ended,
					"id=" + std::to_string(id) + " started=" + std::to_string(started) + " ended=" + std::to_string(ended));
			}

			// ZelemBasicMelee's AI definition names its passive, which no script requests.
			void CheckMobPassiveStartsOnce() {
				auto mob = mGame.GetObjectManager().Create(utils::hash_id(passiveNounName));
				if (!mob || !mob->GetNoun()) {
					Report("mob-passive-starts-once", false, "no ZelemBasicMelee noun");
					return;
				}

				Game::PassiveModifiers passives(mLua);
				const uint32_t first = passives.Start(mob);
				const uint32_t second = passives.Start(mob);

				const auto running = Manager().GetAll(mob->GetId());
				const bool isPassive = running.size() == 1 &&
					Manager().Get(running.front())->spec.guid == utils::hash_id("ZelemBasicMeleePassive");
				Report("mob-passive-starts-once", isPassive && first != 0 && second == 0,
					"running=" + std::to_string(running.size()) + " second=" + std::to_string(second) +
					" named=" + std::to_string(Game::PassiveModifiers::NamedBy(*mob->GetNoun())) +
					" ai=" + std::to_string(mob->GetNoun()->GetAIDefinition() != nullptr));
			}

			// Beams (twin laser, plasma wall) ask for what lies along a line, with the game's own call.
			void CheckLineFindsMobOnIt() {
				auto mob = Spawn();
				if (!mob) {
					Report("line-finds-mob-on-it", false, "no mob");
					return;
				}
				const auto at = mob->GetPosition();
				sol::protected_function along = mState["nObjectManager"]["GetObjectsAlongLine"];
				auto countOn = [&](float sideways) -> size_t {
					sol::protected_function_result result = along(at.x - 10, at.y + sideways, at.z + 0.5f, at.x + 10, at.y + sideways, at.z + 0.5f, 0);
					if (!result.valid() || result.get_type() != sol::type::table) {
						return SIZE_MAX;
					}
					size_t found = 0;
					for (const auto& entry : result.get<sol::table>()) {
						found += entry.second.as<uint32_t>() == mob->GetId();
					}
					return found;
				};

				// New objects reach the spatial index on a later update, which can take a few.
				size_t onLine = 0;
				for (int waited = 0; waited < 500 && onLine == 0; waited += 20) {
					Wait(20);
					onLine = countOn(0);
				}
				const size_t beside = countOn(20);
				Report("line-finds-mob-on-it", onLine == 1 && beside == 0,
					"on=" + std::to_string(onLine) + " beside=" + std::to_string(beside));
				mob->MarkForDeletion();
			}

			// A packet the offline client was sent, with its bytes after the id and when (the real clock).
			struct SentPacket {
				uint8_t id = 0;
				std::vector<uint8_t> bytes;
				uint64_t at = 0;
			};

			template<typename T>
			static T Field(const std::vector<uint8_t>& bytes, size_t offset) {
				T value {};
				if (offset + sizeof(T) <= bytes.size()) {
					std::memcpy(&value, bytes.data() + offset, sizeof(T));
				}
				return value;
			}

			// An action command as the client builds it (0x4def10, 0x4d53c0): an ability (the basic, index 0,
			// unless index says otherwise; a squad ability with type 6) at the target, or a type 10.
			static RakNet::ActionCommandData HeroCommand(const Game::ObjectPtr& hero, const Game::ObjectPtr& target,
				RakNet::ActionCommand type, uint8_t sync, uint32_t userData, uint8_t index = 0) {
				RakNet::ActionCommandData command {};
				command.data.type = type;
				command.data.unk[0] = sync;
				command.data.objectId = hero->GetId();
				command.data.inputSyncStamp = hero->GetInputSyncStamp();
				command.data.position = hero->GetPosition();
				command.data.orientation = hero->GetOrientation();
				if (type == RakNet::ActionCommand::UseCharacterAbility || type == RakNet::ActionCommand::UseSquadAbility) {
					command.ability.targetId = target ? target->GetId() : 0;
					command.ability.cursorPosition = target ? target->GetPosition() : hero->GetPosition();
					command.ability.targetPosition = command.ability.cursorPosition;
					command.ability.index = index;
					command.ability.rank = 1;
					command.ability.userData = userData;
				}
				return command;
			}

			// A player's basic attacks, driven as the client sends them, on the Sentinel's basic: three swings
			// in sequence (hit 0.2/0.2/0.3, release 0.5/0.5/0.9, cooldown 0.5 paid at the hit). The client
			// predicts each with the step the last reply gave (0x4d5a90), so the server plays the step the
			// request carries, replies the next one (0x9de510), gates the animation with the request's sync
			// so the client keeps its own (0x53a1f0), commits at the release (0x9e0ae0), and sends the
			// type-4 release when the swing lets go of the hero (0x9e09d0). docs/sync.md, hero actions.
			void CheckHeroRequests() {
				constexpr const char* names[] = { "hero-request-step-gate-commit", "hero-held-request-waits-for-ready",
					"hero-attack-speed-scales-reply", "hero-cancel-keeps-swing" };
				const auto abilityId = utils::hash_id("EnergySentinelBasic");
				const auto ability = mLua.GetAbility(abilityId);
				auto hero = mGame.GetObjectManager().Create(utils::hash_id("PC_TE_Tank2.Noun"));
				auto enemy = Spawn();
				sol::optional<sol::table> sequence = mState["nAbility"]["scripts"]["EnergySentinelBasic"]["animationSequence"];
				if (!ability || !hero || !enemy || !hero->HasLocomotionData() || !sequence) {
					for (const auto name : names) {
						Report(name, false, std::format("ability={} hero={} sequence={}", ability != nullptr, hero != nullptr, sequence.has_value()));
					}
					return;
				}
				auto stateOf = [&](uint32_t step) {
					return (*sequence)[step + 1]["animationstate"].get_or<uint32_t>(0);
				};

				// Away from the other checks' creatures; the enemy well inside the swing's reach (3.5).
				const glm::vec3 base(-400.f, 400.f, 0.f);
				hero->SetPosition(base);
				hero->SetTeam(1);
				hero->SetPlayerIndex(0);
				hero->SetAttributeValue(Game::AttributeType::MaxHealth, mobHealth);
				hero->SetHealth(mobHealth);
				hero->SetAttributeValue(Game::AttributeType::AttackSpeedScale, 0.f);
				enemy->SetTeam(2);
				enemy->SetPosition(base + glm::vec3(2.f, 0.f, 0.f));
				Wait(100);

				auto sent = std::make_shared<std::vector<SentPacket>>();
				mGame.ObservePacketBytes([sent](uint8_t id, const std::vector<uint8_t>& bytes) {
					sent->push_back({ id, bytes, utils::get_milliseconds() });
				});
				std::vector<std::string> actions;
				mLua.SetTraceObserver([&actions](const std::string& line) {
					if (line.starts_with("ACTION ")) {
						actions.push_back(line);
					}
				});

				constexpr auto responseId = static_cast<uint8_t>(RakNet::PacketID::ActionCommandResponse);
				constexpr auto animationId = static_cast<uint8_t>(RakNet::PacketID::SetAnimationState);
				// Copies: the list grows as packets go.
				auto reply = [&](uint8_t type, uint8_t sync) -> std::optional<SentPacket> {
					for (const auto& packet : *sent) {
						if (packet.id == responseId && packet.bytes.size() >= 0x38 && packet.bytes[1] == type && packet.bytes[0] == sync) {
							return packet;
						}
					}
					return std::nullopt;
				};
				auto animation = [&](uint32_t gate) -> std::optional<SentPacket> {
					for (const auto& packet : *sent) {
						if (packet.id == animationId && packet.bytes.size() >= 0x19 && Field<uint32_t>(packet.bytes, 0) == hero->GetId() &&
							Field<uint32_t>(packet.bytes, 0x15) == gate) {
							return packet;
						}
					}
					return std::nullopt;
				};
				// What the server loop does: an update, then the held requests.
				auto run = [&](int milliseconds, const std::function<bool()>& done) {
					for (int waited = 0; waited < milliseconds && !done(); waited += 10) {
						std::this_thread::sleep_for(std::chrono::milliseconds(10));
						mGame.Update();
						mGame.UpdateHeldRequests();
					}
				};
				auto describe = [&](const std::optional<SentPacket>& packet) {
					if (!packet) {
						return std::string("none");
					}
					const auto start = Field<uint64_t>(packet->bytes, 0x10);
					return std::format("index={} step={} userData={} commit=+{} cooldown=+{}", Field<uint32_t>(packet->bytes, 0x08),
						static_cast<int32_t>(Field<uint32_t>(packet->bytes, 0x30)), static_cast<int32_t>(Field<uint32_t>(packet->bytes, 0x34)),
						static_cast<int64_t>(Field<uint64_t>(packet->bytes, 0x18) - start), static_cast<int64_t>(Field<uint64_t>(packet->bytes, 0x20) - start));
				};
				auto times = [&](const std::optional<SentPacket>& packet, size_t offset) {
					return packet ? static_cast<int64_t>(Field<uint64_t>(packet->bytes, offset) - Field<uint64_t>(packet->bytes, 0x10)) : -1;
				};

				// 1. A request that carries step 1.
				mPackets->clear();
				mGame.DriveActionCommand(hero, HeroCommand(hero, enemy, RakNet::ActionCommand::UseCharacterAbility, 21, 1), abilityId);
				const auto names1 = *mPackets;
				const auto first = reply(1, 21);
				const auto firstAnimation = animation(21);
				// The pose went with the reply, before the script's animation, not on the next update.
				const auto at = [&](std::string_view name) {
					return std::find(names1.begin(), names1.end(), name) - names1.begin();
				};
				const bool poseWithReply = at("ActionCommandResponse") < at("LocomotionDataUpdate") &&
					at("LocomotionDataUpdate") < at("SetAnimationState") && at("SetAnimationState") < static_cast<ptrdiff_t>(names1.size());
				const auto firstStart = first ? Field<uint64_t>(first->bytes, 0x10) : 0;
				const bool firstFields = first && Field<uint32_t>(first->bytes, 0x04) == abilityId && Field<uint32_t>(first->bytes, 0x08) == 0 &&
					Field<uint32_t>(first->bytes, 0x30) == 1 && Field<uint32_t>(first->bytes, 0x34) == 2 &&
					times(first, 0x18) == 500 && times(first, 0x20) == 700;
				const bool firstGate = firstAnimation && Field<uint32_t>(firstAnimation->bytes, 0x04) == stateOf(1) &&
					std::abs(Field<float>(firstAnimation->bytes, 0x11) - 1.f) < 0.001f &&
					Field<uint64_t>(firstAnimation->bytes, 0x08) >= firstStart && Field<uint64_t>(firstAnimation->bytes, 0x08) <= firstStart + 50;

				// 2. The held button asks again at once, well inside the swing's busy window: no answer until the
				// swing has let go and its cooldown, paid at the hit, is over (0.2 + 0.5 s).
				mGame.DriveActionCommand(hero, HeroCommand(hero, enemy, RakNet::ActionCommand::UseCharacterAbility, 22, 2), abilityId);
				const bool heldAtOnce = !reply(1, 22).has_value() && !reply(2, 22).has_value();
				run(2000, [&] { return reply(1, 22).has_value() && reply(4, 21).has_value(); });
				const auto firstRelease = reply(4, 21);
				const auto second = reply(1, 22);
				const auto secondWait = second && first ? static_cast<int64_t>(second->at) - static_cast<int64_t>(first->at) : -1;
				const auto releaseAfter = firstRelease && first ? static_cast<int64_t>(firstRelease->at) - static_cast<int64_t>(first->at) : -1;
				const auto secondAnimation = animation(22);
				const bool secondFields = second && Field<uint32_t>(second->bytes, 0x30) == 2 && Field<uint32_t>(second->bytes, 0x34) == 0 &&
					times(second, 0x18) == 900 && times(second, 0x20) == 800 && secondAnimation &&
					Field<uint32_t>(secondAnimation->bytes, 0x04) == stateOf(2);

				Report(names[0], firstFields && firstGate && poseWithReply && releaseAfter >= 450 && releaseAfter <= 700,
					std::format("reply {} anim={} gate={} rate={:.2f} pose={} release=+{}ms", describe(first),
						firstAnimation ? Field<uint32_t>(firstAnimation->bytes, 0x04) : 0, firstAnimation ? Field<uint32_t>(firstAnimation->bytes, 0x15) : 0,
						firstAnimation ? Field<float>(firstAnimation->bytes, 0x11) : 0.f, poseWithReply, releaseAfter));
				Report(names[1], heldAtOnce && secondFields && secondWait >= 650 && secondWait <= 900 && !reply(2, 22).has_value(),
					std::format("held={} answered=+{}ms reply {}", heldAtOnce, secondWait, describe(second)));

				// 3. Faster attacks: the commit, the cooldown and the animation's rate follow AttackSpeedScale.
				run(2500, [&] { return reply(4, 22).has_value(); });
				hero->SetAttributeValue(Game::AttributeType::AttackSpeedScale, 0.5f);
				run(1000, [&] { return mGame.IsCastReady(hero, abilityId, 1); });
				mGame.DriveActionCommand(hero, HeroCommand(hero, enemy, RakNet::ActionCommand::UseCharacterAbility, 23, 0), abilityId);
				run(1000, [&] { return reply(1, 23).has_value(); });
				const auto third = reply(1, 23);
				const auto thirdAnimation = animation(23);
				const auto thirdCooldown = times(third, 0x20);
				const bool thirdFields = third && Field<uint32_t>(third->bytes, 0x30) == 0 && Field<uint32_t>(third->bytes, 0x34) == 1 &&
					times(third, 0x18) == 333 && thirdCooldown >= 465 && thirdCooldown <= 468 && thirdAnimation &&
					std::abs(Field<float>(thirdAnimation->bytes, 0x11) - 1.5f) < 0.001f && Field<uint32_t>(thirdAnimation->bytes, 0x04) == stateOf(0);
				Report(names[2], thirdFields,
					std::format("reply {} rate={:.2f}", describe(third), thirdAnimation ? Field<float>(thirdAnimation->bytes, 0x11) : 0.f));

				// 4. Letting go of the button (type 10, 0x4dfb20): the basic still waiting is answered, the
				// swing under way plays on to its release, as it does on the client (0x4e5b90 has no case 10).
				mGame.DriveActionCommand(hero, HeroCommand(hero, enemy, RakNet::ActionCommand::UseCharacterAbility, 24, 1), abilityId);
				const bool fourthHeld = !reply(1, 24).has_value();
				mGame.DriveActionCommand(hero, HeroCommand(hero, nullptr, RakNet::ActionCommand::Cancel, 0, 0), abilityId);
				const bool fourthAnswered = reply(2, 24).has_value();
				const bool swingOn = hero->GetLuaThread() != nullptr && !reply(4, 23).has_value();
				run(1000, [&] { return reply(4, 23).has_value(); });
				const auto thirdRelease = reply(4, 23);
				const auto thirdReleaseAfter = thirdRelease && third ? static_cast<int64_t>(thirdRelease->at) - static_cast<int64_t>(third->at) : -1;
				Report(names[3], fourthHeld && fourthAnswered && swingOn && thirdReleaseAfter >= 250 && !reply(1, 24).has_value(),
					std::format("held={} dropped={} swingOn={} release=+{}ms", fourthHeld, fourthAnswered, swingOn, thirdReleaseAfter));

				for (size_t i = 0; i < actions.size() && i < 12; ++i) {
					mReport << "  " << actions[i] << "\n";
				}

				mLua.SetTraceObserver(nullptr);
				mGame.ObservePacketBytes(nullptr);
				hero->SetPlayerIndex(0xFF);
				hero->MarkForDeletion();
				enemy->MarkForDeletion();
			}

			// The checks after CheckHeroRequests: a player's Sentinel and an enemy beside it, away from the other
			// checks' creatures, what the offline client is sent and the ACTION lines.
			struct HeroRig {
				Game::ObjectPtr hero;
				Game::ObjectPtr enemy;
				std::shared_ptr<std::vector<SentPacket>> sent = std::make_shared<std::vector<SentPacket>>();
				std::shared_ptr<std::vector<std::string>> actions = std::make_shared<std::vector<std::string>>();

				std::optional<SentPacket> Find(uint8_t id, const std::function<bool(const SentPacket&)>& match) const {
					for (const auto& packet : *sent) {
						if (packet.id == id && match(packet)) {
							return packet;
						}
					}
					return std::nullopt;
				}

				std::optional<SentPacket> Reply(uint8_t type, uint8_t sync) const {
					return Find(static_cast<uint8_t>(RakNet::PacketID::ActionCommandResponse), [&](const SentPacket& packet) {
						return packet.bytes.size() >= 0x38 && packet.bytes[1] == type && packet.bytes[0] == sync;
					});
				}

				// Milliseconds from one packet to the next, -1 when either is missing.
				static int64_t Between(const std::optional<SentPacket>& from, const std::optional<SentPacket>& to) {
					return from && to ? static_cast<int64_t>(to->at) - static_cast<int64_t>(from->at) : -1;
				}
			};

			HeroRig StartHero(const glm::vec3& base) {
				HeroRig rig;
				rig.hero = mGame.GetObjectManager().Create(utils::hash_id("PC_TE_Tank2.Noun"));
				rig.enemy = Spawn();
				if (!rig.hero || !rig.enemy || !rig.hero->HasLocomotionData()) {
					return rig;
				}
				rig.hero->SetPosition(base);
				rig.hero->SetTeam(1);
				rig.hero->SetPlayerIndex(0);
				rig.hero->SetAttributeValue(Game::AttributeType::MaxHealth, mobHealth);
				rig.hero->SetHealth(mobHealth);
				rig.hero->SetAttributeValue(Game::AttributeType::AttackSpeedScale, 0.f);
				rig.enemy->SetTeam(2);
				rig.enemy->SetPosition(base + glm::vec3(2.f, 0.f, 0.f));
				Wait(100);

				auto sent = rig.sent;
				mGame.ObservePacketBytes([sent](uint8_t id, const std::vector<uint8_t>& bytes) {
					sent->push_back({ id, bytes, utils::get_milliseconds() });
				});
				auto actions = rig.actions;
				mLua.SetTraceObserver([actions](const std::string& line) {
					if (line.starts_with("ACTION ")) {
						actions->push_back(line);
					}
				});
				return rig;
			}

			void StopHero(HeroRig& rig) {
				for (size_t i = 0; i < rig.actions->size() && i < 10; ++i) {
					mReport << "  " << (*rig.actions)[i] << "\n";
				}
				mLua.SetTraceObserver(nullptr);
				mGame.ObservePacketBytes(nullptr);
				if (rig.hero) {
					rig.hero->SetPlayerIndex(0xFF);
					rig.hero->MarkForDeletion();
				}
				if (rig.enemy) {
					rig.enemy->MarkForDeletion();
				}
			}

			// What the server loop does: an update, then the held requests (without them: held stays held).
			void RunHero(int milliseconds, const std::function<bool()>& done, bool answerHeld = true) {
				for (int waited = 0; waited < milliseconds && !done(); waited += 10) {
					std::this_thread::sleep_for(std::chrono::milliseconds(10));
					mGame.Update();
					if (answerHeld) {
						mGame.UpdateHeldRequests();
					}
				}
			}

			// A channel frees the client once its minimum channel time has passed (0x4dec20), long before its
			// commit: a basic the client predicts then is answered then, not held to the channel's release (or
			// its 3 s expiry, whose type 2 cut the swing the client was showing). The channel plays on.
			void CheckHeroChannelFreesAtMinimum() {
				constexpr const char* name = "hero-channel-frees-at-minimum";
				const auto basicId = utils::hash_id("EnergySentinelBasic");
				const auto channelId = utils::hash_id("ModifierCheckHeroChannel");
				auto rig = StartHero(glm::vec3(-440.f, 400.f, 0.f));
				const auto channel = mLua.GetAbility(channelId);
				if (!rig.hero || !rig.enemy || !channel || !mLua.GetAbility(basicId)) {
					Report(name, false, std::format("hero={} channel={}", rig.hero != nullptr, channel != nullptr));
					StopHero(rig);
					return;
				}
				channel->FindNumberedTick();

				mGame.DriveActionCommand(rig.hero, HeroCommand(rig.hero, rig.enemy, RakNet::ActionCommand::UseCharacterAbility, 41, 0, 2), channelId);
				const auto channelReply = rig.Reply(1, 41);
				const auto commit = channelReply ? static_cast<int64_t>(Field<uint64_t>(channelReply->bytes, 0x18) - Field<uint64_t>(channelReply->bytes, 0x10)) : -1;
				mGame.DriveActionCommand(rig.hero, HeroCommand(rig.hero, rig.enemy, RakNet::ActionCommand::UseCharacterAbility, 42, 0), basicId);
				const bool heldAtOnce = !rig.Reply(1, 42) && !rig.Reply(2, 42);
				RunHero(1000, [&] { return rig.Reply(1, 42).has_value() || rig.Reply(2, 42).has_value(); });
				const auto answered = HeroRig::Between(channelReply, rig.Reply(1, 42));
				const bool channelOn = rig.Reply(1, 42) && !rig.Reply(4, 41);
				RunHero(1500, [&] { return rig.Reply(4, 41).has_value() && rig.Reply(4, 42).has_value(); });
				const auto channelEnd = HeroRig::Between(channelReply, rig.Reply(4, 41));

				Report(name, commit == 1000 && heldAtOnce && answered >= 280 && answered <= 450 && channelOn && !rig.Reply(2, 42) && channelEnd >= 900,
					std::format("commit=+{} held={} answered=+{}ms channelOn={} channelEnd=+{}ms", commit, heldAtOnce, answered, channelOn, channelEnd));
				StopHero(rig);
			}

			// An active pressed during a swing is sent at once and predicted only when the swing lets go
			// (0x4df1f0 returns 2), a squad ability likewise (0x4df380); answered at once, its reply became the
			// client's action and cut the swing while the swing's hit still landed. Both wait for the window.
			void CheckHeroActiveWaitsForSwing() {
				constexpr const char* names[] = { "hero-active-waits-for-swing", "hero-squad-waits-for-action" };
				const auto basicId = utils::hash_id("EnergySentinelBasic");
				const auto activeId = utils::hash_id("ModifierCheckHeroActive");
				auto rig = StartHero(glm::vec3(-480.f, 400.f, 0.f));
				const auto active = mLua.GetAbility(activeId);
				if (!rig.hero || !rig.enemy || !active || !mLua.GetAbility(basicId)) {
					for (const auto name : names) {
						Report(name, false, std::format("hero={} active={}", rig.hero != nullptr, active != nullptr));
					}
					StopHero(rig);
					return;
				}
				active->FindNumberedTick();

				// The swing (step 0: lets go at 0.5 s), then the active 50 ms in.
				mGame.DriveActionCommand(rig.hero, HeroCommand(rig.hero, rig.enemy, RakNet::ActionCommand::UseCharacterAbility, 71, 0), basicId);
				RunHero(50, [] { return false; });
				mGame.DriveActionCommand(rig.hero, HeroCommand(rig.hero, rig.enemy, RakNet::ActionCommand::UseCharacterAbility, 72, 0, 2), activeId);
				const bool activeHeld = !rig.Reply(1, 72) && !rig.Reply(2, 72);
				RunHero(1500, [&] { return rig.Reply(1, 72).has_value() || rig.Reply(2, 72).has_value(); });
				const auto activeAfter = HeroRig::Between(rig.Reply(1, 71), rig.Reply(1, 72));
				Report(names[0], activeHeld && activeAfter >= 480 && activeAfter <= 650 && !rig.Reply(2, 72),
					std::format("held={} answered=+{}ms refused={}", activeHeld, activeAfter, rig.Reply(2, 72).has_value()));

				// A squad ability (index 6) during the active, which lets go at 0.3 s.
				mGame.DriveActionCommand(rig.hero, HeroCommand(rig.hero, rig.enemy, RakNet::ActionCommand::UseSquadAbility, 73, 0, 6), activeId);
				const bool squadHeld = !rig.Reply(1, 73) && !rig.Reply(2, 73);
				RunHero(1500, [&] { return rig.Reply(1, 73).has_value() || rig.Reply(2, 73).has_value(); });
				const auto squadAfter = HeroRig::Between(rig.Reply(1, 72), rig.Reply(1, 73));
				Report(names[1], squadHeld && squadAfter >= 280 && squadAfter <= 450 && !rig.Reply(2, 73),
					std::format("held={} answered=+{}ms refused={}", squadHeld, squadAfter, rig.Reply(2, 73).has_value()));

				RunHero(1000, [&] { return rig.Reply(4, 73).has_value(); });
				StopHero(rig);
			}

			// A Sentinel swing ended before its hit (a stun's EndCast or a swap's CancelAction cancel its
			// thread so) never pays: its cooldown is manual, paid at the hit. The reply had told the client
			// the cooldown ends at +700; the server sends it the cooldown it really has, none.
			void CheckHeroUnpaidSwingClearsCooldown() {
				constexpr const char* name = "hero-unpaid-swing-clears-cooldown";
				const auto basicId = utils::hash_id("EnergySentinelBasic");
				auto rig = StartHero(glm::vec3(-520.f, 400.f, 0.f));
				if (!rig.hero || !rig.enemy || !mLua.GetAbility(basicId)) {
					Report(name, false, std::format("hero={}", rig.hero != nullptr));
					StopHero(rig);
					return;
				}

				constexpr auto cooldownId = static_cast<uint8_t>(RakNet::PacketID::CooldownUpdate);
				auto cooldownUpdate = [&]() {
					return rig.Find(cooldownId, [&](const SentPacket& packet) {
						return packet.bytes.size() >= 0x24 && Field<uint32_t>(packet.bytes, 0x00) == rig.hero->GetId() &&
							Field<uint32_t>(packet.bytes, 0x04) == basicId;
					});
				};
				mGame.DriveActionCommand(rig.hero, HeroCommand(rig.hero, rig.enemy, RakNet::ActionCommand::UseCharacterAbility, 51, 0), basicId);
				const auto reply = rig.Reply(1, 51);
				const auto announced = reply ? static_cast<int64_t>(Field<uint64_t>(reply->bytes, 0x20) - Field<uint64_t>(reply->bytes, 0x10)) : -1;
				RunHero(100, [] { return false; });
				const bool beforeHit = !cooldownUpdate() && rig.hero->GetLuaThread() != nullptr;
				if (const auto thread = rig.hero->GetLuaThread()) {
					mLua.CancelThread(thread);
				}
				RunHero(1000, [&] { return rig.Reply(4, 51).has_value() && cooldownUpdate().has_value(); });
				const auto update = cooldownUpdate();
				const auto duration = update ? static_cast<int64_t>(Field<uint64_t>(update->bytes, 0x0c)) : -1;
				const auto start = update ? Field<uint64_t>(update->bytes, 0x14) : 0;
				const bool afterEnd = update && rig.Reply(4, 51) && update->at >= rig.Reply(4, 51)->at;
				const bool ready = mGame.IsCastReady(rig.hero, basicId, 1) && !rig.hero->HasCooldown(basicId);

				Report(name, announced == 700 && beforeHit && update && duration == 0 && start != 0 && afterEnd && ready,
					std::format("announced=+{} beforeHit={} update={} duration={} afterEnd={} ready={}", announced, beforeHit, update.has_value(),
						duration, afterEnd, ready));
				StopHero(rig);
			}

			// A type 10 for a request the server could already answer: the client may have predicted it (its
			// clock runs behind), and the type 2 of a dropped one cut that swing (0x4d64d0 case 2). It is
			// answered instead; one that still waits is dropped (hero-cancel-keeps-swing).
			void CheckHeroCancelAnswersReadyRequest() {
				constexpr const char* name = "hero-cancel-answers-ready-request";
				const auto basicId = utils::hash_id("EnergySentinelBasic");
				auto rig = StartHero(glm::vec3(-560.f, 400.f, 0.f));
				if (!rig.hero || !rig.enemy || !mLua.GetAbility(basicId)) {
					Report(name, false, std::format("hero={}", rig.hero != nullptr));
					StopHero(rig);
					return;
				}

				mGame.DriveActionCommand(rig.hero, HeroCommand(rig.hero, rig.enemy, RakNet::ActionCommand::UseCharacterAbility, 61, 0), basicId);
				mGame.DriveActionCommand(rig.hero, HeroCommand(rig.hero, rig.enemy, RakNet::ActionCommand::UseCharacterAbility, 62, 1), basicId);
				// The swing lets go at 0.5 s and cools down until 0.7 s; nothing answers held requests meanwhile.
				RunHero(900, [] { return false; }, false);
				const bool stillHeld = !rig.Reply(1, 62) && !rig.Reply(2, 62) && rig.Reply(4, 61).has_value() && mGame.IsCastReady(rig.hero, basicId, 1);
				mGame.DriveActionCommand(rig.hero, HeroCommand(rig.hero, nullptr, RakNet::ActionCommand::Cancel, 0, 0), basicId);
				const bool answered = rig.Reply(1, 62).has_value() && !rig.Reply(2, 62);
				RunHero(1500, [&] { return rig.Reply(4, 62).has_value(); });

				Report(name, stillHeld && answered && rig.Reply(4, 62).has_value(),
					std::format("stillHeld={} answered={} dropped={} released={}", stillHeld, answered, rig.Reply(2, 62).has_value(),
						rig.Reply(4, 62).has_value()));
				StopHero(rig);
			}

			// nGameObject.SetAnimationState inside a basic plays at the cast's agent's attack speed, whatever it
			// animates, and only on the cast's own thread (native 0xa01670): the target here at the hero's 1.5,
			// the hero from a thread the cast started at 1.
			void CheckHeroBasicAnimatesAtAgentSpeed() {
				constexpr const char* name = "hero-basic-animates-at-agent-speed";
				const auto abilityId = utils::hash_id("ModifierCheckHeroAnimates");
				auto rig = StartHero(glm::vec3(-600.f, 400.f, 0.f));
				const auto ability = mLua.GetAbility(abilityId);
				if (!rig.hero || !rig.enemy || !ability) {
					Report(name, false, std::format("hero={} ability={}", rig.hero != nullptr, ability != nullptr));
					StopHero(rig);
					return;
				}
				ability->FindNumberedTick();
				const auto targetState = utils::hash_id("ModifierCheckTargetAnimation");
				const auto threadState = utils::hash_id("ModifierCheckThreadAnimation");
				sol::table states = mState["ModifierCheckHeroAnimates"];
				states["targetState"] = targetState;
				states["threadState"] = threadState;
				rig.hero->SetAttributeValue(Game::AttributeType::AttackSpeedScale, 0.5f);

				constexpr auto animationId = static_cast<uint8_t>(RakNet::PacketID::SetAnimationState);
				auto animation = [&](uint32_t objectId, uint32_t state) {
					return rig.Find(animationId, [&](const SentPacket& packet) {
						return packet.bytes.size() >= 0x19 && Field<uint32_t>(packet.bytes, 0x00) == objectId && Field<uint32_t>(packet.bytes, 0x04) == state;
					});
				};
				mGame.DriveActionCommand(rig.hero, HeroCommand(rig.hero, rig.enemy, RakNet::ActionCommand::UseCharacterAbility, 81, 0), abilityId);
				RunHero(500, [&] { return rig.Reply(4, 81).has_value(); });
				const auto onTarget = animation(rig.enemy->GetId(), targetState);
				const auto fromThread = animation(rig.hero->GetId(), threadState);
				const float targetRate = onTarget ? Field<float>(onTarget->bytes, 0x11) : 0.f;
				const float threadRate = fromThread ? Field<float>(fromThread->bytes, 0x11) : 0.f;

				Report(name, std::abs(targetRate - 1.5f) < 0.001f && std::abs(threadRate - 1.f) < 0.001f,
					std::format("target={:.2f} thread={:.2f}", targetRate, threadRate));
				StopHero(rig);
			}

			// A request for a hero out of the world is refused, fresh or held: RETURN TO SHIP and the exit
			// undeploy the hero (UndeployHero), a swap parks the outgoing one, both InSquadReserve, while the
			// client can still send for it. Answered, the swing ran on the hidden hero and could still hit.
			void CheckHeroRequestRefusedOutOfWorld() {
				constexpr const char* name = "hero-request-refused-out-of-world";
				const auto abilityId = utils::hash_id("EnergySentinelBasic");
				auto rig = StartHero(glm::vec3(-640.f, 400.f, 0.f));
				if (!rig.hero || !rig.enemy || !mLua.GetAbility(abilityId)) {
					Report(name, false, std::format("hero={} ability={}", rig.hero != nullptr, mLua.GetAbility(abilityId) != nullptr));
					StopHero(rig);
					return;
				}

				// A swing, and the held button's next request, which waits for it.
				mGame.DriveActionCommand(rig.hero, HeroCommand(rig.hero, rig.enemy, RakNet::ActionCommand::UseCharacterAbility, 101, 0), abilityId);
				mGame.DriveActionCommand(rig.hero, HeroCommand(rig.hero, rig.enemy, RakNet::ActionCommand::UseCharacterAbility, 102, 1), abilityId);
				const bool accepted = rig.Reply(1, 101).has_value();
				const bool held = !rig.Reply(1, 102).has_value() && !rig.Reply(2, 102).has_value();

				// The hero leaves the world; the held request is refused, not answered once the swing is over.
				mGame.UndeployHero(rig.hero);
				RunHero(1500, [&] { return rig.Reply(1, 102).has_value() || rig.Reply(2, 102).has_value(); });
				const bool heldRefused = rig.Reply(2, 102).has_value() && !rig.Reply(1, 102).has_value();

				// A fresh one for it, once nothing is busy, is refused at once.
				RunHero(1000, [&] { return rig.Reply(4, 101).has_value(); });
				mGame.DriveActionCommand(rig.hero, HeroCommand(rig.hero, rig.enemy, RakNet::ActionCommand::UseCharacterAbility, 103, 0), abilityId);
				const bool freshRefused = rig.Reply(2, 103).has_value() && !rig.Reply(1, 103).has_value();

				Report(name, accepted && held && heldRefused && freshRefused,
					std::format("accepted={} held={} heldRefused={} freshRefused={}", accepted, held, heldRefused, freshRefused));
				StopHero(rig);
			}

			// An unbeaten 1-1 starts with three abilities unlocked (LabsPlayer field 21). The client never
			// asks for a locked index (0x4df1f0), but one that comes is refused with a type 2 before anything
			// is held or paid, for a hero's own ability and a squad ability alike; CanUseAbility gives
			// -9988 for it, as 0x9e0660 gives -0x2704. An unlocked index is answered as before.
			void CheckLockedIndexIsRefused() {
				constexpr const char* name = "locked-index-is-refused";
				const auto abilityId = utils::hash_id("EnergySentinelBasic");
				const auto ability = mLua.GetAbility(abilityId);
				const auto player = mGame.GetPlayerByIndex(0);
				auto rig = StartHero(glm::vec3(-660.f, 400.f, 0.f));
				if (!rig.hero || !rig.enemy || !ability || !player) {
					Report(name, false, std::format("hero={} ability={} player={}", rig.hero != nullptr, ability != nullptr, player != nullptr));
					StopHero(rig);
					return;
				}

				auto& chain = mGame.GetChainData();
				const uint32_t levelBefore = chain.GetLevelIndex();
				const uint32_t progressBefore = player->GetUser()->get_account().chainProgression;
				chain.SetLevelInstance(1);
				player->SetChainProgression(0);
				player->ResetAbilityUnlocks();
				const int32_t count = player->GetUnlockedAbilityCount();

				const int32_t locked = rig.hero->CanUseAbility(ability, 3, 1, rig.enemy, rig.enemy->GetPosition());
				const int32_t open = rig.hero->CanUseAbility(ability, 2, 1, rig.enemy, rig.enemy->GetPosition());

				const auto lockedLine = [&rig](uint8_t sync) {
					return std::ranges::count_if(*rig.actions, [sync](const std::string& line) {
						return line.find("reply=2 object=") != std::string::npos && line.find(std::format(" sync={} ", sync)) != std::string::npos &&
							line.find("cause=locked") != std::string::npos;
					});
				};
				mGame.DriveActionCommand(rig.hero, HeroCommand(rig.hero, rig.enemy, RakNet::ActionCommand::UseCharacterAbility, 131, 0, 3), abilityId);
				const bool ownRefused = rig.Reply(2, 131).has_value() && !rig.Reply(1, 131).has_value() && lockedLine(131) == 1;
				mGame.DriveActionCommand(rig.hero, HeroCommand(rig.hero, rig.enemy, RakNet::ActionCommand::UseSquadAbility, 132, 0, 6), abilityId);
				const bool squadRefused = rig.Reply(2, 132).has_value() && !rig.Reply(1, 132).has_value() && lockedLine(132) == 1;
				mGame.DriveActionCommand(rig.hero, HeroCommand(rig.hero, rig.enemy, RakNet::ActionCommand::UseCharacterAbility, 133, 0, 2), abilityId);
				const bool openAnswered = rig.Reply(1, 133).has_value() && lockedLine(133) == 0;

				Report(name, count == 3 && locked == -9988 && open != -9988 && ownRefused && squadRefused && openAnswered,
					std::format("count={} canUse3={} canUse2={} index3Refused={} index6Refused={} index2Answered={}",
						count, locked, open, ownRefused, squadRefused, openAnswered));

				RunHero(1500, [&] { return rig.Reply(4, 133).has_value(); });
				chain.SetLevelInstance(levelBefore);
				player->SetChainProgression(progressBefore);
				player->ResetAbilityUnlocks();
				StopHero(rig);
			}

			// The client's pursuit sends a request again with its sync byte once it reaches the target
			// (0x4d5f50: type 7, target 0, the index of the ability's first slot, 4 for the hero's squad
			// ability). For a request the server accepted already, that is the same request: no second cast
			// and no type 2 for it. Play test 2026-11-28: EnergySentinelActive's sync 211 came again with
			// index 4 and was refused "no ability".
			void CheckResendOfAcceptedIsIgnored() {
				constexpr const char* name = "resend-of-accepted-is-ignored";
				const auto abilityId = utils::hash_id("EnergySentinelBasic");
				auto rig = StartHero(glm::vec3(-740.f, 400.f, 0.f));
				if (!rig.hero || !rig.enemy || !mLua.GetAbility(abilityId)) {
					Report(name, false, std::format("hero={} ability={}", rig.hero != nullptr, mLua.GetAbility(abilityId) != nullptr));
					StopHero(rig);
					return;
				}
				const auto replies = [&rig](uint8_t type, uint8_t sync) {
					return std::ranges::count_if(*rig.sent, [type, sync](const SentPacket& packet) {
						return packet.id == static_cast<uint8_t>(RakNet::PacketID::ActionCommandResponse) && packet.bytes.size() >= 0x38 &&
							packet.bytes[1] == type && packet.bytes[0] == sync;
					});
				};

				mGame.DriveActionCommand(rig.hero, HeroCommand(rig.hero, rig.enemy, RakNet::ActionCommand::UseCharacterAbility, 151, 0), abilityId);
				const bool accepted = replies(1, 151) == 1;
				// The pursuit's resend as seen in play (index 4, no ability for it), and one whose index resolves.
				mGame.DriveActionCommand(rig.hero, HeroCommand(rig.hero, nullptr, RakNet::ActionCommand::UseCharacterAbility, 151, 0, 4), 0);
				mGame.DriveActionCommand(rig.hero, HeroCommand(rig.hero, nullptr, RakNet::ActionCommand::UseCharacterAbility, 151, 0, 0), abilityId);
				RunHero(1500, [&] { return replies(4, 151) > 0; });
				const auto ignored = std::ranges::count_if(*rig.actions, [](const std::string& line) {
					return line.starts_with("ACTION ignored ") && line.find(" sync=151 ") != std::string::npos;
				});

				Report(name, accepted && replies(1, 151) == 1 && replies(2, 151) == 0 && replies(4, 151) == 1 && ignored == 2,
					std::format("accepted={} type1={} type2={} type4={} ignored={}", accepted, replies(1, 151), replies(2, 151), replies(4, 151), ignored));
				StopHero(rig);
			}

			// A touch (type 11) and a pickup (type 9) are predicted by the client as requests (0x4e5b90 cases
			// 0xb and 9 -> 0x4d5a90), which keep its hero busy until they are answered (0x4de940), 3 s at most.
			// An obelisk's touch is accepted with the obelisk's ability (commit at its timetorelease, 0.6 s) and
			// let go by its ReleaseAgent, which the script reaches after its loot drop (0.4 + 1 s); a crystal's
			// pickup is accepted with PickUpCrystal and let go at once; a touch of nothing is refused.
			void CheckInteractAnswersRequest() {
				constexpr const char* name = "interact-answers-the-request";
				const auto abilityId = utils::hash_id("InteractHealthObelisk");
				const auto crystalId = utils::hash_id("PickUpCrystal");
				auto rig = StartHero(glm::vec3(-680.f, 400.f, 0.f));
				auto obelisk = Spawn();
				if (!rig.hero || !obelisk || !mLua.GetAbility(abilityId) || !mLua.GetAbility(crystalId)) {
					Report(name, false, std::format("hero={} obelisk={} ability={}", rig.hero != nullptr, obelisk != nullptr, mLua.GetAbility(abilityId) != nullptr));
					if (obelisk) {
						obelisk->MarkForDeletion();
					}
					StopHero(rig);
					return;
				}
				obelisk->SetTeam(0);
				obelisk->SetPosition(rig.hero->GetPosition() + glm::vec3(0.f, 1.f, 0.f));
				const auto& data = obelisk->CreateInteractableData();
				data->SetAbility(abilityId);
				data->SetUsesAllowed(1);
				data->SetTimesUsed(0);

				auto touch = HeroCommand(rig.hero, nullptr, RakNet::ActionCommand::UseInteractableObject, 111, 0);
				touch.value = obelisk->GetId();
				mGame.DriveActionCommand(rig.hero, touch, 0);
				const auto accepted = rig.Reply(1, 111);
				RunHero(2000, [&] { return rig.Reply(4, 111).has_value(); });
				const auto released = rig.Reply(4, 111);
				const auto releasedAfter = HeroRig::Between(accepted, released);
				const auto commit = accepted ? static_cast<int64_t>(Field<uint64_t>(accepted->bytes, 0x18) - Field<uint64_t>(accepted->bytes, 0x10)) : -1;
				const bool touchGood = accepted && Field<uint32_t>(accepted->bytes, 0x04) == abilityId && Field<uint32_t>(accepted->bytes, 0x08) == 0 &&
					commit == 600 && !rig.Reply(2, 111).has_value() && releasedAfter >= 1300 && releasedAfter <= 1700;

				// A crystal the server no longer has: the client predicted PickUpCrystal all the same.
				auto pickup = HeroCommand(rig.hero, nullptr, RakNet::ActionCommand::CatalystPickup, 112, 0);
				pickup.catalyst.objectId = 0xFFFFFFF0;
				mGame.DriveActionCommand(rig.hero, pickup, 0);
				const auto picked = rig.Reply(1, 112);
				const bool pickupGood = picked && Field<uint32_t>(picked->bytes, 0x04) == crystalId && rig.Reply(4, 112).has_value();

				auto nothing = HeroCommand(rig.hero, nullptr, RakNet::ActionCommand::UseInteractableObject, 113, 0);
				nothing.value = 0xFFFFFFF0;
				mGame.DriveActionCommand(rig.hero, nothing, 0);
				const bool nothingRefused = rig.Reply(2, 113).has_value() && !rig.Reply(1, 113).has_value();

				Report(name, touchGood && pickupGood && nothingRefused,
					std::format("touch accepted={} ability={} commit=+{} released=+{}ms pickup accepted={} released={} nothing refused={}",
						accepted.has_value(), accepted ? Field<uint32_t>(accepted->bytes, 0x04) : 0, commit, releasedAfter, picked.has_value(),
						rig.Reply(4, 112).has_value(), nothingRefused));
				obelisk->MarkForDeletion();
				StopHero(rig);
			}

			// A teleport raises the hero's input-sync stamp (0xa09b39), and the client learns it only from field 2
			// of the ObjectUpdate after it, which goes once and unreliably. A command that still carries the old
			// stamp is stale and its position refused; it has the stamp sent again, so that one lost update does
			// not leave every later command stale and the hero's server position where the teleport put it.
			void CheckStaleCommandResendsStamp() {
				constexpr const char* name = "stale-command-resends-stamp";
				auto rig = StartHero(glm::vec3(-720.f, 400.f, 0.f));
				if (!rig.hero) {
					Report(name, false, "no hero");
					StopHero(rig);
					return;
				}
				const auto from = rig.hero->GetPosition();
				const auto oldStamp = rig.hero->GetInputSyncStamp();
				const auto to = from + glm::vec3(6.f, 0.f, 0.f);
				sol::protected_function teleport = mState["nLocomotion"]["TeleportObject"];
				teleport(rig.hero->GetId(), to.x, to.y, to.z);
				const auto stamp = rig.hero->GetInputSyncStamp();
				// Its update goes and is lost.
				RunHero(50, [] { return false; });

				constexpr auto updateId = static_cast<uint8_t>(RakNet::PacketID::ObjectUpdate);
				auto stampSent = [&] {
					const std::array<uint8_t, 5> field { 2, static_cast<uint8_t>(stamp), static_cast<uint8_t>(stamp >> 8),
						static_cast<uint8_t>(stamp >> 16), static_cast<uint8_t>(stamp >> 24) };
					return rig.Find(updateId, [&](const SentPacket& packet) {
						return packet.bytes.size() >= 9 && Field<uint32_t>(packet.bytes, 0) == rig.hero->GetId() &&
							std::search(packet.bytes.begin() + 4, packet.bytes.end(), field.begin(), field.end()) != packet.bytes.end();
					}).has_value();
				};

				rig.sent->clear();
				auto stale = HeroCommand(rig.hero, nullptr, RakNet::ActionCommand::StopMovement, 0, 0);
				stale.data.inputSyncStamp = oldStamp;
				stale.data.position = from;
				mGame.DriveActionCommand(rig.hero, stale, 0);
				RunHero(50, [] { return false; });
				const bool stayed = glm::distance(rig.hero->GetPosition(), to) < 0.01f;
				const bool resent = stampSent();

				// A current command sends nothing again.
				rig.sent->clear();
				mGame.DriveActionCommand(rig.hero, HeroCommand(rig.hero, nullptr, RakNet::ActionCommand::StopMovement, 0, 0), 0);
				RunHero(50, [] { return false; });
				const bool quiet = !stampSent();

				Report(name, stamp != oldStamp && stayed && resent && quiet,
					std::format("stamp={}->{} stayed={} resent={} currentQuiet={}", oldStamp, stamp, stayed, resent, quiet));
				StopHero(rig);
			}

			// A pursuit as the client sends it: the request at a target out of reach (type 8), and the arrival
			// retry 0x4d5f50 builds from the pursuit slot (0x4d53c0): the same sync, target 0, the flag byte 1
			// with stack garbage above it, and the index 0x4d50e0 picks again.
			static RakNet::ActionCommandData RetryCommand(const Game::ObjectPtr& hero, const Game::ObjectPtr& target, uint8_t sync, uint8_t index) {
				auto command = HeroCommand(hero, nullptr, RakNet::ActionCommand::UseCharacterAbility, sync, 1, index);
				command.ability.unk = 0xFFFFFF01u;
				if (target) {
					command.ability.cursorPosition = target->GetPosition();
					command.ability.targetPosition = target->GetPosition();
				}
				return command;
			}

			// The ACTION lines and the pursuit's, for the checks below.
			void TraceHeroPursuit(HeroRig& rig) {
				auto actions = rig.actions;
				mLua.SetTraceObserver([actions](const std::string& line) {
					if (line.starts_with("ACTION ") || line.starts_with("ARRIVED ") || line.starts_with("PURSUE ") || line.starts_with("REACH ")) {
						actions->push_back(line);
					}
				});
			}

			static size_t CountReplies(const HeroRig& rig, uint8_t type, uint8_t sync) {
				return std::count_if(rig.sent->begin(), rig.sent->end(), [&](const SentPacket& packet) {
					return packet.id == static_cast<uint8_t>(RakNet::PacketID::ActionCommandResponse) && packet.bytes.size() >= 0x38 &&
						packet.bytes[1] == type && packet.bytes[0] == sync;
				});
			}

			static size_t CountFor(const HeroRig& rig, RakNet::PacketID id, uint32_t objectId) {
				return std::count_if(rig.sent->begin(), rig.sent->end(), [&](const SentPacket& packet) {
					return packet.id == static_cast<uint8_t>(id) && Field<uint32_t>(packet.bytes, 0) == objectId;
				});
			}

			bool SawArrival(const HeroRig& rig, uint32_t targetId) const {
				const auto tag = std::format("target={} ", targetId);
				return std::ranges::any_of(*rig.actions, [&](const std::string& line) { return line.starts_with("ARRIVED ") && line.find(tag) != std::string::npos; });
			}

			// The client can send its pursuit arrival twice with one sync (play test 5: syncs 74, 134, 151). The
			// copy is dropped unanswered: taken as new, it was held behind its own swing, displaced the player's
			// real next request with "held dropped", and ran later as a second, targetless swing.
			void CheckHeroDuplicateRetryIgnored() {
				constexpr const char* name = "hero-duplicate-retry-ignored";
				const auto basicId = utils::hash_id("EnergySentinelBasic");
				const glm::vec3 base(-760.f, 400.f, 0.f);
				auto rig = StartHero(base);
				if (!rig.hero || !rig.enemy || !mLua.GetAbility(basicId)) {
					Report(name, false, "no hero");
					StopHero(rig);
					return;
				}
				TraceHeroPursuit(rig);
				rig.enemy->SetPosition(base + glm::vec3(10.f, 0.f, 0.f));
				RunHero(60, [] { return false; });
				const auto near = rig.enemy->GetPosition() - glm::vec3(2.f, 0.f, 0.f);

				mGame.DriveActionCommand(rig.hero, HeroCommand(rig.hero, rig.enemy, RakNet::ActionCommand::UseCharacterAbility, 141, 1), basicId);
				const bool pursued = rig.Reply(8, 141).has_value();
				rig.hero->SetPosition(near);
				mGame.DriveActionCommand(rig.hero, RetryCommand(rig.hero, rig.enemy, 141, 0), basicId);
				const bool ran = rig.Reply(1, 141).has_value() && SawArrival(rig, rig.enemy->GetId());
				mGame.DriveActionCommand(rig.hero, HeroCommand(rig.hero, rig.enemy, RakNet::ActionCommand::UseCharacterAbility, 142, 2), basicId);
				const bool held = !rig.Reply(1, 142) && !rig.Reply(2, 142);
				// The copy.
				mGame.DriveActionCommand(rig.hero, RetryCommand(rig.hero, rig.enemy, 141, 0), basicId);
				const bool kept = !rig.Reply(2, 142);
				RunHero(2000, [&] { return rig.Reply(1, 142).has_value() || rig.Reply(2, 142).has_value(); });
				RunHero(400, [] { return false; });
				const auto second = rig.Reply(1, 142);
				Report(name, pursued && ran && held && kept && second && !rig.Reply(2, 142) && CountReplies(rig, 1, 141) == 1,
					std::format("pursued={} ran={} held={} kept={} answered={} dropped={} accepted141={}", pursued, ran, held, kept,
						second.has_value(), rig.Reply(2, 142).has_value(), CountReplies(rig, 1, 141)));
				StopHero(rig);
			}

			// A pursuit's retry held for its cooldown, then sent again with the same sync. The copy is dropped while
			// the first is held: taken as new, it found the chase already ended by the first and was answered
			// "chase ended", a type 2 for a request the server still held. The held one keeps the chased target,
			// which its retry came without, so its release casts at it (a REACH line for the target).
			void CheckHeldRetryCopyDropped() {
				constexpr const char* name = "held-retry-copy-dropped";
				const auto basicId = utils::hash_id("EnergySentinelBasic");
				const glm::vec3 base(-960.f, 400.f, 0.f);
				auto rig = StartHero(base);
				if (!rig.hero || !rig.enemy || !mLua.GetAbility(basicId)) {
					Report(name, false, "no hero");
					StopHero(rig);
					return;
				}
				TraceHeroPursuit(rig);
				rig.enemy->SetPosition(base + glm::vec3(10.f, 0.f, 0.f));
				RunHero(60, [] { return false; });
				const auto near = rig.enemy->GetPosition() - glm::vec3(2.f, 0.f, 0.f);

				mGame.DriveActionCommand(rig.hero, HeroCommand(rig.hero, rig.enemy, RakNet::ActionCommand::UseCharacterAbility, 181, 1), basicId);
				const bool pursued = rig.Reply(8, 181).has_value();
				rig.hero->SetPosition(near);
				// Still cooling down when the hero arrives.
				rig.hero->GetCooldowns().Start(basicId, mGame.GetTime(), 600);
				mGame.DriveActionCommand(rig.hero, RetryCommand(rig.hero, rig.enemy, 181, 0), basicId);
				const bool held = !rig.Reply(1, 181) && !rig.Reply(2, 181) && SawArrival(rig, rig.enemy->GetId());
				// The copy.
				mGame.DriveActionCommand(rig.hero, RetryCommand(rig.hero, rig.enemy, 181, 0), basicId);
				const bool dropped = !rig.Reply(2, 181) && std::ranges::any_of(*rig.actions, [](const std::string& line) {
					return line.starts_with("ACTION duplicate ") && line.find(" sync=181 ") != std::string::npos && line.find("cause=held") != std::string::npos;
				});
				const auto before = rig.actions->size();
				RunHero(2000, [&] { return rig.Reply(1, 181).has_value() || rig.Reply(2, 181).has_value(); });
				const auto reach = std::format("target={} ", rig.enemy->GetId());
				const bool atTarget = std::any_of(rig.actions->begin() + static_cast<std::ptrdiff_t>(before), rig.actions->end(), [&](const std::string& line) {
					return line.starts_with("REACH ") && line.find(reach) != std::string::npos;
				});
				const bool answered = CountReplies(rig, 1, 181) == 1 && !rig.Reply(2, 181);
				Report(name, pursued && held && dropped && answered && atTarget,
					std::format("pursued={} held={} dropped={} answered={} atTarget={} rejected={}", pursued, held, dropped, answered, atTarget,
						rig.Reply(2, 181).has_value()));
				StopHero(rig);
			}

			// Type 10 (0x4dfb20) leaves the client's pursuit slot alone, so its arrival retry still comes: the chase
			// stays, and the retry runs at the chased target (sync 228, play test 5, ran at none). A new request
			// after the type 10 is checked like any cast: still far, it pursues.
			void CheckCancelKeepsChase() {
				constexpr const char* name = "cancel-keeps-chase";
				const auto basicId = utils::hash_id("EnergySentinelBasic");
				const glm::vec3 base(-800.f, 400.f, 0.f);
				auto rig = StartHero(base);
				if (!rig.hero || !rig.enemy || !mLua.GetAbility(basicId)) {
					Report(name, false, "no hero");
					StopHero(rig);
					return;
				}
				TraceHeroPursuit(rig);
				rig.enemy->SetPosition(base + glm::vec3(10.f, 0.f, 0.f));
				RunHero(60, [] { return false; });
				const auto near = rig.enemy->GetPosition() - glm::vec3(2.f, 0.f, 0.f);

				mGame.DriveActionCommand(rig.hero, HeroCommand(rig.hero, rig.enemy, RakNet::ActionCommand::UseCharacterAbility, 151, 1), basicId);
				const bool pursued = rig.Reply(8, 151).has_value();
				mGame.DriveActionCommand(rig.hero, HeroCommand(rig.hero, nullptr, RakNet::ActionCommand::Cancel, 0, 0), basicId);
				rig.hero->SetPosition(near);
				mGame.DriveActionCommand(rig.hero, RetryCommand(rig.hero, rig.enemy, 151, 0), basicId);
				const bool ran = rig.Reply(1, 151).has_value();
				const bool atTarget = SawArrival(rig, rig.enemy->GetId());
				RunHero(2000, [&] { return rig.Reply(4, 151).has_value() && mGame.IsCastReady(rig.hero, basicId, 1); });

				rig.hero->SetPosition(base);
				mGame.DriveActionCommand(rig.hero, HeroCommand(rig.hero, rig.enemy, RakNet::ActionCommand::UseCharacterAbility, 152, 1), basicId);
				mGame.DriveActionCommand(rig.hero, HeroCommand(rig.hero, nullptr, RakNet::ActionCommand::Cancel, 0, 0), basicId);
				mGame.DriveActionCommand(rig.hero, HeroCommand(rig.hero, rig.enemy, RakNet::ActionCommand::UseCharacterAbility, 153, 1), basicId);
				const bool newPursues = rig.Reply(8, 152).has_value() && rig.Reply(8, 153).has_value() && !rig.Reply(1, 153);
				Report(name, pursued && ran && atTarget && newPursues,
					std::format("pursued={} ran={} atTarget={} newPursues={}", pursued, ran, atTarget, newPursues));
				StopHero(rig);
			}

			// The player's own move after a type 8 does not end the chase for a retry: the client keeps a request
			// it sent but has not predicted yet (its cooldown's last 250 ms) through the move, predicts it after,
			// and pursues and retries it (CastPursuit::EndByMove). Seen in the evening play test of 2026-11-28:
			// sync 210 pursued, a move, the retry answered "chase ended", and the Rogue never swung at 559.
			void CheckMoveKeepsChaseForRetry() {
				constexpr const char* name = "move-keeps-chase-for-retry";
				const auto basicId = utils::hash_id("EnergySentinelBasic");
				const glm::vec3 base(-800.f, 480.f, 0.f);
				auto rig = StartHero(base);
				if (!rig.hero || !rig.enemy || !mLua.GetAbility(basicId)) {
					Report(name, false, "no hero");
					StopHero(rig);
					return;
				}
				TraceHeroPursuit(rig);
				rig.enemy->SetPosition(base + glm::vec3(10.f, 0.f, 0.f));
				RunHero(60, [] { return false; });
				const auto near = rig.enemy->GetPosition() - glm::vec3(2.f, 0.f, 0.f);

				mGame.DriveActionCommand(rig.hero, HeroCommand(rig.hero, rig.enemy, RakNet::ActionCommand::UseCharacterAbility, 171, 1), basicId);
				const bool pursued = rig.Reply(8, 171).has_value();
				// A ground click well away from the target.
				auto move = HeroCommand(rig.hero, nullptr, RakNet::ActionCommand::Movement, 0, 0);
				move.movement.goalPosition = base + glm::vec3(0.f, -8.f, 0.f);
				move.movement.goalFlags = 0x001;
				mGame.DriveActionCommand(rig.hero, move, 0);
				RunHero(100, [] { return false; });
				rig.hero->SetPosition(near);
				mGame.DriveActionCommand(rig.hero, RetryCommand(rig.hero, rig.enemy, 171, 0), basicId);
				const bool ran = rig.Reply(1, 171).has_value();
				const bool ended = rig.Reply(2, 171).has_value();
				const bool atTarget = SawArrival(rig, rig.enemy->GetId());
				RunHero(2000, [&] { return rig.Reply(4, 171).has_value() && mGame.IsCastReady(rig.hero, basicId, 1); });
				Report(name, pursued && ran && !ended && atTarget,
					std::format("pursued={} ran={} ended={} atTarget={}", pursued, ran, ended, atTarget));
				StopHero(rig);
			}

			// A retry casts what its chase was asked for, whatever index it names (0x4d50e0 picks the first bar slot
			// with the same id: sync 211 came back as index 4, sync 233 as index 3). A retry for a chase the server
			// ended (another cast in between) is answered at once; a new target-0 request with the same flag byte is
			// an ordinary cast.
			void CheckRetryUsesChasedAbility() {
				constexpr const char* name = "retry-uses-chased-ability";
				const auto basicId = utils::hash_id("EnergySentinelBasic");
				const glm::vec3 base(-840.f, 400.f, 0.f);
				auto rig = StartHero(base);
				if (!rig.hero || !rig.enemy || !mLua.GetAbility(basicId)) {
					Report(name, false, "no hero");
					StopHero(rig);
					return;
				}
				TraceHeroPursuit(rig);
				rig.enemy->SetPosition(base + glm::vec3(10.f, 0.f, 0.f));
				RunHero(60, [] { return false; });
				const auto near = rig.enemy->GetPosition() - glm::vec3(2.f, 0.f, 0.f);

				mGame.DriveActionCommand(rig.hero, HeroCommand(rig.hero, rig.enemy, RakNet::ActionCommand::UseCharacterAbility, 161, 1), basicId);
				rig.hero->SetPosition(near);
				// No ability given: the index alone would name another slot.
				mGame.DriveActionCommand(rig.hero, RetryCommand(rig.hero, rig.enemy, 161, 3), 0);
				const auto accepted = rig.Reply(1, 161);
				const bool chased = accepted && Field<uint32_t>(accepted->bytes, 0x04) == basicId && Field<uint32_t>(accepted->bytes, 0x08) == 0 &&
					SawArrival(rig, rig.enemy->GetId());
				RunHero(2000, [&] { return rig.Reply(4, 161).has_value() && mGame.IsCastReady(rig.hero, basicId, 1); });

				rig.hero->SetPosition(base);
				mGame.DriveActionCommand(rig.hero, HeroCommand(rig.hero, rig.enemy, RakNet::ActionCommand::UseCharacterAbility, 162, 1), basicId);
				const bool secondPursued = rig.Reply(8, 162).has_value();
				rig.hero->SetPosition(near);
				mGame.DriveActionCommand(rig.hero, HeroCommand(rig.hero, rig.enemy, RakNet::ActionCommand::UseCharacterAbility, 163, 1), basicId);
				mGame.DriveActionCommand(rig.hero, RetryCommand(rig.hero, rig.enemy, 162, 3), 0);
				const bool endedAtOnce = rig.Reply(1, 163).has_value() && rig.Reply(2, 162).has_value();
				RunHero(2000, [&] { return rig.Reply(4, 163).has_value() && mGame.IsCastReady(rig.hero, basicId, 1); });
				const bool notCast = CountReplies(rig, 1, 162) == 0;

				auto ground = HeroCommand(rig.hero, nullptr, RakNet::ActionCommand::UseCharacterAbility, 164, 1);
				ground.ability.unk = 0x7BEE1E01u;
				mGame.DriveActionCommand(rig.hero, ground, basicId);
				const bool groundCast = rig.Reply(1, 164).has_value();
				RunHero(1500, [&] { return rig.Reply(4, 164).has_value(); });

				Report(name, chased && secondPursued && endedAtOnce && notCast && groundCast,
					std::format("chased={} ability={} index={} secondPursued={} endedAtOnce={} notCast={} groundCast={}", chased,
						accepted ? Field<uint32_t>(accepted->bytes, 0x04) : 0, accepted ? Field<uint32_t>(accepted->bytes, 0x08) : 0, secondPursued,
						endedAtOnce, notCast, groundCast));
				StopHero(rig);
			}

			// The player's StopMovement is not sent back to its own client, which stopped the hero itself as it
			// sent it (0x4e5b90 case 4 -> 0xa14d70) and takes a LocomotionDataUpdate for its own hero too
			// (0x539900): one arriving after its next move order stopped that walk. The server has the hero
			// where the command says.
			void CheckStopNotEchoedToOwner() {
				constexpr const char* name = "stop-not-echoed-to-owner";
				const glm::vec3 base(-880.f, 400.f, 0.f);
				auto rig = StartHero(base);
				if (!rig.hero) {
					Report(name, false, "no hero");
					StopHero(rig);
					return;
				}
				auto move = HeroCommand(rig.hero, nullptr, RakNet::ActionCommand::Movement, 0, 0);
				move.movement.goalPosition = base + glm::vec3(5.f, 0.f, 0.f);
				move.movement.goalFlags = 0x001;
				mGame.DriveActionCommand(rig.hero, move, 0);
				RunHero(100, [] { return false; });

				rig.sent->clear();
				const auto at = base + glm::vec3(1.f, 0.f, 0.f);
				auto stop = HeroCommand(rig.hero, nullptr, RakNet::ActionCommand::StopMovement, 0, 0);
				stop.data.position = at;
				mGame.DriveActionCommand(rig.hero, stop, 0);
				RunHero(100, [] { return false; });
				const auto echoes = CountFor(rig, RakNet::PacketID::LocomotionDataUpdate, rig.hero->GetId()) +
					CountFor(rig, RakNet::PacketID::ObjectPlayerMove, rig.hero->GetId());
				const auto off = glm::distance(rig.hero->GetPosition(), at);
				const bool stopped = (rig.hero->GetLocomotionData()->GetGoalFlags() & 0x020) != 0;
				Report(name, echoes == 0 && off < 0.01f && stopped, std::format("echoes={} off={:.2f} stopped={}", echoes, off, stopped));
				StopHero(rig);
			}

			// A script's nLocomotion.Stop on a hero is a stop, not a teleport: native Stop (0xa00610) sends
			// ObjectPlayerMove (message 0x12), and as an ObjectTeleport it put the hero back where its last command
			// was sent from (a teleporter's start, an obelisk, the exit). Its client still gets one
			// LocomotionDataUpdate 0x020 (0x539900 takes it unbusy, and stops the mover where it is). A
			// TeleportObject still teleports and raises the stamp (0xa09b39).
			void CheckHeroScriptStopNoTeleport() {
				constexpr const char* name = "hero-script-stop-no-teleport";
				const glm::vec3 base(-920.f, 400.f, 0.f);
				auto rig = StartHero(base);
				if (!rig.hero) {
					Report(name, false, "no hero");
					StopHero(rig);
					return;
				}
				RunHero(100, [] { return false; });
				rig.sent->clear();
				const auto stamp = rig.hero->GetInputSyncStamp();
				sol::protected_function stop = mState["nLocomotion"]["Stop"];
				const bool called = stop(rig.hero->GetId()).valid();
				RunHero(100, [] { return false; });
				const auto teleports = CountFor(rig, RakNet::PacketID::ObjectTeleport, rig.hero->GetId());
				const auto moves = CountFor(rig, RakNet::PacketID::ObjectPlayerMove, rig.hero->GetId());
				const auto updates = CountFor(rig, RakNet::PacketID::LocomotionDataUpdate, rig.hero->GetId());
				const bool sameStamp = rig.hero->GetInputSyncStamp() == stamp;

				rig.sent->clear();
				const auto to = base + glm::vec3(3.f, 0.f, 0.f);
				sol::protected_function teleport = mState["nLocomotion"]["TeleportObject"];
				teleport(rig.hero->GetId(), to.x, to.y, to.z);
				RunHero(100, [] { return false; });
				const bool teleported = CountFor(rig, RakNet::PacketID::ObjectTeleport, rig.hero->GetId()) >= 1 &&
					rig.hero->GetInputSyncStamp() != stamp;
				Report(name, called && teleports == 0 && moves == 1 && updates == 1 && sameStamp && teleported,
					std::format("called={} teleports={} moves={} updates={} sameStamp={} teleported={}", called, teleports, moves, updates,
						sameStamp, teleported));
				StopHero(rig);
			}

			// The level's one-shot state goes reliably (RakNet::StateReliability), as the level checks send it:
			// sent once and never again, a lost one left the client stuck. seen: per packet id, how many went
			// unreliably and reliably; updates: each ObjectUpdate's object and whether it went reliably.
			void CheckLevelStateGoesReliably(const std::map<uint8_t, std::array<size_t, 2>>& seen,
				const std::vector<std::pair<uint32_t, bool>>& updates) {
				constexpr const char* name = "level-state-packets-go-reliably";
				using RakNet::PacketID;
				constexpr std::array requiredIds { PacketID::ObjectCreate, PacketID::DirectorState, PacketID::ObjectivesComplete,
					PacketID::ChainGameMsgs, PacketID::SetObjectGfxState };
				constexpr std::array optionalIds { PacketID::ObjectDelete, PacketID::ObjectivesInitForLevel, PacketID::ObjectiveAdd,
					PacketID::PlayerCharacterDeploy, PacketID::ChainVoteMsgs, PacketID::ChainCashOutMsgs, PacketID::DebugPing };
				bool good = true;
				std::string details;
				auto judge = [&](PacketID id, bool mustBeSeen) {
					const auto it = seen.find(static_cast<uint8_t>(id));
					const size_t unreliable = it != seen.end() ? it->second[0] : 0;
					const size_t reliable = it != seen.end() ? it->second[1] : 0;
					if (unreliable > 0 || (mustBeSeen && reliable == 0)) {
						good = false;
					}
					if (unreliable + reliable > 0 || mustBeSeen) {
						details += std::format("{}={}/{} ", RakNet::to_string(id), reliable, unreliable + reliable);
					}
				};
				for (const auto id : requiredIds) {
					judge(id, true);
				}
				for (const auto id : optionalIds) {
					judge(id, false);
				}

				// Each door's opening and closing went reliably.
				size_t doors = 0;
				size_t doorsReliable = 0;
				if (const auto* encounters = mGame.GetEncounters()) {
					for (const auto& [_, doorId] : encounters->GetDoors()) {
						++doors;
						doorsReliable += std::ranges::any_of(updates, [doorId](const auto& update) { return update.first == doorId && update.second; });
					}
				}
				Report(name, good && doors > 0 && doorsReliable == doors, details + std::format("doors={}/{}", doorsReliable, doors));
			}

			// Bosses and pets end through nGameObject.KillObject, which must die like a killing hit.
			void CheckKillObjectEndsPassive() {
				auto mob = mGame.GetObjectManager().Create(utils::hash_id(passiveNounName));
				if (!mob || !mob->GetNoun() || Game::PassiveModifiers(mLua).Start(mob) == 0) {
					Report("kill-object-ends-passive", false, "no passive to end");
					return;
				}

				sol::protected_function kill = mState["nGameObject"]["KillObject"];
				const bool called = kill(mob->GetId()).valid();
				mGame.GetModifiers().Update();

				const auto left = Manager().GetAll(mob->GetId()).size();
				Report("kill-object-ends-passive", called && mob->GetHealth() <= 0 && left == 0,
					"health=" + std::to_string(mob->GetHealth()) + " left=" + std::to_string(left));
			}

			// The nomad drone passive makes its drone with nObjectManager.CreateCreature and gives it an owner.
			void CheckDronePassiveSpawnsDrone() {
				auto agent = Spawn();
				sol::protected_function spid = mState["nUtil"]["SPID"];
				const auto id = Request(agent, agent, spid("NomadWithDronePassive"));
				Wait(100);

				const uint32_t droneNoun = utils::hash_id("NomadDrone.Noun");
				size_t drones = 0;
				size_t owned = 0;
				for (const auto& object : mGame.GetObjectManager().GetActiveObjects()) {
					if (object->GetNoun() && object->GetNoun()->GetId() == droneNoun) {
						++drones;
						owned += object->GetOwnerObject() == agent;
					}
				}
				Report("drone-passive-spawns-drone", id != 0 && drones == 1 && owned == 1,
					"id=" + std::to_string(id) + " drones=" + std::to_string(drones) + " owned=" + std::to_string(owned));
			}

			bool HasModifier(const Game::ObjectPtr& object, uint32_t guid) {
				for (uint32_t id : Manager().GetAll(object->GetId())) {
					const auto instance = Manager().Get(id);
					if (instance && instance->spec.guid == guid && !instance->markedForDelete) {
						return true;
					}
				}
				return false;
			}

			// The game's Zelem slow aura puts its slow on an enemy inside its trigger volume and takes
			// it off when the enemy leaves. Its own agent is never slowed, and the volume goes with it.
			// modifier_stealth shows its agent again when the agent uses an ability.
			void CheckStealthEndsOnUsedAbility() {
				auto agent = Spawn();
				sol::protected_function spid = mState["nUtil"]["SPID"];
				const auto id = Request(agent, agent, spid("StealthModifier"));
				Wait(100);
				const auto hidden = agent->GetStealthType();

				mGame.ReportUsedAbility(agent->GetId(), 0);
				Wait(100);
				const auto after = agent->GetStealthType();

				Report("stealth-ends-on-used-ability", id != 0 && hidden != Game::StealthType::None && after == Game::StealthType::None,
					"id=" + std::to_string(id) + " hidden=" + std::to_string(static_cast<int>(hidden)) +
					" after=" + std::to_string(static_cast<int>(after)));
			}

			// A cast that stealths its caster must not be broken by its own UsedAbility event, but the
			// next ability the agent uses shows it again.
			void CheckStealthCastKeepsItsStealth() {
				auto agent = Spawn();
				const auto stealthId = utils::hash_id("ModifierCheckStealthCast");
				const auto waitsId = utils::hash_id("ModifierCheckWaits");
				mLua.GetAbility(stealthId)->FindNumberedTick();
				mLua.GetAbility(waitsId)->FindNumberedTick();

				RakNet::CombatData cast {};
				cast.abilityId = stealthId;
				cast.abilityRank = 1;
				mGame.UseAbility(agent, cast);
				Wait(100);
				const auto hidden = agent->GetStealthType();

				cast.abilityId = waitsId;
				mGame.UseAbility(agent, cast);
				Wait(100);
				const auto after = agent->GetStealthType();

				Report("stealth-cast-keeps-its-stealth", hidden != Game::StealthType::None && after == Game::StealthType::None,
					"hidden=" + std::to_string(static_cast<int>(hidden)) + " after=" + std::to_string(static_cast<int>(after)));
			}

			// Vex's time bubble (SpacetimeRandom2, ability_delaying_sphere) is an object that lasts 12
			// seconds and then deletes itself. Runs the real ability, so this check takes about 14 s.
			void CheckTimeBubbleEnds() {
				auto agent = Spawn();
				const auto ability = mLua.GetAbility(utils::hash_id("SpacetimeRandom2"));
				if (!agent || !ability) {
					Report("time-bubble-ends", false, "no agent or ability");
					return;
				}

				// Bodies left by earlier checks do not count: a mob's body goes after a while, which would
				// look like the bubble taking something with it.
				const auto others = [this, &agent] {
					size_t count = 0;
					for (const auto& object : mGame.GetObjectManager().GetObjectsInRadius(Game::BoundingSphere(agent->GetPosition(), 30.f), {})) {
						const bool dead = object->HasCombatantData() && object->GetHealth() <= 0;
						count += object != agent && !object->IsMarkedForDeletion() && !dead;
					}
					return count;
				};

				const auto before = others();
				RakNet::CombatData cast {};
				cast.abilityId = utils::hash_id("SpacetimeRandom2");
				cast.abilityRank = 1;
				cast.cursorPosition = agent->GetPosition();
				mGame.UseAbility(agent, cast);
				Wait(1500);
				const auto during = others();
				Wait(12500);
				const auto after = others();

				Report("time-bubble-ends", during > before && after == before,
					"before=" + std::to_string(before) + " during=" + std::to_string(during) + " after=" + std::to_string(after));
			}

			// Blitz's Electron Sphere is a squad ability shot through the projectile template, which
			// reads the hero's shared ability offset as three numbers. The sphere is an object.
			void CheckElectronSphereFlies() {
				auto agent = Spawn();
				const auto count = [this, &agent] {
					size_t objects = 0;
					for (const auto& object : mGame.GetObjectManager().GetObjectsInRadius(Game::BoundingSphere(agent->GetPosition(), 60.f), {})) {
						objects += !object->IsMarkedForDeletion();
					}
					return objects;
				};

				const auto before = count();
				RakNet::CombatData cast {};
				cast.abilityId = utils::hash_id("PlasmaRandom_LightningBall");
				cast.abilityRank = 1;
				cast.cursorPosition = agent->GetPosition() + glm::vec3(10.f, 0.f, 0.f);
				mGame.UseAbility(agent, cast);
				Wait(1000);
				const auto during = count();
				Report("electron-sphere-flies", during > before, "before=" + std::to_string(before) + " during=" + std::to_string(during));
			}

			// Goliath's Zeta Beam (TechRandom, ability_tech_random.lua) shows itself only through nEvent.Notify:
			// the beam cyber_randomAbility_1 on the caster towards the beam's end, and cyber_common_hit_large
			// on each enemy it hits. The client's Notify (0xa11560) sends each as a ServerEvent and takes no
			// effect slot, so both go with index 0. Play test 2026-11-28: cast 4 times, the damage was there
			// but no beam, as Notify did nothing.
			void CheckZetaBeamShows() {
				constexpr const char* name = "zeta-beam-shows";
				const glm::vec3 spot(-520.f, 560.f, 0.f);
				auto agent = Spawn();
				auto enemy = Spawn();
				if (!agent || !enemy || !mLua.GetAbility(utils::hash_id("TechRandom"))) {
					Report(name, false, "no agent, enemy or ability");
					return;
				}
				agent->SetTeam(1);
				enemy->SetTeam(2);
				agent->SetPosition(spot);
				enemy->SetPosition(spot + glm::vec3(10.f, 0.f, 0.f));
				// New objects reach the spatial index on a later update.
				Wait(200);
				const float before = enemy->GetHealth();

				auto events = std::make_shared<std::vector<std::string>>();
				mLua.SetTraceObserver([events](const std::string& line) {
					if (line.starts_with("SERVEREVENT ")) {
						events->push_back(line);
					}
				});
				RakNet::CombatData cast {};
				cast.abilityId = utils::hash_id("TechRandom");
				cast.abilityRank = 1;
				cast.targetId = enemy->GetId();
				cast.cursorPosition = enemy->GetPosition();
				cast.targetPosition = enemy->GetPosition();
				mGame.UseAbility(agent, cast);
				Wait(600);
				mLua.SetTraceObserver(nullptr);

				const auto count = [&events](const std::string& text) {
					return std::ranges::count_if(*events, [&text](const std::string& line) { return line.find(text) != std::string::npos; });
				};
				const auto beam = count(std::format("asset={} object={} index=0 ", utils::hash_id("cyber_randomAbility_1.ServerEventDef"), agent->GetId()));
				const auto hit = count(std::format("asset={} object={} index=0 ", utils::hash_id("cyber_common_hit_large.ServerEventDef"), enemy->GetId()));
				const float after = enemy->GetHealth();
				Report(name, beam == 1 && hit == 1 && after < before,
					std::format("beam={} hit={} health={:.1f}->{:.1f} events={}", beam, hit, before, after, events->size()));
				for (size_t i = 0; i < events->size() && i < 4; ++i) {
					mReport << "  " << (*events)[i] << "\n";
				}
				agent->MarkForDeletion();
				enemy->MarkForDeletion();
			}

			// Blitz's Plasma Wreath (bytecode of modifier_lightningrogue_support.lua): every checkInterval
			// (2 s) one orb strikes the first enemy within 5, and the wreath ends with its last orb.
			// Rank 2 has 4 orbs: strikes at about 0, 2, 4 and 6 s.
			void CheckWreathOrbsStrikeAndEnd() {
				const glm::vec3 spot(-500.f, 500.f, 0.f);
				auto agent = Spawn();
				auto enemy = Spawn();
				agent->SetTeam(1);
				enemy->SetTeam(2);
				agent->SetPosition(spot);
				enemy->SetPosition(spot + glm::vec3(2.f, 0.f, 0.f));
				const float before = enemy->GetHealth();

				sol::protected_function spid = mState["nUtil"]["SPID"];
				const auto id = Request(agent, agent, spid("LightningRogueSupportModifier"), 2);
				std::string timeline;
				for (int step = 0; step < 15; ++step) {
					Wait(500);
					timeline += " " + std::to_string(static_cast<int>(before - enemy->GetHealth()));
				}
				const bool runningAfterFirst = id != 0;
				const float afterFirst = enemy->GetHealth();
				const bool ended = id != 0 && !Manager().Get(id);
				Report("wreath-orbs-strike-and-end", runningAfterFirst && afterFirst < before && ended,
					"id=" + std::to_string(id) + " health=" + std::to_string(before) + "->" + std::to_string(afterFirst) +
					"->" + std::to_string(enemy->GetHealth()) + " ended=" + std::to_string(ended) + " lost every 0.5 s:" + timeline);
				agent->MarkForDeletion();
				enemy->MarkForDeletion();
			}

			void CheckAuraSlowsEnemyInside() {
				auto* volumes = mGame.GetTriggerVolumes();
				const size_t volumesBefore = volumes ? volumes->Count() : 0;

				// Away from the other checks' mobs, which sit at the origin.
				const glm::vec3 spot(500.f, 500.f, 0.f);
				auto agent = Spawn();
				auto enemy = Spawn();
				agent->SetTeam(1);
				enemy->SetTeam(2);
				agent->SetPosition(spot);
				enemy->SetPosition(spot + glm::vec3(5.f, 0.f, 0.f));

				sol::protected_function spid = mState["nUtil"]["SPID"];
				const uint32_t slow = spid("ZelemSlow");
				const auto id = Request(agent, agent, spid("ZelemSlowAura"));
				Wait(100);
				const bool inside = HasModifier(enemy, slow);
				const bool agentSlowed = HasModifier(agent, slow);

				enemy->SetPosition(spot + glm::vec3(60.f, 0.f, 0.f));
				Wait(100);
				const bool outside = HasModifier(enemy, slow);

				agent->MarkForDeletion();
				Wait(100);
				const size_t volumesAfter = volumes ? volumes->Count() : 0;

				Report("aura-slows-enemy-inside", id != 0 && inside && !agentSlowed && !outside && volumesAfter == volumesBefore,
					"id=" + std::to_string(id) + " inside=" + std::to_string(inside) + " agent=" + std::to_string(agentSlowed) +
					" outside=" + std::to_string(outside) + " volumes=" + std::to_string(volumesBefore) + "->" + std::to_string(volumesAfter));
			}

			// A script's jump, as charges and knockbacks make them: the object rises on the way and
			// lands its distance away, then stops jumping.
			void CheckJumpLandsWhereItAimed() {
				auto object = Spawn();
				const glm::vec3 start(-500.f, 500.f, 0.f);
				object->SetPosition(start);

				// 10 along +X at 20 a second, 1 to 3 high, the highest from 5 away.
				sol::protected_function jump = mState["nLocomotion"]["JumpInDirection"];
				sol::protected_function_result started = jump(object->GetId(), 1, 0, 0, 10, 20, 1, 0, 0, 1, 3, 5);
				const bool began = started.valid() && started.get_type() == sol::type::boolean && started.get<bool>();

				Wait(240);
				const auto& middle = object->GetPosition();
				const bool rose = middle.z > start.z + 1.f && middle.x > start.x + 2.f && middle.x < start.x + 9.f;
				Wait(500);
				const auto& end = object->GetPosition();
				const bool landed = std::abs(end.x - (start.x + 10.f)) < 0.01f && std::abs(end.z - start.z) < 0.01f;
				const bool jumping = object->GetLocomotionData() && object->GetLocomotionData()->IsJumping();

				Report("jump-lands-where-it-aimed", began && rose && landed && !jumping,
					"began=" + std::to_string(began) + " rose=" + std::to_string(rose) + " landed=" + std::to_string(landed) +
					" end=" + std::to_string(end.x - start.x) + "," + std::to_string(end.z - start.z));
				object->MarkForDeletion();
			}

			// The game's own thorns script, given a melee hit, hits the attacker back.
			void CheckThornsHitsMeleeAttackerBack() {
				auto victim = Spawn();
				auto attacker = Spawn();

				sol::protected_function spid = mState["nUtil"]["SPID"];
				const uint32_t guid = spid("ThornsModifier");
				const auto id = Request(victim, victim, guid);

				const float before = attacker->GetHealth();
				Game::DamageReport hit;
				hit.victim = victim->GetId();
				hit.attacker = attacker->GetId();
				hit.amount = 100.f;
				hit.descriptors = mState["nDescriptors"]["IsMelee"].get_or(0u);
				mGame.ReportDamage(hit);
				Wait(40);

				const float after = attacker->GetHealth();
				Report("thorns-hits-melee-attacker-back", id != 0 && after < before,
					"id=" + std::to_string(id) + " attacker=" + std::to_string(before) + "->" + std::to_string(after));
			}

			void CheckFailedStartEndsIt() {
				auto agent = Spawn();
				auto caster = Spawn();

				sol::protected_function brokenGuid = mState["ModifierCheckBrokenGuid"];
				const uint32_t guid = brokenGuid();

				const auto id = Request(agent, caster, guid);
				const bool startedRunning = id != 0 && static_cast<bool>(Manager().Get(id));
				Wait(100);

				const int stops = mState["ModifierCheckBroken"]["stops"];
				Report("failed-start-ends-it", startedRunning && !Manager().Get(id) && stops == 1,
					"id=" + std::to_string(id) + " left=" + std::to_string(static_cast<bool>(Manager().Get(id))) + " stops=" + std::to_string(stops));
			}

			void CheckDeactivateCanRequestItself() {
				auto agent = Spawn();
				auto caster = Spawn();

				sol::protected_function helperGuid = mState["ModifierCheckHelperGuid"];
				const uint32_t guid = helperGuid();

				sol::table helper = mState["ModifierCheckHelper"];
				helper["stops"] = 0;

				const auto agentId = agent->GetId();
				const auto id = Request(agent, caster, guid);
				helper["requestAgain"] = agentId;

				agent->MarkForDeletion();
				agent.reset();
				mGame.GetObjectManager().Update(0.05f);
				helper["requestAgain"] = sol::lua_nil;

				const int stops = helper["stops"];
				Report("deactivate-can-request-itself", id != 0 && stops == 1 && Manager().GetAll(agentId).empty(),
					"stops=" + std::to_string(stops) + " left=" + std::to_string(Manager().GetAll(agentId).size()));
			}

			void CheckReusedIdKeepsItsChanges(uint32_t slow) {
				auto agent = Spawn();
				auto caster = Spawn();
				auto other = Spawn();

				const auto otherId = other->GetId();
				const auto id = Request(agent, caster, slow);
				sol::protected_function change = mState["ModifierCheckChangeInside"];
				change(id, otherId);

				other->MarkForDeletion();
				other.reset();
				mGame.GetObjectManager().Update(0.05f);

				auto reused = Spawn();
				const float before = Strength(reused);
				reused->AddAttributeChange(static_cast<uint8_t>(Game::AttributeType::Strength), 5, Game::AttributeOp::Add);
				EndNow(id);

				// Ids are never reused now (a stale id cannot reach a new object), so this checks that a
				// modifier whose object went away takes nothing from the next object at its end.
				Report("removed-object-leaves-new-changes", reused->GetId() != otherId && Strength(reused) == before + 5,
					"newId=" + std::to_string(reused->GetId() != otherId) + " before=" + std::to_string(before) + " after=" + std::to_string(Strength(reused)));
			}

			void CheckMarkedObjectsOutlastDeactivate() {
				auto first = Spawn();
				auto second = Spawn();

				sol::protected_function helperGuid = mState["ModifierCheckHelperGuid"];
				sol::protected_function witnessGuid = mState["ModifierCheckWitnessGuid"];
				const uint32_t helperId = helperGuid();
				const uint32_t witnessId = witnessGuid();

				sol::table helper = mState["ModifierCheckHelper"];
				sol::table objects = helper["objects"];
				objects[1] = second->GetId();
				helper["first"] = first->GetId();
				helper["sawFirst"] = sol::lua_nil;

				Request(first, first, helperId);
				Request(second, second, witnessId);

				// Only the first object is marked here. Its deactivate marks the second.
				first->MarkForDeletion();
				first.reset();
				second.reset();
				mGame.GetObjectManager().Update(0.05f);

				const bool sawFirst = helper.get_or("sawFirst", false);
				Report("marked-objects-outlast-deactivate", sawFirst, "sawFirst=" + std::to_string(sawFirst));
			}

			void CheckCanUseReadsItsOwnContext() {
				auto agent = Spawn();

				sol::table helper = mState["ModifierCheckHelper"];
				sol::table result = mState.create_table();

				sol::protected_function request = mState["ModifierCheckPropertyRequest"];
				request(agent->GetId(), result);
				const double inThread = helper.get_or("sawProperty", 0.0);
				const bool restored = result.get_or("restored", false);

				sol::protected_function requestOnMain = mState["ModifierCheckPropertyRequestOnMain"];
				sol::protected_function_result onMain = requestOnMain(agent->GetId());
				const double mainValue = helper.get_or("sawProperty", 0.0);

				Report("can-use-reads-its-own-context", inThread == 7 && restored && onMain.valid() && mainValue == 8,
					"thread=" + std::to_string(inThread) + " restored=" + std::to_string(restored) + " main=" + std::to_string(mainValue));

				for (uint32_t running : Manager().GetAll(agent->GetId())) {
					EndNow(running);
				}
			}

			void CheckResetAnimationReachesTheClient() {
				auto agent = Spawn();

				mPackets->clear();
				sol::protected_function reset = mState["nGameObject"]["ResetAnimationState"];
				reset(agent->GetId());

				Report("reset-animation-reaches-the-client", Saw("SetAnimationState"), "");
			}

			void CheckPrimaryAttributeCanBeRead() {
				auto agent = Spawn();

				sol::protected_function primary = mState["nAttribute"]["GetPrimaryAttributeValue"];
				sol::protected_function_result result = primary(agent->GetId());

				Report("primary-attribute-can-be-read", result.valid(), "");
			}

			// This ability requires a module that only exists under the hash of its name.
			void CheckHashedModulesLoad() {
				sol::object ability = mState["nAbility"]["scripts"]["LightningRogueActive"];
				Report("hashed-modules-load", ability.is<sol::table>(), "");
			}

			void CheckSecondCastRuns() {
				auto agent = Spawn();
				const auto ability = mLua.GetAbility(utils::hash_id("ModifierCheckWaits"));
				ability->FindNumberedTick();

				ability->Tick(agent, nullptr, glm::vec3(0.f), 1);
				ability->Tick(agent, nullptr, glm::vec3(0.f), 1);
				Wait(120);

				sol::table cast = mState["ModifierCheckCast"];
				const int casts = cast["casts"];
				Report("second-cast-runs", casts == 2, "casts=" + std::to_string(casts));
			}

			// Scripts give a position with no height, then its radius. This facing is along X.
			void CheckMeleeArcFindsTargets() {
				sol::protected_function arc = mState["nMathUtil"]["CircleIntersectsArc"];
				constexpr float quarterTurn = 1.5707964f;

				sol::protected_function_result ahead = arc(1.f, 0.f, 0.5f, 0.f, 0.f, 1.f, 0.f, 2.f, quarterTurn);
				sol::protected_function_result behind = arc(-1.f, 0.f, 0.5f, 0.f, 0.f, 1.f, 0.f, 2.f, quarterTurn);

				const bool hitsAhead = ahead.valid() && ahead.get<bool>();
				const bool hitsBehind = !behind.valid() || behind.get<bool>();
				Report("melee-arc-finds-targets", hitsAhead && !hitsBehind,
					"ahead=" + std::to_string(hitsAhead) + " behind=" + std::to_string(hitsBehind));
			}

			void CheckDistanceCanBeRead() {
				auto first = Spawn();
				auto second = Spawn();
				first->SetPosition(glm::vec3(0.f));
				second->SetPosition(glm::vec3(3.f, 4.f, 0.f));

				sol::protected_function distance = mState["nGameObject"]["GetObjectDistance"];
				sol::protected_function_result result = distance(first->GetId(), second->GetId());
				sol::optional<float> value = result;
				const float expected = std::max(0.f, 5.f - first->GetFootprintRadius() - second->GetFootprintRadius());

				Report("distance-can-be-read", value && std::abs(*value - expected) < 0.001f,
					"distance=" + std::to_string(value.value_or(-1.f)) + " expected=" + std::to_string(expected));
			}

			// A cast the player cancels still runs its Deactivate step, so its stat change comes off.
			void CheckCancelledCastUndoesItsChanges(const char* abilityName, const char* checkName) {
				auto agent = Spawn();
				const auto ability = mLua.GetAbility(utils::hash_id(abilityName));
				ability->FindNumberedTick();

				const float before = agent->GetAttributeValue(Game::AttributeType::Strength);
				ability->Tick(agent, nullptr, glm::vec3(0.f), 1);
				const float during = agent->GetAttributeValue(Game::AttributeType::Strength);

				mLua.CancelThread(agent->GetLuaThread());
				const float after = agent->GetAttributeValue(Game::AttributeType::Strength);
				sol::table cancel = mState["ModifierCheckCancel"];
				const bool ended = cancel["ended"].get_or(false);
				cancel["ended"] = false;

				Report(checkName, during > before && after == before && ended && !agent->GetLuaThread(),
					"before=" + std::to_string(before) + " during=" + std::to_string(during) + " after=" + std::to_string(after) +
					" ended=" + std::to_string(ended));
			}

			// The client holds a cast's changes outside the script, so a Deactivate that dies cannot keep them.
			void CheckFailedDeactivateUndoesItsChanges() {
				auto agent = Spawn();
				const auto ability = mLua.GetAbility(utils::hash_id("ModifierCheckDeactivateFails"));
				ability->FindNumberedTick();

				const float before = agent->GetAttributeValue(Game::AttributeType::Strength);
				ability->Tick(agent, nullptr, glm::vec3(0.f), 1);
				const float during = agent->GetAttributeValue(Game::AttributeType::Strength);

				mLua.CancelThread(agent->GetLuaThread());
				const float after = agent->GetAttributeValue(Game::AttributeType::Strength);

				Report("failed-deactivate-undoes-its-changes", during > before && after == before,
					"before=" + std::to_string(before) + " during=" + std::to_string(during) + " after=" + std::to_string(after));
			}

			void CheckFailedCastRunsDeactivate() {
				auto agent = Spawn();
				const auto ability = mLua.GetAbility(utils::hash_id("ModifierCheckFails"));
				ability->FindNumberedTick();

				ability->Tick(agent, nullptr, glm::vec3(0.f), 1);

				sol::table cast = mState["ModifierCheckCast"];
				const uint32_t stopped = cast["stopped"];
				Report("failed-cast-runs-deactivate", stopped == agent->GetId(), "stopped=" + std::to_string(stopped));
			}

			// 1-1's data as the encounters read it: the captain is found by name though its noun and class
			// are filed under its hash, the planet config gives ZelemBoss, and the horde markersets are
			// one variant group whose triggers drop SpikeA3's points.
			void CheckLevelDataNamesTheBoss() {
				const auto& nouns = Game::NounDatabase::Instance();
				const auto captain = nouns.Get(utils::hash_id("ZelemSpecialHaster_Captain.Noun"));
				const auto& captainClass = captain ? captain->GetNonPlayerClassData() : nullptr;
				// Illust the Accelerator: a captain of rank 3 and challenge 75 (the class's name is not read yet).
				const bool named = captainClass && captainClass->GetType() == Game::NpcType::Captain && captainClass->GetNpcRank() == 3 &&
					captainClass->GetChallengeValue() == 75 &&
					Game::CaptainAffixes::AffixModifiers(*captainClass, 1) == std::vector<std::string> { "Swift_NPCAffixModifier", "Aura_Swift_NPCAffixModifier" };

				Game::Level level;
				const bool loaded = level.Load("", "zelems_1");
				const auto inRange = [](const std::vector<Game::DirectorClass>& classes, const char* noun) {
					return std::ranges::any_of(classes, [noun](const Game::DirectorClass& entry) {
						return utils::string_iequals(entry.GetNounName(), noun) && entry.GetMinLevel() <= 1 && 1 <= entry.GetMaxLevel();
					});
				};
				const bool planetBoss = inRange(level.GetPlanetConfig().GetBosses(), "ZelemBoss.Noun");
				const bool levelCaptain = inRange(level.GetConfig().GetCaptains(), "ZelemSpecialHaster_Captain.Noun");
				const auto hordes = std::ranges::count_if(level.GetMarkersetEntries(), [](const Game::MarkersetEntry& entry) {
					return entry.group == "Horde";
				});

				Game::Markerset horde;
				Game::Markerset spikes;
				size_t dropped = 0;
				if (level.GetMarkerset("zelems_1_Ai_Horde_1.Markerset", horde) && level.GetMarkerset("zelems_1_AI_SpikeA3.Markerset", spikes)) {
					const auto areas = Game::SpawnTriggerAreas(horde);
					for (const auto& marker : spikes.GetMarkers()) {
						dropped += Game::InSpawnTriggerArea(marker->GetPosition(), areas);
					}
				}
				Report("level-data-names-the-boss", named && loaded && planetBoss && levelCaptain && hordes == 3 && dropped == 2,
					std::format("captainNamed={} loaded={} planetBoss={} levelCaptain={} hordeVariants={} spikeA3Dropped={}",
						named, loaded, planetBoss, levelCaptain, hordes, dropped));
			}

			// The level's encounters, driven by hand: the check has no level, so it hands LevelEncounters
			// 1-1's own markersets and a pool of the check's mob, updates it every tick and watches
			// its trace.
			void PrepareEncounters() {
				if (mEncountersReady) {
					return;
				}
				mEncountersReady = true;

				// Challenge 10 makes a wave of three: 10, 1.2 * 20, 1.4 * 30, then 1.6 * 40 is over 55.
				constexpr int32_t mobChallenge = 10;
				mEncounterPool.sections[Game::directorLevelSection].minions = { { utils::hash_id(mobNounName), mobChallenge, true } };

				Game::EncounterDirector director;
				director.pool = &mEncounterPool;
				director.random = &mEncounterRandom;
				director.difficulty = 1;
				director.captains = { { utils::hash_id("ZelemSpecialHaster_Captain.Noun"), 1, 24, true, 75 } };
				mGame.GetEncounters()->SetDirector(std::move(director));

				mLua.SetTraceObserver([this](const std::string& line) {
					// SERVEREVENT event=: the client events (ClientEvent's lines), such as HordeIncoming.
					for (const char* prefix : { "SERVEREVENT event=", "HORDE", "DOOR", "GATE", "LEVELEVENT", "LEVELTRIGGER", "ACTIVATEHORDESPAWN", "BOSS", "CAPTAIN", "ELITE", "UNLOCK", "ENGINE-MODIFIER", "EXIT", "LEVEL complete", "UNDEPLOY", "BEAMOUT" }) {
						if (line.starts_with(prefix)) {
							mEncounterTrace.emplace_back(utils::get_milliseconds(), line);
							return;
						}
					}
				});
			}

			// Ticks the world and the encounters for a while; kill also kills each wave's creatures
			// as they come. Stops early once until says so.
			void RunEncounters(int milliseconds, const Game::HordeEncounter* kill = nullptr, const std::function<bool()>& until = {}) {
				auto& objects = mGame.GetObjectManager();
				for (int waited = 0; waited < milliseconds; waited += 20) {
					std::this_thread::sleep_for(std::chrono::milliseconds(20));
					mGame.Update();
					mGame.GetEncounters()->Update();
					if (kill) {
						for (const uint32_t id : kill->GetMembers()) {
							if (const auto member = objects.Get(id); member && member->GetHealth() > 0.f) {
								member->Kill();
							}
						}
					}
					if (until && until()) {
						return;
					}
				}
			}

			size_t Traced(std::string_view text) const {
				return std::ranges::count_if(mEncounterTrace, [text](const auto& entry) { return entry.second.find(text) != std::string::npos; });
			}

			std::optional<uint64_t> TracedAt(std::string_view text) const {
				for (const auto& [at, line] : mEncounterTrace) {
					if (line.find(text) != std::string::npos) {
						return at;
					}
				}
				return std::nullopt;
			}

			size_t DoorsIn(bool closed) {
				size_t count = 0;
				const uint32_t state = utils::hash_id(closed ? "door closed" : "door opened");
				for (const auto& [_, id] : mGame.GetEncounters()->GetDoors()) {
					if (const auto door = mGame.GetObjectManager().Get(id); door && door->HasCollision() == closed && door->GetGraphicsState() == state) {
						++count;
					}
				}
				return count;
			}

			// 1-1's Horde_1: the first player into its 15 m sphere starts it (activation 2). Its event
			// closes the three doors, turns the three gates on and registers the three spawners; the
			// banner comes at once and the first wave 2 s later. A creature that walks into a gate is sent
			// back toward the destination by HordeGateTeleporter and let go again. Once the four waves
			// are gone the doors open and the gates go off.
			void CheckHordeRunsItsWaves() {
				constexpr const char* markersetName = "zelems_1_Ai_Horde_1.Markerset";
				constexpr uint32_t triggerMarker = 2244983668;
				const glm::vec3 triggerAt(592.49402f, 11.32509f, 10.02104f);
				const glm::vec3 gateAt(611.03003f, -2.35968f, 10.66767f);
				const glm::vec3 gateDestination(595.15991f, 2.26729f, 10.02067f);

				Game::Markerset markerset;
				auto* encounters = mGame.GetEncounters();
				if (!encounters || !markerset.Load("", markersetName)) {
					Report("horde-trigger-spawns-first-wave", false, "no markerset");
					return;
				}
				PrepareEncounters();
				encounters->AddMarkerset(markersetName, markerset);
				encounters->CreateDoors();
				const auto* horde = encounters->GetEncounter(triggerMarker);
				const size_t triggersBefore = encounters->GetTriggers().Count();

				auto hero = Spawn();
				if (!horde || !hero) {
					Report("horde-trigger-spawns-first-wave", false, std::format("encounter={} hero={}", horde != nullptr, hero != nullptr));
					return;
				}
				hero->SetPlayerIndex(0);
				hero->SetPosition(triggerAt + glm::vec3(3.f, 0.f, 0.f));

				mPackets->clear();
				RunEncounters(100);
				const bool started = horde->IsActive();
				const size_t closed = DoorsIn(true);
				const size_t gates = encounters->GetTriggers().Count() - triggersBefore;
				// The HordeIncoming client event itself: any effect a script notifies is a ServerEvent too.
				const bool incoming = Traced("HORDE incoming marker=2244983668 wave=1") == 1 &&
					Traced(std::format("SERVEREVENT event={} ", std::to_underlying(Game::ClientEventID::HordeIncoming))) == 1;
				const size_t spawners = horde->GetSpawners().size();

				RunEncounters(2300, nullptr, [horde] { return horde->GetMemberCount() > 0; });
				RunEncounters(100);
				const size_t members = horde->GetMemberCount();
				const auto& state = encounters->GetDirectorState().Get();
				const bool stateSent = Saw("DirectorState") && state.hordeSpawned && state.activeHordeWaves == 1;
				Report("horde-trigger-spawns-first-wave", started && closed == 3 && gates == 3 && spawners == 3 && incoming && members > 0 && stateSent,
					std::format("started={} doorsClosed={} gates={} spawners={} incoming={} members={} directorState={}",
						started, closed, gates, spawners, incoming, members, stateSent));

				// Into a gate: the modifier slides it at most 7 m toward the destination, then ends.
				auto runner = Spawn();
				std::string gateDetails = "no runner";
				bool gateGood = false;
				if (runner) {
					runner->SetPosition(gateAt);
					const auto before = runner->GetPosition();
					RunEncounters(1500);
					const float moved = glm::distance(runner->GetPosition(), before);
					const float closer = glm::distance(before, gateDestination) - glm::distance(runner->GetPosition(), gateDestination);
					const float immobilized = runner->GetAttributeValue(Game::AttributeType::Immobilized);
					const float intangible = runner->GetAttributeValue(Game::AttributeType::Intangible);
					const bool running = Manager().FindFirst(runner->GetId(), utils::hash_id("HordeGateTeleporter")) != nullptr;
					const bool requested = Traced(std::format("object={} to=", runner->GetId())) > 0;
					gateGood = requested && moved > 6.5f && moved < 7.5f && closer > 6.f && immobilized <= 0.f && intangible <= 0.f && !running;
					gateDetails = std::format("requested={} moved={:.2f} closer={:.2f} immobilized={} intangible={} stillRunning={}",
						requested, moved, closer, immobilized, intangible, running);
					runner->MarkForDeletion();
				}
				Report("gate-teleports-and-lets-go", gateGood, gateDetails);

				RunEncounters(30000, horde, [horde] { return horde->IsDone(); });
				const bool done = horde->IsDone();
				const size_t opened = DoorsIn(false);
				const size_t gatesLeft = encounters->GetTriggers().Count() - triggersBefore;
				const size_t waves = Traced(" of 4 marker=2244983668");
				const bool banners = Traced("HORDE incoming marker=2244983668") == 2;
				const auto& after = encounters->GetDirectorState().Get();
				const bool stateCleared = !after.hordeSpawned && after.activeHordeWaves == 0 && !after.bossComplete;
				Report("horde-ends-and-opens-doors", done && opened == 3 && gatesLeft == 0 && waves == 4 && banners && stateCleared &&
					Traced("HORDE done marker=2244983668") == 1,
					std::format("done={} doorsOpened={} gatesLeft={} waves={} banners={} directorStateCleared={}",
						done, opened, gatesLeft, waves, banners, stateCleared));

				hero->SetPlayerIndex(0xFF);
				hero->MarkForDeletion();
				mGame.GetObjectManager().Update(0.05f);
			}

			// 1-1's boss arena: a player who stays 2 s in its 60 m sphere fires its trigger, whose event
			// registers the four arena spawners and whose Lua callback is the tutorial job. With every
			// player past the level the job waits 2 s and calls nGameDirector.ActivateHordeSpawn, which
			// starts the fight. Its captain, Illust the Accelerator, comes with the last wave as a
			// captain: CaptainCreateModifier, CaptainModifier and its two affixes. Its death and its
			// wave's end the fight: mbBossComplete, IsBossDead, and the level's end hook. From there the
			// level ends by RETURN TO SHIP: the arena's own LevelExitPoint stays shut (the shipped
			// BossDead is false), the player's hero beams out and LevelComplete follows:
			// ObjectivesComplete, then ChainGame 0 to the vote.
			void CheckBossArenaSpawnsTheCaptain() {
				constexpr const char* markersetName = "zelems_1_design_spawners.Markerset";
				constexpr uint32_t bossMarker = 223774364;
				const glm::vec3 bossAt(948.37360f, 674.00891f, 0.08800f);

				Game::Markerset markerset;
				auto* encounters = mGame.GetEncounters();
				auto* exits = mGame.GetLevelExit();
				if (!encounters || !exits || !markerset.Load("", markersetName)) {
					Report("boss-arena-spawns-captain", false, "no markerset");
					return;
				}
				PrepareEncounters();
				encounters->AddMarkerset(markersetName, markerset);
				const auto* boss = encounters->GetEncounter(bossMarker);
				auto hero = Spawn();
				if (!boss || !hero) {
					Report("boss-arena-spawns-captain", false, std::format("encounter={} hero={}", boss != nullptr, hero != nullptr));
					return;
				}

				// The objectives check ended this instance's level already, so it starts over: the boss
				// alive, the level being played. The arena's exit is the level's own LevelExitPoint marker.
				mGame.ResetLevelEnd();
				const size_t exitsBefore = exits->GetAgents().size();
				exits->Create(markerset.GetMarkers());
				const auto exit = exits->GetAgents().size() > exitsBefore ? exits->GetAgents().back() : nullptr;

				// Every player past 1-1 (nPlayer.HasBeatenThisLevel, 0xa054c0): the player's chain progression
				// at the level's index. A beaten 1-1 starts with five unlocked, and the job unlocks nothing.
				auto& chain = mGame.GetChainData();
				const uint32_t levelBefore = chain.GetLevelIndex();
				const auto player = mGame.GetPlayerByIndex(0);
				const uint32_t progressBefore = player ? player->GetUser()->get_account().chainProgression : 0;
				chain.SetLevelInstance(1);
				if (player) {
					player->SetChainProgression(1);
					player->ResetAbilityUnlocks();
				}
				const size_t unlocksBefore = Traced("UNLOCK");
				hero->SetPlayerIndex(0);
				hero->SetPosition(bossAt + glm::vec3(20.f, 0.f, 0.f));
				mPackets->clear();

				// The dwell, then the tutorial's 2 s
				RunEncounters(1500);
				const bool dwelt = !boss->IsStarted() && Traced("LEVELTRIGGER lua=nTutorial_SoloSupportUnlock.main") == 0;
				RunEncounters(6000, nullptr, [boss] { return boss->IsStarted(); });
				const bool started = boss->IsStarted();
				const auto fired = TracedAt("LEVELTRIGGER lua=nTutorial_SoloSupportUnlock.main");
				const auto activated = TracedAt("ACTIVATEHORDESPAWN");
				const auto waited = fired && activated ? static_cast<int64_t>(*activated - *fired) : -1;
				const size_t spawners = boss->GetSpawners().size();

				RunEncounters(30000, boss, [this, boss] {
					const auto leader = mGame.GetObjectManager().Get(boss->GetLeader());
					return leader && leader->IsCreated() && Manager().FindFirst(leader->GetId(), utils::hash_id("CaptainModifier"));
				});
				RunEncounters(300);
				const auto captain = mGame.GetObjectManager().Get(boss->GetLeader());
				const bool isIllust = captain && captain->GetNoun() && captain->GetNoun()->GetName() == "ZelemSpecialHaster_Captain.Noun";
				std::string modifiers;
				bool allModifiers = captain != nullptr;
				for (const char* name : { "CaptainCreateModifier", "CaptainModifier", "Swift_NPCAffixModifier", "Aura_Swift_NPCAffixModifier" }) {
					const bool running = captain && Manager().FindFirst(captain->GetId(), utils::hash_id(name));
					allModifiers = allModifiers && running;
					modifiers += std::format(" {}={}", name, running);
				}
				const auto& state = encounters->GetDirectorState().Get();
				const bool stateGood = captain && state.captainSpawned && state.bossHorde && state.hordeSpawned && state.bossId == captain->GetId();
				const bool lastWave = boss->GetWave() == boss->GetPlan().waves;
				const bool beatenKept = player && player->GetUnlockedAbilityCount() == 5 && Traced("UNLOCK") == unlocksBefore;
				Report("boss-arena-spawns-captain", dwelt && started && spawners == 4 && waited >= 1500 && waited <= 2600 && isIllust &&
					allModifiers && stateGood && lastWave && beatenKept,
					std::format("dwelt={} started={} spawners={} tutorialWaitedMs={} captain={} lastWave={} directorState={} beatenKeepsFive={}{}",
						dwelt, started, spawners, waited, isIllust, lastWave, stateGood, beatenKept, modifiers));

				// Until the fight is over the exit waits: no BossDead, no BeamOut.
				const auto bossDeadCondition = [this, &exit] {
					return exit && mLua.GetConditions().Evaluate(utils::hash_id("BossDead"), {}, exit->GetId()).passed;
				};
				const bool exitWaited = exit && !bossDeadCondition() && !mLua.GetRunningCasts().Any(exit->GetId()) &&
					!mGame.GetBoss().IsBossDead();

				if (captain) {
					captain->Kill();
				}
				RunEncounters(10000, boss, [boss] { return boss->IsDone(); });
				sol::protected_function isBossDead = mState["nGameDirector"]["IsBossDead"];
				const sol::protected_function_result dead = isBossDead();
				const bool luaSaysDead = dead.valid() && dead.get<bool>();
				const auto& after = encounters->GetDirectorState().Get();
				Report("boss-defeat-ends-the-fight", boss->IsDone() && after.bossComplete && !after.hordeSpawned && luaSaysDead &&
					Traced("BOSS defeated") == 1,
					std::format("done={} bossComplete={} hordeSpawned={} isBossDead={} hook={}", boss->IsDone(), after.bossComplete,
						after.hordeSpawned, luaSaysDead, Traced("BOSS defeated")));

				// The level's end. The arena's own exit stays shut (EXIT_CIRCLE off): no BeamOut, no circle.
				// RETURN TO SHIP (PlayerStatusUpdate 0x20) is the way out. Clicked while the deployed hero is
				// dead, it is kept (the client sends it once per level); a living hero swapped in then beams
				// out, and LevelComplete follows 1 s later: ObjectivesComplete, then ChainGame 0.
				const uint32_t captainId = captain ? captain->GetId() : 0;
				const bool bossStateDead = mGame.GetBoss().IsBossDead() && captainId != 0 && mGame.GetBoss().GetBossId() == captainId;
				const uint32_t deckBefore = player ? player->GetCurrentDeckIndex() : 0;
				Game::ObjectPtr dying, living;
				if (player) {
					const std::array<const char*, 2> nouns { "PC_SN_Tank.Noun", "PC_EL_Rogue.Noun" };
					for (uint32_t i = 0; i < nouns.size(); ++i) {
						Game::Character character;
						character.SetNoun(utils::hash_id(nouns[i]));
						character.SetMaxHealth(200.f);
						character.SetHealth(200.f);
						character.SetMaxMana(200.f);
						character.SetMana(200.f);
						player->SetCharacter(std::move(character), i);
						if (const auto squadHero = player->GetCharacterObject(i)) {
							squadHero->SetPosition(bossAt + glm::vec3(20.f, 2.f * i, 0.f));
							squadHero->SetInSquadReserve(i != 0);
						}
					}
					player->SwapCharacter(0);
					dying = player->GetCharacterObject(0);
					living = player->GetCharacterObject(1);
				}
				// The objectives check completed the level once before.
				const size_t completesBefore = Traced("LEVEL complete");
				mPackets->clear();
				bool kept = false;
				bool heldOpen = false;
				if (dying && living) {
					dying->Kill();
					mGame.BeamOut(player);
					kept = Traced("BEAMOUT refused player=0 bossDead=true over=false heroAlive=false pending=true") == 1;
					RunEncounters(300);
					heldOpen = !mGame.GetLevelEnd().IsOver() && Traced("BEAMOUT player=0") == 0;
					// The player picks the living hero (the swap the client sends).
					player->SwapCharacter(1);
					dying->SetInSquadReserve(true);
					living->SetInSquadReserve(false);
					RunEncounters(5000, nullptr, [this] { return mGame.GetLevelEnd().IsOver(); });
				}

				const bool exitShut = exit && !bossDeadCondition() && !mLua.GetRunningCasts().Any(exit->GetId()) &&
					Traced(std::format("EXIT object={} condition=", exit->GetId())) == 0;
				bool circle = false;
				for (const auto& object : mGame.GetObjectManager().GetActiveObjects()) {
					const auto& noun = object->GetNoun();
					circle = circle || (noun && noun->GetId() == utils::hash_id("BeamOutCircleEffect.Noun"));
				}
				const bool beamedOut = living && Traced(std::format("BEAMOUT player=0 object={} modifier=", living->GetId())) == 1 &&
					Traced("pending=1") == 1 && !living->IsVisible() && living->IsInSquadReserve() &&
					Traced(std::format("UNDEPLOY object={}", living->GetId())) > 0;
				const bool completed = mGame.GetLevelEnd().GetOutcome() == Game::LevelOutcome::Completed && Traced("LEVEL complete") == completesBefore + 1;
				const auto medalsAt = std::find(mPackets->begin(), mPackets->end(), "ObjectivesComplete");
				const auto voteAt = std::find(mPackets->begin(), mPackets->end(), "ChainGameMsgs");
				const bool inOrder = medalsAt != mPackets->end() && voteAt != mPackets->end() && medalsAt < voteAt;
				Report("boss-defeat-return-to-ship-completes-the-level",
					exit && exitWaited && bossStateDead && exitShut && !circle && kept && heldOpen && beamedOut && completed && inOrder,
					std::format("exit={} waited={} bossStateDead={} exitShut={} circle={} deadClickKept={} heldOpen={} livingHeroBeamedOut={} completed={} objectivesThenVote={}",
						exit ? exit->GetId() : 0, exitWaited, bossStateDead, exitShut, circle, kept, heldOpen, beamedOut, completed, inOrder));

				if (player) {
					for (uint32_t i = 0; i < 2; ++i) {
						if (const auto squadHero = player->GetCharacterObject(i)) {
							mGame.GetModifiers().EndAll(squadHero->GetId());
							squadHero->MarkForDeletion();
						}
						player->SetCharacter(Game::Character(), i);
					}
					player->SwapCharacter(deckBefore);
				}

				// Not every player past the level: the job unlocks the next ability 6 s in and waits 15 s in
				// all. After 1-1's zone the player has four (index 3); the fifth opens only the deployed
				// hero's own squad ability (0x9c2a60), which moves with a swap.
				if (player) {
					player->SetChainProgression(0);
					player->ResetAbilityUnlocks();
					player->UnlockNextAbility();
				}
				const int32_t countBefore = player ? player->GetUnlockedAbilityCount() : 0;
				const size_t activationsBefore = Traced("ACTIVATEHORDESPAWN");
				const uint64_t calledAt = utils::get_milliseconds();
				sol::protected_function main = mState["nTutorial_SoloSupportUnlock"]["main"];
				const sol::protected_function_result called = main(encounters->GetTriggerOf(bossMarker), hero->GetId());
				RunEncounters(17000, nullptr, [this, activationsBefore] { return Traced("ACTIVATEHORDESPAWN") > activationsBefore; });
				int64_t after15 = -1;
				int64_t unlockedAfter = -1;
				for (const auto& [at, line] : mEncounterTrace) {
					if (at >= calledAt && line.starts_with("ACTIVATEHORDESPAWN")) {
						after15 = static_cast<int64_t>(at - calledAt);
					}
					if (at >= calledAt && line.starts_with("UNLOCK player=0 count=4->5")) {
						unlockedAfter = static_cast<int64_t>(at - calledAt);
					}
				}
				Report("tutorial-job-activates-after-15-s", called.valid() && after15 >= 14500 && after15 <= 16000 && unlockedAfter >= 0,
					std::format("called={} waitedMs={} unlockedAtMs={}", called.valid(), after15, unlockedAfter));

				std::string squadDetails = "no player";
				bool squadGood = false;
				if (player) {
					const uint32_t deck = player->GetCurrentDeckIndex();
					const uint32_t other = (deck + 1) % 3;
					const auto open = [&player] {
						std::string slots;
						for (uint32_t index : { 3u, 4u, 6u, 7u, 8u }) {
							slots += player->IsAbilityUnlocked(index) ? '1' : '0';
						}
						return slots;
					};
					std::string expected = "11000";
					expected[2 + deck] = '1';
					const auto before = open();
					player->SwapCharacter(other);
					std::string expectedOther = "11000";
					expectedOther[2 + other] = '1';
					const auto swapped = open();
					player->SwapCharacter(deck);
					squadGood = countBefore == 4 && player->GetUnlockedAbilityCount() == 5 && unlockedAfter >= 5500 && unlockedAfter <= 7000 &&
						before == expected && swapped == expectedOther;
					squadDetails = std::format("count={}->{} unlockedAtMs={} deck={} open(3,4,6,7,8)={} afterSwapTo{}={}", countBefore,
						player->GetUnlockedAbilityCount(), unlockedAfter, deck, before, other, swapped);
				}
				Report("boss-start-unlocks-own-squad-ability", squadGood, squadDetails);

				chain.SetLevelInstance(levelBefore);
				if (player) {
					player->SetChainProgression(progressBefore);
					player->ResetAbilityUnlocks();
				}

				hero->SetPlayerIndex(0xFF);
				hero->MarkForDeletion();
				if (exit) {
					exit->MarkForDeletion();
				}
				for (const auto& [_, id] : encounters->GetDoors()) {
					if (const auto door = mGame.GetObjectManager().Get(id)) {
						door->MarkForDeletion();
					}
				}
				mGame.GetObjectManager().Update(0.05f);
			}

			// 1-1's tutorial unlock zone, TriggerZone.Noun-3: a plain triggerComponent, a 20 m sphere with a 2 s
			// dwell, first player in, once only. A player hero who stays in it starts nTutorial_RandomUnlock,
			// which on an unbeaten level waits 2 + 4 s and unlocks the next ability: 3 -> 4, which opens HUD
			// ability 2 (index 3). The count goes to the client as LabsPlayer field 21 in the next update.
			// Staying in fires nothing more. The job gives the trigger no answer, so 0xa15fb0 does not mark
			// it fired: walking out and back in fires it again, and it unlocks once more (4 -> 5, the
			// deployed hero's own squad ability). With ABILITY_UNLOCKS false the level starts with all nine,
			// and the job's unlock keeps them.
			void CheckUnlockZoneUnlocksAbilityTwo() {
				constexpr const char* markersetName = "zelems_1_design_spawners.Markerset";
				constexpr uint32_t zoneMarker = 164537526;
				const glm::vec3 zoneAt(648.42102f, -10.61770f, 14.52107f);
				constexpr const char* names[] = { "unlock-zone-unlocks-ability-two", "unlock-zone-fires-again-on-reentry",
					"ability-unlocks-off-keeps-all" };

				auto* encounters = mGame.GetEncounters();
				const auto player = mGame.GetPlayerByIndex(0);
				if (encounters && !encounters->GetZoneTriggerOf(zoneMarker)) {
					Game::Markerset markerset;
					if (markerset.Load("", markersetName)) {
						PrepareEncounters();
						encounters->AddMarkerset(markersetName, markerset);
					}
				}
				const uint32_t zone = encounters ? encounters->GetZoneTriggerOf(zoneMarker) : 0;
				const auto* spec = zone ? encounters->GetTriggers().Get(zone) : nullptr;
				auto hero = Spawn();
				if (!spec || !player || !hero) {
					for (const auto name : names) {
						Report(name, false, std::format("zone={} player={} hero={}", zone, player != nullptr, hero != nullptr));
					}
					if (hero) {
						hero->MarkForDeletion();
					}
					return;
				}
				PrepareEncounters();

				// An unbeaten 1-1.
				auto& chain = mGame.GetChainData();
				const uint32_t levelBefore = chain.GetLevelIndex();
				const uint32_t progressBefore = player->GetUser()->get_account().chainProgression;
				const uint32_t deck = player->GetCurrentDeckIndex();
				chain.SetLevelInstance(1);
				player->SetChainProgression(0);
				player->ResetAbilityUnlocks();
				const int32_t start = player->GetUnlockedAbilityCount();
				const bool lockedAtStart = player->IsAbilityUnlocked(2) && !player->IsAbilityUnlocked(3);

				// The count as each LabsPlayerUpdate carries it, and whether that update went reliably.
				const auto sentCounts = ObserveUnlockedCounts();
				const auto fires = [this] { return Traced("LEVELTRIGGER lua=nTutorial_RandomUnlock.main"); };
				// Sent, and every update that carried it went reliably: it is sent once per change.
				const auto sent = [&sentCounts](int32_t count) {
					return std::ranges::any_of(*sentCounts, [count](const auto& entry) { return entry.first == count; }) &&
						std::ranges::all_of(*sentCounts, [](const auto& entry) { return entry.second; });
				};

				hero->SetPlayerIndex(0);
				hero->SetPosition(zoneAt + glm::vec3(3.f, 0.f, 0.f));
				const size_t firesBefore = fires();
				RunEncounters(1500);
				const bool dwelt = fires() == firesBefore;
				RunEncounters(9000, nullptr, [&] { return player->GetUnlockedAbilityCount() != start; });
				RunEncounters(100);
				const int32_t afterZone = player->GetUnlockedAbilityCount();
				const bool opened = player->IsAbilityUnlocked(3) && !player->IsAbilityUnlocked(6 + deck);
				const bool traced = Traced("UNLOCK player=0 count=3->4") == 1;
				const bool sentFour = sent(4);
				RunEncounters(4000);
				const size_t firedInside = fires() - firesBefore;
				Report(names[0], spec->dwellSeconds == 2.f && spec->onceOnly && start == 3 && lockedAtStart && dwelt && afterZone == 4 &&
					opened && traced && sentFour && firedInside == 1 && player->GetUnlockedAbilityCount() == 4,
					std::format("dwell={} once={} start={} index3LockedAtStart={} dwelt={} afterZone={} index3Open={} traced={} sentField21={} firesWhileInside={}",
						spec->dwellSeconds, spec->onceOnly, start, lockedAtStart, dwelt, afterZone, opened, traced, sentFour, firedInside));

				// Out of it (40 m off, past its 20 m) and back in.
				hero->SetPosition(zoneAt + glm::vec3(40.f, 0.f, 0.f));
				RunEncounters(300);
				hero->SetPosition(zoneAt + glm::vec3(3.f, 0.f, 0.f));
				RunEncounters(9000, nullptr, [&] { return player->GetUnlockedAbilityCount() != 4; });
				RunEncounters(100);
				const size_t firedAgain = fires() - firesBefore;
				const bool squadOpen = player->IsAbilityUnlocked(6 + deck) && !player->IsAbilityUnlocked(6 + (deck + 1) % 3);
				Report(names[1], firedAgain == 2 && player->GetUnlockedAbilityCount() == 5 && squadOpen && sent(5) &&
					!encounters->GetTriggers().HasFired(zone),
					std::format("fires={} count={} ownSquadOpen={} sentField21={} markedFired={}", firedAgain, player->GetUnlockedAbilityCount(),
						squadOpen, sent(5), encounters->GetTriggers().HasFired(zone)));

				// With the level's encounters off no zone exists, so everything from the start too.
				const std::string encountersKey = Game::Config::Get(Game::CONFIG_DIRECTOR_ENCOUNTERS);
				Game::Config::Set(Game::CONFIG_DIRECTOR_ENCOUNTERS, "false");
				player->ResetAbilityUnlocks();
				const int32_t noEncountersStart = player->GetUnlockedAbilityCount();
				Game::Config::Set(Game::CONFIG_DIRECTOR_ENCOUNTERS, encountersKey);

				// Off: everything from the start, and the job's unlock keeps it so.
				const std::string unlocksKey = Game::Config::Get(Game::CONFIG_ABILITY_UNLOCKS);
				Game::Config::Set(Game::CONFIG_ABILITY_UNLOCKS, "false");
				player->ResetAbilityUnlocks();
				const int32_t offStart = player->GetUnlockedAbilityCount();
				const size_t unlocksBefore = Traced("UNLOCK player=0 count=9->9");
				hero->SetPosition(zoneAt + glm::vec3(40.f, 0.f, 0.f));
				RunEncounters(300);
				hero->SetPosition(zoneAt + glm::vec3(3.f, 0.f, 0.f));
				RunEncounters(9000, nullptr, [&] { return Traced("UNLOCK player=0 count=9->9") > unlocksBefore; });
				Game::Config::Set(Game::CONFIG_ABILITY_UNLOCKS, unlocksKey);
				bool allOpen = true;
				for (uint32_t index : { 0u, 1u, 2u, 3u, 4u, 6u, 7u, 8u }) {
					allOpen = allOpen && player->IsAbilityUnlocked(index);
				}
				Report(names[2], noEncountersStart == 9 && offStart == 9 && Traced("UNLOCK player=0 count=9->9") == unlocksBefore + 1 &&
					player->GetUnlockedAbilityCount() == 9 && allOpen,
					std::format("noEncountersStart={} start={} unlockRan={} count={} allOpen={}", noEncountersStart, offStart,
						Traced("UNLOCK player=0 count=9->9") - unlocksBefore, player->GetUnlockedAbilityCount(), allOpen));

				mGame.ObservePacketReliability(nullptr);
				chain.SetLevelInstance(levelBefore);
				player->SetChainProgression(progressBefore);
				player->ResetAbilityUnlocks();
				hero->SetPlayerIndex(0xFF);
				hero->MarkForDeletion();
				mGame.GetObjectManager().Update(0.05f);
			}

			// Each unlocked count a LabsPlayerUpdate carries (its player reflection's field 21: one byte per
			// field number, the value, 0xFF at the end), and whether that update went reliably.
			std::shared_ptr<std::vector<std::pair<int32_t, bool>>> ObserveUnlockedCounts() {
				auto sentCounts = std::make_shared<std::vector<std::pair<int32_t, bool>>>();
				mGame.ObservePacketReliability([sentCounts](uint8_t id, const std::vector<uint8_t>& bytes, bool reliable) {
					if (id != static_cast<uint8_t>(RakNet::PacketID::LabsPlayerUpdate) || bytes.size() < 9 || bytes[0] != 0) {
						return;
					}
					for (size_t at = 3; at + 5 < bytes.size(); ++at) {
						const uint8_t next = bytes[at + 5];
						if (bytes[at] == 21 && (next == 0xFF || next == 22 || next == 23)) {
							sentCounts->emplace_back(Field<int32_t>(bytes, at + 1), reliable);
							return;
						}
					}
				});
				return sentCounts;
			}

			// 1-2's (zelems_3) unlock zone, BossSpawnScriptClient.Noun-1, partway through and not at the boss: a
			// plain triggerComponent, a 20 m sphere with no dwell, first player in, once only. Its
			// nTutorial_SupportUnlock waits 2 + 4 s on an unbeaten level and unlocks the next ability: 5 -> 9,
			// every squad ability. Before it only the deployed hero's own squad ability is open (the count of
			// 5). A player who has beaten 1-2 starts at 9, and the job unlocks nothing.
			void CheckSupportZoneUnlocksSquadAbilities() {
				constexpr const char* name = "support-zone-unlocks-squad-abilities";
				constexpr const char* markersetName = "zelems_3_design.Markerset";
				constexpr uint32_t zoneMarker = 2750774706;
				const glm::vec3 zoneAt(687.50525f, -1602.73035f, 0.03319f);

				// Only the level's two trigger zones (this one and the client's blink), not its boss and hordes.
				auto* encounters = mGame.GetEncounters();
				if (encounters && !encounters->GetZoneTriggerOf(zoneMarker)) {
					const std::string path = utils::find_path_ignoring_case(std::string("data/serverdata/markerset/") + markersetName + ".xml").string();
					pugi::xml_document document;
					if (!path.empty() && document.load_file(path.c_str())) {
						auto markers = document.child("markerset").child("markers");
						for (auto entry = markers.first_child(); entry;) {
							const auto next = entry.next_sibling();
							if (std::string_view(entry.child_value("nounDef")) != "TriggerZone.Noun") {
								markers.remove_child(entry);
							}
							entry = next;
						}
						Game::Markerset markerset;
						markerset.Read(document.child("markerset"));
						PrepareEncounters();
						encounters->AddMarkerset(markersetName, markerset);
					}
				}
				const uint32_t zone = encounters ? encounters->GetZoneTriggerOf(zoneMarker) : 0;
				const auto* spec = zone ? encounters->GetTriggers().Get(zone) : nullptr;
				const auto player = mGame.GetPlayerByIndex(0);
				auto hero = Spawn();
				if (!spec || !player || !hero) {
					Report(name, false, std::format("zone={} player={} hero={}", zone, player != nullptr, hero != nullptr));
					if (hero) {
						hero->MarkForDeletion();
					}
					return;
				}
				PrepareEncounters();

				// An unbeaten 1-2, as this account's (chain progression 0).
				auto& chain = mGame.GetChainData();
				const uint32_t levelBefore = chain.GetLevelIndex();
				const uint32_t progressBefore = player->GetUser()->get_account().chainProgression;
				const uint32_t deck = player->GetCurrentDeckIndex();
				chain.SetLevelInstance(2);
				player->SetChainProgression(0);
				player->ResetAbilityUnlocks();
				const int32_t start = player->GetUnlockedAbilityCount();
				const bool ownOnly = player->IsAbilityUnlocked(4) && player->IsAbilityUnlocked(6 + deck) &&
					!player->IsAbilityUnlocked(6 + (deck + 1) % 3) && !player->IsAbilityUnlocked(6 + (deck + 2) % 3);

				const auto sentCounts = ObserveUnlockedCounts();
				constexpr const char* fireLine = "LEVELTRIGGER lua=nTutorial_SupportUnlock.main";
				constexpr const char* unlockLine = "UNLOCK player=0 count=5->9";
				const size_t firesBefore = Traced(fireLine);
				const size_t unlocksBefore = Traced(unlockLine);
				hero->SetPlayerIndex(0);
				hero->SetPosition(zoneAt + glm::vec3(3.f, 0.f, 0.f));
				RunEncounters(9000, nullptr, [&] { return player->GetUnlockedAbilityCount() != start; });
				RunEncounters(100);
				const bool fired = Traced(fireLine) == firesBefore + 1;
				const bool unlocked = Traced(unlockLine) == unlocksBefore + 1;
				const auto firedAt = TracedAt(fireLine);
				const auto unlockedAt = TracedAt(unlockLine);
				const int64_t waitedMs = firedAt && unlockedAt ? static_cast<int64_t>(*unlockedAt - *firedAt) : -1;
				bool allOpen = true;
				for (uint32_t index : { 0u, 1u, 2u, 3u, 4u, 6u, 7u, 8u }) {
					allOpen = allOpen && player->IsAbilityUnlocked(index);
				}
				const bool sentNine = std::ranges::any_of(*sentCounts, [](const auto& entry) { return entry.first == 9; }) &&
					std::ranges::all_of(*sentCounts, [](const auto& entry) { return entry.second; });

				// Beaten: 9 from the start, and walking out and back in runs the job, which unlocks nothing.
				player->SetChainProgression(2);
				player->ResetAbilityUnlocks();
				const int32_t beatenStart = player->GetUnlockedAbilityCount();
				// The 1-1 check's ABILITY_UNLOCKS-off case already traced one 9 -> 9.
				const size_t nineBefore = Traced("UNLOCK player=0 count=9->9");
				hero->SetPosition(zoneAt + glm::vec3(40.f, 0.f, 0.f));
				RunEncounters(300);
				hero->SetPosition(zoneAt + glm::vec3(3.f, 0.f, 0.f));
				RunEncounters(7000);
				const bool beatenRan = Traced(fireLine) == firesBefore + 2;
				const bool beatenQuiet = Traced("UNLOCK player=0 count=9->9") == nineBefore && player->GetUnlockedAbilityCount() == 9;

				Report(name, spec->dwellSeconds == 0.f && spec->onceOnly && start == 5 && ownOnly && fired && unlocked &&
					waitedMs >= 5500 && waitedMs <= 7000 && player->IsAbilityUnlocked(8) && beatenStart == 9 && beatenRan && beatenQuiet &&
					allOpen && sentNine,
					std::format("dwell={} once={} start={} ownSquadOnly={} fired={} unlocked={} waitedMs={} allOpen={} sentField21={} "
						"beatenStart={} beatenRan={} beatenQuiet={}", spec->dwellSeconds, spec->onceOnly, start, ownOnly, fired, unlocked,
						waitedMs, allOpen, sentNine, beatenStart, beatenRan, beatenQuiet));

				mGame.ObservePacketReliability(nullptr);
				chain.SetLevelInstance(levelBefore);
				player->SetChainProgression(progressBefore);
				player->ResetAbilityUnlocks();
				hero->SetPlayerIndex(0xFF);
				hero->MarkForDeletion();
				mGame.GetObjectManager().Update(0.05f);
			}

			// Not a pass or a fail: this finds which scripts need engine functions we do not have yet.
			// sol2 gives two lambdas of one signature in one function one metatable, so one destructor
			// runs on both. ScriptGaps.Record held two shared_ptrs and ScriptTrace holds `this`: closing a
			// game's Lua read past ScriptTrace's block and freed garbage (the --check-scripts exit crash,
			// and a heap corruption at every game's end). A binding that shares one must hold only `this`
			// (15 bytes with sol2's slack) or be listed here: these hold `this` and the helper lambdas
			// idOf, aiOf and objectOf, which hold only `this` or nothing, so their destructors do nothing.
			// A listed binding whose size changes, or any other one, is reported.
			void CheckBindingsKeepTheirOwnDestructor() {
				static const std::map<std::string, size_t> harmless {
					{ "nGameObject.AddAggroForObject", 31 }, { "nGameObject.GetAggroForObject", 31 },
					{ "nGameObject.AlertObject", 31 }, { "nGameObject.SetAggroDelegate", 31 },
					{ "nGameObject.SetGraphicsState", 31 }, { "nGameObject.IgnoreFirstAggro", 23 },
					{ "nGameObject.OverrideFirstAggro", 23 }, { "nGameObject.GetAggroDelegate", 23 },
					{ "nGameObject.IsStimulusActive", 23 }, { "nGameObject.FullHealObject", 23 },
					{ "nGameObject.MakeElite", 23 }, { "nGameObject.UndeployPlayerObject", 23 },
					{ "nGameObject.DropStuffForObject", 23 },
				};
				constexpr size_t thisOnly = sizeof(void*) + alignof(void*) - 1;

				std::string details;
				for (const auto& group : Game::SharedBindingDestructors(mLua.GetState())) {
					const bool safe = std::all_of(group.begin(), group.end(), [](const Game::BindingState& binding) {
						const auto it = harmless.find(binding.name);
						return binding.size == thisOnly || (it != harmless.end() && it->second == binding.size);
					});
					if (!safe) {
						details += "[" + Game::DescribeBindings(group) + "] ";
					}
				}
				Report("script-bindings-keep-their-own-destructor", details.empty(), details.empty() ? "none" : details);
			}

			// The helper Lua only compiles the abilities. It ran global.lua, whose require cannot find
			// GlobalDefinitions.lua there: a "not found" error at every start.
			void CheckHelperLuaRunsNoGameScript() {
				std::ostringstream output;
				auto* console = std::cout.rdbuf(output.rdbuf());
				auto* errors = std::cerr.rdbuf(output.rdbuf());
				size_t compiled = 0;
				{
					Game::GlobalLua helper;
					helper.Initialize();
					compiled = helper.GetLoadedAbilities().size();
				}
				std::cout.rdbuf(console);
				std::cerr.rdbuf(errors);

				const auto text = output.str();
				const bool quiet = text.find("not found") == std::string::npos;
				const auto expected = Game::GlobalLua::Instance().GetLoadedAbilities().size();
				Report("helper-lua-runs-no-game-script", quiet && compiled > 0 && compiled == expected,
					std::format("quiet={} compiled={} expected={}", quiet, compiled, expected));
			}

			// A marker's rotation is rotDegrees, as the client names the field (0xf84ae0). Create(marker)
			// gave it to glm as radians, so every obelisk and teleporter faced the wrong way.
			void CheckMarkerObjectsFaceTheirDegrees() {
				pugi::xml_document document;
				document.load_string(
					"<entry><markerName>prefab_health_obelisk.Noun-1</markerName><nounDef>prefab_health_obelisk.Noun</nounDef>"
					"<pos><x>0</x><y>0</y><z>0</z></pos><rotDegrees><x>0</x><y>0</y><z>90</z></rotDegrees><scale>1</scale></entry>");
				auto marker = std::make_shared<Game::Marker>();
				marker->Read(document.child("entry"));
				const auto object = mGame.GetObjectManager().Create(marker);
				if (!object) {
					Report("marker-objects-face-their-degrees", false, "no object");
					return;
				}
				// 90 degrees about z turns +y to -x.
				const auto turned = object->GetOrientation() * glm::vec3(0.f, 1.f, 0.f);
				Report("marker-objects-face-their-degrees", std::abs(turned.x + 1.f) < 0.001f && std::abs(turned.y) < 0.001f,
					std::format("turned=({:.3f},{:.3f},{:.3f})", turned.x, turned.y, turned.z));
				object->MarkForDeletion();
				mGame.GetObjectManager().Update(0.05f);
			}

			// The trace had ANIM lines for heroes only, so a mob's animations could not be followed.
			void CheckNpcAnimationIsTraced() {
				const auto npc = Spawn();
				if (!npc) {
					Report("npc-animation-is-traced", false, "no agent");
					return;
				}
				auto lines = std::make_shared<std::vector<std::string>>();
				const auto tag = std::format("ANIM object={} ", npc->GetId());
				mLua.SetTraceObserver([lines, tag](const std::string& line) {
					if (line.starts_with(tag)) {
						lines->push_back(line);
					}
				});
				const auto beamIn = utils::hash_id("gen_aggro_sp_beam_in");
				mGame.SendAnimationState(npc, beamIn);
				mGame.SendAnimationState(npc, beamIn);
				mGame.SendAnimationState(npc, utils::hash_id("gen_idle"));
				mLua.SetTraceObserver({});

				const bool named = !lines->empty() && lines->front().find(" noun=ZelemBasicHybrid.Noun ") != std::string::npos;
				const bool counted = lines->size() == 2 && lines->back().ends_with(" repeats=1");
				std::string seen;
				for (const auto& line : *lines) {
					seen += " [" + line + "]";
				}
				Report("npc-animation-is-traced", named && counted, std::format("lines={}{}", lines->size(), seen));
				npc->MarkForDeletion();
				mGame.GetObjectManager().Update(0.05f);
			}

			// The PC_EL_Tank's Plasma Sentinel (PlasmaSentinelActive, its third ability): each of the first two
			// hits while it is up plays the rocks effect and requests a PlasmaSentinelPetModifier (0x95dcd059),
			// and the second takes the shield effect off. Its HandleEvent makes its private table on the first
			// hit (GetPrivateTable nil, 0x9ff350); in 1-1 it threw on every hit and summoned nothing.
			void CheckPlasmaSentinelSpawnsPets() {
				constexpr uint32_t petModifier = 0x95dcd059;
				const auto shield = utils::hash_id("el_plasmasentinel_active_pet_shield.ServerEventDef");
				const auto rocks = utils::hash_id("plasmasentinel_got_hit_rocks.ServerEventDef");
				const auto ability = mLua.GetAbility(utils::hash_id("PlasmaSentinelActive"));
				auto hero = mGame.GetObjectManager().Create(utils::hash_id("PC_EL_Tank.Noun"));
				auto enemy = Spawn();
				if (!ability || !hero || !enemy) {
					Report("plasma-sentinel-active-spawns-pets", false, std::format("ability={} hero={}", ability != nullptr, hero != nullptr));
					return;
				}
				// Away from the other checks' creatures.
				const glm::vec3 base(-600.f, 600.f, 0.f);
				hero->SetPosition(base);
				hero->SetTeam(1);
				hero->SetAttributeValue(Game::AttributeType::MaxHealth, mobHealth);
				hero->SetHealth(mobHealth);
				enemy->SetTeam(2);
				enemy->SetPosition(base + glm::vec3(30.f, 0.f, 0.f));
				Wait(60);

				const auto heroId = hero->GetId();
				const auto& casts = mLua.GetRunningCasts();
				bool runningAfter = false;
				const auto lines = TraceWith({ std::format("MODIFIER started guid={} ", petModifier), "SERVEREVENT asset=", "ERROR" }, [&] {
					ability->FindNumberedTick();
					ability->Tick(hero, nullptr, base, 1);
					Wait(100);
					for (int hit = 0; hit < 3; ++hit) {
						Game::DamageReport report;
						report.victim = heroId;
						report.attacker = enemy->GetId();
						report.amount = 10.f;
						mGame.ReportDamage(report);
						Wait(50);
					}
					runningAfter = casts.Any(heroId);
				});
				const auto heroTag = std::format(" object={} ", heroId);
				size_t pets = 0;
				size_t rocksSent = 0;
				size_t errors = 0;
				std::string shieldIndex;
				bool shieldOff = false;
				for (const auto& line : lines) {
					pets += line.starts_with(std::format("MODIFIER started guid={} ", petModifier)) && line.find(std::format(" agent={} ", heroId)) != std::string::npos ? 1 : 0;
					errors += line.starts_with("ERROR") ? 1 : 0;
					if (line.find(heroTag) == std::string::npos) {
						continue;
					}
					if (line.starts_with(std::format("SERVEREVENT asset={} ", rocks))) {
						++rocksSent;
					} else if (line.starts_with(std::format("SERVEREVENT asset={} ", shield))) {
						shieldIndex = TraceField(line, " index=");
					} else if (!shieldIndex.empty() && line.starts_with("SERVEREVENT asset=0 ") && TraceField(line, " index=") == shieldIndex &&
						line.find(" remove=1") != std::string::npos) {
						shieldOff = true;
					}
				}
				// The shield comes off at the second hit, before the cast's 10 s are up.
				Report("plasma-sentinel-active-spawns-pets", pets == 2 && rocksSent == 2 && shieldOff && runningAfter && errors == 0,
					std::format("pets={} rocks={} shieldIndex={} shieldOff={} runningAfter={} errors={}", pets, rocksSent, shieldIndex,
						shieldOff, runningAfter, errors));
				hero->MarkForDeletion();
				enemy->MarkForDeletion();
				Wait(60);
			}

			// A tick can make objects: a kill from a passive's tick drops orbs. The update looped over the
			// active set itself, and an insert that rehashed it mid-loop skipped some objects' ticks and
			// ran others twice. Every object that was there ticks once; the new ones wait for the next.
			void CheckObjectsMadeInATickWaitTheirTurn() {
				constexpr int tickers = 40;
				constexpr int made = 400;
				auto& manager = mGame.GetObjectManager();
				sol::table counts = mState.create_table();
				sol::table madeIds = mState.create_table();
				sol::protected_function countTicks = mState["ModifierCheckCountTicks"];
				sol::protected_function spawnOnTick = mState["ModifierCheckSpawnOnTick"];

				std::vector<Game::ObjectPtr> objects;
				for (int i = 0; i < tickers; ++i) {
					auto object = manager.Create(utils::hash_id("HealthOrb.Noun"));
					if (!object) {
						break;
					}
					sol::protected_function tick = countTicks(counts, object->GetId());
					if (i == tickers / 2) {
						tick = spawnOnTick(utils::hash_id("HealthOrb.Noun"), made, madeIds);
					}
					object->SetTickOverride(tick);
					objects.push_back(std::move(object));
				}
				if (objects.size() != tickers) {
					Report("objects-made-in-a-tick-wait-their-turn", false, std::format("made {} of {} tickers", objects.size(), tickers));
					for (const auto& object : objects) {
						object->MarkForDeletion();
					}
					manager.Update(0.05f);
					return;
				}

				manager.Update(0.05f);
				int once = 0, wrong = 0;
				for (int i = 0; i < tickers; ++i) {
					if (i == tickers / 2) {
						continue;
					}
					const int ticks = counts.get_or(objects[i]->GetId(), 0);
					(ticks == 1 ? once : wrong) += 1;
				}
				const auto madeCount = madeIds.size();

				for (const auto& object : objects) {
					object->MarkForDeletion();
				}
				for (size_t i = 1; i <= madeCount; ++i) {
					if (const auto object = manager.Get(madeIds.get_or<uint32_t>(i, 0))) {
						object->MarkForDeletion();
					}
				}
				manager.Update(0.05f);

				Report("objects-made-in-a-tick-wait-their-turn", wrong == 0 && once == tickers - 1 && madeCount == made,
					std::format("once={} wrong={} made={}", once, wrong, madeCount));
			}

			// The manager owns its rooms. A room's destructor removed its id from the manager, so a room
			// dropped after a new one took its id removed the new one, and at the manager's teardown the
			// last room's category erased from a map already gone (the Ctrl-C crash).
			void CheckDroppedRoomKeepsItsSuccessor() {
				auto rooms = std::make_unique<SporeNet::RoomManager>();
				auto old = rooms->GetRoom(1);
				rooms->RemoveRoom(1);
				const auto fresh = rooms->CreateRoom(1);
				old.reset();
				const bool kept = fresh && rooms->GetRoom(1) == fresh;
				Report("dropped-room-keeps-its-successor", kept, std::format("kept={}", kept));
				// Without the fix the teardown below may crash, so the verdict is written first.
				mReport.flush();
				rooms.reset();
			}

			void RunEveryScript() {
				sol::protected_function all = mState["ModifierCheckAll"];
				sol::table guids = all();

				size_t started = 0;
				std::vector<uint32_t> refused;
				std::vector<std::string> failures;

				for (const auto& [_, value] : guids) {
					const auto guid = value.as<uint32_t>();

					auto agent = Spawn();
					auto caster = Spawn();
					if (!agent || !caster) {
						continue;
					}

					// Errors from scripts go to the console.
					std::ostringstream output;
					auto* console = std::cout.rdbuf(output.rdbuf());

					const auto id = Request(agent, caster, guid);
					// A Tick starts on the update after Activate (as in the client); run it to its
					// first wait so its missing functions are reported too.
					mGame.GetLua().Update();
					for (uint32_t running : Manager().GetAll(agent->GetId())) {
						mGame.GetModifiers().MarkForDelete(running);
					}
					mGame.GetModifiers().Update();

					std::cout.rdbuf(console);

					const auto text = output.str();
					if (!text.empty()) {
						failures.push_back(std::to_string(guid) + " " + text.substr(0, text.find_first_of("\r\n", text.find('\n') + 1)));
					} else if (id != 0) {
						++started;
					} else {
						refused.push_back(guid);
					}

					auto& objects = mGame.GetObjectManager();
					agent->MarkForDeletion();
					caster->MarkForDeletion();
					objects.Update(0.05f);
				}

				mReport << "SCRIPTS started=" << started << " refused=" << refused.size() << " failed=" << failures.size() << "\n";
				for (uint32_t guid : refused) {
					mReport << "REFUSED " << guid << "\n";
				}
				for (const auto& failure : failures) {
					std::string line = failure;
					std::replace(line.begin(), line.end(), '\n', ' ');
					mReport << "FAILED " << line << "\n";
				}
			}

		private:
			Game::Instance& mGame;
			Game::Lua& mLua;
			std::ostream& mReport;
			sol::state_view mState;
			std::shared_ptr<std::vector<std::string>> mPackets;

			// The encounter checks' director and what LevelEncounters traced, with when.
			Game::DirectorPool mEncounterPool;
			Game::DefaultDirectorRandom mEncounterRandom { 1234 };
			std::vector<std::pair<uint64_t, std::string>> mEncounterTrace;
			bool mEncountersReady = false;
	};
}

// Game
namespace Game {
	void ModifierCheck::Run(Instance& game, Lua& lua, const std::filesystem::path& reportPath) {
		std::ofstream report(reportPath);
		lua.LoadBuffer(helpers);

		Checker checker(game, lua, report);
		checker.RunAll();
	}
}
