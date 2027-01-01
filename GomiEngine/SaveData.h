#pragma once
#include "JsonConvert.h"

#include <filesystem>
#include <set>
#include <string>

class ResourceStore;

enum class SaveLoadResult
{
	Loaded,
	None,  //セーブが無い
	Broken //読めない・形が違う
};

/// <summary>
/// 全部の Resource を <置き場>/<slot>.json に書く・読む。いつ書くか・slot の名前はゲームが決める。
/// slot に使える字は英数字と _ -、1〜64文字(それ以外は std::invalid_argument)。
/// 置き場は setDir で決めた所、無ければ %LOCALAPPDATA%/GOMI/<project.json の name。無ければプロジェクトのフォルダ名>
/// </summary>
class SaveData
{
private:
	std::filesystem::path customDir;   //setDir の値。空なら既定の置き場
	mutable std::filesystem::path defaultDir;  //既定の置き場(defaultRoot のプロジェクトの分)
	mutable std::filesystem::path defaultRoot;
	std::set<std::filesystem::path> brokenFiles; //壊れていて、まだ名前を変えられていないファイル(save で上書きしない)
	bool memoryOnly = false;
	Json memory = Json::object(); //{ slot: ファイルと同じ形 }

	SaveData() = default;
	const std::filesystem::path& dir() const;
	std::filesystem::path file(const std::string& slot) const;
	bool setAside(const std::filesystem::path& path, const std::string& slot);
public:
	// DLL をまたいで1つにするため、実体は .cpp に置く
	static SaveData& getInstance();
	static constexpr int FORMAT = 1;

	/// <summary>全部の Resource を slot に書く。書けなければ false(元のファイルは残る)</summary>
	bool save(ResourceStore& resources, const std::string& slot = "save");
	/// <summary>
	/// resources.json の初期値にしてから、セーブにある名前・項目だけ上書きする(Resource の実体は作り替えない)。
	/// None・Broken の時も初期値になる。壊れたファイルは <slot>.broken.json(既にあれば .broken.2.json …)に名前を変えて残す。
	/// resources.json の間違いはファイル名付きの例外(値は変えず、セーブのファイルにも触らない)
	/// </summary>
	SaveLoadResult load(ResourceStore& resources, const std::string& slot = "save");
	bool exists(const std::string& slot = "save") const;
	/// <summary>slot を消す(はじめから)。壊れていて名前を変えられていないファイルは、消さずに名前を変えて残す</summary>
	void erase(const std::string& slot = "save");
	/// <summary>置き場を変える(テスト・--save-dir)。空なら既定の置き場に戻す</summary>
	void setDir(const std::filesystem::path& dir);

	/// <summary>
	/// true の間は save・load・exists・erase の4つともファイルに触らず、メモリの中だけで動く(記録と再現テストの間)。
	/// 切り替えた時にメモリの中身を空にする。同じ値を渡した時は何もしない
	/// </summary>
	void setMemoryOnly(bool on);
	inline bool isMemoryOnly() const { return memoryOnly; }
	/// <summary>メモリの中身を空にする(セーブが1つも無い状態。再現テストを1本始めるたび)</summary>
	void clearMemory();
	/// <summary>メモリの中身を取り出す・戻す({ slot: ファイルと同じ形 })。ファイルには触らない(エディタの巻き戻し)</summary>
	inline const Json& memoryState() const { return memory; }
	void restoreMemoryState(const Json& state);
};
