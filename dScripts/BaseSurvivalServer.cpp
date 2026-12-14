#include "BaseSurvivalServer.h"
#include "GameMessages.h"
#include "DestroyableComponent.h"
#include "EntityManager.h"
#include "dZoneManager.h"
#include "Player.h"
#include "Character.h"
#include "CDClientManager.h"
#include "CDZoneTableTable.h"
#include <cmath>

void BaseSurvivalServer::SetGameVariables(Entity *self) {
    this->constants = std::move(GetConstants());
    this->mobSets = std::move(GetMobSets());
    this->spawnerNetworks = std::move(GetSpawnerNetworks());
    this->missionsToUpdate = std::move(GetMissionsToUpdate());
}

void BaseSurvivalServer::BasePlayerLoaded(Entity* self, Entity* player) {
    const auto& waitingIter = std::find(state.waitingPlayers.begin(), state.waitingPlayers.end(), player->GetObjectID());
    const auto& playersIter = std::find(state.players.begin(), state.players.end(), player->GetObjectID());

    if (waitingIter != state.waitingPlayers.end() || playersIter != state.players.end())
    {
        SendPlayerToReturnZone(player);

        return;
    }

    state.waitingPlayers.push_back(player->GetObjectID());
    state.players.push_back(player->GetObjectID());

    self->SetVar<uint32_t>(NumberOfPlayersVariable, self->GetVar<uint32_t>(NumberOfPlayersVariable) + 1);

    // Alpha basePlayerLoaded: Define_Player_To_UI goes to the joining player only (rerouteID)
    NotifyZone(self, u"Define_Player_To_UI", 0, 0, player->GetObjectID(), "", player->GetSystemAddress());

    if (!self->GetVar<bool>(WavesStartedVariable)) {
        // Fill everyone's scoreboard, then show it; the client freezes the player whose id matches paramStr
        for (const auto& playerID : state.players) {
            NotifyZone(self, u"Update_ScoreBoard", 0, 0, playerID, "0");
        }

        ShowScoreBoard(self, player->GetObjectID());
    }

    SetPlayerSpawnPoints();

    if (!self->GetVar<bool>(WavesStartedVariable)) {
        PlayerConfirmed(self);

        // A new player joined while others had already accepted: restart the accept countdown
        if (state.players.size() > state.waitingPlayers.size()) {
            // Everyone else already accepted (a solo accept before a teammate finished loading): don't let that
            // pending start pull the newcomer straight into the waves, give them the accept countdown instead.
            // (Restart rather than reset: PlayerAccepted's StopAllTimers can leave AcceptedDelayStarted set with no timer.)
            ActivityTimerStop(self, AllAcceptedDelayTimer);
            ActivityTimerStop(self, AcceptedDelayTimer);
            self->SetVar<bool>(AcceptedDelayStartedVariable, true);
            ActivityTimerStart(self, AcceptedDelayTimer, 1.0f, constants.acceptedDelay);
        }
    } else {
        UpdatePlayer(self, player->GetObjectID());
        GetLeaderboardData(self, player->GetObjectID(), GetActivityID(self), 50);
        ResetStats(player->GetObjectID());
    }
}

void BaseSurvivalServer::BaseStartup(Entity* self) {
    self->SetVar<uint32_t>(PlayersAcceptedVariable, 0);
    self->SetVar<bool>(PlayersReadyVariable, false);
}

void BaseSurvivalServer::BasePlayerExit(Entity* self, Entity* player) {
    const auto& waitingIter = std::find(state.waitingPlayers.begin(), state.waitingPlayers.end(), player->GetObjectID());
    const auto& playersIter = std::find(state.players.begin(), state.players.end(), player->GetObjectID());

    const auto wasWaiting = waitingIter != state.waitingPlayers.end();
    const auto wasPlaying = playersIter != state.players.end();

    state.frozenPlayers.erase(player->GetObjectID());
    state.diedThisRound.erase(player->GetObjectID());

    if (wasWaiting) state.waitingPlayers.erase(waitingIter);
    if (wasPlaying) state.players.erase(std::find(state.players.begin(), state.players.end(), player->GetObjectID()));

    if (!wasWaiting && !wasPlaying)
    {
        return;
    }

    const auto playerCount = self->GetVar<uint32_t>(NumberOfPlayersVariable);
    self->SetVar<uint32_t>(NumberOfPlayersVariable, playerCount > 0 ? playerCount - 1 : 0);

    if (!self->GetVar<bool>(WavesStartedVariable)) {
        NotifyZone(self, u"Exit_Waves", 0, 0, player->GetObjectID(), "0");
        PlayerConfirmed(self);

        if (state.players.empty())
            return;

        if (state.waitingPlayers.empty()) {
            ActivityTimerStopAllTimers(self);
            ActivityTimerStart(self, AllAcceptedDelayTimer, constants.startDelay, constants.startDelay);
        } else if (state.players.size() > state.waitingPlayers.size()) {
            if (!self->GetVar<bool>(AcceptedDelayStartedVariable)) {
                self->SetVar<bool>(AcceptedDelayStartedVariable, true);
                ActivityTimerStart(self, AcceptedDelayTimer, 1.0f, constants.acceptedDelay);
            } else {
                ActivityTimerReset(self, AcceptedDelayTimer);
            }
        }
    } else {
        SetActivityValue(self, player->GetObjectID(), 1, 0);
        UpdatePlayer(self, player->GetObjectID(), true);
        if (CheckAllPlayersDead()) {
            GameOver(self);
        }
    }
}

void BaseSurvivalServer::BaseFireEvent(Entity* self, Entity* sender, const std::string& args, int32_t param1, int32_t param2,
                                       int32_t param3) {
    if (args == "start") {
        // Alpha client: wave UI "OK" (exit_screen, button 1) -> FireEventServerSide 'start' = this player accepts/replays
        if (sender == nullptr || !sender->IsPlayer() || self->GetVar<bool>(WavesStartedVariable))
            return;

        NotifyZone(self, u"PlayerConfirm_ScoreBoard", 0, 0, sender->GetObjectID());
        PlayerAccepted(self, sender->GetObjectID());
    } else if (args == "exit") {
        // Alpha client: wave UI "Cancel" (exit_screen, button 0) -> leave the instance
        if (sender != nullptr && sender->IsPlayer()) {
            SendPlayerToReturnZone(sender);
        }
    } else if (args == "DeactivateRewards") {
        SpawnerReset(spawnerNetworks.rewardNetworks);
    } else if (args == "Survival_Update" && sender != nullptr && IsPlayerInActivity(self, sender->GetObjectID())) {
        // Mob kill report (BaseWavesGenericEnemy::OnDie): add points, count the smash
        auto currentScore = GetActivityValue(self, sender->GetObjectID(), 0);
        SetActivityValue(self, sender->GetObjectID(), 0, currentScore + param1);
        SetActivityValue(self, sender->GetObjectID(), 2, GetActivityValue(self, sender->GetObjectID(), 2) + 1);
    }
}

void BaseSurvivalServer::BasePlayerDied(Entity* self, Entity* player) {
    if (self->GetVar<bool>(WavesStartedVariable)) {
        const auto finalTime = ActivityTimerGetCurrentTime(self, ClockTickTimer);
        SetActivityValue(self, player->GetObjectID(), 1, finalTime);

        state.diedThisRound.insert(player->GetObjectID());
        GameOver(self);
    } else {
        player->Resurrect();
        SetPlayerSpawnPoints();
    }
}

void BaseSurvivalServer::BasePlayerResurrected(Entity *self, Entity *player) {
    // Client-requested respawn of a teammate mid-game (GameOver shows the board itself for the end of a round)
    if (!self->GetVar<bool>(WavesStartedVariable))
        return;

    // The client's own auto-respawn after a game-ending death can land after a quick replay (AG startDelay is 2s);
    // freezing then would push a stun that the already-sent Start_Wave_Message never pops. Only deaths in this round count.
    if (state.diedThisRound.erase(player->GetObjectID()) == 0)
        return;

    ShowScoreBoard(self, player->GetObjectID());
}

void BaseSurvivalServer::BaseMessageBoxResponse(Entity* self, Entity* sender, int32_t button,
                                                const std::u16string &identifier, const std::u16string &userData) {
    if (sender == nullptr)
        return;

    if (identifier == u"RePlay") {
        // StartWaves puts every player back on the waiting list, so a stray RePlay mid-game would restart the waves
        if (self->GetVar<bool>(WavesStartedVariable))
            return;

        NotifyZone(self, u"PlayerConfirm_ScoreBoard", 0, 0, sender->GetObjectID());
        PlayerAccepted(self, sender->GetObjectID());
    } else if (identifier == u"Exit" || (identifier == u"Exit_Question" && button == 1)) {
        ResetStats(sender->GetObjectID());
        SendPlayerToReturnZone(sender);
    }
}

void BaseSurvivalServer::OnActivityStateChangeRequest(Entity* self, LWOOBJID senderID, int32_t value1, int32_t value2,
                                                      const std::u16string& stringValue) {
    // Alpha baseActivityStateChangeRequest: the client asks for its wave UI game state to be pushed again
    if (stringValue == u"gamestate") {
        NotifyZone(self, u"SetGameState");
    }
}

void BaseSurvivalServer::SendPlayerToReturnZone(Entity* player) {
    if (!player->IsPlayer())
        return;

    auto* character = player->GetCharacter();
    if (character != nullptr) {
        // The alpha gConstants returnZone wins, like the Lua TransferToZone. The saved last non-instance zone is
        // only refreshed when joining through a lobby (GF survival has none), so it can be stale (e.g. 1100 from AG
        // survival), 0 from before the world-ID fix, or an alpha .luz placeholder like 58001.
        const auto returnLocation = GetReturnLocation();
        auto returnZone = returnLocation.first;
        if (returnZone == 0) {
            returnZone = character->GetLastNonInstanceZoneID();
            auto* zoneTable = CDClientManager::Instance()->GetTable<CDZoneTableTable>("ZoneTable");
            if (returnZone == 0 || zoneTable == nullptr || zoneTable->Query(returnZone) == nullptr) {
                returnZone = 1100;
            }
        }

        // Alpha TransferToZone{ pos = returnLoc }: arriving from an instance, GetArrivalPoint uses the
        // zone's respawn checkpoint, so store returnLoc there (SendToZone saves the XML before transferring).
        if (returnLocation.first == returnZone) {
            character->SetRespawnPoint(returnZone, returnLocation.second);
        }

        static_cast<Player*>(player)->SendToZone(returnZone);
    }
}

void BaseSurvivalServer::NotifyZone(Entity* self, const std::u16string& name, int32_t param1, int32_t param2,
                                    LWOOBJID paramObj, const std::string& paramStr, const SystemAddress& sysAddr) {
    GameMessages::SendNotifyClientZoneObject(self->GetObjectID(), name, param1, param2, paramObj, paramStr, sysAddr);
}

void BaseSurvivalServer::OnActivityTimerUpdate(Entity *self, const std::string &name, float_t remainingTime, float_t elapsedTime) {
    if (name == AcceptedDelayTimer) {
        NotifyZone(self, u"Update_Default_Start_Timer", static_cast<int32_t>(std::ceil(remainingTime)));
    } else if (name == ClockTickTimer) {
        NotifyZone(self, u"Update_Timer", static_cast<int32_t>(elapsedTime));
    } else if (name == SpawnTickTimer && !self->GetVar<bool>(IsCooldownVariable)) {
        SpawnMobs(self);
    }
}

void BaseSurvivalServer::OnActivityTimerDone(Entity *self, const std::string &name) {
    auto cooldownTime = constants.rewardInterval * constants.waveTime;

    if (name == AcceptedDelayTimer) {
        NotifyZone(self, u"Update_Default_Start_Timer", 0);
        ActivityTimerStart(self, AllAcceptedDelayTimer, 1, 1);
    } else if (name == AllAcceptedDelayTimer) {
        NotifyZone(self, u"Kill_Default_Start_Timer");
        NotifyZone(self, u"Kill_ScoreBoard");
        NotifyZone(self, u"Reset_Timer");
        ActivityTimerStart(self, StartDelayTimer, 3, 3);

        StartWaves(self);
    } else if (name == StartDelayTimer) {
        // Again once the first wave spawns, in case a client was still re-freezing when the waves started
        ClearLeftoverFreezes();
        ActivityTimerStart(self, ClockTickTimer, 1);
        ActivityTimerStart(self, SpawnTickTimer, constants.waveTime);
        SpawnMobs(self);
        ActivityTimerStart(self, PlaySpawnSoundTimer, 3, 3);
        ActivityTimerStart(self, CoolDownStartTimer, cooldownTime, cooldownTime);
    } else if (name == CoolDownStartTimer) {
        self->SetVar<bool>(IsCooldownVariable, true);

        ActivityTimerStop(self, SpawnTickTimer);
        ActivityTimerStart(self, CoolDownStopTimer, 1, constants.coolDownTime);

        // Alpha: every cooldown drops one reward and counts a reward tick (shifts the wave->tier mapping)
        SpawnerUpdate(self, spawnerNetworks.rewardNetworks, 1);
        state.rewardTick++;

        SpawnerReset(spawnerNetworks.baseNetworks, false);
        SpawnerReset(spawnerNetworks.randomNetworks, false);
    } else if (name == CoolDownStopTimer) {
        self->SetVar<bool>(IsCooldownVariable, false);

        ActivityTimerStart(self, SpawnTickTimer, constants.waveTime);
        ActivityTimerStart(self, CoolDownStartTimer, cooldownTime, cooldownTime);

        SpawnMobs(self);
        ActivityTimerStart(self, PlaySpawnSoundTimer, 3, 3);
    } else if (name == PlaySpawnSoundTimer) {
        for (const auto& playerID : state.players) {
            auto* player = EntityManager::Instance()->GetEntity(playerID);
            if (player != nullptr) {
                GameMessages::SendPlayNDAudioEmitter(player, player->GetSystemAddress(), spawnSoundGUID);
            }
        }
    }
}

void BaseSurvivalServer::ResetStats(LWOOBJID playerID) {
    auto* player = EntityManager::Instance()->GetEntity(playerID);
    if (player != nullptr) {

        // Boost all the player stats when loading in
        auto* destroyableComponent = player->GetComponent<DestroyableComponent>();
        if (destroyableComponent != nullptr) {
            destroyableComponent->SetHealth(destroyableComponent->GetMaxHealth());
            destroyableComponent->SetArmor(destroyableComponent->GetMaxArmor());
            destroyableComponent->SetImagination(destroyableComponent->GetMaxImagination());
        }
    }
}

void BaseSurvivalServer::ShowScoreBoard(Entity* self, LWOOBJID playerID) {
    // paramStr names the player the client freezes; a player already frozen only gets the board refreshed,
    // since Start_Wave_Message pops a single stun
    const auto freeze = state.frozenPlayers.insert(playerID).second;
    NotifyZone(self, u"Show_ScoreBoard", 0, 0, LWOOBJID_EMPTY, freeze ? std::to_string(playerID) : "0");
}

void BaseSurvivalServer::PlayerConfirmed(Entity* self) {
    std::vector<LWOOBJID> confirmedPlayers {};

    for (const auto& playerID : state.players) {
        auto pass = false;
        for (const auto& waitingPlayerID : state.waitingPlayers) {
            if (waitingPlayerID == playerID)
                pass = true;
        }

        if (!pass)
            confirmedPlayers.push_back(playerID);
    }

    for (const auto& playerID : confirmedPlayers) {
        NotifyZone(self, u"PlayerConfirm_ScoreBoard", 0, 0, playerID);
    }
}

void BaseSurvivalServer::PlayerAccepted(Entity *self, LWOOBJID playerID) {
    const auto& iter = std::find(state.waitingPlayers.begin(), state.waitingPlayers.end(), playerID);

    if (iter == state.waitingPlayers.end()) {
        return;
    }

    state.waitingPlayers.erase(iter);

    if (state.waitingPlayers.empty()) { // alpha: the waiting list alone decides
        ActivityTimerStopAllTimers(self);
        ActivityTimerStart(self, AllAcceptedDelayTimer, 1, constants.startDelay);
    } else if (!self->GetVar<bool>(AcceptedDelayStartedVariable)) {
        self->SetVar<bool>(AcceptedDelayStartedVariable, true);
        ActivityTimerStart(self, AcceptedDelayTimer, 1, constants.acceptedDelay);
    } else {
        ActivityTimerReset(self, AcceptedDelayTimer);
    }
}

void BaseSurvivalServer::StartWaves(Entity *self) {
    GameMessages::SendActivityStart(self->GetObjectID(), UNASSIGNED_SYSTEM_ADDRESS);

    self->SetVar<bool>(PlayersReadyVariable, true);
    self->SetVar<uint32_t>(BaseMobSetIndexVariable, 0);
    self->SetVar<uint32_t>(RandMobSetIndexVariable, 0);
    self->SetVar<bool>(AcceptedDelayStartedVariable, false);
    // A join during the AllAcceptedDelay window arms AcceptedDelay; left running it would restart the waves mid-game
    ActivityTimerStop(self, AcceptedDelayTimer);

    state.waitingPlayers.clear();

    for (const auto& playerID : state.players) {
        const auto player = EntityManager::Instance()->GetEntity(playerID);
        if (player != nullptr) {
            state.waitingPlayers.push_back(playerID);
            UpdatePlayer(self, playerID);
            GetLeaderboardData(self, playerID, GetActivityID(self), 50);
            ResetStats(playerID);

            if (!self->GetVar<bool>(FirstTimeDoneVariable)) {
                TakeActivityCost(self, playerID);
            }
        }
    }

    self->SetVar<bool>(FirstTimeDoneVariable, true);
    self->SetVar<std::string>(MissionTypeVariable, state.players.size() == 1 ? "survival_time_solo" : "survival_time_team");

    // Alpha only starts the smashables here; rewards drop one per cooldown (OnActivityTimerDone CoolDownStart)
    ActivateSpawnerNetwork(spawnerNetworks.smashNetworks);
    self->SetVar<bool>(WavesStartedVariable, true);
    state.diedThisRound.clear();
    state.frozenPlayers.clear();
    // Client: activity countdown, timer UI, team UI, unfreeze
    NotifyZone(self, u"Start_Wave_Message", 0, 0, LWOOBJID_EMPTY, "Start!");
    ClearLeftoverFreezes();
}

void BaseSurvivalServer::ClearLeftoverFreezes() {
    // The client's freezePlayer re-pushes its stun every 0.1s while GetStunned still reports bCanMove, which happens
    // when Show_ScoreBoard lands before the character's controls are ready on load, while Start_Wave_Message pops once.
    // Live logs (mop-hel, AG 1101) show players stuck this way. LWOControllablePhysComponent::msgSetStunned clamps
    // each counter at 0, so surplus POPs of the same flags are harmless.
    constexpr auto maxLeftoverStuns = 100;

    for (const auto& playerID : state.players) {
        auto* player = EntityManager::Instance()->GetEntity(playerID);
        if (player == nullptr)
            continue;

        for (auto i = 0; i < maxLeftoverStuns; i++) {
            GameMessages::SendSetStunned(playerID, POP, player->GetSystemAddress(), LWOOBJID_EMPTY,
                                         true, false, true, false, true);
        }
    }
}

bool BaseSurvivalServer::CheckAllPlayersDead() {
    auto deadPlayers = 0;

    for (const auto& playerID : state.players) {
        auto* player = EntityManager::Instance()->GetEntity(playerID);
        if (player == nullptr || player->GetIsDead()) {
            deadPlayers++;
        }
    }

    return deadPlayers >= state.players.size();
}

void BaseSurvivalServer::SetPlayerSpawnPoints() {
    auto spawnerIndex = 1;
    for (const auto& playerID : state.players) {
        auto* player = EntityManager::Instance()->GetEntity(playerID);
        if (player != nullptr) {
            auto possibleSpawners = EntityManager::Instance()->GetEntitiesInGroup("P" + std::to_string(spawnerIndex) + "_Spawn");
            if (!possibleSpawners.empty()) {
                auto* spawner = possibleSpawners.at(0);
                GameMessages::SendTeleport(playerID, spawner->GetPosition(), spawner->GetRotation(), player->GetSystemAddress(), true);
            }
        }

        spawnerIndex++;
    }
}

void BaseSurvivalServer::GameOver(Entity *self) {
    if (!CheckAllPlayersDead())
        return;

    ActivityTimerStopAllTimers(self);

    // Reset all the spawners
    SpawnerReset(spawnerNetworks.baseNetworks);
    SpawnerReset(spawnerNetworks.randomNetworks);
    SpawnerReset(spawnerNetworks.rewardNetworks);

    for (const auto& playerID : state.players) {
        auto* player = EntityManager::Instance()->GetEntity(playerID);
        if (player == nullptr)
            continue;

        const auto score = GetActivityValue(self, playerID, 0);
        const auto time = GetActivityValue(self, playerID, 1);
        const auto smashes = GetActivityValue(self, playerID, 2);

        // Alpha client: param1 = time, param2 = smash count, paramStr = score
        NotifyZone(self, u"Update_ScoreBoard", static_cast<int32_t>(time), static_cast<int32_t>(smashes),
                   playerID, std::to_string(static_cast<int32_t>(score)));
        player->Resurrect();
        // Alpha shows the scoreboard from its server-side PlayerResurrected; here that hook only fires when the
        // client asks to respawn, which a server-started Resurrect never does, so show it directly.
        ShowScoreBoard(self, playerID);

        // Update all mission progression
        auto* missionComponent = player->GetComponent<MissionComponent>();
        if (missionComponent != nullptr) {
            missionComponent->Progress(MissionTaskType::MISSION_TASK_TYPE_MINIGAME, time, self->GetObjectID(),
                                       self->GetVar<std::string>(MissionTypeVariable));

            for (const auto& survivalMission : missionsToUpdate) {
                auto* mission = missionComponent->GetMission(survivalMission.first);
                if (mission != nullptr && (uint32_t) time >= survivalMission.second
                    && (mission->GetMissionState() == MissionState::MISSION_STATE_ACTIVE
                    || mission->GetMissionState() == MissionState::MISSION_STATE_COMPLETE_ACTIVE)) {

                    const auto targetLOT = GetMissionTargetLOT();
                    mission->Progress(MissionTaskType::MISSION_TASK_TYPE_SCRIPT, targetLOT != 0 ? targetLOT : self->GetLOT());
                }
            }
        }

        StopActivity(self, playerID, score, time, smashes);
    }

    state.waveNumber = 1;
    state.rewardTick = 1;
    state.totalSpawned = 0;

    self->SetVar<bool>(WavesStartedVariable, false);
    state.diedThisRound.clear();

    if (constants.useMobLots) {
        constants.lotPhase = 0;
        UpdateMobLots(spawnerNetworks.baseNetworks);
        UpdateMobLots(spawnerNetworks.randomNetworks);
    }

    SetPlayerSpawnPoints();
}

void BaseSurvivalServer::SpawnerReset(SpawnerNetworkCollection& spawnerNetworkCollection, bool hardReset) {
    auto totalSpawned = 0;

    for (auto& spawner : spawnerNetworkCollection.networks) {
        for (auto& spawnerName : spawner.names) {
            auto spawners = dZoneManager::Instance()->GetSpawnersByName(spawnerName + spawner.number);
            if (!spawners.empty()) {
                auto* spawnerObject = spawners.at(0);

                auto amountSpawned = spawnerObject->GetAmountSpawned();
                totalSpawned += amountSpawned;

                spawner.isActive = false;
                if (hardReset) {
                    spawnerObject->Reset();
                } else {
                    spawnerObject->SoftReset();
                }

                spawnerObject->Deactivate();
            }
        }
    }

    state.totalSpawned = std::max((uint32_t) totalSpawned, state.totalSpawned);
}

void BaseSurvivalServer::SpawnerUpdate(Entity* self, SpawnerNetworkCollection& spawnerNetworkCollection, uint32_t amount) {
    if (spawnerNetworkCollection.networks.empty())
        return;

    // If we want to spawn something specific now
    if (amount != 0) {
        auto spawnerNetwork = spawnerNetworkCollection.networks.at(0);
        auto possibleSpawners = dZoneManager::Instance()->GetSpawnersByName(spawnerNetwork.names.at(0) + spawnerNetwork.number);
        if (!possibleSpawners.empty()) {
            SpawnNow(possibleSpawners.at(0), amount);
            return;
        }
    }

    auto setNumber = self->GetVar<uint32_t>(GeneralUtils::ASCIIToUTF16(spawnerNetworkCollection.mobSetName + "Num"));
    auto newSet = GetRandomMobSet(spawnerNetworkCollection, setNumber);

    if (!newSet.empty()) {
        auto spawnerNetwork = GetRandomSpawner(spawnerNetworkCollection);
        for (auto i = 0; i < spawnerNetwork.names.size(); i++) {
            const auto& name = spawnerNetwork.names.at(i);
            const auto& toSpawn = newSet.at(i);
            if (toSpawn == 0)
                continue; // alpha updateSpawner skips empty slots instead of activating a spawner that maintains 0

            auto possibleSpawners = dZoneManager::Instance()->GetSpawnersByName(name + spawnerNetwork.number);
            if (!possibleSpawners.empty()) {
                SpawnNow(possibleSpawners.front(), toSpawn);
            }
        }
    }
}

void BaseSurvivalServer::SpawnNow(Spawner *spawner, uint32_t amount) {
    if (spawner != nullptr) {
        if (!spawner->m_Active) {
            spawner->m_Info.amountMaintained = amount;
            spawner->Activate();
        } else {
            spawner->m_Info.amountMaintained = amount;
        }
    }
}

std::vector<uint32_t> BaseSurvivalServer::GetRandomMobSet(SpawnerNetworkCollection& spawnerNetworkCollection,
                                                          uint32_t setNumber) {

    if (mobSets.sets.find(spawnerNetworkCollection.mobSetName) != mobSets.sets.end()) {
        auto mobSet = mobSets.sets.at(spawnerNetworkCollection.mobSetName);
        if (setNumber < mobSet.size()) {
            return mobSet.at(setNumber).at(rand() % mobSet.at(setNumber).size());
        }
    }

    return {};
}

SpawnerNetwork BaseSurvivalServer::GetRandomSpawner(SpawnerNetworkCollection& spawnerNetworkCollection) {
    std::vector<SpawnerNetwork> validSpawners {};
    for (const auto& spawner : spawnerNetworkCollection.networks) {
        if (!spawner.isLocked)
            validSpawners.push_back(spawner);
    }

    if (!validSpawners.empty()) {
        auto spawner = validSpawners.at(rand() % validSpawners.size());
        spawner.isActive = true;
        return spawner;
    }

    return {};
}

void BaseSurvivalServer::ActivateSpawnerNetwork(SpawnerNetworkCollection& spawnerNetworkCollection) {
    for (auto& spawner : spawnerNetworkCollection.networks) {
        for (const auto& spawnerName : spawner.names) {
            auto possibleSpawners = dZoneManager::Instance()->GetSpawnersByName(spawnerName + spawner.number);
            if (!possibleSpawners.empty()) {
                auto* spawnerObject = possibleSpawners.at(0);
                spawnerObject->Activate();
                spawnerObject->Reset();
            }
        }
    }
}

void BaseSurvivalServer::UpdateMobLots(SpawnerNetworkCollection& spawnerNetworkCollection) {
    for (auto& spawner : spawnerNetworkCollection.networks) {
        for (auto& spawnerName : spawner.names) {
            if (!spawnerName.empty()) {
                auto spawnerObjects = dZoneManager::Instance()->GetSpawnersByName(spawnerName + spawner.number);
                if (!spawnerObjects.empty()) {
                    auto splitName = GeneralUtils::SplitString(spawnerName, '_');
                    auto cleanName = splitName.size() > 1 ? splitName.at(1) : splitName.at(0);

                    if (!cleanName.empty()) {
                        auto spawnerObject = spawnerObjects.at(0);
                        spawnerObject->SetSpawnLot(mobSets.mobLots.at(cleanName).at(constants.lotPhase));
                    }
                }
            }
        }
    }
}

void BaseSurvivalServer::SpawnMobs(Entity *self) {
    if (!self->GetVar<bool>(WavesStartedVariable))
        return;

    state.waveNumber++;
    // Alpha spawnMobs: past the first reward interval, each reward tick already given holds the tier back one wave
    auto spawnNumber = state.waveNumber;
    if (spawnNumber > constants.rewardInterval && state.rewardTick > 1)
        spawnNumber = spawnNumber > state.rewardTick - 1 ? spawnNumber - (state.rewardTick - 1) : 1;

    // Alpha sets tier k when the spawn number reaches the k-th threshold (tier 1 also before the first one)
    for (uint32_t i = 0; i < constants.baseMobsStartTier.size(); i++) {
        if (constants.baseMobsStartTier[i] == spawnNumber)
            self->SetVar<uint32_t>(BaseMobSetIndexVariable, i);
    }

    for (uint32_t i = 0; i < constants.randMobsStartTier.size(); i++) {
        if (constants.randMobsStartTier[i] == spawnNumber)
            self->SetVar<uint32_t>(RandMobSetIndexVariable, i);
    }

    if (state.waveNumber == constants.unlockNetwork3)
        spawnerNetworks.randomNetworks.networks.at(2).isLocked = false;

    SpawnerReset(spawnerNetworks.baseNetworks, false);
    SpawnerReset(spawnerNetworks.randomNetworks, false);
    SpawnerUpdate(self, spawnerNetworks.baseNetworks);

    if (spawnNumber >= constants.mobSet2Wave) {
        SpawnerUpdate(self, spawnerNetworks.randomNetworks);
    }

    if (spawnNumber >= constants.mobSet3Wave) {
        SpawnerUpdate(self, spawnerNetworks.randomNetworks);
    }

    // If we reached the end of the spawn phase we increase the lost to make it more difficult
    if (constants.useMobLots && constants.lotPhase < (mobSets.mobLots.begin()->second.size() - 1)
    && spawnNumber >= constants.baseMobsStartTier.back()) {
        state.waveNumber = 1;
        state.rewardTick = 1;
        constants.lotPhase++;

        UpdateMobLots(spawnerNetworks.baseNetworks);
        UpdateMobLots(spawnerNetworks.randomNetworks);
    }
}
