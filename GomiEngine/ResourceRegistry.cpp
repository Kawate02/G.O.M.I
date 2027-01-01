#include "ResourceRegistry.h"
#include "AssetDatabase.h"

const FieldInfo* ResourceInfo::findField(std::string_view fieldName) const
{
	for (auto& f : fields)
	{
		if (f.name == fieldName) return &f;
	}
	return nullptr;
}

Json ResourceInfo::toJson(const void* value) const
{
	Json j = Json::object();
	for (auto& f : fields) j[f.name] = f.save(value);
	return j;
}

void ResourceInfo::applyJson(void* value, const Json& j) const
{
	if (!j.is_object()) throw std::runtime_error(name + ": expected an object");
	for (auto& [key, v] : j.items())
	{
		const FieldInfo* f = findField(key);
		if (!f) throw std::runtime_error(name + ": unknown field \"" + key + "\"");
		try { f->load(value, v); }
		catch (const std::exception& ex) { throw std::runtime_error(name + "." + key + ": " + ex.what()); }
	}
}

ResourceRegistry& ResourceRegistry::getInstance()
{
	static ResourceRegistry instance;
	return instance;
}

const ResourceInfo* ResourceRegistry::find(std::string_view name) const
{
	for (auto& r : resources)
	{
		if (r.name == name) return &r;
	}
	return nullptr;
}

const ResourceInfo* ResourceRegistry::find(std::type_index type) const
{
	for (auto& r : resources)
	{
		if (r.type == type) return &r;
	}
	return nullptr;
}

void ResourceRegistry::truncate(size_t count)
{
	if (count < resources.size()) resources.erase(resources.begin() + count, resources.end());
}

void* ResourceStore::slot(const ResourceInfo& info)
{
	auto it = values.find(info.type);
	if (it == values.end()) it = values.emplace(info.type, info.create()).first;
	return it->second.get();
}

void* ResourceStore::find(std::string_view name)
{
	const ResourceInfo* info = ResourceRegistry::getInstance().find(name);
	return info ? slot(*info) : nullptr;
}

ResourceStore::Values ResourceStore::build(const Json& initial, const std::string& source)
{
	auto& registry = ResourceRegistry::getInstance();
	if (!initial.is_object()) throw std::runtime_error(source + ": expected an object { \"ResourceName\": { ... } }");
	Values next;
	for (auto& info : registry.all()) next.emplace(info.type, info.create());
	for (auto& [name, fields] : initial.items())
	{
		const ResourceInfo* info = registry.find(name);
		if (!info) throw std::runtime_error(source + ": unknown resource \"" + name + "\"");
		try { info->applyJson(next.at(info->type).get(), fields); }
		catch (const std::exception& ex) { throw std::runtime_error(source + ": " + ex.what()); }
	}
	return next;
}

ResourceStore::Values ResourceStore::buildInitial()
{
	auto& db = AssetDatabase::getInstance();
	return build(db.exists(INITIAL_FILE) ? db.readJson(INITIAL_FILE) : Json::object(), INITIAL_FILE);
}

void ResourceStore::assignFrom(Values& next)
{
	for (auto& info : ResourceRegistry::getInstance().all()) info.assign(slot(info), next.at(info.type).get());
}

//どれも、全部作ってから中身を移す(途中で間違いがあれば今の値のまま)
void ResourceStore::reset(const Json& initial, const std::string& source)
{
	Values next = build(initial, source);
	assignFrom(next);
}

void ResourceStore::resetToInitial()
{
	Values next = buildInitial();
	assignFrom(next);
}

void ResourceStore::resetToInitial(std::string_view name)
{
	const ResourceInfo* info = ResourceRegistry::getInstance().find(name);
	if (!info) throw std::runtime_error(std::string(INITIAL_FILE) + ": unknown resource \"" + std::string(name) + "\"");
	Values next = buildInitial();
	info->assign(slot(*info), next.at(info->type).get());
}

void ResourceStore::resetToInitialWith(const Json& saved)
{
	Values next = buildInitial();
	if (saved.is_object())
	{
		for (auto& [name, fields] : saved.items())
		{
			const ResourceInfo* info = ResourceRegistry::getInstance().find(name);
			if (!info || !fields.is_object()) continue;
			void* value = next.at(info->type).get();
			for (auto& [key, v] : fields.items())
			{
				const FieldInfo* f = info->findField(key);
				if (!f) continue;
				const Json before = f->save(value);
				try { f->load(value, v); }
				catch (const std::exception&) { f->load(value, before); } //途中まで読んだ値を残さない
			}
		}
	}
	assignFrom(next);
}

void ResourceStore::restore(const Json& state)
{
	values.clear();
	if (!state.is_object()) return;
	for (auto& info : ResourceRegistry::getInstance().all())
	{
		auto it = state.find(info.name);
		if (it == state.end() || !it->is_object()) continue;
		void* value = slot(info);
		for (auto& [key, v] : it->items())
		{
			const FieldInfo* f = info.findField(key);
			if (!f) continue;
			try { f->load(value, v); }
			catch (const std::exception&) {}
		}
	}
}

Json ResourceStore::save()
{
	Json j = Json::object();
	for (auto& info : ResourceRegistry::getInstance().all()) j[info.name] = info.toJson(slot(info));
	return j;
}

Json ResourceStore::saveForCheckpoint()
{
	Json j = save();
	Values initial;
	try { initial = buildInitial(); }
	catch (const std::exception&) { return j; } //初期値が分からない。全部書いて、基準との差として見える側に倒す
	for (auto& info : ResourceRegistry::getInstance().all())
	{
		Json& fields = j[info.name];
		bool omitted = false;
		for (auto& f : info.fields)
		{
			if (!f.omitDefault || fields[f.name] != f.save(initial.at(info.type).get())) continue;
			fields.erase(f.name);
			omitted = true;
		}
		if (omitted && fields.empty()) j.erase(info.name);
	}
	return j;
}
