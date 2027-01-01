#pragma once
#include "JsonConvert.h"

#include <stdexcept>
#include <string>
#include <vector>

/// <summary>
/// 名前つきのフレームの区間。from と to の両端を含む
/// </summary>
struct FrameWindow
{
	std::string name;
	int from = 0;
	int to = 0;
};

inline bool inFrameWindow(const FrameWindow& w, int frame) { return w.from <= frame && frame <= w.to; }

/// <summary>
/// 区間の並びを読んで確かめる(1 <= from <= to <= frames)。間違いは source つきの例外。
/// 読むのは name・from・to だけ。それ以外の項目が知っている項目かは、呼んだ側が確かめる
/// </summary>
inline std::vector<FrameWindow> parseFrameWindows(const Json& windows, int frames, const std::string& source)
{
	if (!windows.is_array()) throw std::runtime_error(source + ": \"windows\" must be an array");
	std::vector<FrameWindow> result;
	for (auto& w : windows)
	{
		const std::string where = source + ": windows[" + std::to_string(result.size()) + "]";
		if (!w.is_object()) throw std::runtime_error(where + ": expected an object");
		if (!w.contains("name") || !w["name"].is_string()) throw std::runtime_error(where + ": \"name\" must be a string");
		for (const char* key : { "from", "to" })
		{
			if (!w.contains(key) || !w[key].is_number_integer()) throw std::runtime_error(where + ": \"" + key + "\" must be an integer");
		}
		FrameWindow window{ w["name"].get<std::string>(), w["from"].get<int>(), w["to"].get<int>() };
		if (window.from < 1 || window.from > window.to || window.to > frames)
		{
			throw std::runtime_error(where + ": must be 1 <= from <= to <= frames (from " + std::to_string(window.from)
				+ ", to " + std::to_string(window.to) + ", frames " + std::to_string(frames) + ")");
		}
		result.push_back(std::move(window));
	}
	return result;
}
