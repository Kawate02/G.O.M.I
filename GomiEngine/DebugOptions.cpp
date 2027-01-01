#include "DebugOptions.h"
#include <algorithm>
#include <cstdio>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#endif

namespace
{
	// "<frame>:<rest>" または "<start>-<end>:<rest>" を分ける
	bool splitFrame(const std::string& arg, int& start, int& end, std::string& rest)
	{
		auto colon = arg.find(':');
		if (colon == std::string::npos) return false;
		std::string frames = arg.substr(0, colon);
		rest = arg.substr(colon + 1);
		try
		{
			auto dash = frames.find('-');
			start = std::stoi(frames.substr(0, dash));
			end = dash == std::string::npos ? start : std::stoi(frames.substr(dash + 1));
		}
		catch (...)
		{
			return false;
		}
		return end >= start;
	}
}

std::optional<std::string> DebugOptions::parse(int argc, char** argv)
{
	//Windows の argv は ANSI(CP932)なので、日本語の引数(--type・--command)が化ける。元のコマンドラインを UTF-8 で読み直す
	std::vector<std::string> args(argv, argv + argc);
#ifdef _WIN32
	int count = 0;
	if (LPWSTR* wide = CommandLineToArgvW(GetCommandLineW(), &count))
	{
		if (count == argc)
		{
			for (int i = 0; i < count; i++)
			{
				int n = WideCharToMultiByte(CP_UTF8, 0, wide[i], -1, nullptr, 0, nullptr, nullptr);
				std::string s(n > 0 ? n : 1, ' ');
				if (n > 1) WideCharToMultiByte(CP_UTF8, 0, wide[i], -1, s.data(), n, nullptr, nullptr);
				s.resize(n > 0 ? n - 1 : 0);
				args[i] = s;
			}
		}
		LocalFree(wide);
	}
#endif
	return parse(args);
}

std::optional<std::string> DebugOptions::parse(const std::vector<std::string>& argv)
{
	int argc = static_cast<int>(argv.size());
	for (int i = 1; i < argc; i++)
	{
		std::string opt = argv[i];
		//値を取らないもの
		if (opt == "--replay-update") { replayUpdate = true; continue; }
		if (opt == "--no-wait") { noWait = true; continue; }
		if (opt == "--list-commands") { listCommands = true; continue; }
		if (opt == "--version") { printVersion = true; continue; }
		if (i + 1 >= argc) return "missing value for " + opt;
		std::string value = argv[++i];
		int start = 0, end = 0;
		std::string rest;

		if (opt == "--world") startWorld = value;
		else if (opt == "--project") projectDir = value;
		else if (opt == "--save-dir")
		{
			if (value.empty()) return "bad --save-dir: (empty)";
			saveDir = std::filesystem::path(std::u8string(value.begin(), value.end()));
		}
		else if (opt == "--record") recordPath = value;
		else if (opt == "--replay") replayPath = value;
		else if (opt == "--replay-out") replayOut = value;
		else if (opt == "--replay-hold")
		{
			try { size_t used = 0; replayHold = std::stof(value, &used); if (used != value.size()) return "bad --replay-hold: " + value; }
			catch (...) { return "bad --replay-hold: " + value; }
			if (!(replayHold >= 0) || replayHold > 600) return "bad --replay-hold: " + value;
		}
		else if (opt == "--seed")
		{
			try { size_t used = 0; unsigned long long v = std::stoull(value, &used); if (used != value.size() || value[0] == '-' || v > 0xFFFFFFFFull) return "bad --seed: " + value; seed = static_cast<uint32_t>(v); hasSeed = true; }
			catch (...) { return "bad --seed: " + value; }
		}
		else if (opt == "--frames")
		{
			try { maxFrames = std::stoi(value); }
			catch (...) { return "bad --frames: " + value; }
		}
		else if (opt == "--fixed-dt")
		{
			try { fixedDeltaTime = 1.0f / std::stof(value); }
			catch (...) { return "bad --fixed-dt: " + value; }
			if (!(fixedDeltaTime > 0)) return "bad --fixed-dt: " + value;
		}
		else if (opt == "--screenshot")
		{
			if (!splitFrame(value, start, end, rest) || rest.empty()) return "bad --screenshot: " + value;
			screenshots.push_back({ start, rest });
		}
		else if (opt == "--save-scene")
		{
			if (!splitFrame(value, start, end, rest) || rest.empty()) return "bad --save-scene: " + value;
			sceneSaves.push_back({ start, rest });
		}
		else if (opt == "--type")
		{
			if (!splitFrame(value, start, end, rest)) return "bad --type: " + value;
			typed.push_back({ start, rest });
		}
		else if (opt == "--command")
		{
			if (!splitFrame(value, start, end, rest) || rest.empty()) return "bad --command: " + value;
			commands.push_back({ start, rest });
		}
		else if (opt == "--drag")
		{
			float v[4];
			if (!splitFrame(value, start, end, rest) || std::sscanf(rest.c_str(), "%f,%f,%f,%f", &v[0], &v[1], &v[2], &v[3]) != 4) return "bad --drag: " + value;
			drags.push_back({ start, end, Vec2(v[0], v[1]), Vec2(v[2], v[3]) });
		}
		else if (opt == "--select")
		{
			try { select = std::stoi(value); }
			catch (...) { return "bad --select: " + value; }
		}
		else if (opt == "--key")
		{
			if (!splitFrame(value, start, end, rest)) return "bad --key: " + value;
			//"KEY_ESCAPE" でも "ESCAPE" でもよい
			auto key = enumFromName<InputKey>(rest);
			if (!key) key = enumFromName<InputKey>("KEY_" + rest);
			if (!key) return "unknown key: " + rest;
			keys.push_back({ start, end, *key });
		}
		else if (opt == "--click")
		{
			auto comma = value.find(',');
			if (!splitFrame(value, start, end, rest) || (comma = rest.find(',')) == std::string::npos) return "bad --click: " + value;
			try { clicks.push_back({ start, { std::stof(rest.substr(0, comma)), std::stof(rest.substr(comma + 1)) } }); }
			catch (...) { return "bad --click: " + value; }
		}
		else return "unknown option: " + opt;
	}
	if (!recordPath.empty() && !replayPath.empty()) return "--record and --replay cannot be used together";
	if (replayUpdate && replayPath.empty()) return "--replay-update needs --replay";
	if (replayHold > 0 && replayPath.empty()) return "--replay-hold needs --replay";
	return std::nullopt;
}

void DebugOptions::pressAt(InputState& state, InputKey key, int frame, int start, int end) const
{
	int i = static_cast<int>(key);
	if (frame >= start && frame <= end)
	{
		state.key[i] = 1;
		state.deltakey[i] = frame == start ? 0 : 1;
	}
	else if (frame == end + 1)
	{
		state.key[i] = 0;
		state.deltakey[i] = 1;
	}
}

void DebugOptions::apply(int frame, InputState& state) const
{
	for (auto& k : keys)
	{
		pressAt(state, k.key, frame, k.start, k.end);
	}
	for (auto& c : clicks)
	{
		// 押した次のフレームで離す(UIButton は離した瞬間をクリックとみなす)
		if (frame == c.frame || frame == c.frame + 1) state.mouse.position = c.pos;
		pressAt(state, InputKey::MOUSE_LEFT, frame, c.frame, c.frame);
	}
}

std::vector<std::string> DebugOptions::screenshotsAt(int frame) const
{
	std::vector<std::string> result;
	for (auto& s : screenshots)
	{
		if (s.frame == frame) result.push_back(s.path);
	}
	return result;
}

std::vector<std::string> DebugOptions::sceneSavesAt(int frame) const
{
	std::vector<std::string> result;
	for (auto& s : sceneSaves)
	{
		if (s.frame == frame) result.push_back(s.path);
	}
	return result;
}

std::vector<std::string> DebugOptions::typedAt(int frame) const
{
	std::vector<std::string> result;
	for (auto& s : typed)
	{
		if (s.frame == frame) result.push_back(s.path);
	}
	return result;
}

std::vector<std::string> DebugOptions::commandsAt(int frame) const
{
	std::vector<std::string> result;
	for (auto& s : commands)
	{
		if (s.frame == frame) result.push_back(s.path);
	}
	return result;
}

DebugOptions::ClickState DebugOptions::clickAt(int frame) const
{
	ClickState state;
	for (auto& c : clicks)
	{
		//1つ前のフレームでカーソルを置き、押して、次のフレームで離す
		if (frame >= c.frame - 1 && frame <= c.frame + 1)
		{
			state.move = true;
			state.pos = c.pos;
		}
		if (frame == c.frame) state.press = true;
		if (frame == c.frame + 1) state.release = true;
	}
	for (auto& d : drags)
	{
		//start の1つ前に置いて押し、end まで線の上を動かし、end の次で離す
		if (frame < d.start - 1 || frame > d.end + 1) continue;
		float k = d.end > d.start ? std::clamp(static_cast<float>(frame - d.start) / (d.end - d.start), 0.0f, 1.0f) : 1.0f;
		state.move = true;
		state.pos = d.from + (d.to - d.from) * k;
		if (frame == d.start) state.press = true;
		if (frame == d.end + 1) state.release = true;
	}
	return state;
}
