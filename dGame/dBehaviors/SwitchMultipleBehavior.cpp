#include "SwitchMultipleBehavior.h"

#include <sstream>
#include <algorithm>

#include "BehaviorBranchContext.h"
#include "BehaviorContext.h"
#include "CDActivitiesTable.h"
#include "Game.h"
#include "dLogger.h"
#include "EntityManager.h"


// Alpha SwitchMultipleBehavior::cast (0x00a3f760): the value is the caster-target distance (an f32 on the wire) when
// distance_to_target is set, otherwise the charge time (no bits). The chosen child is the
// first child (by ascending "value N") whose threshold is >= the value, or the last child when the value is above
// every threshold (the loop assigns the child before comparing).
Behavior* SwitchMultipleBehavior::Pick(const float value) const
{
	Behavior* chosen = nullptr;

	for (const auto& entry : this->m_behaviors) // sorted by threshold in Load
	{
		chosen = entry.second;

		if (value <= entry.first) break;
	}

	return chosen;
}

void SwitchMultipleBehavior::Handle(BehaviorContext* context, RakNet::BitStream* bit_stream, BehaviorBranchContext branch)
{
	if (this->m_behaviors.empty()) return;

	float value = 0;

	if (this->m_distanceToTarget)
	{
		bit_stream->Read(value);
	}
	else if (this->m_chargeTime)
	{
		value = branch.chargeTime;
	}

	auto* behavior = Pick(value);

	if (behavior != nullptr)
	{
		behavior->Handle(context, bit_stream, branch);
	}
}

void SwitchMultipleBehavior::Calculate(BehaviorContext* context, RakNet::BitStream* bit_stream, BehaviorBranchContext branch)
{
	if (this->m_behaviors.empty()) return;

	float value = 0;

	if (this->m_distanceToTarget)
	{
		auto* self = EntityManager::Instance()->GetEntity(context->caster);
		auto* target = EntityManager::Instance()->GetEntity(branch.target);

		if (self != nullptr && target != nullptr)
		{
			value = Vector3::Distance(self->GetPosition(), target->GetPosition());
		}

		bit_stream->Write(value);
	}
	else if (this->m_chargeTime)
	{
		value = branch.chargeTime;
	}

	auto* behavior = Pick(value);

	if (behavior != nullptr)
	{
		behavior->Calculate(context, bit_stream, branch);
	}
}

void SwitchMultipleBehavior::Load()
{
	const auto b = std::to_string(this->m_behaviorId);
	std::stringstream query;
	query << "SELECT replace(bP1.parameterID, 'behavior ', '') as key, bP1.value as behavior, "
		<< "(select bP2.value FROM BehaviorParameter bP2 WHERE bP2.behaviorID = " << b << " AND bP2.parameterID LIKE 'value %' "
		<< "AND replace(bP1.parameterID, 'behavior ', '') = replace(bP2.parameterID, 'value ', '')) as value "
		<< "FROM BehaviorParameter bP1 WHERE bP1.behaviorID = " << b << " AND bP1.parameterID LIKE 'behavior %'";
	auto result = CDClientDatabase::ExecuteQuery(query.str());

	while (!result.eof()) {
		const auto behavior_id = static_cast<uint32_t>(result.getFloatField(1));

		auto* behavior = CreateBehavior(behavior_id);

		auto value = result.getFloatField(2);

		this->m_behaviors.emplace_back(value, behavior);
		
		result.nextRow();
	}

	std::sort(this->m_behaviors.begin(), this->m_behaviors.end(), [](const auto& a, const auto& b) { return a.first < b.first; });

	this->m_distanceToTarget = GetBoolean("distance_to_target");

	this->m_chargeTime = GetBoolean("charge_time");
}
