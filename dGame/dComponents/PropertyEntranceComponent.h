#pragma once

#include "Entity.h"
#include "EntityManager.h"
#include "GameMessages.h"
#include "Component.h"
#include "PropertySelectQueryProperty.h"
#include <map>
#include <set>
#include <string>

/**
 * Represents the launch pad that's used to select and browse properties
 */
class PropertyEntranceComponent : public Component
{
public:
    static const uint32_t ComponentType = COMPONENT_TYPE_PROPERTY_ENTRANCE;
    explicit PropertyEntranceComponent(Entity* parent);

    /**
     * Handles an OnUse request for some other entity, rendering the property browse menu
     * @param entity the entity that triggered the event
     */
    void OnUse(Entity* entity) override;

    /**
     * Opens the property browse menu for a player
     * @param entity the player
     * @param rocketId the rocket to launch with once a property is picked, or LWOOBJID_EMPTY for the last used one
     */
    void OpenMenu(Entity* entity, LWOOBJID rocketId);

    /**
     * Handles the event triggered when the entity selects a property to visit and makes the entity to there
     * @param entity the entity that triggered the event
     * @param cloneId the clone ID of the property to visit
     */
    void OnEnterProperty(Entity* entity, LWOCLONEID cloneId);

    /**
     * Handles a request from the browse menu for one page of the properties the player may visit
     * @param entity the entity that triggered the event
     * @param updateUi echoed back to the client
     * @param numResults the page size
     * @param sortMethod 0 = friends first, 1 = reputation, 2 = population, 3 = newest
     * @param startIndex the index of the first property on the page
     * @param filterText text to search for in the property name, description and owner name
     */
    void OnPropertyEntranceSync(Entity* entity, bool updateUi, int32_t numResults, int32_t sortMethod, int32_t startIndex, const std::string& filterText);

private:

    /**
     * What a player who has the menu open came with and was shown
     */
    struct Visit
    {
        LWOOBJID rocketId = LWOOBJID_EMPTY;
        std::set<LWOCLONEID> offeredClones;
    };

    /**
     * Returns the menu entry for the player's own property, whether or not it's claimed yet
     */
    PropertySelectQueryProperty GetOwnEntry(Entity* entity) const;

    /**
     * Players who opened the menu, by object ID
     */
    std::map<LWOOBJID, Visit> m_Visits;
};
