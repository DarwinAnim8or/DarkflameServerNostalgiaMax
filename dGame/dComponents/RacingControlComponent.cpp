/**
 * Thanks to Simon for his early research on the racing system.
 */

#include "RacingControlComponent.h"

#include "CharacterComponent.h"
#include "DestroyableComponent.h"
#include "EntityManager.h"
#include "GameMessages.h"
#include "InventoryComponent.h"
#include "Item.h"
#include "MissionComponent.h"
#include "ModuleAssemblyComponent.h"
#include "Player.h"
#include "PossessableComponent.h"
#include "PossessorComponent.h"
#include "RacingTaskParam.h"
#include "Spawner.h"
#include "VehiclePhysicsComponent.h"
#include "dServer.h"
#include "dZoneManager.h"
#include "dConfig.h"

#include <algorithm>
#include <cmath>

namespace {
    // "Design Test vehicle". GF_RACE_SERVER.lua gives every player 7703, "Racing Vehicle Min Balanced", but that one has no
    // skill component, so it can't fire anything. This one has the same model.
    constexpr LOT LOANER_CAR_LOT = 6990;

    // "Car Heat Seaking Missle" and "Car Landmine Spawn"; the fire button (left mouse or Alt) switches between them
    constexpr TSkillID MISSILE_SKILL = 410;
    constexpr TSkillID LANDMINE_SKILL = 412;

    // "Car Landmine", spawned by the skill. Its CAR_LANDMINE_SERVER.lua was never in the client, see UpdateLandmines.
    constexpr LOT LANDMINE_LOT = 7865;

    // How close a car has to come to set off a landmine, and how long its own car can't
    constexpr float LANDMINE_RADIUS = 8.0f;
    constexpr float LANDMINE_OWNER_TIME = 2.0f;

    // Seconds before a wrecked practice target is replaced, and how far it's parked from the middle of the track
    constexpr float PRACTICE_TARGET_TIME = 3.0f;
    constexpr float PRACTICE_TARGET_OFFSET = 15.0f;

    // "MG - Obj M Blue", the start marks; their "placement" setting is the grid position (1-6)
    constexpr LOT START_MARK_LOT = 4843;

    // Time for the client to load the car before the player is put in it
    constexpr float LOANER_PREPARE_TIME = 3.0f;

    // Possess anyway if the client hasn't answered PrepareForPossession by then
    constexpr float LOANER_POSSESS_TIME = 6.0f;

    // Pause between possessing the car and the countdown, and the length of the countdown (RACE_EVENTS.lua)
    constexpr float COUNTDOWN_DELAY = 0.5f;
    constexpr float COUNTDOWN_TIME = 3.0f;

    // How many planes a car may miss, for instance by cutting a corner or a hitch in the position updates
    constexpr uint32_t PLANE_LOOKAHEAD = 3;

    // Seconds of driving backwards before the wrong way sign shows
    constexpr float WRONG_WAY_TIME = 1.0f;

    // A car this far below the lowest nearby path point has fallen off; in GF the road never drops more than 2 below it
    constexpr float FALL_DEPTH = 25.0f;

    // How far beyond the path's planes a car may be
    constexpr float OFF_TRACK_MARGIN = 100.0f;

    // Seconds off the track before a car is reset
    constexpr float OFF_TRACK_TIME = 0.75f;

    // Seconds between a crash and the reset
    constexpr float CRASH_RESET_DELAY = 1.5f;

    // Time for the client to load the replacement car, and to possess it anyway if it doesn't answer
    constexpr float RESET_PREPARE_TIME = 1.0f;
    constexpr float RESET_POSSESS_TIME = 3.0f;

    // Height above the path to drop the replacement car from
    constexpr float RESET_HEIGHT = 5.0f;

    // How far from the car the client may report a hit
    constexpr float MAX_HIT_DISTANCE = 100.0f;

    // Activity user data slots, see setPlayerScores in RACE_STATES.lua
    constexpr int DATA_LAP = 3;

    std::string FormatRaceTime(const float time) {
        const auto hundredths = static_cast<int>(time * 100.0f);
        char buffer[32];
        snprintf(buffer, sizeof(buffer), "%02d:%02d:%02d", hundredths / 6000, (hundredths / 100) % 60, hundredths % 100);

        return buffer;
    }

    float DistanceToSegment(const NiPoint3 &point, const NiPoint3 &from, const NiPoint3 &to) {
        const auto segment = to - from;
        const auto lengthSquared = segment.DotProduct(segment);

        if (lengthSquared <= 0.0f) {
            return NiPoint3::Distance(point, from);
        }

        const auto along = std::min(std::max((point - from).DotProduct(segment) / lengthSquared, 0.0f), 1.0f);

        return NiPoint3::Distance(point, from + segment * along);
    }
}

#ifndef M_PI
#define M_PI 3.14159265358979323846264338327950288
#endif

RacingControlComponent::RacingControlComponent(Entity *parent)
    : Component(parent) {
    m_PathName = u"MainPath";
    m_RemainingLaps = 3;
    m_LeadingPlayer = LWOOBJID_EMPTY;
    m_RaceBestTime = 0;
    m_RaceBestLap = 0;
    m_Started = false;
    m_StartTimer = 0;
    m_Loaded = false;
    m_LoadedPlayers = 0;
    m_LoadTimer = 0;
    m_Finished = 0;
    m_StartTime = 0;
    m_EmptyTimer = 0;
    m_SoloRacing = Game::config->GetValue("solo_racing") == "1";

    // Select the main world ID as fallback when a player fails to load.

    const auto worldID = Game::server->GetZoneID();

    // The alpha has no way to build a car for this race, and its race flow isn't implemented yet.
    m_LoanerCars = worldID == 1303;

    switch (worldID) {
        case 1203:
            m_ActivityID = 42;
            m_MainWorld = 1200;
            break;

        case 1303:
            m_ActivityID = 39;
            m_MainWorld = 1300;
            break;

        case 1403:
            m_ActivityID = 54;
            m_MainWorld = 1400;
            break;

        default:
            m_ActivityID = 42;
            m_MainWorld = 1200;
            break;
    }
}

RacingControlComponent::~RacingControlComponent() {}

void RacingControlComponent::OnPlayerLoaded(Entity *player) {
    if (m_LoanerCars) {
        SpawnLoanerCar(player);

        return;
    }

    // If the race has already started, send the player back to the main world.
    if (m_Loaded) {
        auto *playerInstance = dynamic_cast<Player *>(player);

        playerInstance->SendToZone(m_MainWorld);

        return;
    }

    const auto objectID = player->GetObjectID();

    m_LoadedPlayers++;

    Game::logger->Log("RacingControlComponent", "Loading player %i\n",
                      m_LoadedPlayers);

    m_LobbyPlayers.push_back(objectID);
}

void RacingControlComponent::SpawnLoanerCar(Entity *player) {
    if (player == nullptr) {
        return;
    }

    const auto playerID = player->GetObjectID();

    for (const auto &loaner : m_LoanerCarList) {
        if (loaner.playerID == playerID) {
            return;
        }
    }

    // Find the first free slot.
    uint32_t slot = 0;
    while (std::any_of(m_LoanerCarList.begin(), m_LoanerCarList.end(),
                       [slot](const LoanerCar &loaner) { return loaner.slot == slot; })) {
        ++slot;
    }

    auto marks = EntityManager::Instance()->GetEntitiesByLOT(START_MARK_LOT);

    if (marks.empty()) {
        Game::logger->Log("RacingControlComponent", "No start marks (LOT %i), can't spawn a loaner car\n", START_MARK_LOT);

        return;
    }

    std::sort(marks.begin(), marks.end(), [](Entity *a, Entity *b) {
        return a->GetVarAsString(u"placement") < b->GetVarAsString(u"placement");
    });

    // With more players than marks, stack the extra cars above the marks.
    const auto *mark = marks[slot % marks.size()];
    const auto position = mark->GetDefaultPosition() + NiPoint3::UNIT_Y * (static_cast<float>(slot / marks.size()) * 8.0f);
    const auto rotation = mark->GetDefaultRotation();

    GameMessages::SendTeleport(playerID, position, rotation, player->GetSystemAddress(), true, true);

    // No parent: the client's RACE_CLIENT.lua onChildLoaded expects the full race setup for child vehicles.
    EntityInfo info{};
    info.lot = LOANER_CAR_LOT;
    info.pos = position;
    info.rot = rotation;
    info.spawnerID = m_Parent->GetObjectID();

    auto *car = EntityManager::Instance()->CreateEntity(info);

    EntityManager::Instance()->ConstructEntity(car);

    LoanerCar loaner{};
    loaner.playerID = playerID;
    loaner.vehicleID = car->GetObjectID();
    loaner.slot = slot;
    loaner.lastPosition = position;
    loaner.startPosition = position;
    loaner.startRotation = rotation;
    loaner.name = player->GetCharacter() != nullptr ? player->GetCharacter()->GetName() : "";
    m_LoanerCarList.push_back(loaner);

    // Loads the race UI. It can only be filled in once it's there, see UpdateLoanerCars.
    NotifyRaceClient(u"pushStateRace", player->GetSystemAddress());
    NotifyRaceClient(u"SetActivityParams", player->GetSystemAddress(), m_ActivityID);

    Game::logger->Log("RacingControlComponent", "Loaner car %llu for player %llu on mark %u at (%f, %f, %f)\n",
                      loaner.vehicleID, playerID, slot + 1, position.x, position.y, position.z);
}

void RacingControlComponent::UpdateLoanerCars(float deltaTime) {
    // Remove the cars of players who left.
    auto left = false;

    for (auto it = m_LoanerCarList.begin(); it != m_LoanerCarList.end();) {
        if (EntityManager::Instance()->GetEntity(it->playerID) != nullptr) {
            ++it;

            continue;
        }

        EntityManager::Instance()->DestroyEntity(it->vehicleID);
        EntityManager::Instance()->DestroyEntity(it->replacementID);

        it = m_LoanerCarList.erase(it);
        left = true;
    }

    if (left) {
        EntityManager::Instance()->SerializeEntity(m_Parent);
    }

    auto joined = false;

    for (auto &loaner : m_LoanerCarList) {
        const auto *player = EntityManager::Instance()->GetEntity(loaner.playerID);

        loaner.timer += deltaTime;

        if (loaner.possessed) {
            UpdateLoanerRace(loaner, player, deltaTime);

            continue;
        }

        if (!loaner.prepared && loaner.timer >= LOANER_PREPARE_TIME) {
            loaner.prepared = true;
            loaner.uiShown = true;
            joined = true;

            NotifyRaceClient(u"reSetRaceGUI", player->GetSystemAddress(), 0, 0, LWOOBJID_EMPTY, std::to_string(m_RemainingLaps));
            NotifyRaceClient(u"SetPath", player->GetSystemAddress(), 0, 0, LWOOBJID_EMPTY, GeneralUtils::UTF16ToWTF8(m_PathName));

            // The client's race timers only run for players in the activity, see Serialize.
            EntityManager::Instance()->SerializeEntity(m_Parent);

            GameMessages::SendPrepareForPossession(loaner.playerID, loaner.vehicleID, player->GetSystemAddress());

            // Show this player who is driving the cars that were already here.
            for (const auto &other : m_LoanerCarList) {
                if (other.possessed) {
                    GameMessages::SendSetPossessedObject(other.playerID, other.vehicleID, player->GetSystemAddress());
                }
            }
        } else if (loaner.timer >= LOANER_POSSESS_TIME) {
            Game::logger->Log("RacingControlComponent", "No ReadyToPossess from player %llu, possessing anyway\n", loaner.playerID);

            PossessLoanerCar(loaner);
        }
    }

    UpdateLoanerPositions(joined);
    UpdateLandmines(deltaTime);
    UpdatePracticeTarget(deltaTime);
}

void RacingControlComponent::NotifyRaceClient(const std::u16string &name, const SystemAddress &sysAddr, int32_t param1,
                                              int32_t param2, LWOOBJID paramObj, const std::string &paramStr) const {
    GameMessages::SendNotifyClientZoneObject(m_Parent->GetObjectID(), name, param1, param2, paramObj, paramStr, sysAddr);
}

void RacingControlComponent::UpdateLoanerRace(LoanerCar &loaner, const Entity *player, float deltaTime) {
    const auto &sysAddr = player->GetSystemAddress();

    if (!loaner.countdown) {
        if (loaner.timer >= COUNTDOWN_DELAY) {
            loaner.countdown = true;

            // Not the wheels: VehicleUnlockInput doesn't release those (0x00cada3a).
            GameMessages::SendVehicleLockInput(loaner.vehicleID, false, sysAddr);

            // Hides the "Race" matchmaking panel (Racing_Join.gfx), which otherwise stays up for the whole race.
            NotifyRaceClient(u"StartRace", sysAddr);
            NotifyRaceClient(u"StartCountDown", sysAddr);
            NotifyRaceClient(u"ActivityStart", sysAddr);
        }

        return;
    }

    auto *car = EntityManager::Instance()->GetEntity(loaner.vehicleID);

    if (car == nullptr) {
        return;
    }

    if (!loaner.racing && loaner.place == 0) {
        if (loaner.timer >= COUNTDOWN_DELAY + COUNTDOWN_TIME) {
            loaner.racing = true;
            loaner.lastPosition = car->GetPosition();

            GameMessages::SendVehicleUnlockInput(loaner.vehicleID, false, sysAddr);

            NotifyRaceClient(u"ActivityTimers", sysAddr, 0, 0, loaner.playerID, "StartTotalTime,false");
        }

        return;
    }

    if (loaner.racing) {
        loaner.raceTime += deltaTime;
        loaner.lapTime += deltaTime;
    }

    if (loaner.resetting) {
        UpdateLoanerReset(loaner, player, deltaTime);

        return;
    }

    // The client doesn't tell us when a car falls off the track, only when it crashes (see OnRequestDie).
    loaner.offTrackTimer = IsLoanerOffTrack(loaner, car->GetPosition()) ? loaner.offTrackTimer + deltaTime : 0;

    if (loaner.offTrackTimer >= OFF_TRACK_TIME) {
        const auto &fallen = car->GetPosition();

        Game::logger->Log("RacingControlComponent", "Player %llu is off the track at (%f, %f, %f), next plane %u\n",
                          loaner.playerID, fallen.x, fallen.y, fallen.z, loaner.nextPlane);

        StartLoanerReset(loaner, 0);

        return;
    }

    if (!loaner.racing) {
        return;
    }

    const auto *path = dZoneManager::Instance()->GetZone()->GetPath(GeneralUtils::UTF16ToWTF8(m_PathName));

    if (path == nullptr || path->pathWaypoints.empty()) {
        return;
    }

    const auto planeCount = static_cast<uint32_t>(path->pathWaypoints.size());
    const auto position = car->GetPosition();
    const auto movement = position - loaner.lastPosition;

    // Each waypoint is a plane across the track. Crossing the next one forward is progress; crossing the first one again
    // after the rest is a lap.
    for (uint32_t i = 0; i < PLANE_LOOKAHEAD; ++i) {
        const auto plane = (loaner.nextPlane + i) % planeCount;
        const auto &waypoint = path->pathWaypoints[plane];
        const auto forward = waypoint.rotation.GetForwardVector();

        const auto before = (loaner.lastPosition - waypoint.position).DotProduct(forward);
        const auto after = (position - waypoint.position).DotProduct(forward);

        if (before >= 0.0f || after < 0.0f) {
            continue;
        }

        // Other parts of the track cross the same infinite plane.
        const auto crossing = loaner.lastPosition + movement * (before / (before - after));

        if ((crossing - waypoint.position).Length() > waypoint.racing.planeWidth * 0.5f) {
            continue;
        }

        // The cars start right behind the first plane, so crossing it only counts after a trip around the track.
        const auto finishedLap = loaner.nextPlane + i >= planeCount || (loaner.nextPlane == 0 && loaner.planesCrossed > 0);

        loaner.nextPlane = (plane + 1) % planeCount;
        loaner.planesCrossed += i + 1;

        if (finishedLap) {
            loaner.planesCrossed = plane + 1;

            OnLoanerLap(loaner, player);
        }

        break;
    }

    loaner.lastPosition = position;

    // Wrong way sign
    const auto &previousPlane = path->pathWaypoints[(loaner.nextPlane + planeCount - 1) % planeCount];
    const auto speed = deltaTime > 0.0f ? movement.DotProduct(previousPlane.rotation.GetForwardVector()) / deltaTime : 0.0f;

    // The car's position doesn't change every update, so only moving forward clears the timer.
    if (speed < -5.0f) {
        loaner.wrongWayTimer += deltaTime;
    } else if (speed > 5.0f) {
        loaner.wrongWayTimer = 0;
    }

    const auto wrongWay = loaner.racing && loaner.wrongWayTimer >= WRONG_WAY_TIME;

    if (wrongWay != loaner.wrongWay) {
        loaner.wrongWay = wrongWay;

        NotifyRaceClient(wrongWay ? u"WrongWayTrue" : u"WrongWayFalse", sysAddr);
    }
}

bool RacingControlComponent::IsLoanerOffTrack(const LoanerCar &loaner, const NiPoint3 &position) const {
    const auto *path = dZoneManager::Instance()->GetZone()->GetPath(GeneralUtils::UTF16ToWTF8(m_PathName));

    if (path == nullptr || path->pathWaypoints.empty()) {
        return false;
    }

    const auto planeCount = static_cast<uint32_t>(path->pathWaypoints.size());

    // While racing, only the part of the track the car should be on: it may have landed on a lower part. After the finish
    // the car is free to drive around, so then any part will do.
    const auto first = loaner.racing ? loaner.nextPlane + planeCount - 2 : 0;
    const auto segments = loaner.racing ? 3 : planeCount;

    auto nearTrack = false;
    auto lowest = 0.0f;

    for (uint32_t i = 0; i < segments; ++i) {
        const auto &from = path->pathWaypoints[(first + i) % planeCount];
        const auto &to = path->pathWaypoints[(first + i + 1) % planeCount];

        const auto x = to.position.x - from.position.x;
        const auto z = to.position.z - from.position.z;
        const auto lengthSquared = x * x + z * z;

        auto along = 0.0f;

        if (lengthSquared > 0.0f) {
            along = ((position.x - from.position.x) * x + (position.z - from.position.z) * z) / lengthSquared;
            along = std::min(std::max(along, 0.0f), 1.0f);
        }

        const auto offsetX = position.x - from.position.x - x * along;
        const auto offsetZ = position.z - from.position.z - z * along;
        const auto reach = std::max(from.racing.planeWidth, to.racing.planeWidth) * 0.5f + OFF_TRACK_MARGIN;

        if (offsetX * offsetX + offsetZ * offsetZ > reach * reach) {
            continue;
        }

        const auto height = std::min(from.position.y, to.position.y);

        lowest = nearTrack ? std::min(lowest, height) : height;
        nearTrack = true;
    }

    return !nearTrack || position.y < lowest - FALL_DEPTH;
}

void RacingControlComponent::StartLoanerReset(LoanerCar &loaner, float delay) {
    if (loaner.resetting) {
        return;
    }

    loaner.resetting = true;
    loaner.resetTimer = -delay;
    loaner.offTrackTimer = 0;
}

void RacingControlComponent::UpdateLoanerReset(LoanerCar &loaner, const Entity *player, float deltaTime) {
    loaner.resetTimer += deltaTime;

    if (loaner.resetTimer < 0) {
        return;
    }

    // The player gets a new car instead of having theirs moved: the client ignores the position we serialize for a car it
    // drives itself, and its Teleport handler (0x00cacc5f) puts the car on whatever is highest there, like a cave roof.
    if (loaner.replacementID == LWOOBJID_EMPTY) {
        auto position = loaner.startPosition;
        auto rotation = loaner.startRotation;

        const auto *path = dZoneManager::Instance()->GetZone()->GetPath(GeneralUtils::UTF16ToWTF8(m_PathName));

        if (path != nullptr && !path->pathWaypoints.empty()) {
            const auto planeCount = static_cast<uint32_t>(path->pathWaypoints.size());

            // The last reset point among the planes crossed in this lap; on later laps the first plane always counts.
            const auto crossed = std::min(loaner.planesCrossed, planeCount);

            for (uint32_t i = 1; i <= crossed; ++i) {
                const auto &waypoint = path->pathWaypoints[(loaner.nextPlane + planeCount - i) % planeCount];

                if (!waypoint.racing.isResetNode) {
                    continue;
                }

                // Upright, facing along the track.
                position = waypoint.position + NiPoint3::UNIT_Y * RESET_HEIGHT;
                const auto forward = waypoint.rotation.GetForwardVector();
                rotation = NiQuaternion::CreateFromAxisAngle(NiPoint3::UNIT_Y, std::atan2(forward.x, forward.z));

                break;
            }
        }

        EntityInfo info{};
        info.lot = LOANER_CAR_LOT;
        info.pos = position;
        info.rot = rotation;
        info.spawnerID = m_Parent->GetObjectID();

        auto *replacement = EntityManager::Instance()->CreateEntity(info);

        EntityManager::Instance()->ConstructEntity(replacement);

        loaner.replacementID = replacement->GetObjectID();

        Game::logger->Log("RacingControlComponent", "Resetting player %llu to (%f, %f, %f) in loaner car %llu\n",
                          loaner.playerID, position.x, position.y, position.z, loaner.replacementID);

        return;
    }

    if (!loaner.replacementPrepared) {
        if (loaner.resetTimer >= RESET_PREPARE_TIME) {
            loaner.replacementPrepared = true;

            // Answered with ReadyToPossess, see OnReadyToPossess.
            GameMessages::SendPrepareForPossession(loaner.playerID, loaner.replacementID, player->GetSystemAddress());
        }
    } else if (loaner.resetTimer >= RESET_POSSESS_TIME) {
        FinishLoanerReset(loaner);
    }
}

void RacingControlComponent::FinishLoanerReset(LoanerCar &loaner) {
    const auto wreckID = loaner.vehicleID;

    loaner.vehicleID = loaner.replacementID;
    loaner.replacementID = LWOOBJID_EMPTY;
    loaner.replacementPrepared = false;
    loaner.resetting = false;
    loaner.offTrackTimer = 0;
    loaner.wrongWayTimer = 0;

    const auto *car = EntityManager::Instance()->GetEntity(loaner.vehicleID);

    if (car != nullptr) {
        loaner.lastPosition = car->GetPosition();
    }

    // The client lets go of the old car itself (0x00c65ad3), so that one has to exist until then.
    PossessLoanerCar(loaner);

    EntityManager::Instance()->DestroyEntity(wreckID);
}

void RacingControlComponent::OnLoanerLap(LoanerCar &loaner, const Entity *player) {
    const auto &sysAddr = player->GetSystemAddress();
    const auto oldLap = loaner.lap + 1;

    loaner.lap++;

    if (loaner.bestLapTime == 0 || loaner.lapTime < loaner.bestLapTime) {
        loaner.bestLapTime = loaner.lapTime;
    }

    Game::logger->Log("RacingControlComponent", "Player %llu finished lap %u in %s\n", loaner.playerID, loaner.lap,
                      FormatRaceTime(loaner.lapTime).c_str());

    loaner.lapTime = 0;

    const auto finished = loaner.lap >= m_RemainingLaps;

    EntityManager::Instance()->SerializeEntity(m_Parent);

    NotifyRaceClient(u"ActivityTimers", sysAddr, 0, oldLap, loaner.playerID, finished ? "StartNewLapTime,true" : "StartNewLapTime,false");

    // ActivityTimers shows the lap from the activity data, which only arrives after it.
    NotifyRaceClient(u"LapNumber", sysAddr, std::min<int32_t>(loaner.lap + 1, m_RemainingLaps));

    if (!finished) {
        return;
    }

    loaner.racing = false;

    // The first free place. The client only shows as many places as there are players, so don't count those who left.
    uint32_t place = 1;
    while (std::any_of(m_LoanerCarList.begin(), m_LoanerCarList.end(),
                       [place](const LoanerCar &other) { return other.place == place; })) {
        ++place;
    }

    loaner.place = place;

    NotifyRaceClient(u"Driver_Finished", UNASSIGNED_SYSTEM_ADDRESS, 0, 0, loaner.playerID);
    NotifyRaceClient(u"RaceFinishHideUI", sysAddr);

    // Clients that haven't finished themselves ignore these.
    for (const auto &other : m_LoanerCarList) {
        if (other.place == 0) {
            continue;
        }

        // RACE_CLIENT.lua reads these as name, total time, best lap.
        NotifyRaceClient(u"place_" + GeneralUtils::to_u16string(other.place), UNASSIGNED_SYSTEM_ADDRESS, 0, 0, other.playerID,
                         other.name + "," + FormatRaceTime(other.raceTime) + "," + FormatRaceTime(other.bestLapTime) + "," + std::to_string(other.place));
    }
}

void RacingControlComponent::UpdateLoanerPositions(bool force) {
    std::vector<const LoanerCar *> order;

    for (const auto &loaner : m_LoanerCarList) {
        if (loaner.uiShown) {
            order.push_back(&loaner);
        }
    }

    std::stable_sort(order.begin(), order.end(), [](const LoanerCar *a, const LoanerCar *b) {
        // Finished players keep their place.
        if (a->place != b->place) {
            return a->place != 0 && (b->place == 0 || a->place < b->place);
        }

        if (a->lap != b->lap) {
            return a->lap > b->lap;
        }

        return a->planesCrossed > b->planesCrossed;
    });

    std::vector<std::string> names;

    for (const auto *loaner : order) {
        names.push_back(loaner->name);
    }

    if (!force && names == m_LoanerPositions) {
        return;
    }

    // Also clear the rows of players who left.
    for (size_t i = 0; i < std::max(names.size(), m_LoanerPositions.size()); ++i) {
        NotifyRaceClient(u"SetDriverPos", UNASSIGNED_SYSTEM_ADDRESS, static_cast<int32_t>(i + 1), 0, LWOOBJID_EMPTY,
                         i < names.size() ? names[i] : "");
    }

    m_LoanerPositions = names;
}

void RacingControlComponent::OnRacingPlayerClientEvent(Entity *player, Entity *vehicle, uint32_t eventType, LWOOBJID objectID) {
    auto *target = EntityManager::Instance()->GetEntity(objectID);

    // Only the car they are driving themselves.
    if (!IsDrivingLoanerCar(player, vehicle) || target == nullptr || target->GetIsDead()) {
        return;
    }

    // 8163-8167: barricade, imagination crate, crate, chest and barrel. 7577 and 7680: imagination pickups.
    const auto lot = target->GetLOT();
    const auto smashable = lot >= 8163 && lot <= 8167;

    if (!smashable && lot != 7577 && lot != 7680) {
        return;
    }

    if (NiPoint3::Distance(vehicle->GetPosition(), target->GetPosition()) > MAX_HIT_DISTANCE) {
        Game::logger->Log("RacingControlComponent", "Player %llu hit %i (event %u) from too far away\n", player->GetObjectID(), lot, eventType);

        return;
    }

    // The driver's client already played this and ignores a second death; the others still have to see it.
    target->Smash(vehicle->GetObjectID(), smashable && lot != 8164 ? VIOLENT : SILENT);
}

bool RacingControlComponent::IsDrivingLoanerCar(const Entity *player, const Entity *vehicle) const {
    if (player == nullptr || vehicle == nullptr) {
        return false;
    }

    return std::any_of(m_LoanerCarList.begin(), m_LoanerCarList.end(), [player, vehicle](const LoanerCar &loaner) {
        return loaner.possessed && loaner.playerID == player->GetObjectID() && loaner.vehicleID == vehicle->GetObjectID();
    });
}

void RacingControlComponent::OnLoanerCarSkill(const Entity *vehicle, TSkillID skillID) {
    const auto loaner = std::find_if(m_LoanerCarList.begin(), m_LoanerCarList.end(), [vehicle](const LoanerCar &entry) {
        return entry.vehicleID == vehicle->GetObjectID();
    });

    if (loaner == m_LoanerCarList.end() || skillID != loaner->weapon) {
        return;
    }

    Game::logger->Log("RacingControlComponent", "Player %llu fired %s\n", loaner->playerID,
                      skillID == MISSILE_SKILL ? "a missile" : "a landmine");

    if (skillID == LANDMINE_SKILL) {
        // The skill has just spawned it, so it's the one we don't know yet.
        for (const auto *mine : EntityManager::Instance()->GetEntitiesByLOT(LANDMINE_LOT)) {
            const auto mineID = mine->GetObjectID();

            if (std::none_of(m_Landmines.begin(), m_Landmines.end(), [mineID](const CarLandmine &entry) { return entry.mineID == mineID; })) {
                m_Landmines.push_back({mineID, loaner->vehicleID, 0.0f});
            }
        }
    }

    const auto *player = EntityManager::Instance()->GetEntity(loaner->playerID);
    auto *car = EntityManager::Instance()->GetEntity(loaner->vehicleID);

    if (player == nullptr || car == nullptr) {
        return;
    }

    // The client fires the car's first skill, so take the old one away.
    loaner->weapon = skillID == MISSILE_SKILL ? LANDMINE_SKILL : MISSILE_SKILL;

    GameMessages::SendRemoveSkill(car, skillID, player->GetSystemAddress());
    GameMessages::SendAddSkill(car, loaner->weapon, 0, player->GetSystemAddress());
}

bool RacingControlComponent::OnLoanerCarProjectileImpact(const Entity *vehicle, LWOOBJID targetID) {
    // The missile's own damage would destroy the car while someone is still in it.
    return targetID != vehicle->GetObjectID() && WreckCar(targetID, vehicle->GetObjectID());
}

bool RacingControlComponent::WreckCar(LWOOBJID vehicleID, LWOOBJID sourceID) {
    if (vehicleID == LWOOBJID_EMPTY) {
        return false;
    }

    auto *vehicle = EntityManager::Instance()->GetEntity(vehicleID);

    if (vehicle == nullptr) {
        return false;
    }

    if (vehicleID == m_PracticeTargetID) {
        if (!m_PracticeTargetWrecked) {
            m_PracticeTargetWrecked = true;
            m_PracticeTargetTimer = PRACTICE_TARGET_TIME;

            Game::logger->Log("RacingControlComponent", "Car %llu wrecked the practice target\n", sourceID);

            GameMessages::SendDie(vehicle, sourceID, sourceID, true, VIOLENT, u"", 0, 0, 0, false, false, 0);
        }

        return true;
    }

    for (auto &loaner : m_LoanerCarList) {
        if (loaner.vehicleID != vehicleID && loaner.replacementID != vehicleID) {
            continue;
        }

        // Not on the grid, and not while it's being reset.
        if (loaner.vehicleID == vehicleID && loaner.possessed && !loaner.resetting && (loaner.racing || loaner.place != 0)) {
            Game::logger->Log("RacingControlComponent", "Car %llu wrecked the car of player %llu\n", sourceID, loaner.playerID);

            // Unlike a crash, the driver's client doesn't know about this yet.
            GameMessages::SendDie(vehicle, sourceID, sourceID, true, VIOLENT, u"", 0, 0, 0, false, false, 0);

            StartLoanerReset(loaner, CRASH_RESET_DELAY);
        }

        return true;
    }

    return false;
}

void RacingControlComponent::UpdateLandmines(float deltaTime) {
    for (auto it = m_Landmines.begin(); it != m_Landmines.end();) {
        auto *mine = EntityManager::Instance()->GetEntity(it->mineID);

        // SpawnBehavior also removes them after a while.
        if (mine == nullptr || mine->GetIsDead()) {
            it = m_Landmines.erase(it);

            continue;
        }

        it->age += deltaTime;

        const auto position = mine->GetPosition();
        auto hit = LWOOBJID_EMPTY;

        for (const auto &loaner : m_LoanerCarList) {
            const auto *car = EntityManager::Instance()->GetEntity(loaner.vehicleID);

            if (car == nullptr || !loaner.possessed || loaner.resetting ||
                (loaner.vehicleID == it->ownerID && it->age < LANDMINE_OWNER_TIME)) {
                continue;
            }

            // A fast car moves further than the size of a mine between two position updates.
            if (DistanceToSegment(position, loaner.mineCheckPosition, car->GetPosition()) <= LANDMINE_RADIUS) {
                hit = loaner.vehicleID;

                break;
            }
        }

        if (hit == LWOOBJID_EMPTY) {
            ++it;

            continue;
        }

        const auto ownerID = it->ownerID;

        it = m_Landmines.erase(it);

        Game::logger->Log("RacingControlComponent", "Car %llu drove over a landmine of car %llu\n", hit, ownerID);

        mine->Smash(LWOOBJID_EMPTY, VIOLENT);
        WreckCar(hit, ownerID);
    }

    for (auto &loaner : m_LoanerCarList) {
        const auto *car = EntityManager::Instance()->GetEntity(loaner.vehicleID);

        if (car != nullptr) {
            loaner.mineCheckPosition = car->GetPosition();
        }
    }
}

void RacingControlComponent::UpdatePracticeTarget(float deltaTime) {
    if (m_PracticeTargetWrecked) {
        m_PracticeTargetTimer -= deltaTime;

        if (m_PracticeTargetTimer > 0) {
            return;
        }

        EntityManager::Instance()->DestroyEntity(m_PracticeTargetID);

        m_PracticeTargetID = LWOOBJID_EMPTY;
        m_PracticeTargetWrecked = false;
    }

    if (m_PracticeTargetID != LWOOBJID_EMPTY || m_LoanerCarList.empty()) {
        return;
    }

    const auto *path = dZoneManager::Instance()->GetZone()->GetPath(GeneralUtils::UTF16ToWTF8(m_PathName));

    if (path == nullptr || path->pathWaypoints.size() < 3) {
        return;
    }

    // Halfway between the second and third plane, about 300 ahead of the grid.
    const auto &from = path->pathWaypoints[1];
    const auto forward = from.rotation.GetForwardVector();
    const auto right = NiPoint3(forward.z, 0.0f, -forward.x);

    EntityInfo info{};
    info.lot = LOANER_CAR_LOT;
    info.pos = (from.position + path->pathWaypoints[2].position) * 0.5f + right * PRACTICE_TARGET_OFFSET + NiPoint3::UNIT_Y * RESET_HEIGHT;
    info.rot = NiQuaternion::CreateFromAxisAngle(NiPoint3::UNIT_Y, std::atan2(forward.x, forward.z));
    info.spawnerID = m_Parent->GetObjectID();

    auto *target = EntityManager::Instance()->CreateEntity(info);

    EntityManager::Instance()->ConstructEntity(target);

    m_PracticeTargetID = target->GetObjectID();

    Game::logger->Log("RacingControlComponent", "Practice target %llu at (%f, %f, %f)\n", m_PracticeTargetID, info.pos.x, info.pos.y, info.pos.z);
}

void RacingControlComponent::OnReadyToPossess(Entity *player, LWOOBJID vehicleID) {
    if (player == nullptr) {
        return;
    }

    for (auto &loaner : m_LoanerCarList) {
        if (loaner.playerID != player->GetObjectID()) {
            continue;
        }

        // Only their own car, and only when we asked.
        if (loaner.vehicleID == vehicleID && loaner.prepared && !loaner.possessed) {
            PossessLoanerCar(loaner);
        } else if (loaner.resetting && loaner.replacementPrepared && loaner.replacementID == vehicleID) {
            FinishLoanerReset(loaner);
        }

        return;
    }
}

void RacingControlComponent::PossessLoanerCar(LoanerCar &loaner) {
    loaner.possessed = true;
    loaner.timer = 0;

    auto *player = EntityManager::Instance()->GetEntity(loaner.playerID);
    auto *car = EntityManager::Instance()->GetEntity(loaner.vehicleID);

    if (player == nullptr || car == nullptr) {
        return;
    }

    loaner.mineCheckPosition = car->GetPosition();

    // From here on the client's position updates are the car's, see ClientPackets::HandleClientPositionUpdate.
    auto *possessorComponent = player->GetComponent<PossessorComponent>();

    if (possessorComponent != nullptr) {
        possessorComponent->SetPossessable(loaner.vehicleID);
    }

    auto *characterComponent = player->GetComponent<CharacterComponent>();

    if (characterComponent != nullptr) {
        characterComponent->SetIsRacing(true);
        characterComponent->SetVehicleObjectID(loaner.vehicleID);
    }

    GameMessages::SendSetPossessedObject(loaner.playerID, loaner.vehicleID, UNASSIGNED_SYSTEM_ADDRESS);

    // The client should switch to the driving controls and vehicle camera itself (0x00cad7c0), this makes sure of it.
    GameMessages::SendSetPlayerControlScheme(player, SCHEME_DRIVING);

    // A replacement car starts without skills; keep the weapon the player had.
    if (loaner.weapon == 0) {
        loaner.weapon = MISSILE_SKILL;
    }

    GameMessages::SendAddSkill(car, loaner.weapon, 0, player->GetSystemAddress());

    Game::logger->Log("RacingControlComponent", "Player %llu is driving loaner car %llu\n", loaner.playerID, loaner.vehicleID);
}

void RacingControlComponent::LoadPlayerVehicle(Entity *player,
                                               bool initialLoad) {
    // Load the player's vehicle.

    if (player == nullptr) {
        return;
    }

    auto *inventoryComponent = player->GetComponent<InventoryComponent>();

    if (inventoryComponent == nullptr) {
        return;
    }

    // Find the player's vehicle.

    auto *item = inventoryComponent->FindItemByLot(8092);

    if (item == nullptr) {
        Game::logger->Log("RacingControlComponent", "Failed to find item\n");

        return;
    }

    // Calculate the vehicle's starting position.

    auto *path = dZoneManager::Instance()->GetZone()->GetPath(
        GeneralUtils::UTF16ToWTF8(m_PathName));

    auto startPosition = path->pathWaypoints[0].position + NiPoint3::UNIT_Y * 3;

    const auto spacing = 15;

    // This sometimes spawns the vehicle out of the map if there are lots of
    // players loaded.

    const auto range = m_LoadedPlayers * spacing;

    startPosition =
        startPosition + NiPoint3::UNIT_Z * ((m_LeadingPlayer / 2) +
                                            m_RacingPlayers.size() * spacing);

    auto startRotation =
        NiQuaternion::LookAt(startPosition, startPosition + NiPoint3::UNIT_X);

    auto angles = startRotation.GetEulerAngles();

    angles.y -= M_PI;

    startRotation = NiQuaternion::FromEulerAngles(angles);

    Game::logger->Log("RacingControlComponent",
                      "Start position <%f, %f, %f>, <%f, %f, %f>\n",
                      startPosition.x, startPosition.y, startPosition.z,
                      angles.x * (180.0f / M_PI), angles.y * (180.0f / M_PI),
                      angles.z * (180.0f / M_PI));

    // Make sure the player is at the correct position.

    GameMessages::SendTeleport(player->GetObjectID(), startPosition,
                               startRotation, player->GetSystemAddress(), true,
                               true);

    // Spawn the vehicle entity.

    EntityInfo info{};
    info.lot = 8092;
    info.pos = startPosition;
    info.rot = startRotation;
    info.spawnerID = m_Parent->GetObjectID();

    auto *carEntity =
        EntityManager::Instance()->CreateEntity(info, nullptr, m_Parent);

    // Make the vehicle a child of the racing controller.
    m_Parent->AddChild(carEntity);

    auto *destroyableComponent =
        carEntity->GetComponent<DestroyableComponent>();

    // Setup the vehicle stats.
    if (destroyableComponent != nullptr) {
        destroyableComponent->SetMaxImagination(60);
        destroyableComponent->SetImagination(0);
    }

    // Setup the vehicle as being possessed by the player.
    auto *possessableComponent =
        carEntity->GetComponent<PossessableComponent>();

    if (possessableComponent != nullptr) {
        possessableComponent->SetPossessor(player->GetObjectID());
    }

    // Load the vehicle's assemblyPartLOTs for display.
    auto *moduleAssemblyComponent =
        carEntity->GetComponent<ModuleAssemblyComponent>();

    if (moduleAssemblyComponent) {
        moduleAssemblyComponent->SetSubKey(item->GetSubKey());
        moduleAssemblyComponent->SetUseOptionalParts(false);

        for (auto *config : item->GetConfig()) {
            if (config->GetKey() == u"assemblyPartLOTs") {
                moduleAssemblyComponent->SetAssemblyPartsLOTs(
                    GeneralUtils::ASCIIToUTF16(config->GetValueAsString()));
            }
        }
    }

    // Setup the player as possessing the vehicle.
    auto *possessorComponent = player->GetComponent<PossessorComponent>();

    if (possessorComponent != nullptr) {
        possessorComponent->SetPossessable(carEntity->GetObjectID());
    }

    // Set the player's current activity as racing.
    auto *characterComponent = player->GetComponent<CharacterComponent>();

    if (characterComponent != nullptr) {
        characterComponent->SetIsRacing(true);
        characterComponent->SetVehicleObjectID(carEntity->GetObjectID());
    }

    // Init the player's racing entry.
    if (initialLoad) {
        m_RacingPlayers.push_back(
            {player->GetObjectID(),
             carEntity->GetObjectID(),
             static_cast<uint32_t>(m_RacingPlayers.size()),
             false,
             {},
             startPosition,
             startRotation,
             0,
             0,
             0,
             0});
    }

    // Construct and serialize everything when done.

    EntityManager::Instance()->ConstructEntity(carEntity);
    EntityManager::Instance()->SerializeEntity(player);
    EntityManager::Instance()->SerializeEntity(m_Parent);

    GameMessages::SendRacingSetPlayerResetInfo(
        m_Parent->GetObjectID(), 0, 0, player->GetObjectID(), startPosition, 1,
        UNASSIGNED_SYSTEM_ADDRESS);

    const auto playerID = player->GetObjectID();

    // Reset the player to the start position during downtime, in case something
    // went wrong.
    m_Parent->AddCallbackTimer(1, [this, playerID]() {
        auto *player = EntityManager::Instance()->GetEntity(playerID);

        if (player == nullptr) {
            return;
        }

        GameMessages::SendRacingResetPlayerToLastReset(
            m_Parent->GetObjectID(), playerID, UNASSIGNED_SYSTEM_ADDRESS);
    });

    GameMessages::SendSetJetPackMode(player, false);

    // Set the vehicle's state.
    GameMessages::SendNotifyVehicleOfRacingObject(carEntity->GetObjectID(),
                                                  m_Parent->GetObjectID(),
                                                  UNASSIGNED_SYSTEM_ADDRESS);

    GameMessages::SendVehicleSetWheelLockState(carEntity->GetObjectID(), false,
                                               initialLoad,
                                               UNASSIGNED_SYSTEM_ADDRESS);

    // Make sure everything has the correct position.
    GameMessages::SendTeleport(player->GetObjectID(), startPosition,
                               startRotation, player->GetSystemAddress(), true,
                               true);
    GameMessages::SendTeleport(carEntity->GetObjectID(), startPosition,
                               startRotation, player->GetSystemAddress(), true,
                               true);
}

void RacingControlComponent::OnRacingClientReady(Entity *player) {
    // Notify the other players that this player is ready.

    for (auto &racingPlayer : m_RacingPlayers) {
        if (racingPlayer.playerID != player->GetObjectID()) {
            if (racingPlayer.playerLoaded) {
                GameMessages::SendRacingPlayerLoaded(
                    m_Parent->GetObjectID(), racingPlayer.playerID,
                    racingPlayer.vehicleID, UNASSIGNED_SYSTEM_ADDRESS);
            }

            continue;
        }

        racingPlayer.playerLoaded = true;

        GameMessages::SendRacingPlayerLoaded(
            m_Parent->GetObjectID(), racingPlayer.playerID,
            racingPlayer.vehicleID, UNASSIGNED_SYSTEM_ADDRESS);
    }

    EntityManager::Instance()->SerializeEntity(m_Parent);
}

void RacingControlComponent::OnRequestDie(Entity *player) {
    // Sent by the client when they collide with something which should smash
    // them.

    for (auto &loaner : m_LoanerCarList) {
        if (loaner.playerID != player->GetObjectID()) {
            continue;
        }

        auto *vehicle = EntityManager::Instance()->GetEntity(loaner.vehicleID);

        if (vehicle == nullptr || !loaner.possessed || loaner.resetting) {
            return;
        }

        Game::logger->Log("RacingControlComponent", "Player %llu wrecked their loaner car\n", loaner.playerID);

        // The driver's client already played this and ignores a second death; the others still have to see it.
        GameMessages::SendDie(vehicle, LWOOBJID_EMPTY, LWOOBJID_EMPTY, true, VIOLENT, u"", 0, 0, 0, true, false, 0);

        StartLoanerReset(loaner, CRASH_RESET_DELAY);

        return;
    }

    for (auto &racingPlayer : m_RacingPlayers) {
        if (racingPlayer.playerID != player->GetObjectID()) {
            continue;
        }

        auto *vehicle =
            EntityManager::Instance()->GetEntity(racingPlayer.vehicleID);

        if (vehicle == nullptr) {
            return;
        }

        if (!racingPlayer.noSmashOnReload) {
            racingPlayer.smashedTimes++;
        }

        // Reset player to last checkpoint
        GameMessages::SendRacingSetPlayerResetInfo(
            m_Parent->GetObjectID(), racingPlayer.lap,
            racingPlayer.respawnIndex, player->GetObjectID(),
            racingPlayer.respawnPosition, racingPlayer.respawnIndex + 1,
            UNASSIGNED_SYSTEM_ADDRESS);
        GameMessages::SendRacingResetPlayerToLastReset(
            m_Parent->GetObjectID(), racingPlayer.playerID,
            UNASSIGNED_SYSTEM_ADDRESS);

        auto *characterComponent = player->GetComponent<CharacterComponent>();
        if (characterComponent != nullptr) {
            characterComponent->UpdatePlayerStatistic(RacingTimesWrecked);
        }

        return;
    }
}

void RacingControlComponent::OnRacingPlayerInfoResetFinished(Entity *player) {
    // When the player has respawned.

    for (auto &racingPlayer : m_RacingPlayers) {
        if (racingPlayer.playerID != player->GetObjectID()) {
            continue;
        }

        auto *vehicle =
            EntityManager::Instance()->GetEntity(racingPlayer.vehicleID);

        if (vehicle == nullptr) {
            return;
        }

        if (!racingPlayer.noSmashOnReload) {
            GameMessages::SendDie(vehicle, LWOOBJID_EMPTY, LWOOBJID_EMPTY, true,
                                  VIOLENT, u"", 0, 0, 0, true, false, 0);

            GameMessages::SendVehicleUnlockInput(racingPlayer.vehicleID, false,
                                                 UNASSIGNED_SYSTEM_ADDRESS);
            GameMessages::SendVehicleSetWheelLockState(
                racingPlayer.vehicleID, false, false,
                UNASSIGNED_SYSTEM_ADDRESS);

            GameMessages::SendResurrect(vehicle);
        }

        racingPlayer.noSmashOnReload = false;

        return;
    }
}

void RacingControlComponent::HandleMessageBoxResponse(Entity *player,
                                                      const std::string &id) {
    if (m_LoanerCars) {
        const auto loaner = std::find_if(m_LoanerCarList.begin(), m_LoanerCarList.end(), [player](const LoanerCar &entry) {
            return entry.playerID == player->GetObjectID();
        });

        // These are the buttons of the results screen.
        if (loaner == m_LoanerCarList.end() || loaner->place == 0) {
            return;
        }

        const auto &sysAddr = player->GetSystemAddress();
        auto *playerInstance = dynamic_cast<Player *>(player);

        if (id == "rewardButton") {
            // There are no rewards yet, but this window has the way out.
            NotifyRaceClient(u"rewardGUI", sysAddr);
        } else if (id == "buttonExit" || id == "buttonReplay") {
            const auto replay = id == "buttonReplay";

            NotifyRaceClient(replay ? u"replay" : u"exit", sysAddr);
            NotifyRaceClient(u"pushStateGamePlay", sysAddr);

            // Racing again is a fresh start on the grid.
            if (playerInstance != nullptr) {
                playerInstance->SendToZone(replay ? Game::server->GetZoneID() : m_MainWorld);
            }
        }

        return;
    }

    auto *data = GetPlayerData(player->GetObjectID());

    if (data == nullptr) {
        return;
    }

    if (id == "rewardButton") {
        if (data->collectedRewards) {
            return;
        }

        data->collectedRewards = true;

        // Calculate the score, different loot depending on player count
        const auto score = m_LoadedPlayers * 10 + data->finished;

        LootGenerator::Instance().GiveActivityLoot(player, m_Parent, m_ActivityID, score);

        // Giving rewards
        GameMessages::SendNotifyRacingClient(
            m_Parent->GetObjectID(), 2, 0, LWOOBJID_EMPTY, u"",
            player->GetObjectID(), UNASSIGNED_SYSTEM_ADDRESS);

        auto *missionComponent = player->GetComponent<MissionComponent>();

        if (missionComponent == nullptr) return;

        missionComponent->Progress(MissionTaskType::MISSION_TASK_TYPE_RACING, 0, (LWOOBJID)RacingTaskParam::RACING_TASK_PARAM_COMPETED_IN_RACE); // Progress task for competing in a race
        missionComponent->Progress(MissionTaskType::MISSION_TASK_TYPE_RACING, data->smashedTimes, (LWOOBJID)RacingTaskParam::RACING_TASK_PARAM_SAFE_DRIVER); // Finish a race without being smashed.

        // If solo racing is enabled OR if there are 3 players in the race, progress placement tasks.
        if(m_SoloRacing || m_LoadedPlayers > 2) {
            missionComponent->Progress(MissionTaskType::MISSION_TASK_TYPE_RACING, data->finished, (LWOOBJID)RacingTaskParam::RACING_TASK_PARAM_FINISH_WITH_PLACEMENT); // Finish in 1st place on a race
            missionComponent->Progress(MissionTaskType::MISSION_TASK_TYPE_RACING, data->finished, (LWOOBJID)RacingTaskParam::RACING_TASK_PARAM_FIRST_PLACE_MULTIPLE_TRACKS); // Finish in 1st place on multiple tracks.
            if(m_Finished != 1) return;
            missionComponent->Progress(MissionTaskType::MISSION_TASK_TYPE_RACING, dZoneManager::Instance()->GetZone()->GetWorldID(), (LWOOBJID)RacingTaskParam::RACING_TASK_PARAM_WIN_RACE_IN_WORLD); // Finished first place in specific world.
            
        }
    } else if (id == "ACT_RACE_EXIT_THE_RACE?" || id == "Exit") {
        auto *vehicle = EntityManager::Instance()->GetEntity(data->vehicleID);

        if (vehicle == nullptr) {
            return;
        }

        // Exiting race
        GameMessages::SendNotifyRacingClient(
            m_Parent->GetObjectID(), 3, 0, LWOOBJID_EMPTY, u"",
            player->GetObjectID(), UNASSIGNED_SYSTEM_ADDRESS);

        auto *playerInstance = dynamic_cast<Player *>(player);

        playerInstance->SendToZone(m_MainWorld);

        vehicle->Kill();
    }
}

void RacingControlComponent::Serialize(RakNet::BitStream *outBitStream,
                                       bool bIsInitialUpdate,
                                       unsigned int &flags) {
    // BEGIN Scripted Activity

    outBitStream->Write1();

    if (m_LoanerCars) {
        const auto inActivity = [](const LoanerCar &loaner) { return loaner.uiShown; };

        outBitStream->Write(static_cast<uint32_t>(std::count_if(m_LoanerCarList.begin(), m_LoanerCarList.end(), inActivity)));

        for (const auto &loaner : m_LoanerCarList) {
            if (!inActivity(loaner)) {
                continue;
            }

            outBitStream->Write(loaner.playerID);

            for (int i = 0; i < 10; i++) {
                outBitStream->Write(i == DATA_LAP ? static_cast<float>(loaner.lap + 1) : 0.0f);
            }
        }

        return;
    }

    outBitStream->Write(static_cast<uint32_t>(m_RacingPlayers.size()));
    for (const auto &player : m_RacingPlayers) {
        outBitStream->Write(player.playerID);

        for (int i = 0; i < 10; i++) {
            outBitStream->Write(player.data[i]);
        }
    }

    // END Scripted Activity

    // Alpha LWORacingControlComponent has no own Unserialize: it inherits the activity reader
    // (0x00c41b90), so nothing follows the activity block. The 1.10.64 racing blocks are not sent.
}

RacingPlayerInfo *RacingControlComponent::GetPlayerData(LWOOBJID playerID) {
    for (auto &player : m_RacingPlayers) {
        if (player.playerID == playerID) {
            return &player;
        }
    }

    return nullptr;
}

void RacingControlComponent::Update(float deltaTime) {
    // This method is a mess.

    if (m_LoanerCars) {
        UpdateLoanerCars(deltaTime);

        return;
    }

    // Pre-load routine
    if (!m_Loaded) {
        // Check if any players has disconnected before loading in
        for (size_t i = 0; i < m_LobbyPlayers.size(); i++) {
            auto *playerEntity =
                EntityManager::Instance()->GetEntity(m_LobbyPlayers[i]);

            if (playerEntity == nullptr) {
                --m_LoadedPlayers;

                m_LobbyPlayers.erase(m_LobbyPlayers.begin() + i);

                return;
            }
        }

        if (m_LoadedPlayers >= 2 || (m_LoadedPlayers == 1 && m_SoloRacing)) {
            m_LoadTimer += deltaTime;
        } else {
            m_EmptyTimer += deltaTime;
        }

        // If a player happens to be left alone for more then 30 seconds without
        // anyone else loading in, send them back to the main world
        if (m_EmptyTimer >= 30) {
            for (const auto player : m_LobbyPlayers) {
                auto *playerEntity =
                    EntityManager::Instance()->GetEntity(player);

                if (playerEntity == nullptr) {
                    continue;
                }

                auto *playerInstance = dynamic_cast<Player *>(playerEntity);

                playerInstance->SendToZone(m_MainWorld);
            }

            m_LobbyPlayers.clear();
        }

        // From the first 2 players loading in the rest have a max of 15 seconds
        // to load in, can raise this if it's too low
        if (m_LoadTimer >= 15) {
            Game::logger->Log("RacingControlComponent",
                              "Loading all players...\n");

            for (size_t i = 0; i < m_LobbyPlayers.size(); i++) {
                Game::logger->Log("RacingControlComponent",
                                  "Loading player now!\n");

                auto *player =
                    EntityManager::Instance()->GetEntity(m_LobbyPlayers[i]);

                if (player == nullptr) {
                    return;
                }

                Game::logger->Log("RacingControlComponent",
                                  "Loading player now NOW!\n");

                LoadPlayerVehicle(player, true);

                m_Loaded = true;
            }

            m_Loaded = true;
        }

        return;
    }

    // The players who will be participating have loaded
    if (!m_Started) {
        // Check if anyone has disconnected during this period
        for (size_t i = 0; i < m_RacingPlayers.size(); i++) {
            auto *playerEntity = EntityManager::Instance()->GetEntity(
                m_RacingPlayers[i].playerID);

            if (playerEntity == nullptr) {
                m_RacingPlayers.erase(m_RacingPlayers.begin() + i);

                --m_LoadedPlayers;

                return;
            }
        }

        // If less then 2 players are left, send the rest back to the main world
        if (m_LoadedPlayers < 2 && !(m_LoadedPlayers == 1 && m_SoloRacing)) {
            for (const auto player : m_LobbyPlayers) {
                auto *playerEntity =
                    EntityManager::Instance()->GetEntity(player);

                if (playerEntity == nullptr) {
                    continue;
                }

                auto *playerInstance = dynamic_cast<Player *>(playerEntity);

                playerInstance->SendToZone(m_MainWorld);
            }

            return;
        }

        // Check if all players have send a ready message

        int32_t readyPlayers = 0;

        for (const auto &player : m_RacingPlayers) {
            if (player.playerLoaded) {
                ++readyPlayers;
            }
        }

        if (readyPlayers >= m_LoadedPlayers) {
            // Setup for racing
            if (m_StartTimer == 0) {
                GameMessages::SendNotifyRacingClient(
                    m_Parent->GetObjectID(), 1, 0, LWOOBJID_EMPTY, u"",
                    LWOOBJID_EMPTY, UNASSIGNED_SYSTEM_ADDRESS);

                for (const auto &player : m_RacingPlayers) {
                    auto *vehicle =
                        EntityManager::Instance()->GetEntity(player.vehicleID);
                    auto *playerEntity =
                        EntityManager::Instance()->GetEntity(player.playerID);

                    if (vehicle != nullptr && playerEntity != nullptr) {
                        GameMessages::SendTeleport(
                            player.playerID, player.respawnPosition,
                            player.respawnRotation,
                            playerEntity->GetSystemAddress(), true, true);

                        vehicle->SetPosition(player.respawnPosition);
                        vehicle->SetRotation(player.respawnRotation);

                        auto *destroyableComponent =
                            vehicle->GetComponent<DestroyableComponent>();

                        if (destroyableComponent != nullptr) {
                            destroyableComponent->SetImagination(0);
                        }

                        EntityManager::Instance()->SerializeEntity(vehicle);
                        EntityManager::Instance()->SerializeEntity(
                            playerEntity);
                    }
                }

                // Spawn imagination pickups
                auto *minSpawner = dZoneManager::Instance()->GetSpawnersByName(
                    "ImaginationSpawn_Min")[0];
                auto *medSpawner = dZoneManager::Instance()->GetSpawnersByName(
                    "ImaginationSpawn_Med")[0];
                auto *maxSpawner = dZoneManager::Instance()->GetSpawnersByName(
                    "ImaginationSpawn_Max")[0];

                minSpawner->Activate();

                if (m_LoadedPlayers > 2) {
                    medSpawner->Activate();
                }

                if (m_LoadedPlayers > 4) {
                    maxSpawner->Activate();
                }

                // Reset players to their start location, without smashing them
                for (auto &player : m_RacingPlayers) {
                    auto *vehicleEntity =
                        EntityManager::Instance()->GetEntity(player.vehicleID);
                    auto *playerEntity =
                        EntityManager::Instance()->GetEntity(player.playerID);

                    if (vehicleEntity == nullptr || playerEntity == nullptr) {
                        continue;
                    }

                    player.noSmashOnReload = true;

                    OnRequestDie(playerEntity);
                }
            }
            // This 6 seconds seems to be hardcoded in the client, start race
            // after that amount of time
            else if (m_StartTimer >= 6) {
                // Activate the players movement
                for (auto &player : m_RacingPlayers) {
                    auto *vehicleEntity =
                        EntityManager::Instance()->GetEntity(player.vehicleID);
                    auto *playerEntity =
                        EntityManager::Instance()->GetEntity(player.playerID);

                    if (vehicleEntity == nullptr || playerEntity == nullptr) {
                        continue;
                    }

                    GameMessages::SendVehicleUnlockInput(
                        player.vehicleID, false, UNASSIGNED_SYSTEM_ADDRESS);
                }

                // Start the race
                GameMessages::SendActivityStart(m_Parent->GetObjectID(),
                                                UNASSIGNED_SYSTEM_ADDRESS);

                m_Started = true;

                Game::logger->Log("RacingControlComponent", "Starting race\n");

                EntityManager::Instance()->SerializeEntity(m_Parent);

                m_StartTime = std::time(nullptr);
            }

            m_StartTimer += deltaTime;
        } else {
            m_StartTimer = 0;
        }

        return;
    }

    // Race routines
    auto *path = dZoneManager::Instance()->GetZone()->GetPath(
        GeneralUtils::UTF16ToWTF8(m_PathName));

    for (auto &player : m_RacingPlayers) {
        auto *vehicle = EntityManager::Instance()->GetEntity(player.vehicleID);
        auto *playerEntity =
            EntityManager::Instance()->GetEntity(player.playerID);

        if (vehicle == nullptr || playerEntity == nullptr) {
            continue;
        }

        const auto vehiclePosition = vehicle->GetPosition();

        // If the player is this far below the map, safe to assume they should
        // be smashed by death plane
        if (vehiclePosition.y < -500) {
            GameMessages::SendDie(vehicle, m_Parent->GetObjectID(),
                                  LWOOBJID_EMPTY, true, VIOLENT, u"", 0, 0, 0,
                                  true, false, 0);

            OnRequestDie(playerEntity);

            continue;
        }

        // Loop through all the waypoints and see if the player has reached a
        // new checkpoint
        uint32_t respawnIndex = 0;
        for (const auto &waypoint : path->pathWaypoints) {
            if (player.lap == 3) {
                break;
            }

            if (player.respawnIndex == respawnIndex) {
                ++respawnIndex;

                continue;
            }

            const auto &position = waypoint.position;

            if (std::abs((int)respawnIndex - (int)player.respawnIndex) > 10 &&
                player.respawnIndex != path->pathWaypoints.size() - 1) {
                ++respawnIndex;

                continue;
            }

            if (Vector3::DistanceSquared(position, vehiclePosition) > 50 * 50) {
                ++respawnIndex;

                continue;
            }

            // Only go upwards, except if we've lapped
            // Not sure how we are supposed to check if they've reach a
            // checkpoint, within 50 units seems safe
            if (!(respawnIndex > player.respawnIndex ||
                  player.respawnIndex == path->pathWaypoints.size() - 1)) {
                ++respawnIndex;

                continue;
            }

            // Some offset up to make they don't fall through the terrain on a
            // respawn, seems to fix itself to the track anyhow
            player.respawnPosition = position + NiPoint3::UNIT_Y * 5;
            player.respawnRotation = vehicle->GetRotation();
            player.respawnIndex = respawnIndex;

            // Reached the start point, lapped
            if (respawnIndex == 0) {
                time_t lapTime = std::time(nullptr) - (player.lap == 1 ? m_StartTime : player.lapTime);

                // Cheating check
                if (lapTime < 40) {
                    continue;
                }

                player.lap++;

                player.lapTime = std::time(nullptr);

                if (player.bestLapTime == 0 || player.bestLapTime > lapTime) {
                    player.bestLapTime = lapTime;

                    Game::logger->Log("RacingControlComponent",
                                      "Best lap time (%llu)\n", lapTime);
                }

                auto *missionComponent =
                    playerEntity->GetComponent<MissionComponent>();

                if (missionComponent != nullptr) {

                    // Progress lap time tasks
                    missionComponent->Progress(MissionTaskType::MISSION_TASK_TYPE_RACING, (lapTime)*1000, (LWOOBJID)RacingTaskParam::RACING_TASK_PARAM_LAP_TIME);

                    if (player.lap == 3) {
                        m_Finished++;
                        player.finished = m_Finished;

                        const auto raceTime =
                            (std::time(nullptr) - m_StartTime);

                        player.raceTime = raceTime;

                        Game::logger->Log("RacingControlComponent",
                                          "Completed time %llu, %llu\n",
                                          raceTime, raceTime * 1000);

                        // Entire race time
                        missionComponent->Progress(MissionTaskType::MISSION_TASK_TYPE_RACING, (raceTime)*1000, (LWOOBJID)RacingTaskParam::RACING_TASK_PARAM_TOTAL_TRACK_TIME);

                        auto *characterComponent = playerEntity->GetComponent<CharacterComponent>();
                        if (characterComponent != nullptr) {
                            characterComponent->TrackRaceCompleted(m_Finished == 1);
                        }

                        // TODO: Figure out how to update the GUI leaderboard.
                    }
                }

                Game::logger->Log("RacingControlComponent",
                                  "Lapped (%i) in (%llu)\n", player.lap,
                                  lapTime);
            }

            Game::logger->Log("RacingControlComponent",
                              "Reached point (%i)/(%i)\n", player.respawnIndex,
                              path->pathWaypoints.size());

            break;
        }
    }
}

std::string RacingControlComponent::FormatTimeString(time_t time) {
    int32_t min = time / 60;
    time -= min * 60;
    int32_t sec = time;

    std::string minText;
    std::string secText;

    if (min <= 0) {
        minText = "0";
    } else {
        minText = std::to_string(min);
    }

    if (sec <= 0) {
        secText = "00";
    } else if (sec <= 9) {
        secText = "0" + std::to_string(sec);
    } else {
        secText = std::to_string(sec);
    }

    return minText + ":" + secText + ".00";
}
