#include "kz/kz.h"
#include "kz/debugdraw/debug_mesh.h"
#include "kz/debugdraw/kz_debugdraw.h"
#include "sdk/cskeletoninstance.h"
#include "sdk/physicsgamesystem.h"

extern CConVar<i32> kz_showtriggers;
extern CConVar<bool> kz_showplayerclips;
extern CConVar<i32> kz_showcollision;
extern CConVar<bool> kz_showbreakables;

const CPhysAggregateData *KZ::debugdraw::GetAggregateData(CBaseEntity *entity)
{
	CSkeletonInstance *skeleton = static_cast<CSkeletonInstance *>(entity->m_CBodyComponent()->m_pSceneNode());
	CPhysAggregateInstance *instance = skeleton ? (CPhysAggregateInstance *)skeleton->m_modelState().m_pVPhysicsAggregate() : nullptr;
	return instance ? instance->aggregateData : nullptr;
}

matrix3x4_t KZ::debugdraw::GetEntityMatrix(CBaseEntity *entity)
{
	CGameSceneNode *node = entity->m_CBodyComponent()->m_pSceneNode();
	matrix3x4_t matrix;
	AngleMatrix(node->m_angAbsRotation(), matrix);
	MatrixScaleBy(node->m_flAbsScale(), matrix);
	PositionMatrix(node->m_vecAbsOrigin(), matrix);
	return matrix;
}

void KZ::debugdraw::OnPhysicsGameSystemFrameBoundary(void *pThis)
{
	// On disconnect this still runs after the server is gone, OnLevelShutdown only comes later.
	if (!g_pKZUtils->GetGlobals())
	{
		return;
	}
	static_persist CPhysicsGameSystem *physicsGameSystem = nullptr;
	// Mark everything as not drawn because the map probably reloaded.
	if (pThis != physicsGameSystem)
	{
		physicsGameSystem = (CPhysicsGameSystem *)pThis;
		KZ::debugdraw::ResetTriggers();
		KZ::debugdraw::HideTriggerInfo();
		KZ::debugdraw::ResetPlayerClips();
		KZ::debugdraw::ResetCollision();
		KZ::debugdraw::ResetBreakables();
	}
	if (kz_showtriggers.Get())
	{
		KZ::debugdraw::DrawTriggers();
	}
	KZ::debugdraw::DrawTriggerInfo();
	if (kz_showplayerclips.Get())
	{
		KZ::debugdraw::DrawPlayerClips(physicsGameSystem);
	}
	// Before the collision, which leaves out the breakables that are drawn here.
	if (kz_showbreakables.Get())
	{
		KZ::debugdraw::DrawBreakables();
	}
	if (kz_showcollision.Get())
	{
		KZ::debugdraw::DrawCollision(physicsGameSystem);
	}
	KZ::debugmesh::OnFrameBoundary();
}

void KZ::debugdraw::OnActivateServer()
{
	kz_showplayerclips.Set(false);
	kz_showtriggers.Set(0);
	kz_showcollision.Set(0);
	kz_showbreakables.Set(false);
	KZ::debugdraw::HideTriggerInfo();
}
