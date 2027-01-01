#pragma once
#include "World.h"
#include "EventRequest.h"

/// <summary>
/// 今の World を1つ持ち、WorldChange イベントでシーンファイルから作り直す
/// </summary>
class WorldManager
{
private:
	EventRequest<std::string> worldChangeRequest{Event::World_Change};
	std::unique_ptr<World> currentWorld;
	std::string currentScene;
	Json project; // プロジェクトの project.json
	int worldBuildCount = 0;

	InputState& inputState;
	RenderQueue& renderQueue;
	AudioQueue& audioQueue;
	ResourceStore& resources;

	std::unique_ptr<World> createWorld(const std::string& scene);
public:
	WorldManager(InputState& input, RenderQueue& rend, AudioQueue& audio, ResourceStore& res) : inputState(input), renderQueue(rend), audioQueue(audio), resources(res) {}
	/// <summary>
	/// startScene から始める(空なら project.json の startScene)。読めなければ例外
	/// </summary>
	void initialize(const std::string& startScene = "");
	/// <summary>
	/// 別のシーンに切り替える。読めなければエラーを出して今の World のまま
	/// </summary>
	void changeWorld(const std::string& scene);
	void update(float deltaTime);
	inline World& getWorld() { return *currentWorld; }
	inline const std::string& getCurrentScene() const { return currentScene; }
	/// <summary>
	/// World を作り直した回数。最初の読み込みで 1 になり、同じシーンへの切り替えでも増える。読めずに切り替わらなかった時は増えない
	/// </summary>
	inline int getWorldBuildCount() const { return worldBuildCount; }
};
