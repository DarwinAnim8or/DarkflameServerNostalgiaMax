#include "ZoneGfServer.h"
#include "Player.h"
#include "Game.h"
#include "dLogger.h"
#include "dZoneManager.h"

void ZoneGfServer::OnMessageBoxResponse(Entity* self, Entity* sender, int32_t button, const std::u16string& identifier, const std::u16string& userData) {
	if (sender == nullptr || !sender->IsPlayer()) return;

	if (button == 1 && identifier == u"PlaySG") {
		// Also the NS zone script (L_ZONE_NS.lua): there the prompt comes from the Duck Showcaser.
		const LWOMAPID gallery = dZoneManager::Instance()->GetZone()->GetWorldID() == 1200 ? 1202 : 1302;
		Game::logger->Log("ZoneGfServer", "Sending %llu to shooting gallery zone %u\n", sender->GetObjectID(), gallery);
		static_cast<Player*>(sender)->SendToZone(gallery);
	}
}

void ZoneGfServer::OnFireEventServerSide(Entity* self, Entity* sender, std::string args, int32_t param1, int32_t param2, int32_t param3) {
	if (sender == nullptr || !sender->IsPlayer()) return;

	if (args == "TransferToInstance" && param1 > 0) {
		static_cast<Player*>(sender)->SendToZone(param1);
	}
}
