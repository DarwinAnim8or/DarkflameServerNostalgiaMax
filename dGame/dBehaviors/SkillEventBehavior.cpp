#include "SkillEventBehavior.h"
#include "BehaviorBranchContext.h"
#include "BehaviorContext.h"
#include "EntityManager.h"
#include "CppScripts.h"

void SkillEventBehavior::Fire(BehaviorContext* context, BehaviorBranchContext branch) {
    auto* target = EntityManager::Instance()->GetEntity(branch.target);
    auto* caster = EntityManager::Instance()->GetEntity(context->originator);

    if (caster == nullptr || target == nullptr) return;

    // Alpha DeStink (template 32) has no event name, only the water gun uses it.
    const std::string event = (this->m_effectHandle != nullptr && !this->m_effectHandle->empty())
        ? *this->m_effectHandle : std::string("waterspray");

    for (CppScripts::Script* script : CppScripts::GetEntityScripts(target)) {
        script->OnSkillEventFired(target, caster, event);
    }
}

void SkillEventBehavior::Handle(BehaviorContext *context, RakNet::BitStream *bitStream, BehaviorBranchContext branch) {
    Fire(context, branch);
}

void
SkillEventBehavior::Calculate(BehaviorContext *context, RakNet::BitStream *bitStream, BehaviorBranchContext branch) {
    Fire(context, branch);
}
