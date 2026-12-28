#pragma once
#include "Singleton.h"
#include <vector>

//Navmesh includes:
#include "Recast.h"
#include "DetourNavMesh.h"
#include "DetourNavMeshBuilder.h"
#include "DetourNavMeshQuery.h"

#include <vector>
#include <map>

static const int NAVMESHSET_MAGIC = 'M' << 24 | 'S' << 16 | 'E' << 8 | 'T'; //'MSET';
static const int NAVMESHSET_VERSION = 1;

struct NavMeshSetHeader {
	int magic;
	int version;
	int numTiles;
	dtNavMeshParams params;
};

struct NavMeshTileHeader {
	dtTileRef tileRef;
	int dataSize;
};

static const int MAX_POLYS = 256;
static const int MAX_SMOOTH = 2048;

class NiPoint3;
class dtCrowd;
struct dtCrowdAgent;
class dpEntity;
class dpGrid;

class dpWorld : public Singleton<dpWorld> {
public:
	void Initialize(unsigned int zoneID);

	~dpWorld();
	void RecastCleanup();

	bool LoadNavmeshByZoneID(unsigned int zoneID);
	dtNavMesh* LoadNavmesh(const char* path);
	bool ShouldLoadNavmesh(unsigned int zoneID);
	bool ShouldUseSP(unsigned int zoneID);

	float GetHeightAtPoint(const NiPoint3& location);
	// Navmesh height nearest to location, searching +-verticalExtent; returns false (and leaves height alone) when
	// there is no navmesh or no polygon in range.
	bool TryGetNavmeshHeight(const NiPoint3& location, float verticalExtent, float& height);
	// Slides from start by delta (x/z only) along the navmesh, stopping at its edges. Returns false (and leaves result
	// alone) when there is no navmesh under start.
	bool TryStepAlongNavmesh(const NiPoint3& start, const NiPoint3& delta, NiPoint3& result);
	std::vector<NiPoint3> GetPath(const NiPoint3& startPos, const NiPoint3& endPos, float speed = 10.0f);
	bool IsLoaded() const { return m_navMesh != nullptr; }

	// DetourCrowd: steering, local avoidance and replanning for AI movers on the zone navmesh.
	// Only available when the zone has a navmesh and ai_crowd_enabled is not 0.
	bool HasCrowd() const { return m_Crowd != nullptr; }
	float GetCrowdAgentRadius() const { return m_CrowdAgentRadius; }
	// Adds an agent at the navmesh point nearest to position; returns the agent index, or -1 when the crowd is full
	// or no navmesh polygon is close enough. snapped receives the position the agent was placed at.
	int AddCrowdAgent(const NiPoint3& position, float maxSpeed, NiPoint3& snapped);
	void RemoveCrowdAgent(int index);
	// Returns false when the target has no navmesh polygon nearby.
	bool SetCrowdAgentTarget(int index, const NiPoint3& target);
	void ResetCrowdAgentTarget(int index);
	void SetCrowdAgentMaxSpeed(int index, float maxSpeed);
	const dtCrowdAgent* GetCrowdAgent(int index) const;
	void UpdateCrowd(float deltaTime);

	void StepWorld(float deltaTime);

	void AddEntity(dpEntity* entity);
	void RemoveEntity(dpEntity* entity);

private:
	dpGrid* m_Grid = nullptr;
	bool phys_spatial_partitioning = 1;
	int phys_sp_tilesize = 205;
	int phys_sp_tilecount = 12;

	std::vector<dpEntity*> m_StaticEntities;
	std::vector<dpEntity*> m_DynamicEntites;

	//Navmesh stuffs:
	unsigned char* m_triareas = nullptr;
	rcHeightfield* m_solid = nullptr;
	rcCompactHeightfield* m_chf = nullptr;
	rcContourSet* m_cset = nullptr;
	rcPolyMesh* m_pmesh = nullptr;
	rcConfig m_cfg;
	rcPolyMeshDetail* m_dmesh = nullptr;

	class InputGeom* m_geom = nullptr;
	class dtNavMesh* m_navMesh = nullptr;
	class dtNavMeshQuery* m_navQuery = nullptr;
	unsigned char m_navMeshDrawFlags;
	rcContext* m_ctx = nullptr;

	void InitializeCrowd();
	dtCrowd* m_Crowd = nullptr;
	float m_CrowdAgentRadius = 1.0f;
	float m_CrowdAgentHeight = 4.0f;
};