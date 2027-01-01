#pragma once
#include "AssetDatabase.h"
#include "EntityTag.h"
#include "FrameWindows.h"

#include <array>
#include <optional>
#include <vector>

/// <summary>
/// 技の区間。box があれば、その間だけ tag を持つ当たりの箱が出る
/// </summary>
struct MotionWindow
{
	FrameWindow range;
	std::optional<std::array<float, 4>> box; //Transform.position からの [x, y, 幅, 高さ]
	TagSet tag; //box が無ければ空
};

/// <summary>
/// 技1つぶんの JSON(assets/motions/*.json)を読んだもの。フレームは 1 から frames まで
///   { "frames": 32, "clip": "slash", "windows": [
///     { "name": "hit", "from": 8, "to": 11, "box": [40, 8, 72, 24], "tag": "PLAYER_ATTACK" },
///     { "name": "cancel", "from": 22, "to": 32 } ] }
/// clip(SpriteAnimation.clips の名前)と windows は省略できる。区間は重なってよく、同じ name を2回書いてよい
/// </summary>
struct MotionClip
{
	int frames = 0;
	std::string clip;
	std::vector<MotionWindow> windows; //JSON に書いた順

	/// <summary>
	/// JSON から作る。知らない項目・範囲の間違い・知らないタグは source つきの例外
	/// </summary>
	static MotionClip parse(const Json& json, const std::string& source);
	/// <summary>
	/// 読んだ結果をパスごとに覚える。読めなければ警告を1回出して nullptr(それも覚える)
	/// </summary>
	static const MotionClip* load(const AssetID& path);
	/// <summary>覚えを全部捨てる(次の load で読み直す。前に load が返したポインタは使えなくなる)</summary>
	static void clearCache();
};
