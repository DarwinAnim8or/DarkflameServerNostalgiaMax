#include "SGCannon.h"
#include "LeaderboardManager.h"
#include "EntityManager.h"
#include "GameMessages.h"
#include "dZoneManager.h"
#include "Player.h"
#include "Character.h"
#include "ShootingGalleryComponent.h"
#include "PossessorComponent.h"
#include "CharacterComponent.h"
#include "SimplePhysicsComponent.h"
#include "MovementAIComponent.h"
#include "ControllablePhysicsComponent.h"
#include "MovingPlatformComponent.h"
#include "dpWorld.h"
#include "../dWorldServer/ObjectIDManager.h"
#include "dServer.h"
#include "Game.h"
#include "PacketUtils.h"
#include <sstream>
#include <chrono>
#include <memory>

void SGCannon::OnStartup(Entity *self) {
    Game::logger->Log("SGCannon", "OnStartup\n");

    m_Waves = GetWaves(self->GetLOT());
    constants = GetConstants(self->GetLOT());

    ResetVars(self);

    self->SetVar<bool>(GameStartedVariable, false);
    self->SetVar<Vector3>(InitialVelocityVariable, {});
    self->SetVar<uint32_t>(ImpactSkillVariale, constants.impactSkillID);

    auto* shootingGalleryComponent = self->GetComponent<ShootingGalleryComponent>();
    if (shootingGalleryComponent != nullptr) {
        // The cannon's level config carries its camera as "x\x1fy\x1fz" strings (GF: -327.861/256.9/1.64822 looking at
        // -181.432/212.4/2.51822, which is what was hardcoded here before).
        const auto readVector = [self](const std::u16string& key, const Vector3& fallback) {
            const auto value = self->GetVarAsString(key);
            std::vector<float_t> parts;
            std::stringstream stream(value);
            std::string segment;
            while (std::getline(stream, segment, '\x1f')) {
                float_t part;
                if (!GeneralUtils::TryParse(segment, part)) return fallback;
                parts.push_back(part);
            }
            return parts.size() == 3 ? Vector3 { parts[0], parts[1], parts[2] } : fallback;
        };

        shootingGalleryComponent->SetStaticParams({
            readVector(u"activity_camera_pos", Vector3 { -327.8609924316406, 256.8999938964844, 1.6482199430465698 }),
            readVector(u"activity_camera_lookat_pos", Vector3 { -181.4320068359375, 212.39999389648438, 2.5182199478149414 })
        });

        shootingGalleryComponent->SetDynamicParams({
            constants.cannonBarrelOffset,
            Vector3 { },
            constants.cannonVelocity,
            constants.cannonRefireRate,
            constants.cannonMinDistance,
            0.0,
            static_cast<float_t>(constants.cannonTimeout),
            constants.cannonFOV
        });
    }

    self->SetVar<uint32_t>(TimeLimitVariable, 30);
    self->SetVar<std::vector<LOT>>(ValidActorsVariable, {3109, 3110, 3111, 3112, 3125, 3126});
    self->SetVar<std::vector<LOT>>(ValidEffectsVariable, {3122});
    self->SetVar<std::vector<uint32_t>>(StreakBonusVariable, {1, 2, 5, 10});
    self->SetVar<bool>(SuperChargeActiveVariable, false);
    self->SetVar<uint32_t>(MatrixVariable, 1);
    self->SetVar<bool>(InitVariable, true);

    auto* simplePhysicsComponent = self->GetComponent<SimplePhysicsComponent>();

    if (simplePhysicsComponent != nullptr) {
        simplePhysicsComponent->SetPhysicsMotionState(5);
    }
}

void SGCannon::OnPlayerLoaded(Entity *self, Entity *player) {
    Game::logger->Log("SGCannon", "Player loaded\n");
    self->SetVar<LWOOBJID>(PlayerIDVariable, player->GetObjectID());
    /*GameMessages::SendSetStunned(player->GetObjectID(), PUSH, player->GetSystemAddress(), LWOOBJID_EMPTY,
                                 true, true, true, true, true, true, true);*/
}

// A player who leaves mid-game (logout, /testmap) left the waves and respawn timers running in an empty instance.
void SGCannon::OnPlayerExit(Entity* self, Entity* player) {
    if (player == nullptr || player->GetObjectID() != self->GetVar<LWOOBJID>(PlayerIDVariable)) return;
    Game::logger->Log("SGCannon", "Player left, stopping the game\n");

    self->SetVar<bool>(GameStartedVariable, false);
    ActivityTimerStopAllTimers(self);
    for (auto* entity : EntityManager::Instance()->GetEntitiesInGroup("SGEnemy")) {
        entity->Kill();
    }
    ResetVars(self);
    self->SetVar<LWOOBJID>(PlayerIDVariable, LWOOBJID_EMPTY);
}

void SGCannon::OnFireEventServerSide(Entity *self, Entity *sender, std::string args, int32_t param1, int32_t param2,
                                     int32_t param3) {
    Script::OnFireEventServerSide(self, sender, args, param1, param2, param3);
}

void SGCannon::OnActivityStateChangeRequest(Entity *self, LWOOBJID senderID, int32_t value1, int32_t value2,
                                            const std::u16string &stringValue) {
    Game::logger->Log("SGCannon", "Got activity state change request: %s\n", GeneralUtils::UTF16ToWTF8(stringValue).c_str());
    if (stringValue == u"clientready") {
        auto* player = EntityManager::Instance()->GetEntity(self->GetVar<LWOOBJID>(PlayerIDVariable));
        if (player != nullptr) {
            Game::logger->Log("SGCannon", "Player is ready\n");
            /*GameMessages::SendSetStunned(player->GetObjectID(), PUSH, player->GetSystemAddress(), LWOOBJID_EMPTY,
                                         true, true, true, true, true, true, true);*/

            Game::logger->Log("SGCannon", "Sending ActivityEnter\n");

            GameMessages::SendActivityEnter(self->GetObjectID(), player->GetSystemAddress());

            auto* shootingGalleryComponent = self->GetComponent<ShootingGalleryComponent>();

            if (shootingGalleryComponent != nullptr) {
                shootingGalleryComponent->SetCurrentPlayerID(player->GetObjectID());

                Game::logger->Log("SGCannon", "Setting player ID\n");

                EntityManager::Instance()->SerializeEntity(self);
            }
            else {
                Game::logger->Log("SGCannon", "Shooting gallery component is null\n");
            }
            
            auto* possessorComponent = player->GetComponent<PossessorComponent>();

            /*if (possessorComponent != nullptr) {
                possessorComponent->SetPossessable(self->GetObjectID());

                EntityManager::Instance()->SerializeEntity(player);
            }*/

            auto* characterComponent = player->GetComponent<CharacterComponent>();

            if (characterComponent != nullptr) {
                characterComponent->SetIsRacing(true);
                characterComponent->SetVehicleObjectID(self->GetObjectID());
                characterComponent->SetPossessableType(0);
                characterComponent->SetCurrentActivity(2);

                EntityManager::Instance()->SerializeEntity(player);
            }

            NotifyZone(u"HideScoreBoard");
            NotifyZone(u"ReSetSuperCharge");
            NotifyZone(u"showloadingUI");

            // The Start splash (sgCannonSplash.gfx) sometimes stays on screen but ignores clicks. The hud hides a
            // widget with _visible=false + hitTestDisable=true and caches its visibility across state switches, and
            // the splash loads while the zone script pushes "shootinggallery", so that state can come out wrong.
            // ShowUI calls the widget's show() again (visible, hit testing on, top window). Re-send it twice until
            // Start arrives; /back is the way out if it still sticks.
            for (const float delay : { 2.0f, 5.0f }) {
                self->AddCallbackTimer(delay, [this, self]() {
                    if (self->GetVar<bool>(GameStartedVariable)) return;
                    NotifyZone(u"showloadingUI");
                });
            }
            
            /*
            GameMessages::SendTeleport(
                player->GetObjectID(), 
                {-292.6415710449219, 230.20237731933594, -3.9090466499328613}, 
                {0.7067984342575073, -6.527870573336259e-05, 0.707414984703064, 0.00021762956748716533},
                player->GetSystemAddress(), true
            );
            */

            //GameMessages::SendRequestActivityEnter(self->GetObjectID(), player->GetSystemAddress(), false, player->GetObjectID());
        }
        else {
            Game::logger->Log("SGCannon", "Player not found\n");
        }
    }
    else if (value1 == 1200) { // play
        // A re-shown splash could send Start again while a game runs: ignore it then.
        if (self->GetVar<bool>(GameStartedVariable)) {
            Game::logger->Log("SGCannon", "Start requested while a game is running, ignored\n");
            return;
        }
        CancelSummaryIdleKick(self);
        StartGame(self);
    }
    else if (value1 == 1000) { // retry
        CancelSummaryIdleKick(self);
        NotifyZone(u"Clear");
        StartGame(self);
    }
    else if (value1 == 1800) { // how to play
        NotifyZone(u"ToggleMenuHowto");
    }
    else if (value1 == 2000) { // exit: confirm first, answered as Shooting_Gallery_Exit
        CancelSummaryIdleKick(self);
        auto* player = EntityManager::Instance()->GetEntity(self->GetVar<LWOOBJID>(PlayerIDVariable));
        auto* zoneControl = dZoneManager::Instance()->GetZoneControlObject();
        if (player != nullptr && zoneControl != nullptr) {
            GameMessages::SendDisplayMessageBox(player->GetObjectID(), true, zoneControl->GetObjectID(),
                                                u"Shooting_Gallery_Exit", 1, u"Exit?", u"", player->GetSystemAddress());
        }
    }
    else {
        Game::logger->Log("SGCannon", "Unhandled activity state change %i/%i\n", value1, value2);
    }
}

// SG_CANNON.lua onShootingGalleryFire: fire effects on the cannon and player, count the shot. For the duck gallery the
// server also plays out the cannonball (see SGConstants::serverSideHits).
void SGCannon::OnShootingGalleryFire(Entity* self, const NiPoint3& targetPos) {
    if (!self->GetVar<bool>(GameStartedVariable)) return;

    auto* player = EntityManager::Instance()->GetEntity(self->GetVar<LWOOBJID>(PlayerIDVariable));
    if (player == nullptr) return;

    self->SetVar<uint32_t>(ShotsFiredVariable, self->GetVar<uint32_t>(ShotsFiredVariable) + 1);

    GameMessages::SendPlayFXEffect(self->GetObjectID(), -1, u"onfire", "");
    GameMessages::SendPlayFXEffect(self->GetObjectID(), -1, u"onfire2", "");
    GameMessages::SendPlayFXEffect(player->GetObjectID(), -1, u"SG-fire", "");
    PlaySceneAnimation(self, u"fire", false, false, 1.0f);

    const auto superCharged = self->GetVar<bool>(SuperChargeActiveVariable);

    if (!constants.serverSideHits) return;

    EchoCannonShot(self, targetPos, superCharged);

    const auto flightTime = NiPoint3::Distance(self->GetPosition(), targetPos) / std::max(constants.projectileSpeed, 1.0f);
    self->AddCallbackTimer(flightTime, [this, self, targetPos, superCharged]() {
        ResolveShot(self, targetPos, superCharged);
    });
}

// The cannonball's impact skill (AoE at the ball) and SG_CANNON.lua onActivityNotify "shot_done": a shot that hits
// nothing breaks the streak and counts as a miss, one that hits several shows the multi-hit feedback.
void SGCannon::ResolveShot(Entity* self, const NiPoint3& impactPos, bool superCharged) {
    if (!self->GetVar<bool>(GameStartedVariable)) return;

    const auto playerID = self->GetVar<LWOOBJID>(PlayerIDVariable);

    // The client's aim point is where the aim ray meets the water, i.e. behind a ship the ball flew through, so test
    // the whole flight (cannon -> aim point, straight at this speed), not just the landing spot. Ships are wound back
    // along their lane to where they were when the ball passed; the 8 radius is the impact skill's.
    const auto origin = self->GetPosition();
    const auto flight = impactPos - origin;
    const auto flightTime = NiPoint3::Distance(origin, impactPos) / std::max(constants.projectileSpeed, 1.0f);
    constexpr int32_t samples = 40;

    std::vector<std::pair<float_t, Entity*>> inRange;
    for (auto* target : EntityManager::Instance()->GetEntitiesInGroup("SGEnemy")) {
        if (target == nullptr || target->GetIsDead()) continue;
        const auto now = GetTargetPosition(target);
        NiPoint3 velocity = NiPoint3::ZERO;
        const auto motion = m_ShipMotion.find(target->GetObjectID());
        if (motion != m_ShipMotion.end()) velocity = motion->second.velocity;

        float_t closest = -1.0f;
        for (int32_t i = samples / 2; i <= samples; i++) { // the near half of the flight is over the cannon's own shore
            const auto fraction = static_cast<float_t>(i) / samples;
            const auto ball = origin + flight * fraction;
            const auto then = now - velocity * ((1.0f - fraction) * flightTime);
            const auto distance = NiPoint3::Distance(ball, then);
            if (closest < 0.0f || distance < closest) closest = distance;
        }
        if (closest >= 0.0f && closest <= constants.impactRadius) inRange.emplace_back(closest, target);
    }

    if (inRange.empty()) {
        float_t nearest = -1.0f;
        LOT nearestLot = LOT_NULL;
        NiPoint3 nearestPos {};
        size_t targets = 0;
        for (auto* target : EntityManager::Instance()->GetEntitiesInGroup("SGEnemy")) {
            if (target == nullptr) continue;
            targets++;
            const auto position = GetTargetPosition(target);
            const auto distance = NiPoint3::Distance(position, impactPos);
            if (nearest < 0.0f || distance < nearest) {
                nearest = distance;
                nearestLot = target->GetLOT();
                nearestPos = position;
            }
        }
        Game::logger->Log("SGCannon", "Miss at (%f, %f, %f): %llu targets, nearest %i at (%f, %f, %f), %f away\n",
            impactPos.x, impactPos.y, impactPos.z, static_cast<unsigned long long>(targets), nearestLot,
            nearestPos.x, nearestPos.y, nearestPos.z, nearest);
    }

    std::sort(inRange.begin(), inRange.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    if (constants.maxImpactTargets > 0 && inRange.size() > constants.maxImpactTargets) {
        inRange.resize(constants.maxImpactTargets);
    }

    for (const auto& hit : inRange) {
        hit.second->Smash(playerID, eKillType::VIOLENT); // die callback -> RegisterHit scores it
    }

    if (superCharged) return;

    if (inRange.empty()) {
        self->SetVar<uint32_t>(u"m_curStreak", 0);
        self->SetVar<uint32_t>(MissesVariable, self->GetVar<uint32_t>(MissesVariable) + 1);
        NotifyZone(u"HideStreak");
        NotifyZone(u"UnMarkAll");
    } else if (inRange.size() > 1) {
        NotifyZone(u"mHit");
    }
}

// The alpha client never casts the cannon skill (no StartSkill arrives in any SG log, although SG_CANNON_CLIENT.lua
// gets cbskill), so nothing would draw the cannonball. Echo the cannon's projectile skill (228 / supercharged 249 for GF) as cast by the
// cannon at the aim point: ProjectileAttack with use_mouseposit flies to lastClickedPosit and only carries an empty
// 64-bit target id on the wire. Purely visual; the hit is resolved by ResolveShot.
void SGCannon::EchoCannonShot(Entity* self, const NiPoint3& targetPos, bool superCharged) {
    GameMessages::EchoStartSkill start;
    start.bUsedMouse = true;
    start.iCastType = 0;
    start.lastClickedPosit = targetPos;
    start.skillID = superCharged ? constants.cannonSuperChargeSkill : constants.cannonSkill;
    start.uiSkillHandle = ++m_ShotHandle;
    start.optionalOriginatorID = self->GetObjectID();
    start.originatorRot = self->GetRotation();

    RakNet::BitStream skillBits;
    skillBits.Write<LWOOBJID>(LWOOBJID_EMPTY);
    start.sBitStream.assign(reinterpret_cast<char*>(skillBits.GetData()), skillBits.GetNumberOfBytesUsed());

    RakNet::BitStream message;
    PacketUtils::WriteHeader(message, CLIENT, MSG_CLIENT_GAME_MSG);
    message.Write(self->GetObjectID());
    start.Serialize(&message);

    Game::server->Send(&message, UNASSIGNED_SYSTEM_ADDRESS, true);
}

// Where the client shows the target: moving-platform targets are only simulated, never moved, on the server.
NiPoint3 SGCannon::GetTargetPosition(Entity* target) {
    auto* platform = target->GetComponent<MovingPlatformComponent>();
    if (platform != nullptr && platform->HasPath()) return platform->GetSimulatedPosition();

    const auto motion = m_ShipMotion.find(target->GetObjectID());
    if (motion != m_ShipMotion.end()) {
        const auto elapsed = std::chrono::duration<float>(std::chrono::steady_clock::now() - motion->second.started).count();
        return motion->second.start + motion->second.velocity * std::min(elapsed, motion->second.duration);
    }

    return target->GetPosition();
}

// One straight leg of a ship's lane: put it at the leg start with the leg velocity (the client extrapolates from that),
// then re-arm for the next waypoint. At the end of the lane it escapes / despawns as the original did.
void SGCannon::MoveShipSegment(Entity* self, LWOOBJID shipID, std::shared_ptr<std::vector<NiPoint3>> waypoints, size_t index,
    float_t speed, const std::string& timerName) {
    auto* ship = EntityManager::Instance()->GetEntity(shipID);
    if (ship == nullptr || ship->GetIsDead() || !self->GetVar<bool>(GameStartedVariable)) {
        m_ShipMotion.erase(shipID);
        return;
    }

    auto* physics = ship->GetComponent<ControllablePhysicsComponent>();

    if (index + 1 >= waypoints->size()) {
        m_ShipMotion.erase(shipID);
        if (physics != nullptr) {
            physics->SetVelocity(NiPoint3::ZERO);
            EntityManager::Instance()->SerializeEntity(ship);
        }
        OnTargetFinishedPath(self, ship, timerName);
        return;
    }

    const auto from = (*waypoints)[index];
    const auto to = (*waypoints)[index + 1];
    const auto delta = to - from;
    const auto length = std::sqrt(delta.x * delta.x + delta.y * delta.y + delta.z * delta.z);
    const auto duration = length / speed;
    const auto velocity = length > 0.0f ? delta * (speed / length) : NiPoint3::ZERO;

    if (physics != nullptr) {
        physics->SetPosition(from);
        physics->SetRotation(NiQuaternion::LookAt(from, to));
        physics->SetVelocity(velocity);
        EntityManager::Instance()->SerializeEntity(ship);
    }

    m_ShipMotion[shipID] = { from, velocity, std::chrono::steady_clock::now(), duration };

    self->AddCallbackTimer(std::max(duration, 0.01f), [this, self, shipID, waypoints, index, speed, timerName]() {
        MoveShipSegment(self, shipID, waypoints, index + 1, speed, timerName);
    });
}

void SGCannon::OnMessageBoxResponse(Entity *self, Entity *sender, int32_t button, const std::u16string &identifier,
                                    const std::u16string &userData) {
    auto * player = EntityManager::Instance()->GetEntity(self->GetVar<LWOOBJID>(PlayerIDVariable));
    if (player != nullptr) {
        CancelSummaryIdleKick(self);

        if (button == 1 && identifier == u"Shooting_Gallery_Stop")
        {
            RemovePlayer(self, player->GetObjectID());

            return;
        }

        if (identifier == u"Scoreboardinfo") {
            GameMessages::SendDisplayMessageBox(player->GetObjectID(), true,
                                                dZoneManager::Instance()->GetZoneControlObject()->GetObjectID(),
                                                u"Shooting_Gallery_Retry?", 2, u"Retry?",
                                                u"", player->GetSystemAddress());
        } else {
            // The box above is sent as "Shooting_Gallery_Retry?"; accept it as echoed as well as without the '?'.
            if ((button == 1 && (identifier == u"Shooting_Gallery_Retry" || identifier == u"Shooting_Gallery_Retry?" || identifier == u"RePlay"))
                || identifier == u"SG1" || button == 0) {

                if (identifier == u"RePlay") {
                    RemovePlayer(self, player->GetObjectID());

                    return;
                }

                NotifyZone(u"Clear");
                StartGame(self);
            } else if (button == 1 && identifier == u"Shooting_Gallery_Exit") {
                UpdatePlayer(self, player->GetObjectID(), true);
                RemovePlayer(self, player->GetObjectID());
            }
        }
    }
}

void SGCannon::OnActivityTimerDone(Entity *self, const std::string &name) {
    if (name == SuperChargeTimer && !self->GetVar<bool>(SuperChargePausedVariable)) {
        if (self->GetVar<bool>(WaveStatusVariable) || self->GetVar<uint32_t>(CurrentSuperChargedTimeVariable) < 1) {
            NotifyZone(u"charge_counting", 999);
            NotifyZone(u"SuperChargeBar", 0, "0");
            ToggleSuperCharge(self, false);
        }
    } else if (name == SpawnWaveTimer) {
        if (self->GetVar<bool>(GameStartedVariable)) {
            self->SetVar<bool>(WaveStatusVariable, true);
            const auto wave = (int32_t) self->GetVar<uint32_t>(ThisWaveVariable);

            if (wave != 0 && self->GetVar<bool>(SuperChargePausedVariable)) {
                StartChargedCannon(self, self->GetVar<uint32_t>(CurrentSuperChargedTimeVariable));
                self->SetVar<uint32_t>(CurrentSuperChargedTimeVariable, 0);
            }

            TimerToggle(self, true);

            for (const auto& enemyToSpawn : m_Waves.at(self->GetVar<uint32_t>(ThisWaveVariable))) {
                SpawnObject(self, enemyToSpawn, true);
            }

            Game::logger->Log("SGCannon", "Current wave spawn: %i/%i\n", wave, m_Waves.size());

            // All waves completed
            const auto timeLimit = (float_t) self->GetVar<uint32_t>(TimeLimitVariable);
            if (wave >= m_Waves.size()) {
                ActivityTimerStart(self, GameOverTimer, timeLimit, timeLimit);
            } else {
                ActivityTimerStart(self, EndWaveTimer, timeLimit, timeLimit);
            }

            const auto* player = EntityManager::Instance()->GetEntity(self->GetVar<LWOOBJID>(PlayerIDVariable));
            if (player != nullptr) {
                GameMessages::SendPlayFXEffect(player->GetObjectID(), -1, u"SG-start", "");

                GameMessages::SendStartActivityTime(self->GetObjectID(), timeLimit, player->GetSystemAddress());
                Game::logger->Log("SGCannon", "Sending ActivityPause false\n");

                GameMessages::SendActivityPause(self->GetObjectID(), false, player->GetSystemAddress());
            }
        }
    } else if (name == EndWaveTimer) {
        self->SetVar<bool>(WaveStatusVariable, false);
        TimerToggle(self);
        RecordPlayerScore(self);

        if (self->GetVar<uint32_t>(ThisWaveVariable) >= 2) {
            GameMessages::SendActivityPause(self->GetObjectID(), true);
            ActivityTimerStart(self, GameOverTimer, 0.1, 0.1);
            return;
        }

        self->SetVar<uint32_t>(ThisWaveVariable, self->GetVar<uint32_t>(ThisWaveVariable) + 1);
        PlaySceneAnimation(self, u"wave" + GeneralUtils::to_u16string(self->GetVar<uint32_t>(ThisWaveVariable)), true, true, 1.7f);
        NotifyZone(u"wave", self->GetVar<uint32_t>(ThisWaveVariable) + 1);

        Game::logger->Log("SGCannon", "Current wave: %i/%i\n", self->GetVar<uint32_t>(ThisWaveVariable), m_Waves.size());

        if (self->GetVar<uint32_t>(ThisWaveVariable) >= m_Waves.size()) {
            ActivityTimerStart(self, GameOverTimer, 0.1, 0.1);
        } else {
            ActivityTimerStart(self, SpawnWaveTimer, constants.inBetweenWavePause, constants.inBetweenWavePause);
        }

        Game::logger->Log("SGCannon", "Sending ActivityPause true\n");

        GameMessages::SendActivityPause(self->GetObjectID(), true);
        if (self->GetVar<bool>(SuperChargeActiveVariable) && !self->GetVar<bool>(SuperChargePausedVariable)) {
            PauseChargeCannon(self);
        }
    } else if (name == GameOverTimer) {
        auto* player = EntityManager::Instance()->GetEntity(self->GetVar<LWOOBJID>(PlayerIDVariable));
        if (player != nullptr) {
            Game::logger->Log("SGCannon", "Sending ActivityPause true\n");

            GameMessages::SendActivityPause(self->GetObjectID(), true, player->GetSystemAddress());

            /*const auto leftoverCannonballs = EntityManager::Instance()->GetEntitiesInGroup("cannonball");
            if (leftoverCannonballs.empty()) {
                RecordPlayerScore(self);

            } else {
                ActivityTimerStart(self, EndGameBufferTimer, 1, leftoverCannonballs.size());
            }*/

            ActivityTimerStart(self, EndGameBufferTimer, 1, 1);

            TimerToggle(self);
        }
    } else if (name.rfind(DoSpawnTimer, 0) == 0) {
        if (self->GetVar<bool>(GameStartedVariable)) {
            const auto spawnNumber = (uint32_t) std::stoi(name.substr(7));
            const auto& activeSpawns = self->GetVar<std::vector<SGEnemy>>(ActiveSpawnsVariable);
            const auto& toSpawn = activeSpawns.at(spawnNumber);

            if (toSpawn.spawnPaths.empty()) return;
            const auto pathIndex = GeneralUtils::GenerateRandomNumber<size_t>(0, toSpawn.spawnPaths.size() - 1);

            const auto* path = dZoneManager::Instance()->GetZone()->GetPath(
                    toSpawn.spawnPaths.at(pathIndex)
            );

            if (path == nullptr || path->pathWaypoints.empty()) {
                Game::logger->Log("SGCannon", "Missing spawn path %s for enemy %i\n", toSpawn.spawnPaths.at(pathIndex).c_str(), toSpawn.lot);
                return;
            }

            // Moving platforms (subs, Ness) are moved by the client along attached_path.
            const auto isPlatformTarget = path->pathType == PathType::MovingPlatform;

            // Ship paths are authored ~200 under the water (live 1.10 too: y 0.5); the original FollowWaypoints put
            // them on the navmesh, which here is the water surface. Search from above so the surface wins.
            std::vector<NiPoint3> pathWaypoints;
            for (const auto& waypoint : path->pathWaypoints) {
                auto position = waypoint.position;
                float_t surface = 0.0f;
                if (!isPlatformTarget &&
                    dpWorld::Instance().TryGetNavmeshHeight(position + NiPoint3(0.0f, 400.0f, 0.0f), 400.0f, surface)) {
                    position.y = surface;
                }
                pathWaypoints.push_back(position);
            }
            if (!isPlatformTarget && GeneralUtils::GenerateRandomNumber<float_t>(0, 1) < 0.5f) {
                std::reverse(pathWaypoints.begin(), pathWaypoints.end());
            }

            auto info = EntityInfo {};
            info.lot = toSpawn.lot;
            info.spawnerID = self->GetObjectID();
            info.pos = pathWaypoints.at(0);
            if (!isPlatformTarget && pathWaypoints.size() > 1) {
                info.rot = NiQuaternion::LookAt(pathWaypoints.at(0), pathWaypoints.at(1));
            }

            info.settings = {
                new LDFData<SGEnemy>(u"SpawnData", toSpawn),
                new LDFData<std::string>(u"custom_script_server", "scripts/ai/ACT/SG_TARGET.lua"),
                new LDFData<std::string>(u"custom_script_client", "scripts/client/ai/SG_TARGET_CLIENT.lua"),
                new LDFData<std::u16string>(u"groupID", u"SGEnemy;"), // Entity drops the part after the last ;
                // The ship lanes are outside the cannon's ghosting range.
                new LDFData<bool>(u"exclude_from_ghosting", true)
            };
            // Not for ships: for a non-platform object with attached_path the alpha ObjectLoader adds a client-side
            // MovementAI (FUN_00821f90) that walks the authored, underwater path.
            if (isPlatformTarget) {
                info.settings.push_back(new LDFData<std::string>(u"attached_path", path->pathName));
                info.settings.push_back(new LDFData<uint32_t>(u"attached_path_start", 0));
            }

            Game::logger->Log("SGCannon", "Spawning enemy %i on path %s at (%f, %f, %f)\n", toSpawn.lot, path->pathName.c_str(),
                info.pos.x, info.pos.y, info.pos.z);

            auto* enemy = EntityManager::Instance()->CreateEntity(info, nullptr, self);
            EntityManager::Instance()->ConstructEntity(enemy);

            const auto enemyID = enemy->GetObjectID();
            enemy->AddDieCallback([this, self, enemy, name] () {
                // StopGame kills the remaining targets after the game ended: don't score them or re-arm their respawn timers.
                if (!self->GetVar<bool>(GameStartedVariable)) return;
                RegisterHit(self, enemy, name);
            });

            // Moving-platform targets (subs, ducks) are moved by the client itself along attached_path, forward from
            // waypoint 0 at the authored waypoint speeds and waits. The server must not move them too (MovementAI used
            // to drive them at a made-up speed and reversed the path half the time): it follows the same platform
            // simulation for hits and despawns them when the client's copy reaches the last waypoint.
            auto* platform = enemy->GetComponent<MovingPlatformComponent>();
            if (platform != nullptr && platform->HasPath()) {
                platform->StartPathing();

                const auto travelTime = std::max(platform->GetTimeToLastWaypoint(), 0.5f);
                self->AddCallbackTimer(travelTime, [this, self, enemyID, name]() {
                    auto* finished = EntityManager::Instance()->GetEntity(enemyID);
                    if (finished != nullptr && !finished->GetIsDead()) OnTargetFinishedPath(self, finished, name);
                });
            } else {
                // Ships sail straight between the surface-lifted waypoints. Not MovementAI: it routes each leg through
                // the navmesh (bending the lane) and re-snaps every point within +-32, which here can be the sea floor,
                // so ships turned and vanished at random and the hit check used a position the client never showed.
                const auto speed = std::max(toSpawn.initialSpeed * MovementAIComponent::GetBaseSpeed(toSpawn.lot), 1.0f);
                // Same straight lines, cut into ~1 s steps so the client gets a position update every second.
                auto waypoints = std::make_shared<std::vector<NiPoint3>>();
                for (size_t i = 0; i < pathWaypoints.size(); i++) {
                    waypoints->push_back(pathWaypoints[i]);
                    if (i + 1 >= pathWaypoints.size()) break;
                    const auto delta = pathWaypoints[i + 1] - pathWaypoints[i];
                    const auto length = std::sqrt(delta.x * delta.x + delta.y * delta.y + delta.z * delta.z);
                    const auto steps = static_cast<int32_t>(length / speed);
                    for (int32_t step = 1; step < steps; step++) {
                        waypoints->push_back(pathWaypoints[i] + delta * (static_cast<float_t>(step) / steps));
                    }
                }
                MoveShipSegment(self, enemyID, waypoints, 0, speed, name);
            }

            // Save the enemy and tell it to start pathing
            if (enemy != nullptr) {
                const_cast<std::vector<LWOOBJID>&>(self->GetVar<std::vector<LWOOBJID>>(SpawnedObjects)).push_back(enemy->GetObjectID());
                GameMessages::SendPlatformResync(enemy, UNASSIGNED_SYSTEM_ADDRESS);
            }
        }
    } else if (name == EndGameBufferTimer) {
        RecordPlayerScore(self);
        StopGame(self, false);
    }
}

void
SGCannon::OnActivityTimerUpdate(Entity *self, const std::string &name, float_t timeRemaining, float_t elapsedTime) {
    ActivityManager::OnActivityTimerUpdate(self, name, timeRemaining, elapsedTime);
}

void SGCannon::StartGame(Entity *self) {
    NotifyZone(u"game_timelimit", self->GetVar<uint32_t>(TimeLimitVariable));
    NotifyZone(u"Audio_Start_Intro");
    self->SetVar<LOT>(CurrentRewardVariable, LOT_NULL);

    // Reward models are skipped in both galleries: the alpha never showed the model being built, and the end-of-game
    // fly-in (rewardAdded -> zone client createNextVisObject) waits for a ChestGroup object the duck level does not
    // have, which keeps the score window from opening.

    auto* player = EntityManager::Instance()->GetEntity(self->GetVar<LWOOBJID>(PlayerIDVariable));
    if (player != nullptr) {
        // Same id StopActivity saves under: the cannon has no ScriptedActivity component, so GetActivityID is 0.
        GetLeaderboardData(self, player->GetObjectID(), GetGameID(self));
        Game::logger->Log("SGCannon", "Sending ActivityStart\n");
        GameMessages::SendActivityStart(self->GetObjectID(), player->GetSystemAddress());

        GameMessages::SendPlayFXEffect(self->GetObjectID(), -1, u"start", "");

        NotifyZone(u"Clear");
        DoGameStartup(self);

        if (!self->GetVar<bool>(FirstTimeDoneVariable)) {
            TakeActivityCost(self, player->GetObjectID());
        }

        self->SetVar<bool>(FirstTimeDoneVariable, true);
    }

}

void SGCannon::DoGameStartup(Entity *self) {
    ResetVars(self);
    self->SetVar<bool>(GameStartedVariable, true);
    NotifyZone(u"Clear");
    // L_GF_SG.lua starts at wave 1 without a "wave" notify; the UI is only told the next wave after each one ends.
    self->SetVar<uint32_t>(ThisWaveVariable, 0);

    if (constants.firstWaveStartTime < 1) {
        constants.firstWaveStartTime = 1;
    }

    ActivityTimerStart(self, SpawnWaveTimer, constants.firstWaveStartTime,
                       constants.firstWaveStartTime);
}

void SGCannon::SpawnNewModel(Entity *self) {

    // Add a new reward to the existing rewards
    const auto currentReward = self->GetVar<LOT>(CurrentRewardVariable);
    if (currentReward != -1) {
        auto& rewards = const_cast<std::vector<LOT>&>(self->GetVar<std::vector<LOT>>(RewardsVariable));
        rewards.push_back(currentReward);
        NotifyZone(u"rewardAdded", currentReward);
    }

    auto* player = EntityManager::Instance()->GetEntity(self->GetVar<LWOOBJID>(PlayerIDVariable));
    if (player != nullptr) {
        for (auto* rewardModel : EntityManager::Instance()->GetEntitiesInGroup(constants.rewardModelGroup)) {
            uint32_t lootMatrix;
            switch (self->GetVar<uint32_t>(MatrixVariable)) {
                case 1:
                    lootMatrix = constants.scoreLootMatrix1;
                    break;
                case 2:
                    lootMatrix = constants.scoreLootMatrix2;
                    break;
                case 3:
                    lootMatrix = constants.scoreLootMatrix3;
                    break;
                case 4:
                    lootMatrix = constants.scoreLootMatrix4;
                    break;
                case 5:
                    lootMatrix = constants.scoreLootMatrix5;
                    break;
                default:
                    lootMatrix = 0;
            }

            if (lootMatrix != 0) {
                std::unordered_map<LOT, int32_t> toDrop = {};
                toDrop = LootGenerator::Instance().RollLootMatrix(player, lootMatrix);

                for (auto drop : toDrop) {
                    rewardModel->OnFireEventServerSide(self, ModelToBuildEvent, drop.first);
                    self->SetVar<LOT>(CurrentRewardVariable, drop.first);
                }
            }
        }
    }
}

void SGCannon::RemovePlayer(Entity* self, LWOOBJID playerID) {
    CancelSummaryIdleKick(self);

    auto* player = EntityManager::Instance()->GetEntity(playerID);
    if (player == nullptr)
        return;

    auto* playerObject = dynamic_cast<Player*>(player);
    if (playerObject == nullptr)
        return;

    // Each gallery returns to the world it is entered from: the duck gallery to Nimbus Station, the ship gallery to
    // Gnarled Forest. The last non-instance zone was always Gnarled Forest here, so it is not used.
    const LWOMAPID returnZone = self->GetLOT() == 7583 ? 1200 : 1300;
    playerObject->SendToZone(returnZone);
}

// After the end-of-game summary the player has 30 seconds to retry or ask to leave; otherwise they are sent back to the
// world. Each start bumps a counter, so a pending kick from an older summary does nothing.
void SGCannon::StartSummaryIdleKick(Entity* self, LWOOBJID playerID) {
    const auto token = self->GetVar<uint32_t>(u"SummaryKickToken") + 1;
    self->SetVar<uint32_t>(u"SummaryKickToken", token);
    self->SetVar<bool>(u"SummaryKickPending", true);

    self->AddCallbackTimer(30.0f, [this, self, playerID, token]() {
        if (!self->GetVar<bool>(u"SummaryKickPending") || self->GetVar<uint32_t>(u"SummaryKickToken") != token)
            return;
        if (self->GetVar<bool>(GameStartedVariable))
            return;

        Game::logger->Log("SGCannon", "No retry or exit within 30 seconds of the summary, sending the player back\n");
        RemovePlayer(self, playerID);
    });
}

void SGCannon::CancelSummaryIdleKick(Entity* self) {
    self->SetVar<bool>(u"SummaryKickPending", false);
}

void SGCannon::StartChargedCannon(Entity *self, uint32_t optionalTime) {
    optionalTime = optionalTime == 0 ? constants.chargedTime : optionalTime;
    self->SetVar<bool>(SuperChargePausedVariable, false);
    ToggleSuperCharge(self, true);
    ActivityTimerStart(self, SuperChargeTimer, 1, optionalTime);

    if (!self->GetVar<bool>(WaveStatusVariable)) {
        PauseChargeCannon(self);
    }
}

void SGCannon::TimerToggle(Entity *self, bool start) {
    if (start) {
        NotifyCannon(self, u"count", self->GetVar<uint32_t>(TimeLimitVariable));
        self->SetVar<bool>(GameStartedVariable, true);
    } else {
        NotifyCannon(self, u"Stop");
    }
}

void SGCannon::SpawnObject(Entity* self, const SGEnemy& toSpawn, bool spawnNow) {
    auto activeSpawns = self->GetVar<std::vector<SGEnemy>>(ActiveSpawnsVariable);
    activeSpawns.push_back(toSpawn);
    self->SetVar<std::vector<SGEnemy>>(ActiveSpawnsVariable, activeSpawns);

    self->SetVar(SpawnNumberVariable, activeSpawns.size() - 1);
    const auto timerName = DoSpawnTimer + std::to_string(activeSpawns.size() - 1);

    if (spawnNow) {
        if (toSpawn.minSpawnTime > 0 && toSpawn.maxSpawnTime > 0) {
            const auto spawnTime = GeneralUtils::GenerateRandomNumber<float_t>(toSpawn.minSpawnTime, toSpawn.maxSpawnTime);

            ActivityTimerStart(self, timerName, spawnTime, spawnTime);
        } else {
            ActivityTimerStart(self, timerName, 1, 1);
        }
    } else if (toSpawn.respawns) {
        const auto spawnTime = GeneralUtils::GenerateRandomNumber<float_t>(toSpawn.minRespawnTime, toSpawn.maxRespawnTime);

        ActivityTimerStart(self, timerName, spawnTime, spawnTime);
    }
}

void SGCannon::RecordPlayerScore(Entity *self) {
    // Called at the end of each wave (0-based ThisWave): the wave's score is the total minus the earlier waves.
    const auto totalScore = static_cast<int32_t>(self->GetVar<uint32_t>(TotalScoreVariable));
    const auto currentWave = self->GetVar<uint32_t>(ThisWaveVariable);

    auto& playerScores = const_cast<std::vector<int32_t>&>(self->GetVar<std::vector<int32_t>>(PlayerScoresVariable));
    if (playerScores.size() <= currentWave) {
        playerScores.resize(currentWave + 1, 0);
    }

    int32_t earlierWaves = 0;
    for (uint32_t i = 0; i < currentWave; i++) {
        earlierWaves += playerScores[i];
    }

    playerScores[currentWave] = totalScore - earlierWaves;
}

void SGCannon::NotifyZone(const std::u16string& name, int32_t param1, const std::string& paramStr) {
    auto* zoneControl = dZoneManager::Instance()->GetZoneControlObject();
    if (zoneControl == nullptr) return;

    GameMessages::SendNotifyClientZoneObject(zoneControl->GetObjectID(), name, param1, 0, LWOOBJID_EMPTY, paramStr, UNASSIGNED_SYSTEM_ADDRESS);
}

void SGCannon::NotifyCannon(Entity* self, const std::u16string& name, int32_t param1, const std::string& paramStr) {
    GameMessages::SendNotifyClientObject(self->GetObjectID(), name, param1, 0, LWOOBJID_EMPTY, paramStr, UNASSIGNED_SYSTEM_ADDRESS);
}

void SGCannon::PlaySceneAnimation(Entity* self, const std::u16string& animationName, bool onCannon, bool onPlayer, float_t priority) {
    for (auto* cannon : EntityManager::Instance()->GetEntitiesInGroup("cannongroup")) {
        GameMessages::SendPlayAnimation(cannon, animationName, priority);
    }

    if (onCannon) {
        GameMessages::SendPlayAnimation(self, animationName, priority);
    }

    if (onPlayer) {
        auto* player = EntityManager::Instance()->GetEntity(self->GetVar<LWOOBJID>(PlayerIDVariable));
        if (player != nullptr) {
            GameMessages::SendPlayAnimation(player, animationName, priority);
        }
    }
}

void SGCannon::PauseChargeCannon(Entity *self) {
    const auto time = std::max((uint32_t) std::ceil(ActivityTimerGetCurrentTime(self, SuperChargeTimer)), (uint32_t) 1);

    self->SetVar<bool>(SuperChargePausedVariable, true);
    self->SetVar<uint32_t>(CurrentSuperChargedTimeVariable, time);
    NotifyZone(u"charge_counting", time);

    ActivityTimerStop(self, SuperChargeTimer);
}

void SGCannon::StopGame(Entity *self, bool cancel) {
    NotifyZone(u"ReSetSuperCharge");
    NotifyZone(u"HideSuper");

    auto* player = EntityManager::Instance()->GetEntity(self->GetVar<LWOOBJID>(PlayerIDVariable));
    if (player == nullptr)
        return;

    ToggleSuperCharge(self, false);

    // The player won, store all the score and send rewards
    if (!cancel) {
        auto percentage = 0;
        auto misses = self->GetVar<uint32_t>(MissesVariable);
        auto fired = self->GetVar<uint32_t>(ShotsFiredVariable);

        if (fired > 0) {
            percentage = misses / fired;
        }

        auto* missionComponent = player->GetComponent<MissionComponent>();

        if (missionComponent != nullptr && constants.cannonLot == 1864 && self->GetVar<uint32_t>(TotalScoreVariable) >= 25000)
        {
            // For some reason the client thinks this mission is not complete?
            auto* mission = missionComponent->GetMission(229);

            if (mission != nullptr && !mission->IsComplete())
            {
                mission->Complete();
            }
        }

        if (missionComponent != nullptr) {
            missionComponent->Progress(
                MissionTaskType::MISSION_TASK_TYPE_MINIGAME,
                self->GetVar<uint32_t>(TotalScoreVariable),
                self->GetObjectID(),
                "performact_score"
            );
            missionComponent->Progress(MissionTaskType::MISSION_TASK_TYPE_MINIGAME, self->GetVar<uint32_t>(MaxStreakVariable), self->GetObjectID(), "performact_streak");
            missionComponent->Progress(MissionTaskType::MISSION_TASK_TYPE_ACTIVITY, constants.cannonLot, 0, "", self->GetVar<uint32_t>(TotalScoreVariable));
        }

        LootGenerator::Instance().GiveActivityLoot(player, self, GetGameID(self), self->GetVar<uint32_t>(TotalScoreVariable));

        StopActivity(self, player->GetObjectID(), self->GetVar<uint32_t>(TotalScoreVariable),
                self->GetVar<uint32_t>(MaxStreakVariable), percentage);
        // Same order as the original L_NS_SG.lua stopGame: ActivityStop first, then the summary messages.
        GameMessages::SendActivityStop(self->GetObjectID(), false, cancel, player->GetSystemAddress());
        NotifyZone(u"Audio_Final_Wave_Done");

        // Give the player the model rewards they earned
        auto* inventory = player->GetComponent<InventoryComponent>();
        if (inventory != nullptr) {
            for (const auto rewardLot : self->GetVar<std::vector<LOT>>(RewardsVariable)) {
                inventory->AddItem(rewardLot, 1, eInventoryType::MODELS);
            }
        }

        // Alpha L_GF_SG.lua: UI_Score = "total,wave1,wave2,wave3,shots,kills,streak",
        // UI_Rewards = "money,item1Name,item1Image,item1Stack,item2Name,item2Image,item2Stack" (comma-split by the client).
        const auto& waveScores = self->GetVar<std::vector<int32_t>>(PlayerScoresVariable);
        std::string uiScore = std::to_string(self->GetVar<uint32_t>(TotalScoreVariable));
        for (size_t i = 0; i < 3; i++) {
            uiScore += "," + std::to_string(i < waveScores.size() ? waveScores[i] : 0);
        }
        uiScore += ",0,0," + std::to_string(self->GetVar<uint32_t>(MaxStreakVariable)); // shots and kills are not tracked
        NotifyZone(u"UI_Score", 0, uiScore);
        NotifyZone(u"UI_Rewards", 0, std::to_string(self->GetVar<uint32_t>(TotalScoreVariable)) + ",,,,,,");
        self->SetVar<uint32_t>(TotalScoreVariable, 0);

        // The original L_NS_SG.lua requested the leaderboard only after UI_Score/UI_Rewards. The alpha client
        // handles 588 natively on the player's character (LWOCharacterComponent::UpdateLeaderboardUIInformation)
        // and hands the table to the score window, which then switches to shooting_gallery_rewards and runs the
        // summary (achievements, then the "activity" coins queued from SetCurrency, then the window).
        // If the table arrives before UI_Rewards, that message's ToggleScore closes the window again.
        const auto* summaryLeaderboard = LeaderboardManager::GetLeaderboard(GetGameID(self), InfoType::Standings, false, player->GetObjectID());
        GameMessages::SendActivitySummaryLeaderboardData(player->GetObjectID(), summaryLeaderboard, player->GetSystemAddress());
        delete summaryLeaderboard;

        StartSummaryIdleKick(self, player->GetObjectID());

        // The end menu is not in, just send them back to the main world
        //static_cast<Player*>(player)->SendToZone(1300);
    }

    if (cancel) GameMessages::SendActivityStop(self->GetObjectID(), false, cancel, player->GetSystemAddress());
    self->SetVar<bool>(GameStartedVariable, false);
    ActivityTimerStopAllTimers(self);

    // Destroy all spawners
    for (auto* entity : EntityManager::Instance()->GetEntitiesInGroup("SGEnemy")) {
        entity->Kill();
    }

    ResetVars(self);
}

void SGCannon::RegisterHit(Entity* self, Entity* target, const std::string& timerName) 
{
    const auto& spawnInfo = target->GetVar<SGEnemy>(u"SpawnData");

    if (spawnInfo.respawns)
    {
        const auto respawnTime = GeneralUtils::GenerateRandomNumber<float_t>(spawnInfo.minRespawnTime, spawnInfo.maxRespawnTime);

        ActivityTimerStart(self, timerName, respawnTime, respawnTime);
    }

    int score = spawnInfo.score;

    if (score > 0) {
        score += score * GetCurrentBonus(self);

        if (!self->GetVar<bool>(SuperChargeActiveVariable)) {
            self->SetVar<uint32_t>(u"m_curStreak", self->GetVar<uint32_t>(u"m_curStreak") + 1);
        }
    }
    else {
        if (!self->GetVar<bool>(SuperChargeActiveVariable)) {
            self->SetVar<uint32_t>(u"m_curStreak", 0);
        }

        NotifyZone(u"hitFriend");
    }

    auto lastSuperTotal = self->GetVar<uint32_t>(u"LastSuperTotal");

    // Signed: a friendly-target penalty can drop the total below lastSuperTotal, and unsigned math would wrap.
    auto scScore = static_cast<int64_t>(self->GetVar<uint32_t>(TotalScoreVariable)) - static_cast<int64_t>(lastSuperTotal);

    Game::logger->Log("SGCannon", "LastSuperTotal: %i, scScore: %i, constants.chargedPoints: %i\n", 
        lastSuperTotal, static_cast<int32_t>(scScore), constants.chargedPoints
    );

    if (!self->GetVar<bool>(SuperChargeActiveVariable) && scScore >= static_cast<int64_t>(constants.chargedPoints) && score >= 0) {
        StartChargedCannon(self);
        NotifyZone(u"SuperChargeBar", 0, "100");
        self->SetVar<uint32_t>(u"LastSuperTotal", self->GetVar<uint32_t>(TotalScoreVariable));
    }

    UpdateStreak(self);

    GameMessages::SendNotifyClientShootingGalleryScore(self->GetObjectID(), UNASSIGNED_SYSTEM_ADDRESS,
        0.0f,
        score,
        target->GetObjectID(),
        target->GetPosition()
    );

    auto newScore = (int) self->GetVar<uint32_t>(TotalScoreVariable) + score;

    if (newScore < 0) {
        newScore = 0;
    }

    self->SetVar<uint32_t>(TotalScoreVariable, newScore);

    NotifyZone(u"updatescore", newScore);

    NotifyZone(u"beatHighScore", 0, std::to_string(newScore));

    auto* player = EntityManager::Instance()->GetEntity(self->GetVar<LWOOBJID>(PlayerIDVariable));
    if (player == nullptr) return;

    auto missionComponent = player->GetComponent<MissionComponent>();
    if (missionComponent == nullptr) return;

    missionComponent->Progress(MissionTaskType::MISSION_TASK_TYPE_SMASH, spawnInfo.lot, self->GetObjectID());
}

// L_ACT_SG_TARGET.lua onArrived/onPlatformAtLastWaypoint: a target at its last waypoint despawns and tells the gallery,
// which respawns it (L_GF_SG.lua checkSpawn) and, in the NS duck gallery, takes points for an escaped scoring target
// (L_ZONE_SG_NS_SERVER.lua targetEscaped).
void SGCannon::OnTargetFinishedPath(Entity* self, Entity* target, const std::string& timerName) {
    if (!self->GetVar<bool>(GameStartedVariable)) return;

    const auto spawnInfo = target->GetVar<SGEnemy>(u"SpawnData");

    if (constants.targetEscapedPenalty > 0 && spawnInfo.score > 0 && self->GetVar<bool>(WaveStatusVariable)) {
        NotifyZone(u"targetEscaped");

        const auto newScore = static_cast<int64_t>(self->GetVar<uint32_t>(TotalScoreVariable)) - constants.targetEscapedPenalty;
        // The alpha script leaves the score alone rather than dropping it below zero.
        if (newScore >= 0) {
            self->SetVar<uint32_t>(TotalScoreVariable, static_cast<uint32_t>(newScore));
            NotifyCannon(self, u"updateScore", static_cast<int32_t>(newScore));
            NotifyZone(u"updatescore", static_cast<int32_t>(newScore));
        }
    }

    if (spawnInfo.respawns) {
        const auto respawnTime = GeneralUtils::GenerateRandomNumber<float_t>(spawnInfo.minRespawnTime, spawnInfo.maxRespawnTime);
        ActivityTimerStart(self, timerName, std::max(respawnTime, 1.0f), std::max(respawnTime, 1.0f));
    }

    // Silent removal: Kill() would run the die callback and score the target as a hit.
    if (spawnInfo.despawnOnLastWaypoint) {
        EntityManager::Instance()->DestroyEntity(target);
    }
}

void SGCannon::UpdateStreak(Entity* self) 
{
    const auto streakBonus = GetCurrentBonus(self);

    const auto curStreak = self->GetVar<uint32_t>(u"m_curStreak");

    const auto marks = curStreak % 3;

    NotifyZone(u"cStreak", 0, std::to_string(curStreak));

    if (curStreak >= 0 && curStreak < 13) {
        if (marks == 1) {
            NotifyZone(u"Mark1");
        }
        else if (marks == 2) {
            NotifyZone(u"Mark2");
        }
        else if (marks == 0 && curStreak > 0) {
            self->SetVar<float_t>(u"StreakBonus", streakBonus);
            NotifyZone(u"ShowStreak", 0, std::to_string(static_cast<int32_t>(streakBonus) + 1)); // streak multiplier, as alpha SG_CANNON.lua sent it
            NotifyZone(u"Mark3");
        }
        else {
            self->SetVar<float_t>(u"StreakBonus", streakBonus);
            NotifyZone(u"UnMarkAll");
        }
    }
    auto maxStreak = self->GetVar<uint32_t>(MaxStreakVariable);
    if (maxStreak < curStreak) self->SetVar<uint32_t>(MaxStreakVariable, curStreak);
}

float_t SGCannon::GetCurrentBonus(Entity* self) 
{
    auto streak = self->GetVar<uint32_t>(u"m_curStreak");

    if (streak > 12) {
        streak = 12;
    }

    return streak / 3;
}

void SGCannon::ToggleSuperCharge(Entity *self, bool enable) {
    if (enable && self->GetVar<bool>(SuperChargeActiveVariable))
        return;

    auto* player = EntityManager::Instance()->GetEntity(self->GetVar<LWOOBJID>(PlayerIDVariable));

    if (player == nullptr) {
        Game::logger->Log("SGCannon", "Player not found in toggle super charge\n");
        return;
    }

    auto* inventoryComponent = player->GetComponent<InventoryComponent>();
    auto* selfInventoryComponent = self->GetComponent<InventoryComponent>();

    if (inventoryComponent == nullptr || selfInventoryComponent == nullptr) {
        Game::logger->Log("SGCannon", "Inventory component not found\n");
        return;
    }

    auto equippedItems = inventoryComponent->GetEquippedItems();

    Game::logger->Log("SGCannon", "Player has %d equipped items\n", equippedItems.size());

    auto skillID = constants.cannonSkill;
    auto coolDown = constants.cannonRefireRate;

    if (enable) {
        Game::logger->Log("SGCannon", "Player is activating super charge\n");
        selfInventoryComponent->UpdateSlot("greeble_r", { ObjectIDManager::GenerateRandomObjectID(), 6505, 1, 0 });
        selfInventoryComponent->UpdateSlot("greeble_l", { ObjectIDManager::GenerateRandomObjectID(), 6506, 1, 0 });

        // TODO: Equip items
        skillID = constants.cannonSuperChargeSkill;
        coolDown = 400;
    } else {
        selfInventoryComponent->UpdateSlot("greeble_r", { ObjectIDManager::GenerateRandomObjectID(), 0, 0, 0 });
        selfInventoryComponent->UpdateSlot("greeble_l", { ObjectIDManager::GenerateRandomObjectID(), 0, 0, 0 });
        
        NotifyZone(u"SuperChargeBar", 0, "0");

        Game::logger->Log("SGCannon", "Player disables super charge\n");
        
        // TODO: Unequip items
        for (const auto& equipped : equippedItems) {
            if (equipped.first == "special_r" || equipped.first == "special_l") {
                Game::logger->Log("SGCannon", "Trying to unequip a weapon, %i\n", equipped.second.lot);

                auto* item = inventoryComponent->FindItemById(equipped.second.id);

                if (item != nullptr) {
                    inventoryComponent->UnEquipItem(item);
                }
                else {
                    Game::logger->Log("SGCannon", "Item not found, %i\n", equipped.second.lot);
                }
            }
        }

        self->SetVar<uint32_t>(NumberOfChargesVariable, 0);
    }

    auto* shootingGalleryComponent = self->GetComponent<ShootingGalleryComponent>();

    if (shootingGalleryComponent == nullptr) {
        return;
    }

    DynamicShootingGalleryParams properties = shootingGalleryComponent->GetDynamicParams();
    
    properties.cannonFOV = constants.cannonFOV;
    properties.cannonVelocity = constants.cannonVelocity;
    properties.cannonRefireRate = constants.cannonRefireRate;
    properties.cannonMinDistance = constants.cannonMinDistance;
    properties.cannonTimeout = static_cast<float_t>(constants.cannonTimeout);

    shootingGalleryComponent->SetDynamicParams(properties);

    EntityManager::Instance()->SerializeEntity(self);
    EntityManager::Instance()->SerializeEntity(player);

    NotifyCannon(self, u"cbskill", static_cast<int32_t>(skillID));
    self->SetVar<bool>(SuperChargeActiveVariable, enable);
}

std::vector<std::vector<SGEnemy>> SGCannon::GetWaves(LOT cannonLot) {
    if (cannonLot == 7583) return GetDuckWaves();

    return {
        // Wave 1
        {
            // Ship 1
            {
                std::vector<std::string> { "Wave_1_Ship_1", "Wave_1_Ship_3" },
                6015, 0.0, 2.0, true, 0.0, 2.0,
                2.0, 1500, false, 0.0, 1.0,
                1.0, false, true
            },

            // Ship 2
            {
                std::vector<std::string> { "Wave_1_Ship_2", "Wave_1_Ship_4" },
                6300, 0.0, 2.0, true, 0.0, 2.0,
                2.0, 500, false, 0.0, 1.0,
                1.0, false, true
            },

            // Sub 1
            {
                std::vector<std::string> { "Wave_1_Sub_1", "Wave_1_Sub_2" },
                6016, 0.0, 2.0, true, 0.0, 2.0,
                10.0, 1000, false, 0.0, 1.0,
                1.0, true, true
            },

            // Sub 2
            {
                std::vector<std::string> { "Wave_2_Sub_1", "Wave_2_Sub_2" },
                6016, 0.0, 2.0, true, 0.0, 2.0,
                2.0, 1000, false, 0.0, 1.0,
                1.0, true, true
            },

            // Friendly
            {
                std::vector<std::string> { "Wave_3_FShip_1", "Wave_3_FShip_2" },
                2168,0.0,5.0,true, 2.0, 5.0,
                1.0, -1000, false, 0.0, 1.0,
                1.0, false,true
            }
        },

        // Wave 2
        {
            // Ship 1
            {
                std::vector<std::string> { "Wave_1_Ship_1", "Wave_1_Ship_3" },
                6015, 0.0, 2.0, true, 0.0, 2.0,
                2.0, 1500, false, 0.0, 1.0,
                1.0, false, true
            },

            // Ship 2
            {
                std::vector<std::string> { "Wave_1_Ship_2", "Wave_1_Ship_4" },
                6300, 0.0, 2.0, true, 0.0, 2.0,
                2.0, 500, false, 0.0, 1.0,
                1.0, false, true
            },

            // Ship 3
            {
                std::vector<std::string> { "Wave_2_Ship_1" },
                6300, 0.0, 2.0, true, 0.0, 2.0,
                2.0, 500, false, 0.0, 1.0,
                1.0, false, true
            },

            // Ship 4
            {
                std::vector<std::string> { "Wave_2_Ship_2" },
                6015, 0.0, 2.0, true, 0.0, 2.0,
                2.0, 500, false, 0.0, 1.0,
                1.0, false, true
            },

            // Sub 1
            {
                std::vector<std::string> { "Wave_1_Sub_1", "Wave_1_Sub_2" },
                6016, 0.0, 2.0, true, 0.0, 2.0,
                2.0, 1000, false, 0.0, 1.0,
                1.0, true, true
            },

            // Sub 2
            {
                std::vector<std::string> { "Wave_2_Sub_1", "Wave_2_Sub_2" },
                6016, 0.0, 2.0, true, 0.0, 2.0,
                2.0, 1000, false, 0.0, 1.0,
                1.0, true, true
            },

            // Duck
            {
                std::vector<std::string> { "Wave_1_Duck_1", "Wave_1_Duck_2" },
                5946, 5.0, 10.0, true, 5.0, 10.0,
                4.0, 5000, false, 0.0, 1.0,
                1.0, false, true
            },

            // Friendly
            {
                std::vector<std::string> { "Wave_3_FShip_1", "Wave_3_FShip_2" },
                2168,0.0,5.0,true, 2.0, 5.0,
                1.0, -1000, false, 0.0, 1.0,
                1.0, false,true
            }
        },

        // Wave 3
        {
            // Ship 1
            {
                std::vector<std::string> { "Wave_1_Ship_1", "Wave_1_Ship_3" },
                6015, 0.0, 2.0, true, 0.0, 2.0,
                2.0, 1500, false, 0.0, 1.0,
                1.0, false, true
            },

            // Ship 2
            {
                std::vector<std::string> { "Wave_1_Ship_2", "Wave_1_Ship_4" },
                6300, 0.0, 2.0, true, 0.0, 2.0,
                2.0, 500, false, 0.0, 1.0,
                1.0, false, true
            },

            // Ship 3
            {
                std::vector<std::string> { "Wave_2_Ship_1", "Wave_2_Ship_2" },
                6015, 0.0, 2.0, true, 0.0, 2.0,
                2.0, 500, false, 0.0, 1.0,
                1.0, false, true
            },

            // Ship 4
            {
                std::vector<std::string> { "Wave_3_Ship_1", "Wave_3_Ship_2" },
                6300, 0.0, 2.0, true, 0.0, 2.0,
                2.0, 1500, false, 0.0, 1.0,
                1.0, false, true
            },

            // Sub 1
            {
                std::vector<std::string> { "Wave_1_Sub_1", "Wave_1_Sub_2" },
                6016, 0.0, 2.0, true, 0.0, 2.0,
                2.0, 1000, false, 0.0, 1.0,
                1.0, true, true
            },

            // Sub 2
            {
                std::vector<std::string> { "Wave_2_Sub_1", "Wave_2_Sub_2" },
                6016, 0.0, 2.0, true, 0.0, 2.0,
                2.0, 1000, false, 0.0, 1.0,
                1.0, true, true
            },

            // Sub 3
            {
                std::vector<std::string> { "Wave_3_Sub_1", "Wave_3_Sub_2" },
                6016, 0.0, 2.0, true, 0.0, 2.0,
                2.0, 1000, false, 0.0, 1.0,
                1.0, true, true
            },

            // Duck
            {
                std::vector<std::string> { "Wave_1_Duck_1", "Wave_1_Duck_2" },
                5946, 5.0, 10.0, true, 5.0, 10.0,
                4.0, 5000, false, 0.0, 1.0,
                1.0, false, true
            },

            // Ness
            {
                std::vector<std::string> { "Wave_1_Ness_1", "Wave_1_Ness_2", "Wave_2_Ness_1" },
                2565, 10.0, 15.0, true, 10.0, 15.0,
                2.0, 10000, false, 0.0, 1.0,
                1.0, true, true
            },

            // Friendly 1
            {
                std::vector<std::string> { "Wave_3_FShip_1", "Wave_3_FShip_2" },
                2168,0.0,5.0,true, 2.0, 5.0,
                1.0, -1000, false, 0.0, 1.0,
                1.0, false,true
            },

            // Friendly 2
            {
                std::vector<std::string> { "Wave_3_FShip_1", "Wave_3_FShip_2" },
                2168,0.0,5.0,true, 2.0, 5.0,
                1.0, -1000, false, 0.0, 1.0,
                1.0, false,true
            }
        }
    };
}

void SGCannon::ResetVars(Entity *self) {
    m_ShipMotion.clear();
    self->SetVar<uint32_t>(SpawnNumberVariable, 0);
    self->SetVar<uint32_t>(CurrentSpawnNumberVariable, 0);
    self->SetVar<uint32_t>(ThisWaveVariable, 0);
    self->SetVar<uint32_t>(GameScoreVariable, 0);
    self->SetVar<uint32_t>(GameTimeVariable, 0);
    self->SetVar<bool>(GameStartedVariable, false);
    self->SetVar<uint32_t>(ShotsFiredVariable, 0);
    self->SetVar<uint32_t>(MaxStreakVariable, 0);
    self->SetVar<uint32_t>(MissesVariable, 0);
    self->SetVar<uint32_t>(CurrentStreakVariable, 0);
    self->SetVar<uint32_t>(CurrentSuperChargedTimeVariable, 0);
    self->SetVar<std::vector<uint32_t>>(StreakBonusVariable, {});
    self->SetVar<uint32_t>(LastSuperTotalVariable, 0);
    self->SetVar<LOT>(CurrentRewardVariable, LOT_NULL);
    self->SetVar<std::vector<LOT>>(RewardsVariable, {});
    self->SetVar<uint32_t>(TotalScoreVariable, 0);

    const_cast<std::vector<SGEnemy>&>(self->GetVar<std::vector<SGEnemy>>(ActiveSpawnsVariable)).clear();
    self->SetVar<std::vector<SGEnemy>>(ActiveSpawnsVariable, {});

    const_cast<std::vector<LWOOBJID>&>(self->GetVar<std::vector<LWOOBJID>>(SpawnedObjects)).clear();
    self->SetVar<std::vector<LWOOBJID>>(SpawnedObjects, {});

    if (self->GetVar<bool>(InitVariable)) {
        ToggleSuperCharge(self, false);
    }

    self->SetVar<uint32_t>(ImpactSkillVariale, constants.impactSkillID);
    self->SetVar<std::vector<int32_t>>(PlayerScoresVariable, {});
    ActivityTimerStopAllTimers(self);
}

SGConstants SGCannon::GetConstants(LOT cannonLot) {
    if (cannonLot == 7583) return GetDuckConstants();

    return {
        Vector3 { -908.542480, 229.773178, -908.542480 },
        Quaternion { 0.91913521289825, 0, 0.39394217729568, 0 },
        1864,
        34,
        1822,
        Vector3 { 6.652, -2, 1.5 },
        157,
        129.0,
        30.0,
        800.0,
        Vector3 { 0, 4.3, 9 },
        6297,
        1822,
        249,
        228,
        -1,
        58.6,
        true,
        2,
        10,
        25000,
        "QBRewardGroup",
        1864,
        50000,
        157,
        100000,
        187,
        200000,
        188,
        400000,
        189,
        800000,
        190,
        4.0,
        7.0,
        0,      // no escape penalty in GF
        true,   // the alpha client never casts skill 228 either: resolve shots on the server
        129.0,  // skill 228 -> behavior 1886 projectile_speed
        8.0,    // impact skill 34 -> behavior 89 radius
        10      // behavior 89 max targets
    };
}

std::vector<std::vector<SGEnemy>> SGCannon::GetDuckWaves() {
    // Generated from the alpha L_ZONE_SG_NS_SERVER.lua targetSettings (AddSpawn arguments in order). Paths listed
    // twice there (Row_Switch_*) are kept twice: they weight the random path pick.
    return {
        // Wave 1
        {
            // Ducks 1
            {
                std::vector<std::string> { "Row_1_Ducks_1", "Row_2_Ducks_1", "Row_3_Ducks_1" },
                6920, 0.0, 1.0, true, 2.0, 8.0,
                2.0, 1500, false, 0.0, 1.0,
                1.0, true, true
            },

            // Ducks 2
            {
                std::vector<std::string> { "Row_2_Ducks_3", "Row_3_Ducks_3" },
                6919, 0.0, 1.0, true, 2.0, 8.0,
                10.0, 1000, false, 0.0, 1.0,
                1.0, true, true
            },

            // Ducks 3
            {
                std::vector<std::string> { "Row_1_Ducks_1", "Row_2_Ducks_2", "Row_3_Ducks_3" },
                6920, 0.0, 2.0, true, 2.0, 8.0,
                2.0, 1500, true, 0.5, 1.0,
                3.0, true, true
            },

            // Ducks 4
            {
                std::vector<std::string> { "Row_1_Ducks_3", "Row_2_Ducks_3", "Row_3_Ducks_3" },
                6918, 1.0, 3.0, true, 2.0, 8.0,
                10.0, 1000, true, 0.5, 1.0,
                3.0, true, true
            },

            // Bulls Eye
            {
                std::vector<std::string> { "Mid_Row_2_5", "Mid_Row_3_5" },
                7801, 15.0, 20.0, false, 10.0, 15.0,
                1.0, 5000, false, 0.0, 1.0,
                1.0, true, true
            },

            // Friendly 1
            {
                std::vector<std::string> { "Mid_Row_1_1", "Mid_Row_1_2", "Mid_Row_1_3", "Mid_Row_1_4" },
                7800, 1.0, 8.0, false, 2.0, 8.0,
                1.0, -1000, false, 0.0, 1.0,
                1.0, true, true
            },

            // Friendly 2
            {
                std::vector<std::string> { "Mid_Row_2_1", "Mid_Row_2_2", "Mid_Row_2_3", "Mid_Row_2_4" },
                7800, 5.0, 12.0, false, 2.0, 8.0,
                1.0, -1000, false, 0.0, 1.0,
                1.0, true, true
            },

            // Friendly 3
            {
                std::vector<std::string> { "Mid_Row_3_1", "Mid_Row_3_2" },
                7800, 10.0, 18.0, false, 2.0, 8.0,
                1.0, -1000, false, 0.0, 1.0,
                1.0, true, true
            },

            // Friendly 4
            {
                std::vector<std::string> { "Mid_Row_3_3", "Mid_Row_3_4" },
                7800, 15.0, 20.0, false, 2.0, 8.0,
                1.0, -1000, false, 0.0, 1.0,
                1.0, true, true
            }
        },

        // Wave 2
        {
            // Ducks 1
            {
                std::vector<std::string> { "Row_1_Ducks_1", "Row_2_Ducks_1", "Row_3_Ducks_1" },
                6918, 0.0, 1.0, true, 2.0, 8.0,
                2.0, 1500, false, 0.0, 1.0,
                1.0, true, true
            },

            // Ducks 2
            {
                std::vector<std::string> { "Row_1_Ducks_2", "Row_2_Ducks_2", "Row_3_Ducks_2" },
                6920, 0.0, 1.0, true, 2.0, 8.0,
                2.0, 500, false, 0.0, 1.0,
                1.0, true, true
            },

            // Ducks 3
            {
                std::vector<std::string> { "Row_1_Ducks_3", "Row_2_Ducks_3", "Row_3_Ducks_3", "Row_Switch_2_1", "Row_Switch_2_1" },
                6919, 0.0, 2.0, true, 2.0, 8.0,
                10.0, 1000, true, 0.25, 1.0,
                3.0, true, true
            },

            // Ducks 4
            {
                std::vector<std::string> { "Row_1_Ducks_1", "Row_2_Ducks_1", "Row_3_Ducks_1" },
                6918, 0.0, 2.0, true, 2.0, 8.0,
                2.0, 1500, true, 0.25, 1.0,
                4.0, true, true
            },

            // Ducks 5
            {
                std::vector<std::string> { "Row_1_Ducks_2", "Row_2_Ducks_2", "Row_3_Ducks_2" },
                6920, 1.0, 3.0, true, 2.0, 8.0,
                2.0, 500, true, 0.5, 1.0,
                3.0, true, true
            },

            // Ducks 6
            {
                std::vector<std::string> { "Row_1_Ducks_3", "Row_2_Ducks_3", "Row_3_Ducks_3", "Row_Switch_2_2", "Row_Switch_2_2" },
                6919, 1.0, 4.0, true, 2.0, 8.0,
                10.0, 1000, true, 0.75, 0.5,
                4.0, true, true
            },

            // Bulls Eye
            {
                std::vector<std::string> { "Mid_Row_1_3", "Mid_Row_2_5", "Mid_Row_3_5" },
                7801, 1.0, 8.0, false, 10.0, 15.0,
                1.0, 5000, false, 0.0, 1.0,
                1.0, true, true
            },

            // Bulls Eye 2
            {
                std::vector<std::string> { "Mid_Row_2_7", "Mid_Row_3_7", "Mid_Row_1_7", "Mid_Row_2_6", "Mid_Row_3_6", "Mid_Row_1_6" },
                7801, 10.0, 15.0, false, 10.0, 15.0,
                5.0, 5000, false, 0.0, 1.0,
                1.0, true, true
            },

            // Friendly
            {
                std::vector<std::string> { "Mid_Row_1_1", "Mid_Row_1_2", "Mid_Row_1_3", "Mid_Row_1_4" },
                7800, 10.0, 18.0, false, 10.0, 15.0,
                1.0, -1000, false, 0.0, 1.0,
                1.0, true, true
            },

            // Friendly
            {
                std::vector<std::string> { "Mid_Row_2_1", "Mid_Row_2_2", "Mid_Row_2_3", "Mid_Row_2_4" },
                7800, 21.0, 27.0, false, 10.0, 15.0,
                1.0, -1000, false, 0.0, 1.0,
                1.0, true, true
            },

            // Friendly 3
            {
                std::vector<std::string> { "Mid_Row_3_1", "Mid_Row_3_2" },
                7800, 1.0, 8.0, false, 2.0, 4.0,
                1.0, -1000, false, 0.0, 1.0,
                1.0, true, true
            },

            // Friendly 4
            {
                std::vector<std::string> { "Mid_Row_3_3", "Mid_Row_3_4" },
                7800, 5.0, 10.0, false, 2.0, 5.0,
                1.0, -1000, false, 0.0, 1.0,
                1.0, true, true
            }
        },

        // Wave 3
        {
            // Ducks 1
            {
                std::vector<std::string> { "Row_1_Ducks_1", "Row_2_Ducks_1", "Row_3_Ducks_1" },
                6919, 0.0, 2.0, true, 2.0, 8.0,
                2.0, 1500, false, 0.0, 1.0,
                1.0, true, true
            },

            // Ducks 2
            {
                std::vector<std::string> { "Row_1_Ducks_2", "Row_2_Ducks_2", "Row_3_Ducks_2" },
                6918, 0.0, 2.0, true, 2.0, 8.0,
                2.0, 500, false, 0.0, 1.0,
                1.0, true, true
            },

            // Ducks 3
            {
                std::vector<std::string> { "Row_1_Ducks_3", "Row_2_Ducks_3", "Row_3_Ducks_3" },
                6920, 0.0, 2.0, true, 2.0, 8.0,
                10.0, 1000, false, 0.0, 1.0,
                1.0, true, true
            },

            // Ducks 4
            {
                std::vector<std::string> { "Row_1_Ducks_4", "Row_2_Ducks_4", "Row_3_Ducks_4" },
                6919, 0.0, 2.0, true, 2.0, 8.0,
                10.0, 1000, false, 0.0, 1.0,
                1.0, true, true
            },

            // Ducks 5
            {
                std::vector<std::string> { "Row_1_Ducks_3", "Row_2_Ducks_3", "Row_3_Ducks_3", "Row_Switch_2_1", "Row_Switch_2_1" },
                6919, 0.0, 2.0, true, 2.0, 8.0,
                10.0, 1000, true, 0.25, 1.0,
                3.0, true, true
            },

            // Ducks 6
            {
                std::vector<std::string> { "Row_1_Ducks_1", "Row_2_Ducks_1", "Row_3_Ducks_1", "Row_Switch_2_2", "Row_Switch_2_2" },
                6918, 0.0, 2.0, true, 2.0, 8.0,
                5.0, 1500, true, 0.25, 1.0,
                4.0, true, true
            },

            // Ducks 7
            {
                std::vector<std::string> { "Row_1_Ducks_2", "Row_2_Ducks_2", "Row_3_Ducks_2", "Row_Switch_1_1", "Row_Switch_1_1" },
                6920, 1.0, 3.0, true, 2.0, 8.0,
                5.0, 500, true, 0.5, 1.0,
                3.0, true, true
            },

            // Ducks 8
            {
                std::vector<std::string> { "Row_1_Ducks_3", "Row_2_Ducks_3", "Row_3_Ducks_3", "Row_Switch_1_2", "Row_Switch_1_2" },
                6919, 1.0, 4.0, true, 2.0, 8.0,
                10.0, 1000, true, 0.75, 0.5,
                4.0, true, true
            },

            // Bulls Eye
            {
                std::vector<std::string> { "Mid_Row_2_5", "Mid_Row_1_5" },
                7801, 5.0, 10.0, false, 10.0, 15.0,
                1.0, 5000, false, 0.0, 1.0,
                1.0, true, true
            },

            // Bulls Eye 2
            {
                std::vector<std::string> { "Mid_Row_2_7", "Mid_Row_1_7" },
                7801, 10.0, 15.0, false, 10.0, 15.0,
                5.0, 5000, false, 0.0, 1.0,
                1.0, true, true
            },

            // Bulls Eye 3
            {
                std::vector<std::string> { "Mid_Row_2_6", "Mid_Row_1_6" },
                7801, 15.0, 20.0, false, 10.0, 15.0,
                5.0, 5000, false, 0.0, 1.0,
                1.0, true, true
            },

            // Bonus
            {
                std::vector<std::string> { "Upper_1_1", "Upper_1_2" },
                5877, 18.0, 20.0, false, 0.0, 2.0,
                2.0, 10000, false, 0.0, 1.0,
                1.0, true, true
            },

            // Friendly 1
            {
                std::vector<std::string> { "Mid_Row_1_1", "Mid_Row_1_2" },
                7800, 0.0, 5.0, false, 10.0, 15.0,
                1.0, -1000, false, 0.0, 1.0,
                1.0, true, true
            },

            // Friendly 2
            {
                std::vector<std::string> { "Mid_Row_1_3", "Mid_Row_1_4" },
                7800, 10.0, 15.0, false, 10.0, 15.0,
                1.0, -1000, false, 0.0, 1.0,
                1.0, true, true
            },

            // Friendly 3
            {
                std::vector<std::string> { "Mid_Row_2_1", "Mid_Row_2_2" },
                7800, 20.0, 25.0, false, 10.0, 15.0,
                1.0, -1000, false, 0.0, 1.0,
                1.0, true, true
            },

            // Friendly 4
            {
                std::vector<std::string> { "Mid_Row_2_3", "Mid_Row_2_4" },
                7800, 5.0, 12.0, false, 2.0, 5.0,
                1.0, -1000, false, 0.0, 1.0,
                1.0, true, true
            },

            // Friendly 5
            {
                std::vector<std::string> { "Mid_Row_3_1", "Mid_Row_3_2" },
                7800, 12.0, 18.0, false, 2.0, 4.0,
                1.0, -1000, false, 0.0, 1.0,
                1.0, true, true
            },

            // Friendly 6
            {
                std::vector<std::string> { "Mid_Row_3_3", "Mid_Row_3_4" },
                7800, 18.0, 22.0, false, 2.0, 5.0,
                1.0, -1000, false, 0.0, 1.0,
                1.0, true, true
            }
        }
    };
}

SGConstants SGCannon::GetDuckConstants() {
    // Alpha L_ZONE_SG_NS_SERVER.lua CONSTANTS. It keeps the GF player start and the GF cannonball LOTs (1822/6297);
    // the duck balls come from its skills 397/398 instead.
    return {
        Vector3 { -908.542480, 229.773178, -908.542480 },
        Quaternion { 0.91913521289825, 0, 0.39394217729568, 0 },
        7583,
        396,
        7833,
        Vector3 { 6.652, 0, -1.188 },
        157,
        220.0,
        130.0,
        400.0,
        Vector3 { 0, 4.3, 9 },
        6297,
        1822,
        398,
        397,
        -1,
        25.0,
        true,
        2,
        10,
        25000,
        "QBRewardGroup",
        7583,
        50000,
        279,
        100000,
        280,
        200000,
        281,
        400000,
        282,
        800000,
        283,
        4.0,
        4.0,
        1000,
        true,
        375.0,  // skill 397 -> behavior 4415 projectile_speed
        6.0,    // skill 396 -> behavior 4414 radius
        1       // skill 396 -> behavior 4414 max targets
    };
}
