#include "PropertyVendorComponent.h"

#include "PropertyDataMessage.h"
#include "GameMessages.h"
#include "Character.h"
#include "EntityManager.h"
#include "dZoneManager.h"
#include "Game.h"
#include "dLogger.h"
#include "PropertyManagementComponent.h"
#include "UserManager.h"

PropertyVendorComponent::PropertyVendorComponent(Entity* parent) : Component(parent)
{
}

void PropertyVendorComponent::OnUse(Entity* originator)
{
	if (PropertyManagementComponent::Instance() == nullptr) return;

	OnQueryPropertyData(originator, originator->GetSystemAddress());

	if (PropertyManagementComponent::Instance()->GetOwnerId() == LWOOBJID_EMPTY)
	{
		Game::logger->Log("PropertyVendorComponent", "Property vendor opening!\n");

		GameMessages::SendOpenPropertyVendor(m_Parent->GetObjectID(), originator->GetSystemAddress());

		return;
	}
}

void PropertyVendorComponent::OnQueryPropertyData(Entity* originator, const SystemAddress& sysAddr)
{
	if (PropertyManagementComponent::Instance() == nullptr) return;

	PropertyManagementComponent::Instance()->OnQueryPropertyData(originator, sysAddr, m_Parent->GetObjectID());
}

void PropertyVendorComponent::OnBuyFromVendor(Entity* originator, const bool confirmed, const LOT lot, const uint32_t count)
{
	auto* propertyManager = PropertyManagementComponent::Instance();
	if (propertyManager == nullptr) return;

	if (propertyManager->GetOwnerId() != LWOOBJID_EMPTY)
	{
		Game::logger->Log("PropertyVendorComponent", "%llu tried to claim property already owned by %llu\n", originator->GetObjectID(), propertyManager->GetOwnerId());

		return;
	}

	propertyManager->Claim(originator->GetObjectID());
	propertyManager->SetOwner(originator);

	const auto cloneId = dZoneManager::Instance()->GetZone()->GetZoneID().GetCloneID();
	GameMessages::SendPropertyRentalResponse(m_Parent->GetObjectID(), cloneId, 0, propertyManager->GetPropertyId(), 0, originator->GetSystemAddress());

	auto* controller = dZoneManager::Instance()->GetZoneControlObject();

	if (controller != nullptr)
	{
		controller->OnFireEventServerSide(m_Parent, "propertyRented");
	}

	propertyManager->OnQueryPropertyData(originator, originator->GetSystemAddress());
	propertyManager->OnQueryPropertyData(originator, originator->GetSystemAddress(), m_Parent->GetObjectID());

	Game::logger->Log("PropertyVendorComponent", "Fired event; (%d) (%i) (%i)\n", confirmed, lot, count);
}

