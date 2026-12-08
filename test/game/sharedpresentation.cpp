/*
 * Copyright (c) 2026 The reone project contributors
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#include "../fixtures/itempresentation.h"

namespace {

TEST_F(SharedPresentation, real_presenters_route_distinct_state_and_commands_without_gameplay_objects) {
    for (auto gameId : {GameID::KotOR, GameID::TSL}) {
        ScreenResources left(options, scene, graphics, resources), right(options, scene, graphics, resources);
        auto first = items("First", 101, 3), second = items("Second", 202, 7);
        auto inv1 = std::make_shared<InventoryMenu>(gameId, options, services(left), first, []() {});
        auto inv2 = std::make_shared<InventoryMenu>(gameId, options, services(right), second, []() {});
        auto equip1 = std::make_shared<Equipment>(gameId, options, services(left), resources.services().strings, first, []() {});
        auto equip2 = std::make_shared<Equipment>(gameId, options, services(right), resources.services().strings, second, []() {});
        inv1->init();
        inv2->init();
        equip1->init();
        equip2->init();
        inv1->refreshItems();
        inv2->refreshItems();
        equip1->openItems();
        equip2->openItems();
        std::string suffix = gameId == GameID::TSL ? "_p" : "";
        auto list = [&](ScreenResources &provider, std::string name) {
            return std::static_pointer_cast<ListBox>(provider.screens.at(name + suffix)->findControl("LB_ITEMS"));
        };
        EXPECT_EQ("First", list(left, "inventory")->getItemAt(0).text);
        EXPECT_EQ("7", list(right, "inventory")->getItemAt(0).iconText);
        EXPECT_NE(left.screens.at("inventory" + suffix), right.screens.at("inventory" + suffix));
        list(left, "equip")->setSelectedItemIndex(1);
        left.screens.at("equip" + suffix)->findControl("BTN_EQUIP")->handleClick(0, 0);
        ASSERT_EQ(1u, first->requests.size());
        EXPECT_EQ(101u, first->requests.front().handle);
        EXPECT_TRUE(second->requests.empty());
        // Completion is deliberately withheld: sending a request does not edit the read view.
        EXPECT_EQ("3", list(left, "equip")->getItemAt(1).iconText);
        EXPECT_EQ(3, first->equipment.items[0].stackSize);
        second->equipment.items[0].valid = false;
        equip2->openItems();
        list(right, "equip")->setSelectedItemIndex(1);
        right.screens.at("equip" + suffix)->findControl("BTN_EQUIP")->handleClick(0, 0);
        EXPECT_TRUE(second->requests.empty());
        EXPECT_EQ(1, list(right, "equip")->selectedItemIndex());
        second->equipment.items[0].valid = true;
        equip2->openItems();
        list(right, "equip")->setSelectedItemIndex(1);
        right.screens.at("equip" + suffix)->findControl("BTN_EQUIP")->handleClick(0, 0);
        ASSERT_EQ(1u, second->requests.size());
        EXPECT_EQ(202u, second->requests.front().handle);
        first->result = EquipmentRequestResult {101, EquipmentRequestOutcome::Applied};
        first->equipment.items[0].stackSize = 2;
        equip1->update(0.016f);
        EXPECT_EQ("2", list(left, "equip")->getItemAt(0).iconText);
        EXPECT_EQ("7", list(right, "equip")->getItemAt(1).iconText);

        InGameMenuHost host(gameId, options, services(left), {});
        host.init();
        host.registerScreen(InGameMenuTab::Inventory, inv1);
        host.registerScreen(InGameMenuTab::Equipment, equip1);
        for (int i = 0; i < 3; ++i) {
            host.changeTab(InGameMenuTab::Inventory);
            host.update(0.016f);
            host.render();
            host.changeTab(InGameMenuTab::Equipment);
            host.update(0.016f);
            host.render();
        }
        EXPECT_EQ(3, left.screens.at("inventory" + suffix)->renders);
        EXPECT_EQ(3, left.screens.at("equip" + suffix)->renders);
        std::vector<std::string> trace;
        left.screens.at("equip" + suffix)->trace = &trace;
        left.screens.at("top" + suffix)->trace = &trace;
        host.render();
        EXPECT_EQ((std::vector<std::string> {"equip" + suffix, "top" + suffix}), trace);
        // A key goes to the page and to the menu bar alike.
        input::Event event {input::EventType::KeyUp};
        event.key.code = input::KeyCode::Unknown;
        left.screens.at("equip" + suffix)->consume = true;
        EXPECT_TRUE(host.handle(event));
        EXPECT_EQ(1, left.screens.at("top" + suffix)->events);
        left.screens.at("equip" + suffix)->consume = false;
        host.handle(event);
        EXPECT_EQ(2, left.screens.at("top" + suffix)->events);
        equip1->setBacking(nullptr);
        inv1->setBacking(nullptr);
        EXPECT_EQ(0, list(left, "inventory")->getItemCount());
        EXPECT_EQ(0, list(left, "equip")->getItemCount());
        equip1->setBacking(second);
        inv1->setBacking(second);
        EXPECT_EQ("Second", list(left, "inventory")->getItemAt(0).text);
    }
}

TEST_F(SharedPresentation, late_result_after_leaving_and_reopening_does_not_dismiss_fresh_selection) {
    for (auto gameId : {GameID::KotOR, GameID::TSL}) {
        SCOPED_TRACE(static_cast<int>(gameId));
        ScreenResources guis(options, scene, graphics, resources);
        auto backing = items("Original", 71, 3);
        auto equipment = std::make_shared<Equipment>(gameId, options, services(guis),
            resources.services().strings, backing, []() {});
        equipment->init();
        InGameMenuHost host(gameId, options, services(guis), {});
        host.init();
        host.registerScreen(InGameMenuTab::Equipment, equipment);
        host.changeTab(InGameMenuTab::Equipment);
        equipment->openItems();
        auto gui = guis.screens.at(gameId == GameID::TSL ? "equip_p" : "equip");
        auto list = std::static_pointer_cast<ListBox>(gui->findControl("LB_ITEMS"));
        auto description = gui->findControl("LB_DESC");
        list->setSelectedItemIndex(1);
        gui->findControl("BTN_EQUIP")->handleClick(0, 0);
        ASSERT_EQ(1u, backing->requests.size());
        const auto oldRevision = backing->requests.back().revision;
        ASSERT_FALSE(backing->result);

        host.changeTab(InGameMenuTab::None);
        host.update(0.016f);
        backing->equipment.revision = oldRevision + 1;
        backing->equipment.items[0].name = "Fresh";
        backing->equipment.items[0].description = "Fresh description";
        // Same refresh and tab-entry calls as InGameMenu::openEquipment.
        equipment->update();
        host.changeTab(InGameMenuTab::Equipment);
        gui->findControl("BTN_INV_BODY")->handleClick(0, 0);
        list->setSelectedItemIndex(1);
        host.update(0.016f);
        ASSERT_TRUE(description->isVisible());
        ASSERT_EQ(1, list->selectedItemIndex());
        ASSERT_EQ("Fresh", list->getItemAt(1).text);
        auto descriptionList = std::static_pointer_cast<ListBox>(description);
        ASSERT_GT(descriptionList->getItemCount(), 0);
        const auto freshDescription = descriptionList->getItemAt(0).text;

        // The delivered request survives reopening and can still complete in the backing.
        ASSERT_EQ(1u, backing->requests.size());
        EXPECT_EQ(oldRevision, backing->requests[0].revision);
        EXPECT_EQ(71u, backing->requests[0].handle);
        backing->equipment.items[0].stackSize = 2;
        backing->result = EquipmentRequestResult {oldRevision, EquipmentRequestOutcome::Applied};
        host.update(0.016f);
        EXPECT_TRUE(description->isVisible());
        EXPECT_EQ(1, list->selectedItemIndex());
        ASSERT_GT(descriptionList->getItemCount(), 0);
        EXPECT_EQ(freshDescription, descriptionList->getItemAt(0).text);
        EXPECT_EQ("3", list->getItemAt(1).iconText);
        EXPECT_EQ(1u, backing->requests.size());
        EXPECT_EQ(2, backing->equipment.items[0].stackSize);
        ASSERT_TRUE(backing->result);
        EXPECT_EQ(EquipmentRequestOutcome::Applied, backing->result->outcome);

        // A new request remains possible; the retained old result cannot complete it.
        gui->findControl("BTN_EQUIP")->handleClick(0, 0);
        ASSERT_EQ(2u, backing->requests.size());
        EXPECT_EQ(oldRevision + 1, backing->requests[1].revision);
        host.update(0.016f);
        EXPECT_TRUE(description->isVisible());
        EXPECT_EQ(1, list->selectedItemIndex());
        backing->equipment.items[0].stackSize = 1;
        backing->result = EquipmentRequestResult {backing->requests[1].revision, EquipmentRequestOutcome::Applied};
        host.update(0.016f);
        EXPECT_FALSE(description->isVisible());
        EXPECT_EQ(-1, list->selectedItemIndex());
        EXPECT_TRUE(list->getItemAt(0).iconText.empty()); // Single items have no count badge.
        EXPECT_EQ(1, backing->equipment.items[0].stackSize);
        EXPECT_EQ(2u, backing->requests.size());
    }
}

TEST_F(SharedPresentation, delayed_result_in_same_session_refreshes_from_backing) {
    for (auto gameId : {GameID::KotOR, GameID::TSL}) {
        SCOPED_TRACE(static_cast<int>(gameId));
        ScreenResources guis(options, scene, graphics, resources);
        auto backing = items("Pending", 81, 3);
        auto equipment = std::make_shared<Equipment>(gameId, options, services(guis),
            resources.services().strings, backing, []() {});
        equipment->init();
        InGameMenuHost host(gameId, options, services(guis), {});
        host.init();
        host.registerScreen(InGameMenuTab::Equipment, equipment);
        host.changeTab(InGameMenuTab::Equipment);
        equipment->openItems();
        auto gui = guis.screens.at(gameId == GameID::TSL ? "equip_p" : "equip");
        auto list = std::static_pointer_cast<ListBox>(gui->findControl("LB_ITEMS"));
        auto description = gui->findControl("LB_DESC");
        list->setSelectedItemIndex(1);
        gui->findControl("BTN_EQUIP")->handleClick(0, 0);
        ASSERT_EQ(1u, backing->requests.size());
        for (int i = 0; i < 3; ++i) {
            host.update(0.016f);
            EXPECT_TRUE(description->isVisible());
            EXPECT_EQ(1, list->selectedItemIndex());
            EXPECT_EQ("3", list->getItemAt(1).iconText);
        }
        backing->equipment.items[0].stackSize = 2;
        backing->result = EquipmentRequestResult {81, EquipmentRequestOutcome::Applied};
        host.update(0.016f);
        EXPECT_FALSE(description->isVisible());
        EXPECT_EQ(-1, list->selectedItemIndex());
        EXPECT_EQ("2", list->getItemAt(0).iconText);
        EXPECT_EQ(1u, backing->requests.size());
    }
}

// A footer portrait clicked over TSL's equipment page with a slot's items
// listed: the page closes the slot and lists the new leader's items, with
// its defence.
TEST_F(SharedPresentation, k2_footer_change_over_equipment_shows_the_new_character) {
    ScreenResources guis(options, scene, graphics, resources);
    auto backing = items("First leader's robe", 51, 1);
    backing->equipment.subject.present = true;
    backing->equipment.subject.defense = "12";
    auto equipment = std::make_shared<Equipment>(GameID::TSL, options, services(guis),
                                                 resources.services().strings, backing, []() {});
    equipment->init();
    InGameMenuFooter footer;
    for (auto &member : footer.members) {
        member.present = true;
    }
    std::vector<int> changes;
    auto changeCharacter = [&](int place) {
        changes.push_back(place);
        // The backing now reads the member given control.
        backing->equipment.items[0].handle = 52;
        backing->equipment.items[0].name = "Second leader's armour";
        backing->equipment.subject.defense = "17";
        ++backing->equipment.revision;
        return true;
    };
    InGameMenuHost host(GameID::TSL, options, services(guis), {}, [&]() { return footer; }, changeCharacter);
    host.init();
    host.registerScreen(InGameMenuTab::Equipment, equipment);
    host.changeTab(InGameMenuTab::Equipment);
    equipment->openItems();
    auto gui = guis.screens.at("equip_p");
    auto list = std::static_pointer_cast<ListBox>(gui->findControl("LB_ITEMS"));
    auto description = gui->findControl("LB_DESC");
    auto defense = gui->findControl("LBL_DEF");
    ASSERT_TRUE(description->isVisible());
    ASSERT_EQ(2, list->getItemCount());
    ASSERT_EQ("First leader's robe", list->getItemAt(1).text);
    ASSERT_EQ("12", defense->text().text);

    guis.screens.at("top_p")->findControl("BTN_CHANGE2")->handleClick(0, 0);
    EXPECT_EQ(std::vector<int> {1}, changes);
    EXPECT_FALSE(description->isVisible());
    ASSERT_EQ(1, list->getItemCount());
    EXPECT_EQ("Second leader's armour", list->getItemAt(0).text);
    EXPECT_EQ("17", defense->text().text);
    host.update(0.016f);
    EXPECT_EQ("Second leader's armour", list->getItemAt(0).text);
    EXPECT_EQ("17", defense->text().text);
}

TEST_F(SharedPresentation, replacing_a_pending_backing_ignores_its_late_result_even_when_revisions_match) {
    for (auto gameId : {GameID::KotOR, GameID::TSL}) {
        for (bool releaseFirst : {false, true}) {
            SCOPED_TRACE(static_cast<int>(gameId));
            SCOPED_TRACE(releaseFirst);
            ScreenResources guis(options, scene, graphics, resources);
            auto oldBacking = items("Old", 71, 3);
            auto newBacking = items("New", 71, 7);
            auto equipment = std::make_shared<Equipment>(gameId, options, services(guis),
                resources.services().strings, oldBacking, []() {});
            equipment->init();
            equipment->openItems();
            auto gui = guis.screens.at(gameId == GameID::TSL ? "equip_p" : "equip");
            auto list = std::static_pointer_cast<ListBox>(gui->findControl("LB_ITEMS"));
            auto description = gui->findControl("LB_DESC");
            list->setSelectedItemIndex(1);
            gui->findControl("BTN_EQUIP")->handleClick(0, 0);
            ASSERT_EQ(1u, oldBacking->requests.size());

            if (releaseFirst) {
                equipment->setBacking(nullptr);
                EXPECT_EQ(0, list->getItemCount());
            }
            equipment->setBacking(newBacking);
            equipment->openItems();
            list->setSelectedItemIndex(1);
            gui->findControl("BTN_EQUIP")->handleClick(0, 0);
            ASSERT_EQ(1u, newBacking->requests.size());
            ASSERT_EQ(oldBacking->requests[0].revision, newBacking->requests[0].revision);
            oldBacking->result = EquipmentRequestResult {71, EquipmentRequestOutcome::Applied};
            equipment->update(0.016f);
            EXPECT_TRUE(description->isVisible());
            EXPECT_EQ(1, list->selectedItemIndex());
            EXPECT_EQ("New", list->getItemAt(1).text);
            EXPECT_EQ("7", list->getItemAt(1).iconText);
            std::weak_ptr<SuppliedItems> released = oldBacking;
            oldBacking.reset();
            EXPECT_TRUE(released.expired());

            newBacking->equipment.items[0].stackSize = 6;
            newBacking->result = EquipmentRequestResult {71, EquipmentRequestOutcome::Applied};
            equipment->update(0.016f);
            EXPECT_FALSE(description->isVisible());
            EXPECT_EQ("6", list->getItemAt(0).iconText);
        }
    }
}

TEST_F(SharedPresentation, registration_and_availability_work_in_both_directions) {
    ScreenResources guis(options, scene, graphics, resources);
    auto backing = items("Item", 1, 1);
    auto screen = std::make_shared<InventoryMenu>(GameID::KotOR, options, services(guis), backing, []() {});
    screen->init();
    InGameMenuHost host(GameID::KotOR, options, services(guis), {});
    host.init();
    host.changeTab(InGameMenuTab::Inventory);
    EXPECT_EQ(InGameMenuTab::None, host.activeTab());
    host.setEnabled(InGameMenuTab::Inventory, false);
    host.registerScreen(InGameMenuTab::Inventory, screen);
    EXPECT_FALSE(host.available(InGameMenuTab::Inventory));
    host.setEnabled(InGameMenuTab::Inventory, true);
    EXPECT_TRUE(host.available(InGameMenuTab::Inventory));
    EXPECT_FALSE(guis.screens.at("top")->findControl("BTN_INV")->isDisabled());
    host.changeTab(InGameMenuTab::Inventory);
    EXPECT_EQ(InGameMenuTab::Inventory, host.activeTab());
    host.setEnabled(InGameMenuTab::Inventory, false);
    EXPECT_EQ(InGameMenuTab::None, host.activeTab());
    host.setEnabled(InGameMenuTab::Inventory, true);
    host.changeTab(InGameMenuTab::Inventory);
    host.registerScreen(InGameMenuTab::Inventory, nullptr);
    EXPECT_EQ(InGameMenuTab::None, host.activeTab());
    host.registerScreen(InGameMenuTab::Inventory, screen);
    host.changeTab(InGameMenuTab::Inventory);
    EXPECT_EQ(InGameMenuTab::Inventory, host.activeTab());
}

TEST_F(SharedPresentation, independent_hosts_refresh_supplied_k2_footers_on_reopening) {
    ScreenResources left(options, scene, graphics, resources), right(options, scene, graphics, resources);
    auto first = items("First", 1, 2), second = items("Second", 1, 4);
    auto inv1 = std::make_shared<InventoryMenu>(GameID::TSL, options, services(left), first, []() {});
    auto inv2 = std::make_shared<InventoryMenu>(GameID::TSL, options, services(right), second, []() {});
    inv1->init();
    inv2->init();
    InGameMenuFooter a, b;
    a.subjectPresent = b.subjectPresent = true;
    a.name = "First subject";
    b.name = "Second subject";
    a.classes[0] = "First class";
    a.levels[0] = "3";
    a.hitPoints = 25;
    a.maxHitPoints = 100;
    b.classes[0] = "Second class";
    b.levels[0] = "7";
    b.hitPoints = 75;
    b.maxHitPoints = 100;
    InGameMenuHost host1(GameID::TSL, options, services(left), {}, [&]() { return a; });
    InGameMenuHost host2(GameID::TSL, options, services(right), {}, [&]() { return b; });
    host1.init();
    host2.init();
    host1.registerScreen(InGameMenuTab::Inventory, inv1);
    host2.registerScreen(InGameMenuTab::Inventory, inv2);
    host1.changeTab(InGameMenuTab::Inventory);
    host2.changeTab(InGameMenuTab::Inventory);
    auto text = [](ScreenResources &guis, const std::string &tag) { return guis.screens.at("top_p")->findControl(tag)->text().text; };
    EXPECT_EQ("First subject", text(left, "LBL_CHARNAME"));
    EXPECT_EQ("7", text(right, "LBL_TOP_CLASS1LEVEL"));
    a = {};
    host1.changeTab(InGameMenuTab::None);
    host1.update(0.016f);
    EXPECT_FALSE(left.screens.at("top_p")->findControl("LBL_CHARNAME")->isVisible());
    a = b;
    a.name = "Replacement subject";
    host1.changeTab(InGameMenuTab::Inventory);
    host1.render();
    EXPECT_EQ("Replacement subject", text(left, "LBL_CHARNAME"));
    EXPECT_EQ("Second subject", text(right, "LBL_CHARNAME"));
}

class PresentationProbe : public PresentationGUI {
public:
    PresentationProbe(GameID gameId, const GraphicsOptions &options, PresentationServices services) :
        PresentationGUI(gameId, options, services) { _resRef = "probe"; }
    int preloads {0}, loads {0}, clicks {0};

protected:
    void preload(IGUI &gui) override {
        ++preloads;
        PresentationGUI::preload(gui);
    }
    void onGUILoaded() override {
        ++loads;
        findControl<Button>("BTN_PROBE");
    }
    void onClick(const std::string &control) override {
        ++clicks;
        PresentationGUI::onClick(control);
    }
};

TEST_F(SharedPresentation, common_initialization_preserves_virtual_preload_and_event_dispatch) {
    ScreenResources guis(options, scene, graphics, resources);
    PresentationProbe screen(GameID::KotOR, options, services(guis));
    screen.init();
    EXPECT_EQ(1, screen.preloads);
    EXPECT_EQ(1, screen.loads);
    auto gui = guis.screens.at("probe");
    const auto &extent = gui->findControl("BTN_PROBE")->extent();
    input::Event event {input::EventType::MouseButtonDown};
    event.button.button = input::MouseButton::Left;
    event.button.x = extent.left + gui->controlOffset().x + 1;
    event.button.y = extent.top + gui->controlOffset().y + 1;
    screen.handle(event);
    event.type = input::EventType::MouseButtonUp;
    screen.handle(event);
    EXPECT_EQ(1, screen.clicks);
    screen.render();
    EXPECT_EQ(1, guis.screens.at("probe")->renders);
}

} // namespace
