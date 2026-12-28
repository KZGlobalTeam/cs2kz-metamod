#include "kz/kz.h"
#include "kz/debugdraw/debug_mesh.h"
#include "kz/debugdraw/kz_debugdraw.h"
#include "sdk/ccollisionproperty.h"
#include "sdk/physicsgamesystem.h"
#include "utils/logging.h"
#include "bspflags.h"

constexpr f32 STANDABLE_NORMAL = 0.7f;

// What the movement traces of a player interact with.
constexpr u64 PLAYER_INTERACTS_WITH = MASK_PLAYERSOLID | CONTENTS_PHYSICS_PROP;

// Contents that describe the surface of a shape. If a model shape has any of these, the game ignores the ones of its entity.
// The value is from vphysics2.
constexpr u64 SHAPE_CONTENTS_MASK = CONTENTS_SOLID | CONTENTS_SKY | CONTENTS_PLAYER_CLIP | CONTENTS_NPC_CLIP | CONTENTS_BLOCK_LOS
									| CONTENTS_BLOCK_LIGHT | CONTENTS_LADDER | CONTENTS_BLOCK_SOUND | CONTENTS_NODRAW | CONTENTS_WINDOW
									| CONTENTS_PASS_BULLETS | CONTENTS_WATER | CONTENTS_SLIME;
static_assert(SHAPE_CONTENTS_MASK == 0x1BDF9);

static_global bool clipsDrawn = false;
static_global bool collisionDrawn = false;
static_global KZ::debugdraw::EntityCollisions drawnEntities;

void KZ::debugdraw::ResetPlayerClips()
{
	KZ::debugmesh::Clear(KZ::debugmesh::Group::PlayerClips);
	clipsDrawn = false;
}

void KZ::debugdraw::ResetCollision()
{
	KZ::debugmesh::Clear(KZ::debugmesh::Group::Collision);
	KZ::debugmesh::Clear(KZ::debugmesh::Group::EntityCollision);
	collisionDrawn = false;
	drawnEntities.clear();
}

template<typename T>
static_function void OnClipCvarChanged(CConVar<T> *ref, CSplitScreenSlot nSlot, const T *pNewValue, const T *pOldValue)
{
	KZ::debugdraw::ResetPlayerClips();
}

template<typename T>
static_function void OnCollisionCvarChanged(CConVar<T> *ref, CSplitScreenSlot nSlot, const T *pNewValue, const T *pOldValue)
{
	KZ::debugdraw::ResetCollision();
}

CConVar<bool> kz_showplayerclips("kz_showplayerclips", FCVAR_NONE, "Draw player clips (listen server only)", false, OnClipCvarChanged<bool>);

CConVar<i32> kz_showcollision("kz_showcollision", FCVAR_NONE,
							  "Draw what players collide with (listen server only). 0 = off, 1 = map geometry, 2 = also player clips and entities", 0,
							  true, 0, true, 2, OnCollisionCvarChanged<i32>);

// clang-format off

CConVar<Color> kz_playerclip_color("kz_playerclip_color", FCVAR_NONE, "Color of player clips (rgba) drawn by kz_toggleplayerclips.", Color(0x80, 0, 0x80, 0xFF), OnClipCvarChanged<Color>);
CConVar<Color> kz_collision_standable_color("kz_collision_standable_color", FCVAR_NONE, "Color of standable surfaces (rgba) drawn by kz_showcollision.", Color(50, 100, 255, 0xFF), OnCollisionCvarChanged<Color>);
CConVar<Color> kz_collision_wall_color("kz_collision_wall_color", FCVAR_NONE, "Color of other surfaces (rgba) drawn by kz_showcollision.", Color(255, 50, 50, 0xFF), OnCollisionCvarChanged<Color>);

// clang-format on

// False if the map has no physics yet.
static_function bool ForEachWorldFace(CPhysicsGameSystem *gs, const KZ::debugmesh::ShapeFilter &filter, const KZ::debugmesh::FaceCallback &callback)
{
	bool found = false;
	matrix3x4_t transform;
	SetIdentityMatrix(transform);
	FOR_EACH_MAP(gs->m_PhysicsSpawnGroups, groupIndex)
	{
		CPhysicsGameSystem::PhysicsSpawnGroups_t &group = gs->m_PhysicsSpawnGroups[groupIndex];
		CPhysAggregateInstance *instance = group.m_pLevelAggregateInstance;
		if (!instance)
		{
			continue;
		}

		if (!instance->aggregateData)
		{
			KZ_LOG_DEBUG(LogChannel::Misc, "PhysicsSpawnGroup %i: No aggregate data found for instance %p\n", groupIndex, instance);
			continue;
		}
		found |= KZ::debugmesh::ForEachFace(instance->aggregateData, transform, filter, callback);
	}
	return found;
}

void KZ::debugdraw::DrawPlayerClips(CPhysicsGameSystem *gs)
{
	if (clipsDrawn)
	{
		return;
	}
	const Color color = kz_playerclip_color.Get();
	KZ::debugmesh::Builder builder;
	clipsDrawn = ForEachWorldFace(
		gs, [](const RnCollisionAttr_t &attr) { return attr.HasInteractsAsLayer(LAYER_INDEX_CONTENTS_PLAYER_CLIP); },
		[&](const std::vector<Vector> &points, const Vector &normal) { builder.AddFace(points, normal, color); });
	builder.Draw(KZ::debugmesh::Group::PlayerClips);
}

// Player movement passes through shapes in these collision groups. Copied from the game's table of which groups collide.
static_function bool IsGroupSolidToPlayer(u8 group)
{
	switch (group)
	{
		case COLLISION_GROUP_NONPHYSICAL:
		case COLLISION_GROUP_TRIGGER:
		case COLLISION_GROUP_DEBRIS:
		case COLLISION_GROUP_INTERACTIVE_DEBRIS:
		case COLLISION_GROUP_IN_VEHICLE:
		case COLLISION_GROUP_WEAPON:
		case COLLISION_GROUP_DOOR_BLOCKER:
		case COLLISION_GROUP_PASSABLE_DOOR:
		case COLLISION_GROUP_DISSOLVING:
		case COLLISION_GROUP_PUSHAWAY:
			return false;
	}
	return true;
}

// Combines the attributes of an entity and of a shape in its model, then filters the result, both like vphysics2 does.
// Shapes of the map have no entity, they use their own attributes for both.
static_function bool IsSolidToPlayer(const RnCollisionAttr_t &entity, const RnCollisionAttr_t &shape)
{
	u16 detailLayers = shape.m_nDetailLayerMaskType == 1 ? shape.m_nDetailLayerMask : ~shape.m_nDetailLayerMask;
	if (!entity.IsSolidContactEnabled() || !entity.IsTraceAndQueryEnabled() || entity.HasInteractsExcludeLayer(LAYER_INDEX_CONTENTS_PLAYER)
		|| !(detailLayers & 1))
	{
		return false;
	}

	// The groups `never`, `trigger` and `conditionally solid` are restrictions of the shape that its entity can't undo.
	// With any other group on the shape, the group of the entity counts.
	bool shapeOverridesGroup = shape.m_nCollisionGroup != COLLISION_GROUP_ALWAYS && shape.m_nCollisionGroup < COLLISION_GROUP_FIRST_USER;
	u8 group = shapeOverridesGroup ? shape.m_nCollisionGroup : entity.m_nCollisionGroup;
	u64 contents = entity.m_nInteractsAs;
	if (shapeOverridesGroup || (shape.m_nInteractsAs & SHAPE_CONTENTS_MASK))
	{
		// The shape describes its own surface, so an NPC clip in a solid entity does not become solid to players.
		contents &= ~SHAPE_CONTENTS_MASK;
	}
	else if (!contents && group == COLLISION_GROUP_DEFAULT)
	{
		// If nothing says what this is, the game treats it as solid.
		contents = CONTENTS_SOLID;
	}
	contents |= shape.m_nInteractsAs;

	if (group == COLLISION_GROUP_ALWAYS)
	{
		return true;
	}
	return IsGroupSolidToPlayer(group) && ((contents & PLAYER_INTERACTS_WITH) || entity.HasInteractsWithLayer(LAYER_INDEX_CONTENTS_PLAYER));
}

static_function Color GetCollisionColor(const Vector &normal)
{
	return normal.z >= STANDABLE_NORMAL ? kz_collision_standable_color.Get() : kz_collision_wall_color.Get();
}

static_function void DrawWorldCollision(CPhysicsGameSystem *gs)
{
	if (collisionDrawn)
	{
		return;
	}
	bool showClips = kz_showcollision.Get() >= 2;
	KZ::debugmesh::Builder builder;
	collisionDrawn = ForEachWorldFace(
		gs, [showClips](const RnCollisionAttr_t &attr)
		{ return (showClips || !attr.HasInteractsAsLayer(LAYER_INDEX_CONTENTS_PLAYER_CLIP)) && IsSolidToPlayer(attr, attr); },
		[&](const std::vector<Vector> &points, const Vector &normal) { builder.AddFace(points, normal, GetCollisionColor(normal)); });
	builder.Draw(KZ::debugmesh::Group::Collision);
}

bool KZ::debugdraw::GetEntityCollision(CBaseEntity *entity, KZ::debugdraw::EntityCollision &collision)
{
	CCollisionProperty *property = entity->m_pCollision();
	// Entity 0 is the map itself.
	if (!property || entity->entindex() == 0 || !IsSolid(property->m_nSolidType(), property->m_usSolidFlags()))
	{
		return false;
	}
	// Brushes with the `solid BSP` option use the shapes of their model too.
	if (property->m_nSolidType() != SOLID_VPHYSICS && property->m_nSolidType() != SOLID_BSP)
	{
		return false;
	}
	collision.aggregateData = KZ::debugdraw::GetAggregateData(entity);
	if (!collision.aggregateData)
	{
		return false;
	}
	collision.handle = entity->GetRefEHandle();
	collision.attributes = property->m_collisionAttribute().GetAttributes();
	collision.transform = KZ::debugdraw::GetEntityMatrix(entity);
	return true;
}

void KZ::debugdraw::DrawEntities(KZ::debugmesh::Group group, KZ::debugdraw::EntityCollisions &drawnEntities,
								 KZ::debugdraw::EntityCollisions &&entities)
{
	for (const auto &[index, collision] : drawnEntities)
	{
		auto it = entities.find(index);
		if (it == entities.end() || !(it->second == collision))
		{
			KZ::debugmesh::Clear(group, index);
		}
	}
	for (const auto &[index, collision] : entities)
	{
		auto it = drawnEntities.find(index);
		if (it != drawnEntities.end() && it->second == collision)
		{
			continue;
		}
		KZ::debugmesh::Builder builder;
		const KZ::debugdraw::EntityCollision &entity = collision;
		KZ::debugmesh::ForEachFace(
			entity.aggregateData, entity.transform, [&](const RnCollisionAttr_t &shape) { return IsSolidToPlayer(entity.attributes, shape); },
			[&](const std::vector<Vector> &points, const Vector &normal)
			{ builder.AddFace(points, normal, entity.color ? *entity.color : GetCollisionColor(normal)); });
		builder.Draw(group, index);
	}
	drawnEntities = std::move(entities);
}

// Entities can move, disappear or stop being solid, so this looks for changes every time.
static_function void DrawEntityCollision()
{
	if (!GameEntitySystem() || !KZ::debugmesh::IsAvailable())
	{
		return;
	}
	KZ::debugdraw::EntityCollisions entities;
	EntityInstanceIter_t iter;
	for (CEntityInstance *pEnt = iter.First(); pEnt; pEnt = iter.Next())
	{
		CBaseEntity *entity = static_cast<CBaseEntity *>(pEnt);
		KZ::debugdraw::EntityCollision collision;
		if (!KZ::debugdraw::IsDrawnAsBreakable(entity) && KZ::debugdraw::GetEntityCollision(entity, collision))
		{
			entities[entity->entindex()] = collision;
		}
	}
	KZ::debugdraw::DrawEntities(KZ::debugmesh::Group::EntityCollision, drawnEntities, std::move(entities));
}

void KZ::debugdraw::DrawCollision(CPhysicsGameSystem *gs)
{
	DrawWorldCollision(gs);
	if (kz_showcollision.Get() >= 2)
	{
		DrawEntityCollision();
	}
}
