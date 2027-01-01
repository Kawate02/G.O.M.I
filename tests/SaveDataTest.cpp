// セーブ(SaveData)・project.json の name・--save-dir のテスト。最後に本体とエディタの exe で、再生がセーブのフォルダに触らないことを見る。
// 失敗したら行番号を出して 1 を返す
#include "SaveData.h"
#include "AssetDatabase.h"
#include "DebugOptions.h"
#include "GameModule.h"
#include "Project.h"
#include "ResourceRegistry.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::cerr << "FAIL line " << __LINE__ << ": " #cond << std::endl; failures++; } } while (0)

/// <summary>貫通する側の見本(花を残す)</summary>
struct TestGarden
{
	std::vector<Vec2> flowers;
	int day = 0;
	std::string owner;
};

/// <summary>もう1つの型の見本。hp は後から足した項目のつもり</summary>
struct TestHero
{
	int gold = 0;
	int hp = 10;
};

static fs::path utf8Path(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }

static void writeText(const fs::path& path, const std::string& text)
{
	fs::create_directories(path.parent_path());
	std::ofstream(path, std::ios::binary) << text;
}

static std::string readText(const fs::path& path)
{
	std::ifstream in(path, std::ios::binary);
	std::ostringstream text;
	text << in.rdbuf();
	return text.str();
}

/// <summary>フォルダの中の全部のファイルの名前と中身</summary>
static std::map<std::string, std::string> contents(const fs::path& dir)
{
	std::map<std::string, std::string> files;
	if (!fs::exists(dir)) return files;
	for (auto& entry : fs::recursive_directory_iterator(dir))
	{
		if (entry.is_regular_file()) files[fs::relative(entry.path(), dir).generic_string()] = readText(entry.path());
	}
	return files;
}

template <typename F>
static std::string messageOf(F&& call)
{
	try { call(); }
	catch (const std::exception& ex) { return ex.what(); }
	return {};
}

template <typename F>
static bool invalidArgument(F&& call)
{
	try { call(); }
	catch (const std::invalid_argument&) { return true; }
	catch (...) {}
	return false;
}

static const char* INITIAL = R"({ "TestGarden": { "day": 1, "owner": "nobody" }, "TestHero": { "gold": 5, "hp": 30 } })";

static void plant(ResourceStore& resources)
{
	auto& garden = resources.get<TestGarden>();
	garden.flowers = { Vec2(12.5f, 40), Vec2(-3, 7) };
	garden.day = 12;
	garden.owner = "花子";
	resources.get<TestHero>().gold = 99;
}

static bool isPlanted(ResourceStore& resources)
{
	auto& garden = resources.get<TestGarden>();
	return garden.flowers.size() == 2 && garden.flowers[0].x == 12.5f && garden.flowers[0].y == 40 && garden.flowers[1].x == -3 && garden.flowers[1].y == 7
		&& garden.day == 12 && garden.owner == "花子" && resources.get<TestHero>().gold == 99;
}

static bool isInitial(ResourceStore& resources)
{
	auto& garden = resources.get<TestGarden>();
	auto& hero = resources.get<TestHero>();
	return garden.flowers.empty() && garden.day == 1 && garden.owner == "nobody" && hero.gold == 5 && hero.hp == 30;
}

static void testFiles(const fs::path& root)
{
	auto& save = SaveData::getInstance();
	const fs::path dir = root / "files";
	const fs::path file = dir / "save.json";
	save.setDir(dir);

	// 無い時: None で初期値
	{
		ResourceStore resources;
		plant(resources);
		CHECK(!save.exists());
		CHECK(save.load(resources) == SaveLoadResult::None);
		CHECK(isInitial(resources));
		CHECK(contents(dir).empty());
	}
	// 花を2つ残してセーブ → 起動し直した(別の置き場)つもりで読む → 同じ場所に2つ。参照は生きたまま
	{
		ResourceStore resources;
		plant(resources);
		CHECK(save.save(resources));
		CHECK(save.exists());
		CHECK(contents(dir).size() == 1); // .tmp を残さない
		const Json j = Json::parse(readText(file));
		CHECK(j.at("format") == 1 && j.at("engine").is_string() && j.at("resources").at("TestGarden").at("day") == 12);

		ResourceStore again;
		auto& garden = again.get<TestGarden>();
		CHECK(save.load(again) == SaveLoadResult::Loaded);
		CHECK(isPlanted(again));
		CHECK(&again.get<TestGarden>() == &garden && garden.day == 12);
	}
	// slot は別々。上書き・消す
	{
		ResourceStore resources;
		plant(resources);
		CHECK(save.save(resources, "slot_2-b"));
		resources.get<TestGarden>().day = 13;
		CHECK(save.save(resources, "slot_2-b"));
		CHECK(Json::parse(readText(dir / "slot_2-b.json")).at("resources").at("TestGarden").at("day") == 13);
		CHECK(Json::parse(readText(file)).at("resources").at("TestGarden").at("day") == 12);
		save.erase("slot_2-b");
		CHECK(!save.exists("slot_2-b") && save.exists());
		save.erase("slot_2-b"); // 無い物を消しても何も起きない
	}
	// 使えない slot は4つとも std::invalid_argument(メモリだけの間も同じ)
	for (bool memory : { false, true })
	{
		save.setMemoryOnly(memory);
		ResourceStore resources;
		for (const std::string& slot : { std::string("../x"), std::string(), std::string("a.b"), std::string("花"), std::string("a b"), std::string(65, 'a') })
		{
			CHECK(invalidArgument([&] { save.save(resources, slot); }));
			CHECK(invalidArgument([&] { save.load(resources, slot); }));
			CHECK(invalidArgument([&] { save.exists(slot); }));
			CHECK(invalidArgument([&] { save.erase(slot); }));
		}
		CHECK(!save.exists(std::string(64, 'a')));
		save.setMemoryOnly(false);
	}
	// 項目の足りない古いセーブ・知らない名前: 合う項目だけ戻し、残りは resources.json の値
	{
		writeText(file, R"({ "format": 1, "engine": "0.0.1", "resources": { "TestHero": { "gold": 7, "oldField": 1 }, "Gone": { "a": 1 } } })");
		ResourceStore resources;
		plant(resources);
		CHECK(save.load(resources) == SaveLoadResult::Loaded);
		CHECK(resources.get<TestHero>().gold == 7 && resources.get<TestHero>().hp == 30);
		CHECK(resources.get<TestGarden>().day == 1 && resources.get<TestGarden>().flowers.empty());
	}
	// 型の合わない項目: その項目だけ resources.json の値
	{
		writeText(file, R"({ "format": 1, "engine": "0.0.1", "resources": { "TestHero": { "gold": "many", "hp": 3 }, "TestGarden": { "day": 8 } } })");
		ResourceStore resources;
		CHECK(save.load(resources) == SaveLoadResult::Loaded);
		CHECK(resources.get<TestHero>().gold == 5 && resources.get<TestHero>().hp == 3 && resources.get<TestGarden>().day == 8);
	}
	// 書けない所(置き場の名前のファイルがある): false で、元の物は残る
	{
		writeText(root / "blocked", "file");
		save.setDir(root / "blocked");
		ResourceStore resources;
		CHECK(!save.save(resources));
		CHECK(readText(root / "blocked") == "file");
		save.setDir(dir);
	}
}

static void testBroken(const fs::path& root)
{
	auto& save = SaveData::getInstance();
	const fs::path dir = root / "broken";
	const fs::path file = dir / "save.json";
	save.setDir(dir);

	ResourceStore source;
	plant(source);
	CHECK(save.save(source));
	const std::string whole = readText(file);
	const std::string cut = whole.substr(0, whole.size() / 2);

	// 途中で切れたセーブ: Broken・初期値・名前を変えて残す
	writeText(file, cut);
	ResourceStore resources;
	plant(resources);
	CHECK(save.load(resources) == SaveLoadResult::Broken);
	CHECK(isInitial(resources));
	CHECK(!save.exists());
	CHECK(readText(dir / "save.broken.json") == cut);

	// 2回目は別の番号に残し、前の控えは変えない。format が新しい・形が違うのも Broken
	int number = 2;
	for (const char* text : { R"({ "format": 2, "engine": "9.0.0", "resources": {} })", R"([1, 2])", "", R"({ "format": 1 })", R"({ "resources": {} })",
		R"({ "format": "1", "resources": {} })", R"({ "format": 1, "resources": [] })", R"({ "format": 0, "resources": {} })" })
	{
		writeText(file, text);
		plant(resources);
		CHECK(save.load(resources) == SaveLoadResult::Broken);
		CHECK(isInitial(resources));
		CHECK(!fs::exists(file));
		const fs::path kept = dir / ("save.broken." + std::to_string(number++) + ".json");
		CHECK(fs::exists(kept) && readText(kept) == text);
	}
	CHECK(readText(dir / "save.broken.json") == cut);
	// 99 まで埋まったら 99 に上書きする
	for (; number <= 99; number++) writeText(dir / ("save.broken." + std::to_string(number) + ".json"), "old");
	writeText(file, "last");
	CHECK(save.load(resources) == SaveLoadResult::Broken);
	CHECK(readText(dir / "save.broken.99.json") == "last" && readText(dir / "save.broken.98.json") == "old" && !fs::exists(file));

	// 名前を変えられない(他で開いている)間は、save が壊れたファイルを上書きしない。erase でも消さない
	writeText(dir / "held.json", cut);
	{
		std::ifstream holder(dir / "held.json");
		CHECK(save.load(resources, "held") == SaveLoadResult::Broken);
		CHECK(isInitial(resources));
		CHECK(!save.save(resources, "held"));
		save.erase("held");
		CHECK(readText(dir / "held.json") == cut);
		CHECK(!fs::exists(dir / "held.broken.json"));
		CHECK(save.save(resources, "other")); // 他の slot は書ける
	}
	// 閉じた後の save は、先に名前を変えてから書く
	CHECK(save.save(resources, "held"));
	CHECK(readText(dir / "held.broken.json") == cut);
	CHECK(save.load(resources, "held") == SaveLoadResult::Loaded);

	// resources.json の間違い: ファイル名付きの例外で、値もセーブのファイルも変わらない(無事なセーブでも壊れたセーブでも)
	auto& db = AssetDatabase::getInstance();
	const fs::path initial = db.resolve(ResourceStore::INITIAL_FILE);
	for (const std::string& text : { whole, cut })
	{
		writeText(file, text);
		const auto before = contents(dir);
		plant(resources);
		writeText(initial, R"({ "TestHero": { "gold": "bad" } })");
		CHECK(messageOf([&] { save.load(resources); }).find("resources.json: ") == 0);
		CHECK(isPlanted(resources));
		CHECK(contents(dir) == before);
		writeText(initial, INITIAL);
	}
}

static void testMemoryOnly(const fs::path& root)
{
	auto& save = SaveData::getInstance();
	const fs::path dir = root / "memory";
	save.setDir(dir);
	ResourceStore resources;
	plant(resources);
	CHECK(save.save(resources));
	const auto before = contents(dir);
	CHECK(before.size() == 1);

	// 本物があっても無い所から始まる
	CHECK(!save.isMemoryOnly());
	save.setMemoryOnly(true);
	CHECK(save.isMemoryOnly());
	CHECK(!save.exists());
	CHECK(save.load(resources) == SaveLoadResult::None && isInitial(resources));
	// save → load で戻る
	resources.get<TestGarden>().day = 3;
	CHECK(save.save(resources) && save.exists());
	resources.get<TestGarden>().day = 4;
	CHECK(save.load(resources) == SaveLoadResult::Loaded && resources.get<TestGarden>().day == 3);
	// 取り出す → 別の値で save → 戻す → 最初の値
	const Json state = save.memoryState();
	resources.get<TestGarden>().day = 5;
	CHECK(save.save(resources));
	save.restoreMemoryState(state);
	CHECK(save.load(resources) == SaveLoadResult::Loaded && resources.get<TestGarden>().day == 3);
	// 同じ値を渡しても中身は残る
	save.setMemoryOnly(true);
	CHECK(save.exists());
	// erase・clearMemory で消える
	save.erase();
	CHECK(!save.exists());
	CHECK(save.save(resources) && save.exists());
	save.clearMemory();
	CHECK(!save.exists());
	// 切り替えると空になり、本物は元のまま
	CHECK(save.save(resources));
	save.setMemoryOnly(false);
	CHECK(!save.isMemoryOnly());
	CHECK(contents(dir) == before);
	save.setMemoryOnly(true);
	CHECK(!save.exists());
	save.setMemoryOnly(false);
	CHECK(save.load(resources) == SaveLoadResult::Loaded && isPlanted(resources));
}

static void testProjectName(const fs::path& root)
{
	auto& save = SaveData::getInstance();
	auto& project = Project::getInstance();
	const fs::path local = root / "local"; //本物の %LOCALAPPDATA% には書かない
	_wputenv_s(L"LOCALAPPDATA", local.c_str());
	const fs::path folder = root / utf8Path("プロジェクト");
	writeText(folder / "assets/resources.json", INITIAL);
	auto openWith = [&](const std::string& json) { writeText(folder / "project.json", json); project.open(folder); };
	auto quoted = [](const std::string& name) { return Json{ { "name", name } }.dump(); };

	for (const std::string& name : { std::string("../x"), std::string("A:B"), std::string(), std::string("a\\b"), std::string("a\nb"), std::string("a\x7f"), std::string(" a"), std::string("a "),
		std::string(".a"), std::string("a."), std::string("."), std::string(".."), std::string("con"), std::string("NUL"), std::string("COM1"), std::string("lpt9.txt"), std::string(65, 'a') })
	{
		CHECK(messageOf([&] { openWith(quoted(name)); }).find("project.json: name: ") == 0);
		CHECK(messageOf([&] { project.name(); }).find("project.json: name: ") == 0);
	}
	CHECK(messageOf([&] { openWith(R"({ "name": 3 })"); }).find("project.json: name: ") == 0);

	// 日本語の名前(64文字まで)はそのままフォルダ名になる
	std::string longName;
	for (int i = 0; i < 64; i++) longName += "花";
	CHECK(messageOf([&] { openWith(quoted(longName)); }).empty());
	save.setDir({});
	ResourceStore resources;
	CHECK(messageOf([&] { openWith(quoted("花の輪 2")); }).empty());
	CHECK(project.name() == "花の輪 2");
	plant(resources);
	CHECK(save.save(resources));
	CHECK(fs::exists(local / "GOMI" / utf8Path("花の輪 2") / "save.json"));
	CHECK(save.load(resources) == SaveLoadResult::Loaded && isPlanted(resources));

	// name が無ければフォルダ名を使い、1回だけ知らせる
	const fs::path unnamed = root / "no-name";
	writeText(unnamed / "assets/resources.json", INITIAL);
	writeText(unnamed / "project.json", "{}");
	project.open(unnamed);
	CHECK(project.name().empty());
	std::ostringstream log;
	auto* previous = std::cerr.rdbuf(log.rdbuf());
	const bool saved = save.save(resources) && save.exists() && save.load(resources) == SaveLoadResult::Loaded;
	std::cerr.rdbuf(previous);
	CHECK(saved && fs::exists(local / "GOMI/no-name/save.json"));
	const std::string text = log.str();
	CHECK(text.find("project.json") != std::string::npos && std::count(text.begin(), text.end(), '\n') == 1);
	// ひな形になる見本には name を書かない(ランチャーで作ったゲームが全部同じ置き場になるため)
	project.open(Project::findRoot(""));
	CHECK(!project.read().contains("name"));
}

static void testOption()
{
	DebugOptions options;
	CHECK(!options.parse(std::vector<std::string>{ "exe", "--save-dir", "C:/tmp/セーブ" }));
	CHECK(options.saveDir == utf8Path("C:/tmp/セーブ"));
	CHECK(DebugOptions().parse(std::vector<std::string>{ "exe", "--save-dir", "" }).has_value());
	CHECK(DebugOptions().parse(std::vector<std::string>{ "exe", "--save-dir" }).has_value());
}

/// <summary>exe を動かし、終了コードと出力(標準出力と標準エラー)を返す</summary>
static int runExe(const std::string& exe, const std::string& args, const fs::path& log)
{
	const std::string command = "\"\"" + (GameModule::exeDir() / exe).string() + "\" " + args + " > \"" + log.string() + "\" 2>&1\"";
	return std::system(command.c_str());
}

// 本体の --record・--replay と、エディタの再現テストの間は、ゲームが save を呼んでもセーブのフォルダが変わらない
static void testProcesses(const fs::path& root)
{
	const fs::path sample = utf8Path(GOMI_SAVE_SAMPLE_DIR);
	const fs::path project = root / "project";
	for (const char* part : { "project.json", "assets", "game" }) { fs::create_directories(project); fs::copy(sample / part, project / part, fs::copy_options::recursive); }
	fs::create_directories(project / "build/bin");
	fs::copy_file(sample / "build/bin/GomiGame.dll", project / "build/bin/GomiGame.dll");
	_putenv_s("GOMI_HIDDEN", "1");

	const fs::path saves = root / "saves";
	const std::string common = "--project \"" + project.string() + "\" --save-dir \"" + saves.string() + "\" ";
	// 普通に起動すると書く(下の「変わらない」が、ゲームが書いていないせいではないことを見る)
	CHECK(runExe("GomiEngine.exe", common + "--frames 60 --no-wait", root / "play.txt") == 0);
	CHECK(fs::exists(saves / "save.json"));
	// セーブのファイルには omitDefault の項目も全部書く
	CHECK(Json::parse(readText(saves / "save.json")).at("resources").at("Tally") == Json::parse(R"({ "saves": 1, "goal": 3 })"));

	// 花が1つの別のセーブを置く。再生がこれを読めば花の数が変わる
	writeText(saves / "save.json", R"({ "format": 1, "engine": "0.0.1", "resources": { "Garden": { "day": 5, "age": 100, "flowers": [[9, 9]] } } })");
	const auto before = contents(saves);
	const fs::path record = project / "tests/replays/garden.json";
	fs::create_directories(record.parent_path());
	const std::string recordArg = "\"" + record.string() + "\"";
	CHECK(runExe("GomiEngine.exe", common + "--frames 130 --no-wait --record " + recordArg, root / "record.txt") == 0);
	CHECK(contents(saves) == before);
	// セーブする前(30)と後(130)を確認点にする
	Json recorded = Json::parse(readText(record));
	recorded["checkpoints"] = { 30, 130 };
	writeText(record, recorded.dump(1));
	const std::string replay = common + "--no-wait --replay " + recordArg;
	CHECK(runExe("GomiEngine.exe", replay + " --replay-update", root / "update.txt") == 0);
	CHECK(contents(saves) == before);
	CHECK(runExe("GomiEngine.exe", replay, root / "replay.txt") == 0);
	CHECK(contents(saves) == before);
	// 基準の最後の状態は、本物のセーブ(花1つ)でなく、初めから植えた花2つ
	// 確認点の状態には、omitDefault だけの型(Tally)は初期値のままの間は出ず、変わった項目だけ出る
	bool planted = false, omitted = false, tallied = false;
	for (auto& entry : fs::recursive_directory_iterator(project / "tests/replays/garden"))
	{
		if (entry.path().extension() != ".json") continue;
		const Json state = Json::parse(readText(entry.path()));
		if (state.at("frame") == 30) omitted = state.at("resources").contains("Garden") && !state.at("resources").contains("Tally");
		if (state.at("frame") != 130) continue;
		tallied = state.at("resources").at("Tally") == Json::parse(R"({ "saves": 1 })");
		const Json& garden = state.at("resources").at("Garden");
		planted = garden.at("day") == 12 && garden.at("flowers").size() == 2;
	}
	CHECK(planted);
	CHECK(omitted && tallied);

	// エディタ: 流す → 途中(60フレーム目。セーブの後)へ戻す → 頭の方へ戻して最初から流し直す → 止める
	const std::string editorArgs = common + "--world Garden --frames 395 --command 5:replay.run=garden --command 155:replay.seek=60 --command 165:play.pause --command 245:replay.seek=10 --command 260:play.pause";
	CHECK(runExe("GomiEditor.exe", editorArgs, root / "editor.txt") == 0);
	CHECK(contents(saves) == before);
	const std::string log = readText(root / "editor.txt");
	CHECK(log.find("DIFFERS") == std::string::npos);
	int passed = 0; //最後まで流れて基準と一致した回数
	for (size_t at = log.find("frame 130 ok"); at != std::string::npos; at = log.find("frame 130 ok", at + 1)) passed++;
	CHECK(passed == 3);
	if (failures) std::cerr << log << std::endl;

	// 無いシーンを指す記録(始められずに戻る)
	Json missing = recorded;
	missing["scene"] = "Missing";
	writeText(project / "tests/replays/missing.json", missing.dump(1));

	// エディタ: 記録を止めた後・再現テストを止めた後の普通の ▶ は本物のセーブの続きから(初めからだと50歩目にセーブして、本物を上書きする)
	for (const char* commands : { "--command 5:replay.record --command 40:play.toggle --command 60:play.toggle",
		"--command 5:replay.run=garden --command 40:play.toggle --command 60:play.toggle", "--command 5:replay.run=missing --command 60:play.toggle" })
	{
		CHECK(runExe("GomiEditor.exe", common + "--world Garden --frames 180 " + commands, root / "after.txt") == 0);
		CHECK(contents(saves) == before);
	}
	CHECK(readText(root / "after.txt").find("再現テストのシーンを開けませんでした") != std::string::npos);
	// エディタ: 再現テストが最後まで流れて止まっている時に始めた記録にも、操作が残る
	CHECK(runExe("GomiEditor.exe", common + "--world Garden --frames 210 --command 5:replay.run=garden --command 150:replay.record --command 190:play.toggle", root / "record_after.txt") == 0);
	const std::string recordLog = readText(root / "record_after.txt");
	CHECK(recordLog.find("操作の記録を始めました") != std::string::npos && recordLog.find("操作の記録を終えました(40 フレーム)") != std::string::npos);
	if (failures) std::cerr << recordLog << std::endl;
}

int main()
{
	const fs::path root = GameModule::exeDir() / "save-test";
	fs::remove_all(root);
	writeText(root / "assets" / ResourceStore::INITIAL_FILE, INITIAL);
	AssetDatabase::getInstance().setRoot(root / "assets");
	ResourceRegistry::getInstance().add<TestGarden>("TestGarden").field("flowers", &TestGarden::flowers).field("day", &TestGarden::day).field("owner", &TestGarden::owner);
	ResourceRegistry::getInstance().add<TestHero>("TestHero").field("gold", &TestHero::gold).field("hp", &TestHero::hp);

	try
	{
		testFiles(root);
		testBroken(root);
		testMemoryOnly(root);
		testProjectName(root);
		testOption();
		testProcesses(root);
	}
	catch (const std::exception& e)
	{
		std::cerr << "FAIL: unexpected exception: " << e.what() << std::endl;
		failures++;
	}
	if (failures == 0) std::cout << "SaveDataTest: OK" << std::endl;
	return failures ? 1 : 0;
}
