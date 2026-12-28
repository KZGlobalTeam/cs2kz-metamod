#include "cs2kz.h"
#include "kz/kz.h"
#include "kz/debugdraw/debug_mesh.h"
#include "kz/debugdraw/kz_debugdraw.h"
#include "kz/language/kz_language.h"
#include "kz/mappingapi/kz_mappingapi.h"
#include "sdk/entity/cbasetrigger.h"
#include "sdk/navphysicsinterface.h"
#include "sdk/physicsgamesystem.h"
#include "sdk/tracefilter.h"
#include "utils/logging.h"
#include "utils/utils.h"

#include <algorithm>
#include <cstring>

// A trigger that kz_triggerinfo shows until it is toggled off.
struct ShownTrigger
{
	CEntityHandle handle;
	bool meshDrawn = false;
	// Of the drawn mesh.
	matrix3x4_t transform;
};

static_global bool triggersDrawn = false;
static_global std::vector<ShownTrigger> shownTriggers;

void KZ::debugdraw::ResetTriggers()
{
	// The convars call this before the interfaces are ready.
	if (g_KZPlugin.loading)
	{
		return;
	}
	g_pKZUtils->ClearOverlays();
	KZ::debugmesh::Clear(KZ::debugmesh::Group::Triggers);
	KZ::debugmesh::Clear(KZ::debugmesh::Group::TriggerInfo);
	triggersDrawn = false;
	for (ShownTrigger &shown : shownTriggers)
	{
		shown.meshDrawn = false;
	}
}

void KZ::debugdraw::HideTriggerInfo()
{
	KZ::debugmesh::Clear(KZ::debugmesh::Group::TriggerInfo);
	shownTriggers.clear();
}

template<typename T>
static_function void OnTriggerCvarChanged(CConVar<T> *ref, CSplitScreenSlot nSlot, const T *pNewValue, const T *pOldValue)
{
	KZ::debugdraw::ResetTriggers();
}

CConVar<i32> kz_showtriggers("kz_showtriggers", FCVAR_NONE,
							 "Draw triggers (listen server only). 0 = off, 1 = on, 2 = also show trigger info and teleport destinations", 0, true, 0,
							 true, 2, OnTriggerCvarChanged<i32>);

CConVar<bool> kz_triggerinfo_all("kz_triggerinfo_all", FCVAR_NONE,
								 "kz_triggerinfo shows every trigger within 512 units where you aim instead of only the nearest one", true);

// clang-format off

CConVar<Color> kz_trigger_teleport_color("kz_trigger_teleport_color", FCVAR_NONE, "Color of trigger_teleport (rgba) drawn by kz_showtriggers.", Color(255, 0, 255, 0x80), OnTriggerCvarChanged<Color>);
CConVar<Color> kz_trigger_multiple_colors[KZTRIGGER_COUNT] = 
{
	{"kz_trigger_multiple_color", FCVAR_NONE, "Color of trigger_multiple (rgba) drawn by kz_showtriggers.", Color(255, 199, 105, 0x80), OnTriggerCvarChanged<Color>},
	{"kz_trigger_mappingapi_modifiers_color", FCVAR_NONE, "Color of Mapping API's Modifiers trigger (rgba) drawn by kz_showtriggers.", Color(255, 255, 128, 0x80), OnTriggerCvarChanged<Color>},
	{"kz_trigger_mappingapi_reset_checkpoints_color", FCVAR_NONE, "Color of Mapping API's Reset Checkpoints trigger (rgba) drawn by kz_showtriggers.", Color(255, 140, 204, 0x80), OnTriggerCvarChanged<Color>},
	{"kz_trigger_mappingapi_single_bhop_reset_color", FCVAR_NONE, "Color of Mapping API's Single bhop reset trigger (rgba) drawn by kz_showtriggers.", Color(140, 255, 212, 0x80), OnTriggerCvarChanged<Color>},
	{"kz_trigger_mappingapi_anti_bhop_color", FCVAR_NONE, "Color of Mapping API's Anti Bhop trigger (rgba) drawn by kz_showtriggers.", Color(255, 64, 64, 0x80), OnTriggerCvarChanged<Color>},
	{"kz_trigger_mappingapi_start_zone_color", FCVAR_NONE, "Color of Mapping API's Start Zone trigger (rgba) drawn by kz_showtriggers.", Color(0, 255, 0, 0x80), OnTriggerCvarChanged<Color>},
	{"kz_trigger_mappingapi_end_zone_color", FCVAR_NONE, "Color of Mapping API's End Zone trigger (rgba) drawn by kz_showtriggers.", Color(255, 0, 0, 0x80), OnTriggerCvarChanged<Color>},
	{"kz_trigger_mappingapi_split_zone_color", FCVAR_NONE, "Color of Mapping API's Split Zone trigger (rgba) drawn by kz_showtriggers.", Color(0, 255, 228, 0x80), OnTriggerCvarChanged<Color>},
	{"kz_trigger_mappingapi_checkpoint_zone_color", FCVAR_NONE, "Color of Mapping API's Checkpoint Zone trigger (rgba) drawn by kz_showtriggers.", Color(219, 255, 0, 0x80), OnTriggerCvarChanged<Color>},
	{"kz_trigger_mappingapi_stage_zone_color", FCVAR_NONE, "Color of Mapping API's Stage Zone trigger (rgba) drawn by kz_showtriggers.", Color(255, 157, 0, 0x80), OnTriggerCvarChanged<Color>},
	{"kz_trigger_mappingapi_general_teleport_color", FCVAR_NONE, "Color of Mapping API's General Teleport trigger (rgba) drawn by kz_showtriggers.", Color(230, 117, 255, 0x80), OnTriggerCvarChanged<Color>},
	{"kz_trigger_mappingapi_multi_bhop_color", FCVAR_NONE, "Color of Mapping API's Multi Bhop trigger (rgba) drawn by kz_showtriggers.", Color(79, 31, 255, 0x80), OnTriggerCvarChanged<Color>},
	{"kz_trigger_mappingapi_single_bhop_color", FCVAR_NONE, "Color of Mapping API's Single Bhop trigger (rgba) drawn by kz_showtriggers.", Color(31, 107, 255, 0x80), OnTriggerCvarChanged<Color>},
	{"kz_trigger_mappingapi_sequential_bhop_color", FCVAR_NONE, "Color of Mapping API's Sequential Bhop trigger (rgba) drawn by kz_showtriggers.", Color(196, 84, 214, 0x80), OnTriggerCvarChanged<Color>},
	{"kz_trigger_mappingapi_push_color", FCVAR_NONE, "Color of Mapping API's Push trigger (rgba) drawn by kz_showtriggers.", Color(155, 255, 0, 0x80), OnTriggerCvarChanged<Color>},
	{"kz_trigger_mappingapi_save_zone_color", FCVAR_NONE, "Color of Mapping API's Save Zone trigger (rgba) drawn by kz_showtriggers.", Color(160, 110, 60, 0x80), OnTriggerCvarChanged<Color>},
};

// clang-format on

static_function void AddTextOverlay(const Vector &pos, i32 line, const char *text, Color color, f64 duration)
{
	void *debugoverlay = interfaces::pServer->GetDebugOverlays();
	if (debugoverlay)
	{
		static_persist const int offset = g_pGameConfig->GetOffset("DebugText");
		// 0 max distance means no limit, negative duration lasts until cleared.
		CALL_VIRTUAL(void, offset, debugoverlay, &pos, line, text, 0.0f, color.GetRawColor(), duration, 0.0f);
	}
}

static_function void AddLineOverlay(const Vector &start, const Vector &end, Color color, f64 duration)
{
	void *debugoverlay = interfaces::pServer->GetDebugOverlays();
	if (debugoverlay)
	{
		static_persist const int offset = g_pGameConfig->GetOffset("DebugLine");
		CALL_VIRTUAL(void, offset, debugoverlay, &start, &end, (u8)color.r(), (u8)color.g(), (u8)color.b(), (u8)color.a(), true, duration, 1.0f);
	}
}

static_function CTransform GetEntityTransform(CBaseEntity *entity)
{
	CTransform transform;
	transform.SetToIdentity();
	transform.m_vPosition = entity->m_CBodyComponent()->m_pSceneNode()->m_vecAbsOrigin();
	transform.m_orientation = Quaternion(entity->m_CBodyComponent()->m_pSceneNode()->m_angAbsRotation());
	return transform;
}

static_function Vector GetTriggerCenter(CBaseTrigger *trigger)
{
	return utils::TransformPoint(GetEntityTransform(trigger), (trigger->m_pCollision()->m_vecMins() + trigger->m_pCollision()->m_vecMaxs()) / 2);
}

static_function Color GetTriggerColor(CBaseTrigger *trigger, const KzTrigger *kzTrigger)
{
	if (KZ_STREQI(trigger->GetClassname(), "trigger_teleport"))
	{
		return kz_trigger_teleport_color.Get();
	}
	return kz_trigger_multiple_colors[kzTrigger ? kzTrigger->type : KZTRIGGER_DISABLED].Get();
}

static_function const char *GetTriggerDestinationName(CBaseTrigger *trigger, const KzTrigger *kzTrigger)
{
	if (kzTrigger && (KZ::mapapi::IsTeleportTrigger(kzTrigger->type) || KZ::mapapi::IsBhopTrigger(kzTrigger->type)))
	{
		return kzTrigger->teleport.destination;
	}
	if (kzTrigger && kzTrigger->type == KZTRIGGER_SAVE_ZONE)
	{
		return kzTrigger->save.destination;
	}
	if (KZ_STREQI(trigger->GetClassname(), "trigger_teleport"))
	{
		return trigger->m_target().String();
	}
	return nullptr;
}

static_function CBaseEntity *FindEntityByName(const char *name)
{
	if (!name || !name[0])
	{
		return nullptr;
	}
	CEntityHandle handle = GameEntitySystem()->FindFirstEntityHandleByName(name);
	return handle.IsValid() ? dynamic_cast<CBaseEntity *>(GameEntitySystem()->GetEntityInstance(handle)) : nullptr;
}

static_function std::vector<std::string> GetTriggerInfoLines(CBaseTrigger *trigger, const KzTrigger *kzTrigger)
{
	auto yesNo = [](bool value) { return value ? "yes" : "no"; };

	std::vector<std::string> lines;
	Vector origin = trigger->m_CBodyComponent()->m_pSceneNode()->m_vecAbsOrigin();
	lines.push_back(tfm::format("%s #%i", trigger->GetClassname(), trigger->entindex()));
	lines.push_back(tfm::format("Name: %s", trigger->m_pEntity->m_name.String()));
	lines.push_back(tfm::format("Hammer ID: %s", trigger->m_sUniqueHammerID().Get()));
	lines.push_back(tfm::format("Origin: %.1f %.1f %.1f", origin.x, origin.y, origin.z));

	if (!kzTrigger || kzTrigger->type == KZTRIGGER_DISABLED)
	{
		if (KZ_STREQI(trigger->GetClassname(), "trigger_teleport"))
		{
			lines.push_back(tfm::format("Destination: %s", trigger->m_target().String()));
		}
		else
		{
			lines.push_back("Not a Mapping API trigger");
		}
	}
	else
	{
		lines.push_back(tfm::format("Type: %s", KZ::mapapi::GetTriggerTypeName(kzTrigger->type)));

		switch (kzTrigger->type)
		{
			case KZTRIGGER_MODIFIER:
			{
				const KzMapModifier &modifier = kzTrigger->modifier;
				lines.push_back(tfm::format("Disable pausing: %s", yesNo(modifier.disablePausing)));
				lines.push_back(tfm::format("Disable checkpoints: %s", yesNo(modifier.disableCheckpoints)));
				lines.push_back(tfm::format("Disable teleports: %s", yesNo(modifier.disableTeleports)));
				lines.push_back(tfm::format("Disable jumpstats: %s", yesNo(modifier.disableJumpstats)));
				lines.push_back(tfm::format("Enable slide: %s", yesNo(modifier.enableSlide)));
				lines.push_back(tfm::format("Force duck: %s", yesNo(modifier.forceDuck)));
				lines.push_back(tfm::format("Force unduck: %s", yesNo(modifier.forceUnduck)));
				lines.push_back(tfm::format("Gravity: %.2f", modifier.gravity));
				lines.push_back(tfm::format("Jump factor: %.2f", modifier.jumpFactor));
				break;
			}
			case KZTRIGGER_ANTI_BHOP:
			{
				lines.push_back(tfm::format("Time: %.2f", kzTrigger->antibhop.time));
				break;
			}
			case KZTRIGGER_ZONE_START:
			case KZTRIGGER_ZONE_END:
			case KZTRIGGER_ZONE_SPLIT:
			case KZTRIGGER_ZONE_CHECKPOINT:
			case KZTRIGGER_ZONE_STAGE:
			{
				lines.push_back(tfm::format("Course: %s", kzTrigger->zone.courseDescriptor));
				if (kzTrigger->type == KZTRIGGER_ZONE_SPLIT || kzTrigger->type == KZTRIGGER_ZONE_CHECKPOINT
					|| kzTrigger->type == KZTRIGGER_ZONE_STAGE)
				{
					lines.push_back(tfm::format("Number: %i", kzTrigger->zone.number));
				}
				const KZCourseDescriptor *course = KZ::mapapi::GetCourseDescriptorFromTrigger(kzTrigger);
				lines.push_back(course ? tfm::format("Course name: %s (ID %i)", course->name, course->id) : "Course descriptor not found");
				break;
			}
			case KZTRIGGER_TELEPORT:
			case KZTRIGGER_MULTI_BHOP:
			case KZTRIGGER_SINGLE_BHOP:
			case KZTRIGGER_SEQUENTIAL_BHOP:
			{
				const KzMapTeleport &teleport = kzTrigger->teleport;
				lines.push_back(tfm::format("Destination: %s", teleport.destination));
				lines.push_back(tfm::format("Use save: %s", yesNo(teleport.useSave)));
				lines.push_back(tfm::format("Delay: %.2f", teleport.delay));
				lines.push_back(tfm::format("Use destination angles: %s", yesNo(teleport.useDestinationAngles)));
				lines.push_back(tfm::format("Reset speed: %s", yesNo(teleport.resetSpeed)));
				lines.push_back(tfm::format("Reorient player: %s", yesNo(teleport.reorientPlayer)));
				lines.push_back(tfm::format("Relative: %s", yesNo(teleport.relative)));
				break;
			}
			case KZTRIGGER_PUSH:
			{
				const KzMapPush &push = kzTrigger->push;
				static_persist const char *const conditionNames[] = {"start touch", "touch",  "end touch", "jump event",
																	 "jump button", "attack", "attack2",   "use"};
				std::string conditions;
				for (u32 i = 0; i < KZ_ARRAYSIZE(conditionNames); i++)
				{
					if (push.pushConditions & (1u << i))
					{
						conditions += conditions.empty() ? conditionNames[i] : tfm::format(", %s", conditionNames[i]);
					}
				}
				lines.push_back(tfm::format("Impulse: %.0f %.0f %.0f", push.impulse[0], push.impulse[1], push.impulse[2]));
				lines.push_back(tfm::format("Conditions: %s", conditions.empty() ? "none" : conditions));
				lines.push_back(tfm::format("Set speed: %s %s %s", yesNo(push.setSpeed[0]), yesNo(push.setSpeed[1]), yesNo(push.setSpeed[2])));
				lines.push_back(tfm::format("Cancel on teleport: %s", yesNo(push.cancelOnTeleport)));
				lines.push_back(tfm::format("Cooldown: %.2f", push.cooldown));
				lines.push_back(tfm::format("Delay: %.2f", push.delay));
				break;
			}
			case KZTRIGGER_SAVE_ZONE:
			{
				lines.push_back(tfm::format("Destination: %s", kzTrigger->save.destination));
				break;
			}
			default:
				break;
		}
	}

	const char *destinationName = GetTriggerDestinationName(trigger, kzTrigger);
	if (destinationName)
	{
		CBaseEntity *destination = FindEntityByName(destinationName);
		if (destination)
		{
			Vector origin = destination->m_CBodyComponent()->m_pSceneNode()->m_vecAbsOrigin();
			lines.push_back(tfm::format("Destination origin: %.1f %.1f %.1f", origin.x, origin.y, origin.z));
		}
		else
		{
			lines.push_back("Destination not found");
		}
	}
	return lines;
}

// False if the trigger has no physics yet.
static_function bool AddTriggerFaces(KZ::debugmesh::Builder &builder, CBaseTrigger *trigger)
{
	const CPhysAggregateData *aggregateData = KZ::debugdraw::GetAggregateData(trigger);
	if (!aggregateData)
	{
		KZ_LOG_DEBUG(LogChannel::Misc, "Trigger %i: No aggregate data found\n", trigger->entindex());
		return false;
	}
	const Color color = GetTriggerColor(trigger, KZ::mapapi::GetKzTrigger(trigger));
	return KZ::debugmesh::ForEachFace(
		aggregateData, KZ::debugdraw::GetEntityMatrix(trigger), [](const RnCollisionAttr_t &) { return true; },
		[&](const std::vector<Vector> &points, const Vector &normal) { builder.AddFace(points, normal, color); });
}

static_function void DrawTriggerDestination(CBaseTrigger *trigger, CBaseEntity *destination, Color color, f64 duration)
{
	Vector origin = destination->m_CBodyComponent()->m_pSceneNode()->m_vecAbsOrigin();
	AddLineOverlay(GetTriggerCenter(trigger), origin, color, duration);
	for (i32 axis = 0; axis < 3; axis++)
	{
		Vector offset(0.0f, 0.0f, 0.0f);
		offset[axis] = 8.0f;
		AddLineOverlay(origin - offset, origin + offset, color, duration);
	}
	Vector forward, right;
	AngleVectors(destination->m_CBodyComponent()->m_pSceneNode()->m_angAbsRotation(), &forward, &right, nullptr);
	Vector tip = origin + forward * 32.0f;
	AddLineOverlay(origin, tip, color, duration);
	AddLineOverlay(tip, tip - forward * 8.0f + right * 8.0f, color, duration);
	AddLineOverlay(tip, tip - forward * 8.0f - right * 8.0f, color, duration);
}

static_function void AddTriggerInfoOverlay(CBaseTrigger *trigger, f64 duration)
{
	const KzTrigger *kzTrigger = KZ::mapapi::GetKzTrigger(trigger);
	Color color = GetTriggerColor(trigger, kzTrigger);
	color.SetColor(color.r(), color.g(), color.b(), 255);
	Vector center = GetTriggerCenter(trigger);
	std::vector<std::string> lines = GetTriggerInfoLines(trigger, kzTrigger);
	for (u32 i = 0; i < lines.size(); i++)
	{
		AddTextOverlay(center, i, lines[i].c_str(), color, duration);
	}
	CBaseEntity *destination = FindEntityByName(GetTriggerDestinationName(trigger, kzTrigger));
	if (destination)
	{
		DrawTriggerDestination(trigger, destination, color, duration);
	}
}

void KZ::debugdraw::DrawTriggers()
{
	if (triggersDrawn || !GameEntitySystem())
	{
		return;
	}
	KZ::debugmesh::Builder builder;
	EntityInstanceIter_t iter;
	for (CEntityInstance *pEnt = iter.First(); pEnt; pEnt = iter.Next())
	{
		CBaseTrigger *trigger = static_cast<CBaseTrigger *>(pEnt);
		if (!V_strstr(pEnt->GetClassname(), "trigger_") || !AddTriggerFaces(builder, trigger))
		{
			continue;
		}
		triggersDrawn = true;
		if (kz_showtriggers.Get() >= 2)
		{
			AddTriggerInfoOverlay(trigger, -1.0);
		}
	}
	builder.Draw(KZ::debugmesh::Group::Triggers);
}

void KZ::debugdraw::DrawTriggerInfo()
{
	if (shownTriggers.empty() || !GameEntitySystem())
	{
		return;
	}
	for (auto shown = shownTriggers.begin(); shown != shownTriggers.end();)
	{
		CBaseTrigger *trigger = static_cast<CBaseTrigger *>(GameEntitySystem()->GetEntityInstance(shown->handle));
		i32 index = shown->handle.GetEntryIndex();
		if (!trigger)
		{
			KZ::debugmesh::Clear(KZ::debugmesh::Group::TriggerInfo, index);
			shown = shownTriggers.erase(shown);
			continue;
		}
		matrix3x4_t transform = KZ::debugdraw::GetEntityMatrix(trigger);
		if (!shown->meshDrawn || memcmp(&transform, &shown->transform, sizeof(transform)))
		{
			KZ::debugmesh::Clear(KZ::debugmesh::Group::TriggerInfo, index);
			KZ::debugmesh::Builder builder;
			shown->meshDrawn = AddTriggerFaces(builder, trigger);
			shown->transform = transform;
			builder.Draw(KZ::debugmesh::Group::TriggerInfo, index);
		}
		// Single overlays can't be removed, so add them for one frame at a time.
		AddTriggerInfoOverlay(trigger, 0.0);
		shown++;
	}
}

// Bounding box only, close enough to find the nearest trigger.
static_function f32 GetSegmentEntryFraction(CBaseTrigger *trigger, const Vector &start, const Vector &end)
{
	CTransform transform = GetEntityTransform(trigger);
	Vector localStart = utils::InverseTransformPoint(transform, start);
	Vector localEnd = utils::InverseTransformPoint(transform, end);
	Vector mins = trigger->m_pCollision()->m_vecMins();
	Vector maxs = trigger->m_pCollision()->m_vecMaxs();
	f32 enter = 0.0f;
	f32 exit = 1.0f;
	for (i32 axis = 0; axis < 3; axis++)
	{
		f32 delta = localEnd[axis] - localStart[axis];
		if (fabs(delta) < 1e-6f)
		{
			if (localStart[axis] < mins[axis] || localStart[axis] > maxs[axis])
			{
				return FLT_MAX;
			}
			continue;
		}
		f32 t1 = (mins[axis] - localStart[axis]) / delta;
		f32 t2 = (maxs[axis] - localStart[axis]) / delta;
		enter = Max(enter, Min(t1, t2));
		exit = Min(exit, Max(t1, t2));
		if (enter > exit)
		{
			return FLT_MAX;
		}
	}
	return enter;
}

// Sorted from nearest to farthest.
static_function std::vector<CBaseTrigger *> FindAimedTriggers(KZPlayer *player, f32 distance)
{
	std::vector<CBaseTrigger *> triggers;
	CCSPlayerPawnBase *pawn = static_cast<CCSPlayerPawnBase *>(player->GetCurrentPawn());
	if (!pawn)
	{
		return triggers;
	}
	Vector start;
	player->GetEyeOrigin(&start);
	Vector forward;
	AngleVectors(pawn->v_angle(), &forward);
	Vector end = start + forward * distance;

	// Don't pick triggers behind walls.
	CTraceFilterPlayerMovementCS solidFilter(pawn);
	trace_t tr;
	INavPhysicsInterface::TraceLine(start, end, &solidFilter, &tr);
	if (tr.DidHit())
	{
		end = tr.m_vEndPos;
	}

	CTraceFilterHitAllTriggers triggerFilter;
	INavPhysicsInterface::TraceLine(start, end, &triggerFilter, &tr);
	std::vector<std::pair<f32, CBaseTrigger *>> hits;
	for (CEntityHandle handle : triggerFilter.hitTriggerHandles)
	{
		CBaseTrigger *trigger = dynamic_cast<CBaseTrigger *>(GameEntitySystem()->GetEntityInstance(handle));
		// A trigger with several shapes can be reported more than once.
		if (trigger && std::none_of(hits.begin(), hits.end(), [trigger](const auto &hit) { return hit.second == trigger; }))
		{
			hits.emplace_back(GetSegmentEntryFraction(trigger, start, end), trigger);
		}
	}
	std::stable_sort(hits.begin(), hits.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
	for (const auto &hit : hits)
	{
		triggers.push_back(hit.second);
	}
	return triggers;
}

static_function bool IsTriggerShown(CBaseTrigger *trigger)
{
	CEntityHandle handle = trigger->GetRefEHandle();
	return std::any_of(shownTriggers.begin(), shownTriggers.end(), [handle](const ShownTrigger &shown) { return shown.handle == handle; });
}

static_function void HideTrigger(CBaseTrigger *trigger)
{
	CEntityHandle handle = trigger->GetRefEHandle();
	KZ::debugmesh::Clear(KZ::debugmesh::Group::TriggerInfo, handle.GetEntryIndex());
	std::erase_if(shownTriggers, [handle](const ShownTrigger &shown) { return shown.handle == handle; });
}

CON_COMMAND_F(kz_triggerinfo,
			  "Toggle the info and highlight of the triggers you are aiming at, also prints the info to console (listen server only). "
			  "Use \"kz_triggerinfo off\" to hide all of them.",
			  FCVAR_NONE)
{
	// This is the slot of the host on a listen server, and invalid on a dedicated server.
	KZPlayer *player = g_pKZPlayerManager->ToPlayer(context.GetPlayerSlot());
	if (!player || !player->IsInGame())
	{
		return;
	}
	if (args.ArgC() > 1 && KZ_STREQI(args[1], "off"))
	{
		KZ::debugdraw::HideTriggerInfo();
		player->languageService->PrintChat(true, false, "Trigger Info - Hidden");
		return;
	}
	bool all = kz_triggerinfo_all.Get();
	std::vector<CBaseTrigger *> triggers = FindAimedTriggers(player, all ? 512.0f : 8192.0f);
	if (triggers.empty())
	{
		player->languageService->PrintChat(true, false, "Trigger Info - Not Found");
		return;
	}
	if (!all)
	{
		triggers.resize(1);
	}
	// If only some of them are shown, show the rest instead of hiding those.
	if (std::all_of(triggers.begin(), triggers.end(), IsTriggerShown))
	{
		for (CBaseTrigger *trigger : triggers)
		{
			HideTrigger(trigger);
		}
		player->languageService->PrintChat(true, false, "Trigger Info - Hidden");
		return;
	}
	for (u32 i = 0; i < triggers.size(); i++)
	{
		if (i > 0)
		{
			player->PrintConsole(false, false, "%s", "");
		}
		for (const std::string &line : GetTriggerInfoLines(triggers[i], KZ::mapapi::GetKzTrigger(triggers[i])))
		{
			player->PrintConsole(false, false, "%s", line.c_str());
		}
		if (!IsTriggerShown(triggers[i]))
		{
			shownTriggers.push_back({triggers[i]->GetRefEHandle()});
		}
	}
	if (triggers.size() == 1)
	{
		player->languageService->PrintChat(true, false, "Trigger Info - Printed", triggers[0]->GetClassname(), triggers[0]->entindex());
	}
	else
	{
		player->languageService->PrintChat(true, false, "Trigger Info - Printed Multiple", (i32)triggers.size());
	}
}
