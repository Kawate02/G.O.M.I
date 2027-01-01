#pragma once
#include "Utilities.h"
#include "EntityHash.h"
#include "MoveEvent.h"
#include "CollisionEvent.h"
#include "MotionEvent.h"

class WorldEventBus
{
private:
	std::unordered_map<Entity, std::vector<MoveRequestEvent>> moveEvents;
	std::unordered_map<Entity, std::vector<CollisionEvent>> collisionEvents;
	std::vector<CollisionEvent> collisionList; //出た順(毎回同じ順で回すため)
	inline static const std::vector<CollisionEvent> noCollisions;
	std::unordered_map<Entity, std::vector<MotionEvent>> motionEvents;
	std::vector<MotionEvent> motionList; //出た順
	std::vector<MotionHitEvent> motionHitList; //出た順
	inline static const std::vector<MotionEvent> noMotions;
public:
    template<typename T>
    void emit(T event)
    {
		if constexpr (std::is_same_v<T, MoveRequestEvent>)
		{
			moveEvents[event.e].push_back(event);
		}
        else if constexpr (std::is_same_v<T, CollisionEvent>)
		{
			collisionEvents[event.self].push_back(event);
			collisionList.push_back(std::move(event));
		}
		else if constexpr (std::is_same_v<T, MotionEvent>)
		{
			motionEvents[event.self].push_back(event);
			motionList.push_back(std::move(event));
		}
		else if constexpr (std::is_same_v<T, MotionHitEvent>)
		{
			motionHitList.push_back(std::move(event));
		}
    }

    template<typename T>
    std::unordered_map<Entity, std::vector<T>>& getQueue()
    {
		if constexpr (std::is_same_v<T, MoveRequestEvent>)
		{
			return moveEvents;
		}
		else if constexpr (std::is_same_v<T, CollisionEvent>)
		{
			return collisionEvents;
		}
    }
	/// <summary>
	/// このフレームの当たり判定のイベント全部(出た順。ルールID → Entity の ID の順)
	/// </summary>
	inline const std::vector<CollisionEvent>& collisions() const { return collisionList; }
	/// <summary>
	/// e が受け取った当たり判定のイベント(出た順)
	/// </summary>
	inline const std::vector<CollisionEvent>& collisionsOf(Entity e) const
	{
		auto it = collisionEvents.find(e);
		return it == collisionEvents.end() ? noCollisions : it->second;
	}
	/// <summary>
	/// このフレームの技のイベント全部(出た順。技を出した Entity の順)
	/// </summary>
	inline const std::vector<MotionEvent>& motions() const { return motionList; }
	/// <summary>
	/// e の技のイベント(出た順)
	/// </summary>
	inline const std::vector<MotionEvent>& motionsOf(Entity e) const
	{
		auto it = motionEvents.find(e);
		return it == motionEvents.end() ? noMotions : it->second;
	}
	/// <summary>
	/// このフレームで技の箱が当たった相手全部(出た順。技を出した Entity → 区間を書いた順 → 相手の Entity の順)
	/// </summary>
	inline const std::vector<MotionHitEvent>& motionHits() const { return motionHitList; }
    inline void clearEvents()
    {
        moveEvents.clear();
		collisionEvents.clear();
		collisionList.clear();
		motionEvents.clear();
		motionList.clear();
		motionHitList.clear();
    }
};
