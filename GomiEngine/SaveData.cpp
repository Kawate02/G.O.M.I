#include "SaveData.h"
#include "GomiVersion.h"
#include "Project.h"
#include "ResourceRegistry.h"

#include <fstream>
#include <iostream>
#include <optional>
#include <stdexcept>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shlobj.h>
#endif

namespace fs = std::filesystem;

namespace
{
	const int MAX_BROKEN_FILES = 99;

	void checkSlot(const std::string& slot)
	{
		const char* usable = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-";
		if (slot.empty() || slot.size() > 64 || slot.find_first_not_of(usable) != std::string::npos)
			throw std::invalid_argument("save slot \"" + slot + "\": use 1-64 letters, digits, '_' or '-'");
	}

	//セーブの形が合っていれば resources の部分、違えば nullptr
	const Json* resourcesOf(const Json& file)
	{
		if (!file.is_object()) return nullptr;
		auto format = file.find("format");
		auto resources = file.find("resources");
		if (format == file.end() || !format->is_number_integer() || resources == file.end() || !resources->is_object()) return nullptr;
		const auto number = format->get<long long>();
		return number >= 1 && number <= SaveData::FORMAT ? &*resources : nullptr;
	}

	//読めない・JSON でなければ空(呼んだ側で名前を変えるので、ここで閉じておく)
	std::optional<Json> readFile(const fs::path& path)
	{
		std::ifstream in(path, std::ios::binary);
		if (!in) return std::nullopt;
		try { return Json::parse(in); }
		catch (const std::exception&) { return std::nullopt; }
	}

	fs::path localAppData()
	{
		wchar_t buffer[MAX_PATH];
		const DWORD length = GetEnvironmentVariableW(L"LOCALAPPDATA", buffer, MAX_PATH);
		if (length > 0 && length < MAX_PATH) return buffer;
		PWSTR raw = nullptr;
		fs::path path;
		if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &raw))) path = raw;
		CoTaskMemFree(raw);
		if (path.empty()) throw std::runtime_error("cannot find the local app data folder");
		return path;
	}
}

SaveData& SaveData::getInstance()
{
	static SaveData instance;
	return instance;
}

const fs::path& SaveData::dir() const
{
	if (!customDir.empty()) return customDir;
	const auto& project = Project::getInstance();
	if (defaultDir.empty() || defaultRoot != project.getRoot())
	{
		std::string name = project.name();
		fs::path folder(std::u8string(name.begin(), name.end()));
		if (name.empty())
		{
			fs::path root = fs::absolute(project.getRoot()).lexically_normal();
			if (!root.has_filename()) root = root.parent_path(); //末尾が / の時
			folder = root.filename();
			std::cerr << "project.json に name が無いので、セーブの置き場にフォルダ名を使います(フォルダの名前を変えるとセーブが無いことになります)" << std::endl;
		}
		defaultDir = localAppData() / "GOMI" / folder;
		defaultRoot = project.getRoot();
	}
	return defaultDir;
}

fs::path SaveData::file(const std::string& slot) const
{
	return dir() / (slot + ".json");
}

//壊れたファイルを空いている番号の名前に変える。変えられなければ覚えておき、save で上書きしない
bool SaveData::setAside(const fs::path& path, const std::string& slot)
{
	std::error_code ec;
	if (!fs::exists(path, ec) && !ec)
	{
		brokenFiles.erase(path);
		return true;
	}
	fs::path kept;
	for (int i = 1; i <= MAX_BROKEN_FILES; i++)
	{
		kept = path.parent_path() / (slot + ".broken" + (i > 1 ? "." + std::to_string(i) : "") + ".json");
		if (!fs::exists(kept, ec) && !ec) break;
	}
	fs::rename(path, kept, ec);
	if (ec)
	{
		brokenFiles.insert(path);
		std::cerr << "壊れたセーブの名前を変えられませんでした(" << slot << "): " << ec.message() << std::endl;
		return false;
	}
	brokenFiles.erase(path);
	return true;
}

bool SaveData::save(ResourceStore& resources, const std::string& slot)
{
	checkSlot(slot);
	Json data = { { "format", FORMAT }, { "engine", GOMI_VERSION }, { "resources", resources.save() } };
	std::string text;
	try { text = data.dump(2); }
	catch (const std::exception& e) //UTF-8 でない文字列が入っている
	{
		std::cerr << "セーブできませんでした(" << slot << "): " << e.what() << std::endl;
		return false;
	}
	if (memoryOnly)
	{
		memory[slot] = std::move(data);
		return true;
	}

	const fs::path path = file(slot);
	if (brokenFiles.count(path) && !setAside(path, slot)) return false;
	std::error_code ec;
	fs::create_directories(path.parent_path(), ec);
	//別の名前に書き終えてから入れ替える(途中で切れても元のファイルが残る)
	fs::path temporary = path;
	temporary += ".tmp";
	std::ofstream out(temporary, std::ios::binary);
	out << text << "\n";
	out.close();
	const bool written = !out.fail();
	if (written) fs::rename(temporary, path, ec);
	if (written && !ec) return true;
	std::cerr << "セーブできませんでした(" << slot << "): " << (written ? ec.message() : "ファイルに書けません") << std::endl;
	fs::remove(temporary, ec);
	return false;
}

SaveLoadResult SaveData::load(ResourceStore& resources, const std::string& slot)
{
	checkSlot(slot);
	if (!exists(slot))
	{
		resources.resetToInitial();
		return SaveLoadResult::None;
	}
	std::optional<Json> data;
	if (memoryOnly) data = memory.at(slot);
	else data = readFile(file(slot));
	if (const Json* saved = data ? resourcesOf(*data) : nullptr)
	{
		resources.resetToInitialWith(*saved);
		return SaveLoadResult::Loaded;
	}
	resources.resetToInitial(); //resources.json の間違いの例外は、セーブのファイルに触る前に出す
	if (memoryOnly) memory.erase(slot);
	else setAside(file(slot), slot);
	return SaveLoadResult::Broken;
}

bool SaveData::exists(const std::string& slot) const
{
	checkSlot(slot);
	if (memoryOnly) return memory.contains(slot);
	std::error_code ec;
	return fs::exists(file(slot), ec);
}

void SaveData::erase(const std::string& slot)
{
	checkSlot(slot);
	if (memoryOnly)
	{
		memory.erase(slot);
		return;
	}
	const fs::path path = file(slot);
	if (brokenFiles.count(path))
	{
		setAside(path, slot);
		return;
	}
	std::error_code ec;
	fs::remove(path, ec);
	if (ec) std::cerr << "セーブを消せませんでした(" << slot << "): " << ec.message() << std::endl;
}

void SaveData::setDir(const fs::path& dir)
{
	customDir = dir;
}

void SaveData::setMemoryOnly(bool on)
{
	if (memoryOnly == on) return;
	memoryOnly = on;
	clearMemory();
}

void SaveData::clearMemory()
{
	memory = Json::object();
}

void SaveData::restoreMemoryState(const Json& state)
{
	memory = state.is_object() ? state : Json::object();
}
