#include <Geode/Geode.hpp>
#include <Geode/ui/Notification.hpp>
#include <Geode/modify/EditorUI.hpp>
#include <random>
#include <utility>
#include <vector>

using namespace geode::prelude;

namespace {
	std::mt19937& rng() {
		static std::mt19937 gen{std::random_device{}()};
		return gen;
	}

	float randRange(float a, float b) {
		if (a > b) std::swap(a, b);
		if (a == b) return a;
		std::uniform_real_distribution<float> dist(a, b);
		return dist(rng());
	}
}

class $modify(DecoEditorUI, EditorUI) {
	bool init(LevelEditorLayer* layer) {
		if (!EditorUI::init(layer)) return false;

		auto menu = CCMenu::create();
		menu->setID("deco-tools-menu"_spr);
		menu->setAnchorPoint({0.f, 0.f});
		menu->setContentSize({0.f, 0.f});

		auto winSize = CCDirector::sharedDirector()->getWinSize();
		menu->setPosition({winSize.width - 30.f, winSize.height / 2.f + 60.f});

		struct Entry {
			const char* label;
			SEL_MenuHandler handler;
		};
		Entry entries[] = {
			{"Rot",  menu_selector(DecoEditorUI::onRandRotate)},
			{"Scl",  menu_selector(DecoEditorUI::onRandScale)},
			{"Flip", menu_selector(DecoEditorUI::onRandFlip)},
			{"All",  menu_selector(DecoEditorUI::onRandAll)},
		};

		float y = 0.f;
		for (auto& e : entries) {
			auto spr = ButtonSprite::create(e.label, 40, true, "bigFont.fnt", "GJ_button_04.png", 30.f, 0.6f);
			auto btn = CCMenuItemSpriteExtra::create(spr, this, e.handler);
			btn->setPosition({0.f, y});
			menu->addChild(btn);
			y -= 34.f;
		}

		this->addChild(menu, 100);
		return true;
	}

	std::vector<GameObject*> getTargets() {
		std::vector<GameObject*> out;
		if (m_selectedObjects && m_selectedObjects->count() > 0) {
			for (auto obj : CCArrayExt<GameObject*>(m_selectedObjects)) {
				out.push_back(obj);
			}
		} else if (m_selectedObject) {
			out.push_back(m_selectedObject);
		}
		return out;
	}

	bool checkSelection(std::vector<GameObject*> const& targets) {
		if (targets.empty()) {
			Notification::create("Select some deco first", NotificationIcon::Warning, 0.8f)->show();
			return false;
		}
		return true;
	}

	void applyRotate(std::vector<GameObject*> const& targets) {
		float range = static_cast<float>(Mod::get()->getSettingValue<double>("rot-range"));
		for (auto obj : targets) {
			obj->setRotation(obj->getRotation() + randRange(-range, range));
		}
	}

	void applyScale(std::vector<GameObject*> const& targets) {
		float lo = static_cast<float>(Mod::get()->getSettingValue<double>("scale-min"));
		float hi = static_cast<float>(Mod::get()->getSettingValue<double>("scale-max"));
		for (auto obj : targets) {
			float f = randRange(lo, hi);
			obj->updateCustomScaleX(obj->m_scaleX * f);
			obj->updateCustomScaleY(obj->m_scaleY * f);
		}
	}

	void applyFlip(std::vector<GameObject*> const& targets) {
		float chance = static_cast<float>(Mod::get()->getSettingValue<double>("flip-chance"));
		for (auto obj : targets) {
			if (randRange(0.f, 1.f) < chance) {
				obj->setFlipX(!obj->isFlipX());
			}
		}
	}

	void finish(size_t count) {
		Notification::create(
			fmt::format("Randomized {} object(s)", count),
			NotificationIcon::Success, 0.8f
		)->show();
	}

	void onRandRotate(CCObject*) {
		auto t = this->getTargets();
		if (!this->checkSelection(t)) return;
		this->applyRotate(t);
		this->finish(t.size());
	}

	void onRandScale(CCObject*) {
		auto t = this->getTargets();
		if (!this->checkSelection(t)) return;
		this->applyScale(t);
		this->finish(t.size());
	}

	void onRandFlip(CCObject*) {
		auto t = this->getTargets();
		if (!this->checkSelection(t)) return;
		this->applyFlip(t);
		this->finish(t.size());
	}

	void onRandAll(CCObject*) {
		auto t = this->getTargets();
		if (!this->checkSelection(t)) return;
		this->applyRotate(t);
		this->applyScale(t);
		this->applyFlip(t);
		this->finish(t.size());
	}
};