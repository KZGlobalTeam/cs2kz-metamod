#pragma once

#include "cbasemodelentity.h"

enum Materials : uint32
{
	matGlass = 0,
	matWood = 1,
	matMetal = 2,
	matFlesh = 3,
	matCinderBlock = 4,
	matCeilingTile = 5,
	matComputer = 6,
	matUnbreakableGlass = 7, // Ignores damage and the Break input, even though m_bTakesDamage can be true.
	matRocks = 8,
	matWeb = 9,
	matNone = 10,
};

class CBreakable : public CBaseModelEntity
{
public:
	DECLARE_SCHEMA_CLASS_ENTITY(CBreakable)

	SCHEMA_FIELD(Materials, m_Material)
};

class CBreakableProp : public CBaseModelEntity
{
public:
	DECLARE_SCHEMA_CLASS_ENTITY(CBreakableProp)
};
