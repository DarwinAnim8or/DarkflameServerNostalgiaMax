#pragma once
#include "CppScripts.h"

/**
 * Guild Master NPC (LOT 3001), scripts\ai\FV\L_GUILD_CREATE.lua: using it opens the guild-create window.
 */
class FvGuildCreate : public CppScripts::Script {
public:
	void OnUse(Entity* self, Entity* user) override;
};
