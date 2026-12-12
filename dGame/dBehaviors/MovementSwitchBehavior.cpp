#include "MovementSwitchBehavior.h"
#include "BehaviorBranchContext.h"
#include "Game.h"
#include "dLogger.h"

void MovementSwitchBehavior::Handle(BehaviorContext* context, RakNet::BitStream* bitStream, const BehaviorBranchContext branch)
{
	if (this->m_groundAction->m_templateId == BehaviorTemplates::BEHAVIOR_EMPTY &&
		this->m_jumpAction->m_templateId == BehaviorTemplates::BEHAVIOR_EMPTY &&
		this->m_fallingAction->m_templateId == BehaviorTemplates::BEHAVIOR_EMPTY &&
		this->m_doubleJumpAction->m_templateId == BehaviorTemplates::BEHAVIOR_EMPTY && 
		this->m_airAction->m_templateId == BehaviorTemplates::BEHAVIOR_EMPTY &&
		this->m_jetpackAction->m_templateId == BehaviorTemplates::BEHAVIOR_EMPTY)
	{
		return;
	}
	
	uint32_t movementType;

	bitStream->Read(movementType);
	Game::logger->Log("MovementSwitchBehavior", "Behavior %u: movement type %u\n", this->m_behaviorId, movementType);

	switch (movementType)
	{
	case 1:
		this->m_groundAction->Handle(context, bitStream, branch);
		break;
	case 2:
		this->m_jumpAction->Handle(context, bitStream, branch);
		break;
	case 3: // alpha 0x00a3a1e0: 3 = air
		this->m_airAction->Handle(context, bitStream, branch);
		break;
	case 4:
		this->m_doubleJumpAction->Handle(context, bitStream, branch);
		break;
	case 5: // alpha 0x00a3a1e0: 5 = falling
		this->m_fallingAction->Handle(context, bitStream, branch);
		break;
	case 6:
		this->m_jetpackAction->Handle(context, bitStream, branch);
		break;
	default:
		this->m_groundAction->Handle(context, bitStream, branch); // the alpha treats anything else as ground
		break;
	}
}

void MovementSwitchBehavior::Calculate(BehaviorContext* context, RakNet::BitStream* bitStream, BehaviorBranchContext branch)
{
	if (this->m_groundAction->m_templateId == BehaviorTemplates::BEHAVIOR_EMPTY &&
		this->m_jumpAction->m_templateId == BehaviorTemplates::BEHAVIOR_EMPTY &&
		this->m_fallingAction->m_templateId == BehaviorTemplates::BEHAVIOR_EMPTY &&
		this->m_doubleJumpAction->m_templateId == BehaviorTemplates::BEHAVIOR_EMPTY &&
		this->m_airAction->m_templateId == BehaviorTemplates::BEHAVIOR_EMPTY &&
		this->m_jetpackAction->m_templateId == BehaviorTemplates::BEHAVIOR_EMPTY)
	{
		return;
	}

	// Server casts (NPCs, consumables) are treated as on the ground.
	const uint32_t movementType = 1;

	bitStream->Write(movementType);

	this->m_groundAction->Calculate(context, bitStream, branch);
}

void MovementSwitchBehavior::Load()
{	
	this->m_airAction = GetAction("air_action");

	this->m_doubleJumpAction = GetAction("double_jump_action");

	this->m_fallingAction = GetAction("falling_action");

	this->m_groundAction = GetAction("ground_action");

	this->m_jetpackAction = GetAction("jetpack_action");

	this->m_jumpAction = GetAction("jump_action");
}

