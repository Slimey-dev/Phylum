
// Include
#include "modifiersystem.h"

#include "actionevents.h"
#include "deathrules.h"
#include "instance.h"
#include "lua.h"
#include "object.h"
#include "objectmanager.h"

#include "utils/functions.h"

#include <algorithm>

// Game
namespace Game {
	namespace {
		// A tick that returns ends a modifier with no duration that is not bound to its agent's
		// life (scripts that stay on end their tick in WaitForever). One more: the hero's deploy
		// bonus waits out the gear's invincibility time (DeployBonusInvincibilityTime, 0 without
		// gear) and returns, and its Deactivate takes the Immune and the shield off. It is
		// OnAgentDeath, but held on until death it would leave every swapped-in hero immune.
		// Blitz's Plasma Wreath is the same: its tick returns once the last orb has struck, and its
		// Deactivate takes the bubble off. Held on, the wreath stayed until the hero died. Ranks 1-6
		// have no duration at all, so the returned tick is the only end it has.
		// The client never ends a modifier on a returned tick (0x8f0fb0), so this is the server's.
		// Not a general rule: most heroes' passives also have no duration, are OnAgentDeath and
		// let their tick return, and must stay on.
		constexpr uint32_t kDeployBonus = utils::hash_id("Deploy_BonusModifier");
		constexpr uint32_t kPlasmaWreath = utils::hash_id("LightningRogueSupportModifier");

		bool EndsWithTick(const ModifierSpec& spec) {
			if (spec.guid == kDeployBonus || (spec.guid == kPlasmaWreath && spec.durationMs == 0)) {
				return true;
			}
			return spec.durationMs == 0 && spec.deactivation == DeactivationType::Default;
		}
	}

	ModifierSystem::ModifierSystem(Instance& game) : mGame(game) {}

	uint32_t ModifierSystem::Request(const ModifierSpec& spec, const ModifierDurationRules& rules, float seconds, uint32_t agent, uint32_t initiator, sol::table context) {
		using Action = ModifierDecision::Action;

		// A deactivate script can ask for a modifier on an agent that is on its way out.
		const auto object = mGame.GetObjectManager().Get(agent);
		if (!object || object->IsMarkedForDeletion()) {
			return 0;
		}
		// One that ends with its agent's death is not started on a corpse (CorpseRefusesModifier, INFERRED).
		// A hero's ability hits first and asks for its debuffs after (PointBlankAoE and the others): the
		// killing blow had killed the target, whose OnAgentDeath modifiers OnObjectDeath had already ended,
		// and its debuffs then ran their full time on the body (Death's Embrace's fear walked it for 5 s; 139
		// on 98 bodies in play test 5). The ones meant for the dead (BeingRepairedModifier, modifier_resurrect,
		// BeingConsumedModifier: OnAgentDestroyed) and the ones that finish on death (knockbacks, pulls,
		// resurrects) still start. INFERRED: native RequestModifier (0xa65600 -> 0x9e16c0 -> 0x9e0fb0) has no
		// health test; this stands in for EA's death timing, which the client cannot show.
		if (object->HasCombatantData() && object->GetHealth() <= 0 &&
			CorpseRefusesModifier(spec.deactivation == DeactivationType::OnAgentDeath, spec.finishOnDeath)) {
			Trace("refused-dead", spec.guid, 0, agent, initiator);
			return 0;
		}

		const auto duration = ResolveModifierDuration(seconds, rules);
		if (!duration) {
			Trace("resisted", spec.guid, 0, agent, initiator);
			return 0;
		}

		auto resolved = spec;
		resolved.durationMs = *duration;

		const auto decision = mManager.Request(resolved, agent, initiator, mGame.GetTime());
		switch (decision.action) {
			case Action::Refused:
				Trace("refused", spec.guid, decision.id, agent, initiator);
				return 0;

			case Action::Refreshed:
				Trace("refreshed", spec.guid, decision.id, agent, initiator);
				SendUpdated(decision.id, true);
				return decision.id;

			case Action::Stacked:
				Trace("stacked", spec.guid, decision.id, agent, initiator);
				Stack(decision.id);
				return decision.id;

			case Action::Replaced:
				Finish(decision.replacedId);
				[[fallthrough]];

			case Action::Created:
				Trace("started", spec.guid, decision.id, agent, initiator);
				Start(decision.id, std::move(context));
				return decision.id;
		}
		return 0;
	}

	void ModifierSystem::Update() {
		for (uint32_t id : mManager.GetFinished(mGame.GetTime())) {
			Finish(id);
		}
	}

	void ModifierSystem::OnAgentDeath(uint32_t agent) {
		for (uint32_t id : mManager.GetAll(agent)) {
			if (mManager.Get(id)->spec.deactivation == DeactivationType::OnAgentDeath) {
				mManager.MarkForDelete(id);
			}
		}
	}

	void ModifierSystem::OnAgentDestroyed(uint32_t agent) {
		EndAll(agent);
	}

	void ModifierSystem::EndAll(uint32_t agent) {
		for (uint32_t id : mManager.GetAll(agent)) {
			Finish(id);
		}
	}

	void ModifierSystem::MarkForDelete(uint32_t id) {
		mManager.MarkForDelete(id);
	}

	bool ModifierSystem::IsRunning(uint32_t id) const {
		return mManager.Get(id) != nullptr;
	}

	bool ModifierSystem::AdoptThread(uint32_t id, uint64_t ticket) {
		const auto it = mRuns.find(id);
		if (it == mRuns.end() || ticket == 0) {
			return false;
		}
		it->second.children.push_back(ticket);
		return true;
	}

	void ModifierSystem::ResetDuration(uint32_t id) {
		mManager.ResetDuration(id, mGame.GetTime());
		SendUpdated(id, true);
	}

	void ModifierSystem::SetStackCount(uint32_t id, uint32_t count) {
		mManager.SetStackCount(id, count);
		SendUpdated(id, false);
	}

	uint32_t ModifierSystem::AddAttributeChange(uint32_t object, uint8_t attribute, float value, AttributeOp op, uint32_t id) {
		const auto target = mGame.GetObjectManager().Get(object);
		if (!target) {
			return 0;
		}

		const auto handle = target->AddAttributeChange(attribute, value, op);

		// A modifier takes its changes with it when it ends, even if its script never does.
		if (auto it = mRuns.find(id); it != mRuns.end()) {
			it->second.changes.push_back({ target, handle });
		}
		return handle;
	}

	void ModifierSystem::RemoveAttributeChange(uint32_t object, uint32_t handle, uint32_t id) {
		const auto target = mGame.GetObjectManager().Get(object);
		if (!target) {
			return;
		}

		target->RemoveAttributeChange(handle);

		if (auto it = mRuns.find(id); it != mRuns.end()) {
			std::erase_if(it->second.changes, [&target, handle](const auto& change) {
				return change.object.lock() == target && change.handle == handle;
			});
		}
	}

	const ModifierManager& ModifierSystem::GetManager() const {
		return mManager;
	}

	sol::object ModifierSystem::GetContext(uint32_t id, sol::this_state L) const {
		if (const auto it = mRuns.find(id); it != mRuns.end()) {
			return sol::make_object(L, it->second.context);
		}
		return sol::make_object(L, sol::lua_nil);
	}

	void ModifierSystem::Start(uint32_t id, sol::table context) {
		// The modifier this one replaced can end it from its deactivate script.
		const auto instance = mManager.Get(id);
		if (!instance) {
			return;
		}

		// Abilities have instance numbers too, and they can equal this id.
		context["instanceId"] = id;
		context["modifierId"] = id;
		context["endsWithTick"] = EndsWithTick(instance->spec);
		mRuns[id].context = sol::main_table(context);

		if (const auto object = mGame.GetObjectManager().Get(instance->agent)) {
			mGame.SendModifierCreated(object, *instance);
		}

		// The thread stays with the modifier, because most ticks wait until they are stopped.
		auto& lua = mGame.GetLua();
		auto thread = lua.SpawnThread();

		mRuns[id].ticket = lua.TrackThread(thread);

		// Start waits one update before Tick (as the client does), so a Tick that dies before it
		// first waits fails on the next resume; that still counts as dying at start.
		thread->on_next_resume_failure([this, id] {
			if (const auto running = mManager.Get(id)) {
				Trace("failed", running->spec.guid, id, running->agent, running->initiator);
				mManager.MarkForDelete(id);
			}
		});

		sol::state_view state(lua.GetState());
		const bool started = thread->call<void>(state["ModifierApi"]["Start"], context);

		// A script that dies at start would otherwise hold the modifier, doing nothing, for its
		// whole duration. It ends at the next update, so deactivate can undo what activate did.
		// Only the start is covered: a script that fails later, after waiting, keeps its duration.
		// Looked up again, because the script may already have ended it.
		if (const auto running = mManager.Get(id); running && !started) {
			Trace("failed", running->spec.guid, id, running->agent, running->initiator);
			mManager.MarkForDelete(id);
		}
	}

	void ModifierSystem::Stack(uint32_t id) {
		const auto it = mRuns.find(id);
		if (it == mRuns.end()) {
			return;
		}

		// A script that handles the event counts for itself, and most keep to the limit that way.
		if (!CallScript("Stack", sol::table(it->second.context))) {
			const auto instance = mManager.Get(id);
			mManager.SetStackCount(id, instance->stackCount + 1);
			ResetDuration(id);
		}
	}

	void ModifierSystem::Finish(uint32_t id) {
		// A deactivate script can end its own modifier again (an event it raises, its agent's death).
		if (!mFinishing.insert(id).second) {
			return;
		}
		struct Done {
			std::unordered_set<uint32_t>& finishing;
			uint32_t id;
			~Done() { finishing.erase(id); }
		} done { mFinishing, id };

		const auto it = mRuns.find(id);
		if (it == mRuns.end()) {
			mManager.Remove(id);
			return;
		}

		// A deactivate script that asks for this modifier again must not find the one that is ending.
		mManager.MarkForDelete(id);

		// Moved out first: deactivate scripts can request and end other modifiers.
		auto run = std::move(it->second);
		mRuns.erase(it);

		// Threads that have already finished have given their tickets back, so stopping them does nothing.
		auto& lua = mGame.GetLua();
		lua.StopThread(run.ticket);
		for (const auto child : run.children) {
			lua.StopThread(child);
		}

		const auto instance = mManager.Get(id);
		const auto agent = instance ? instance->agent : 0;
		const auto guid = instance ? instance->spec.guid : 0;
		Trace("ended", guid, id, agent, instance ? instance->initiator : 0);

		// Kept while deactivating, so the script finds its context and can take off its own changes.
		// Anything it adds then ends with it too, though no game script does that.
		auto& ending = mRuns[id];
		ending.context = run.context;
		ending.changes = std::move(run.changes);
		CallScript("Stop", sol::table(run.context));

		for (const auto& change : mRuns[id].changes) {
			if (const auto object = change.object.lock()) {
				object->RemoveAttributeChange(change.handle);
			}
		}
		mRuns.erase(id);

		const auto object = mGame.GetObjectManager().Get(agent);
		if (object) {
			mGame.SendModifierDeleted(object, id);
		}
		mManager.Remove(id);

		// Last, as in the client (0x9e11f0 raises it at 0x9e1261 after the modifier has left the
		// agent), and only when no other modifier of that GUID is left. An agent on its way out
		// hears nothing: its other modifiers are ending with it.
		// One marked to end still counts: it sends the event itself when it goes, so two of a GUID
		// ending in one frame send it once.
		if (object && !object->IsMarkedForDeletion() && !mManager.HasAny(agent, guid)) {
			if (auto events = mGame.GetActionEvents()) {
				events->LostModifierOfType(agent, guid);
			}
		}
	}

	void ModifierSystem::DeliverEvent(uint32_t agent, const sol::table& data) {
		const auto type = data.get_or<uint32_t>("eventType", 0);

		// A copy of the ids, because handlers can start and end modifiers.
		for (const uint32_t id : mManager.GetAll(agent)) {
			const auto it = mRuns.find(id);
			if (it == mRuns.end()) {
				continue;
			}

			// The same test ModifierApi.HandleEvent makes, here so a modifier that doesn't listen costs
			// no Lua thread. Read on every event, because a script can change its handledEvents.
			sol::table context(it->second.context);
			if (!Listens(context, type)) {
				continue;
			}

			CallScript("HandleEvent", context, data);
			if (context.get_or("endsByEvent", false)) {
				EndByEvent(id);
			}
		}
	}

	bool ModifierSystem::HasModifiers(uint32_t agent) const {
		return mManager.HasAny(agent);
	}

	bool ModifierSystem::Listens(const sol::table& context, uint32_t type) {
		const sol::optional<sol::table> script = context["ability"];
		if (!script || type == 0) {
			return false;
		}

		// nBit works on doubles, so a flag set can come back negative; the low 32 bits are the flags.
		const auto flags = static_cast<uint32_t>(static_cast<int64_t>(script->get_or<double>("handledEvents", 0)));
		return (flags & type) != 0;
	}

	void ModifierSystem::EndByEvent(uint32_t id) {
		const auto it = mRuns.find(id);
		if (it == mRuns.end()) {
			return;
		}

		// Already ending (deferred, or inside its own Deactivate): ending it again would run Deactivate
		// and send ModifierDeleted twice.
		const auto instance = mManager.Get(id);
		if (!instance || instance->markedForDelete) {
			return;
		}
		Trace("ending-on-event", instance->spec.guid, id, instance->agent, instance->initiator);

		// A thread cannot be stopped while it runs, so a modifier that sent the event to its own
		// agent ends at the next update instead, as the client defers an instance it is inside
		// (0x9dea20 sets +0x165). Otherwise it ends now (0x9e11f0).
		const auto& lua = mGame.GetLua();
		bool running = lua.IsThreadExecuting(it->second.ticket);
		for (const auto child : it->second.children) {
			running = running || lua.IsThreadExecuting(child);
		}

		if (running) {
			mManager.MarkForDelete(id);
		} else {
			Finish(id);
		}
	}

	bool ModifierSystem::CallScript(const char* function, sol::table context, sol::object argument) {
		auto& lua = mGame.GetLua();

		sol::state_view state(lua.GetState());
		sol::function script = state["ModifierApi"][function];

		// The result travels through the context, because the thread may yield or go back to the pool.
		context["handled"] = false;
		lua.SpawnThread()->call<void>(script, context, argument);
		return context.get_or("handled", false);
	}

	void ModifierSystem::Trace(const char* what, uint32_t guid, uint32_t id, uint32_t agent, uint32_t initiator) {
		mGame.GetLua().Trace(std::string("MODIFIER ") + what + " guid=" + std::to_string(guid) + " id=" + std::to_string(id) +
			" agent=" + std::to_string(agent) + " initiator=" + std::to_string(initiator));
	}

	void ModifierSystem::SendUpdated(uint32_t id, bool restarted) {
		const auto instance = mManager.Get(id);
		if (!instance) {
			return;
		}

		if (const auto object = mGame.GetObjectManager().Get(instance->agent)) {
			mGame.SendModifierUpdated(object, *instance, restarted);
		}
	}
}
