#pragma once
#include "common.h"
#include "color.h"
#include "sdk/physicsgamesystem.h"

#include <functional>
#include <vector>

// Triangles that are uploaded once and stay on the GPU until they are cleared.
// The debug overlay copies all of its triangles every frame instead, which is too slow for whole maps.
// Listen server only.
namespace KZ::debugmesh
{
	enum class Group : u8
	{
		PlayerClips,
		Triggers,
		TriggerInfo,
		Collision,
		EntityCollision,
		Breakables,
	};

	struct Vertex
	{
		Vector position;
		Vector normal;
	};

	class Builder
	{
	public:
		// Points must be convex and counterclockwise from the outside. Translucent faces are visible from both sides.
		void AddFace(const std::vector<Vector> &points, const Vector &normal, Color color);
		// Lasts until cleared. The owner is for groups that are not always cleared as a whole.
		void Draw(Group group, i32 owner = 0);

	private:
		struct Batch
		{
			Color color;
			std::vector<Vertex> vertices;
			std::vector<u32> indices;
		};

		std::vector<Batch> batches;

		Batch &GetBatch(Color color);
	};

	// False on dedicated servers and if the game changed too much.
	bool IsAvailable();
	void Clear(Group group);
	void Clear(Group group, i32 owner);
	void ClearAll();
	void OnFrameBoundary();

	using ShapeFilter = std::function<bool(const RnCollisionAttr_t &attributes)>;
	// The points are only valid during the call.
	using FaceCallback = std::function<void(const std::vector<Vector> &points, const Vector &normal)>;

	// Goes through the hulls and meshes, spheres and capsules are skipped.
	// False if there are no physics parts at all, true even if the filter skipped every shape.
	bool ForEachFace(const CPhysAggregateData *aggregateData, const matrix3x4_t &transform, const ShapeFilter &filter, const FaceCallback &callback);
} // namespace KZ::debugmesh
