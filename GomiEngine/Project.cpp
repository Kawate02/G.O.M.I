#include "Project.h"
#include "AssetDatabase.h"
#include "GameModule.h"

#include <fstream>
#include <iostream>
#include <stdexcept>

namespace fs = std::filesystem;

namespace
{
	//name はセーブの置き場のフォルダ名になる。使えない名前なら理由の例外、無ければ空
	std::string checkedName(const Json& project)
	{
		auto it = project.find("name");
		if (it == project.end()) return {};
		auto fail = [](const std::string& reason) { throw std::runtime_error(std::string(Project::FILE_NAME) + ": name: " + reason); };
		if (!it->is_string()) fail("expected a string");
		const std::string name = it->get<std::string>();
		if (name.empty()) fail("must not be empty");
		size_t length = 0; //文字の数(UTF-8 の続きのバイトは数えない)
		for (unsigned char c : name)
		{
			if ((c & 0xC0) != 0x80) length++;
			if (c < 0x20 || c == 0x7F) fail("must not contain control characters");
		}
		if (length > 64) fail("must be 64 characters or less");
		if (name.find_first_of("\\/:*?\"<>|") != std::string::npos) fail("must not contain \\ / : * ? \" < > |");
		if (name.front() == ' ' || name.front() == '.' || name.back() == ' ' || name.back() == '.') fail("must not start or end with a space or '.'");
		//Windows の予約の名前(拡張子を付けても同じ)
		std::string base = name.substr(0, name.find('.'));
		base.erase(base.find_last_not_of(' ') + 1);
		for (char& c : base) c = static_cast<char>(c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c);
		const bool numbered = base.size() == 4 && (base.rfind("COM", 0) == 0 || base.rfind("LPT", 0) == 0) && base[3] >= '0' && base[3] <= '9';
		if (numbered || base == "CON" || base == "PRN" || base == "AUX" || base == "NUL") fail("\"" + name + "\" is a reserved name on Windows");
		return name;
	}
}

Project& Project::getInstance()
{
	static Project instance;
	return instance;
}

fs::path Project::findRoot(const std::string& requested)
{
	if (!requested.empty()) return fs::absolute(fs::path(std::u8string(requested.begin(), requested.end()))); //起動オプションは UTF-8(DebugOptions が読み直す)
	std::error_code ec;
	auto besideExe = GameModule::exeDir();
	if (fs::is_regular_file(besideExe / FILE_NAME, ec)) return besideExe;
#ifdef GOMI_DEFAULT_PROJECT_DIR
	const std::string dir = GOMI_DEFAULT_PROJECT_DIR; //UTF-8(/utf-8 で作る)
	return fs::path(std::u8string(dir.begin(), dir.end()));
#else
	return fs::current_path();
#endif
}

void Project::open(const fs::path& folder)
{
	root = folder;
	std::error_code ec;
	if (!fs::is_regular_file(file(), ec)) std::cerr << "project.json not found: " << file().string() << std::endl;
	AssetDatabase::getInstance().setRoot(assetsDir());
	//壊れた project.json は startScene を読む所で知らせるので、ここでは name の間違いだけを出す
	Json json;
	try { json = read(); }
	catch (const std::exception&) { return; }
	checkedName(json);
}

Json Project::read() const
{
	std::error_code ec;
	if (!fs::is_regular_file(file(), ec)) return Json::object();
	std::ifstream in(file());
	try
	{
		return Json::parse(in);
	}
	catch (const std::exception& e)
	{
		throw std::runtime_error(std::string(FILE_NAME) + ": " + e.what());
	}
}

std::string Project::name() const
{
	return checkedName(read());
}

std::string Project::engineVersion() const
{
	//壊れた project.json は startScene を読む所で知らせるので、ここでは無いのと同じに扱う
	Json json;
	try { json = read(); }
	catch (const std::exception&) { return {}; }
	auto it = json.find("engine");
	return it != json.end() && it->is_string() ? it->get<std::string>() : std::string();
}
