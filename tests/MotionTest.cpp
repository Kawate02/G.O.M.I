// モーション(技の JSON の読み込み・覚え・WorldEventBus のイベント・MotionSystem)のテスト。
// 見本のプロジェクト(samples/Demo)の assets を使う。失敗したら行番号を出して 1 を返す
#include "AnimationClip.h"
#include "CollisionRule.h"
#include "ComponentRegistry.h"
#include "MotionClip.h"
#include "MotionEvent.h"
#include "MotionSystem.h"
#include "Project.h"
#include "SceneEditor.h"
#include "SceneLoader.h"
#include "SystemRegistry.h"
#include "World.h"
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <map>
#include <memory>

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::cerr << "FAIL line " << __LINE__ << ": " #cond << std::endl; failures++; } } while (0)

static const char* SOURCE = "motions/t.json";

static std::string errorOf(const Json& json)
{
	try { MotionClip::parse(json, SOURCE); }
	catch (const std::exception& e) { return e.what(); }
	return "";
}

/// 32フレームの技に、区間を1つ書いたもの
static Json withWindow(const char* window)
{
	return { { "frames", 32 }, { "windows", Json::array({ Json::parse(window) }) } };
}

/// ファイル名で始まり、expected を含むエラーになるか
static bool rejects(const Json& json, const std::string& expected)
{
	std::string error = errorOf(json);
	bool ok = error.find(SOURCE) == 0 && error.find(expected) != std::string::npos;
	if (!ok) std::cerr << "  got \"" << error << "\", expected \"" << expected << "\"" << std::endl;
	return ok;
}

// ---- ここから MotionSystem: 仮のプロジェクトの World を1歩ずつ進めて見る

/// 1歩に出たイベント1つ。名前は Entity の Name。hit は other に相手の名前が入る
struct Seen
{
	int step = 0;
	std::string self;
	std::string what; //START・ENTER・EXIT・END・HIT
	std::string motion;
	std::string window;
	std::string other;
	int frame = 0; //出た歩の、技を出した側のフレーム
};

static std::vector<Seen> seen;                                 //今見ている World で出た物
static int stepNumber = 0;
static std::function<void(World&)> beforeMotion, afterMotion; //MotionSystem の前と後ろで動く System の中身

static std::string nameOf(World& world, Entity e)
{
	return world.getComponentManager().getComponentArray<NameComponent>().getComponent(e).name;
}

static MotionComponent& motionOf(World& world, Entity e)
{
	return world.getComponentManager().getComponentArray<MotionComponent>().getComponent(e);
}

class BeforeMotionSystem : public ISystem
{
public:
	void initialize(World&) override {}
	void update(World& world, int, float) override { if (beforeMotion) beforeMotion(world); }
};

class AfterMotionSystem : public ISystem
{
public:
	void initialize(World&) override {}
	void update(World& world, int, float) override
	{
		static const char* const PHASES[] = { "START", "ENTER", "EXIT", "END" };
		stepNumber++;
		for (auto& m : world.event().motions())
			seen.push_back({ stepNumber, nameOf(world, m.self), PHASES[static_cast<int>(m.phase)], m.motion, m.window, "", motionOf(world, m.self).frame });
		for (auto& h : world.event().motionHits())
			seen.push_back({ stepNumber, nameOf(world, h.self), "HIT", h.motion, h.window, nameOf(world, h.other), motionOf(world, h.self).frame });
		if (afterMotion) afterMotion(world);
	}
};

static void resetSeen()
{
	seen.clear();
	stepNumber = 0;
	beforeMotion = nullptr;
	afterMotion = nullptr;
}

/// other に当たったフレームの並び
static std::vector<int> hitFrames(const std::string& other)
{
	std::vector<int> frames;
	for (auto& s : seen) if (s.what == "HIT" && s.other == other) frames.push_back(s.frame);
	return frames;
}

static int countOf(const std::string& what)
{
	return static_cast<int>(std::count_if(seen.begin(), seen.end(), [&](const Seen& s) { return s.what == what; }));
}

using Frames = std::vector<int>;

static Json entity(const char* name, float x, Json components = Json::object())
{
	components["Name"] = { { "name", name } };
	components["Transform"] = { { "position", { x, 0, 0 } }, { "scale", { 1, 1, 1 } } };
	return { { "components", components } };
}

/// 40x40 の的。技の箱は [100, 0, 50, 50] なので、x が 0 の攻める側なら x = 110 の的に当たる
static Json target(const char* name, float x, const char* tag = "TARGET")
{
	return entity(name, x, { { "EntityTag", { { "tags", { tag } } } }, { "Collision", { { "type", "BOX" }, { "size", { 40, 40, 0 } } } } });
}

static Json attacker(const char* name, float x = 0)
{
	return entity(name, x, {
		{ "Motion", { { "motions", {
			{ "slash", "motions/slash.json" }, { "double", "motions/double.json" }, { "first", "motions/first.json" },
			{ "plain", "motions/plain.json" }, { "long", "motions/long.json" }, { "broken", "motions/broken.json" } } }, { "mirrorX", 50 } } },
		{ "SpriteAnimation", { { "clips", { { "long", "animations/long.json" } } } } },
		{ "Renderer", { { "path", "images/a.png" }, { "enable", true } } } });
}

static Json sceneOf(std::vector<Json> entities)
{
	return { { "systems", { "BeforeMotionSystem", "CollisionSystem", "MotionSystem", "AfterMotionSystem", "SpriteAnimationSystem" } }, { "entities", entities }, { "ui", Json::array() } };
}

struct Sim
{
	InputState input;
	RenderQueue render;
	AudioQueue audio;
	ResourceStore resources;
	World world{ input, render, audio, resources };

	explicit Sim(const Json& scene) { world.initialize(scene, "test"); }
	~Sim() { world.release(); }
	void step() { render.clear(); world.update(1.0f / 60); }
	void steps(int n) { for (int i = 0; i < n; i++) step(); }
	Entity find(const std::string& name)
	{
		for (Entity e : world.getEntities()) if (nameOf(world, e) == name) return e;
		CHECK(!"the entity exists");
		return {};
	}
	MotionComponent& motion(const std::string& name = "a") { return motionOf(world, find(name)); }
	void play(const std::string& motion, const std::string& name = "a") { playMotion(world, find(name), motion); }
	std::vector<float> uv() { return world.getComponentManager().getComponentArray<RendererComponent>().getComponent(find("a")).uv; }
};

/// 途中の状態を保存して別の World に作り直す(エディタの巻き戻しと同じ手順)。keepSystems が false なら System の状態だけ捨てる
static std::unique_ptr<Sim> rewind(Sim& from, bool keepSystems = true)
{
	std::vector<Entity> order;
	Json saved = SceneLoader::save(from.world, &order);
	Json run = from.world.runState(order);
	if (!keepSystems) for (auto& s : run["systems"]) s = Json();
	auto to = std::make_unique<Sim>(saved);
	to->world.restoreRunState(run);
	return to;
}

/// assets の下に書く。エディタが「外で変わった」と必ず気づくように、更新時刻を毎回進める
static void writeFile(const std::filesystem::path& file, const Json& json)
{
	static int count = 0;
	std::filesystem::create_directories(file.parent_path());
	{ std::ofstream(file, std::ios::binary) << json.dump(2); }
	std::filesystem::last_write_time(file, std::filesystem::file_time_type::clock::now() + std::chrono::seconds(++count));
}

static Json slashJson(int from)
{
	return { { "frames", 32 }, { "windows", {
		{ { "name", "hit" }, { "from", from }, { "to", 11 }, { "box", { 100, 0, 50, 50 } }, { "tag", "PLAYER_ATTACK" } },
		{ { "name", "cancel" }, { "from", 22 }, { "to", 32 } } } } };
}

static Json projectJson(std::vector<std::string> tags)
{
	return { { "startScene", "Battle" }, { "tags", tags } };
}

static void testMotionSystem()
{
	namespace fs = std::filesystem;
	auto& db = AssetDatabase::getInstance();
	const fs::path image = db.resolve("images/UIFrame.png");
	const fs::path root = fs::temp_directory_path() / "gomi_motion_test";
	const fs::path assets = root / "assets";
	fs::remove_all(root);
	fs::create_directories(assets / "images");
	fs::copy_file(image, assets / "images" / "a.png");
	writeFile(root / "project.json", projectJson({ "PLAYER_ATTACK", "TARGET", "OTHER_ATTACK", "DECOY" }));
	writeFile(assets / "collision_rules.json", {
		{ "attack_target", { { "a", "PLAYER_ATTACK" }, { "b", "TARGET" }, { "kind", "TRIGGER" } } },
		{ "other_decoy", { { "a", "DECOY" }, { "b", "OTHER_ATTACK" }, { "kind", "TRIGGER" } } } });
	writeFile(assets / "motions/slash.json", slashJson(8));
	const Json box = { { "name", "hit" }, { "box", { 100, 0, 50, 50 } }, { "tag", "PLAYER_ATTACK" } };
	auto at = [&](int from, int to) { Json w = box; w["from"] = from; w["to"] = to; return w; };
	writeFile(assets / "motions/double.json", { { "frames", 24 }, { "windows", { at(8, 9), at(14, 15) } } });
	writeFile(assets / "motions/first.json", { { "frames", 10 }, { "windows", Json::array({ at(1, 3) }) } });
	writeFile(assets / "motions/plain.json", { { "frames", 20 } });
	writeFile(assets / "motions/long.json", { { "frames", 600 }, { "clip", "long" } });
	writeFile(assets / "motions/broken.json", { { "frames", 0 } });
	writeFile(assets / "animations/long.json", { { "sheet", "images/a.png" }, { "columns", 25 }, { "rows", 24 }, { "fps", 60 }, { "loop", false } });
	Project::getInstance().open(root);
	loadCollisionSettings(Project::getInstance().read());
	MotionClip::clearCache();
	AnimationClip::clearCache();
	const Json duel = sceneOf({ attacker("a"), target("right", 110), target("left", -45) });

	// 8〜11 の技: 7フレーム目は当たらず、8フレーム目に1回だけ。続く間は同じ的に当たらない。イベントは手順の順に出る
	{
		resetSeen();
		Sim s(duel);
		s.steps(3);
		CHECK(seen.empty() && isMotionFinished(s.world, s.find("a")));
		s.play("slash");
		CHECK(!isMotionFinished(s.world, s.find("a")) && s.motion().frame == 0);
		for (int f = 1; f <= 32; f++)
		{
			s.step();
			CHECK(s.motion().frame == f);
			CHECK(inMotionWindow(s.world, s.find("a"), "hit") == (f >= 8 && f <= 11));
			CHECK(inMotionWindow(s.world, s.find("a"), "cancel") == (f >= 22));
			if (f == 7) CHECK(countOf("HIT") == 0);
			if (f == 8) CHECK(countOf("HIT") == 1);
		}
		CHECK(hitFrames("right") == Frames{ 8 } && hitFrames("left").empty());
		CHECK(countOf("END") == 0);
		s.step();
		CHECK(s.motion().motion.empty() && s.motion().frame == 0 && isMotionFinished(s.world, s.find("a")));
		std::string order;
		for (auto& e : seen) order += e.what + ":" + e.window + "@" + std::to_string(e.step - 3) + " ";
		if (order != "START:@1 ENTER:hit@8 HIT:hit@8 EXIT:hit@12 ENTER:cancel@22 EXIT:cancel@33 END:@33 ") std::cerr << order << std::endl;
		CHECK(order == "START:@1 ENTER:hit@8 HIT:hit@8 EXIT:hit@12 ENTER:cancel@22 EXIT:cancel@33 END:@33 ");
	}
	// 同じ name の区間が2つ: 2回当たる
	{
		resetSeen();
		Sim s(duel);
		s.play("double");
		s.steps(30);
		CHECK((hitFrames("right") == Frames{ 8, 14 }));
	}
	// 途中へ巻き戻して流し直す(Entity の番号をずらしておく): どのフレームからでも、当たるフレームと後の状態が同じ
	for (int from = 1; from <= 14; from++)
	{
		resetSeen();
		Sim s(sceneOf({ target("dead", 9000), attacker("a"), target("right", 110), target("left", -45) }));
		s.world.destroyEntity(s.find("dead"));
		s.play("slash");
		s.steps(from);
		const size_t before = hitFrames("right").size();
		auto r = rewind(s);
		for (int i = 0; i < 40; i++)
		{
			s.step();
			r->step();
			CHECK(SceneLoader::save(s.world) == SceneLoader::save(r->world));
		}
		// 巻き戻す前に当てていれば増えず、まだなら元と流し直しで1回ずつ
		CHECK(hitFrames("right") == (before ? Frames{ 8 } : Frames{ 8, 8 }));
	}
	// 当て済みの相手を戻さないと、もう一度当たる(上が見ている物が効いている証拠)
	{
		resetSeen();
		Sim s(duel);
		s.play("slash");
		s.steps(9);
		auto r = rewind(s, false);
		r->steps(10);
		CHECK((hitFrames("right") == Frames{ 8, 10 }));
	}
	// flipX: 箱が mirrorX を軸に返り、反対側の的だけに当たる
	{
		resetSeen();
		Sim s(duel);
		s.motion().flipX = true;
		s.play("slash");
		s.steps(33);
		CHECK(hitFrames("left") == Frames{ 8 } && hitFrames("right").empty());
	}
	// 60fps の絵は 600 フレームずっとフレーム番号と同じコマ。paused の間はフレームも絵も進まない
	{
		resetSeen();
		Sim s(duel);
		s.play("long");
		const AnimationClip* clip = AnimationClip::load("animations/long.json");
		CHECK(clip && clip->frames.size() == 600);
		for (int f = 1; clip && f <= 600; f++)
		{
			s.step();
			const auto& uv = clip->frames[f - 1].uv;
			CHECK(s.motion().frame == f && (s.uv() == std::vector<float>(uv.begin(), uv.end())));
			if (f != 100) continue;
			s.motion().paused = true;
			s.steps(3);
			CHECK(s.motion().frame == 100 && (s.uv() == std::vector<float>(uv.begin(), uv.end())));
			s.motion().paused = false;
		}
		CHECK(countOf("START") == 1);
	}
	// 終わった次の歩に押す: 新しい技の1フレーム目は、前の技の32フレーム目の2歩後(空の歩が1回挟まる)
	{
		resetSeen();
		Sim s(duel);
		s.play("slash");
		s.steps(32);
		beforeMotion = [&](World& w) { if (isMotionFinished(w, s.find("a"))) s.play("double"); };
		s.step();
		CHECK(s.motion().motion.empty());
		s.step();
		CHECK(s.motion().motion == "double" && s.motion().frame == 1);
	}
	// cancel の区間の最後のフレームに次を出す: 次の歩が新しい技の1フレーム目
	{
		resetSeen();
		Sim s(duel);
		s.play("slash");
		s.steps(32);
		beforeMotion = [&](World& w) { if (inMotionWindow(w, s.find("a"), "cancel")) s.play("double"); };
		s.step();
		CHECK(s.motion().motion == "double" && s.motion().frame == 1 && countOf("END") == 0);
	}
	// hit の区間の中で替える: EXIT も END も出ず、START は前の System からなら同じ歩、後ろからなら次の歩
	for (bool before : { true, false })
	{
		resetSeen();
		Sim s(duel);
		s.play("slash");
		s.steps(8);
		CHECK(inMotionWindow(s.world, s.find("a"), "hit"));
		bool inHit = true;
		(before ? beforeMotion : afterMotion) = [&](World& w) { s.play("plain"); inHit = inMotionWindow(w, s.find("a"), "hit"); };
		s.step();
		beforeMotion = afterMotion = nullptr;
		CHECK(!inHit && countOf("START") == (before ? 2 : 1) && s.motion().frame == (before ? 1 : 0));
		s.step();
		CHECK(!seen.empty() && seen.back().what == "START" && seen.back().motion == "plain" && seen.back().step == (before ? 9 : 10));
		CHECK(!inMotionWindow(s.world, s.find("a"), "hit"));
		s.steps(10);
		CHECK(countOf("EXIT") == 0 && countOf("END") == 0);
	}
	// stopMotion も同じ: 何も出さずにやめる
	{
		resetSeen();
		Sim s(duel);
		s.play("slash");
		s.steps(9);
		stopMotion(s.world, s.find("a"));
		CHECK(isMotionFinished(s.world, s.find("a")) && s.motion().frame == 0);
		s.steps(5);
		CHECK(countOf("EXIT") == 0 && countOf("END") == 0);
	}
	// 1フレーム目から当たる技を、当てた直後に出し直す: もう一度当たる
	{
		resetSeen();
		Sim s(duel);
		s.play("first");
		s.step();
		s.play("first");
		s.step();
		CHECK((hitFrames("right") == Frames{ 1, 1 }));
	}
	// 箱が2体に重なる: 相手の Entity の順。先に作った Entity を消して並びを変えても、巻き戻しても同じ
	for (int mode = 0; mode < 3; mode++)
	{
		resetSeen();
		Sim s(sceneOf({ target("dead", 9000), attacker("a"), target("t1", 105), target("t2", 115) }));
		if (mode > 0) { s.world.destroyEntity(s.find("dead")); s.step(); }
		s.play("slash");
		s.steps(5);
		std::unique_ptr<Sim> r = mode == 2 ? rewind(s) : nullptr;
		(r ? *r : s).steps(10);
		std::vector<std::string> others;
		for (auto& e : seen) if (e.what == "HIT") others.push_back(e.other);
		CHECK((others == std::vector<std::string>{ "t1", "t2" }));
	}
	// 2体が同じ歩に出す: START は Entity の順(ComponentArray の並びが入れ替わっていても)
	{
		resetSeen();
		Sim s(sceneOf({ attacker("dead", 9000), attacker("a"), attacker("b", 500) }));
		s.world.destroyEntity(s.find("dead"));
		s.step();
		s.play("slash", "b");
		s.play("slash", "a");
		s.step();
		CHECK(seen.size() == 2 && seen[0].self == "a" && seen[1].self == "b" && seen[0].what == "START" && seen[1].what == "START");
	}
	// z の違う的には当たらず、同じ z なら当たる
	for (float z : { 5.0f, 0.0f })
	{
		resetSeen();
		Sim s(duel);
		s.world.getComponentManager().getComponentArray<TransformComponent>().getComponent(s.find("right")).position.z = z;
		s.play("slash");
		s.steps(33);
		CHECK(hitFrames("right") == (z == 0 ? Frames{ 8 } : Frames{}));
	}
	// 読めない技・知らない名前は流れない。流している技があれば今のまま
	{
		resetSeen();
		Sim s(duel);
		for (const char* name : { "broken", "nobody" })
		{
			s.play(name);
			s.step();
			CHECK(isMotionFinished(s.world, s.find("a")) && seen.empty());
		}
		playMotion(s.world, s.find("right"), "slash"); // Motion が無くても落ちない
		s.play("slash");
		s.steps(4);
		s.play("broken");
		CHECK(s.motion().motion == "slash" && s.motion().frame == 4);
	}
	// 流している技が読めなくなる: 次の歩で空に戻り、END は出ない
	{
		resetSeen();
		Sim s(duel);
		s.play("slash");
		s.steps(9);
		writeFile(assets / "motions/slash.json", { { "frames", 0 } });
		MotionClip::clearCache();
		CHECK(!inMotionWindow(s.world, s.find("a"), "hit"));
		s.step();
		CHECK(s.motion().motion.empty() && s.motion().frame == 0 && isMotionFinished(s.world, s.find("a")));
		CHECK(countOf("END") == 0 && countOf("EXIT") == 0);
		writeFile(assets / "motions/slash.json", slashJson(8));
		MotionClip::clearCache();
	}

	// ---- エディタ: 止めている間に直した JSON が、checkFiles の後の再生に効く
	{
		Json a = attacker("a");
		a["components"]["Motion"]["motion"] = "slash"; // 再生した1歩目から流れる
		// 的と同じ場所に、PLAYER_ATTACK とは組にならない DECOY を重ねる
		writeFile(assets / "scenes/Battle.json", sceneOf({ a, target("right", 110), target("decoy", 110, "DECOY") }));
		InputState input;
		RenderQueue render;
		AudioQueue audio;
		SceneEditor editor(input, render, audio);
		std::string error;
		CHECK(editor.open("Battle", error));
		CHECK(editor.checkFiles().changed.empty()); // 最初は覚えるだけ
		auto playOnce = [&] {
			resetSeen();
			editor.play();
			for (int i = 0; i < 20; i++) editor.update(1.0f / 60);
			editor.stop();
		};
		playOnce();
		CHECK(hitFrames("right") == Frames{ 8 } && hitFrames("decoy").empty());
		writeFile(assets / "motions/slash.json", slashJson(10));
		CHECK(editor.checkFiles().changed.size() == 1);
		playOnce();
		CHECK(hitFrames("right") == Frames{ 10 } && hitFrames("decoy").empty());
		// tags の並びを入れ替える(前の PLAYER_ATTACK のビットが OTHER_ATTACK になる)
		writeFile(root / "project.json", projectJson({ "OTHER_ATTACK", "DECOY", "PLAYER_ATTACK", "TARGET" }));
		CHECK(editor.checkFiles().error.empty());
		playOnce();
		CHECK(hitFrames("right") == Frames{ 10 } && hitFrames("decoy").empty());
	}
	resetSeen();
	std::error_code ec;
	fs::remove_all(root, ec);
}

int main()
{
	registerBuiltinComponents();
	registerBuiltinSystems();
	SystemRegistry::getInstance().add<BeforeMotionSystem>("BeforeMotionSystem");
	SystemRegistry::getInstance().add<AfterMotionSystem>("AfterMotionSystem");
	Project::getInstance().open(Project::findRoot(""));
	TagRegistry::getInstance().set({ "PLAYER_ATTACK", "ENEMY" });

	// 設計書の例がそのまま読める
	{
		MotionClip clip = MotionClip::parse(Json::parse(R"({
			"frames": 32, "clip": "slash",
			"windows": [
				{ "name": "hit", "from": 8, "to": 11, "box": [40, 8, 72, 24], "tag": "PLAYER_ATTACK" },
				{ "name": "cancel", "from": 22, "to": 32 }
			]
		})"), SOURCE);
		CHECK(clip.frames == 32 && clip.clip == "slash" && clip.windows.size() == 2);
		const MotionWindow& hit = clip.windows[0];
		CHECK(hit.range.name == "hit" && hit.range.from == 8 && hit.range.to == 11);
		CHECK(hit.box && *hit.box == (std::array<float, 4>{ 40, 8, 72, 24 }));
		CHECK(hit.tag == TagSet::of("PLAYER_ATTACK"));
		CHECK(!clip.windows[1].box && clip.windows[1].tag.empty());
		// 両端を含む
		CHECK(!inFrameWindow(hit.range, 7) && inFrameWindow(hit.range, 8) && inFrameWindow(hit.range, 11) && !inFrameWindow(hit.range, 12));
	}
	// clip と windows は省略できる。同じ名前を2回書いてよい。1フレームだけの区間と、最初・最後のフレームも書ける
	{
		MotionClip clip = MotionClip::parse(Json::parse(R"({ "frames": 1 })"), SOURCE);
		CHECK(clip.frames == 1 && clip.clip.empty() && clip.windows.empty());
		CHECK(errorOf(Json::parse(R"({ "frames": 9, "windows": [ { "name": "hit", "from": 1, "to": 1 }, { "name": "hit", "from": 9, "to": 9 } ] })")).empty());
	}
	// 区間の間違い
	CHECK(rejects(withWindow(R"({ "name": "hit", "from": 11, "to": 8 })"), "windows[0]"));
	CHECK(rejects(withWindow(R"({ "name": "hit", "from": 8, "to": 33 })"), "windows[0]"));
	CHECK(rejects(withWindow(R"({ "name": "hit", "from": 0, "to": 3 })"), "windows[0]"));
	CHECK(rejects(withWindow(R"({ "from": 8, "to": 11 })"), "\"name\""));
	CHECK(rejects(withWindow(R"({ "name": "hit", "to": 11 })"), "\"from\""));
	CHECK(rejects(withWindow(R"({ "name": "hit", "from": 8, "to": 11.5 })"), "\"to\""));
	CHECK(rejects(withWindow(R"("hit")"), "windows[0]"));
	CHECK(rejects(Json::parse(R"({ "frames": 32, "windows": { "name": "hit" } })"), "\"windows\""));
	// 知らない項目(技にも区間にも)
	CHECK(rejects(Json::parse(R"({ "frames": 32, "loop": true })"), "unknown key \"loop\""));
	CHECK(rejects(withWindow(R"({ "name": "hit", "from": 8, "to": 11, "damage": 3 })"), "unknown key \"damage\""));
	// 箱の間違い
	CHECK(rejects(withWindow(R"({ "name": "hit", "from": 8, "to": 11, "box": [40, 8, 72, 24] })"), "\"tag\""));
	CHECK(rejects(withWindow(R"({ "name": "hit", "from": 8, "to": 11, "tag": "PLAYER_ATTACK" })"), "\"box\""));
	CHECK(rejects(withWindow(R"({ "name": "hit", "from": 8, "to": 11, "box": [40, 8, -10, 24], "tag": "PLAYER_ATTACK" })"), "\"box\""));
	CHECK(rejects(withWindow(R"({ "name": "hit", "from": 8, "to": 11, "box": [40, 8, 72, 0], "tag": "PLAYER_ATTACK" })"), "\"box\""));
	CHECK(rejects(withWindow(R"({ "name": "hit", "from": 8, "to": 11, "box": [40, 8, 72], "tag": "PLAYER_ATTACK" })"), "\"box\""));
	CHECK(rejects(withWindow(R"({ "name": "hit", "from": 8, "to": 11, "box": [40, 8, "72", 24], "tag": "PLAYER_ATTACK" })"), "\"box\""));
	CHECK(rejects(withWindow(R"({ "name": "hit", "from": 8, "to": 11, "box": [40, 8, 72, 24], "tag": "NOBODY" })"), "NOBODY"));
	// 技そのものの間違い
	CHECK(rejects(Json::parse(R"({ "clip": "slash" })"), "\"frames\""));
	CHECK(rejects(Json::parse(R"({ "frames": 0 })"), "\"frames\""));
	CHECK(rejects(Json::parse(R"({ "frames": 32, "clip": 3 })"), "\"clip\""));
	CHECK(rejects(Json::parse("[]"), "expected an object"));

	// 読んだ結果を覚える。clearCache で読み直す。読めなければ nullptr で、それも覚える
	{
		auto& db = AssetDatabase::getInstance();
		const AssetID path = "motions/_motion_test.json";
		const std::filesystem::path folder = db.resolve(path).parent_path();
		const bool hadFolder = std::filesystem::exists(folder);
		db.writeJson(path, { { "frames", 10 } });
		const MotionClip* first = MotionClip::load(path);
		CHECK(first && first->frames == 10);
		db.writeJson(path, { { "frames", 20 } });
		CHECK(MotionClip::load(path) == first && first->frames == 10);
		MotionClip::clearCache();
		const MotionClip* second = MotionClip::load(path);
		CHECK(second && second->frames == 20);
		db.writeJson(path, { { "frames", 0 } });
		MotionClip::clearCache();
		CHECK(MotionClip::load(path) == nullptr);
		db.writeJson(path, { { "frames", 30 } });
		CHECK(MotionClip::load(path) == nullptr);
		MotionClip::clearCache();
		CHECK(MotionClip::load(path) != nullptr);
		std::filesystem::remove(db.resolve(path));
		if (!hadFolder) std::filesystem::remove(folder);
		MotionClip::clearCache();
		CHECK(MotionClip::load(path) == nullptr); // ファイルが無くても落ちない
	}

	// イベントは出た順に受け取り、歩の終わりに消える
	{
		WorldEventBus bus;
		const Entity a{ 0, 0 }, b{ 1, 0 };
		bus.emit(MotionEvent{ b, "slash", "", MotionPhase::START });
		bus.emit(MotionEvent{ a, "slam", "", MotionPhase::START });
		bus.emit(MotionEvent{ b, "slash", "hit", MotionPhase::ENTER });
		bus.emit(MotionHitEvent{ b, a, "slash", "hit" });
		CHECK(bus.motions().size() == 3 && bus.motions()[0].self == b && bus.motions()[1].self == a);
		CHECK(bus.motionsOf(b).size() == 2 && bus.motionsOf(b)[1].phase == MotionPhase::ENTER && bus.motionsOf(b)[1].window == "hit");
		CHECK(bus.motionsOf(Entity{ 5, 0 }).empty());
		CHECK(bus.motionHits().size() == 1 && bus.motionHits()[0].self == b && bus.motionHits()[0].other == a && bus.motionHits()[0].window == "hit");
		bus.clearEvents();
		CHECK(bus.motions().empty() && bus.motionsOf(b).empty() && bus.motionHits().empty());
	}

	testMotionSystem();

	if (failures == 0) std::cout << "MotionTest: all passed" << std::endl;
	return failures == 0 ? 0 : 1;
}
