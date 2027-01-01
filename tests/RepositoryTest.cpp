// リポジトリに置いた物どうしの決まりのテスト。失敗したら行番号を出して 1 を返す
// - 録画の手順(recording.json)と録画用のスクリプト(tests/recordings/*.py)が、消したファイル・見本を指していない
// - エンジン(GomiEngine/)に、意味を game/ が決める言葉が入っていない(docs/loop-action.md の共通の決まり1)
#include "JsonConvert.h"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <regex>
#include <string>

namespace fs = std::filesystem;

static int failures = 0;
static const fs::path REPO = GOMI_REPO_DIR;

static void fail(const std::string& message)
{
	std::cerr << "FAIL: " << message << std::endl;
	failures++;
}

static std::string readText(const fs::path& file)
{
	std::ifstream in(file, std::ios::binary);
	return { std::istreambuf_iterator<char>(in), {} };
}

// 検証: recording.json が指す走りのファイルが全部ある(ビルドで作る build/ の下は除く。手順が無い時は何もしない)
static void testRecordingFiles()
{
	const fs::path file = REPO / "recording.json";
	if (!fs::exists(file)) return;
	const Json steps = Json::parse(readText(file));
	for (const Json& run : steps.at("runs"))
	{
		for (const char* key : { "program", "file" })
		{
			const std::string path = run.value(key, "");
			if (!path.empty() && path.rfind("build/", 0) != 0 && !fs::exists(REPO / path)) fail("recording.json: no file " + path);
		}
	}
}

// 録画用のスクリプトが、無くなった見本(samples/<名前>)を指していない
static void testRecordingScripts()
{
	const std::regex sample("samples/[A-Za-z0-9_]+");
	for (const auto& entry : fs::directory_iterator(REPO / "tests/recordings"))
	{
		if (entry.path().extension() != ".py") continue;
		const std::string text = readText(entry.path());
		for (std::sregex_iterator it(text.begin(), text.end(), sample), end; it != end; ++it)
			if (!fs::exists(REPO / it->str())) fail(entry.path().filename().string() + ": no sample " + it->str());
	}
}

// 検証: GomiEngine/ に「無敵・受け流し・周回」が出てこない(コメントも)
static void testEngineWords()
{
	int files = 0;
	for (const auto& entry : fs::recursive_directory_iterator(REPO / "GomiEngine"))
	{
		const fs::path extension = entry.path().extension();
		if (extension != ".h" && extension != ".cpp") continue;
		files++;
		const std::string text = readText(entry.path());
		for (const char* word : { "無敵", "受け流し", "周回" })
			if (text.find(word) != std::string::npos) fail(entry.path().filename().string() + ": " + word);
	}
	if (files == 0) fail("GomiEngine: no source files");
}

int main()
{
	testRecordingFiles();
	testRecordingScripts();
	testEngineWords();
	if (failures == 0) std::cout << "RepositoryTest: OK" << std::endl;
	return failures == 0 ? 0 : 1;
}
