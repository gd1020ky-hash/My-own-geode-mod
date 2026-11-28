#include <Geode/Geode.hpp>
#include <Geode/ui/Notification.hpp>
#include <Geode/modify/EditorUI.hpp>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <random>
#include <set>
#include <string>
#include <utility>
#include <vector>

using namespace geode::prelude;

namespace {
	constexpr float kGrid = 30.f;
	using Cell = std::pair<int, int>;

	Cell cellOf(CCPoint p) {
		return {
			static_cast<int>(std::floor(p.x / kGrid)),
			static_cast<int>(std::floor(p.y / kGrid))
		};
	}

	// "1, 2,3" -> {1, 2, 3}. Anything that is not a digit is a separator.
	std::vector<int> parseIDs(std::string const& text) {
		std::vector<int> out;
		std::string cur;
		auto flush = [&] {
			if (!cur.empty()) {
				try {
					int v = std::stoi(cur);
					if (v > 0) out.push_back(v);
				} catch (...) {}
				cur.clear();
			}
		};
		for (char c : text) {
			if (c >= '0' && c <= '9') cur.push_back(c);
			else flush();
		}
		flush();
		return out;
	}

	bool inGroup(GameObject* obj, int group) {
		if (!obj || !obj->m_groups) return false;
		for (auto g : *obj->m_groups) {
			if (g == group) return true;
		}
		return false;
	}

	std::string joinIDs(std::set<int> const& ids) {
		std::string s;
		for (int id : ids) {
			if (!s.empty()) s += ", ";
			s += std::to_string(id);
		}
		return s;
	}
}

class $modify(AutoDecoEditorUI, EditorUI) {
	bool init(LevelEditorLayer* layer) {
		if (!EditorUI::init(layer)) return false;

		auto menu = CCMenu::create();
		menu->setID("auto-deco-menu"_spr);
		menu->setAnchorPoint({0.f, 0.f});
		menu->setContentSize({0.f, 0.f});

		auto winSize = CCDirector::sharedDirector()->getWinSize();
		menu->setPosition({winSize.width - 34.f, winSize.height / 2.f + 40.f});

		struct Entry {
			const char* label;
			SEL_MenuHandler handler;
		};
		Entry entries[] = {
			{"Deco",  menu_selector(AutoDecoEditorUI::onAutoDeco)},
			{"Clear", menu_selector(AutoDecoEditorUI::onClearDeco)},
		};

		float y = 0.f;
		for (auto& e : entries) {
			auto spr = ButtonSprite::create(e.label, 48, true, "bigFont.fnt", "GJ_button_04.png", 30.f, 0.6f);
			auto btn = CCMenuItemSpriteExtra::create(spr, this, e.handler);
			btn->setPosition({0.f, y});
			menu->addChild(btn);
			y -= 36.f;
		}

		this->addChild(menu, 100);
		return true;
	}

	// Selected objects if there are any, otherwise the whole level.
	std::vector<GameObject*> getScope() {
		std::vector<GameObject*> out;
		if (m_selectedObjects && m_selectedObjects->count() > 0) {
			for (auto obj : CCArrayExt<GameObject*>(m_selectedObjects)) {
				out.push_back(obj);
			}
		} else if (m_selectedObject) {
			out.push_back(m_selectedObject);
		} else if (m_editorLayer && m_editorLayer->m_objects) {
			for (auto obj : CCArrayExt<GameObject*>(m_editorLayer->m_objects)) {
				out.push_back(obj);
			}
		}
		return out;
	}

	void onAutoDeco(CCObject*) {
		auto lel = m_editorLayer;
		if (!lel || !lel->m_objects) {
			Notification::create("Editor is not ready", NotificationIcon::Warning, 0.8f)->show();
			return;
		}

		auto mod = Mod::get();
		float density = static_cast<float>(mod->getSettingValue<double>("density"));
		int64_t seedSetting = mod->getSettingValue<int64_t>("seed");
		int maxObjects = static_cast<int>(mod->getSettingValue<int64_t>("max-objects"));
		int group = static_cast<int>(mod->getSettingValue<int64_t>("group-id"));
		float topOffset = static_cast<float>(mod->getSettingValue<double>("top-offset"));
		float hangOffset = static_cast<float>(mod->getSettingValue<double>("hang-offset"));
		float scaleMin = static_cast<float>(mod->getSettingValue<double>("scale-min"));
		float scaleMax = static_cast<float>(mod->getSettingValue<double>("scale-max"));
		float flipChance = static_cast<float>(mod->getSettingValue<double>("flip-chance"));
		auto topPool = parseIDs(mod->getSettingValue<std::string>("top-ids"));
		auto hangPool = parseIDs(mod->getSettingValue<std::string>("hang-ids"));

		if (scaleMin > scaleMax) std::swap(scaleMin, scaleMax);
		if (topPool.empty() && hangPool.empty()) {
			Notification::create("No deco IDs set in the settings", NotificationIcon::Warning, 1.f)->show();
			return;
		}

		std::mt19937 rng(seedSetting != 0
			? static_cast<std::mt19937::result_type>(seedSetting)
			: std::random_device{}());
		auto rand01 = [&] {
			return std::uniform_real_distribution<float>(0.f, 1.f)(rng);
		};
		auto randRange = [&](float a, float b) {
			return a == b ? a : std::uniform_real_distribution<float>(a, b)(rng);
		};

		// Every cell that already holds an object is off limits.
		std::set<Cell> occupied;
		for (auto obj : CCArrayExt<GameObject*>(lel->m_objects)) {
			occupied.insert(cellOf(obj->getPosition()));
		}

		// Only solid blocks get decoration, and never our own generated objects.
		std::vector<GameObject*> blocks;
		for (auto obj : this->getScope()) {
			if (obj->m_objectType == GameObjectType::Solid && !inGroup(obj, group)) {
				blocks.push_back(obj);
			}
		}
		std::sort(blocks.begin(), blocks.end(), [](GameObject* a, GameObject* b) {
			auto pa = a->getPosition();
			auto pb = b->getPosition();
			return pa.x != pb.x ? pa.x < pb.x : pa.y < pb.y;
		});

		if (blocks.empty()) {
			Notification::create("No solid blocks found to decorate", NotificationIcon::Warning, 1.f)->show();
			return;
		}

		std::set<int> rejected;
		int created = 0;

		// Places one random object from the pool. Anything the editor reports as
		// not-pure-decoration is deleted right away, so gameplay can never change.
		auto place = [&](std::vector<int> const& pool, CCPoint pos) -> bool {
			std::vector<int> usable;
			for (int id : pool) {
				if (!rejected.count(id)) usable.push_back(id);
			}
			if (usable.empty()) return false;

			int id = usable[static_cast<size_t>(randRange(0.f, static_cast<float>(usable.size()) - 0.001f))];
			auto obj = lel->createObject(id, pos, true);
			if (!obj) {
				rejected.insert(id);
				return false;
			}
			if (obj->m_objectType != GameObjectType::Decoration) {
				lel->removeObject(obj, true);
				rejected.insert(id);
				return false;
			}

			obj->addToGroup(group);
			float f = randRange(scaleMin, scaleMax);
			obj->updateCustomScaleX(obj->m_scaleX * f);
			obj->updateCustomScaleY(obj->m_scaleY * f);
			if (rand01() < flipChance) {
				obj->setFlipX(true);
			}
			return true;
		};

		for (auto block : blocks) {
			if (created >= maxObjects) break;

			auto pos = block->getPosition();
			auto cell = cellOf(pos);

			Cell above{cell.first, cell.second + 1};
			Cell below{cell.first, cell.second - 1};

			if (!topPool.empty() && !occupied.count(above) && rand01() < density) {
				CCPoint p{pos.x + randRange(-6.f, 6.f), pos.y + topOffset};
				if (place(topPool, p)) {
					occupied.insert(above);
					created++;
				}
			}
			if (created >= maxObjects) break;

			if (!hangPool.empty() && !occupied.count(below) && rand01() < density) {
				CCPoint p{pos.x + randRange(-6.f, 6.f), pos.y - hangOffset};
				if (place(hangPool, p)) {
					occupied.insert(below);
					created++;
				}
			}
		}

		if (!rejected.empty()) {
			log::warn("Auto Deco skipped IDs that are not pure decoration: {}", joinIDs(rejected));
		}

		Notification::create(
			fmt::format("Placed {} deco object(s) in group {}", created, group),
			created > 0 ? NotificationIcon::Success : NotificationIcon::Warning,
			1.f
		)->show();
	}

	void onClearDeco(CCObject*) {
		auto lel = m_editorLayer;
		if (!lel || !lel->m_objects) {
			Notification::create("Editor is not ready", NotificationIcon::Warning, 0.8f)->show();
			return;
		}

		int group = static_cast<int>(Mod::get()->getSettingValue<int64_t>("group-id"));

		// Collect first, remove after, so we never edit the array while walking it.
		std::vector<GameObject*> victims;
		for (auto obj : CCArrayExt<GameObject*>(lel->m_objects)) {
			if (inGroup(obj, group)) victims.push_back(obj);
		}
		for (auto obj : victims) {
			lel->removeObject(obj, true);
		}

		Notification::create(
			fmt::format("Removed {} object(s) from group {}", victims.size(), group),
			NotificationIcon::Success, 1.f
		)->show();
	}
};