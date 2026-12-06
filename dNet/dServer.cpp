#define _VARIADIC_MAX 10
#include "dServer.h"
#include <cstring>
#include <unordered_set>
#include "AlphaGameMessages.h"
#include "dNetCommon.h"
#include "dLogger.h"

#include "RakNetworkFactory.h"
#include "MessageIdentifiers.h"

#include "PacketUtils.h"
#include "dMessageIdentifiers.h"
#include "MasterPackets.h"
#include "ZoneInstanceManager.h"

//! Replica Constructor class
class ReplicaConstructor : public ReceiveConstructionInterface {
public: 
    ReplicaReturnResult ReceiveConstruction(RakNet::BitStream *inBitStream, RakNetTime timestamp, NetworkID networkID, NetworkIDObject *existingObject, SystemAddress senderId, ReplicaManager *caller) {
        return REPLICA_PROCESSING_DONE;
    }
} ConstructionCB;

//! Replica Download Sender class
class ReplicaSender : public SendDownloadCompleteInterface {
public:
    ReplicaReturnResult SendDownloadComplete(RakNet::BitStream *outBitStream, RakNetTime currentTime, SystemAddress senderId, ReplicaManager *caller) {
        return REPLICA_PROCESSING_DONE;
    }
} SendDownloadCompleteCB;

//! Replica Download Receiver class
class ReplicaReceiever : public ReceiveDownloadCompleteInterface {
public:
    ReplicaReturnResult ReceiveDownloadComplete(RakNet::BitStream *inBitStream, SystemAddress senderId, ReplicaManager *caller) {
        return REPLICA_PROCESSING_DONE;
    }
} ReceiveDownloadCompleteCB;

dServer::dServer(const std::string& ip, int port, int instanceID, int maxConnections, bool isInternal, bool useEncryption, dLogger* logger, const std::string masterIP, int masterPort, ServerType serverType, unsigned int zoneID) {
	mIP = ip;
	mPort = port;
	mZoneID = zoneID;
	mInstanceID = instanceID;
	mMaxConnections = maxConnections;
	mIsInternal = isInternal;
	mUseEncryption = useEncryption;
	mLogger = logger;
	mMasterIP = masterIP;
	mMasterPort = masterPort;
	mMasterConnectionActive = false;
	mNetIDManager = nullptr;
	mReplicaManager = nullptr;
	mServerType = serverType;

	//Attempt to start our server here:
	mIsOkay = Startup();

	//Forcibly log to both the console and our file what ip, port and possibly zoneID / instanceID we're running on:
	bool prevLogSetting = mLogger->GetIsLoggingToConsole();
	mLogger->SetLogToConsole(true);

	if (mIsOkay) {
		if (zoneID == 0)
			mLogger->Log("dServer", "Server is listening on %s:%i with encryption: %i\n", ip.c_str(), port, int(useEncryption));
		else
			mLogger->Log("dServer", "Server is listening on %s:%i with encryption: %i, running zone %i / %i\n", ip.c_str(), port, int(useEncryption), zoneID, instanceID);
	}
	else { mLogger->Log("dServer", "FAILED TO START SERVER ON IP/PORT: %s:%i\n", ip.c_str(), port); return; }

	mLogger->SetLogToConsole(prevLogSetting);

	//Connect to master if we are not master:
	if (serverType != ServerType::Master) {
		SetupForMasterConnection();
		ConnectToMaster();
	}

	//Set up Replica if we're a world server:
	if (serverType == ServerType::World) {
		mNetIDManager = new NetworkIDManager();
		mNetIDManager->SetIsNetworkIDAuthority(true);

		mReplicaManager = new ReplicaManager();
		mReplicaManager->SetAutoParticipateNewConnections(false);
		mReplicaManager->SetAutoConstructToNewParticipants(false);
		mReplicaManager->SetAutoSerializeInScope(true);
		mReplicaManager->SetReceiveConstructionCB(&ConstructionCB);
		mReplicaManager->SetDownloadCompleteCB(&SendDownloadCompleteCB, &ReceiveDownloadCompleteCB);

		mPeer->AttachPlugin(mReplicaManager);
		mPeer->SetNetworkIDManager(mNetIDManager);
	}
}

dServer::~dServer() {
	Shutdown();
}

Packet* dServer::ReceiveFromMaster() {
	if (!mMasterPeer) return nullptr;
	if (!mMasterConnectionActive) ConnectToMaster();

	Packet* packet = mMasterPeer->Receive();
	if (packet) {
		if (packet->length < 1) { mMasterPeer->DeallocatePacket(packet); return nullptr; }

		if (packet->data[0] == ID_DISCONNECTION_NOTIFICATION || packet->data[0] == ID_CONNECTION_LOST) {
			mLogger->Log("dServer", "Lost our connection to master, shutting DOWN!\n");
			mMasterConnectionActive = false;
			//ConnectToMaster(); //We'll just shut down now
		}
	
		if (packet->data[0] == ID_CONNECTION_REQUEST_ACCEPTED) {
			mLogger->Log("dServer", "Established connection to master, zone (%i), instance (%i)\n",this->GetZoneID(), this->GetInstanceID());
			mMasterConnectionActive = true;
			mMasterSystemAddress = packet->systemAddress;
			MasterPackets::SendServerInfo(this, packet);
		}

		if (packet->data[0] == ID_USER_PACKET_ENUM) {
			if (packet->data[1] == MASTER) {
				switch (packet->data[3]) {
					case MSG_MASTER_REQUEST_ZONE_TRANSFER_RESPONSE: {
						uint64_t requestID = PacketUtils::ReadPacketU64(8, packet);
						ZoneInstanceManager::Instance()->HandleRequestZoneTransferResponse(requestID, packet);
						break;
					}

					//When we handle these packets in World instead dServer, we just return the packet's pointer.
					default:

						return packet;
				}
			}
		}

		mMasterPeer->DeallocatePacket(packet);
	}

	return nullptr;
}

Packet* dServer::Receive() {
	return mPeer->Receive();
}

void dServer::DeallocatePacket(Packet * packet) {
	mPeer->DeallocatePacket(packet);
}

void dServer::DeallocateMasterPacket(Packet * packet) {
	mMasterPeer->DeallocatePacket(packet);
}

/**
 * Game messages are built everywhere in the 1.10.64 carrier layout:
 *   [8-byte header CLIENT/MSG_CLIENT_GAME_MSG][LWOOBJID objectID][u16 gameMsgID][payload]
 * The 0.179.12 alpha client (LwoNetClient::Process_World_GameMsg, 0x009a8700) reads instead:
 *   [8-byte header][u32 payload byte length][LWOOBJID objectID][u32 gameMsgID][payload]
 * so convert here, at the one place packets leave for clients. Returns false if the packet is not a
 * game message in the 1.10.64 layout; sets dropped when it is one that must not be sent.
 */
static bool ConvertToAlphaGameMessage(RakNet::BitStream* in, RakNet::BitStream& out, bool& dropped, uint16_t& droppedID) {
	constexpr uint32_t headerSize = 8;  // 0x53, u16 connection type, u32 message id, u8 padding
	constexpr uint32_t legacyPrefix = headerSize + 8 + 2;

	const auto* data = in->GetData();
	const uint32_t size = in->GetNumberOfBytesUsed();
	if (size < legacyPrefix || data[0] != ID_USER_PACKET_ENUM) return false;

	uint16_t connectionType;
	uint32_t messageID;
	memcpy(&connectionType, data + 1, sizeof(connectionType));
	memcpy(&messageID, data + 3, sizeof(messageID));
	if (connectionType != CLIENT || messageID != MSG_CLIENT_GAME_MSG) return false;

	uint16_t gameMsgID;
	memcpy(&gameMsgID, data + headerSize + 8, sizeof(gameMsgID));

	// The alpha client's IDs end at 1209 (UpdateChatMode). Live-only messages are written with GAME_MSG::END
	// (1210) as a placeholder; they have no alpha counterpart, so never send them.
	if (gameMsgID > 1209) {
		droppedID = gameMsgID;
		dropped = true;
		return false;
	}

	// The alpha client has almost no checks when parsing a payload, so a 1.10.64-layout payload crashes
	// it. Only send payload messages whose writer has been converted (see AlphaGameMessages.h).
	if (AlphaGameMessages::HasPayload(gameMsgID) && !AlphaGameMessages::IsVerified(gameMsgID)) {
		droppedID = gameMsgID;
		dropped = true;
		return false;
	}

	out.Write(reinterpret_cast<const char*>(data), headerSize);
	out.Write(static_cast<uint32_t>(size - legacyPrefix));                       // payload byte length
	out.Write(reinterpret_cast<const char*>(data + headerSize), 8);               // objectID
	out.Write(static_cast<uint32_t>(gameMsgID));                                  // u32 gameMsgID
	out.Write(reinterpret_cast<const char*>(data + legacyPrefix), size - legacyPrefix); // payload
	return true;
}

void dServer::Send(RakNet::BitStream * bitStream, const SystemAddress & sysAddr, bool broadcast) {
	RakNet::BitStream alphaGameMessage;
	bool dropped = false;
	uint16_t droppedID = 0;
	if (ConvertToAlphaGameMessage(bitStream, alphaGameMessage, dropped, droppedID)) {
		// Debug trace of every game message sent to the alpha client (id, target object, payload bytes).
		if (mLogger) {
			const auto* d = alphaGameMessage.GetData();
			uint32_t len; uint64_t obj; uint32_t id;
			memcpy(&len, d + 8, 4); memcpy(&obj, d + 12, 8); memcpy(&id, d + 20, 4);
			mLogger->Log("dServer", "Sent GM %u to %llu (%u bytes)%s\n", id, obj, len, broadcast ? " [broadcast]" : "");
		}
		mPeer->Send(&alphaGameMessage, SYSTEM_PRIORITY, RELIABLE_ORDERED, 0, sysAddr, broadcast);
		return;
	}
	if (dropped) {
		static std::unordered_set<uint16_t> reported;
		if (reported.insert(droppedID).second && mLogger) {
			mLogger->Log("dServer", "Dropping game message %u: payload not converted to the alpha layout yet (logged once)\n", droppedID);
		}
		return;
	}

	mPeer->Send(bitStream, SYSTEM_PRIORITY, RELIABLE_ORDERED, 0, sysAddr, broadcast);
}

void dServer::SendToMaster(RakNet::BitStream* bitStream) {
	if (!mMasterConnectionActive) ConnectToMaster();
	mMasterPeer->Send(bitStream, SYSTEM_PRIORITY, RELIABLE_ORDERED, 0, mMasterSystemAddress, false);
}

void dServer::Disconnect(const SystemAddress& sysAddr, uint32_t disconNotifyID) {
	RakNet::BitStream bitStream;
	PacketUtils::WriteHeader(bitStream, SERVER, MSG_SERVER_DISCONNECT_NOTIFY);
	bitStream.Write(disconNotifyID);
	mPeer->Send(&bitStream, SYSTEM_PRIORITY, RELIABLE_ORDERED, 0, sysAddr, false);

	mPeer->CloseConnection(sysAddr, true);
}

bool dServer::IsConnected(const SystemAddress& sysAddr) {
	return mPeer->IsConnected(sysAddr);
}

bool dServer::Startup() {
	mSocketDescriptor = SocketDescriptor(uint16_t(mPort), 0);
	mPeer = RakNetworkFactory::GetRakPeerInterface();

	if (!mPeer) return false;
	if (!mPeer->Startup(mMaxConnections, 10, &mSocketDescriptor, 1)) return false;

	if (mIsInternal) {
		mPeer->SetIncomingPassword("3.25 DARKFLAME1", 15);
	}
	else {
		//mPeer->SetPerConnectionOutgoingBandwidthLimit(800000); //100Kb/s
		mPeer->SetIncomingPassword("3.25 ND1", 8);
	}

	mPeer->SetMaximumIncomingConnections(mMaxConnections);
	if (mUseEncryption) mPeer->InitializeSecurity(NULL, NULL, NULL, NULL);

	return true;
}

void dServer::Shutdown() {
	mPeer->Shutdown(1000);

	if (mNetIDManager) {
		delete mNetIDManager;
		mNetIDManager = nullptr;
	}

	if (mReplicaManager) {
		delete mReplicaManager;
		mReplicaManager = nullptr;
	}

	//RakNetworkFactory::DestroyRakPeerInterface(mPeer); //Not needed, we already called Shutdown ourselves.
	if (mServerType != ServerType::Master) {
		mMasterPeer->Shutdown(1000);
		//RakNetworkFactory::DestroyRakPeerInterface(mMasterPeer);
	}
}

void dServer::SetupForMasterConnection() {
	mMasterSocketDescriptor = SocketDescriptor(uint16_t(mPort + 1), 0);
	mMasterPeer = RakNetworkFactory::GetRakPeerInterface();
	mMasterPeer->Startup(1, 30, &mMasterSocketDescriptor, 1);
}

bool dServer::ConnectToMaster() {
	return mMasterPeer->Connect(mMasterIP.c_str(), mMasterPort, "3.25 DARKFLAME1", 15);
}

void dServer::UpdateReplica() {
	mReplicaManager->Update(mPeer);
}

int dServer::GetPing(const SystemAddress& sysAddr) const
{
	return mPeer->GetAveragePing(sysAddr);
}

int dServer::GetLatestPing(const SystemAddress& sysAddr) const
{
	return mPeer->GetLastPing(sysAddr);
}
