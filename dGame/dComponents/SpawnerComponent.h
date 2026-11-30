#ifndef SPAWNERCOMPONENT_H
#define SPAWNERCOMPONENT_H

#include "BitStream.h"
#include "dCommonVars.h"
#include "RakNetTypes.h"
#include "Component.h"

class Entity;

/**
 * Alpha id 10 (LWOSpawnerComponent). Spawner config from LDF; empty slot-5 (0 replica bits).
 */
class SpawnerComponent : public Component {
public:
    static const uint32_t ComponentType = COMPONENT_TYPE_SPAWNER;

    SpawnerComponent(Entity* parent);
    ~SpawnerComponent() override;

    void Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags);

    int32_t GetSpawnTemplate() const { return m_SpawnTemplate; }
    void SetSpawnTemplate(int32_t value) { m_SpawnTemplate = value; }

    float GetRespawnTime() const { return m_RespawnTime; }
    void SetRespawnTime(float value) { m_RespawnTime = value; }

    bool GetIsActive() const { return m_IsActive; }
    void SetIsActive(bool value) { m_IsActive = value; }

    bool GetNoAutoSpawn() const { return m_NoAutoSpawn; }
    void SetNoAutoSpawn(bool value) { m_NoAutoSpawn = value; }

    int32_t GetNumberToMaintain() const { return m_NumberToMaintain; }
    void SetNumberToMaintain(int32_t value) { m_NumberToMaintain = value; }

    int32_t GetMaxToSpawn() const { return m_MaxToSpawn; }
    void SetMaxToSpawn(int32_t value) { m_MaxToSpawn = value; }
private:
    int32_t m_SpawnTemplate = 0;
    float m_RespawnTime = -1.0f;
    bool m_IsActive = true;
    bool m_NoAutoSpawn = false;
    int32_t m_NumberToMaintain = 0;
    int32_t m_MaxToSpawn = 0;
};

#endif // SPAWNERCOMPONENT_H
