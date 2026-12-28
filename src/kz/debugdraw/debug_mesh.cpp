#include "kz/kz.h"
#include "kz/debugdraw/debug_mesh.h"
#include "resourcesystem/iresourcesystem.h"
#include "utils/gameconfig.h"
#include "utils/logging.h"
#include "utils/virtual.h"

// Somewhat arbitrary limit for the maximum number of vertices per batch.
constexpr size_t MAX_BATCH_VERTICES = 150000;

constexpr const char *OPAQUE_MATERIAL = "materials/dev/debug_physics_noedges.vmat";
constexpr const char *TRANSLUCENT_MATERIAL = "materials/dev/debug_physics_translucent.vmat";

struct SceneObjectResult
{
	void *object;
	void *vertexBuffer;
};

struct VertexArray
{
	const KZ::debugmesh::Vertex *data;
	i32 count;
	i32 stride;
};

static_assert(sizeof(KZ::debugmesh::Vertex) == 24, "CreatePhysicsBodySceneObject expects a position and a normal");

typedef SceneObjectResult CreatePhysicsBodySceneObject_t(void *sceneWorld, ResourceHandle_t material, i32 triangleCount, const u32 *indices,
														 VertexArray vertices, bool dynamic);

struct DrawnMesh
{
	void *object;
	KZ::debugmesh::Group group;
	i32 owner;
};

static_global struct
{
	bool checked;
	bool available;

	CreatePhysicsBodySceneObject_t *createSceneObject;
	void **loopModeGame;
	void *sceneSystem;
	// Never destroyed, the view might still have it.
	void *sceneWorld;
	ResourceHandle_t opaqueMaterial;
	ResourceHandle_t translucentMaterial;
} renderer;

static_global std::vector<DrawnMesh> drawnMeshes;
static_global bool worldInView = false;

static_function bool LoadRenderer()
{
	renderer.createSceneObject = (CreatePhysicsBodySceneObject_t *)g_pGameConfig->ResolveSignature("CreatePhysicsBodySceneObject");
	renderer.loopModeGame = (void **)g_pGameConfig->ResolveSignatureFromMov("LoopModeGame");
	CreateInterfaceFn factory = g_SMAPI->GetEngineFactory();
	renderer.sceneSystem = factory(SCENESYSTEM_INTERFACE_VERSION, nullptr);
	IResourceSystem *resourceSystem = (IResourceSystem *)factory(RESOURCESYSTEM_INTERFACE_VERSION, nullptr);
	if (!renderer.createSceneObject || !renderer.loopModeGame || !renderer.sceneSystem || !resourceSystem)
	{
		return false;
	}

	// The manifest is kept so that the materials stay loaded across maps.
	HResourceManifest manifest =
		resourceSystem->CreateResourceManifest({OPAQUE_MATERIAL, TRANSLUCENT_MATERIAL}, RESOURCE_MANIFEST_LOAD_DEFAULT, "cs2kz_debug_mesh");
	if (!manifest)
	{
		return false;
	}
	resourceSystem->ForceSynchronizationAndBlockUntilManifestLoaded(manifest);
	renderer.opaqueMaterial = resourceSystem->FindOrRegisterResourceByName(CResourceName(OPAQUE_MATERIAL), true);
	renderer.translucentMaterial = resourceSystem->FindOrRegisterResourceByName(CResourceName(TRANSLUCENT_MATERIAL), true);
	for (ResourceHandle_t material : {renderer.opaqueMaterial, renderer.translucentMaterial})
	{
		if (!material || !material->m_pData)
		{
			return false;
		}
	}

	static_persist const i32 offset = g_pGameConfig->GetOffset("CreateSceneWorld");
	renderer.sceneWorld = CALL_VIRTUAL(void *, offset, renderer.sceneSystem, "cs2kz_debug_mesh");
	return renderer.sceneWorld != nullptr;
}

bool KZ::debugmesh::IsAvailable()
{
	if (!renderer.checked)
	{
		renderer.checked = true;
		if (!interfaces::pEngine->IsDedicatedServer())
		{
			renderer.available = LoadRenderer();
			if (!renderer.available)
			{
				KZ_LOG_WARN(LogChannel::Misc, "Could not find the functions to draw triggers, player clips and collision on this game version.\n");
			}
		}
	}
	return renderer.available;
}

template<typename Predicate>
static_function void DeleteMeshes(Predicate &&predicate)
{
	for (auto it = drawnMeshes.begin(); it != drawnMeshes.end();)
	{
		if (!predicate(*it))
		{
			it++;
			continue;
		}
		static_persist const i32 offset = g_pGameConfig->GetOffset("DeleteSceneObject");
		CALL_VIRTUAL(void, offset, renderer.sceneSystem, it->object);
		it = drawnMeshes.erase(it);
	}
}

KZ::debugmesh::Builder::Batch &KZ::debugmesh::Builder::GetBatch(Color color)
{
	for (Batch &batch : this->batches)
	{
		if (batch.color == color && batch.vertices.size() < MAX_BATCH_VERTICES)
		{
			return batch;
		}
	}
	this->batches.push_back({color});
	return this->batches.back();
}

void KZ::debugmesh::Builder::AddFace(const std::vector<Vector> &points, const Vector &normal, Color color)
{
	if (color.a() == 0 || !KZ::debugmesh::IsAvailable())
	{
		return;
	}
	Batch &batch = this->GetBatch(color);
	u32 first = batch.vertices.size();
	for (const Vector &point : points)
	{
		batch.vertices.push_back({point, normal});
	}
	for (u32 i = 2; i < points.size(); i++)
	{
		batch.indices.insert(batch.indices.end(), {first, first + i - 1, first + i});
		if (color.a() < 255)
		{
			batch.indices.insert(batch.indices.end(), {first, first + i, first + i - 1});
		}
	}
}

void KZ::debugmesh::Builder::Draw(Group group, i32 owner)
{
	if (!KZ::debugmesh::IsAvailable())
	{
		return;
	}
	static_persist const i32 colorOffset = g_pGameConfig->GetOffset("SceneObjectColor");
	static_persist const i32 alphaOffset = g_pGameConfig->GetOffset("SceneObjectAlpha");
	for (const Batch &batch : this->batches)
	{
		VertexArray vertices = {batch.vertices.data(), (i32)batch.vertices.size(), sizeof(Vertex)};
		ResourceHandle_t material = batch.color.a() == 255 ? renderer.opaqueMaterial : renderer.translucentMaterial;
		SceneObjectResult result =
			renderer.createSceneObject(renderer.sceneWorld, material, batch.indices.size() / 3, batch.indices.data(), vertices, false);
		if (!result.object)
		{
			continue;
		}
		u8 *color = (u8 *)result.object + colorOffset;
		color[0] = batch.color.r();
		color[1] = batch.color.g();
		color[2] = batch.color.b();
		*(f32 *)((u8 *)result.object + alphaOffset) = batch.color.a() / 255.0f;
		drawnMeshes.push_back({result.object, group, owner});
	}
	// The view starts with an empty list of extra worlds on every map.
	worldInView = false;
}

void KZ::debugmesh::Clear(Group group)
{
	DeleteMeshes([group](const DrawnMesh &mesh) { return mesh.group == group; });
}

void KZ::debugmesh::Clear(Group group, i32 owner)
{
	DeleteMeshes([group, owner](const DrawnMesh &mesh) { return mesh.group == group && mesh.owner == owner; });
}

void KZ::debugmesh::ClearAll()
{
	DeleteMeshes([](const DrawnMesh &mesh) { return true; });
}

void KZ::debugmesh::OnFrameBoundary()
{
	if (drawnMeshes.empty() || worldInView || !*renderer.loopModeGame)
	{
		return;
	}
	// The first function returns the session that holds the scene worlds of the view.
	void *session = CALL_VIRTUAL(void *, 0, *renderer.loopModeGame);
	if (session)
	{
		static_persist const i32 offset = g_pGameConfig->GetOffset("AddWorldToRenderingSession");
		CALL_VIRTUAL(void, offset, session, renderer.sceneWorld);
		worldInView = true;
	}
}

bool KZ::debugmesh::ForEachFace(const CPhysAggregateData *aggregateData, const matrix3x4_t &transform, const ShapeFilter &filter,
								const FaceCallback &callback)
{
	matrix3x4_t partTransform;
	std::vector<Vector> points;
	auto addPoint = [&](const Vector &local) { VectorTransform(local, partTransform, points.emplace_back()); };
	auto emitFace = [&]()
	{
		Vector normal(0.0f, 0.0f, 0.0f);
		for (u32 i = 2; i < points.size(); i++)
		{
			normal += (points[i - 1] - points[0]).Cross(points[i] - points[0]);
		}
		if (VectorNormalize(normal) > 0.0f)
		{
			callback(points, normal);
		}
		points.clear();
	};
	auto isIncluded = [&](const RnShapeDesc_t &shape) { return filter(aggregateData->m_CollisionAttributes[shape.m_nCollisionAttributeIndex]); };

	bool found = false;
	FOR_EACH_VEC(aggregateData->m_Parts, partIndex)
	{
		const VPhysXBodyPart_t *part = aggregateData->m_Parts[partIndex];
		if (!part)
		{
			continue;
		}
		found = true;
		// Only models with bones have this, their parts are relative to the bones.
		if (aggregateData->m_BindPose.IsIdxValid(partIndex))
		{
			ConcatTransforms(transform, aggregateData->m_BindPose[partIndex], partTransform);
		}
		else
		{
			partTransform = transform;
		}

		FOR_EACH_VEC(part->m_rnShape.m_hulls, i)
		{
			const RnHullDesc_t &desc = part->m_rnShape.m_hulls[i];
			if (!isIncluded(desc))
			{
				continue;
			}
			const RnHull_t &hull = desc.m_Hull;
			FOR_EACH_VEC(hull.m_Faces, face)
			{
				u8 firstEdge = hull.m_Faces[face].m_nEdge;
				u8 edge = firstEdge;
				do
				{
					addPoint(hull.m_VertexPositions[hull.m_Edges[edge].m_nOrigin]);
					edge = hull.m_Edges[edge].m_nNext;
				} while (edge != firstEdge && points.size() < (u32)hull.m_Edges.Count());
				emitFace();
			}
		}

		FOR_EACH_VEC(part->m_rnShape.m_meshes, i)
		{
			const RnMeshDesc_t &desc = part->m_rnShape.m_meshes[i];
			if (!isIncluded(desc))
			{
				continue;
			}
			FOR_EACH_VEC(desc.m_Mesh.m_Triangles, triangle)
			{
				for (i32 index : desc.m_Mesh.m_Triangles[triangle].m_nIndex)
				{
					addPoint(desc.m_Mesh.m_Vertices[index]);
				}
				emitFace();
			}
		}
	}
	return found;
}
