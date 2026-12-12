#pragma once
#include "CppScripts.h"

// Alpha GF Shooting Gallery entry cannon (LOT 4860, scripts\ai\ACT\L_ACT_CANNON_INSTANCE.lua).
// The alpha object has no ScriptedActivity component: the client script opens the "EnterSG" prompt on a
// "Clicked" notify, and the GF zone script (ZoneGfServer) transfers the player to zone 1302 on "PlaySG".
class ActCannonInstance : public CppScripts::Script {
public:
	void OnUse(Entity* self, Entity* user) override;
};
