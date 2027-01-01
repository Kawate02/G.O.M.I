#include "MotionClip.h"

#include <map>
#include <memory>
#include <set>

static void checkKeys(const Json& json, const std::set<std::string>& known, const std::string& source)
{
	if (!json.is_object()) throw std::runtime_error(source + ": expected an object");
	for (auto& [key, v] : json.items())
	{
		if (!known.count(key)) throw std::runtime_error(source + ": unknown key \"" + key + "\"");
	}
}

static std::array<float, 4> readBox(const Json& json, const std::string& source)
{
	if (!json.is_array() || json.size() != 4) throw std::runtime_error(source + ": \"box\" must be 4 numbers [x, y, width, height]");
	std::array<float, 4> box;
	for (size_t i = 0; i < box.size(); i++)
	{
		if (!json[i].is_number()) throw std::runtime_error(source + ": \"box\" must be 4 numbers [x, y, width, height]");
		box[i] = json[i].get<float>();
	}
	//幅が負の箱は調べるマスが1つも無くなり、黙って当たらなくなる
	if (box[2] <= 0 || box[3] <= 0) throw std::runtime_error(source + ": \"box\" width and height must be greater than 0");
	return box;
}

MotionClip MotionClip::parse(const Json& json, const std::string& source)
{
	checkKeys(json, { "frames", "clip", "windows" }, source);
	MotionClip motion;
	if (!json.contains("frames") || !json["frames"].is_number_integer() || json["frames"].get<int>() < 1)
	{
		throw std::runtime_error(source + ": \"frames\" must be an integer of 1 or more");
	}
	motion.frames = json["frames"].get<int>();
	if (json.contains("clip"))
	{
		if (!json["clip"].is_string()) throw std::runtime_error(source + ": \"clip\" must be a string");
		motion.clip = json["clip"].get<std::string>();
	}
	if (!json.contains("windows")) return motion;

	const Json& list = json["windows"];
	std::vector<FrameWindow> ranges = parseFrameWindows(list, motion.frames, source);
	for (size_t i = 0; i < ranges.size(); i++)
	{
		const std::string where = source + ": windows[" + std::to_string(i) + "]";
		checkKeys(list[i], { "name", "from", "to", "box", "tag" }, where);
		MotionWindow window;
		window.range = std::move(ranges[i]);
		if (list[i].contains("box"))
		{
			window.box = readBox(list[i]["box"], where);
			if (!list[i].contains("tag") || !list[i]["tag"].is_string()) throw std::runtime_error(where + ": \"box\" needs \"tag\" (a tag name)");
			const std::string name = list[i]["tag"].get<std::string>();
			auto tag = TagRegistry::getInstance().find(name);
			if (!tag) throw std::runtime_error(where + ": unknown tag \"" + name + "\" (add it to \"tags\" in project.json)");
			window.tag = *tag;
		}
		else if (list[i].contains("tag")) throw std::runtime_error(where + ": \"tag\" is only for \"box\"");
		motion.windows.push_back(std::move(window));
	}
	return motion;
}

namespace
{
	// 読めなかったパスも覚えて(nullptr)、毎フレーム読み直さない。実体を GomiCore に置くので DLL をまたいで1つになる
	std::map<AssetID, std::unique_ptr<MotionClip>>& cache()
	{
		static std::map<AssetID, std::unique_ptr<MotionClip>> instance;
		return instance;
	}
}

const MotionClip* MotionClip::load(const AssetID& path)
{
	auto it = cache().find(path);
	if (it != cache().end()) return it->second.get();
	std::unique_ptr<MotionClip> motion;
	try
	{
		motion = std::make_unique<MotionClip>(parse(AssetDatabase::getInstance().readJson(path), path));
	}
	catch (const std::exception& e)
	{
		AssetDatabase::getInstance().warnOnce("motion:" + path, std::string("motion error (") + e.what() + ")");
	}
	return (cache()[path] = std::move(motion)).get();
}

void MotionClip::clearCache()
{
	cache().clear();
}
