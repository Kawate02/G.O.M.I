// 見本のボス戦(samples/Demo の Boss シーンと game/BossFightSystem.cpp)のテスト。GomiGame.dll を読み、画面なしの World を1歩ずつ進める。
// 技の数字(assets/motions/)は試遊で変わるので、区間のフレームは JSON から読んで使う。失敗したら行番号を出して 1 を返す
#include "CollisionRule.h"
#include "ComponentRegistry.h"
#include "GameModule.h"
#include "MotionClip.h"
#include "MotionComponent.h"
#include "NameComponent.h"
#include "Project.h"
#include "SaveData.h"
#include "SceneLoader.h"
#include "SystemRegistry.h"
#include "World.h"
#include "WorldManager.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>

namespace fs = std::filesystem;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::cerr << "FAIL line " << __LINE__ << ": " #cond << std::endl; failures++; } } while (0)
#define CHECK_EQ(a, b) do { auto va = (a); auto vb = (b); if (!(va == vb)) { std::cerr << "FAIL line " << __LINE__ << ": " #a " = " << Json(va).dump() << ", expected " << Json(vb).dump() << std::endl; failures++; } } while (0)

static const InputKey ATTACK = InputKey::KEY_J, DODGE = InputKey::KEY_K, PARRY = InputKey::KEY_L;
static const InputKey LEFT = InputKey::KEY_A, RIGHT = InputKey::KEY_D;

struct Sim
{
	InputState input;
	RenderQueue render;
	AudioQueue audio;
	ResourceStore resources;
	std::unique_ptr<World> world;

	explicit Sim(const Json& scene)
	{
		SaveData::getInstance().clearMemory(); //セーブが無い所から始める(main で メモリだけにしてある)
		resources.resetToInitial();
		world = std::make_unique<World>(input, render, audio, resources);
		world->initialize(scene, "test");
	}
	~Sim() { world->release(); }
	/// keys を押した状態で1歩進める(押した瞬間は前の歩で押していない時だけ)
	void step(std::initializer_list<InputKey> keys = {})
	{
		std::copy(std::begin(input.key), std::end(input.key), std::begin(input.deltakey));
		std::fill(std::begin(input.key), std::end(input.key), char(0));
		for (InputKey k : keys) input.key[static_cast<int>(k)] = 1;
		render.clear();
		world->update(1.0f / 60);
	}
	void steps(int n) { for (int i = 0; i < n; i++) step(); }
	/// 技のフレームが f になるまで進める
	void until(int f) { for (int i = 0; i < 200 && frame() != f; i++) step(); CHECK_EQ(frame(), f); }
	Json of(const std::string& name)
	{
		for (auto& e : world->getEntities())
		{
			Json c = SceneLoader::componentsOf(*world, e);
			if (c.contains("Name") && c["Name"]["name"] == name) return c;
		}
		return Json();
	}
	/// 毎歩見る物は JSON にせず直に読む(of は全部の Component を JSON にするので遅い)
	const MotionComponent& motionOf(const std::string& name)
	{
		auto& cm = world->getComponentManager();
		for (auto& e : world->getEntities())
			if (cm.getComponentArray<NameComponent>().hasComponent(e) && cm.getComponentArray<NameComponent>().getComponent(e).name == name)
				return cm.getComponentArray<MotionComponent>().getComponent(e);
		throw std::runtime_error("no entity " + name);
	}
	int hp() { return of("boss")["Boss"]["hp"].get<int>(); }
	int fighterHp() { return resources.save()["BossRun"]["hp"].get<int>(); }
	int parries() { return resources.save()["BossRun"]["parries"].get<int>(); }
	int loop() { return resources.save()["BossLoop"]["loop"].get<int>(); }
	std::string bossMotion() { return motionOf("boss").motion; }
	int bossFrame() { return motionOf("boss").frame; }
	int frame() { return motionOf("player").frame; }
	std::string motion() { return motionOf("player").motion; }
	float x() { return of("player")["Transform"]["position"][0].get<float>(); }
};

static const MotionClip& clip(const std::string& name) { return *MotionClip::load("motions/" + name + ".json"); }

static FrameWindow windowOf(const std::string& motion, const std::string& window)
{
	for (auto& w : clip(motion).windows) if (w.range.name == window) return w.range;
	std::cerr << "FAIL: " << motion << " has no window " << window << std::endl;
	failures++;
	return {};
}

/// 自機を、攻撃の箱が右向きでボスに届く所(reach が false なら届かない所)に置いたシーン
static Json placed(Json scene, bool reach)
{
	float boss = 0;
	for (auto& e : scene["entities"]) if (e["components"]["Name"]["name"] == "boss") boss = e["components"]["Transform"]["position"][0].get<float>();
	float box = 0, width = 0;
	for (auto& w : clip("attack").windows) if (w.box) { box = (*w.box)[0]; width = (*w.box)[2]; }
	for (auto& e : scene["entities"]) if (e["components"]["Name"]["name"] == "player")
		e["components"]["Transform"]["position"][0] = boss - box - width + (reach ? width / 2 : -10);
	return scene;
}

static Json& componentsOf(Json& scene, const std::string& name)
{
	for (auto& e : scene["entities"]) if (e["components"]["Name"]["name"] == name) return e["components"];
	throw std::runtime_error("no entity " + name);
}

/// 自機をボスのすぐ隣(左か右)に置き、回避しても動かないシーン。ボスは attack だけを繰り返す。当たるかどうかが、区間の中かどうかだけで決まる
static Json facing(Json scene, const std::string& attack, bool rightSide)
{
	Json& boss = componentsOf(scene, "boss");
	Json& player = componentsOf(scene, "player");
	boss["Boss"]["attacks"] = Json::array({ attack });
	const float x = boss["Transform"]["position"][0].get<float>();
	player["Transform"]["position"][0] = rightSide ? x + boss["Collision"]["size"][0].get<float>() + 10 : x - player["Collision"]["size"][0].get<float>() - 10;
	player["Fighter"]["dodgeSpeed"] = 0;
	return scene;
}

/// ボスの技が当たり始めるフレームで、自機の技がちょうど at フレーム目になるように key を押し、当たり始めた歩まで進める
static void meet(Sim& s, const std::string& attack, InputKey key, int at)
{
	const int hit = windowOf("boss_" + attack, "hit").from;
	const int press = hit - at + 1; //押した歩に1フレーム目になる
	CHECK(press > 1);
	const int hp = s.fighterHp();
	for (int i = 0; i < 500 && s.bossFrame() != press - 1; i++) s.step();
	s.step({ key });
	while (s.bossFrame() < hit - 1) s.step();
	if (s.bossFrame() == hit - 1)
	{
		CHECK_EQ(s.fighterHp(), hp); //当たり始める前の歩では減っていない
		s.step();
	}
	CHECK_EQ(s.bossFrame(), hit);
	CHECK_EQ(s.frame(), at);
}

// ボスの技を、回避・受け流しの区間の中と外で受ける
static void testBossAttacks(Json scene)
{
	const int initial = AssetDatabase::getInstance().readJson(ResourceStore::INITIAL_FILE)["BossRun"]["hp"].get<int>();
	const int damage = componentsOf(scene, "boss")["Boss"]["attackDamage"].get<int>();
	CHECK(damage > 0 && initial > damage);
	const FrameWindow evade = windowOf("dodge", "evade"), parry = windowOf("parry", "parry");
	for (const std::string attack : { "swing", "stab" }) for (bool rightSide : { false, true })
	{
		const Json beside = facing(scene, attack, rightSide);
		const int hit = windowOf("boss_" + attack, "hit").from, frames = clip("boss_" + attack).frames;
		{ // 何もしない → 当たり始めた歩に1回だけ減る。次の技でもう1回減る
			Sim s(beside);
			for (int i = 0; i < 500 && s.bossFrame() < hit - 1; i++) s.step();
			CHECK_EQ(s.bossMotion(), attack);
			CHECK_EQ(s.fighterHp(), initial);
			s.step();
			CHECK_EQ(s.fighterHp(), initial - damage);
			s.steps(frames - hit);
			CHECK_EQ(s.fighterHp(), initial - damage);
			CHECK_EQ(s.parries(), 0);
			CHECK_EQ(s.hp(), componentsOf(scene, "boss")["Boss"]["hp"].get<int>()); //ボスは自分の技で減らない
		}
		// 検証: 回避の区間の中でボスの当たりを受ける → 自機の HP は減らない。区間の外で受ける → 減る
		for (int at = 1; at <= clip("dodge").frames; at++)
		{
			Sim s(beside);
			meet(s, attack, DODGE, at);
			const bool inside = at >= evade.from && at <= evade.to;
			CHECK_EQ(s.fighterHp(), inside ? initial : initial - damage);
			s.steps(frames - hit); //捨てた当たりは、同じ振りの後のフレームでも減らない
			CHECK_EQ(s.fighterHp(), inside ? initial : initial - damage);
			CHECK_EQ(s.parries(), 0);
		}
		// 検証: 受け流しの区間の中でボスの当たりを受ける → 自機の HP は減らず、受け流した回数が 1 増える
		for (int at = 1; at <= clip("parry").frames; at++)
		{
			Sim s(beside);
			meet(s, attack, PARRY, at);
			s.steps(frames - hit);
			const bool inside = at >= parry.from && at <= parry.to;
			CHECK_EQ(s.fighterHp(), inside ? initial : initial - damage);
			CHECK_EQ(s.parries(), inside ? 1 : 0);
		}
	}
	{ // 2つの技を順に出す。倒れたボスは技を出さない
		Json both = scene;
		Sim s(both);
		std::vector<std::string> seen;
		for (int i = 0; i < 600; i++)
		{
			s.step();
			const std::string now = s.bossMotion();
			if (!now.empty() && (seen.empty() || seen.back() != now)) seen.push_back(now);
		}
		CHECK(seen.size() >= 3 && seen[0] != seen[1] && seen[2] == seen[0]);
		componentsOf(both, "boss")["Boss"]["hp"] = 1;
		both = placed(both, true);
		Sim down(both);
		down.step({ ATTACK });
		down.steps(clip("attack").frames);
		CHECK_EQ(down.hp(), 0);
		for (int i = 0; i < 300; i++) { down.step(); CHECK_EQ(down.bossMotion(), std::string()); }
		CHECK_EQ(down.fighterHp(), initial);
	}
}

/// シーンの切り替えまで見るための、WorldManager で動かす見本
struct Game
{
	InputState input;
	RenderQueue render;
	AudioQueue audio;
	ResourceStore resources;
	WorldManager worlds{ input, render, audio, resources };

	Game() { resources.resetToInitial(); worlds.initialize("Boss"); }
	~Game() { worlds.getWorld().release(); }
	void step(std::initializer_list<InputKey> keys = {})
	{
		std::copy(std::begin(input.key), std::end(input.key), std::begin(input.deltakey));
		std::fill(std::begin(input.key), std::end(input.key), char(0));
		for (InputKey k : keys) input.key[static_cast<int>(k)] = 1;
		render.clear();
		worlds.update(1.0f / 60);
	}
	Json value(const std::string& type) { return resources.save()[type]; }
	Json entities()
	{
		Json all = Json::array();
		for (auto& e : worlds.getWorld().getEntities()) all.push_back(SceneLoader::componentsOf(worlds.getWorld(), e));
		return all;
	}
};

// 検証: 自機の HP が 0 になる → 周回で消える型は resources.json の値に戻り、周回の数は 1 増えたまま、シーンが頭から始まる
static void testLoop(const fs::path& root)
{
	auto& save = SaveData::getInstance();
	save.setMemoryOnly(false);
	const fs::path saves = root / "loop-saves";
	save.setDir(saves);
	const Json initial = AssetDatabase::getInstance().readJson(ResourceStore::INITIAL_FILE);
	int loop = 0;
	{
		Game g;
		loop = g.value("BossLoop")["loop"].get<int>();
		const Json run = g.value("BossRun");
		CHECK_EQ(run["hp"], initial["BossRun"]["hp"]);
		g.step();
		const Json first = g.entities(); //1歩目の World。切り替わった歩と比べる
		for (int i = 0; i < 52; i++) g.step({ RIGHT }); //ボスの技が2つとも届く所へ
		g.step({ PARRY }); //受け流した回数も戻ることを見るため、当たるまで受け流しを繰り返す
		int builds = g.worlds.getWorldBuildCount(), lowest = run["hp"].get<int>();
		bool parried = false;
		for (int i = 0; i < 5000 && g.worlds.getWorldBuildCount() == builds; i++)
		{
			CHECK(!save.exists() || g.value("BossLoop")["loop"].get<int>() == loop + 1); //倒れるまでは書かない
			g.step(!parried && i % 2 ? std::initializer_list<InputKey>{ PARRY } : std::initializer_list<InputKey>{});
			parried = parried || g.value("BossRun")["parries"].get<int>() > 0;
			lowest = std::min(lowest, g.value("BossRun")["hp"].get<int>());
		}
		CHECK(parried);
		CHECK_EQ(g.worlds.getWorldBuildCount(), builds + 1);
		CHECK_EQ(g.worlds.getCurrentScene(), std::string("Boss"));
		CHECK_EQ(lowest, 1); //0 になった歩に戻すので、外から見えるのは 1 まで
		CHECK_EQ(g.value("BossRun"), run);
		CHECK_EQ(g.value("BossLoop")["loop"].get<int>(), loop + 1);
		CHECK_EQ(g.entities(), first); //ボスの HP・位置・技のフレームが頭と同じ
		CHECK(save.exists());
		g.step();
		CHECK_EQ(g.value("BossLoop")["loop"].get<int>(), loop + 1); //作り直した World がセーブを読み直しても、数えすぎない
	}
	{ // 起動し直すと、セーブした周回の数から続く。自機の HP は頭から
		Game g;
		g.step();
		CHECK_EQ(g.value("BossLoop")["loop"].get<int>(), loop + 1);
		CHECK_EQ(g.value("BossRun")["hp"], initial["BossRun"]["hp"]);
	}
	save.erase();
	{ // セーブが無ければ最初の周から
		Game g;
		g.step();
		CHECK_EQ(g.value("BossLoop")["loop"].get<int>(), loop);
	}
	save.setDir({});
	save.setMemoryOnly(true);
}

static std::string readText(const fs::path& path)
{
	std::ifstream in(path, std::ios::binary);
	return std::string(std::istreambuf_iterator<char>(in), {});
}

static int runExe(const std::string& exe, const std::string& args, const fs::path& log)
{
	const std::string command = "\"\"" + (GameModule::exeDir() / exe).string() + "\" " + args + " > \"" + log.string() + "\" 2>&1\"";
	return std::system(command.c_str());
}

// 見本の記録 boss.json を本体で2回、エディタで1回流す。セーブを1つ置いたフォルダを渡しても、結果は同じでフォルダの中身も変わらない
static void testReplay(const fs::path& root)
{
	const fs::path sample(GOMI_DEMO_DIR), project = root / "project", saves = root / "saves";
	fs::create_directories(project);
	for (const char* part : { "project.json", "assets", "game", "tests" }) fs::copy(sample / part, project / part, fs::copy_options::recursive);
	fs::create_directories(project / "build/bin");
	fs::copy_file(sample / "build/bin/GomiGame.dll", project / "build/bin/GomiGame.dll");
	fs::create_directories(saves);
	const std::string before = R"({ "format": 1, "engine": "0.0.1", "resources": { "BossLoop": { "loop": 7 } } })";
	std::ofstream(saves / "save.json", std::ios::binary) << before;
	auto untouched = [&] { return std::distance(fs::directory_iterator(saves), fs::directory_iterator()) == 1 && readText(saves / "save.json") == before; };
	_putenv_s("GOMI_HIDDEN", "1");

	const fs::path record = project / "tests/replays/boss.json";
	const Json replay = Json::parse(readText(record));
	const int last = replay.at("length").get<int>();
	CHECK_EQ(replay.at("checkpoints").back().get<int>(), last);
	const std::string common = "--project \"" + project.string() + "\" --save-dir \"" + saves.string() + "\" ";
	// 検証: 同じ記録を2回流す → 最後の確認点が一致する(同じ勝ち負け)
	char name[32];
	std::snprintf(name, sizeof(name), "%05d.json", last);
	std::string states[2];
	for (int i = 0; i < 2; i++)
	{
		const fs::path out = root / ("out" + std::to_string(i)), log = root / ("engine" + std::to_string(i) + ".txt");
		CHECK_EQ(runExe("GomiEngine.exe", common + "--no-wait --replay \"" + record.string() + "\" --replay-out \"" + out.string() + "\"", log), 0);
		for (auto& entry : fs::recursive_directory_iterator(out)) if (entry.path().filename() == name) states[i] = readText(entry.path());
		CHECK(untouched());
	}
	CHECK(!states[0].empty());
	CHECK(states[0] == states[1]);
	if (!states[0].empty())
	{ // 1周目で倒れ、2周目でボスを倒した所で終わる
		const Json state = Json::parse(states[0]);
		CHECK_EQ(state.at("resources").at("BossLoop").at("loop").get<int>(), 2);
		CHECK(state.at("resources").at("BossRun").at("parries").get<int>() >= 1);
		bool won = false;
		for (auto& e : state.at("world").at("entities")) if (e.at("components").contains("Boss")) won = e["components"]["Boss"]["hp"] == 0;
		CHECK(won);
	}
	// 検証(エディタの画面): 本体と同じ基準と一致し、フォルダの中身が流す前と同じ
	const fs::path log = root / "editor.txt";
	CHECK_EQ(runExe("GomiEditor.exe", common + "--world Boss --frames 200 --command 5:replay.run=boss --command 8:replay.seek=" + std::to_string(last), log), 0);
	const std::string text = readText(log);
	CHECK(text.find("DIFFERS") == std::string::npos);
	CHECK(text.find("frame " + std::to_string(last) + " ok") != std::string::npos);
	CHECK(untouched());
	if (failures) std::cerr << text << readText(root / "engine0.txt") << std::endl;
}

int main(int argc, char** argv)
{
	const bool replayOnly = argc > 1 && std::string(argv[1]) == "--replay"; //exe を起動する分は別のテストにして、並べて流せるようにする
	registerBuiltinComponents();
	registerBuiltinSystems();
	Project::getInstance().open(GOMI_DEMO_DIR);
	loadCollisionSettings(Project::getInstance().read());
	GameModule module;
	std::string error;
	if (!module.load(Project::getInstance().buildDir() / "bin" / "GomiGame.dll", error)) { std::cerr << error << std::endl; return 1; }
	const fs::path root = GameModule::exeDir() / (replayOnly ? "boss-replay-test" : "boss-test");
	fs::remove_all(root);
	fs::create_directories(root);
	SaveData::getInstance().setMemoryOnly(true); //本物のセーブに触らない
	try
	{
		// 検証: samples/Demo/project.json に name が無い(ひな形なので、書くと作ったゲームのセーブの置き場が全部同じになる)
		CHECK(!Project::getInstance().read().contains("name"));
		if (replayOnly)
		{
			testReplay(root);
			if (failures == 0) std::cout << "BossSampleTest --replay: OK" << std::endl;
			return failures ? 1 : 0;
		}
		const Json scene = AssetDatabase::getInstance().readJson(SceneLoader::scenePath("Boss"));
		const Json near = placed(scene, true), far = placed(scene, false);
		const int cancelFrom = windowOf("attack", "cancel").from;
		const int hitFrom = windowOf("attack", "hit").from;

		// 検証: 攻撃の cancel の区間より前に攻撃を押す → 新しい技は出ない(どのフレームで押しても。回避・受け流しも同じ)
		for (InputKey key : { ATTACK, DODGE, PARRY }) for (int at = 1; at < cancelFrom; at++)
		{
			Sim s(near);
			s.step({ ATTACK });
			CHECK_EQ(s.frame(), 1); //押した歩に1フレーム目になる
			if (at == 1) s.step(); //同じキーを続けて押した事にしない
			while (s.frame() < at) s.step();
			const int before = s.frame();
			s.step({ key });
			CHECK_EQ(s.motion(), std::string("attack"));
			CHECK_EQ(s.frame(), before + 1);
		}
		// cancel の区間に入ったら、3つとも出し直せる
		for (auto& [key, name] : { std::pair<InputKey, std::string>{ ATTACK, "attack" }, { DODGE, "dodge" }, { PARRY, "parry" } })
		{
			Sim s(near);
			s.step({ ATTACK });
			s.until(cancelFrom);
			s.step({ key });
			CHECK_EQ(s.motion(), name);
			CHECK_EQ(s.frame(), 1);
		}

		{ // 検証: 攻撃の hit の区間で的に重なる → 的の HP が1回ぶんだけ減る
			Sim s(near);
			const int hp = s.hp();
			const int damage = s.of("player")["Fighter"]["attackDamage"].get<int>();
			CHECK(damage > 0);
			s.step({ ATTACK });
			s.until(hitFrom - 1);
			CHECK_EQ(s.hp(), hp);
			s.step();
			CHECK_EQ(s.hp(), hp - damage);
			while (!s.motion().empty()) { s.step(); CHECK_EQ(s.hp(), hp - damage); }
			s.step({ ATTACK }); //もう一度振れば、もう1回ぶん減る
			s.steps(clip("attack").frames);
			CHECK_EQ(s.hp(), hp - 2 * damage);
		}
		{ // 届かない所・反対向き・回避・受け流しでは減らない
			Sim s(far);
			const int hp = s.hp();
			s.step({ ATTACK });
			s.steps(clip("attack").frames + 1);
			CHECK_EQ(s.hp(), hp);
			Sim back(near);
			back.step({ LEFT });
			back.step({ ATTACK });
			back.steps(clip("attack").frames + 1);
			CHECK_EQ(back.hp(), hp);
			for (InputKey key : { DODGE, PARRY })
			{
				Sim other(near);
				other.step({ key });
				other.steps(40);
				CHECK_EQ(other.hp(), hp);
			}
		}
		{ // HP は 0 より下にならない
			Json weak = near;
			for (auto& e : weak["entities"]) if (e["components"]["Name"]["name"] == "boss") e["components"]["Boss"]["hp"] = 1;
			for (auto& e : weak["entities"]) if (e["components"]["Name"]["name"] == "player") e["components"]["Fighter"]["attackDamage"] = 5;
			Sim s(weak);
			s.step({ ATTACK });
			s.steps(clip("attack").frames);
			CHECK_EQ(s.hp(), 0);
		}
		{ // 回避は向いている側へ move の区間の分だけ進み、受け流しは動かない。技の間は歩けない
			const FrameWindow move = windowOf("dodge", "move");
			windowOf("dodge", "evade");
			windowOf("parry", "parry");
			Sim s(scene);
			const float speed = s.of("player")["Fighter"]["dodgeSpeed"].get<float>();
			const float length = speed / 60 * (move.to - move.from + 1);
			const float start = s.x();
			s.step({ DODGE });
			for (int i = 0; i < clip("dodge").frames; i++) s.step({ LEFT });
			CHECK(std::abs(s.x() - (start + length)) < 0.01f);
			Sim left(scene);
			left.step({ LEFT, DODGE }); //向きと同時に押す
			left.steps(clip("dodge").frames);
			CHECK(std::abs(left.x() - (start - length)) < 0.01f);
			Sim parry(scene);
			parry.step({ PARRY });
			for (int i = 0; i < clip("parry").frames; i++) parry.step({ RIGHT });
			CHECK_EQ(parry.x(), start);
		}
		{ // 歩く。画面の端で止まる
			Sim s(scene);
			const float start = s.x();
			s.step({ RIGHT });
			CHECK(s.x() > start);
			for (int i = 0; i < 400; i++) s.step({ RIGHT });
			CHECK_EQ(s.x(), s.of("player")["Fighter"]["maxX"].get<float>());
			for (int i = 0; i < 400; i++) s.step({ LEFT });
			CHECK_EQ(s.x(), s.of("player")["Fighter"]["minX"].get<float>());
		}
		testBossAttacks(scene);
		testLoop(root);
	}
	catch (const std::exception& e) { std::cerr << "FAIL: " << e.what() << std::endl; failures++; }
	if (failures == 0) std::cout << "BossSampleTest: OK" << std::endl;
	return failures ? 1 : 0;
}
