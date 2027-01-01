// 1画面のボス戦の見本(Boss シーン): A・D で歩く、J 攻撃・K 回避・L 受け流し。
// 技の長さ・区間・当たりの箱は assets/motions/ の JSON、速さと攻撃力はシーンの Fighter にあり、C++ を触らずに直せる。
// ここには「いつ出すか」「区間の間に何をするか」「当たったらどうするか」だけを書く。技を進めるのはエンジンの MotionSystem。
// 自機が倒れたら、周回で消える BossRun だけ assets/resources.json の値に戻し、周回の数 BossLoop を足してセーブし、同じシーンを頭から始める
#include "GameCode.h"
#include "MotionClip.h"
#include "MotionSystem.h"

#include <algorithm>
#include <string>
#include <vector>

/// <summary>周回で消えるデータ。倒れるたびに resources.json の値へ戻す</summary>
struct BossRun
{
	int hp = 1;      //自機の HP
	int parries = 0; //受け流した回数
};

/// <summary>周回を貫通するデータ。倒れても残り、セーブで次に起動した時も続く</summary>
struct BossLoop
{
	int loop = 1; //今が何周目か
};

/// <summary>自機。Motion に attack・dodge・parry を持たせて使う</summary>
struct FighterComponent
{
	float walkSpeed = 240;  //歩く速さ(1秒に何ピクセルか)
	float dodgeSpeed = 720; //回避の move の区間の間の速さ
	int attackDamage = 1;
	float minX = 0, maxX = 752; //動ける範囲(Transform.position.x)
	int flash = 0; //当たって白く光る残りの歩数
};

/// <summary>ボス。その場から動かず、attacks の技を順に出し続ける。次の技までの間は、技の JSON の前後の何も無いフレームで取る</summary>
struct BossComponent
{
	int hp = 10;
	int attackDamage = 1;
	std::vector<std::string> attacks; //出す順の技の名前(Motion の motions の名前)
	int next = 0;  //次に出す attacks の番号
	int flash = 0; //当たって白く光る残りの歩数
};

/// <summary>入力を見て自機の技を出し、歩きと回避で動かす。ボスは技が終わるたびに、自機の方を向いて次の技を出す(MotionSystem より前に置く)</summary>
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
		cm.each<BossComponent, MotionComponent, TransformComponent>([&](Entity e) {
			if (!world.alive(e)) return;
			auto& boss = cm.getComponentArray<BossComponent>().getComponent(e);
			if (boss.hp <= 0) return stopMotion(world, e);
			if (boss.attacks.empty() || !isMotionFinished(world, e)) return;
			auto& motion = cm.getComponentArray<MotionComponent>().getComponent(e);
			const float center = cm.getComponentArray<TransformComponent>().getComponent(e).position.x + motion.mirrorX;
			cm.each<FighterComponent, MotionComponent, TransformComponent>([&](Entity f) {
				motion.flipX = cm.getComponentArray<TransformComponent>().getComponent(f).position.x + cm.getComponentArray<MotionComponent>().getComponent(f).mirrorX < center;
				});
			playMotion(world, e, boss.attacks[boss.next % boss.attacks.size()]);
			boss.next = (boss.next + 1) % static_cast<int>(boss.attacks.size());
			});
	}
};

/// <summary>技の箱が当たった相手の HP を減らす。自機は、回避の evade と受け流しの parry の区間なら当たりを捨てる(MotionSystem より後に置く)</summary>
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
		cm.each<FighterComponent>([&](Entity e) {
			auto& fighter = fighters.getComponent(e);
			if (fighter.flash > 0) fighter.flash--;
			});
		auto& run = world.resource<BossRun>();
		for (auto& hit : world.event().motionHits())
		{
			if (!world.alive(hit.self) || !world.alive(hit.other)) continue;
			if (fighters.hasComponent(hit.self) && bosses.hasComponent(hit.other))
			{
				auto& boss = bosses.getComponent(hit.other);
				boss.hp = std::max(0, boss.hp - fighters.getComponent(hit.self).attackDamage);
				boss.flash = 8;
			}
			else if (bosses.hasComponent(hit.self) && fighters.hasComponent(hit.other))
			{
				if (inMotionWindow(world, hit.other, "evade")) continue;
				if (inMotionWindow(world, hit.other, "parry")) { run.parries++; continue; }
				run.hp = std::max(0, run.hp - bosses.getComponent(hit.self).attackDamage);
				fighters.getComponent(hit.other).flash = 8;
			}
		}
	}
};

/// <summary>セーブの続きから始め、自機が倒れたら次の周を頭から始める(BossFightHitSystem より後に置く)</summary>
class BossFightLoopSystem : public ISystem
{
	bool saved = false; //シーンを開いた時にセーブがあったか
public:
	//ここでは見るだけ。エディタは止めている間も initialize を動かすので、ここで load すると読んだ値がエディタの初期値に残る
	void initialize(World&) override { saved = SaveData::getInstance().exists(); }

	void update(World& world, int, float) override
	{
		auto& run = world.resource<BossRun>();
		auto& loop = world.resource<BossLoop>();
		//読むのは起動した後の1回だけ。2周目からは今の値の方が新しい
		if (saved && loop.loop <= 1) SaveData::getInstance().load(world.getResources());
		saved = false;

		if (run.hp > 0) return;
		world.getResources().resetToInitial<BossRun>();
		loop.loop++;
		if (!SaveData::getInstance().save(world.getResources())) std::cerr << "BossFightLoopSystem: cannot save" << std::endl;
		EventBus::getInstance().emit(Event::World_Change, std::string("Boss"));
	}
};

/// <summary>見えるようにするだけ: 区間の色・当たりの箱・向き・フレーム番号・HP・周回の数。絵は仮の四角</summary>
class BossFightViewSystem : public ISystem
{
	static void text(World& world, const std::string& s, float x, float y, int size)
	{
		world.getRenderQueue().addCommand({ TextRenderCommand{ s, { x, y }, size, Anchor::CENTER, { 10, 1, false } } });
	}
	/// <summary>左上 (x, y) に幅 w・高さ h の四角を描く(box.png は 4x4)</summary>
	static void rect(World& world, float x, float y, float w, float h, std::array<float, 4> color, int layer, int order)
	{
		world.getRenderQueue().addCommand({ SpriteRenderCommand{ .assetID = "images/box.png", .position = { x, y },
			.scale = { w / 4, h / 4 }, .key = { .layer = layer, .order = order, .useCamera = false }, .color = color } });
	}
	/// <summary>流している技の「名前 フレーム / 長さ」と、中にいる区間の名前。当たりの箱があれば layer・order の順で描く。流していなければ両方とも空</summary>
	static std::pair<std::string, std::string> motionText(World& world, const MotionComponent& m, const Vec3& pos, int layer, int order)
	{
		const auto path = m.motions.find(m.motion);
		const MotionClip* clip = path == m.motions.end() ? nullptr : MotionClip::load(path->second);
		if (!clip) return {};
		std::string names;
		for (auto& w : clip->windows)
		{
			if (!inFrameWindow(w.range, m.frame)) continue;
			names += (names.empty() ? "[" : " [") + w.range.name + "]";
			if (!w.box) continue;
			const auto& b = *w.box;
			rect(world, m.flipX ? pos.x + m.mirrorX * 2 - b[0] - b[2] : pos.x + b[0], pos.y + b[1], b[2], b[3], { 1, 0.35f, 0.2f, 0.7f }, layer, order);
		}
		return { m.motion + "  " + std::to_string(m.frame) + " / " + std::to_string(clip->frames), names };
	}
public:
	void initialize(World&) override {}

	void update(World& world, int, float) override
	{
		auto& cm = world.getComponentManager();
		auto& renderers = cm.getComponentArray<RendererComponent>();
		auto& transforms = cm.getComponentArray<TransformComponent>();
		cm.each<BossComponent, MotionComponent, TransformComponent, RendererComponent>([&](Entity e) {
			if (!world.alive(e)) return;
			const auto& boss = cm.getComponentArray<BossComponent>().getComponent(e);
			auto& renderer = renderers.getComponent(e);
			renderer.flash = boss.flash > 0 ? 1.0f : 0.0f;
			if (boss.hp <= 0) renderer.color = { 0.3f, 0.3f, 0.33f, 1 };
			else if (inMotionWindow(world, e, "warn")) renderer.color = { 1, 0.6f, 0.15f, 1 }; //この後に当たる技が来る
			else renderer.color = { 0.7f, 0.25f, 0.25f, 1 };
			text(world, "BOSS HP " + std::to_string(boss.hp), 400, 50, 32);
			//箱は自機(layer 0・order 2)の後ろに描く。前に描くと、回避・受け流しの自機の色が混ざって見分けられない
			const auto [line, names] = motionText(world, cm.getComponentArray<MotionComponent>().getComponent(e), transforms.getComponent(e).position, 0, 1);
			text(world, boss.hp <= 0 ? "BOSS DOWN" : "BOSS: " + (line.empty() ? "READY" : line + "  " + names), 400, 90, 20);
			});
		const auto& run = world.resource<BossRun>();
		text(world, "HP " + std::to_string(run.hp), 100, 50, 32);
		text(world, "LOOP " + std::to_string(world.resource<BossLoop>().loop), 700, 50, 32);
		text(world, "PARRY " + std::to_string(run.parries), 700, 90, 20);
		cm.each<FighterComponent, MotionComponent, TransformComponent, RendererComponent>([&](Entity e) {
			if (!world.alive(e)) return;
			const auto& m = cm.getComponentArray<MotionComponent>().getComponent(e);
			const auto& pos = transforms.getComponent(e).position;

			renderers.getComponent(e).flash = cm.getComponentArray<FighterComponent>().getComponent(e).flash > 0 ? 1.0f : 0.0f;
			auto& color = renderers.getComponent(e).color;
			if (inMotionWindow(world, e, "evade")) color = { 0.3f, 0.9f, 1, 0.85f }; //これより薄いと、ボスの赤と重なった時に技の間の灰と同じ色になる
			else if (inMotionWindow(world, e, "parry")) color = { 1, 0.85f, 0.2f, 1 };
			else if (!isMotionFinished(world, e)) color = { 0.5f, 0.55f, 0.65f, 1 };
			else color = { 0.85f, 0.9f, 1, 1 };
			const float axis = pos.x + m.mirrorX;
			rect(world, m.flipX ? axis - 24 : axis + 12, pos.y + 16, 12, 12, { 0.1f, 0.1f, 0.15f, 1 }, 5, 0); //目(向き)

			const auto [line, names] = motionText(world, m, pos, 5, 1);
			text(world, line.empty() ? "READY" : line, 400, 130, 36);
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
		.field("maxX", &FighterComponent::maxX)
		.runtime("flash", &FighterComponent::flash);
	components.add<BossComponent>("Boss")
		.field("hp", &BossComponent::hp)
		.field("attackDamage", &BossComponent::attackDamage)
		.field("attacks", &BossComponent::attacks)
		.runtime("next", &BossComponent::next)
		.runtime("flash", &BossComponent::flash);
	systems.add<BossFightControlSystem>("BossFightControlSystem");
	systems.add<BossFightHitSystem>("BossFightHitSystem");
	systems.add<BossFightLoopSystem>("BossFightLoopSystem");
	systems.add<BossFightViewSystem>("BossFightViewSystem");
	//Resource の項目は omitDefault にして、使わないシーンの再現テストの基準に出さない
	resources.add<BossRun>("BossRun").field("hp", &BossRun::hp).omitDefault().field("parries", &BossRun::parries).omitDefault();
	resources.add<BossLoop>("BossLoop").field("loop", &BossLoop::loop).omitDefault();
}
