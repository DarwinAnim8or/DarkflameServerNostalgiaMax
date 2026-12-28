/**
 * Thanks to Simon for his early research on the racing system.
 */

#pragma once

#include "BitStream.h"
#include "Entity.h"
#include "Component.h"

/**
 * Information for each player in the race
 */
struct RacingPlayerInfo {

    /**
     * The ID of the player
     */
    LWOOBJID playerID;

    /**
     * The ID of the car the player is driving
     */
    LWOOBJID vehicleID;

    /**
     * The index of this player in the list of players
     */
    uint32_t playerIndex;

    /**
     * Whether the player has finished loading or not
     */
    bool playerLoaded;

    /**
     * Scripted activity component score
     */
    float data[10] {};

    /**
     * Point that the player will respawn at if they smash their car
     */
    NiPoint3 respawnPosition;

    /**
     * Rotation that the player will respawn at if they smash their car
     */
    NiQuaternion respawnRotation;

    /**
     * The index in the respawn point the player is now at
     */
    uint32_t respawnIndex;

    /**
     * The number of laps the player has completed
     */
    uint32_t lap;

    /**
     * Whether or not the player has finished the race
     */
    uint32_t finished;

    /**
     * Unused
     */
    uint16_t reachedPoints;

    /**
     * The fastest lap time of the player
     */
    time_t bestLapTime = 0;

    /**
     * The current lap time of the player
     */
    time_t lapTime = 0;

    /**
     * The number of times this player smashed their car
     */
    uint32_t smashedTimes = 0;

    /**
     * Whether or not the player should be smashed if the game is reloaded
     */
    bool noSmashOnReload = false;

    /**
     * Whether or not this player has collected their rewards from completing the race
     */
    bool collectedRewards = false;

    /**
     * Unused
     */
    time_t raceTime = 0;
};

/**
 * A stock car lent to a player, see RacingControlComponent::OnReadyToPossess
 */
struct LoanerCar {
    LWOOBJID playerID;
    LWOOBJID vehicleID;

    /**
     * The start mark this car was put on
     */
    uint32_t slot;

    /**
     * Seconds since the player loaded in, restarts once the player is driving
     */
    float timer = 0;

    /**
     * Whether the client has been told to show the race UI; the player is in the activity from then on
     */
    bool uiShown = false;

    /**
     * Whether the countdown has begun
     */
    bool countdown = false;

    /**
     * Whether the player is racing: after the countdown, until they finish
     */
    bool racing = false;

    /**
     * Place among the finished players, 0 if not finished
     */
    uint32_t place = 0;

    /**
     * Completed laps
     */
    uint32_t lap = 0;

    /**
     * The next path plane the car has to cross, and how many it crossed since the start of the lap
     */
    uint32_t nextPlane = 0;
    uint32_t planesCrossed = 0;

    /**
     * Position of the car in the previous update
     */
    NiPoint3 lastPosition;

    /**
     * Seconds spent driving against the track direction
     */
    float wrongWayTimer = 0;
    bool wrongWay = false;

    /**
     * Times in seconds
     */
    float raceTime = 0;
    float lapTime = 0;
    float bestLapTime = 0;

    /**
     * Name as shown in the race UI
     */
    std::string name;

    /**
     * Whether the client has been told to prepare for possession
     */
    bool prepared = false;

    /**
     * Whether the player is driving the car
     */
    bool possessed = false;

    /**
     * Where the car started, in case it has to be reset before passing a reset point
     */
    NiPoint3 startPosition;
    NiQuaternion startRotation = NiQuaternion::IDENTITY;

    /**
     * Seconds spent off the track
     */
    float offTrackTimer = 0;

    /**
     * Whether the car fell or crashed and is being replaced, and the seconds since (negative: time left before that starts)
     */
    bool resetting = false;
    float resetTimer = 0;

    /**
     * The car that replaces the current one, once spawned, and whether the client was told to prepare for possessing it
     */
    LWOOBJID replacementID = LWOOBJID_EMPTY;
    bool replacementPrepared = false;

    /**
     * The skill the fire button casts now
     */
    TSkillID weapon = 0;

    /**
     * Position of the car when it was last checked against the landmines
     */
    NiPoint3 mineCheckPosition;
};

/**
 * A landmine dropped by a loaner car
 */
struct CarLandmine {
    LWOOBJID mineID;

    /**
     * The car that dropped it
     */
    LWOOBJID ownerID;

    /**
     * Seconds since it was dropped
     */
    float age;
};

/**
 * Component that's attached to a manager entity in each race zone that loads player vehicles, keep scores, etc.
 */
class RacingControlComponent : public Component {
public:
	static const uint32_t ComponentType = COMPONENT_TYPE_RACING_CONTROL;
	
	RacingControlComponent(Entity* parentEntity);
	~RacingControlComponent();

    void Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags);
    void Update(float deltaTime);

    /**
     * Invoked when a player loads into the zone.
     */
    void OnPlayerLoaded(Entity* player);

    /**
     * Initalize the player's vehicle.
     * 
     * @param player The player who's vehicle to initialize.
     * @param initialLoad Is this the first time the player is loading in this race?
     */
    void LoadPlayerVehicle(Entity* player, bool initialLoad = false);

    /**
     * Invoked when the client answers PrepareForPossession: it is ready to control the vehicle.
     */
    void OnReadyToPossess(Entity* player, LWOOBJID vehicleID);

    /**
     * Invoked when the client reports that the player's car hit a smashable or a pickup.
     *
     * @param eventType 1 for a smashable, 2 for an imagination pickup
     */
    void OnRacingPlayerClientEvent(Entity* player, Entity* vehicle, uint32_t eventType, LWOOBJID objectID);

    /**
     * Returns whether this is the loaner car the player is driving right now.
     */
    bool IsDrivingLoanerCar(const Entity* player, const Entity* vehicle) const;

    /**
     * Invoked after a loaner car cast a skill.
     */
    void OnLoanerCarSkill(const Entity* vehicle, TSkillID skillID);

    /**
     * Invoked when the client reports what a projectile of its loaner car hit.
     *
     * @return whether it hit another car, which is handled here instead of by the projectile's own damage
     */
    bool OnLoanerCarProjectileImpact(const Entity* vehicle, LWOOBJID targetID);

    /**
     * Invoked when the client says it has loaded in.
     */
    void OnRacingClientReady(Entity* player);

    /**
     * Invoked when the client says it should be smashed.
     */
    void OnRequestDie(Entity* player);

    /**
     * Invoked when the player has finished respawning.
     */
    void OnRacingPlayerInfoResetFinished(Entity* player);

    /**
     * Invoked when the player responds to the GUI.
     */
    void HandleMessageBoxResponse(Entity* player, const std::string& id);

    /**
     * Get the racing data from a player's LWOOBJID.
     */
    RacingPlayerInfo* GetPlayerData(LWOOBJID playerID);

    /**
     * Formats a time to a string, currently unused
     * @param time the time to format
     * @return the time formatted as string
     */
    static std::string FormatTimeString(time_t time);

private:

    /**
     * Spawns a stock car for the player on a free start mark.
     */
    void SpawnLoanerCar(Entity* player);

    /**
     * Hands out the loaner cars and cleans up those of players who left.
     */
    void UpdateLoanerCars(float deltaTime);

    /**
     * Puts the player in control of their loaner car.
     */
    void PossessLoanerCar(LoanerCar& loaner);

    /**
     * Counts down, then keeps track of the laps of a player who is driving their loaner car.
     */
    void UpdateLoanerRace(LoanerCar& loaner, const Entity* player, float deltaTime);

    /**
     * Returns whether a loaner car is somewhere it can't drive back from, usually because it fell off the track.
     */
    bool IsLoanerOffTrack(const LoanerCar& loaner, const NiPoint3& position) const;

    /**
     * Starts putting the player back on the track in a new car.
     *
     * @param delay seconds to wait first, to show the crash
     */
    void StartLoanerReset(LoanerCar& loaner, float delay);

    /**
     * Spawns the replacement car at the last reset point and puts the player in it.
     */
    void UpdateLoanerReset(LoanerCar& loaner, const Entity* player, float deltaTime);

    /**
     * Swaps the player's car for the replacement.
     */
    void FinishLoanerReset(LoanerCar& loaner);

    /**
     * Invoked when a loaner car crosses the finish line at the end of a lap.
     */
    void OnLoanerLap(LoanerCar& loaner, const Entity* player);

    /**
     * Sends the driver list in the race UI if the order changed.
     *
     * @param force send it even if it didn't change
     */
    void UpdateLoanerPositions(bool force);

    /**
     * Wrecks a car that was hit by a weapon and starts its reset.
     *
     * @param vehicleID the car that was hit: a loaner car or the practice target
     * @param sourceID the car that did it
     * @return whether it was one of those cars
     */
    bool WreckCar(LWOOBJID vehicleID, LWOOBJID sourceID);

    /**
     * Blows up the landmines that cars drive over.
     */
    void UpdateLandmines(float deltaTime);

    /**
     * Keeps a parked car on the first straight to shoot at, so the weapons can be tested alone.
     */
    void UpdatePracticeTarget(float deltaTime);

    /**
     * Sends a notification to the client race script, RACE_CLIENT.lua.
     */
    void NotifyRaceClient(const std::u16string& name, const SystemAddress& sysAddr, int32_t param1 = 0, int32_t param2 = 0,
                          LWOOBJID paramObj = LWOOBJID_EMPTY, const std::string& paramStr = "") const;

    /**
     * The driver order last sent to the clients
     */
    std::vector<std::string> m_LoanerPositions;

    /**
     * Whether players get a stock car to drive around in, instead of a race with their own car
     */
    bool m_LoanerCars;

    /**
     * The loaner cars in use
     */
    std::vector<LoanerCar> m_LoanerCarList;

    /**
     * The landmines on the track
     */
    std::vector<CarLandmine> m_Landmines;

    /**
     * The parked car to shoot at; once it's wrecked, the seconds until it's removed and replaced
     */
    LWOOBJID m_PracticeTargetID = LWOOBJID_EMPTY;
    float m_PracticeTargetTimer = 0;
    bool m_PracticeTargetWrecked = false;

    /**
     * The players that are currently racing
     */
    std::vector<RacingPlayerInfo> m_RacingPlayers;

    /**
     * The paths that are followed for the camera scenes
     */
    std::u16string m_PathName;

    /**
     * The ID of the activity for participating in this race
     */
    uint32_t m_ActivityID;

    /**
     * The world the players return to when they finish the race
     */
    uint32_t m_MainWorld;

    /**
     * The number of laps that are remaining for the winning player
     */
    uint16_t m_RemainingLaps;

    /**
     * The ID of the player that's currently winning the race
     */
    LWOOBJID m_LeadingPlayer;

    /**
     * The overall best lap from all the players
     */
    float m_RaceBestLap;

    /**
     * The overall best time from all the players
     */
    float m_RaceBestTime;

    /**
     * Whether or not the race has started
     */
    bool m_Started;

    /**
     * The time left until the race will start
     */
    float m_StartTimer;

    /**
     * The time left for loading the players
     */
    float m_LoadTimer;

    /**
     * Whether or not all players have loaded
     */
    bool m_Loaded;

    /**
     * The number of loaded players
     */
    uint32_t m_LoadedPlayers;

    /**
     * All the players that are in the lobby, loaded or not
     */
    std::vector<LWOOBJID> m_LobbyPlayers;

    /**
     * The number of players that have finished the race
     */
    uint32_t m_Finished;

    /**
     * The time the race was started
     */
    time_t m_StartTime;

    /**
     * Timer for tracking how long a player was alone in this race
     */
    float m_EmptyTimer;

    bool m_SoloRacing;
};
