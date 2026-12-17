#include "player.h"
#include "utils/utils.h"
#include "engine2/inetworkgameserver.h"
#include "engine2/inetworkserverservice.h"

Player *PlayerManager::ToPlayer(CPlayerPawnComponent *component)
{
	return this->ToPlayer(component->pawn);
}

Player *PlayerManager::ToPlayer(CBasePlayerController *controller)
{
	if (!controller)
	{
		return nullptr;
	}
	// The controller of player slot N is the entity at index N + 1.
	return this->ToPlayer(CPlayerSlot(controller->m_pEntity->m_EHandle.GetEntryIndex() - 1));
}

Player *PlayerManager::ToPlayer(CBasePlayerPawn *pawn)
{
	if (!pawn)
	{
		return nullptr;
	}
	CBasePlayerController *controller = utils::GetController(pawn);
	if (!controller)
	{
		return nullptr;
	}
	return this->ToPlayer(controller);
}

Player *PlayerManager::ToPlayer(CPlayerSlot slot)
{
	if (slot.Get() < 0 || slot.Get() >= MAX_PLAYERS)
	{
		return nullptr;
	}
	return this->players[slot.Get()];
}

Player *PlayerManager::ToPlayer(CEntityIndex entIndex)
{
	if (!GameEntitySystem())
	{
		return nullptr;
	}
	CBaseEntity *ent = static_cast<CBaseEntity *>(GameEntitySystem()->GetEntityInstance(entIndex));
	if (!ent)
	{
		return nullptr;
	}
	if (ent->IsPawn())
	{
		return this->ToPlayer(static_cast<CBasePlayerPawn *>(ent));
	}
	if (ent->IsController())
	{
		return this->ToPlayer(static_cast<CBasePlayerController *>(ent));
	}
	return nullptr;
}

Player *PlayerManager::ToPlayer(CPlayerUserId userID)
{
	// Untested so be careful!
	for (i32 i = 0; i < MAX_PLAYERS; i++)
	{
		if (interfaces::pEngine->GetPlayerUserId(i) == userID.Get())
		{
			return this->players[i];
		}
	}
	return nullptr;
}

Player *PlayerManager::SteamIdToPlayer(u64 steamID, bool validated)
{
	for (Player *player : this->players)
	{
		if (player->GetSteamId64(validated) == steamID)
		{
			return player;
		}
	}

	return nullptr;
}

Player *PlayerManager::SessionToPlayer(u32 sessionID)
{
	if (sessionID == 0)
	{
		return nullptr;
	}
	for (Player *player : this->players)
	{
		if (player->sessionID == sessionID)
		{
			return player;
		}
	}
	return nullptr;
}

void PlayerManager::OnConnectClient(const char *pszName, ns_address *pAddr, uint32 steam_handle, C2S_CONNECT_Message *pConnectMsg,
									const char *pszChallenge, const byte *pAuthTicket, int nAuthTicketLength, bool bIsLowViolence)
{
}

void PlayerManager::OnClientConnect(CPlayerSlot slot, const char *pszName, uint64 xuid, const char *pszNetworkID, bool unk1,
									CBufferString *pRejectReason)
{
	Player *player = this->ToPlayer(slot);
	// A player reconnecting into their held slot is still on the same session.
	if (player->sessionID == 0)
	{
		player->sessionID = this->nextSessionID++;
	}
	player->OnPlayerConnect(xuid);
	player->SetOriginalName(pszName);

	// The controller does not exist yet.
	// Even a client the engine already authenticated has to wait in the queue.
	if (!player->IsFakeClient())
	{
		this->AddToAuthQueue(slot);
	}
}

void PlayerManager::OnConnectClientPost(const char *pszName, ns_address *pAddr, uint32 steam_handle, C2S_CONNECT_Message *pConnectMsg,
										const char *pszChallenge, const byte *pAuthTicket, int nAuthTicketLength, bool bIsLowViolence)
{
}

void PlayerManager::OnClientConnected(CPlayerSlot slot, const char *pszName, uint64 xuid, const char *pszNetworkID, const char *pszAddress,
									  bool bFakePlayer)
{
}

void PlayerManager::OnClientFullyConnect(CPlayerSlot slot)
{
	this->ToPlayer(slot)->OnPlayerFullyConnect();
}

void PlayerManager::OnClientPutInServer(CPlayerSlot slot, char const *pszName, int type, uint64 xuid) {}

void PlayerManager::OnClientActive(CPlayerSlot slot, bool bLoadGame, const char *pszName, uint64 xuid)
{
	// Bots never go through ClientConnect.
	if (this->ToPlayer(slot)->sessionID == 0)
	{
		this->ToPlayer(slot)->sessionID = this->nextSessionID++;
	}
	this->ToPlayer(slot)->SetUnauthenticatedSteamID(xuid);
	this->ToPlayer(slot)->OnPlayerActive();
}

void PlayerManager::OnClientDisconnect(CPlayerSlot slot, ENetworkDisconnectionReason reason, const char *pszName, uint64 xuid,
									   const char *pszNetworkID)
{
	// Remove from auth queue if present
	this->RemoveFromAuthQueue(slot);
	this->ToPlayer(slot)->Reset();
}

void PlayerManager::OnClientVoice(CPlayerSlot slot) {}

void PlayerManager::OnClientSettingsChanged(CPlayerSlot slot) {}

void PlayerManager::Cleanup()
{
	if (callbackRegistered)
	{
		m_CallbackValidateAuthTicketResponse.Unregister();
	}
}

void PlayerManager::OnLateLoad()
{
	if (!g_pNetworkServerService)
	{
		KZ_LOG_WARN(LogChannel::Player,
					"Warning: Plugin lateloaded but g_pNetworkServerService is not available. Auth callbacks will not be registered.\n");
		return;
	}
	if (g_pNetworkServerService->IsActiveInGame())
	{
		this->RegisterSteamAPICallback();
	}
	for (auto player : players)
	{
		if (player && player->IsConnected() && player->sessionID == 0)
		{
			player->sessionID = this->nextSessionID++;
		}
		if (player && player->IsEngineAuthenticated())
		{
			this->AuthorizeClient(player->GetPlayerSlot());
		}
	}
}

void PlayerManager::OnSteamAPIActivated()
{
	this->RegisterSteamAPICallback();
}

void PlayerManager::OnValidateAuthTicket(ValidateAuthTicketResponse_t *pResponse)
{
	if (pResponse->m_eAuthSessionResponse != k_EAuthSessionResponseOK)
	{
		return;
	}
	uint64 iSteamId = pResponse->m_SteamID.ConvertToUint64();

	for (Player *player : players)
	{
		if (player->IsConnected() && player->GetClient()->GetClientSteamID() == pResponse->m_SteamID)
		{
			this->AuthorizeClient(player->GetPlayerSlot());
			return;
		}
	}
}

void PlayerManager::AddToAuthQueue(CPlayerSlot slot)
{
	Player *player = ToPlayer(slot);
	if (!player)
	{
		return;
	}

	// Don't queue fake clients or already queued/authorized players
	if (player->IsFakeClient() || player->authPending || player->authAuthorized)
	{
		return;
	}

	player->authPending = true;
	this->authQueue.push_back(slot);
}

void PlayerManager::RemoveFromAuthQueue(CPlayerSlot slot)
{
	auto it = std::find(this->authQueue.begin(), this->authQueue.end(), slot);
	if (it != this->authQueue.end())
	{
		this->authQueue.erase(it);
	}
}

void PlayerManager::AuthorizeClient(CPlayerSlot slot)
{
	Player *player = ToPlayer(slot);
	if (!player)
	{
		return;
	}

	if (player->authAuthorized)
	{
		return;
	}

	if (!player->IsConnected())
	{
		this->RemoveFromAuthQueue(slot);
		return;
	}

	// A connected client has no controller until the game handles ClientConnect and OnAuthorized needs one.
	if (!player->GetController())
	{
		this->AddToAuthQueue(slot);
		return;
	}

	// Mark as authorized and clear pending flag
	player->authorizedSteamID = player->GetClient()->GetClientSteamID();
	player->authAuthorized = true;
	player->authPending = false;
	this->RemoveFromAuthQueue(slot);

	// Call the authorization hook - this invokes Player::OnAuthorized and subclass overrides
	KZ_LOG_INFO(LogChannel::General, "Player %s (slot %d) authenticated with SteamID %llu\n", player->GetName(), slot.Get(), player->GetSteamId64());
	player->OnAuthorized();
}

void PlayerManager::PerformAuthChecks()
{
	// Iterate over a copy since RemoveFromAuthQueue mutates authQueue during the loop.
	std::vector<CPlayerSlot> queuedSlots = this->authQueue;
	for (CPlayerSlot slot : queuedSlots)
	{
		Player *player = ToPlayer(slot);
		if (!player)
		{
			continue;
		}

		// Mark for removal from queue if disconnected
		if (!player->IsConnected())
		{
			this->RemoveFromAuthQueue(slot);
			continue;
		}

		// Check if engine has validated this player's auth identity
		if (player->IsEngineAuthenticated())
		{
			this->AuthorizeClient(slot);
		}
	}
}
