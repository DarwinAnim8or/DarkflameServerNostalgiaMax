#pragma once
#include "CppScripts.h"

// Alpha Gnarled Forest zone script (scripts\ai\GF\L_ZONE_GF.lua): sends players into the
// GF Shooting Gallery instance from the "PlaySG" prompt, and handles "TransferToInstance" events.
class ZoneGfServer : public CppScripts::Script {
public:
	void OnMessageBoxResponse(Entity* self, Entity* sender, int32_t button, const std::u16string& identifier, const std::u16string& userData) override;
	void OnFireEventServerSide(Entity* self, Entity* sender, std::string args, int32_t param1, int32_t param2, int32_t param3) override;
};
