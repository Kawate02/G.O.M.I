// SaveDataTest と録画用の手順(tests/recordings/save_stills.py)が動かす、セーブを使う最小のゲーム。
// 始めにセーブがあれば続きから始める。無ければ花を2つ植え、50歩目にセーブする(操作は要らない)
#include "GameCode.h"

/// <summary>セーブに残す庭</summary>
struct Garden
{
	int day = 0;
	int age = 0; //歩の数。続きから始めた時も続きから数えるので、植えるのもセーブも1回だけ
	std::vector<Vec2> flowers;
};

/// <summary>後から足した Resource の見本。全部の項目が omitDefault なので、初期値のままの間は再現テストの基準に出ない</summary>
struct Tally
{
	int saves = 0; //セーブした回数
	int goal = 0;  //resources.json で 3 にしてある(比べる相手が型の既定値でないことを見る)
};

/// <summary>花の絵の Entity の印</summary>
struct FlowerComponent
{
	int index = 0;
};

/// <summary>セーブがある間だけ見せる絵の Entity の印(ゲームから見た exists()。録画で使う)</summary>
struct SaveMarkComponent
{
	bool saved = false;
};

class SaveSampleSystem : public ISystem
{
public:
	void initialize(World& world) override
	{
		auto& save = SaveData::getInstance();
		if (save.exists()) save.load(world.getResources());
	}

	void update(World& world, int, float) override
	{
		auto& garden = world.resource<Garden>();
		garden.age++;
		if (garden.age == 20) garden.flowers.push_back(Vec2(250, 300));
		if (garden.age == 40) garden.flowers.push_back(Vec2(500, 300));
		if (garden.age == 50)
		{
			garden.day = 12;
			world.resource<Tally>().saves++;
			if (!SaveData::getInstance().save(world.getResources())) std::cerr << "save failed" << std::endl;
		}

		auto& cm = world.getComponentManager();
		cm.each<SaveMarkComponent>([&](Entity e) {
			const bool saved = SaveData::getInstance().exists();
			cm.getComponentArray<SaveMarkComponent>().getComponent(e).saved = saved;
			cm.getComponentArray<RendererComponent>().getComponent(e).enable = saved;
		});

		//庭の花の数だけ絵を置く(巻き戻しで World に残っている分は数えて、足りない分だけ足す)
		int placed = 0;
		cm.each<FlowerComponent>([&](Entity) { placed++; });
		for (int i = placed; i < static_cast<int>(garden.flowers.size()); i++)
		{
			Entity e = world.createEntity();
			TransformComponent transform;
			transform.position = Vec3(garden.flowers[i].x, garden.flowers[i].y, 0);
			transform.scale = Vec3(6, 6, 1);
			RendererComponent renderer;
			renderer.path = "images/flower.png";
			renderer.enable = true;
			renderer.useCamera = false;
			cm.addComponent(e, transform);
			cm.addComponent(e, renderer);
			cm.addComponent(e, FlowerComponent{ i });
		}
	}
};

GOMI_REGISTER
{
	components.add<FlowerComponent>("Flower").field("index", &FlowerComponent::index);
	components.add<SaveMarkComponent>("SaveMark").field("saved", &SaveMarkComponent::saved);
	systems.add<SaveSampleSystem>("SaveSampleSystem");
	resources.add<Garden>("Garden").field("day", &Garden::day).field("age", &Garden::age).field("flowers", &Garden::flowers);
	resources.add<Tally>("Tally").field("saves", &Tally::saves).omitDefault().field("goal", &Tally::goal).omitDefault();
}
