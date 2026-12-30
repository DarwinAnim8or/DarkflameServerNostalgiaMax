//I can feel my soul being torn apart with every script added to this monstrosity. 
// skate fast eat trash
// do you think god stays in heaven because he too lives in fear of what he's created?

#include "CppScripts.h"
#include "GameMessages.h"
#include "dpWorld.h"
#include "Entity.h"
#include "ScriptComponent.h"
#include "EntityManager.h"
#include "Game.h"
#include "dLogger.h"
#include "InvalidScript.h"

//VE / AG scripts:
#include "AgShipPlayerDeathTrigger.h"
#include "AgShipPlayerShockServer.h"
#include "AgSpaceStuff.h"
#include "AgImagSmashable.h"
#include "NpcNpSpacemanBob.h"
#include "StoryBoxInteractServer.h"
#include "Binoculars.h"
#include "AllCrateChicken.h"
#include "SsModularBuildServer.h"
#include "TouchMissionUpdateServer.h"
#include "ActSharkPlayerDeathTrigger.h"
#include "BaseEnemyMech.h"
#include "ZoneAgSurvival.h"
#include "ZoneGfSurvival.h"
#include "AgBusDoor.h"
#include "AgTurret.h"
#include "AgMonumentBirds.h"
#include "AgLaserSensorServer.h"
#include "AgMonumentLaserServer.h"
#include "AgFans.h"
#include "AgQbElevator.h"
#include "AgBugsprayer.h"
#include "WishingWellServer.h"
#include "NpcAgCourseStarter.h"
#include "AgMonumentRaceGoal.h"
#include "NpcCowboyServer.h"
#include "AgStromlingProperty.h"
#include "YrkNpcOnTimer.h"
#include "AgDarkSpiderling.h"
#include "PropertyFXDamage.h"
#include "AgPropguards.h"
#include "NpcPirateServer.h"
#include "AgPicnicBlanket.h"
#include "FvGuildCreate.h"
#include "AgMonumentRaceCancel.h"
#include "AgSurvivalBuffStation.h"
#include "AgSurvivalShieldGenerator.h"

// NS Scripts
#include "NsGetFactionMissionServer.h"
#include "NsQbImaginationStatue.h"
#include "NsConcertChoiceBuildManager.h"
#include "NsConcertChoiceBuild.h"
#include "NsConcertQuickBuild.h"
#include "AgStagePlatforms.h"
#include "NsConcertInstrument.h"
#include "NsJonnyFlagMissionServer.h"
#include "StinkyFishTarget.h"
#include "ZoneNsProperty.h"
#include "NsTokenConsoleServer.h"
#include "NsLupTeleport.h"
#include "ClRing.h"
#include "WildAmbients.h"
#include "PropertyDeathPlane.h"

// PR Scripts
#include "PrWhistle.h"
#include "PrSeagullFly.h"
#include "HydrantBroken.h"
#include "HydrantSmashable.h"
#include "PetDigServer.h"
#include "PetFromDigServer.h"
#include "PetFromObjectServer.h"
#include "DamagingPets.h"

// GF Scripts
#include "GfTikiTorch.h"
#include "GfCampfire.h"
#include "GfFirePuzzle.h"
#include "GfTikiHeads.h"
#include "GfOrgan.h"
#include "GfBanana.h"
#include "GfBananaCluster.h"
#include "GfJailkeepMission.h"
#include "TriggerAmbush.h"
#include "GfCaptainsCannon.h"
#include "ActCannonInstance.h"
#include "ZoneGfServer.h"
#include "MastTeleport.h"
#include "GfJailWalls.h"
#include "QbEnemyStunner.h"
#include "PetDigBuild.h"
#include "SpawnLionServer.h"
#include "BaseEnemyApe.h"
#include "GfApeSmashingQB.h"
#include "ZoneGfProperty.h"

// SG Scripts
#include "SGCannon.h"
#include "ZoneSGServer.h"

// FV Scripts
#include "FvCandle.h"
#include "EnemyRoninSpawner.h"
#include "ActNinjaTurret.h"
#include "FvMaelstromCavalry.h"
#include "FvHorsemenTrigger.h"
#include "FvFlyingCreviceDragon.h"
#include "FvMaelstromDragon.h"
#include "FvDragonSmashingGolemQb.h"
#include "TreasureChestDragonServer.h"
#include "InstanceExitTransferPlayerToLastNonInstance.h"
#include "FvFreeGfNinjas.h"
#include "FvPandaServer.h"
#include "FvPandaSpawnerServer.h"
#include "ZoneFvProperty.h"
#include "FvBrickPuzzleServer.h"
#include "FvConsoleLeftQuickbuild.h"
#include "FvConsoleRightQuickbuild.h"
#include "FvFacilityBrick.h"
#include "ImgBrickConsoleQB.h"
#include "ActParadoxPipeFix.h"
#include "FvNinjaGuard.h"
#include "FvPassThroughWall.h"
#include "FvBounceOverWall.h"

// FB Scripts
#include "AgJetEffectServer.h"
#include "AgSalutingNpcs.h"
#include "SpecialImaginePowerupSpawner.h"

// Misc Scripts
#include "ExplodingAsset.h"
#include "ActPlayerDeathTrigger.h"
#include "CrabServer.h"
#include "GrowingFlower.h"
#include "BaseFootRaceManager.h"
#include "PropertyPlatform.h"
#include "MailBoxServer.h"

// Racing Scripts
#include "RaceImagineCrateServer.h"
#include "ActVehicleDeathTrigger.h"
#include "RaceImaginePowerup.h"
#include "RaceMaelstromGeiser.h"
#include "FvRaceSmashEggImagineServer.h"
#include "RaceSmashServer.h"

// Shared interactable scripts
#include "BaseInteractDropLootServer.h"
#include "TokenConsoleServer.h"
#include "ForceVolumeServer.h"

// DLU Scripts
#include "SbLupTeleport.h"
#include "DLUVanityNPC.h"

// Scripted equipment
#include "PropertyDevice.h"
#include "ImaginationBackpackHealServer.h"

// Survival scripts
#include "AgSurvivalStromling.h"
#include "AgSurvivalMech.h"
#include "AgSurvivalSpiderling.h"
#include "GfSurvivalEnemies.h"
#include "GfReneeServer.h"

//Big bad global bc this is a namespace and not a class:
InvalidScript* invalidToReturn = new InvalidScript();
std::map<std::string, CppScripts::Script*> m_Scripts;

// yeah sorry darwin ill fix the global later

CppScripts::Script* CppScripts::GetScript(Entity* parent, const std::string& scriptName) {
	Script* script;

	if (m_Scripts.find(scriptName) != m_Scripts.end()) {
		script = m_Scripts[scriptName];

		return script;
	}

	script = invalidToReturn;

	//VE / AG:
	if (scriptName == "scripts\\ai\\AG\\L_AG_SHIP_PLAYER_DEATH_TRIGGER.lua")
		script = new AgShipPlayerDeathTrigger();
	else if (scriptName == "scripts\\ai\\NP\\L_NPC_NP_SPACEMAN_BOB.lua")
		script = new NpcNpSpacemanBob();
	else if (scriptName == "scripts\\ai\\AG\\L_AG_SPACE_STUFF.lua") // Broken, will (sometimes) display all animations at once on initial login
		script = new AgSpaceStuff();
	else if (scriptName == "scripts\\ai\\AG\\L_AG_SHIP_PLAYER_SHOCK_SERVER.lua")
		script = new AgShipPlayerShockServer();
	else if (scriptName == "scripts\\ai\\AG\\L_AG_IMAG_SMASHABLE.lua")
		script = new AgImagSmashable();
	else if (scriptName == "scripts\\02_server\\Map\\General\\L_STORY_BOX_INTERACT_SERVER.lua")
		script = new StoryBoxInteractServer();
	else if (scriptName == "scripts\\02_server\\Map\\General\\L_BINOCULARS.lua")
		script = new Binoculars();
	else if (scriptName == "scripts\\ai\\WILD\\L_ALL_CRATE_CHICKEN.lua")
		script = new AllCrateChicken();
	else if (scriptName == "scripts\\02_server\\Map\\SS\\L_SS_MODULAR_BUILD_SERVER.lua")
		script = new SsModularBuildServer();
	else if (scriptName == "scripts\\02_server\\Map\\General\\L_POI_MISSION.lua")
		script = new InvalidScript(); // this is done in Entity.cpp, not needed for our implementation
	else if (scriptName == "scripts\\02_server\\Map\\General\\L_TOUCH_MISSION_UPDATE_SERVER.lua")
		script = new TouchMissionUpdateServer();
	else if (scriptName == "scripts\\ai\\AG\\L_ACT_SHARK_PLAYER_DEATH_TRIGGER.lua")
		script = new ActSharkPlayerDeathTrigger();
	else if (scriptName == "scripts\\02_server\\Enemy\\General\\L_BASE_ENEMY_MECH.lua")
		script = new BaseEnemyMech();
	else if (scriptName == "scripts\\zone\\AG\\L_ZONE_AG_SURVIVAL.lua")
		script = new ZoneAgSurvival();
	else if (scriptName == "scripts\\zone\\GF\\L_ZONE_GF_SURVIVAL_INSTANCE.lua")
		script = new ZoneGfSurvival();
	else if (scriptName == "scripts\\02_server\\Objects\\L_BUFF_STATION_SERVER.lua" || scriptName == "scripts\\ai\\AG\\L_AG_BUFF_STATION.lua")
		script = new AgSurvivalBuffStation();
	else if (scriptName == "scripts\\ai\\AG\\L_AG_SHIELD_GENERATOR.lua")
		script = new AgSurvivalShieldGenerator();
	else if (scriptName == "scripts\\ai\\AG\\L_AG_BUS_DOOR.lua")
		script = new AgBusDoor();
	else if (scriptName == "scripts\\ai\\AG\\L_AG_TURRET.lua" || scriptName == "scripts\\ai\\AG\\L_AG_TURRET_FOR_SHIP.lua")
		script = new AgTurret();
	else if (scriptName == "scripts\\02_server\\Map\\AG\\L_AG_LASER_SENSOR_SERVER.lua")
		script = new AgLaserSensorServer();
	else if (scriptName == "scripts\\02_server\\Map\\AG\\L_AG_MONUMENT_LASER_SERVER.lua")
		script = new AgMonumentLaserServer();
	else if (scriptName == "scripts\\ai\\AG\\L_AG_FANS.lua")
		script = new AgFans();
	else if (scriptName == "scripts\\02_server\\Map\\AG\\L_AG_MONUMENT_BIRDS.lua")
		script = new AgMonumentBirds();
	else if (scriptName == "scripts\\ai\\SPEC\\L_SPECIAL_IMAGINE-POWERUP-SPAWNER.lua")
		script = new SpecialImaginePowerupSpawner();
	else if (scriptName == "scripts\\ai\\AG\\L_AG_SALUTING_NPCS.lua")
		script = new AgSalutingNpcs();
	else if (scriptName == "scripts\\ai\\AG\\L_AG_JET_EFFECT_SERVER.lua")
		script = new AgJetEffectServer();
	else if (scriptName == "scripts\\ai\\AG\\L_AG_QB_Elevator.lua")
		script = new AgQbElevator();
	else if (scriptName == "scripts\\02_server\\Map\\AG\\L_AG_BUGSPRAYER.lua")
		script = new AgBugsprayer();
	else if (scriptName == "scripts\\02_server\\Map\\AG\\L_NPC_AG_COURSE_STARTER.lua" || scriptName == "scripts\\ai\\AG\\L_NPC_AG_COURSE_STARTER.lua")
		script = new NpcAgCourseStarter(); // alpha: Rusty (LOT 6011, ScriptComponent 847) uses the scripts\ai path
	else if (scriptName == "scripts\\02_server\\Map\\AG\\L__AG_MONUMENT_RACE_GOAL.lua")
		script = new AgMonumentRaceGoal();
    else if (scriptName == "scripts\\02_server\\Map\\AG\\L__AG_MONUMENT_RACE_CANCEL.lua")
        script = new AgMonumentRaceCancel();
	else if (scriptName == "scripts\\02_server\\Map\\AG\\L_NPC_COWBOY_SERVER.lua")
		script = new NpcCowboyServer();
	else if (scriptName == "scripts\\ai\\AG\\L_AG_STROMBIE_PROPERTY.lua")
	    script = new AgStromlingProperty();
	else if (scriptName == "scripts\\ai\\YRK\\L_YRK_NPC_ON_TIMER.lua")
	    script = new YrkNpcOnTimer();
	else if (scriptName == "scripts\\ai\\AG\\L_AG_DARKLING_MECH.lua")
	    script = new BaseEnemyMech();
	else if (scriptName == "scripts\\ai\\AG\\L_AG_DARK_SPIDERLING.lua")
	    script = new AgDarkSpiderling();
	else if (scriptName == "scripts\\ai\\PROPERTY\\L_PROP_GUARDS.lua")
	    script = new AgPropguards();
	else if (scriptName == "scripts\\ai\\PROPERTY\\L_PROPERTY_FX_DAMAGE.lua")
	    script = new PropertyFXDamage();
	else if (scriptName == "scripts\\02_server\\Map\\AG\\L_NPC_PIRATE_SERVER.lua")
	    script = new NpcPirateServer();
	else if (scriptName == "scripts\\ai\\AG\\L_AG_PICNIC_BLANKET.lua")
	    script = new AgPicnicBlanket();
	else if (scriptName == "scripts\\ai\\FV\\L_GUILD_CREATE.lua")
	    script = new FvGuildCreate();
	// Win32 thinks this if chain is too long, let's cut it up and serve it as a three course meal
	//NS:
	if (scriptName == "scripts\\ai\\NS\\L_NS_GET_FACTION_MISSION_SERVER.lua")
		script = new NsGetFactionMissionServer();
	else if (scriptName == "scripts\\ai\\NS\\L_NS_QB_IMAGINATION_STATUE.lua")
		script = new NsQbImaginationStatue();
	else if (scriptName == "scripts\\02_server\\Map\\NS\\CONCERT_CHOICEBUILD_MANAGER_SERVER.lua")
	    script = new NsConcertChoiceBuildManager();
	else if (scriptName == "scripts\\ai\\NS\\L_NS_CONCERT_CHOICEBUILD.lua")
	    script = new NsConcertChoiceBuild();
	else if (scriptName == "scripts\\ai\\NS\\L_NS_CONCERT_QUICKBUILD.lua")
	    script = new NsConcertQuickBuild();
	else if (scriptName == "scripts\\ai\\AG\\L_AG_STAGE_PLATFORMS.lua")
	    script = new AgStagePlatforms();
	else if (scriptName == "scripts\\ai\\NS\\L_NS_CONCERT_INSTRUMENT_QB.lua")
	    script = new NsConcertInstrument();
	else if (scriptName == "scripts\\ai\\NS\\L_NS_JONNY_FLAG_MISSION_SERVER.lua")
	    script = new NsJonnyFlagMissionServer(); // alpha mission 482
	else if (scriptName == "scripts\\02_server\\Objects\\L_STINKY_FISH_TARGET.lua")
	    script = new StinkyFishTarget();
	else if (scriptName == "scripts\\zone\\PROPERTY\\NS\\L_ZONE_NS_PROPERTY.lua")
	    script = new ZoneNsProperty();
	else if (scriptName == "scripts\\02_server\\Map\\NS\\L_NS_TOKEN_CONSOLE_SERVER.lua")
		script = new NsTokenConsoleServer();
	else if (scriptName == "scripts\\02_server\\Map\\NS\\L_NS_LUP_TELEPORT.lua")
		script = new NsLupTeleport();
	else if (scriptName == "scripts/ai/NS/L_CL_RING.lua")
	    script = new ClRing();
	else if (scriptName == "scripts\\ai\\WILD\\L_WILD_AMBIENTS.lua")
	    script = new WildAmbients();
	else if (scriptName == "scripts\\ai\\NS\\NS_PP_01\\L_NS_PP_01_TELEPORT.lua")
		script = new PropertyDeathPlane();

	//GF:
	else if (scriptName == "scripts\\02_server\\Map\\GF\\L_GF_TORCH.lua")
		script = new GfTikiTorch();
	else if (scriptName == "scripts\\ai\\GF\\L_SPECIAL_FIREPIT.lua")
		script = new GfCampfire();
	else if (scriptName == "scripts\\TestAndExample\\L_FIREPUZZLE.lua") // cut GF tiki village
		script = new GfFirePuzzle();
	else if (scriptName == "scripts\\ai\\GF\\CHOICEBUILD_TIKI_OBJECT.lua")
		script = new GfTikiChoiceBuild();
	else if (scriptName == "scripts\\ai\\GF\\L_GF_TIKI_QUICKBUILD.lua")
		script = new GfTikiHead();
	else if (scriptName == "scripts\\ai\\GF\\TIKI_CHOICEBUILD_PUZZLE.lua")
		script = new GfTikiPuzzleManager();
	else if (scriptName == "scripts\\ai\\GF\\L_GF_ORGAN.lua")
		script = new GfOrgan();
	else if (scriptName == "scripts\\ai\\GF\\L_GF_BANANA.lua")
		script = new GfBanana();
	else if (scriptName == "scripts\\ai\\GF\\L_GF_BANANA_CLUSTER.lua")
		script = new GfBananaCluster();
	else if (scriptName == "scripts/ai/GF/L_GF_JAILKEEP_MISSION.lua")
		script = new GfJailkeepMission();
	else if (scriptName == "scripts\\ai\\GF\\L_TRIGGER_AMBUSH.lua")
		script = new TriggerAmbush();
	else if (scriptName == "scripts\\ai\\ACT\\L_ACT_CANNON_INSTANCE.lua") // alpha GF SG entry cannon, LOT 4860
		script = new ActCannonInstance();
	else if (scriptName == "scripts\\02_server\\DLU\\L_NS_DUCK_SG_ENTRY.lua") // NS Duck Showcaser 6637, set in Entity.cpp
		script = new ActCannonInstance();
	else if (scriptName == "scripts\\ai\\GF\\L_ZONE_GF.lua") // alpha GF zone script: "PlaySG" -> zone 1302
		script = new ZoneGfServer();
	else if (scriptName == "scripts\\zone\\NS\\L_ZONE_NS.lua") // alpha NS zone script: "PlaySG" from the Duck Showcaser -> zone 1202
		script = new ZoneGfServer();
	else if (scriptName == "scripts\\02_server\\Map\\GF\\L_GF_CAPTAINS_CANNON.lua")
		script = new GfCaptainsCannon();
	else if (scriptName == "scripts\\02_server\\Map\\GF\\L_MAST_TELEPORT.lua")
		script = new MastTeleport();
	else if (scriptName == "scripts\\ai\\GF\\L_GF_JAIL_WALLS.lua")
		script = new GfJailWalls();
	else if (scriptName == "scripts\\02_server\\Map\\General\\L_QB_ENEMY_STUNNER.lua")
		script = new QbEnemyStunner();
	else if (scriptName == "scripts\\ai\\GF\\L_GF_PET_DIG_BUILD.lua")
	  script = new PetDigBuild(); // Technically also used once in AG
	else if (scriptName == "scripts\\02_server\\Map\\GF\\L_SPAWN_LION_SERVER.lua")
		script = new SpawnLionServer();
	else if (scriptName == "scripts\\02_server\\Enemy\\General\\L_BASE_ENEMY_APE.lua")
		script = new BaseEnemyApe();
	else if (scriptName == "scripts\\02_server\\Enemy\\General\\L_GF_APE_SMASHING_QB.lua")
		script = new GfApeSmashingQB();
	else if (scriptName == "scripts\\zone\\PROPERTY\\GF\\L_ZONE_GF_PROPERTY.lua")
	    script = new ZoneGfProperty();

	// SG
	else if (scriptName == "scripts\\ai\\MINIGAME\\SG_GF\\SERVER\\SG_CANNON.lua")
	    script = new SGCannon();
	else if (scriptName == "scripts\\ai\\MINIGAME\\SG_GF\\L_ZONE_SG_SERVER.lua"
	         || scriptName == "scripts\\ai\\MINIGAME\\SG_NS\\L_ZONE_SG_NS_SERVER.lua") // NS duck gallery, zone 1202
	    script = new ZoneSGServer();

	//PR:
	else if (scriptName == "scripts\\client\\ai\\PR\\L_PR_WHISTLE.lua")
		script = new PrWhistle();
	else if (scriptName == "scripts\\02_server\\Map\\PR\\L_PR_SEAGULL_FLY.lua")
		script = new PrSeagullFly();
	else if (scriptName == "scripts\\ai\\PETS\\L_HYDRANT_SMASHABLE.lua")
		script = new HydrantSmashable();
	else if (scriptName == "scripts\\02_server\\map\\PR\\L_HYDRANT_BROKEN.lua")
		script = new HydrantBroken();
	else if (scriptName == "scripts\\02_server\\Map\\General\\PET_DIG_SERVER.lua")
		script = new PetDigServer();
    else if (scriptName == "scripts\\client\\ai\\PR\\L_CRAB_SERVER.lua")
        script = new CrabServer();
    else if (scriptName == "scripts\\02_server\\Pets\\L_PET_FROM_DIG_SERVER.lua")
        script = new PetFromDigServer();
    else if (scriptName == "scripts\\02_server\\Pets\\L_PET_FROM_OBJECT_SERVER.lua")
        script = new PetFromObjectServer();
    else if (scriptName == "scripts\\02_server\\Pets\\L_DAMAGING_PET.lua")
        script = new DamagingPets();

	//FV Scripts:
	else if (scriptName == "scripts\\02_server\\Map\\FV\\L_ACT_CANDLE.lua")
		script = new FvCandle();
	else if (scriptName == "scripts\\02_server\\Map\\FV\\L_ENEMY_RONIN_SPAWNER.lua")
		script = new EnemyRoninSpawner();
	else if (scriptName == "scripts\\02_server\\Enemy\\FV\\L_FV_MAELSTROM_CAVALRY.lua")
		script = new FvMaelstromCavalry();
	else if (scriptName == "scripts\\ai\\FV\\L_ACT_NINJA_TURRET_1.lua")
		script = new ActNinjaTurret();
	else if (scriptName == "scripts\\02_server\\Map\\FV\\L_FV_HORSEMEN_TRIGGER.lua")
		script = new FvHorsemenTrigger();
	else if (scriptName == "scripts\\ai\\FV\\L_FV_FLYING_CREVICE_DRAGON.lua")
		script = new FvFlyingCreviceDragon();
	else if (scriptName == "scripts\\02_server\\Enemy\\FV\\L_FV_MAELSTROM_DRAGON.lua")
		script = new FvMaelstromDragon();
	else if (scriptName == "scripts\\ai\\FV\\L_FV_DRAGON_SMASHING_GOLEM_QB.lua")
		script = new FvDragonSmashingGolemQb();
	else if (scriptName == "scripts\\02_server\\Enemy\\General\\L_TREASURE_CHEST_DRAGON_SERVER.lua")
		script = new TreasureChestDragonServer();
	else if (scriptName == "scripts\\ai\\GENERAL\\L_INSTANCE_EXIT_TRANSFER_PLAYER_TO_LAST_NON_INSTANCE.lua")
		script = new InstanceExitTransferPlayerToLastNonInstance();
	else if (scriptName == "scripts\\ai\\FV\\L_NPC_FREE_GF_NINJAS.lua")
	    script = new FvFreeGfNinjas();
	else if (scriptName == "scripts\\ai\\FV\\L_FV_PANDA_SPAWNER_SERVER.lua")
	    script = new FvPandaSpawnerServer();
	else if (scriptName == "scripts\\ai\\FV\\L_FV_PANDA_SERVER.lua")
	    script = new FvPandaServer();
    else if (scriptName == "scripts\\zone\\PROPERTY\\FV\\L_ZONE_FV_PROPERTY.lua")
        script = new ZoneFvProperty();
	else if (scriptName == "scripts\\ai\\FV\\L_FV_BRICK_PUZZLE_SERVER.lua")
		script = new FvBrickPuzzleServer();
	else if (scriptName == "scripts\\ai\\FV\\L_FV_CONSOLE_LEFT_QUICKBUILD.lua")
		script = new FvConsoleLeftQuickbuild();
	else if (scriptName == "scripts\\ai\\FV\\L_FV_CONSOLE_RIGHT_QUICKBUILD.lua")
		script = new FvConsoleRightQuickbuild();
	else if (scriptName == "scripts\\ai\\FV\\L_FV_FACILITY_BRICK.lua")
		script = new FvFacilityBrick();
	else if (scriptName == "scripts\\02_server\\Map\\FV\\L_IMG_BRICK_CONSOLE_QB.lua")
		script = new ImgBrickConsoleQB();
	else if (scriptName == "scripts\\ai\\FV\\L_ACT_PARADOX_PIPE_FIX.lua")
		script = new ActParadoxPipeFix();
	else if (scriptName == "scripts\\ai\\FV\\L_FV_NINJA_GUARDS.lua")
		script = new FvNinjaGuard();
	else if (scriptName == "scripts\\ai\\FV\\L_ACT_PASS_THROUGH_WALL.lua")
		script = new FvPassThroughWall();
	else if (scriptName == "scripts\\ai\\FV\\L_ACT_BOUNCE_OVER_WALL.lua")
		script = new FvBounceOverWall();

	//Misc:
	if (scriptName == "scripts\\02_server\\Map\\General\\L_EXPLODING_ASSET.lua")
		script = new ExplodingAsset();
	else if (scriptName == "scripts\\02_server\\Map\\General\\L_WISHING_WELL_SERVER.lua")
		script = new WishingWellServer();
	else if (scriptName == "scripts\\ai\\ACT\\L_ACT_PLAYER_DEATH_TRIGGER.lua")
		script = new ActPlayerDeathTrigger();
    else if (scriptName == "scripts\\02_server\\Map\\General\\L_GROWING_FLOWER_SERVER.lua")
        script = new GrowingFlower();
	else if (scriptName == "scripts\\02_server\\Map\\General\\L_TOKEN_CONSOLE_SERVER.lua")
		script = new TokenConsoleServer();
    else if (scriptName == "scripts\\ai\\ACT\\FootRace\\L_ACT_BASE_FOOT_RACE.lua")
        script = new BaseFootRaceManager();
    else if (scriptName == "scripts\\02_server\\Map\\General\\L_PROP_PLATFORM.lua")
        script = new PropertyPlatform();
	else if (scriptName == "scripts\\02_server\\Map\\General\\L_MAIL_BOX_SERVER.lua")
		script = new MailBoxServer();

	//Racing:
	else if (scriptName == "scripts\\ai\\RACING\\OBJECTS\\RACE_IMAGINE_CRATE_SERVER.lua")
		script = new RaceImagineCrateServer();
	else if (scriptName == "scripts\\ai\\ACT\\L_ACT_VEHICLE_DEATH_TRIGGER.lua")
		script = new ActVehicleDeathTrigger();
	else if (scriptName == "scripts\\ai\\RACING\\OBJECTS\\RACE_IMAGINE_POWERUP.lua")
		script = new RaceImaginePowerup();
	else if (scriptName == "scripts\\02_server\\Map\\FV\\Racing\\RACE_MAELSTROM_GEISER.lua")
		script = new RaceMaelstromGeiser();
	else if (scriptName == "scripts\\ai\\RACING\\OBJECTS\\FV_RACE_SMASH_EGG_IMAGINE_SERVER.lua")
	    script = new FvRaceSmashEggImagineServer();
	else if (scriptName == "scripts\\ai\\RACING\\OBJECTS\\RACE_SMASH_SERVER.lua")
	    script = new RaceSmashServer();

	//Shared interactables:
	else if (scriptName == "scripts\\02_server\\Map\\General\\L_BASE_INTERACT_DROP_LOOT_SERVER.lua")
		script = new BaseInteractDropLootServer();
	else if (scriptName == "scripts\\02_server\\Map\\General\\L_FORCE_VOLUME_SERVER.lua")
		script = new ForceVolumeServer();

	//DLU:
	else if (scriptName == "scripts\\02_server\\DLU\\L_SB_LUP_TELEPORT.lua")
		script = new SbLupTeleport();
	else if (scriptName == "scripts\\02_server\\DLU\\DLUVanityNPC.lua")
		script = new DLUVanityNPC();

	// Survival minigame
	else if (scriptName == "scripts\\02_server\\Enemy\\Survival\\L_AG_SURVIVAL_STROMBIE.lua" || scriptName == "scripts\\ai\\AG\\Survival\\L_AG_SURVIVAL_STROMBIE.lua")
	    script = new AgSurvivalStromling();
	else if (scriptName == "scripts\\02_server\\Enemy\\Survival\\L_AG_SURVIVAL_DARKLING_MECH.lua" || scriptName == "scripts\\ai\\AG\\Survival\\L_AG_SURVIVAL_DARKLING_MECH.lua")
	    script = new AgSurvivalMech();
	else if (scriptName == "scripts\\02_server\\Enemy\\Survival\\L_AG_SURVIVAL_DARK_SPIDERLING.lua" || scriptName == "scripts\\ai\\AG\\Survival\\L_AG_SURVIVAL_DARK_SPIDERLING.lua")
	    script = new AgSurvivalSpiderling();
	else if (scriptName == "scripts\\ai\\GF\\Survival\\L_GF_SURVIVAL_DARKLING_PIRATE.lua")
	    script = new GfSurvivalPirate();
	else if (scriptName == "scripts\\ai\\GF\\Survival\\L_GF_SURVIVAL_DARKLING_CAPTAIN.lua")
	    script = new GfSurvivalAdmiral();
	else if (scriptName == "scripts\\ai\\GF\\Survival\\L_GF_SURVIVAL_DARKLING_APE.lua")
	    script = new GfSurvivalApe();
	else if (scriptName == "scripts\\ai\\AG\\L_AG_SENTINEL_GUARD.lua")
	    script = new GfReneeServer(); // shared with the Epsilon NPCs; only acts for Renee

	// Scripted equipment
	else if (scriptName == "scripts\\02_server\\Map\\General\\L_PROPERTY_DEVICE.lua")
	    script = new PropertyDevice();
	else if (scriptName == "scripts\\02_server\\Map\\General\\L_IMAG_BACKPACK_HEALS_SERVER.lua")
	    script = new ImaginationBackpackHealServer();

	//Ignore these scripts:
	else if (scriptName == "scripts\\02_server\\Enemy\\General\\L_SUSPEND_LUA_AI.lua")
		script = invalidToReturn;
	else if (scriptName == "scripts\\02_server\\Enemy\\General\\L_BASE_ENEMY_SPIDERLING.lua")
		script = invalidToReturn;
	else if (script == invalidToReturn) {
		if (scriptName.length() > 0)
			Game::logger->LogDebug("CppScripts", "Attempted to load CppScript for '" + scriptName + "', but returned InvalidScript.\n");
			// information not really needed for sys admins but is for developers

		script = invalidToReturn;
	}

	m_Scripts[scriptName] = script;
	return script;
}

std::vector<CppScripts::Script*> CppScripts::GetEntityScripts(Entity* entity) {
	std::vector<CppScripts::Script*> scripts;
	std::vector<ScriptComponent*> comps = entity->GetScriptComponents();
	for (ScriptComponent* scriptComp : comps) {
		if (scriptComp != nullptr) {
			scripts.push_back(scriptComp->GetScript());
		}
	}
	return scripts;
}

CppScripts::Script::Script() {

}

CppScripts::Script::~Script() {

}
