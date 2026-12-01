
// Include
#include "captainaffixes.h"
#include "conditionregistry.h"
#include "config.h"
#include "difficultytuning.h"
#include "magicnumbers.h"
#include "instance.h"
#include "levelencounters.h"
#include "lootdata.h"
#include "lua.h"
#include "modifiersystem.h"
#include "npcscaling.h"
#include "object.h"
#include "objectmanager.h"
#include "scriptgaps.h"
#include "scriptsource.h"
#include "scripttriggervolumes.h"

#include "utils/casepath.h"
#include "utils/functions.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <fstream>
#include <memory>

// The game's scripts refer to objects by id and expect the original client's Lua API.
// This file adapts those calls to the functions this server already has. It should only
// translate: real behaviour belongs in C++.
namespace {
	constexpr const char* setupApi = R"lua(
		setmetatable(nAbility, { __index = Ability })
		setmetatable(nLocomotion, { __index = Locomotion })

		nProjectileFlags = { kHoming = 1 }

		-- Approximate: objects move every 50 milliseconds, give or take a little
		nTimeManager = {}
		function nTimeManager.GetSimTimeDt()
			return 0.05
		end

		-- Scripts ask for a modifier by id. They add its functions after registering it, so these
		-- stay in the table until a modifier runs.
		nModifier = nModifier or {}
		nModifier.registered = {}
		function nModifier.RegisterModifier(name, modifier)
			nModifier.registered[nUtil.SPID(name)] = modifier
		end
		function nModifier.PreloadAsset(name)
			return nUtil.GetAsset(name)
		end

		-- Scripts require files as "Folder!Name.lua"
		table.insert(package.loaders, 2, function(name)
			local folder, file = name:match("^([^!]+)!(.+)%.lua$")
			if not file then
				folder, file = "Lua", name
			end
			local directory = folder
			if folder == "Lua" or folder:match("^0x") then
				directory = "lua"
			end
			-- Many files only exist under the hash of their name, and some sit in lua/ instead of the
			-- folder they are asked by (Objectives!objective_LootCrystals.lua).
			-- FindGameFile matches names without regard to case, as Windows does.
			local path
			for _, candidate in ipairs({ directory .. "/" .. file, directory .. "/" .. HashedScriptName(file),
				"lua/" .. file, "lua/" .. HashedScriptName(file) }) do
				path = FindGameFile("data/serverdata/" .. candidate .. ".lua")
				if path then
					break
				end
			end
			local source = path and ReadGameScript(path)
			if not source then
				-- The game asks for nine files it never shipped (and one misspelt folder, "Modifers!"),
				-- yet those scripts work in it, so a missing one loads as nothing instead of failing.
				if name:match("^[^!]+!.+%.lua$") then
					if ScriptGaps then
						ScriptGaps.Record("require." .. name)
					end
					return function() end
				end
				return nil
			end
			return loadstring(source, "@" .. path)
		end)
	)lua";

	// A missing name reads as nil, and the script only fails later, somewhere else. Watching
	// every engine table and the globals names the real gap. Values do not change.
	constexpr const char* watchApi = R"lua(
		local function watch(label, target)
			local meta = getmetatable(target)
			if meta == nil then
				meta = {}
				setmetatable(target, meta)
			elseif type(meta) ~= "table" then
				return
			end

			local fallback = meta.__index
			meta.__index = function(self, key)
				local value
				if type(fallback) == "function" then
					value = fallback(self, key)
				elseif fallback ~= nil then
					value = fallback[key]
				end
				if value == nil then
					ScriptGaps.Record(label .. "." .. tostring(key))
				end
				return value
			end
		end

		for name, value in pairs(_G) do
			if type(value) == "table" and name:match("^n%u") then
				watch(name, value)
			end
		end
		watch("global", _G)
	)lua";

	// Each running ability is a coroutine, so its context follows it across waits.
	constexpr const char* castApi = R"lua(
		local running = coroutine.running
		local casts = setmetatable({}, { __mode = "k" })
		local sequenceSteps = {}
		local nextInstanceId = 0

		-- The main thread is no coroutine, so running gives nil there.
		local function currentThread()
			return running() or casts
		end

		local function currentCast()
			return casts[currentThread()]
		end

		-- A thread started by an ability belongs to the same cast. One started by a
		-- modifier also ends with it (modifier_cryosboss_passive's spawner waits forever).
		-- INFERRED: the child shares its parent's private table and thread values (nThreadData's
		-- dataOwner is the cast), where the client gives each private thread an environment of its own
		-- (0x8ef2c0).
		function nThread.CreateThreadForObject(id, callback, ...)
			local cast = currentCast()
			nThread.Create(id, function(...)
				casts[running()] = cast
				if cast and cast.modifierId then
					ModifierEngine.AdoptThread(cast.modifierId)
				end
				return callback(...)
			end, ...)
		end

		-- Scripts index their rank tables from 1 (energyDefensePercent[rank]), and a squad ability
		-- comes with rank 0, so anything below 1 is rank 1.
		function ScriptRankOf(rank)
			rank = tonumber(rank)
			return (rank and rank >= 1) and rank or 1
		end

		-- request: a player's request this cast answers (Instance::UseAbility), or nil. Its step is the one
		-- the client predicted and its sync gates the hero's animation (game/heroaction.h).
		function nAbility.BeginCast(ability, object, target, cursorPosition, rank, request)
			nextInstanceId = nextInstanceId + 1
			local id = object:GetId()
			-- Where the caster stands decides where shots start. Never lets the trace break a cast.
			local ok, at = pcall(function()
				local p = object:GetPosition()
				local targetId = target and target:GetId() or 0
				local c = cursorPosition or p
				return string.format(" at=%.1f,%.1f,%.1f cursor=%.1f,%.1f,%.1f target=%d", p.x, p.y, p.z, c.x, c.y, c.z, targetId)
			end)
			-- id= is the cast's instance number, which EVENT lines name as cast=.
			ScriptTrace("CAST ability=" .. tostring(ability.id) .. " object=" .. tostring(id) .. " id=" .. nextInstanceId .. (ok and at or ""))
			-- Each ability walks its own animation sequence: one object's abilities have sequences
			-- of different lengths, so a shared step would run past a shorter one.
			local steps = ability.animationSequence and #ability.animationSequence or 0
			local objectSteps = sequenceSteps[id] or {}
			sequenceSteps[id] = objectSteps
			local step = 0
			if request and request.step then
				-- The client predicted this one (0x4d5a90 plays GetWarmupData_New at the userData it sent).
				step = request.step
			elseif steps > 0 then
				step = (objectSteps[ability] or 0) % steps
				objectSteps[ability] = (step + 1) % steps
			end
			casts[running()] = {
				ability = ability,
				object = object,
				target = target,
				cursorPosition = cursorPosition,
				rank = ScriptRankOf(rank),
				sequenceIndex = step,
				instanceId = nextInstanceId,
				-- The caster's id, kept for the trace: the object can be gone by the time it is read.
				objectId = id,
				startTime = nGameSimulator.GetGameTime(),
				-- The request's sync byte (native instance+0x138): the gate of its animation, and the
				-- release sent when the cast lets go of the hero (Lua::ReturnThreadToPool, ReleaseAgent).
				requestSync = request and request.sync or nil,
				requestObject = request and id or nil
			}
		end

		-- Seconds since the running cast or modifier began. Its threads share it, so a
		-- handler can set a deadline that the modifier's own loop then checks.
		function nThread.GetDurationElapsed()
			local cast = currentCast()
			if cast and cast.startTime then
				return nGameSimulator.GetGameTime() - cast.startTime
			end
			return 0
		end

		-- The server starts a cast through ability.castTick, which sets up the cast
		-- and then runs the script's tick. It is kept apart from ability.tick because
		-- scripts call self:tick() themselves: many numbered ticks are just
		-- "return self:tick()", handing over to their template's tick, and would
		-- call themselves forever if ability.tick were replaced by the wrapper.
		local function castingTick(tick)
			return function(self, object, target, cursorPosition, rank, request)
				if object then
					nAbility.BeginCast(self, object, target, cursorPosition, rank, request)
					WatchCastEnd(currentCast(), object:GetId())
					-- The cast's Activate step runs first, in the same cast: scripts keep what their
					-- tick needs there (soulravager_active counts its shots). As modifiers do, a
					-- numbered one wins over the named one, and hasActivate = false turns it off.
					local activate = self.hasActivate ~= false and (self[nAbilityFns.Activate] or self.activate)
					if activate then
						activate(self)
					end
				end
				return tick(self)
			end
		end

		nAbility.scripts = {}
		local registerAbility = nAbility.RegisterAbility
		function nAbility.RegisterAbility(name, ability)
			nAbility.scripts[name] = ability
			-- The client's RegisterAbility and RegisterModifier are one function (0xa67d70) with one
			-- registry, and 8 modifiers register as abilities (modifier_arborealmight).
			nModifier.registered[nUtil.SPID(name)] = ability
			local tick = ability.tick
			if tick then
				ability.castTick = castingTick(tick)
			end
			registerAbility(name, ability)
		end

		-- Runs however a cast ended, so what it started comes off even if its script failed
		function nAbility.EndCast(context)
			CastContext.Set(context)
			local ability = context.ability
			local deactivate = ability[nAbilityFns.Deactivate] or ability.deactivate
			if deactivate then
				deactivate(ability)
			end
			nAbility.EndCastChanges(context)
		end

		-- The attribute changes a cast made come off when it ends, as a modifier's do (0x9e11f0 -> 0x9ddd40):
		-- the pet spawns add Immobilized in Activate and leave Deactivate empty. The client holds them
		-- outside the script, so they come off even when Deactivate fails (the server calls this then).
		function nAbility.EndCastChanges(context)
			for _, change in ipairs(context.attributeChanges or {}) do
				ModifierEngine.RemoveAttributeChange(change.id, change.handle, 0)
			end
			context.attributeChanges = nil
		end

		-- Some scripts set tick by its nAbilityFns number, after they register
		function nAbility.NumberedTick(ability)
			local tick = ability[nAbilityFns.Tick]
			if tick then
				ability.castTick = castingTick(tick)
				return ability.castTick
			end
		end

		function nAbility.GetAgentID()
			return currentCast().object:GetId()
		end

		-- A modifier's caster is whoever started it, not the object it sits on
		function nAbility.GetCaster()
			local cast = currentCast()
			return cast and (cast.initiator or cast.object) or nil
		end

		CastContext = {
			Get = currentCast,
			Set = function(context)
				casts[currentThread()] = context
			end
		}

		function nAbility.GetTargetID()
			local target = currentCast().target
			return target and target:GetId() or kObjIDNone
		end

		function nAbility.GetTargetPosition()
			local cast = currentCast()
			local position = cast.target and cast.target:GetPosition() or cast.cursorPosition
			return position.x, position.y, position.z
		end

		function nAbility.GetAgentAttributeSnapshot()
			return currentCast().object:GetAttributeSnapshot()
		end

		function nAbility.GetAbilityInstanceID()
			return currentCast().instanceId
		end

		function nAbility.GetAnimationSequenceIndex()
			return currentCast().sequenceIndex
		end

		function nAbility.GetRank()
			return currentCast().rank
		end

		function nAbility.GetRankedValue(value)
			return GetRankedValueHelper(value, currentCast().rank)
		end

		-- A script makes an object cast another ability: a summon, a charge's hit, a pet's attack.
		-- It starts at once in its own cast, and skips the cost and cooldown of a cast the player asks for.
		function nAbility.RequestAbility(ability, agentId, targetId, x, y, z, rank)
			local agent = agentId and agentId ~= kObjIDNone and nObjectManager.GetObject(agentId) or nil
			if not agent then
				return
			end
			-- false, not nil: the engine side cannot take nil for an object it may not get.
			local target = targetId and targetId ~= kObjIDNone and nObjectManager.GetObject(targetId) or false
			agent:UseAbility(ability, target, vec3.new(x or 0, y or 0, z or 0), rank)
		end

		-- What a cast costs, as the ability's script gives it. AbilityCost (abilitycost.h) adds the
		-- caster's part. The game's own nAbility.GetManaCost (global.lua) finds the ability by its
		-- namespace, so it is used when that name leads back to this ability.
		AbilityApi = {}
		function AbilityApi.CostData(ability, agentId, rank)
			local manaCost
			if ability.namespace and rawget(_G, ability.namespace) == ability then
				manaCost = nAbility.GetManaCost(ability.namespace, agentId, rank)
			else
				manaCost = GetRankedValueHelper(ability.manaCost or 0, rank)
			end
			local manual = nCooldownType ~= nil and ability.cooldownType ~= nil and ability.cooldownType == nCooldownType.Manual
			return manaCost or 0,
				GetRankedValueHelper(ability.manaCoefficient or 0, rank) or 0,
				GetRankedValueHelper(ability.cooldown or 0, rank) or 0,
				manual,
				GetRankedValueHelper(ability.cooldownVariance or 0, rank) or 0
		end

		function AbilityApi.Range(ability, rank)
			local range = GetRankedValueHelper(ability.range or 0, rank)
			return type(range) == "number" and range or 0
		end

		-- The animationSequence as global.lua's GetAnimSequenceType and GetNumAnims give it to the engine
		-- (0x9dda70, 0x9dd8e0): no sequence is Sequence (0) with one entry.
		function AbilityApi.Sequence(ability)
			local sequence = ability.animationSequence
			if type(sequence) ~= "table" then
				return 0, 1
			end
			return tonumber(sequence.selectionMethod) or 0, #sequence
		end

		-- A step's first hit and its release, in seconds before attack speed, for the reply sent before
		-- the cast runs. The release as global.lua's GetTimeToReleaseLua gives it (the ability's own
		-- GetTimeToRelease(agentId, ability, step), the step's release, else timetorelease), which native
		-- 0x9e0ae0 commits at (0x9de410). The hit as template_ability_melee's GetTimeToHit reads it (the
		-- step's hit, else timetohit; a list of hits starts with the first, which pays a manual cooldown).
		function AbilityApi.StepTiming(ability, step, rank, agentId)
			local function first(value)
				if type(value) == "table" then
					value = value[1]
				end
				return type(value) == "number" and value or 0
			end
			local entry
			local sequence = ability.animationSequence
			if type(sequence) == "table" then
				-- nAbilityAnimationSelection.Rank (GlobalDefinitions.lua)
				if sequence.selectionMethod == 2 then
					entry = sequence[rank]
				else
					entry = sequence[step + 1]
				end
			end
			local hit, release = 0, 0
			if type(entry) == "table" then
				hit, release = first(entry.hit), first(entry.release)
			else
				hit = first(ability.timetohit)
				local timetorelease = ability.timetorelease
				if type(timetorelease) == "table" then
					timetorelease = GetRankedValueHelper(timetorelease, rank)
				end
				release = first(timetorelease)
			end
			if type(ability.GetTimeToRelease) == "function" then
				-- Some read the agent (Gravity Storm its ChannelTimeDecrease); none needs a running cast.
				local ok, own = pcall(ability.GetTimeToRelease, agentId, ability, step)
				if ok and type(own) == "number" then
					release = own
				end
			end
			return hit, release
		end

		function nAbility.GetAbilityAttributeValue(agentId, abilityId)
			local agent = agentId and agentId ~= kObjIDNone and nObjectManager.GetObject(agentId) or nil
			return agent and agent:GetAbilityAttributeValue(abilityId) or 0
		end

		function nAbility.TargetInRangeAtStart()
			return true
		end

		function nAbility.GetTimeToReleaseLua(ability)
			local sequence = ability.animationSequence
			local step = sequence and sequence[currentCast().sequenceIndex + 1]
			return step and step.release or 0
		end
	)lua" R"lua(
		-- As native 0xa66a50: the step's animation, gated with the request's sync byte so that the
		-- hero's own client keeps the one it predicted (0x53a1f0), at the basic's attack-speed rate.
		function nAbility.PlayAnimationSequence()
			local cast = currentCast()
			local step = cast.ability.animationSequence[cast.sequenceIndex + 1]
			if step then
				cast.object:PlayCastAnimation(step.animationstate, cast.ability.id or 0, cast.requestSync or 0)
			end
		end

		-- Cooldowns are sent by the server's ability reply for now
		-- Private storage for whatever is running, kept across waits
		nThreadData = {}
		local looseData = setmetatable({}, { __mode = "k" })

		local function dataOwner()
			local thread = running() or casts
			local cast = casts[thread]
			if cast then
				return cast
			end
			-- A behavior's three steps run on threads of their own and share one table (BehaviorRunner).
			local behavior = BehaviorRunnerData()
			if behavior then
				return behavior
			end
			looseData[thread] = looseData[thread] or {}
			return looseData[thread]
		end

		-- The server calls this when a thread goes back to its pool. The thread is used
		-- again for other work, which must not find this one's cast or private data.
		function CastContext.Forget(thread)
			casts[thread] = nil
			looseData[thread] = nil
		end

		-- As the client's: the private table is nil until the script creates it. GetPrivateTable (0x9ff350)
		-- only reads the thread's private globals at the key "_PRIVATETHREADTABLE", or at the name it is
		-- given, and makes nothing; CreatePrivateTable (0x9ff2b0) makes a new table there each time it is
		-- called. Scripts count on the nil: PlasmaSentinelActive's HandleEvent creates its table and sets
		-- modifierCount = 0 only when it finds none. The owner is the cast's, modifier's or behavior's
		-- context, which lives as long as that run, as the client's instance thread does (0x9deca0 runs a
		-- handler on it, and nothing renews its globals between Activate, Tick and HandleEvent).
		-- In the client a named table is a plain global of that thread, so an unmade name could read a
		-- shared global through the thread's __index; here an unmade name gives nil (INFERRED that no
		-- shipped script reads one before making it).
		local function namedTables(owner)
			owner.namedTables = owner.namedTables or {}
			return owner.namedTables
		end

		function nThreadData.CreatePrivateTable(name)
			local owner = dataOwner()
			if name ~= nil then
				namedTables(owner)[name] = {}
				return owner.namedTables[name]
			end
			owner.privateTable = {}
			return owner.privateTable
		end

		function nThreadData.GetPrivateTable(name)
			local owner = dataOwner()
			if name ~= nil then
				local tables = namedTables(owner)
				-- RequestModifier sets "RequestModifierParams" on the modifier's thread when its sixth
				-- argument is a table (0xa65540): the knockback's direction. Without one the client leaves
				-- it nil; this gives an empty table then, because modifier_knockbackwithimmunity reads
				-- .dirX unchecked (INFERRED: that the client never runs it without the table).
				if tables[name] == nil and name == "RequestModifierParams" then
					local params = owner.properties and owner.properties[1]
					tables[name] = type(params) == "table" and params or {}
				end
				return tables[name]
			end
			return owner.privateTable
		end

		-- SetInt/GetInt, SetFloat/GetFloat and SetGUID/GetGUID (0x9ff100, 0x9ff080, 0x9ff230, 0x9ff1a0,
		-- 0x9fefd0, 0x9fef50) keep numbered values in the instance's own slots (thread context +0xe0), never in
		-- the private table, so they keep theirs apart and setting one makes no private table.
		-- INFERRED: an unset value reads nil here, where the client reads 0 past the end of its slot array
		-- (and what fills a cast's in-range slots, instance+0x168, is not traced); the slots have no bound here.
		local function threadValues(owner)
			owner.threadValues = owner.threadValues or {}
			return owner.threadValues
		end

		local function setData(key, value)
			threadValues(dataOwner())[key] = value
		end

		-- In a modifier, a number nobody set is the value its RequestModifier passed, numbered from 0
		-- like GetFloatProperty (Shadow Ravager's vulnerability reads the hit's damage as GetFloat(0)).
		local function getData(key)
			local owner = dataOwner()
			local value = threadValues(owner)[key]
			if value == nil and type(key) == "number" then
				local properties = owner.properties
				local passed = properties and properties[key + 1]
				value = type(passed) == "number" and passed or nil
			end
			return value
		end

		nThreadData.SetInt, nThreadData.GetInt = setData, getData
		nThreadData.SetFloat, nThreadData.GetFloat = setData, getData
		nThreadData.SetGUID, nThreadData.GetGUID = setData, getData

		function nDebug.IsAbilityDebugEnabled()
			return false
		end

		-- A manual ability (cooldownType Manual) pays for its cast when its script says so. Every
		-- other ability paid when the cast began, so its call does nothing: a cast pays once. The
		-- lightning and missile tempests and the sleep mushroom call it without being manual.
		function nAbility.PayCooldownAndMana()
			local cast = currentCast()
			if not (cast and cast.object and cast.ability and cast.ability.id) or cast.paid then
				return
			end
			local ability = cast.ability
			if nCooldownType and ability.cooldownType == nCooldownType.Manual then
				cast.paid = true
				cast.object:PayForCast(ability.id, cast.rank)
			end
		end

		-- Cooldown changes, as the client's own nAbility functions make them (see CooldownTable).
		-- An ability is an id, or a name as the client also takes it.
		local function cooldownAbility(ability)
			if type(ability) == "string" then
				return nUtil.SPID(ability)
			end
			return tonumber(ability)
		end

		local function cooldownAgent(agentId)
			return agentId and agentId ~= kObjIDNone and nObjectManager.GetObject(agentId) or nil
		end

		function nAbility.ResetAbilityCooldown(agentId, ability, targetId, rank)
			local agent, id = cooldownAgent(agentId), cooldownAbility(ability)
			if agent and id then
				agent:RestartCooldown(id, tonumber(rank) or 1)
			end
		end

		function nAbility.AddCooldownTime(agentId, ability, seconds)
			local agent, id = cooldownAgent(agentId), cooldownAbility(ability)
			if agent and id then
				agent:ShiftCooldown(id, (tonumber(seconds) or 0) * 1000)
			end
		end

		function nAbility.RemoveCooldownTime(agentId, ability)
			local agent = cooldownAgent(agentId)
			if agent then
				agent:ClearCooldown(cooldownAbility(ability))
			end
		end

		function nAbility.ScaleCooldownTime(agentId, scale, ability)
			local agent = cooldownAgent(agentId)
			if agent then
				agent:ScaleCooldown(tonumber(scale) or 1, cooldownAbility(ability))
			end
		end

		-- Scripts read this back with GetAbilityEventType. No script fills the event's slots.
		function nAbility.CreateAbilityEvent(eventType)
			return { eventType = eventType }
		end

		-- SendAbilityEvent(event, agentId): delivered at once, to the agent's running casts and
		-- modifiers (0x9df330). Quantum Blink sends BreakRoot to its own agent this way.
		function nAbility.SendAbilityEvent(event, agentId)
			local eventType = event and tonumber(event.eventType)
			agentId = tonumber(agentId)
			if eventType and agentId and agentId ~= kObjIDNone then
				ModifierEngine.SendEvent(agentId, eventType)
			end
		end

		-- A cast or modifier can take control of its agent, as a resurrect does while it channels
		-- (Darkspore.exe 0xa65320, 0xa65360). The client reads no argument and binds the agent of the
		-- cast that calls it. Scripts ask IsControlledByAbility, so a pet leaves its owner alone then.
		-- Approximate: the server does not stop the agent's own actions while it is bound.
		local boundBy = {}
		local function agentOf(cast)
			return cast and cast.object and cast.object:GetId() or nil
		end

		function nAbility.BindAgent(_)
			local cast = currentCast()
			local id = agentOf(cast)
			if id then
				boundBy[id] = cast
			end
		end

		function nAbility.ReleaseAgent(_)
			local cast = currentCast()
			local id = agentOf(cast)
			if id and boundBy[id] == cast then
				boundBy[id] = nil
			end
			-- Any cast that held its agent lets go of it (0xa65360 clears the instance's +0x2c), so the
			-- agent's death no longer ends it (0xa20dd0 skips it; Instance::EndCastsAtDeath).
			if cast and cast.ability and cast.ability.requiresAgent then
				cast.agentReleased = true
			end
			-- A cast that has its agent lets go of the player's hero (0xa65360 sends the type-4 release
			-- with the request's sync, instance+0x138). It has it from the start when the definition's
			-- +0x5a is set, which docs/events.md reads as requiresAgent (INFERRED).
			if cast and cast.requestSync and not cast.released and cast.ability and cast.ability.requiresAgent then
				cast.released = true
				ReleaseHeroRequest(cast.requestObject, cast.requestSync, "ReleaseAgent")
			end
		end

		function nAbility.IsControlledByAbility(id)
			local cast = id and boundBy[id]
			if not cast then
				return false
			end
			-- Ids are used again, so the bound cast must still belong to the same object.
			if cast.object ~= nObjectManager.GetObject(id) then
				boundBy[id] = nil
				return false
			end
			return true
		end

		-- Whether a cast with this instance id still runs (global.lua's debug drawing waits on it).
		function nAbility.IsAbilityRunning(instanceId)
			for _, cast in pairs(casts) do
				if type(cast) == "table" and cast.instanceId == instanceId then
					return true
				end
			end
			return false
		end

		-- 0xa03200: the agent's current ability instance still holds its agent (+0x2c, which ReleaseAgent
		-- clears) and its definition is channelled (+0x154). The Citadel silence asks it and then takes the
		-- agent for a frame, which ends the channel.
		function nGameObject.IsChanneling(id)
			for _, cast in pairs(casts) do
				if type(cast) == "table" and cast.ability and cast.ability.channelled and not cast.agentReleased and agentOf(cast) == id then
					return true
				end
			end
			return false
		end

		-- 0xa00120: the calling thread's id. The server numbers a cast (or a thread outside one) the first
		-- time it asks; ability_thin_ice keeps the number and nothing reads it back.
		local threadIds = setmetatable({}, { __mode = "k" })
		local nextThreadId = 0
		function nThread.GetCurrentThreadID()
			local key = currentCast() or currentThread()
			local id = threadIds[key]
			if not id then
				nextThreadId = nextThreadId + 1
				id = nextThreadId
				threadIds[key] = id
			end
			return id
		end

		-- An ability's script by its id, which is nUtil.SPID of the name it registered with.
		local function abilityScript(ability)
			if type(ability) == "table" then
				return ability
			end
			-- A running modifier's id, as GetModifiersMatchingDescriptor hands out (Expunge reads its namespace).
			local context = ability ~= nil and ModifierEngine.GetContext(ability)
			if context and context.ability then
				return context.ability
			end
			local registered = nModifier.registered and nModifier.registered[ability]
			if registered then
				return registered
			end
			for name, script in pairs(nAbility.scripts) do
				if nUtil.SPID(name) == ability then
					return script
				end
			end
			return nil
		end

		function nAbility.GetAbilityNamespace(ability)
			local script = abilityScript(ability)
			return script and script.namespace or nil
		end

		-- The descriptor bits the client keeps for an ability (0xa65a50).
		function nAbility.GetDescriptors(ability)
			local script = abilityScript(ability)
			return script and script.descriptors or 0
		end

		-- A property of the cast's ability by name. The client looks it up in the ability's
		-- definition (0xa676b0); the server has the script's fields.
		function nAbility.GetProperty(name)
			local cast = currentCast()
			local ability = cast and cast.ability
			return ability and ability[name] or nil
		end

		-- The client takes the agent's attributes again for the cast. The server reads them live
		-- each time (GetAgentAttributeSnapshot), so there is nothing to take again.
		function nAbility.RetakeAgentSnapshot() end
		function nAbility.DebugDrawDamageArc() end
		function nDebug.Assert() end
		function nDebug.LogToConsole() end
		function nDebug.DrawLine() end

		-- Notify and NotifyPlayer are C++ (Lua::RegisterEvent), bound once this buffer has run.
		nEvent = nEvent or {}
	)lua";

	// A script's id argument: nil or anything that is no number is no object. A free function, so a binding
	// that uses it holds only `this` (see the check script-bindings-keep-their-own-destructor).
	uint32_t ScriptId(const sol::variadic_args& arguments, int index) {
		return static_cast<int>(arguments.size()) > index && arguments[index].is<uint32_t>() ? arguments[index].as<uint32_t>() : 0u;
	}

	// LATE_SCRIPT_FUNCTIONS false: the functions bound on 2026-12-01 go again. An nGameObject one answers as
	// a name the server lacks does (nothing, and a line in the gap file); the others are not there at all.
	constexpr const char* lateFunctionsOff = R"lua(
		for _, name in ipairs({
			"MarkNotWorthXP", "CompareIDs", "GetAssetID", "IsVaporized", "IsChanneling", "SetOverrideMoveAnimationState",
			"ResetOverrideMoveAnimationState", "SetOverlayAnimationState", "SetGravityForce", "TriggerFalseCollision",
			"GetTriggerOwner", "HasAbilityWithDescriptor", "GetDanceEmoteAnimationState", "DNAPickup"
		}) do
			nGameObject[name] = function(id)
				if id and id ~= kObjIDNone and nObjectManager.GetObject(id) then
					ScriptGaps.Record("nGameObject." .. name)
				end
			end
		end
		nMathUtil.DistanceToLine = nil
		nMathUtil.ClosestPointOnLine = nil
		nMathUtil.GetQuaternionFromFacingAndPosition = nil
		nMathUtil.OrientationFromFacing = nil
		nTuning.CriticalRatingPerCritPercent = nil
		nTuning.CrystalBonus = nil
		nObjectManager.GetObjectsOfType = nil
		nPhysics.ApplyImpulse = nil
		nPhysics.ForceClientUpdate = nil
		nPhysics.DistanceToTerrain = nil
		nPlayer.GetHealthOfCreatureAtDeckIndex = nil
		nPlayer.GetMaxHealthOfCreatureAtDeckIndex = nil
		nPlayer.UnlockSecondCreature = nil
		nGameSimulator.IsGameSidekicking = nil
		nThread.GetCurrentThreadID = nil
		nBehaviorTree.GetTargetObjectID = nil
	)lua";

	constexpr const char* objectApi = R"lua(
		local function get(id)
			return id and id ~= kObjIDNone and nObjectManager.GetObject(id) or nil
		end

		local function unpackVector(vector)
			return vector.x, vector.y, vector.z
		end

		-- Anything not listed below takes an id and matches a server Object method by name.
		setmetatable(nGameObject, {
			__index = function(_, name)
				return function(id, ...)
					local object = get(id)
					local method = object and object[name]
					if method then
						return method(object, ...)
					end
					if object then
						ScriptGaps.Record("nGameObject." .. name)
					end
				end
			end
		})

		function nGameObject.GetPosition(id)
			local object = get(id)
			if object then
				return unpackVector(object:GetPosition())
			end
			return 0, 0, 0
		end

		-- Client 0xa01190: 0 when there is no such object (a charge cast with no target adds both radii).
		function nGameObject.GetFootprintRadius(id)
			local object = get(id)
			return object and object:GetFootprintRadius() or 0
		end

		-- GetPositionWithinRangeOfObject(agent, centre, range, flag): a random x, y, z within range of the
		-- centre (RangePoint), or nothing without both objects (0xa0dbe0). Wander and Stroll pass the agent twice.
		function nGameObject.GetPositionWithinRangeOfObject(agentId, centerId, range, radial)
			local center = get(centerId)
			if not get(agentId) or not center then
				return
			end
			return unpackVector(center:GetPositionWithinRange(tonumber(range) or 0, radial == true))
		end

		-- A deactivate step removes effects it may never have added (ZelemBossBlink); nil removes nothing.
		function nGameObject.RemoveEffect(id, effect, hardStop)
			local object = get(id)
			if object and effect ~= nil then
				return object:RemoveEffect(effect, hardStop)
			end
			return 0
		end

		-- The client reads the team as a number (0xa02dd0, lua_tonumber), so a missing one is team 0:
		-- a missile whose caster is gone gets GetTeam's no value (MissileTempestActive).
		function nGameObject.SetTeam(id, team)
			local object = get(id)
			if object then
				object:SetTeam(tonumber(team) or 0)
			end
		end

		-- The client takes the source as an id or an object (0xa03020).
		function nGameObject.MirrorBaseAttributes(petId, source)
			local pet = get(petId)
			if type(source) ~= "userdata" then
				source = get(source)
			end
			if pet and source then
				pet:MirrorBaseAttributes(source)
			end
		end

		function nGameObject.GetFacing(id)
			local object = get(id)
			if object then
				return unpackVector(object:GetFacing())
			end
			return 0, 0, 0
		end
		nGameObject.GetObjectDirection = nGameObject.GetFacing

		-- The client raises an error for a missing object (0xa01090).
		function nGameObject.GetRightDirection(id)
			local object = get(id)
			if not object then
				error("GetRightDirection: no object " .. tostring(id))
			end
			return object:GetRightDirection()
		end

		-- GetIsTargetable(id): the client asks the object (0xa03320), false when there is none.
		function nGameObject.GetIsTargetable(id)
			local object = get(id)
			return object ~= nil and object:IsTargetable()
		end

		-- AddDependency(a, b): the client sets one flag (+0x98) on both objects (0xa03e60). Nothing on
		-- the server reads it yet, so it is left out until that use is known.
		function nGameObject.AddDependency() end

		-- Aggro (AddAggroForObject, AlertObject, the delegates and stimuli) is bound to the AI in
		-- RegisterGameScriptApi.

		-- GetObjectAngleRad(id, otherId): the turn from the object's facing to the other object, about
		-- the up axis, from 0 to 2 pi (client 0xa0da40). Nothing when either one is missing, as there.
		function nGameObject.GetObjectAngleRad(id, otherId)
			local object, other = get(id), get(otherId)
			if not object or not other then
				return
			end

			local from, to = object:GetPosition(), other:GetPosition()
			local fx, fy = nGameObject.GetFacing(id)
			if fx * fx + fy * fy < 0.000001 then
				fx, fy = 0, 1
			end
			local angle = math.atan2(to.y - from.y, to.x - from.x) - math.atan2(fy, fx)
			return angle % (2 * math.pi)
		end

		function nGameObject.GetCenterPoint(id)
			local object = get(id)
			if object then
				return unpackVector(object:GetCenterPoint())
			end
			return 0, 0, 0
		end

		-- Three numbers, as every position the client gives a script. The security teleporter
		-- passes them on to RequestModifier, and TeleporterModifier reads them back as float
		-- properties 0, 1 and 2; one vector there leaves the last two empty and the hero frozen.
		function nGameObject.GetTeleporterDestination(id)
			local object = get(id)
			if object then
				return unpackVector(object:GetTeleporterDestination())
			end
			return 0, 0, 0
		end

		-- The server keeps no terrain, so where an object stands is already on the ground.
		nGameObject.GetGroundPosition = nGameObject.GetPosition

		local function forward(method, fallback)
			return function(id, ...)
				local object = get(id)
				if object then
					return object[method](object, ...)
				end
				return fallback
			end
		end

		nGameObject.GetManaPoints = forward("GetMana", 0)
		nGameObject.GetMaxManaPoints = forward("GetMaxMana", 0)
		nGameObject.SetManaPoints = forward("SetMana")
		nGameObject.GetIsStealthed = forward("IsStealthed", false)
		nGameObject.KillObject = forward("Kill")

		-- The client keeps one flag for it and reads the value as Lua truth.
		function nGameObject.SetIsVisible(id, visible)
			local object = id and id ~= kObjIDNone and nObjectManager.GetObject(id) or nil
			if object then
				object:SetVisible(visible and true or false)
			end
		end

		-- Scripts never read these four values, only hand them back to the functions here.
		function nGameObject.GetOrientation(id)
			local object = get(id)
			if object then
				local orientation = object:GetOrientation()
				return orientation.x, orientation.y, orientation.z, orientation.w
			end
			return 0, 0, 0, 1
		end

		function nGameObject.SetOrientation(id, x, y, z, w)
			local object = get(id)
			if object then
				object:SetOrientation(quat.new(w or 1, x or 0, y or 0, z or 0))
			end
		end

		-- Scripts give an animation as a name or an id
		function nGameObject.SetAnimationState(id, animation, ...)
			local object = get(id)
			if object then
				if type(animation) == "string" then
					animation = nUtil.GetAsset(animation)
				end
				return object:SetAnimationState(animation, ...)
			end
		end

		function nGameObject.MarkForDelete(id)
			local object = get(id)
			if object then
				object:MarkForDeletion()
			end
		end

		function nGameObject.SetOwnerID(id, ownerId)
			local object = get(id)
			if object then
				object:SetOwnerObject(get(ownerId))
			end
		end

		function nGameObject.GetMaxHitPoints(id)
			local object = get(id)
			return object and object:GetMaxHealth() or 0
		end

		-- Edge to edge, as the client's (0xa0b5c0): the centres' distance less both footprints, never below 0.
		function nGameObject.GetObjectDistance(firstId, secondId)
			local first, second = get(firstId), get(secondId)
			if not first or not second then
				return 0
			end
			local from, to = first:GetPosition(), second:GetPosition()
			local x, y, z = to.x - from.x, to.y - from.y, to.z - from.z
			local gap = math.sqrt(x * x + y * y + z * z) - first:GetFootprintRadius() - second:GetFootprintRadius()
			return math.max(gap, 0)
		end

		function nGameObject.GetHitPoints(id)
			local object = get(id)
			return object and object:GetHealth() or 0
		end

		-- A player's hero's walk velocity (HERO_VELOCITY; TargetUtils' leadTarget aims ahead with it), else none.
		function nGameObject.GetLinearVelocity(id)
			local object = get(id)
			if object then
				local velocity = object:GetWalkVelocity()
				return velocity.x, velocity.y, velocity.z
			end
			return 0, 0, 0
		end

		function nGameObject.GetNPCType(id)
			local object = get(id)
			return object and object:GetNpcType() or 0
		end

		-- 0xa03d10: the two objects' noun records compared (an object's +4 is its noun, which
		-- GetAssetNameWithType reads at 0xa080e4); false when either is missing. The Zelem packfly's and the
		-- Scaldron copter's passives and the rooted heal ask it of their neighbours.
		-- 0xa080d0: the name of the object's noun, its type included ("ZelemBasicMelee.Noun"), as the client
		-- pushes the noun record's name; nothing for a missing object. modifier_resurrect and the DefeatSameType
		-- objective compare two of them.
		function nGameObject.GetAssetNameWithType(id)
			local object = get(id)
			local name = object and object:GetName() or ""
			if name ~= "" then
				return name
			end
		end

		function nGameObject.IsSameSpecies(first, second)
			local a, b = get(first), get(second)
			if not a or not b then
				return false
			end
			local name = a:GetName()
			return name ~= "" and name == b:GetName()
		end

		-- 0xa03d70: the two ids compared as unsigned numbers: 1 when the first is greater, -1 when it is
		-- smaller, 0 when they are the same. Two Scaldron copters decide by it which one helps the other.
		function nGameObject.CompareIDs(first, second)
			first, second = tonumber(first) or 0, tonumber(second) or 0
			if first > second then
				return 1
			elseif first < second then
				return -1
			end
			return 0
		end

		-- 0xa01810 (object, state by name or number): the state plays over the object's animation
		-- (0xa1fdd0 with its overlay flag on, at rate 1). modifier_hitreact_anim plays a flinch with it.
		function nGameObject.SetOverlayAnimationState(id, state)
			local object = get(id)
			local hash = type(state) == "string" and nUtil.SPID(state) or tonumber(state) or 0
			if object and hash ~= 0 then
				object:SetOverlayAnimationState(hash)
			end
		end

		-- 0xa08070: the object's 64-bit asset id as a decimal string ("0" for none and for a missing
		-- object), which ability_split hands to CreateCreature for its copies.
		function nGameObject.GetAssetID(id)
			local object = get(id)
			return object and object:GetAssetIdText() or "0"
		end

		-- 0xa02ac0: the object's combatant data says its corpse is vaporized (+0x38 is 2). The beast pet
		-- does not raise such an owner. The server never vaporizes a corpse yet, so this is false.
		function nGameObject.IsVaporized(id)
			local object = get(id)
			return object ~= nil and object:IsVaporized()
		end

		-- 0xa01f00 and 0xa02210: the animation state an object moves and idles with instead of its own
		-- (the object's +0xc0, sent to clients as its field 12), by name or 0 again. modifier_pull sets
		-- the dragged target's while it is pulled.
		function nGameObject.SetOverrideMoveAnimationState(id, state)
			local object = get(id)
			if object then
				object:SetOverrideMoveAnimationState(type(state) == "string" and nUtil.SPID(state) or tonumber(state) or 0)
			end
		end

		function nGameObject.ResetOverrideMoveAnimationState(id)
			local object = get(id)
			if object then
				object:SetOverrideMoveAnimationState(0)
			end
		end

		function nGameObject.GetOwnerID(id)
			local object = get(id)
			local owner = object and object:GetOwnerObject()
			return owner and owner:GetId() or kObjIDNone
		end

		-- The client has no IsPet; the original server's is not known. A pet here is a creature that
		-- another creature owns, such as a summon: the templates then add the owner's PetDamage.
		-- A projectile has an owner too, but is no creature.
		function nGameObject.IsPet(id)
			local object = get(id)
			local owner = object and object:GetOwnerObject()
			return owner ~= nil and owner ~= object and object:IsCreature() and owner:IsCreature()
		end

		function nGameObject.IsAlive(id)
			local object = get(id)
			return object ~= nil and object:GetHealth() > 0
		end

		-- Scripts pass the caster's team, not the caster (nGameObject.GetTeam(agent), or a stored myTeam).
		function nGameObject.ValidateHostileTarget(team, targetId)
			local target = get(targetId)
			return target ~= nil and target:GetHealth() > 0 and target:GetTeam() ~= team
		end

		function nGameObject.ValidateFriendlyTarget(team, targetId)
			local target = get(targetId)
			return target ~= nil and target:GetHealth() > 0 and target:GetTeam() == team
		end

		function nGameObject.TakeDamage(snapshot, targetId, damage, damageType, damageSource, coefficient, descriptors, multiplier, x, y, z)
			local target = get(targetId)
			if not target then
				return false, 0, false
			end
			local direction = x and vec3.new(x, y, z) or nil
			-- With no caster there is no attacker (a hazard), so the victim gets no DealtDamage event.
			-- false, not nil: the engine side cannot take nil for an object it may not get.
			local attacker = nAbility.GetCaster() or false
			return target:TakeDamage(attacker, snapshot or false, damage, damageType or 0, damageSource or 0, coefficient or 0, descriptors or 0, multiplier, direction)
		end

		-- An amount is one number, or a table with the lowest and highest
		function nGameObject.HealDamage(snapshot, targetId, amount, coefficient, descriptors, critical, canResurrect)
			local target = get(targetId)
			if not target then
				return 0, false
			end
			-- Only a heal its script lets resurrect reaches the dead: modifier_resurrect passes true. A
			-- Zelem repair minion's heals brought killed minions back.
			if target:GetHealth() <= 0 and canResurrect ~= true then
				return 0, false
			end
			local range = type(amount) == "table" and amount or { amount or 0, amount or 0 }
			local healer = nAbility.GetCaster() or target
			return target:Heal(healer, snapshot, range, coefficient or 0, descriptors or 0, critical == true, canResurrect == true)
		end

		nAttribute = nAttribute or {}
		function nAttribute.GetAttributeValue(id, attribute)
			local object = get(id)
			return object and object:GetAttributeValue(ModifierEngine.AttributeFromScript(attribute)) or 0
		end

		-- A value from an attribute snapshot (such as a modifier's initiator), as from a live object.
		function nAttribute.GetAttributeValue_FromSnapshot(snapshot, attribute)
			if type(snapshot) ~= "userdata" then
				return 0
			end
			return snapshot:GetValue(ModifierEngine.AttributeFromScript(attribute)) or 0
		end

		-- A copy of an object's attributes now; an object made by a script gives the snapshot it was made with.
		-- Beast pet enrage and the firewall passive take one each time they deal damage.
		function nAttribute.CreateAttributeSnapshot_FromObject(id)
			local object = get(id)
			return object and object:GetAttributeSnapshot() or nil
		end

		function nAttribute.GetPrimaryAttributeValue(id)
			local object = get(id)
			return object and object:GetPrimaryAttributeValue() or 0
		end

		nPlayer = nPlayer or {}
		function nPlayer.IsPlayerControlledObject(id)
			local object = get(id)
			return object ~= nil and object:IsPlayerControlled()
		end

		function nObjectManager.IsValidObject(id)
			return get(id) ~= nil
		end

	)lua";

	// The game's scripts pass positions as x, y, z. Server functions take and return a vec3.
	// Modifiers are scripts like abilities, and run with the same kind of context. The rules for
	// them live in ModifierManager, and ModifierSystem runs them.
	constexpr const char* modifierApi = R"lua(
		local function get(id)
			return id and id ~= kObjIDNone and nObjectManager.GetObject(id) or nil
		end

		local function contextOf(id)
			if id == nil then
				return CastContext.Get()
			end
			return ModifierEngine.GetContext(id)
		end

		local function instanceOf(id)
			if id ~= nil then
				return id
			end
			local context = CastContext.Get()
			return context and context.modifierId or 0
		end

		-- A script can set a function by its nAbilityFns number or by its name
		local function scriptFunction(modifier, number, name, flag)
			if modifier[flag] == false then
				return nil
			end
			return modifier[number] or modifier[name]
		end

		ModifierApi = {}

		function ModifierApi.Start(context)
			CastContext.Set(context)
			context.startTime = nGameSimulator.GetGameTime()
			local modifier = context.ability
			local activate = scriptFunction(modifier, nAbilityFns.Activate, "activate", "hasActivate")
			if activate then
				activate(modifier)
			end
			local tick = scriptFunction(modifier, nAbilityFns.Tick, "tick", "hasTick")
			if tick then
				-- The client runs Activate at once but only readies Tick's thread (0x9dda00), which the
				-- scheduler first resumes on the next update (0x8f10c0): a trap made by CreateObject
				-- has its team and owner by then (modifier_pipeBomb_Passive reads its team in Tick).
				nThread.Sleep(0)
				tick(modifier)
				-- A tick that returns ends a modifier with no duration (why ticks end in WaitForever);
				-- the pet burrow's Deactivate deletes the pet.
				if context.endsWithTick then
					ModifierEngine.MarkForDelete(context.modifierId)
				end
			end
		end

		function ModifierApi.Stop(context)
			CastContext.Set(context)
			local modifier = context.ability
			local deactivate = scriptFunction(modifier, nAbilityFns.Deactivate, "deactivate", "hasDeactivate")
			if deactivate then
				deactivate(modifier)
			end
		end

		-- The event reads and writes as the modifier too, because handlers use their one argument as both
		function ModifierApi.Stack(context)
			CastContext.Set(context)
			local modifier = context.ability
			local handler = scriptFunction(modifier, nAbilityFns.HandleEvent, "handleEvent", "hasHandleEvent")
			if handler then
				local event = setmetatable({ eventType = nAbilityEventFlags.StackModifier }, { __index = modifier, __newindex = modifier })
				context.handled = handler(event) == true
			end
		end

		function nAbility.GetAbilityEventType(event)
			return event and event.eventType
		end

		local function canUse(modifier, agent, initiator, rank)
			if modifier.CanUseModifier then
				return modifier.CanUseModifier(agent, initiator, rank) ~= false
			elseif modifier.canUseModifier then
				return modifier:canUseModifier(agent, initiator, rank) ~= false
			end
			return true
		end

		local function hasFlag(flags, flag)
			return flag ~= nil and nBit.And(flags or 0, flag) ~= 0
		end

		-- An event (see AbilityEventDelivery) for a running modifier or cast whose script lists its
		-- type in handledEvents. As with stacking, the event reads as the script too. The client
		-- starts the answer at true, so only an explicit false ends the script (0x9deca0); one
		-- that returns nothing keeps running.
		function ModifierApi.HandleEvent(context, data)
			context.endsByEvent = false
			CastContext.Set(context)
			local script = context.ability
			if not hasFlag(script.handledEvents, data.eventType) then
				return
			end
			-- Only the numbered function: the client has no "handleEvent" string and never calls the
			-- named one (a script that has only that one hears nothing, as in the client).
			local handler = script.hasHandleEvent ~= false and script[nAbilityFns.HandleEvent] or nil
			if handler then
				-- Cast instance numbers and modifier ids are counted apart and can be equal, so the line
				-- names the script and the agent too: cast=N is the CAST line with id=N.
				local who
				if context.modifierId then
					who = " modifier=" .. context.modifierId .. " guid=" .. tostring(context.guid) .. " agent=" .. tostring(context.agentId)
				else
					who = " cast=" .. tostring(context.instanceId) .. " ability=" .. tostring(script.id) .. " agent=" .. tostring(context.objectId)
				end
				ScriptTrace("EVENT type=" .. data.eventType .. who .. " from=" .. tostring(data.guids[1]))
				local event = setmetatable({ eventType = data.eventType, guids = data.guids, floats = data.floats, ints = data.ints },
					{ __index = script, __newindex = script })
				context.endsByEvent = handler(event) == false
			end
		end

		-- A modifier the engine puts on an agent itself, outside any cast. Returns its id or 0.
		local function RequestByEngine(agent, guid, rank, ...)
			-- A request keeps its cast context per coroutine, so it needs one. A plain one,
			-- not the object's own thread, so nothing that cancels the object's cast reaches it.
			local properties = { ... }
			local request = coroutine.create(function()
				return nModifier.RequestModifier(agent, agent, guid, nil, rank, unpack(properties))
			end)
			local ok, id = coroutine.resume(request)
			CastContext.Forget(request)
			if not ok then
				error(id)
			end
			return (id and id ~= kObjIDNone) and id or 0
		end

		-- A class's always-on modifier (see PassiveModifiers in passivemodifiers.h). Some class
		-- data names something that is no modifier, which is left alone.
		function ModifierApi.StartPassive(agent, guid)
			local skip = not nModifier.registered[guid] and "unregistered"
				or ModifierEngine.GetFirst(agent, guid) ~= 0 and "running"
			if skip then
				ScriptTrace("PASSIVE agent=" .. agent .. " guid=" .. guid .. " skipped=" .. skip)
				return 0
			end
			local id = RequestByEngine(agent, guid, 1)
			ScriptTrace("PASSIVE agent=" .. agent .. " guid=" .. guid .. " id=" .. id)
			return id
		end

		-- A modifier the engine puts on an agent with float properties (RequestEngineModifier in
		-- enginemodifier.h): a horde gate's destination, a captain's CaptainCreateModifier.
		function ModifierApi.Request(agent, guid, rank, ...)
			if not nModifier.registered[guid] then
				ScriptTrace("ENGINE-MODIFIER agent=" .. agent .. " guid=" .. guid .. " skipped=unregistered")
				return 0
			end
			local id = RequestByEngine(agent, guid, rank, ...)
			ScriptTrace("ENGINE-MODIFIER agent=" .. agent .. " guid=" .. guid .. " id=" .. id)
			return id
		end

		-- The game's DeployModifier on a hero that arrives (see HeroDeploy in herodeploy.h).
		function ModifierApi.Deploy(agent, rank)
			local guid = nUtil.SPID("DeployModifier")
			if not nModifier.registered[guid] then
				ScriptTrace("DEPLOY agent=" .. agent .. " skipped=unregistered")
				return 0
			end
			local id = RequestByEngine(agent, guid, rank)
			ScriptTrace("DEPLOY agent=" .. agent .. " rank=" .. rank .. " id=" .. id)
			return id
		end

		function nAbility.CheckDescriptors_AnyMatch(descriptors, wanted)
			return nBit.And(descriptors or 0, wanted or 0) ~= 0
		end

		function nAbility.GetAbilityEventGUIDData(event, slot)
			return event and event.guids and event.guids[slot] or 0
		end

		function nAbility.GetAbilityEventFloatData(event, slot)
			return event and event.floats and event.floats[slot] or 0
		end

		function nAbility.GetAbilityEventIntData(event, slot)
			return event and event.ints and event.ints[slot] or 0
		end

		local function hasAnyFlag(flags, names)
			for _, name in ipairs(names) do
				if hasFlag(flags, nDebuffDescriptors[name]) then
					return true
				end
			end
			return false
		end

		-- Approximate: which debuffs count as crowd control or block actions in the client
		local boundDebuffs = { "IsStun", "IsFear", "IsBanish", "IsSleep", "IsShock" }
		local crowdControlDebuffs = { "IsStun", "IsFear", "IsBanish", "IsSleep", "IsShock", "IsRoot", "IsSlow", "IsSilence", "IsTaunt" }

		function nModifier.RequestModifier(agent, initiator, guid, snapshot, rank, ...)
			local modifier = nModifier.registered[guid]
			local object = get(agent)
			if not modifier or not object then
				ScriptTrace("MODIFIER not-found guid=" .. tostring(guid) .. " known=" .. tostring(modifier ~= nil) .. " agent=" .. tostring(agent))
				return kObjIDNone
			end

			rank = ScriptRankOf(rank)

			local caster = get(initiator)
			local source = caster or object
			local debuffs = modifier.debuffDescriptors
			local descriptors = modifier.descriptors
			local context = {
				ability = modifier,
				object = object,
				initiator = caster,
				initiatorId = initiator or kObjIDNone,
				-- The agent's id, kept for the trace.
				agentId = agent,
				guid = guid,
				rank = rank,
				snapshot = snapshot or source:GetAttributeSnapshot(),
				properties = { ... },
				descriptors = descriptors or 0,
				debuffDescriptors = debuffs or 0
			}

			-- It can read the request's properties, so it runs as the modifier it may become
			local previous = CastContext.Get()
			CastContext.Set(context)
			local allowed = canUse(modifier, agent, initiator, rank)
			CastContext.Set(previous)
			if not allowed then
				ScriptTrace("MODIFIER can-use-refused guid=" .. tostring(guid) .. " agent=" .. tostring(agent))
				return kObjIDNone
			end

			local id = ModifierEngine.Request(context, {
				guid = guid,
				seconds = GetRankedValueHelper(modifier.duration or 0, rank) or 0,
				maxStackCount = GetRankedValueHelper(modifier.maxStackCount or 0, rank) or 0,
				activation = modifier.activationType or 0,
				deactivation = modifier.deactivationType or 0,
				finishOnDeath = modifier.finishOnDeath == true,
				bound = hasAnyFlag(debuffs, boundDebuffs),
				isBuff = hasFlag(descriptors, nDescriptors.IsBuff),
				isDebuff = hasFlag(descriptors, nDescriptors.IsDebuff),
				isDoT = hasFlag(descriptors, nDescriptors.IsDoT),
				isCrowdControl = hasAnyFlag(debuffs, crowdControlDebuffs)
			}, agent, initiator or kObjIDNone)
			return id ~= 0 and id or kObjIDNone
		end

		function nModifier.GetMyAgentID()
			return CastContext.Get().object:GetId()
		end

		function nModifier.GetMyInitiatorID()
			return CastContext.Get().initiatorId
		end

		function nModifier.GetInitiatorID(id)
			local context = contextOf(id)
			return context and context.initiatorId or kObjIDNone
		end

		function nModifier.GetInitiatorAttributeSnapshot(id)
			local context = contextOf(id)
			return context and context.snapshot
		end

		function nModifier.GetModifierInstanceID()
			return instanceOf(nil)
		end

		function nModifier.GetModifierGUID(id)
			local context = contextOf(id)
			return context and context.guid or 0
		end

		function nModifier.GetRank(id)
			local context = contextOf(id)
			return context and context.rank or 1
		end

		-- Numbered from zero. The first argument is the modifier itself.
		function nModifier.GetFloatProperty(_, index)
			return CastContext.Get().properties[index + 1]
		end

		function nModifier.GetStackCount(id)
			return ModifierEngine.GetStackCount(instanceOf(id))
		end

		function nModifier.GetMyStackCount()
			return ModifierEngine.GetStackCount(instanceOf(nil))
		end

		function nModifier.SetStackCount(count)
			ModifierEngine.SetStackCount(instanceOf(nil), count)
		end

		function nModifier.IncrementStackCount()
			local id = instanceOf(nil)
			ModifierEngine.SetStackCount(id, ModifierEngine.GetStackCount(id) + 1)
			return ModifierEngine.GetStackCount(id)
		end

		function nModifier.ResetDuration()
			ModifierEngine.ResetDuration(instanceOf(nil))
		end

		function nModifier.GetRemainingDuration(id)
			return ModifierEngine.GetRemainingSeconds(instanceOf(id))
		end

		function nModifier.IsModifierRunning(id)
			return id ~= nil and ModifierEngine.GetContext(id) ~= nil
		end

		-- Scripts pass the agent and the instance, or only the instance, or nothing for themselves.
		-- They often look the instance up first, so one that is not running means nothing to end.
		function nModifier.MarkForDelete(...)
			local count = select("#", ...)
			local id
			if count == 0 then
				id = instanceOf(nil)
			else
				id = select(count, ...)
			end
			if type(id) == "number" and ModifierEngine.GetContext(id) ~= nil then
				ModifierEngine.MarkForDelete(id)
			end
		end

		function nModifier.GetFirstModifierByGUID(agent, guid)
			local id = ModifierEngine.GetFirst(agent or 0, guid or 0)
			return id ~= 0 and id or kObjIDNone
		end

		function nModifier.AgentHasModifierMatchingGUID(agent, guid)
			return ModifierEngine.GetFirst(agent or 0, guid or 0) ~= 0
		end
		nGameObject.IsModifierActive = nModifier.AgentHasModifierMatchingGUID

		local function matching(agent, field, flag)
			local found = {}
			for _, id in ipairs(ModifierEngine.GetAll(agent or 0)) do
				local context = ModifierEngine.GetContext(id)
				if context and hasFlag(context[field], flag) then
					found[#found + 1] = id
				end
			end
			return found
		end

		function nModifier.GetModifiersMatchingDescriptor(agent, flag)
			return matching(agent, "descriptors", flag)
		end

		function nModifier.CheckForModifierDebuffDescriptor(agent, flag)
			return #matching(agent, "debuffDescriptors", flag) > 0
		end

		-- Runs a function as if it were inside that modifier, then goes back. An id that is no running
		-- modifier (nil, kObjIDNone, one that ended) calls nothing, as in the client (0xa06d90 and
		-- 0xa66950 return before the call when the lookup fails). Sprout's ClearThingsInCloud relies
		-- on that: it passes a poison modifier that may have ended.
		local function finishInContext(previous, ...)
			CastContext.Set(previous)
			return ...
		end

		function nModifier.CallFunctionInContext(id, callback, ...)
			local context = id ~= nil and ModifierEngine.GetContext(id)
			if not context or type(callback) ~= "function" then
				return
			end
			local previous = CastContext.Get()
			CastContext.Set(context)
			return finishInContext(previous, callback(...))
		end
		nAbility.CallFunctionInContext = nModifier.CallFunctionInContext

		-- Without an operation a change adds. Inside a modifier it ends with the modifier. The client
		-- reads the value with lua_tonumber (0xa04000), so one that is no number adds 0
		-- (FireRavagerEnergyVulnerability passes its ranked table).
		-- In an ability it ends with the cast: the client keeps up to 32 changes on the running ability
		-- or modifier, and one past that stays (0xa04000, 0x9ddd20).
		local castChangeSlots = 32
		local function castChanges()
			local cast = CastContext.Get()
			return cast and not cast.modifierId and cast.ability and cast or nil
		end

		function nAttribute.AddAttributeModifier(id, attribute, value, operation)
			local handle = ModifierEngine.AddAttributeChange(id, attribute, tonumber(value) or 0, operation or nAttributeOp.kAdd, instanceOf(nil))
			local cast = castChanges()
			if cast and handle ~= 0 then
				cast.attributeChanges = cast.attributeChanges or {}
				if #cast.attributeChanges < castChangeSlots then
					table.insert(cast.attributeChanges, { id = id, handle = handle })
				end
			end
			return handle
		end

		function nAttribute.RemoveAttributeModifier(id, handle)
			if handle then
				ModifierEngine.RemoveAttributeChange(id, handle, instanceOf(nil))
				local cast = castChanges()
				for index, change in ipairs(cast and cast.attributeChanges or {}) do
					if change.id == id and change.handle == handle then
						table.remove(cast.attributeChanges, index)
						break
					end
				end
			end
		end
	)lua";

	constexpr const char* vectorApi = R"lua(
		local function get(id)
			return id and id ~= kObjIDNone and nObjectManager.GetObject(id) or nil
		end

		local function vector(x, y, z)
			return vec3.new(x or 0, y or 0, z or 0)
		end

		local function toIds(objects)
			local ids = {}
			for index, object in ipairs(objects) do
				ids[index] = object:GetId()
			end
			return ids
		end

		for _, name in ipairs({ "GetObjectsInRadius", "GetObjectsInRadius_SortedByDistance" }) do
			local query = nObjectManager[name]
			-- The client reads the radius with lua_tonumber (0xa10260), so one that is no number is 0
			-- (BabyToss passes its radius table).
			-- Scripts pass one type as a number (modifier_pipeBomb_Passive: kType_Creature) or a list.
			nObjectManager[name] = function(x, y, z, radius, types)
				if type(types) == "number" then
					types = { types }
				end
				local found = toIds(query(vector(x, y, z), tonumber(radius) or 0, type(types) == "table" and types or {}))
				return found
			end
		end

		function nObjectManager.GetObjectsInRadius_SortedByFurthestDistance(x, y, z, radius, types)
			local nearest = nObjectManager.GetObjectsInRadius_SortedByDistance(x, y, z, radius, types)
			local furthest = {}
			for index = #nearest, 1, -1 do
				furthest[#furthest + 1] = nearest[index]
			end
			return furthest
		end

		-- TargetUtils passes its type list where the radius goes. Read as a number that is 0,
		-- leaving no type list, which is what the game's own engine made of it.
		local alongLine = nObjectManager.GetObjectsAlongLine
		function nObjectManager.GetObjectsAlongLine(x1, y1, z1, x2, y2, z2, radius, types)
			radius = tonumber(radius) or 0
			return toIds(alongLine(vector(x1, y1, z1), vector(x2, y2, z2), radius, type(types) == "table" and types or {}))
		end

		-- CreateCreature(noun, creatureId, x, y, z, [value, dx, dy, dz, extra]). The noun is a name or
		-- the id nUtil.GetAsset gives. The client reads the creature id as a 64-bit number, uses the
		-- value only when it is not 0, and the extra only for a player's creature; none is used here yet.
		local createCreature = nObjectManager.CreateCreature
		function nObjectManager.CreateCreature(noun, creatureId, x, y, z, value, dx, dy, dz, extra)
			local nounId = type(noun) == "string" and nUtil.SPID(noun) or tonumber(noun)
			if not nounId then
				return kObjIDNone
			end
			local direction = dx and vector(dx, dy, dz) or nil
			local id = createCreature(nounId, vector(x, y, z), direction)
			if id == 0 then
				return kObjIDNone
			end
			-- A modifier's pet remembers it, so a hero swap ends the modifier and its Deactivate beams the pet out.
			local context = CastContext.Get()
			if context and context.modifierId then
				local creature = nObjectManager.GetObject(id)
				if creature then
					creature:SetSpawnModifier(context.modifierId)
				end
			end
			return id
		end

		-- Without a navigation mesh there is no better spot to offer, so the asked one is given back.
		function nLocomotion.GetClosestSpawnPosition(noun, x, y, z)
			return x or 0, y or 0, z or 0
		end

		-- Trigger volumes (ScriptTriggerVolumes). The client calls a volume's enter, exit and stay
		-- functions with its handle and the object's id, in the script that made it, so they can
		-- still ask about their own cast. A missing function goes to the engine as false.
		local function inMakersCast(callback)
			if type(callback) ~= "function" then
				return false
			end
			local cast = CastContext.Get()
			return function(...)
				CastContext.Set(cast)
				return callback(...)
			end
		end

		local function volumeOrNil(volume)
			return volume ~= 0 and volume or nil
		end

		local attachTriggerVolume = nObjectManager.AttachTriggerVolume
		function nObjectManager.AttachTriggerVolume(id, radius, enter, exit, stay)
			if not id or id == kObjIDNone then
				return nil
			end
			return volumeOrNil(attachTriggerVolume(id, tonumber(radius) or 0,
				inMakersCast(enter), inMakersCast(exit), inMakersCast(stay)))
		end

		local createTriggerVolume = nObjectManager.CreateTriggerVolume
		function nObjectManager.CreateTriggerVolume(x, y, z, radius, enter, exit, stay)
			return volumeOrNil(createTriggerVolume(vector(x or 0, y or 0, z or 0), tonumber(radius) or 0,
				inMakersCast(enter), inMakersCast(exit), inMakersCast(stay)))
		end

		-- (x, y, z, width, length, height, facing x, y, z, enter, exit, stay). The firewall gives
		-- its scale as the length.
		local createTriggerVolumeBox = nObjectManager.CreateTriggerVolumeBox
		function nObjectManager.CreateTriggerVolumeBox(x, y, z, width, length, height, fx, fy, fz, enter, exit, stay)
			return volumeOrNil(createTriggerVolumeBox(vector(x or 0, y or 0, z or 0),
				vector(width or 0, length or 0, height or 0), vector(fx or 0, fy or 0, fz or 0),
				inMakersCast(enter), inMakersCast(exit), inMakersCast(stay)))
		end

		local destroyTriggerVolume = nObjectManager.DestroyTriggerVolume
		function nObjectManager.DestroyTriggerVolume(volume)
			if volume then
				destroyTriggerVolume(volume)
			end
		end

		-- The client ends the volume here as DestroyTriggerVolume does (Darkspore.exe 0xa00930).
		function nObjectManager.DetachTriggerVolume(_, volume)
			nObjectManager.DestroyTriggerVolume(volume)
		end

		function nObjectManager.RemoveObjectById(id)
			local object = get(id)
			if object then
				object:MarkForDeletion()
			end
		end

		local createObject = nObjectManager.CreateObject
		function nObjectManager.CreateObject(noun, x, y, z, ...)
			local object = createObject(noun, vector(x, y, z))
			if not object then
				return kObjIDNone
			end
			if select("#", ...) >= 4 then
				nGameObject.SetOrientation(object:GetId(), ...)
			end
			return object:GetId()
		end

		local rotateVector = nMathUtil.RotateVectorByAxisAngle
		function nMathUtil.RotateVectorByAxisAngle(x, y, z, axisX, axisY, axisZ, angle)
			local result = rotateVector(vector(x, y, z), vector(axisX, axisY, axisZ), angle)
			return result.x, result.y, result.z
		end

		-- 0xa0c3a0 (facing x, y, z, position x, y, z): the orientation that looks along the facing with
		-- the ground's normal at the position as up (0x7b1fc0). The server has no ground normals, so up
		-- is +Z (approximate; exact on flat ground). ability_plasmawall and the Citadel laser zone turn
		-- what they place with it.
		function nMathUtil.GetQuaternionFromFacingAndPosition(facingX, facingY, facingZ, x, y, z)
			local orientation = nMathUtil.OrientationFromFacing(vector(facingX or 0, facingY or 0, facingZ or 0))
			return orientation.x, orientation.y, orientation.z, orientation.w
		end

		local circleIntersectsArc = nMathUtil.CircleIntersectsArc
		-- Scripts give no height, and the engine function reads the radius from the third number
		function nMathUtil.CircleIntersectsArc(x, y, radius, ...)
			return circleIntersectsArc(vector(x, y, radius), radius, ...)
		end

		-- Approximate: waits it out, and the one script using this checks the target after each wait
		function nThread.WaitForNotValidTarget(seconds)
			nThread.WaitForXSeconds(seconds)
		end

		-- Scripts give the agent first and read the position as three numbers
		nThread.EngineWaitForProjectile = nThread.WaitForProjectile
		function nThread.WaitForProjectile(agent, projectile, parameters, target, validator)
			local hitId, hitGround, position, remaining = nThread.EngineWaitForProjectile(projectile, parameters, target, validator)
			if hitId == 0 then
				hitId = kObjIDNone
			end
			return hitId, hitGround, position.x, position.y, position.z, remaining
		end

		-- Scripts read where the shot landed as three numbers
		nThread.EngineWaitForLobbedProjectile = nThread.WaitForLobbedProjectile
		function nThread.WaitForLobbedProjectile(agent, projectile, x, y, z, height, flightTime, speed, groundOnly, bounces, restitution, stopOnCreatures)
			local landed = nThread.EngineWaitForLobbedProjectile(projectile, vector(x, y, z), height or 0, flightTime or 0, speed or 0,
				groundOnly ~= false, bounces or 0, restitution or 0, stopOnCreatures == true)
			if landed then
				return landed.x, landed.y, landed.z
			end
			return x, y, z
		end

		-- WaitForControlOfAgent(agent, timeout): whether this script now controls the agent (fear runs the
		-- agent to random spots while it does). Control is not shared out on the server yet, so a living
		-- agent is always controlled. One update passes first, so a loop on it never stalls the game.
		function nThread.WaitForControlOfAgent(agentId, timeout)
			nThread.Sleep(0)
			local agent = tonumber(agentId) and nObjectManager.GetObject(agentId) or nil
			return agent ~= nil and agent:GetHealth() > 0
		end
	)lua" R"lua(
		-- WaitForNotAlive(object): sleeps until the object is gone or at 0 health, checked each update
		-- (client 0xa001d0, wake test 0xa00190). With no such object it only yields once.
		function nThread.WaitForNotAlive(objectId)
			repeat
				nThread.Sleep(0)
				local object = tonumber(objectId) and nObjectManager.GetObject(objectId) or nil
			until not object or object:GetHealth() <= 0
		end

		-- WaitForValidTargetWithinRange(object, range): sleeps until a hostile creature is within range of
		-- the object, or the object is gone (client 0xa07d50, wake test 0xa07c40 walks the object's
		-- sensed objects nearest first). A range below 0 only yields once.
		function nThread.WaitForValidTargetWithinRange(objectId, range)
			range = tonumber(range) or 0
			if range < 0 then
				nThread.Sleep(0)
				return
			end
			-- Checked once a sim step (GetSimTimeDt), not every Lua update: each check is a radius query.
			while true do
				nThread.Sleep(50)
				local object = tonumber(objectId) and nObjectManager.GetObject(objectId) or nil
				if not object then
					return
				end
				local team = object:GetTeam()
				local p = object:GetPosition()
				for _, id in ipairs(nObjectManager.GetObjectsInRadius(p.x, p.y, p.z, range, kType_Creature) or {}) do
					if id ~= objectId and nGameObject.ValidateHostileTarget(team, id) then
						return
					end
				end
			end
		end

		-- Get/SetSimDataAsInt(player, key): whole-number counters kept on the player (client 0xa055c0,
		-- 0xa05620; slot player+0x137c+key*4). The only key is nPlayerSimData.kBeastSentinelRessurections.
		nPlayer = nPlayer or {}
		local playerSimData = {}
		function nPlayer.GetSimDataAsInt(playerId, key)
			local data = playerSimData[tonumber(playerId)]
			return data and data[tonumber(key)] or 0
		end
		function nPlayer.SetSimDataAsInt(playerId, key, value)
			playerId = tonumber(playerId)
			if not playerId then
				return
			end
			playerSimData[playerId] = playerSimData[playerId] or {}
			playerSimData[playerId][tonumber(key) or 0] = math.floor(tonumber(value) or 0)
		end

		-- A delay can come as a table holding the number (Psistorm sets timetohit = { timeToHit }).
		for _, name in ipairs({ "WaitForXSeconds", "WaitUntilTime" }) do
			local wait = nThread[name]
			nThread[name] = function(seconds, ...)
				if type(seconds) == "table" then
					seconds = seconds[1]
				end
				return wait(tonumber(seconds) or 0, ...)
			end
		end

		local transformVector = nMathUtil.TransformVector
		function nMathUtil.TransformVector(x, y, z, orientationX, orientationY, orientationZ, orientationW)
			local orientation = quat.new(orientationW or 1, orientationX or 0, orientationY or 0, orientationZ or 0)
			local result = transformVector(vector(x, y, z), orientation)
			return result.x, result.y, result.z
		end

		-- Locomotion functions take an object, then a position, then anything else.
		-- MoveToPointWhileFacingTarget(id, x, y, z, target) is how Behavior_Strafe and its kin call it;
		-- left out of this list, every strafe ended in a Lua error (156 in one 1-2 run).
		for _, name in ipairs({
			"TeleportObject", "JumpInDirection", "SlideToPoint", "MoveToPointExact", "MoveToCircleEdge",
			"MoveToPointWithinRange", "ApplyExternalVelocity", "TurnToFace", "SetTargetPosition",
			"MoveToPointWhileFacingTarget", "MoveTowardPoint"
		}) do
			local move = Locomotion[name]
			nLocomotion[name] = function(id, x, y, z, ...)
				local object = get(id)
				if object then
					return move(object, vector(x, y, z), ...)
				end
			end
		end
		nGameObject.SetTargetPosition = nLocomotion.SetTargetPosition

		-- nThread.MoveTowardPoint(agent, x, y, z, [distance]) (client 0xa08ea0): walks there and waits for it.
		nThread.MoveTowardPoint = nLocomotion.MoveTowardPoint

		-- nThread.MoveTowardObject(agent, target, [distance, face, flag, timeout, flag800, stuck]) (client
		-- 0xa08fd0): walks at the target and waits until it is within reach (true), or the target is gone or
		-- dead or the timeout ran out (false). The client reads the distance and the timeout as numbers
		-- (none: about 0, and no timeout) and the rest with lua_toboolean, so ability_swipe's 0.9 in the
		-- fourth place is a true `face`. Without the agent or the target it answers false at once.
		local moveTowardObject = Locomotion.MoveTowardObject
		function nThread.MoveTowardObject(agentId, targetId, distance, face, flag, timeout, flag800, stuck)
			local agent, target = get(agentId), get(targetId)
			if not agent or not target then
				return false
			end
			return moveTowardObject(agent, target, tonumber(distance) or 0, face and true or false, flag and true or false,
				tonumber(timeout) or 0, flag800 and true or false, stuck and true or false)
		end

		-- TeleportAndFace(id, x, y, z, dx, dy, dz): the client reads six numbers and turns the last three,
		-- a direction, into the facing (0xa099c0).
		local teleportAndFace = Locomotion.TeleportAndFace
		function nLocomotion.TeleportAndFace(id, x, y, z, dx, dy, dz)
			local object = get(id)
			if object then
				x, y, z = tonumber(x) or 0, tonumber(y) or 0, tonumber(z) or 0
				return teleportAndFace(object, vector(x, y, z), vector(tonumber(dx) or 0, tonumber(dy) or 0, tonumber(dz) or 0))
			end
		end

		-- WaitForFadeOutInXSeconds(id, seconds): a wait while a corpse fades (Behavior_Death, after it adds
		-- the fadeaway effect). The client counts the seconds down on game time, a negative one as 0, and
		-- the fade is the client's own (0xa07bc0, 0x9ffe10).
		function nThread.WaitForFadeOutInXSeconds(id, seconds)
			nThread.WaitForXSeconds(math.max(tonumber(seconds) or 0, 0))
		end

		-- Until the object's jump or slide lands. The client plays it from ObjectJump (JumpArc).
		function nThread.WaitForJumpComplete(id)
			local object = get(id)
			while object and object:IsJumping() do
				nThread.WaitForXSeconds(0.05)
			end
		end

		-- WaitForNearGoal(id, [distance, fraction, timeout, giveUpIfNotCloser]): until the object's walk
		-- comes within distance of its goal (true), or the object is gone or the timeout runs out
		-- (false). The server places the object at once, so it waits on what the client still walks.
		-- The fraction and the give-up flag are left out: a counted walk always gets closer.
		-- It always waits a game step first, as the client's does (0xa08d40 ends in lua_yield, 0x8f3fe0, and
		-- tests at the resume, 0xa08610), also for an object that is gone or already there: Repair's and
		-- ConsumeCorpse's loops have no other wait, and spun the server with a removed agent. The client
		-- wakes a waiting thread once a sim step (0x8f10c0, from the sim update 0x9bf1b0). One Lua update
		-- (about 1 ms) let a ConsumeCorpse eater at a fading corpse plan a walk some 1000 times a second.
		function nThread.WaitForNearGoal(id, distance, fraction, timeout, giveUpIfNotCloser)
			distance = math.max(tonumber(distance) or 0, 0)
			timeout = tonumber(timeout) or -1
			nThread.Sleep(50)
			while true do
				local object = get(id)
				if not object then
					return false
				end
				if object:GetWalkDistanceLeft() <= distance then
					return true
				end
				if timeout > 0 then
					timeout = timeout - 0.05
					if timeout <= 0 then
						return false
					end
				end
				nThread.WaitForXSeconds(0.05)
			end
		end

		function nGameObject.GetModifiedMoveSpeed(id)
			local object = get(id)
			return object and object:GetModifiedMovementSpeed() or 0
		end

		-- GetRecentDamage(id, cap, seconds, [includeAll]): what the object took in the last seconds,
		-- at most cap (RecentDamage).
		function nGameObject.GetRecentDamage(id, cap, seconds, includeAll)
			if not get(id) then
				return 0
			end
			return Game.GetRecentDamage(id, tonumber(cap) or 0, tonumber(seconds) or 0)
		end

		-- The server's navigation mesh has no moving obstacles yet, so there is nothing to cut out.
		function nGameObject.SetNavCollision(id, collides)
		end

		-- The server has no physics bodies either. Creatures have no moving body in the client too,
		-- so IsDynamic is false and scripts skip the push they give loose props.
		nPhysics = nPhysics or {}
		function nPhysics.IsDynamic(id)
			return false
		end
		function nPhysics.AddPhysicsForObject(id)
		end
		function nPhysics.RemovePhysicsForObject(id)
		end
		-- 0xa096a0: an impulse on the object's physics body. The server has none, so nothing moves
		-- (ability_supporthealerbasic pushes a loose prop its shot meets).
		function nPhysics.ApplyImpulse(id, x, y, z)
		end
		-- 0xa00360: the object's position, orientation and velocity go to the clients again (0xa1ff90).
		-- ability_repulsionwave calls it after it has set its wave's velocity.
		function nPhysics.ForceClientUpdate(id)
			local object = get(id)
			if object then
				object:ForceClientUpdate()
			end
		end
		-- 0xa09830 (from x, y, z, direction x, y, z, most): how far along the direction the ground is.
		-- With fewer than six arguments it gives nothing. On a miss the client pushes nothing and still
		-- returns one value, which is its last argument: the most. The server has no ground to hit, so
		-- every ray misses (approximate): the Citadel boss turret's beam then runs its full length.
		function nPhysics.DistanceToTerrain(...)
			local count = select("#", ...)
			if count > 5 then
				return (select(count, ...))
			end
		end
		-- SetObjectAsCollidable(id, collidable): the client takes the object's physics body out of, or
		-- back into, what collides (0xa24400). The server has no bodies, but its shots look for
		-- creatures, so it keeps the answer: a body that is off stops no shot (Behavior_Death at a
		-- death, ability_burrow under ground, ability_stagnantnova).
		function nPhysics.SetObjectAsCollidable(id, collidable)
			local object = get(id)
			-- The ability test's stand-in objects have no such method (script-combat.txt, StagnantNova).
			local set = object and object.SetBodyCollidable
			if set then
				set(object, collidable and true or false)
			end
		end

		-- The server keeps no terrain, so a point is already on the ground.
		function nLocomotion.GetTerrainHeight(x, y, z)
			return tonumber(z) or 0
		end

		-- FindGoodMeleePosition(agent, target): found, x, y, z. The spot touching the target on the
		-- agent's side. Approximate: the client picks it on its navigation mesh, away from others.
		function nLocomotion.FindGoodMeleePosition(agentId, targetId)
			local agent, target = get(agentId), get(targetId)
			if not agent or not target then
				return false, 0, 0, 0
			end

			local from, to = agent:GetPosition(), target:GetPosition()
			local dx, dy = from.x - to.x, from.y - to.y
			local length = math.sqrt(dx * dx + dy * dy)
			if length < 0.001 then
				local facing = target:GetFacing()
				dx, dy, length = facing.x, facing.y, math.sqrt(facing.x * facing.x + facing.y * facing.y)
				if length < 0.001 then
					dx, dy, length = 0, 1, 1
				end
			end

			local reach = agent:GetBodyRadius() + target:GetBodyRadius()
			return true, to.x + dx / length * reach, to.y + dy / length * reach, to.z
		end

		-- The navigation queries ask the level's navmesh (Game.Nav*, game/navigation.h), as the client
		-- asks its copy. Without a mesh each gives what it gave before there was one: every point is
		-- reachable and is its own closest spot.

		-- Whether an agent can get to a point (Chrono Blink, Blitz's strike, fleeing): on the mesh
		-- within 0.01 and on the agent's island (0xa0a450).
		function nLocomotion.IsPositionReachable(agentId, x, y, z)
			local agent = get(agentId)
			if not agent then
				return false
			end
			return Game.NavIsPositionReachable(agent:GetId(), tonumber(x) or 0, tonumber(y) or 0, tonumber(z) or 0)
		end
		nLocomotion.IsPositionReachableExact = nLocomotion.IsPositionReachable

		-- DistanceToObstacle(agent, dx, dy, dz): how far the agent gets along the direction before its
		-- mesh ends (client 0xa0a6e0, a cast of 1000). 0 without the agent.
		function nLocomotion.DistanceToObstacle(agentId, dx, dy, dz)
			local agent = get(agentId)
			if not agent then
				return 0
			end
			return Game.NavDistanceToObstacle(agent:GetId(), tonumber(dx) or 0, tonumber(dy) or 0, tonumber(dz) or 0)
		end

		-- FindBallRollPosition(agent, x, y, z): found, x, y, z. The client rolls along its navigation
		-- mesh toward the point to the last spot it reaches (0xa0a600).
		function nLocomotion.FindBallRollPosition(agentId, x, y, z)
			local agent = get(agentId)
			if not agent then
				return false, 0, 0, 0
			end
			local rx, ry, rz = Game.NavBallRollPosition(agent:GetId(), tonumber(x) or 0, tonumber(y) or 0, tonumber(z) or 0)
			return true, rx, ry, rz
		end

		-- The closest walkable point to a point, as three numbers (global.lua's random point, the
		-- Lightning Tempest, charges, flee): on the mesh's second to last layer (0xa0a2c0). The client
		-- raises an error when there is none; here, as with no mesh, the point is its own.
		function nLocomotion.GetClosestPositionFromPoint(x, y, z)
			local _, cx, cy, cz = Game.NavClosestPosition(0, tonumber(x) or 0, tonumber(y) or 0, tonumber(z) or 0)
			return cx, cy, cz
		end

		-- The same on the agent's own layer (0xa0a1f0; global.lua's random point near an agent, so
		-- wander goals land on the mesh). With no such agent the client asks layer 0.
		function nLocomotion.GetClosestPosition(agentId, x, y, z)
			local agent = get(agentId)
			local _, cx, cy, cz = Game.NavClosestPosition(agent and agent:GetId() or 0xFFFFFFFF, tonumber(x) or 0, tonumber(y) or 0, tonumber(z) or 0)
			return cx, cy, cz
		end

		-- The closest point the agent can walk to (the Beast's OwnerUnreachable condition): three
		-- numbers, on the agent's island (0xa0a540).
		function nLocomotion.GetClosestReachablePosition(agentId, x, y, z)
			local agent = get(agentId)
			x, y, z = tonumber(x) or 0, tonumber(y) or 0, tonumber(z) or 0
			if not agent then
				return x, y, z
			end
			return Game.NavClosestReachablePosition(agent:GetId(), x, y, z)
		end

		-- WalkingDistance(agent, x, y, z): how far the agent walks to the point on the mesh, -1 when it
		-- cannot or it is past 150 (0xa0a970); 0 with no agent.
		function nLocomotion.WalkingDistance(agentId, x, y, z)
			local agent = get(agentId)
			if not agent then
				return 0
			end
			return Game.NavWalkingDistance(agent:GetId(), tonumber(x) or 0, tonumber(y) or 0, tonumber(z) or 0)
		end
	)lua";
}

// Game
namespace Game {
	void Lua::SetGapLogPath(const std::string& path) {
		mGapLogPath = path;
	}

	void Lua::SetTracePath(const std::string& path) {
		mTracePath = path;
	}

	void Lua::Trace(const std::string& line) {
		if (!mTrace.is_open()) {
			mTrace.open(mTracePath, std::ios::app);
		}
		mTrace << GetGame().GetTime() << " " << line << std::endl;
		if (mTraceObserver) {
			mTraceObserver(line);
		}
	}

	void Lua::SetTraceObserver(std::function<void(const std::string&)> observer) {
		mTraceObserver = std::move(observer);
	}

	void Lua::RegisterGameScriptApi() {
		sol::table gameAbility = mState["nAbility"];

		gameAbility["RegisterAbility"] = [this](sol::this_state L, const std::string& name, sol::table ability) {
			if (auto [it, inserted] = mAbilities.try_emplace(utils::hash_id(name)); inserted) {
				ability["id"] = it->first;
				it->second = std::make_shared<Ability>(*this, std::move(ability), name, it->first);
			}
		};

		// Scripts pass either a name or an id that is already hashed.
		const auto preload = [](sol::object asset, sol::variadic_args) -> uint32_t {
			return asset.is<uint32_t>() ? asset.as<uint32_t>() : utils::hash_id(asset.as<std::string>());
		};
		gameAbility["PreloadAnimation"] = preload;
		gameAbility["PreloadAsset"] = preload;
		gameAbility["PreloadModifier"] = preload;

		// Scripts keep an asset as an id and hand it back to the engine.
		sol::table util = mState["nUtil"];
		util["GetAsset"] = preload;

		// The AI's conditions (ConditionRegistry). The client finds the agent from the id GetProperty
		// gets, and reads the gambit it is checking; here that is the condition running now.
		sol::table condition = mState.create_named_table("nCondition");
		condition["RegisterCondition"] = [this](const std::string& name, sol::table definition) {
			mConditions->Register(name, std::move(definition));
		};
		condition["GetProperty"] = [this](sol::this_state L, sol::object, const std::string& name) -> sol::object {
			const auto* property = mConditions->GetProperty(name);
			if (!property) {
				return sol::lua_nil;
			}
			return std::visit([L](const auto& value) -> sol::object {
				using T = std::decay_t<decltype(value)>;
				if constexpr (std::is_same_v<T, std::monostate>) {
					return sol::lua_nil;
				} else {
					return sol::make_object(L, value);
				}
			}, property->value);
		};

		// Aggro, as the client's nGameObject functions (0xa02bb0-0xa030f0) hand it to the agent's AI.
		// Ids may come as nil or an object; anything that is not a number is no object.
		const auto idOf = [](sol::object value) -> uint32_t {
			return value.is<uint32_t>() ? value.as<uint32_t>() : 0u;
		};
		const auto aiOf = [this, idOf](sol::object agentId) -> AI* {
			const auto object = GetGame().GetObjectManager().Get(idOf(agentId));
			return object ? object->GetAI() : nullptr;
		};
		sol::table gameObject = mState["nGameObject"];
		gameObject["AddAggroForObject"] = [aiOf, idOf](sol::object agentId, sol::object sourceId, sol::optional<float> amount, sol::optional<std::string> reason) {
			if (auto* ai = aiOf(agentId); ai && idOf(sourceId) != 0) {
				ai->AddAggro(idOf(sourceId), amount.value_or(0.f), AggroFlags::Script, reason.value_or(""));
			}
		};
		gameObject["GetAggroForObject"] = [aiOf, idOf](sol::object agentId, sol::object sourceId) -> float {
			const auto* ai = aiOf(agentId);
			return ai ? ai->GetAggro(idOf(sourceId)) : 0.f;
		};
		gameObject["AlertObject"] = [aiOf, idOf](sol::object agentId, sol::object sourceId) {
			if (auto* ai = aiOf(agentId); ai && idOf(sourceId) != 0) {
				ai->AlertObject(idOf(sourceId));
			}
		};
		gameObject["IgnoreFirstAggro"] = [aiOf](sol::object agentId) {
			if (auto* ai = aiOf(agentId)) {
				ai->IgnoreFirstAggro();
			}
		};
		// The ability comes as its id or its name.
		gameObject["OverrideFirstAggro"] = [aiOf](sol::object agentId, sol::object ability) {
			auto* ai = aiOf(agentId);
			if (!ai) {
				return;
			}
			if (ability.is<uint32_t>()) {
				ai->OverrideFirstAggro(ability.as<uint32_t>());
			} else if (ability.is<std::string>()) {
				ai->OverrideFirstAggro(utils::hash_id(ability.as<std::string>()));
			}
		};
		gameObject["SetAggroDelegate"] = [aiOf, idOf](sol::object agentId, sol::object delegateId) {
			if (auto* ai = aiOf(agentId)) {
				ai->SetAggroDelegate(idOf(delegateId));
			}
		};
		gameObject["GetAggroDelegate"] = [aiOf](sol::object agentId) -> uint32_t {
			const auto* ai = aiOf(agentId);
			return ai ? ai->GetAggroDelegate() : 0u;
		};
		gameObject["IsStimulusActive"] = [aiOf](sol::object agentId, sol::optional<uint32_t> mask) {
			const auto* ai = aiOf(agentId);
			return ai && ai->IsStimulusActive(mask.value_or(0));
		};

		// The AI's aggro list (AI::GetAggroList). The client reads the agent's list (0x2b0 + 0x228);
		// an object with no AI has none, so its best target is 0 (0xa00d80).
		const auto aggroList = [this](uint32_t agentId) -> std::vector<uint32_t> {
			const auto object = GetGame().GetObjectManager().Get(agentId);
			const auto* ai = object ? object->GetAI() : nullptr;
			return ai ? ai->GetAggroList() : std::vector<uint32_t> {};
		};
		sol::table agent = mState.create_named_table("nAgent");
		// The first entry that may be fought (0x9e3e50): not stealthed, targetable, a combatant and
		// not Intangible. The list's first id may be none of these.
		agent["GetBestTarget"] = [this](uint32_t agentId) -> uint32_t {
			const auto object = GetGame().GetObjectManager().Get(agentId);
			const auto* ai = object ? object->GetAI() : nullptr;
			const auto target = ai ? ai->GetBestTarget() : nullptr;
			return target ? target->GetId() : 0u;
		};
		agent["HasTargetsOnAggroList"] = [aggroList](uint32_t agentId) {
			return !aggroList(agentId).empty();
		};
		agent["GetTargetsOnAggroList"] = [aggroList](uint32_t agentId) {
			return sol::as_table(aggroList(agentId));
		};
		agent["InPerceptionCircle"] = [this](uint32_t agentId, float x, float y, float z, sol::optional<float> radius) {
			const auto object = GetGame().GetObjectManager().Get(agentId);
			const auto* ai = object ? object->GetAI() : nullptr;
			return ai && ai->InPerceptionCircle(glm::vec3(x, y, z), radius.value_or(0.f));
		};

		// 0xa03ea0: the object that owns a trigger volume (the volume's +0x64), 0 for none. A script's volumes
		// are the ones nObjectManager.AttachTriggerVolume and CreateTriggerVolume hand out; an attached one's
		// owner is the object it follows. DNA_Follow asks it for the DNA its volume belongs to.
		gameObject["GetTriggerOwner"] = [this](sol::variadic_args arguments) -> uint32_t {
			const auto* volumes = GetGame().GetTriggerVolumes();
			return volumes ? volumes->OwnerOf(ScriptId(arguments, 0)) : 0u;
		};
		// 0xa03fa0 (the DNA, the object it reached): see Instance::PickUpDna.
		gameObject["DNAPickup"] = [this](sol::variadic_args arguments) {
			GetGame().PickUpDna(ScriptId(arguments, 0), ScriptId(arguments, 1));
		};
		// 0xa03930 (object, descriptors): whether any ability of the object's AI definition (every gambit of
		// every phase) has one of the descriptors (0x9ddd00: the two masks share a bit). ZelemSpecialThree's
		// AllyHasEnergyDamage asks it of its allies. False for an object with no AI definition, as a hero.
		gameObject["HasAbilityWithDescriptor"] = [this](sol::variadic_args arguments) {
			const auto object = GetGame().GetObjectManager().Get(ScriptId(arguments, 0));
			const auto noun = object ? object->GetNoun() : nullptr;
			const auto definition = noun ? noun->GetAIDefinition() : nullptr;
			const uint32_t mask = ScriptId(arguments, 1);
			if (!definition || mask == 0) {
				return false;
			}
			for (const auto& node : definition->GetNodes()) {
				const auto& phase = node.GetPhaseData();
				if (!phase) {
					continue;
				}
				for (const auto& gambit : phase->GetGambit()) {
					const auto ability = gambit.GetAbility() != 0 ? GetAbility(gambit.GetAbility()) : nullptr;
					if (ability && (static_cast<uint32_t>(ability->GetDescriptors()) & mask) != 0) {
						return true;
					}
				}
			}
			return false;
		};

		// The agent whose behavior runs on this thread, else 0 (0xa00390).
		sol::table behaviorTree = mState.create_named_table("nBehaviorTree");
		behaviorTree["GetMyObjectID"] = [this](sol::this_state L) -> uint32_t {
			const auto* thread = GetThread(L);
			if (!thread) {
				return 0;
			}
			const sol::object agent = thread->get_value(BehaviorRunner::agentKey);
			return agent.get_type() == sol::type::number ? agent.as<uint32_t>() : 0;
		};
		// 0xa003d0: the target of the behavior on this thread (its context's +0x14), else 0. The server's
		// behaviors carry no target of their own, so it is the agent's best target (INFERRED); only
		// Behavior_MoveToRange asks, which the server does not run (its own pursuit walks a hero into range).
		behaviorTree["GetTargetObjectID"] = [this](sol::this_state L) -> uint32_t {
			const auto* thread = GetThread(L);
			if (!thread) {
				return 0;
			}
			const sol::object agent = thread->get_value(BehaviorRunner::agentKey);
			const auto object = agent.get_type() == sol::type::number ? GetGame().GetObjectManager().Get(agent.as<uint32_t>()) : nullptr;
			const auto* ai = object ? object->GetAI() : nullptr;
			const auto target = ai ? ai->GetBestTarget() : nullptr;
			return target ? target->GetId() : 0u;
		};
		// The table the steps of the behavior on this thread share, else nil (nThreadData's dataOwner).
		mState["BehaviorRunnerData"] = [this](sol::this_state L) -> sol::object {
			const auto* thread = GetThread(L);
			if (!thread) {
				return sol::make_object(L, sol::lua_nil);
			}
			const sol::object data = thread->get_value(BehaviorRunner::dataKey);
			return data.get_type() == sol::type::table ? data : sol::make_object(L, sol::lua_nil);
		};

		// The director's Lua functions (registered by 0xa05af0) for the level's hordes and boss fight
		// (LevelEncounters). The boss's state (IsBossDead, SetBossId) and kill percent are the level's
		// end's, in levelscriptapi.cpp.
		sol::table director = mState["nGameDirector"].get_or_create<sol::table>();
		const auto encounters = [this] { return GetGame().GetEncounters(); };
		director["ActivateHordeSpawn"] = [encounters](sol::object handle, sol::variadic_args) {
			// 0xa05920 reads the trigger's handle and never the hero after it.
			if (auto* levelEncounters = encounters(); levelEncounters && handle.is<double>()) {
				levelEncounters->ActivateHordeSpawn(static_cast<uint32_t>(std::lround(handle.as<double>())));
			}
		};
		director["IsHordeActive"] = [encounters] {
			const auto* levelEncounters = encounters();
			return levelEncounters && levelEncounters->IsHordeActive();
		};

		sol::table players = mState["nPlayer"].get_or_create<sol::table>();
		// Both take a player index as a number, truncated (0xa054c0 and 0xa05120 read it as
		// lua_tonumber, so anything else is 0, and look it up with 0x9be1b0); no such player gives
		// false and changes nothing.
		const auto playerAt = [this](sol::object index) -> PlayerPtr {
			const auto slot = static_cast<int64_t>(index.is<double>() ? index.as<double>() : 0.0);
			return slot >= 0 && slot < 4 ? GetGame().GetPlayerByIndex(static_cast<uint8_t>(slot)) : nullptr;
		};
		// The player's chain progression against the chain level (0xa054c0), as the client's own
		// tutorial scripts test it with the same LabsPlayer field.
		players["HasBeatenThisLevel"] = [this, playerAt](sol::object index) {
			const auto player = playerAt(index);
			return player && player->HasBeatenLevel(GetGame().GetChainData().GetLevelIndex());
		};
		// The tutorial jobs of 1-3 (CatalystUnlock) and 2-1 (OverdriveUnlock) call these before their last
		// ActivateHordeSpawn, which starts those levels' boss arenas. INFERRED stubs: catalysts and overdrive
		// are not gated yet (PLAN stage 5), so the server only notes the unlock; DropCrystals places nothing.
		players["UnlockCrystals"] = [this, playerAt](sol::object index) {
			const auto player = playerAt(index);
			if (player) {
				player->UnlockCrystals();
			}
			Trace(std::format("CRYSTALS unlocked player={}", player ? static_cast<int>(player->GetId()) : -1));
		};
		players["DropCrystals"] = [this, playerAt](sol::object index) {
			GetGame().DropTutorialCrystals(playerAt(index));
		};
		// The game's own PickUpCrystal ability ends in this: the crystal goes into the player's first free
		// slot, as the server's own pickup puts it there (Instance::PickupCatalyst).
		// It holds only `this` (sol2 shares one destructor among lambdas of one signature, see
		// script-bindings-keep-their-own-destructor), so the player is looked up here.
		players["PickupCrystal"] = [this](sol::object index, sol::object crystal) {
			const auto slot = static_cast<int64_t>(index.is<double>() ? index.as<double>() : 0.0);
			const auto player = slot >= 0 && slot < 4 ? GetGame().GetPlayerByIndex(static_cast<uint8_t>(slot)) : nullptr;
			const auto object = crystal.is<double>() ? GetGame().GetObjectManager().Get(static_cast<uint32_t>(crystal.as<double>())) : nullptr;
			if (player && object && object->GetLootData()) {
				GetGame().PickupCrystalFor(player, object);
			}
		};
		players["UnlockOverdrive"] = [this, playerAt](sol::object index) {
			const auto player = playerAt(index);
			if (player) {
				player->UnlockOverdrive();
			}
			Trace(std::format("OVERDRIVE unlocked player={}", player ? static_cast<int>(player->GetId()) : -1));
		};
		// 0xa04fd0: sets the player's overdrive running (the Overdrive ability calls it 0.3 s in).
		players["StartOverdrive"] = [this, playerAt](sol::object index) {
			GetGame().StartOverdrive(playerAt(index));
		};
		players["UnlockNextAbility"] = [this, playerAt](sol::object index) {
			const auto player = playerAt(index);
			if (!player) {
				Trace("UNLOCK no player");
				return;
			}
			const auto [before, after] = player->UnlockNextAbility();
			Trace(std::format("UNLOCK player={} count={}->{}", player->GetId(), before, after));
		};

		// Graphics states by object id (the obelisks' InteractWithObelisk and InteractHealthObelisk set
		// them). Bound here rather than forwarded in Lua, so the ability check stubs it as an engine
		// function. Their interactable uses are in levelscriptapi.cpp.
		const auto objectOf = [this, idOf](sol::object id) {
			return GetGame().GetObjectManager().Get(idOf(id));
		};
		gameObject["SetGraphicsState"] = [this, objectOf](sol::object id, sol::object state) {
			const auto object = objectOf(id);
			const uint32_t value = state.is<uint32_t>() ? state.as<uint32_t>() : 0;
			if (object && value != 0) {
				GetGame().SendObjectGfxState(object, value);
			}
		};
		// CaptainModifier heals its captain to its raised maximum.
		gameObject["FullHealObject"] = [objectOf](sol::object id) {
			if (const auto object = objectOf(id)) {
				object->SetHealth(object->GetMaxHealth());
			}
		};

		gameObject["MakeElite"] = [this, idOf](sol::object agentId) {
			const auto object = GetGame().GetObjectManager().Get(idOf(agentId));
			if (object) {
				const auto difficulty = std::max<int32_t>(static_cast<int32_t>(GetGame().GetChainData().GetLevelIndex()), 1);
				CaptainAffixes(*this).MakeElite(*object, difficulty);
			}
		};

		sol::table simulator = mState.create_named_table("nGameSimulator");
		simulator["GetGameTime"] = [this]() {
			return GetGame().GetTime() / 1000.0;
		};
		// A chain is the campaign, as opposed to the arena, and immunities only count in one.
		simulator["IsChainGame"] = [] {
			return true;
		};
		// 0xa05d30 -> 0x9bf410, given the player's chain progression: in a chain game with more than one
		// player, a player at least 4 levels ahead of the game's level is a sidekick (the 4 is the client's
		// default at 0x1164b6c). modifier_sidekick gives such a hero 10 % loot find. Alone it is false.
		// INFERRED: that the game's number compared (game +8) counts levels as the progression does.
		simulator["IsGameSidekicking"] = [this](sol::variadic_args arguments) {
			const uint32_t index = arguments.size() > 0 && arguments[0].is<uint32_t>() ? arguments[0].as<uint32_t>() : 0xFFu;
			const auto player = index < 4 ? GetGame().GetPlayerByIndex(static_cast<uint8_t>(index)) : nullptr;
			if (!player) {
				return false;
			}
			size_t players = 0;
			for (uint8_t slot = 0; slot < 4; ++slot) {
				players += GetGame().GetPlayerByIndex(slot) ? 1 : 0;
			}
			constexpr int64_t sidekickLevelMargin = 4;
			return players > 1 &&
				static_cast<int64_t>(GetGame().GetChainData().GetLevelIndex()) <= static_cast<int64_t>(player->GetChainProgression()) - sidekickLevelMargin;
		};
		// StartCinematic(seconds, x, y, z, radius) (client 0xa0c670 -> 0x6a2250): the camera's part of a
		// boss's first aggro (ability_firstaggro_zelemboss and seven more: the animation's time, a point
		// beside the boss, cinematicRadius). It answers nothing, and the scripts go on by themselves: they
		// hide the boss, wait, show it for its beam-in and wait again. The cinematic is not sent yet (what
		// 0x6a2250 tells the clients is not known), so the camera stays with the heroes. Missing, the call
		// ended each of those scripts in a Lua error before the boss was hidden, and no intro played.
		simulator["StartCinematic"] = [this](sol::variadic_args values) {
			const auto number = [&values](size_t index) {
				return index < values.size() && values[index].get_type() == sol::type::number ? values[index].as<float>() : 0.f;
			};
			Trace(std::format("CINEMATIC seconds={:.2f} at={:.1f},{:.1f},{:.1f} radius={:.1f} (not sent)", number(0), number(1), number(2),
				number(3), number(4)));
		};

		// Scripts run both in the client and here, and take the server's branch on false.
		sol::table scenarioManager = mState.create_named_table("nScenarioManager");
		scenarioManager["GetIsClient"] = [] {
			return false;
		};

		sol::table bitOperations = mState.create_named_table("nBit");
		bitOperations["Or"] = [](sol::variadic_args values) {
			uint32_t result = 0;
			for (uint32_t value : values) {
				result |= value;
			}
			return result;
		};
		bitOperations["And"] = [](sol::variadic_args values) {
			uint32_t result = 0xFFFFFFFF;
			for (uint32_t value : values) {
				result &= value;
			}
			return result;
		};

		mState["ReadGameScript"] = [](const std::string& path) {
			return ScriptSource::Read(path);
		};

		// The path as it is on disk, whatever the case it is asked in, or nil.
		mState["FindGameFile"] = [](const std::string& path) -> sol::optional<std::string> {
			auto found = utils::find_path_ignoring_case(path);
			if (found.empty()) {
				return sol::nullopt;
			}
			return found.generic_string();
		};

		// In C++ because Lua's own formatting cannot hold a hash this large on Windows.
		mState["HashedScriptName"] = [](const std::string& name) {
			return std::format("0x{:08X}", utils::hash_id(name));
		};

		// sol2 names a lambda's metatable by its function and signature only, so two bindings with one
		// signature in one function share a destructor: the first one registered runs on both. Record
		// held two shared_ptrs and ScriptTrace holds `this`, so closing the state read past the end of
		// ScriptTrace's block and freed garbage (the lua_close crash). Bindings capture only `this`, and
		// the script-bindings-keep-their-own-destructor self-check finds a pair that would clash.
		mGapLog = std::make_unique<std::ofstream>(mGapLogPath, std::ios::app);
		mGaps = std::make_unique<ScriptGaps>(*mGapLog);
		sol::table scriptGaps = mState.create_named_table("ScriptGaps");
		scriptGaps["Record"] = [this](const std::string& name) {
			mGaps->Record(name);
		};

		// The cast's agent hears the events sent to it while it runs (see AbilityEventDelivery).
		mState["WatchCastEnd"] = [this](sol::this_state L, sol::table context, uint32_t agent) {
			if (auto thread = GetThread(L)) {
				thread->mCastContext = sol::main_table(context);
				mRunningCasts.Add(agent, thread);
			}
		};

		// nAbility.ReleaseAgent of a player's request cast: the type-4 release (Instance::ReleaseHeroRequest).
		mState["ReleaseHeroRequest"] = [this](uint32_t objectId, uint8_t sync, sol::optional<std::string> cause) {
			mGame.ReleaseHeroRequest(objectId, sync, cause.value_or("script"));
		};

		mState["ScriptTrace"] = [this](const std::string& line) {
			Trace(line);
		};

		sol::table modifierEngine = mState.create_named_table("ModifierEngine");
		modifierEngine["AttributeFromScript"] = [](uint8_t attribute) {
			return AttributeFromScript(attribute);
		};
		modifierEngine["SendEvent"] = [this](uint32_t agent, uint32_t eventType) {
			GetGame().SendAbilityEvent(agent, AbilityEvent(static_cast<AbilityEventType>(eventType)));
		};
		modifierEngine["Request"] = [this](sol::table context, sol::table settings, uint32_t agent, uint32_t initiator) {
			ModifierSpec spec;
			spec.guid = settings["guid"];
			spec.maxStackCount = static_cast<uint32_t>(settings.get<double>("maxStackCount"));
			spec.activation = static_cast<ActivationType>(settings.get<uint8_t>("activation"));
			spec.deactivation = static_cast<DeactivationType>(settings.get<uint8_t>("deactivation"));
			spec.bound = settings["bound"];
			spec.finishOnDeath = settings.get_or("finishOnDeath", false);

			const auto& objects = GetGame().GetObjectManager();
			const auto target = objects.Get(agent);
			const auto source = objects.Get(initiator);

			ModifierDurationRules rules;
			rules.isBuff = settings["isBuff"];
			rules.isDebuff = settings["isDebuff"];
			rules.isDoT = settings["isDoT"];
			rules.isCrowdControl = settings["isCrowdControl"];
			rules.buffIncrease = source ? source->GetAttributeValue(AttributeType::BuffDuration) : 0.f;
			rules.debuffReduction = target ? target->GetAttributeValue(AttributeType::DebuffDuration) : 0.f;
			rules.dotReduction = target ? target->GetAttributeValue(AttributeType::DoTDurationDecrease) : 0.f;
			rules.crowdControlReduction = target ? target->GetAttributeValue(AttributeType::CrowdControlDurationDecrease) : 0.f;

			return GetGame().GetModifiers().Request(spec, rules, settings.get<float>("seconds"), agent, initiator, std::move(context));
		};
		// Scripts turn percentages into ratings with this, so it follows the level being played.
		sol::table tuning = mState["nTuning"];
		tuning["DefenseRatingPerPercent"] = [this]() {
			return DifficultyTuning::Game().GetRatingConversion(GetGame().GetChainData().GetLevelIndex());
		};
		// The client has one function under both names (0xa06f40, registered twice at 0xa07040): the
		// LightningRogue passive turns its crit percent into rating with it.
		tuning["CriticalRatingPerCritPercent"] = tuning["DefenseRatingPerPercent"];
		// 0xa06fa0: the first number of CrystalTuning.CrystalTuning, which the game file names
		// threeInARowBonusPercent (INFERRED: that the record's first field is the file's first). The crystal
		// scripts read it for their tooltip (GetCrystalBonus). 0 without the file.
		tuning["CrystalBonus"] = [] {
			const auto data = LootTables::Get();
			return data ? data->crystals.threeInARowBonusPercent : 0.f;
		};
		tuning["DodgePercentCap"] = [] { return MagicNumbers::Game().dodgePercentCap; };
		tuning["ResistPercentCap"] = [] { return MagicNumbers::Game().resistPercentCap; };
		// The level's factor on an enemy's health (client 0xa044d0 -> 0x9e2430). The CitadelBasicShield
		// passive sizes its shields by it, and objective_HugeDamage its damage threshold (35 x it).
		sol::table attribute = mState["nAttribute"].get_or_create<sol::table>();
		attribute["GetHealthMultiplierForDifficulty"] = [this]() {
			const auto& chain = GetGame().GetChainData();
			return NpcScaling::HealthMultiplier(DifficultyTuning::Game(), chain.GetLevelIndex(), chain.GetStarLevel());
		};

		modifierEngine["AdoptThread"] = [this](sol::this_state L, uint32_t id) {
			const auto thread = GetThread(L);
			return thread && GetGame().GetModifiers().AdoptThread(id, TrackThread(thread));
		};
		modifierEngine["GetContext"] = [this](sol::this_state L, uint32_t id) {
			return GetGame().GetModifiers().GetContext(id, L);
		};
		modifierEngine["GetStackCount"] = [this](uint32_t id) {
			const auto instance = GetGame().GetModifiers().GetManager().Get(id);
			return instance ? instance->stackCount : 0;
		};
		modifierEngine["SetStackCount"] = [this](uint32_t id, uint32_t count) {
			GetGame().GetModifiers().SetStackCount(id, count);
		};
		modifierEngine["ResetDuration"] = [this](uint32_t id) {
			GetGame().GetModifiers().ResetDuration(id);
		};
		modifierEngine["GetRemainingSeconds"] = [this](uint32_t id) {
			return GetGame().GetModifiers().GetManager().GetRemainingMs(id, GetGame().GetTime()) / 1000.0;
		};
		modifierEngine["MarkForDelete"] = [this](uint32_t id) {
			GetGame().GetModifiers().MarkForDelete(id);
		};
		modifierEngine["GetFirst"] = [this](uint32_t agent, uint32_t guid) -> uint32_t {
			const auto instance = GetGame().GetModifiers().GetManager().FindFirst(agent, guid);
			return instance ? instance->id : 0;
		};
		modifierEngine["GetAll"] = [this](uint32_t agent) {
			return sol::as_table(GetGame().GetModifiers().GetManager().GetAll(agent));
		};
		modifierEngine["AddAttributeChange"] = [this](uint32_t object, uint8_t attribute, float value, uint8_t op, uint32_t id) {
			return GetGame().GetModifiers().AddAttributeChange(object, AttributeFromScript(attribute), value, static_cast<AttributeOp>(op), id);
		};
		modifierEngine["RemoveAttributeChange"] = [this](uint32_t object, uint32_t handle, uint32_t id) {
			GetGame().GetModifiers().RemoveAttributeChange(object, handle, id);
		};

		LoadBuffer(setupApi);
		LoadBuffer(castApi);
		RegisterEvent();
		LoadBuffer(objectApi);
		LoadBuffer(modifierApi);
		LoadBuffer(vectorApi);
		RegisterLevelScriptApi();
		LoadBuffer(watchApi);
		if (!Config::GetBool(ConfigKey::CONFIG_LATE_SCRIPT_FUNCTIONS)) {
			LoadBuffer(lateFunctionsOff);
		}
	}
}
