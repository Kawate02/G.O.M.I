// モーションの部品(技の JSON の読み込み・覚え・WorldEventBus のイベント)のテスト。
// 見本のプロジェクト(samples/Demo)の assets を使う。失敗したら行番号を出して 1 を返す
#include "MotionClip.h"
#include "MotionEvent.h"
#include "Project.h"
#include "World.h"
#include <filesystem>
#include <iostream>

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

int main()
{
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

	if (failures == 0) std::cout << "MotionTest: all passed" << std::endl;
	return failures == 0 ? 0 : 1;
}
