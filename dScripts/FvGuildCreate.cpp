#include "FvGuildCreate.h"
#include "GameMessages.h"
#include "Entity.h"
#include "CharacterComponent.h"
#include "ChatPackets.h"

// Port of the alpha server script: onUse -> msg.user:DisplayGuildCreateBox{bShow}. The client script only
// overrides the pick type so the NPC can be clicked.
void FvGuildCreate::OnUse(Entity* self, Entity* user) {
	if (user == nullptr) return;

	// The alpha client only refuses a second guild once Create is pressed; don't offer the box at all.
	auto* character = user->GetComponent<CharacterComponent>();
	if (character != nullptr && character->GetGuildID() != LWOOBJID_EMPTY) {
		ChatPackets::SendSystemMessage(user->GetSystemAddress(), u"You are already in a guild.");
		return;
	}

	// No TerminateInteraction here (the original script does not send one): ending the interaction makes the
	// client's UI manager post "close" (0x371d) to open scenes, which shuts the guild box as soon as it opens.
	GameMessages::SendDisplayGuildCreateBox(user, true);
}
