#include "coin_finder.hpp"

#include <Geode/modify/PlayLayer.hpp>

namespace {

    cocos2d::CCDrawNode* drawNode() {
        static auto* node = Utils::createDrawNode();
        return node;
    }

}

class $modify(CoinPlayLayer, PlayLayer) {

    struct Fields {
        std::vector<GameObject*> coins;
    };

    void addObject(GameObject* obj) {
        PlayLayer::addObject(obj);

        if (obj->m_objectType == GameObjectType::UserCoin || obj->m_objectType == GameObjectType::SecretCoin)
            m_fields->coins.push_back(obj);
    }

    void setupHasCompleted() {
        PlayLayer::setupHasCompleted();
        m_objectLayer->addChild(drawNode(), 499);
    }

    void drawLines() {
        drawNode()->clear();
        drawNode()->setVisible(true);

        for (GameObject* coin : m_fields->coins) {
            cocos2d::ccColor4F color = { 0.85f, 0.85f, 0.85f, 0.75f };
            if (coin->m_objectType == GameObjectType::SecretCoin) color = { 0.96f, 1.f, 0.f, 0.75f };

            drawNode()->drawSegment(m_player1->getPosition(), coin->getPosition(), 0.4f, color);
        }
    }

};

void CoinFinder::draw(PlayLayer* pl) {
    static_cast<CoinPlayLayer*>(pl)->drawLines();
}

void CoinFinder::off() {
    drawNode()->clear();
    drawNode()->setVisible(false);
}
