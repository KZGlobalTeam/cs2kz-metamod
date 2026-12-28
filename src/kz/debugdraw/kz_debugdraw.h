#pragma once
#include "sdk/entity/cbaseentity.h"
#include "sdk/physicsgamesystem.h"

// Draws triggers, player clips and map collision for the host of a listen server.
namespace KZ::debugdraw
{
	void OnPhysicsGameSystemFrameBoundary(void *pThis);
	void OnActivateServer();

	// Only for entities with a model. Null if the entity has no physics yet.
	const CPhysAggregateData *GetAggregateData(CBaseEntity *entity);
	matrix3x4_t GetEntityMatrix(CBaseEntity *entity);

	// collision.cpp
	void DrawPlayerClips(CPhysicsGameSystem *gs);
	void ResetPlayerClips();
	void DrawCollision(CPhysicsGameSystem *gs);
	void ResetCollision();

	// triggers.cpp
	void DrawTriggers();
	void ResetTriggers();
	void DrawTriggerInfo();
	void HideTriggerInfo();
} // namespace KZ::debugdraw
