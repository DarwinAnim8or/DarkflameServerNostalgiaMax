#include "SpeedBehavior.h"

#include "ControllablePhysicsComponent.h"
#include "BehaviorContext.h"
#include "BehaviorBranchContext.h"
#include "EntityManager.h"
#include "dLogger.h"
#include "GameMessages.h"
#include "RenderComponent.h"
#include "CDClientDatabase.h"

// Alpha SpeedBehavior::cast (0x00a37e90): run_speed is an absolute run speed (500 = normal) sent as SetSkillRunSpeed;
// the client's ControllablePhys stores run_speed / 500 as its speed scale (+0xb0), which is the second float of the
// component's speed block, i.e. our speed multiplier. No bits cross the wire.

LWOOBJID SpeedBehavior::GetSubject(BehaviorContext* context, const BehaviorBranchContext& branch) const
{
	// With no target (item buffs, consumables) the alpha casts on the player itself.
	if (m_AffectsCaster || branch.target == LWOOBJID_EMPTY)
	{
		return context->caster;
	}

	return branch.target;
}

void SpeedBehavior::Apply(const LWOOBJID subject, const float sign) const
{
	auto* target = EntityManager::Instance()->GetEntity(subject);

	if (target == nullptr)
	{
		return;
	}

	auto* controllablePhysicsComponent = target->GetComponent<ControllablePhysicsComponent>();

	if (controllablePhysicsComponent == nullptr)
	{
		return;
	}

	const auto current = controllablePhysicsComponent->GetSpeedMultiplier();

	const auto multiplier = current + sign * ((m_RunSpeed - 500.0f) / 500.0f);

	controllablePhysicsComponent->SetSpeedMultiplier(multiplier);

	EntityManager::Instance()->SerializeEntity(target);

	// The client runs on the speed SetSkillRunSpeed gave it (ControllablePhys +0x1b4), which serialization does not
	// reset, so send the absolute speed on every change, as the alpha's own cast and uncast do.
	GameMessages::SendSetSkillRunSpeed(subject, static_cast<int32_t>(multiplier * 500.0f + 0.5f), subject);

	// The boost's effect (Quicksicle: getspeed, an "onhit" effect) is stopped with the speed.
	if (sign < 0.0f && !m_FxName.empty())
	{
		auto* renderComponent = target->GetComponent<RenderComponent>();

		if (renderComponent != nullptr)
		{
			renderComponent->StopEffect(m_FxName);
		}
		else
		{
			GameMessages::SendStopFXEffect(target, true, m_FxName);
		}
	}
}

void SpeedBehavior::Handle(BehaviorContext* context, RakNet::BitStream* bitStream, BehaviorBranchContext branch) 
{
	if (m_RunSpeed == 500.0f)
	{
		return;
	}

	branch.target = GetSubject(context, branch);

	if (context->unmanaged)
	{
		// Item buffs run in a throwaway context with no duration and are removed by UnCast when the item comes off.
		if (branch.duration <= 0.0f)
		{
			Apply(branch.target, 1.0f);
			return;
		}

		// Timed boosts from a throwaway context (ground powerups: Speed Boost Powerup = Duration 10s -> Speed) have
		// no context to time them out, so the target times them. Picking up another while one runs only restarts
		// the clock instead of stacking a second boost on top.
		auto* target = EntityManager::Instance()->GetEntity(branch.target);
		if (target == nullptr)
		{
			return;
		}

		const auto key = std::make_pair(branch.target, m_behaviorId);
		auto& generation = s_TimedBoosts[key];
		const bool alreadyActive = generation != 0;
		const auto myGeneration = ++generation;

		if (!alreadyActive)
		{
			Apply(branch.target, 1.0f);
		}

		const auto subject = branch.target;
		target->AddCallbackTimer(branch.duration, [this, key, subject, myGeneration]() {
			const auto it = s_TimedBoosts.find(key);
			if (it == s_TimedBoosts.end() || it->second != myGeneration) return; // refreshed by a later pickup

			s_TimedBoosts.erase(it);
			Apply(subject, -1.0f);
		});

		return;
	}

	Apply(branch.target, 1.0f);

	if (branch.duration > 0.0f)
	{
		context->RegisterTimerBehavior(this, branch);
	}
	else if (branch.start > 0)
	{
		context->RegisterEndBehavior(this, branch);
	}
}

std::map<std::pair<LWOOBJID, uint32_t>, uint32_t> SpeedBehavior::s_TimedBoosts = {};

void SpeedBehavior::Calculate(BehaviorContext* context, RakNet::BitStream* bitStream, BehaviorBranchContext branch)
{
	Handle(context, bitStream, branch);

	// Server casts (consumables) are not cast on the client, so it does not play the effect itself.
	if (m_RunSpeed != 500.0f && !m_FxName.empty())
	{
		PlayFx(u"onhit", GetSubject(context, branch));
	}
}

void SpeedBehavior::UnCast(BehaviorContext* context, BehaviorBranchContext branch)
{
	if (m_RunSpeed == 500.0f)
	{
		return;
	}

	Apply(GetSubject(context, branch), -1.0f);
}

void SpeedBehavior::Timer(BehaviorContext* context, BehaviorBranchContext branch, LWOOBJID second) 
{
	Apply(branch.target, -1.0f);
}

void SpeedBehavior::End(BehaviorContext* context, BehaviorBranchContext branch, LWOOBJID second) 
{
	Apply(branch.target, -1.0f);
}

void SpeedBehavior::Load() 
{
	// Values under 500 are slows (Siege Slow 350, the charge-up walk 133), so they are kept.
	m_RunSpeed = GetFloat("run_speed", 500.0f);

	if (m_RunSpeed <= 0.0f)
	{
		m_RunSpeed = 500.0f;
	}

	m_AffectsCaster = GetBoolean("affects_caster");

	if (m_effectId != 0)
	{
		auto result = CDClientDatabase::ExecuteQuery("SELECT effectName FROM BehaviorEffect WHERE effectType = 'onhit' AND effectID = " + std::to_string(m_effectId) + ";");

		if (!result.eof() && !result.fieldIsNull(0))
		{
			m_FxName = result.getStringField(0);
		}

		result.finalize();
	}
}
