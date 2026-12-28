#include "kz/kz.h"
#include "kz/debugdraw/debug_mesh.h"
#include "kz/debugdraw/kz_debugdraw.h"
#include "sdk/entity/cbreakable.h"
#include "entity2/entityclass.h"

// An entity output that breaks its target.
struct BreakOutput
{
	CEntityInstance *owner;
	const EntityIOConnection_t *connection;
};

static_global KZ::debugdraw::EntityCollisions drawnBreakables;

void KZ::debugdraw::ResetBreakables()
{
	KZ::debugmesh::Clear(KZ::debugmesh::Group::Breakables);
	drawnBreakables.clear();
}

static_function void OnShowBreakablesChanged(CConVar<bool> *ref, CSplitScreenSlot nSlot, const bool *pNewValue, const bool *pOldValue)
{
	KZ::debugdraw::ResetBreakables();
}

CConVar<bool> kz_showbreakables("kz_showbreakables", FCVAR_NONE, "Draw breakable entities that players collide with (listen server only)", false,
								OnShowBreakablesChanged);

// clang-format off

CConVar<Color> kz_breakable_damage_color("kz_breakable_damage_color", FCVAR_NONE, "Color of entities (rgba) that only damage can break, drawn by kz_showbreakables.", Color(255, 140, 0, 0xFF));
CConVar<Color> kz_breakable_trigger_color("kz_breakable_trigger_color", FCVAR_NONE, "Color of entities (rgba) that only triggers or other map logic can break, drawn by kz_showbreakables.", Color(0, 255, 255, 0xFF));
CConVar<Color> kz_breakable_both_color("kz_breakable_both_color", FCVAR_NONE, "Color of entities (rgba) that both damage and map logic can break, drawn by kz_showbreakables.", Color(0, 255, 0, 0xFF));

// clang-format on

static_function void FindBreakOutputs(CEntityInstance *entity, std::vector<BreakOutput> &breakOutputs)
{
	// The offset of an output that the entity does not store.
	constexpr u32 noOutputOffset = 0x7FFFFFFF;

	// Each class only lists the outputs that it adds to its base class.
	CEntityClass *entityClass = entity->m_pEntity->m_pClass;
	while (entityClass)
	{
		FOR_EACH_VEC(entityClass->m_classOutputInfos, i)
		{
			const EntOutput_t *desc = entityClass->m_classOutputInfos[i].m_pOutput;
			if (desc->m_nOutputOffset == noOutputOffset)
			{
				continue;
			}
			void *outputOwner = desc->m_pfnGetOutputOwner ? desc->m_pfnGetOutputOwner(entity) : entity;
			if (!outputOwner)
			{
				continue;
			}
			const CEntityIOOutput *output = reinterpret_cast<const CEntityIOOutput *>((u8 *)outputOwner + desc->m_nOutputOffset);
			for (const EntityIOConnection_t *connection = output->m_pConnections; connection; connection = connection->m_pNext)
			{
				if (KZ_STREQI(connection->m_targetInput.String(), "Break"))
				{
					breakOutputs.push_back({entity, connection});
				}
			}
		}
		entityClass = entityClass->m_pBaseClassInfo ? entityClass->m_pBaseClassInfo->m_pClass : nullptr;
	}
}

static_function bool IsTargetOf(const BreakOutput &breakOutput, CBaseEntity *entity)
{
	const EntityIOConnection_t *connection = breakOutput.connection;
	if (connection->m_nTargetType == ENTITY_IO_TARGET_EHANDLE)
	{
		return connection->m_hTarget == entity->GetRefEHandle();
	}
	const char *target = connection->m_targetDesc.String();
	if (KZ_STREQI(target, "!self"))
	{
		return breakOutput.owner == entity;
	}
	// The other special names, like !activator, are only known once the output fires.
	if (!target[0] || target[0] == '!')
	{
		return false;
	}
	return entity->m_pEntity->NameMatches(target)
		   || (connection->m_nTargetType == ENTITY_IO_TARGET_ENTITYNAME_OR_CLASSNAME && entity->m_pEntity->ClassMatches(target));
}

// False if nothing can break the entity.
static_function bool GetBreakableColor(CBaseEntity *entity, const std::vector<BreakOutput> &breakOutputs, Color &color)
{
	CBreakable *breakable = dynamic_cast<CBreakable *>(entity);
	if (breakable ? breakable->m_Material() == matUnbreakableGlass : !dynamic_cast<CBreakableProp *>(entity))
	{
		return false;
	}

	// Props that can't break still take damage, but don't lose health from it.
	bool byDamage = entity->m_bTakesDamage() && !(entity->m_nTakeDamageFlags() & DFLAG_SUPPRESS_HEALTH_CHANGES);
	bool byOutput = false;
	for (const BreakOutput &breakOutput : breakOutputs)
	{
		if (IsTargetOf(breakOutput, entity))
		{
			byOutput = true;
			break;
		}
	}

	if (byDamage && byOutput)
	{
		color = kz_breakable_both_color.Get();
	}
	else if (byDamage)
	{
		color = kz_breakable_damage_color.Get();
	}
	else if (byOutput)
	{
		color = kz_breakable_trigger_color.Get();
	}
	return byDamage || byOutput;
}

bool KZ::debugdraw::IsDrawnAsBreakable(CBaseEntity *entity)
{
	return drawnBreakables.find(entity->entindex()) != drawnBreakables.end();
}

// The map can change at any time what is breakable and by what, so this looks for changes every time.
void KZ::debugdraw::DrawBreakables()
{
	if (!GameEntitySystem() || !KZ::debugmesh::IsAvailable())
	{
		return;
	}
	std::vector<BreakOutput> breakOutputs;
	EntityInstanceIter_t outputIter;
	for (CEntityInstance *pEnt = outputIter.First(); pEnt; pEnt = outputIter.Next())
	{
		FindBreakOutputs(pEnt, breakOutputs);
	}

	KZ::debugdraw::EntityCollisions breakables;
	EntityInstanceIter_t iter;
	for (CEntityInstance *pEnt = iter.First(); pEnt; pEnt = iter.Next())
	{
		CBaseEntity *entity = static_cast<CBaseEntity *>(pEnt);
		Color color;
		KZ::debugdraw::EntityCollision collision;
		if (GetBreakableColor(entity, breakOutputs, color) && KZ::debugdraw::GetEntityCollision(entity, collision))
		{
			collision.color = color;
			breakables[entity->entindex()] = collision;
		}
	}
	KZ::debugdraw::DrawEntities(KZ::debugmesh::Group::Breakables, drawnBreakables, std::move(breakables));
}
