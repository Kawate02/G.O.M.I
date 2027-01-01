// 1画面のボス戦の見本(Boss シーン): A・D で歩く、J 攻撃・K 回避・L 受け流し。
// 技の長さ・区間・当たりの箱は assets/motions/ の JSON、速さと攻撃力はシーンの Fighter にあり、C++ を触らずに直せる。
// ここには「いつ出すか」「区間の間に何をするか」「当たったらどうするか」だけを書く。技を進めるのはエンジンの MotionSystem
#include "GameCode.h"
#include "MotionClip.h"
#include "MotionSystem.h"

#include <algorithm>
#include <string>

/// <summary>自機。Motion に attack・dodge・parry を持たせて使う</summary>
struct FighterComponent
{
	float walkSpeed = 240;  //歩く速さ(1秒に何ピクセルか)
	float dodgeSpeed = 720; //回避の move の区間の間の速さ
	int attackDamage = 1;
	float minX = 0, maxX = 752; //動ける範囲(Transform.position.x)
};

/// <summary>ボス。今は動かない的</summary>
struct BossComponent
{
	int hp = 10;
	int flash = 0; //当たって白く光る残りの歩数
};

/// <summary>入力を見て技を出し、歩きと回避で動かす(MotionSystem より前に置く)</summary>
class BossFightControlSystem : public ISystem
{
public:
	void initialize(World&) override {}

	void update(World& world, int, float deltaTime) override
	{
		auto& cm = world.getComponentManager();
		auto& input = world.getInputState();
		cm.each<FighterComponent, MotionComponent, TransformComponent>([&](Entity e) {
			if (!world.alive(e)) return;
			const auto& fighter = cm.getComponentArray<FighterComponent>().getComponent(e);
			auto& motion = cm.getComponentArray<MotionComponent>().getComponent(e);
			auto& x = cm.getComponentArray<TransformComponent>().getComponent(e).position.x;
			const bool left = input.isPressedKey(InputKey::KEY_A), right = input.isPressedKey(InputKey::KEY_D);
			const bool idle = isMotionFinished(world, e);

			float velocity = 0;
			if (inMotionWindow(world, e, "move")) velocity = motion.flipX ? -fighter.dodgeSpeed : fighter.dodgeSpeed;

			//技を出せるのは、何も流していない時と cancel の区間の中だけ。早すぎた入力は捨てる
			if (idle || inMotionWindow(world, e, "cancel"))
			{
				const char* next = input.isDownKey(InputKey::KEY_J) ? "attack"
					: input.isDownKey(InputKey::KEY_K) ? "dodge"
					: input.isDownKey(InputKey::KEY_L) ? "parry" : nullptr;
				if ((idle || next) && left != right) motion.flipX = left;
				if (next) playMotion(world, e, next);
				else if (idle && left != right) velocity = left ? -fighter.walkSpeed : fighter.walkSpeed;
			}
			x = std::clamp(x + velocity * deltaTime, fighter.minX, fighter.maxX);
			});
	}
};

/// <summary>技の箱が当たった相手の HP を減らす(MotionSystem より後に置く)</summary>
class BossFightHitSystem : public ISystem
{
public:
	void initialize(World&) override {}

	void update(World& world, int, float) override
	{
		auto& cm = world.getComponentManager();
		auto& fighters = cm.getComponentArray<FighterComponent>();
		auto& bosses = cm.getComponentArray<BossComponent>();
		cm.each<BossComponent>([&](Entity e) {
			auto& boss = bosses.getComponent(e);
			if (boss.flash > 0) boss.flash--;
			});
		for (auto& hit : world.event().motionHits())
		{
			if (!world.alive(hit.self) || !world.alive(hit.other)) continue;
			if (!fighters.hasComponent(hit.self) || !bosses.hasComponent(hit.other)) continue;
			auto& boss = bosses.getComponent(hit.other);
			boss.hp = std::max(0, boss.hp - fighters.getComponent(hit.self).attackDamage);
			boss.flash = 8;
		}
	}
};

/// <summary>見えるようにするだけ: 区間の色・当たりの箱・向き・フレーム番号・ボスの HP。絵は仮の四角</summary>
class BossFightViewSystem : public ISystem
{
	static void text(World& world, const std::string& s, float x, float y, int size)
	{
		world.getRenderQueue().addCommand({ TextRenderCommand{ s, { x, y }, size, Anchor::CENTER, { 10, 1, false } } });
	}
	/// <summary>左上 (x, y) に幅 w・高さ h の四角を描く(box.png は 4x4)</summary>
	static void rect(World& world, float x, float y, float w, float h, std::array<float, 4> color, int order)
	{
		world.getRenderQueue().addCommand({ SpriteRenderCommand{ .assetID = "images/box.png", .position = { x, y },
			.scale = { w / 4, h / 4 }, .key = { .layer = 5, .order = order, .useCamera = false }, .color = color } });
	}
public:
	void initialize(World&) override {}

	void update(World& world, int, float) override
	{
		auto& cm = world.getComponentManager();
		auto& renderers = cm.getComponentArray<RendererComponent>();
		auto& transforms = cm.getComponentArray<TransformComponent>();
		cm.each<BossComponent, RendererComponent>([&](Entity e) {
			if (!world.alive(e)) return;
			const auto& boss = cm.getComponentArray<BossComponent>().getComponent(e);
			renderers.getComponent(e).flash = boss.flash > 0 ? 1.0f : 0.0f;
			text(world, "BOSS HP " + std::to_string(boss.hp), 400, 50, 32);
			});
		cm.each<FighterComponent, MotionComponent, TransformComponent, RendererComponent>([&](Entity e) {
			if (!world.alive(e)) return;
			const auto& m = cm.getComponentArray<MotionComponent>().getComponent(e);
			const auto& pos = transforms.getComponent(e).position;

			auto& color = renderers.getComponent(e).color;
			if (inMotionWindow(world, e, "evade")) color = { 0.3f, 0.9f, 1, 0.85f }; //これより薄いと、ボスの赤と重なった時に技の間の灰と同じ色になる
			else if (inMotionWindow(world, e, "parry")) color = { 1, 0.85f, 0.2f, 1 };
			else if (!isMotionFinished(world, e)) color = { 0.5f, 0.55f, 0.65f, 1 };
			else color = { 0.85f, 0.9f, 1, 1 };
			const float axis = pos.x + m.mirrorX;
			rect(world, m.flipX ? axis - 24 : axis + 12, pos.y + 16, 12, 12, { 0.1f, 0.1f, 0.15f, 1 }, 0); //目(向き)

			const auto path = m.motions.find(m.motion);
			const MotionClip* clip = path == m.motions.end() ? nullptr : MotionClip::load(path->second);
			std::string line = "READY", names;
			if (clip)
			{
				line = m.motion + "  " + std::to_string(m.frame) + " / " + std::to_string(clip->frames);
				for (auto& w : clip->windows)
				{
					if (!inFrameWindow(w.range, m.frame)) continue;
					names += (names.empty() ? "[" : " [") + w.range.name + "]";
					if (!w.box) continue;
					const auto& b = *w.box;
					rect(world, m.flipX ? axis + m.mirrorX - b[0] - b[2] : pos.x + b[0], pos.y + b[1], b[2], b[3], { 1, 0.35f, 0.2f, 0.7f }, 1);
				}
			}
			text(world, line, 400, 130, 36);
			if (!names.empty()) text(world, names, 400, 180, 32);
			});
		text(world, "A/D: WALK   J: ATTACK   K: DODGE   L: PARRY", 400, 560, 20);
	}
};

GOMI_REGISTER
{
	components.add<FighterComponent>("Fighter")
		.field("walkSpeed", &FighterComponent::walkSpeed)
		.field("dodgeSpeed", &FighterComponent::dodgeSpeed)
		.field("attackDamage", &FighterComponent::attackDamage)
		.field("minX", &FighterComponent::minX)
		.field("maxX", &FighterComponent::maxX);
	components.add<BossComponent>("Boss")
		.field("hp", &BossComponent::hp)
		.runtime("flash", &BossComponent::flash);
	systems.add<BossFightControlSystem>("BossFightControlSystem");
	systems.add<BossFightHitSystem>("BossFightHitSystem");
	systems.add<BossFightViewSystem>("BossFightViewSystem");
}
