#include "dpWorld.h"
#include "dpEntity.h"
#include "dpGrid.h"
#include "DetourCommon.h"
#include "DetourCrowd.h"
#include "NiPoint3.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <string>

#include "Game.h"
#include "dLogger.h"
#include "dConfig.h"

void dpWorld::Initialize(unsigned int zoneID) {
	phys_sp_tilecount = std::atoi(Game::config->GetValue("phys_sp_tilecount").c_str());
	phys_sp_tilesize = std::atoi(Game::config->GetValue("phys_sp_tilesize").c_str());

	//If spatial partitioning is enabled, then we need to create the m_Grid. 
	//if m_Grid exists, then the old method will be used.
	//SP will NOT be used unless it is added to ShouldUseSP();
	if (std::atoi(Game::config->GetValue("phys_spatial_partitioning").c_str()) == 1
		&& ShouldUseSP(zoneID)) {
		m_Grid = new dpGrid(phys_sp_tilecount, phys_sp_tilesize);
	}

	Game::logger->Log("dpWorld", "Physics world initialized!\n");

	if (ShouldLoadNavmesh(zoneID)) {
		if (LoadNavmeshByZoneID(zoneID)) {
			Game::logger->Log("dpWorld", "Loaded navmesh!\n");
			InitializeCrowd();
		}
		else Game::logger->Log("dpWorld", "Error(s) occurred during navmesh load.\n");
	}
	else Game::logger->Log("dpWorld", "No navmesh file for zone %i\n", zoneID);
}

static std::string GetNavmeshPath(unsigned int zoneID) {
	return "./res/navmeshes/" + std::to_string(zoneID) + ".bin";
}

dpWorld::~dpWorld() {
	if (m_Grid) {
		delete m_Grid;
		m_Grid = nullptr;
	}

	RecastCleanup();
}

void dpWorld::StepWorld(float deltaTime) {
	UpdateCrowd(deltaTime);

	if (m_Grid) { 
		m_Grid->Update(deltaTime); 
		return; 
	}

	//Pre update:
	for (auto entity : m_StaticEntities) {
		if (!entity || entity->GetSleeping()) continue;
		entity->PreUpdate();
	}

	//Do actual update:
	for (auto entity : m_DynamicEntites) {
		if (!entity || entity->GetSleeping()) continue;
		
		entity->Update(deltaTime);

		for (auto other : m_StaticEntities) {
			if (!other || other->GetSleeping() || entity->GetObjectID() == other->GetObjectID()) continue;

			other->CheckCollision(entity); //swap "other" and "entity" if you want dyn objs to handle collisions.
		}
	}
}

void dpWorld::AddEntity(dpEntity* entity) {
	if (m_Grid) entity->SetGrid(m_Grid); //This sorts this entity into the right cell
	else { //old method, slow
		if (entity->GetIsStatic()) m_StaticEntities.push_back(entity);
		else m_DynamicEntites.push_back(entity);
	}
}

void dpWorld::RemoveEntity(dpEntity* entity) {
	if (!entity) return;

	if (m_Grid) {
		m_Grid->Delete(entity);
	}
	else {
		if (entity->GetIsStatic()) {
			for (size_t i = 0; i < m_StaticEntities.size(); ++i) {
				if (m_StaticEntities[i] == entity) {
					delete m_StaticEntities[i];
					m_StaticEntities[i] = nullptr;
					break;
				}
			}
		}
		else {
			for (size_t i = 0; i < m_DynamicEntites.size(); ++i) {
				if (m_DynamicEntites[i] == entity) {
					delete m_DynamicEntites[i];
					m_DynamicEntites[i] = nullptr;
					break;
				}
			}
		}
	}
}

void dpWorld::RecastCleanup() {
	if (m_triareas) delete[] m_triareas;
	m_triareas = 0;

	rcFreeHeightField(m_solid);
	m_solid = 0;
	rcFreeCompactHeightfield(m_chf);
	m_chf = 0;
	rcFreeContourSet(m_cset);
	m_cset = 0;
	rcFreePolyMesh(m_pmesh);
	m_pmesh = 0;
	rcFreePolyMeshDetail(m_dmesh);
	m_dmesh = 0;
	dtFreeNavMesh(m_navMesh);
	m_navMesh = 0;

	dtFreeCrowd(m_Crowd);
	m_Crowd = nullptr;

	dtFreeNavMeshQuery(m_navQuery);
	m_navQuery = 0;

	if (m_ctx) delete m_ctx;
	m_ctx = nullptr;
}

bool dpWorld::LoadNavmeshByZoneID(unsigned int zoneID) {
	m_navMesh = LoadNavmesh(GetNavmeshPath(zoneID).c_str());

	if (m_navMesh) { m_navQuery = dtAllocNavMeshQuery(); m_navQuery->init(m_navMesh, 2048); }
	else return false;

	return true;
}

dtNavMesh* dpWorld::LoadNavmesh(const char* path) {
	FILE* fp;
	
	#ifdef _WIN32
		fopen_s(&fp, path, "rb");
    #elif __APPLE__
		// macOS has 64bit file IO by default
		fp = fopen(path, "rb");
	#else
		fp = fopen64(path, "rb");
	#endif
	
	if (!fp) {
		return 0;
	}

	// Read header.
	NavMeshSetHeader header;
	size_t readLen = fread(&header, sizeof(NavMeshSetHeader), 1, fp);
	if (readLen != 1) {
		fclose(fp);
		return 0;
	}

	if (header.magic != NAVMESHSET_MAGIC) {
		fclose(fp);
		return 0;
	}

	if (header.version != NAVMESHSET_VERSION) {
		fclose(fp);
		return 0;
	}

	dtNavMesh* mesh = dtAllocNavMesh();
	if (!mesh) {
		fclose(fp);
		return 0;
	}

	dtStatus status = mesh->init(&header.params);
	if (dtStatusFailed(status)) {
		fclose(fp);
		return 0;
	}

	// Read tiles.
	for (int i = 0; i < header.numTiles; ++i) {
		NavMeshTileHeader tileHeader;
		readLen = fread(&tileHeader, sizeof(tileHeader), 1, fp);
		if (readLen != 1)
			return 0;

		if (!tileHeader.tileRef || !tileHeader.dataSize)
			break;

		unsigned char* data = (unsigned char*)dtAlloc(tileHeader.dataSize, DT_ALLOC_PERM);
		if (!data) break;
		memset(data, 0, tileHeader.dataSize);
		readLen = fread(data, tileHeader.dataSize, 1, fp);
		if (readLen != 1)
			return 0;

		mesh->addTile(data, tileHeader.dataSize, DT_TILE_FREE_DATA, tileHeader.tileRef, 0);
	}

	fclose(fp);

	return mesh;
}

bool dpWorld::ShouldLoadNavmesh(unsigned int zoneID) {
	return std::ifstream(GetNavmeshPath(zoneID), std::ios::binary).good();
}

bool dpWorld::ShouldUseSP(unsigned int zoneID) {
	//TODO: Add to this list as needed. Only large maps should be added as tiling likely makes little difference on small maps.
	switch (zoneID) {
	case 1100: //Avant Gardens
	case 1200: //Nimbus Station
	case 1300: //Gnarled Forest
	case 1304: //Gnarled Forest with the tiki area restored
	case 1400: //Forbidden Valley
	case 1800: //Crux Prime
	case 1900: //Nexus Tower
	case 2000: //Ninjago
		return true;
	}

	return false;
}

float dpWorld::GetHeightAtPoint(const NiPoint3& location) {
	if (m_navMesh == nullptr) {
		return location.y;
	}

	float toReturn = 0.0f;
	float pos[3];
	pos[0] = location.x;
	pos[1] = location.y;
	pos[2] = location.z;

	dtPolyRef nearestRef = 0;
	float polyPickExt[3] = { 32.0f, 32.0f, 32.0f };
	dtQueryFilter filter{};

	m_navQuery->findNearestPoly(pos, polyPickExt, &filter, &nearestRef, 0);
	m_navQuery->getPolyHeight(nearestRef, pos, &toReturn);

	if (toReturn == 0.0f) {
		toReturn = location.y;
	}

	return toReturn;
}

bool dpWorld::TryGetNavmeshHeight(const NiPoint3& location, float verticalExtent, float& height) {
	if (m_navMesh == nullptr || m_navQuery == nullptr) return false;

	float pos[3] = { location.x, location.y, location.z };
	float extents[3] = { 32.0f, verticalExtent, 32.0f };
	dtQueryFilter filter{};
	dtPolyRef nearestRef = 0;
	float nearest[3] = {};

	if (dtStatusFailed(m_navQuery->findNearestPoly(pos, extents, &filter, &nearestRef, nearest)) || nearestRef == 0) return false;

	float polyHeight = 0.0f;
	if (dtStatusFailed(m_navQuery->getPolyHeight(nearestRef, nearest, &polyHeight))) polyHeight = nearest[1];
	height = polyHeight;
	return true;
}

bool dpWorld::TryStepAlongNavmesh(const NiPoint3& start, const NiPoint3& delta, NiPoint3& result) {
	if (m_navMesh == nullptr || m_navQuery == nullptr) return false;

	const float length = std::sqrt(delta.x * delta.x + delta.z * delta.z);
	if (length < 0.001f) return false;

	float pos[3] = { start.x, start.y, start.z };
	float extents[3] = { 2.0f, 4.0f, 2.0f };
	dtQueryFilter filter{};
	dtPolyRef startRef = 0;
	float from[3] = {};
	if (dtStatusFailed(m_navQuery->findNearestPoly(pos, extents, &filter, &startRef, from)) || startRef == 0) return false;

	const float to[3] = { from[0] + delta.x, from[1], from[2] + delta.z };
	float t = 0.0f;
	float hitNormal[3] = {};
	dtPolyRef visited[MAX_POLYS];
	int visitedCount = 0;
	if (dtStatusFailed(m_navQuery->raycast(startRef, from, to, &filter, &t, hitNormal, visited, &visitedCount, MAX_POLYS))) return false;

	// t is FLT_MAX when nothing was hit; otherwise stop just short of the edge so the end point stays on the mesh.
	const float fraction = t >= 1.0f ? 1.0f : std::max(0.0f, t - 0.05f / length);
	float end[3] = { from[0] + delta.x * fraction, from[1], from[2] + delta.z * fraction };

	const dtPolyRef endRef = visitedCount > 0 ? visited[visitedCount - 1] : startRef;
	float height = 0.0f;
	if (dtStatusFailed(m_navQuery->getPolyHeight(endRef, end, &height))) {
		// Right on a polygon border: take the closest point instead.
		float closest[3] = {};
		if (dtStatusFailed(m_navQuery->closestPointOnPoly(endRef, end, closest, nullptr))) return false;
		dtVcopy(end, closest);
		height = closest[1];
	}

	result = NiPoint3(end[0], height, end[2]);
	return true;
}

std::vector<NiPoint3> dpWorld::GetPath(const NiPoint3& startPos, const NiPoint3& endPos, float speed) {
	std::vector<NiPoint3> path;

	//allows for non-navmesh maps (like new custom maps) to have "basic" enemies.
	if (m_navMesh == nullptr) {
		//how many points to generate between start/end?
		//note: not actually 100% accurate due to rounding, but worst case it causes them to go a tiny bit faster
		//than their speed value would normally allow at the end.
		int numPoints = startPos.Distance(startPos, endPos) / speed; 

		path.push_back(startPos); //insert the start pos

		//Linearly interpolate between these two points:
		for (int i = 0; i < numPoints; i++) {
			NiPoint3 newPoint{ startPos };

			newPoint.x += speed;
			newPoint.y = newPoint.y + (((endPos.y - startPos.y) / (endPos.x - startPos.x)) * (newPoint.x - startPos.x));

			path.push_back(newPoint);
		}

		path.push_back(endPos); //finally insert our end pos

		return path;
	}

	float sPos[3];
	float ePos[3];
	sPos[0] = startPos.x;
	sPos[1] = startPos.y;
	sPos[2] = startPos.z;

	ePos[0] = endPos.x;
	ePos[1] = endPos.y;
	ePos[2] = endPos.z;

	dtStatus pathFindStatus;
	dtPolyRef startRef;
	dtPolyRef endRef;
	float polyPickExt[3] = { 32.0f, 32.0f, 32.0f };
	dtQueryFilter filter{};

	//Find our start poly
	m_navQuery->findNearestPoly(sPos, polyPickExt, &filter, &startRef, 0);

	//Find our end poly
	m_navQuery->findNearestPoly(ePos, polyPickExt, &filter, &endRef, 0);

	pathFindStatus = DT_FAILURE;
	int m_nstraightPath = 0;
	int m_npolys = 0;
	dtPolyRef m_polys[MAX_POLYS];
	float m_straightPath[MAX_POLYS * 3];
	unsigned char m_straightPathFlags[MAX_POLYS];
	dtPolyRef m_straightPathPolys[MAX_POLYS];
	int m_straightPathOptions = 0;

	if (startRef && endRef) {
		m_navQuery->findPath(startRef, endRef, sPos, ePos, &filter, m_polys, &m_npolys, MAX_POLYS);

		if (m_npolys) {
			// In case of partial path, make sure the end point is clamped to the last polygon.
			float epos[3];
			dtVcopy(epos, ePos);
			if (m_polys[m_npolys - 1] != endRef)
				m_navQuery->closestPointOnPoly(m_polys[m_npolys - 1], ePos, epos, 0);

			m_navQuery->findStraightPath(sPos, epos, m_polys, m_npolys,
				m_straightPath, m_straightPathFlags,
				m_straightPathPolys, &m_nstraightPath, MAX_POLYS, m_straightPathOptions);

			// At this point we have our path.  Copy it to the path store
			int nIndex = 0;
			for (int nVert = 0; nVert < m_nstraightPath; nVert++) {
				/*m_PathStore[nPathSlot].PosX[nVert] = StraightPath[nIndex++];
				m_PathStore[nPathSlot].PosY[nVert] = StraightPath[nIndex++];
				m_PathStore[nPathSlot].PosZ[nVert] = StraightPath[nIndex++];*/

				NiPoint3 newPoint{ m_straightPath[nIndex++], m_straightPath[nIndex++], m_straightPath[nIndex++] };
				path.push_back(newPoint);
			}
		}
	}
	else {
		m_npolys = 0;
		m_nstraightPath = 0;
	}

	return path;
}


static float ConfigFloat(const std::string& key, float fallback) {
	const auto value = Game::config->GetValue(key);
	if (value.empty()) return fallback;
	try { return std::stof(value); } catch (...) { return fallback; }
}

void dpWorld::InitializeCrowd() {
	if (m_navMesh == nullptr || ConfigFloat("ai_crowd_enabled", 1.0f) == 0.0f) return;

	const int maxAgents = static_cast<int>(ConfigFloat("ai_crowd_max_agents", 256.0f));
	m_CrowdAgentRadius = ConfigFloat("ai_crowd_agent_radius", 1.0f);
	m_CrowdAgentHeight = ConfigFloat("ai_crowd_agent_height", 4.0f);
	if (maxAgents <= 0 || m_CrowdAgentRadius <= 0.0f) return;

	m_Crowd = dtAllocCrowd();
	if (m_Crowd == nullptr || !m_Crowd->init(maxAgents, m_CrowdAgentRadius, m_navMesh)) {
		Game::logger->Log("dpWorld", "DetourCrowd init failed, AI keeps plain navmesh paths\n");
		dtFreeCrowd(m_Crowd);
		m_Crowd = nullptr;
		return;
	}

	// Same presets as the Recast demo: 0 low .. 3 high quality avoidance. Agents use preset 1 (medium).
	dtObstacleAvoidanceParams params;
	memcpy(&params, m_Crowd->getObstacleAvoidanceParams(0), sizeof(dtObstacleAvoidanceParams));
	params.velBias = 0.5f;
	params.adaptiveDivs = 5;
	params.adaptiveRings = 2;
	params.adaptiveDepth = 1;
	m_Crowd->setObstacleAvoidanceParams(0, &params);
	params.adaptiveDivs = 5;
	params.adaptiveRings = 2;
	params.adaptiveDepth = 2;
	m_Crowd->setObstacleAvoidanceParams(1, &params);

	Game::logger->Log("dpWorld", "DetourCrowd ready (%i agents, radius %.2f)\n", maxAgents, m_CrowdAgentRadius);
}

int dpWorld::AddCrowdAgent(const NiPoint3& position, float maxSpeed, NiPoint3& snapped) {
	if (m_Crowd == nullptr) return -1;

	// The crowd's own placement search is only ~2 radii wide; snap with the same wide extents GetPath uses so
	// spawners that sit a little above or beside the mesh still get an agent.
	float pos[3] = { position.x, position.y, position.z };
	float extents[3] = { 8.0f, 8.0f, 8.0f };
	dtPolyRef ref = 0;
	float nearest[3] = {};
	const dtQueryFilter* filter = m_Crowd->getFilter(0);
	if (dtStatusFailed(m_navQuery->findNearestPoly(pos, extents, filter, &ref, nearest)) || ref == 0) return -1;

	dtCrowdAgentParams params{};
	params.radius = m_CrowdAgentRadius;
	params.height = m_CrowdAgentHeight;
	params.maxSpeed = maxSpeed;
	params.maxAcceleration = maxSpeed * 8.0f;
	params.collisionQueryRange = m_CrowdAgentRadius * 12.0f;
	params.pathOptimizationRange = m_CrowdAgentRadius * 30.0f;
	params.separationWeight = 2.0f;
	params.updateFlags = DT_CROWD_ANTICIPATE_TURNS | DT_CROWD_OBSTACLE_AVOIDANCE | DT_CROWD_SEPARATION
		| DT_CROWD_OPTIMIZE_VIS | DT_CROWD_OPTIMIZE_TOPO;
	params.obstacleAvoidanceType = 1;
	params.queryFilterType = 0;

	const int index = m_Crowd->addAgent(nearest, &params);
	if (index < 0) return -1;

	snapped = NiPoint3(nearest[0], nearest[1], nearest[2]);
	return index;
}

void dpWorld::RemoveCrowdAgent(int index) {
	if (m_Crowd == nullptr || index < 0) return;
	m_Crowd->removeAgent(index);
}

bool dpWorld::SetCrowdAgentTarget(int index, const NiPoint3& target) {
	if (m_Crowd == nullptr || index < 0) return false;

	float pos[3] = { target.x, target.y, target.z };
	float extents[3] = { 32.0f, 32.0f, 32.0f };
	dtPolyRef ref = 0;
	float nearest[3] = {};
	const dtQueryFilter* filter = m_Crowd->getFilter(0);
	if (dtStatusFailed(m_navQuery->findNearestPoly(pos, extents, filter, &ref, nearest)) || ref == 0) return false;

	return m_Crowd->requestMoveTarget(index, ref, nearest);
}

void dpWorld::ResetCrowdAgentTarget(int index) {
	if (m_Crowd == nullptr || index < 0) return;
	m_Crowd->resetMoveTarget(index);

	// resetMoveTarget only clears the desired velocity, so the agent would coast a little; AI stops are instant.
	dtCrowdAgent* agent = m_Crowd->getEditableAgent(index);
	if (agent != nullptr) {
		dtVset(agent->vel, 0.0f, 0.0f, 0.0f);
		dtVset(agent->nvel, 0.0f, 0.0f, 0.0f);
		dtVset(agent->dvel, 0.0f, 0.0f, 0.0f);
	}
}

void dpWorld::SetCrowdAgentMaxSpeed(int index, float maxSpeed) {
	if (m_Crowd == nullptr || index < 0) return;
	const dtCrowdAgent* agent = m_Crowd->getAgent(index);
	if (agent == nullptr || !agent->active || agent->params.maxSpeed == maxSpeed) return;

	dtCrowdAgentParams params = agent->params;
	params.maxSpeed = maxSpeed;
	params.maxAcceleration = maxSpeed * 8.0f;
	m_Crowd->updateAgentParameters(index, &params);
}

const dtCrowdAgent* dpWorld::GetCrowdAgent(int index) const {
	if (m_Crowd == nullptr || index < 0) return nullptr;
	const dtCrowdAgent* agent = m_Crowd->getAgent(index);
	return agent != nullptr && agent->active ? agent : nullptr;
}

void dpWorld::UpdateCrowd(float deltaTime) {
	if (m_Crowd == nullptr || m_Crowd->getAgentCount() == 0 || deltaTime <= 0.0f) return;
	// A long hitch would teleport agents through walls in one integrate step.
	m_Crowd->update(deltaTime > 0.1f ? 0.1f : deltaTime, nullptr);
}
