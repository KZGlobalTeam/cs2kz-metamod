#pragma once
#include "kz/debugdraw/debug_mesh.h"
#include "sdk/entity/cbaseentity.h"
#include "sdk/physicsgamesystem.h"

#include <cstring>
#include <optional>
#include <unordered_map>

// Draws triggers, player clips, map collision and breakables for the host of a listen server.
namespace KZ::debugdraw
{
	void OnPhysicsGameSystemFrameBoundary(void *pThis);
	void OnActivateServer();

	// Only for entities with a model. Null if the entity has no physics yet.
	const CPhysAggregateData *GetAggregateData(CBaseEntity *entity);
	matrix3x4_t GetEntityMatrix(CBaseEntity *entity);

	// Everything that decides which faces of an entity are drawn, where and how.
	struct EntityCollision
	{
		CEntityHandle handle;
		const CPhysAggregateData *aggregateData;
		RnCollisionAttr_t attributes;
		matrix3x4_t transform;
		// If not set, the faces have the colors of kz_showcollision.
		std::optional<Color> color;

		bool operator==(const EntityCollision &other) const
		{
			return handle == other.handle && aggregateData == other.aggregateData && !memcmp(&attributes, &other.attributes, sizeof(attributes))
				   && !memcmp(&transform, &other.transform, sizeof(transform)) && color == other.color;
		}
	};

	// By entity index.
	using EntityCollisions = std::unordered_map<i32, EntityCollision>;

	// collision.cpp
	void DrawPlayerClips(CPhysicsGameSystem *gs);
	void ResetPlayerClips();
	void DrawCollision(CPhysicsGameSystem *gs);
	void ResetCollision();
	// Fills in everything except the color. False if the entity can't be solid or does not use the shapes of its model.
	bool GetEntityCollision(CBaseEntity *entity, EntityCollision &collision);
	// Draws the faces that are solid to players. Only touches the meshes of entities that are different from the drawn ones.
	void DrawEntities(KZ::debugmesh::Group group, EntityCollisions &drawnEntities, EntityCollisions &&entities);

	// breakables.cpp
	void DrawBreakables();
	void ResetBreakables();
	bool IsDrawnAsBreakable(CBaseEntity *entity);

	// triggers.cpp
	void DrawTriggers();
	void ResetTriggers();
	void DrawTriggerInfo();
	void HideTriggerInfo();
} // namespace KZ::debugdraw
