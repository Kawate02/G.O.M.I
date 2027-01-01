#include "MotionSystem.h"
#include "MotionClip.h"
#include "World.h"

#include <algorithm>
#include <map>

static MotionComponent* findMotion(World& world, Entity entity)
{
	auto& motions = world.getComponentManager().getComponentArray<MotionComponent>();
	return world.alive(entity) && motions.hasComponent(entity) ? &motions.getComponent(entity) : nullptr;
}

/// <summary>
/// 流している技。流していない時・motions に無い名前・読めない時は nullptr
/// </summary>
static const MotionClip* currentClip(const MotionComponent& m)
{
	if (m.motion.empty()) return nullptr;
	auto it = m.motions.find(m.motion);
	return it == m.motions.end() ? nullptr : MotionClip::load(it->second);
}

/// <summary>
/// TRIGGER のルールで tag と組になっているタグ全部
/// </summary>
static TagSet opponentsOf(TagSet tag)
{
	TagSet result;
	for (auto& [id, rule] : CollisionRules::getInstance().all())
	{
		if (rule.kind != CollisionKind::TRIGGER) continue;
		if (tag.has(rule.a)) result = result | rule.b;
		if (tag.has(rule.b)) result = result | rule.a;
	}
	return result;
}

/// <summary>
/// 技の箱 [x, y, 幅, 高さ] を World の場所に置く。厚さは 0
/// </summary>
static Box placeBox(const std::array<float, 4>& box, const MotionComponent& m, const Vec3& position)
{
	const float x = m.flipX ? 2 * m.mirrorX - box[0] - box[2] : box[0];
	const Vec3 min(position.x + x, position.y + box[1], position.z);
	return { min, min + Vec3(box[2], box[3], 0) };
}

void MotionSystem::initialize(World& world)
{
	struck.clear();
}

Json MotionSystem::runState(const std::vector<Entity>& order) const
{
	std::map<Entity, int> index;
	for (size_t i = 0; i < order.size(); i++) index[order[i]] = static_cast<int>(i);
	Json result = Json::array();
	for (auto& [self, window, other] : struck)
	{
		auto a = index.find(self), b = index.find(other);
		if (a != index.end() && b != index.end()) result.push_back({ a->second, window, b->second });
	}
	return result;
}

void MotionSystem::restoreRunState(const Json& state, const std::vector<Entity>& order)
{
	struck.clear();
	for (auto& s : state)
	{
		size_t a = s.at(0).get<size_t>(), b = s.at(2).get<size_t>();
		if (a < order.size() && b < order.size()) struck.insert({ order[a], s.at(1).get<int>(), order[b] });
	}
}

void MotionSystem::forget(const std::function<bool(const Strike&)>& match)
{
	std::erase_if(struck, match);
}

void MotionSystem::update(World& world, int frameCount, float deltaTime)
{
	forget([&](const Strike& s) { return !world.alive(std::get<0>(s)) || !world.alive(std::get<2>(s)); });
	//ComponentArray の並びは Entity を消すと変わるので、Entity の順に直してから進める
	std::vector<Entity> entities;
	world.getComponentManager().each<MotionComponent, TransformComponent>([&](Entity e) { if (world.alive(e)) entities.push_back(e); });
	std::sort(entities.begin(), entities.end());
	for (Entity e : entities) advance(world, e);
}

void MotionSystem::advance(World& world, Entity e)
{
	auto& m = world.getComponentManager().getComponentArray<MotionComponent>().getComponent(e);
	if (m.motion.empty()) return;
	const auto ofSelf = [&](const Strike& s) { return std::get<0>(s) == e; };
	const MotionClip* clip = currentClip(m);
	if (!clip)
	{
		//流したまま止まると isMotionFinished がずっと false になるので、空に戻す
		stopMotion(world, e);
		forget(ofSelf);
		return;
	}
	if (m.paused) return;

	const Moment prev{ m.motion, m.frame };
	m.frame++;
	if (m.frame == 1)
	{
		world.event().emit(MotionEvent{ e, m.motion, "", MotionPhase::START });
		forget(ofSelf); //1フレーム目から当たる区間の技を出し直した時にも当たるように
	}
	if (!apply(world, e, *clip, prev, { m.motion, m.frame })) stopMotion(world, e);
}

bool MotionSystem::apply(World& world, Entity e, const MotionClip& clip, const Moment& prev, const Moment& now)
{
	auto& bus = world.event();
	auto& cm = world.getComponentManager();

	//区間の出入り。技が替わった・頭に戻った歩では、前の歩はどの区間にもいなかったとみなす(前の技の EXIT は出さない)
	const bool continued = prev.motion == now.motion && prev.frame <= now.frame;
	for (size_t i = 0; i < clip.windows.size(); i++)
	{
		const FrameWindow& range = clip.windows[i].range;
		const bool was = continued && inFrameWindow(range, prev.frame), is = inFrameWindow(range, now.frame);
		if (is && !was) bus.emit(MotionEvent{ e, now.motion, range.name, MotionPhase::ENTER });
		if (was && !is)
		{
			bus.emit(MotionEvent{ e, now.motion, range.name, MotionPhase::EXIT });
			forget([&](const Strike& s) { return std::get<0>(s) == e && std::get<1>(s) == static_cast<int>(i); });
		}
	}
	if (now.frame > clip.frames)
	{
		bus.emit(MotionEvent{ e, now.motion, "", MotionPhase::END });
		return false;
	}

	auto& anims = cm.getComponentArray<SpriteAnimationComponent>();
	if (!clip.clip.empty() && anims.hasComponent(e))
	{
		//コマの境目ちょうどの時刻は float の丸めで前のコマになることがある(60fps の絵なら64フレーム目)ので、境目を少し過ぎた時刻を書く
		auto& anim = anims.getComponent(e);
		anim.clip = clip.clip;
		anim.time = (now.frame - 1 + 0.01f) / TARGET_FPS;
		anim.playing = false;
	}

	const auto& m = cm.getComponentArray<MotionComponent>().getComponent(e);
	const Vec3 position = cm.getComponentArray<TransformComponent>().getComponent(e).position;
	for (size_t i = 0; i < clip.windows.size(); i++)
	{
		const MotionWindow& w = clip.windows[i];
		if (!w.box || !inFrameWindow(w.range, now.frame)) continue;
		for (Entity other : world.col().queryBox(world, placeBox(*w.box, m, position), opponentsOf(w.tag), e).entities)
		{
			if (struck.insert({ e, static_cast<int>(i), other }).second) bus.emit(MotionHitEvent{ e, other, now.motion, w.range.name });
		}
	}
	return true;
}

void playMotion(World& world, Entity entity, const std::string& name)
{
	auto& db = AssetDatabase::getInstance();
	MotionComponent* m = findMotion(world, entity);
	if (!m)
	{
		db.warnOnce("playMotion:nomotion:" + name, "playMotion: the entity has no Motion (\"" + name + "\")");
		return;
	}
	auto it = m->motions.find(name);
	if (it == m->motions.end())
	{
		db.warnOnce("playMotion:unknown:" + name, "playMotion: unknown motion name \"" + name + "\"");
		return;
	}
	if (!MotionClip::load(it->second)) return; //理由は load がログに出す
	m->motion = name;
	m->frame = 0;
}

void stopMotion(World& world, Entity entity)
{
	MotionComponent* m = findMotion(world, entity);
	if (!m) return;
	m->motion.clear();
	m->frame = 0;
}

bool inMotionWindow(World& world, Entity entity, const std::string& window)
{
	const MotionComponent* m = findMotion(world, entity);
	const MotionClip* clip = m ? currentClip(*m) : nullptr;
	if (!clip) return false;
	return std::any_of(clip->windows.begin(), clip->windows.end(), [&](const MotionWindow& w) { return w.range.name == window && inFrameWindow(w.range, m->frame); });
}

bool isMotionFinished(World& world, Entity entity)
{
	const MotionComponent* m = findMotion(world, entity);
	return m && m->motion.empty();
}
