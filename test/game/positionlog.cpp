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

#include <chrono>

#include <gtest/gtest.h>

#include "reone/game/game.h"
#include "reone/game/object/waypoint.h"
#include "reone/game/positionlog.h"
#include "reone/graphics/animation.h"
#include "reone/graphics/model.h"
#include "reone/graphics/modelnode.h"
#include "reone/graphics/options.h"
#include "reone/resource/gff.h"
#include "reone/scene/graph.h"
#include "reone/scene/node/emitter.h"
#include "reone/scene/node/model.h"

#include "../fixtures/engine.h"
#include "../fixtures/game.h"
#include "../fixtures/scene.h"

using namespace reone;
using namespace reone::game;
using namespace reone::resource;

using testing::_;
using testing::ReturnRef;

namespace {

// An object that stands where a scene node does.
class NodeObject : public Object {
public:
    NodeObject(Game &game, ServicesView &services, std::shared_ptr<scene::SceneNode> node) :
        Object(2, ObjectType::Placeable, "test", game, services) {
        _sceneNode = std::move(node);
    }
};

// An object with a model, whose root holds an emitter of moving particles and a
// hook, and a waypoint, which has no scene node, with a log of their own.
struct LogFixture {
    TestEngine engine;
    StubConsole console;
    graphics::GraphicsOptions graphicsOptions;
    std::unique_ptr<scene::SceneGraph> graph;
    std::unique_ptr<Game> game;
    std::shared_ptr<scene::ModelSceneNode> model;
    scene::EmitterSceneNode *emitter {nullptr};
    std::vector<std::shared_ptr<Object>> objects;
    std::filesystem::path path;

    LogFixture() {
        engine.init();
        auto &services = engine.services();
        graph = std::make_unique<scene::SceneGraph>(
            "test", engine.sceneModule().renderPipelineFactory(), graphicsOptions, services.graphics, services.audio, services.resource);
        EXPECT_CALL(engine.sceneModule().graphs(), get(_)).WillRepeatedly(ReturnRef(*graph));
        game = std::make_unique<Game>(GameID::KotOR, "", engine.options(), services, console);

        auto root = std::make_shared<graphics::ModelNode>(0, "root", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
        auto source = scene::addEmitterNode(*root, 1, "emitter", graphics::ModelNode::Emitter::UpdateMode::Single, 10.0f);
        source->floatTracks()[graphics::ControllerTypes::velocity].add(0.0f, 1.0f);
        graphics::makeNode(2, "hook", true, root.get());
        model = graph->newModel(
            std::make_shared<graphics::Model>("model", 0, root, std::vector<std::shared_ptr<graphics::Animation>>(), "", 1.0f),
            scene::ModelUsage::Placeable);
        emitter = model->emitters().front();
        objects = {std::make_shared<NodeObject>(*game, services, model), game->newWaypoint()};
        path = std::filesystem::temp_directory_path() /
               ("reone-positions-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".txt");
    }

    ~LogFixture() {
        std::error_code ignored;
        std::filesystem::remove(path, ignored);
    }

    // The log's lines but the first, which gives its format, each split at its
    // spaces.
    std::vector<std::vector<std::string>> read() const {
        std::vector<std::vector<std::string>> lines;
        std::ifstream in(path);
        std::string line;
        std::getline(in, line);
        EXPECT_TRUE(line.starts_with("format ")) << line;
        while (std::getline(in, line)) {
            std::istringstream words(line);
            lines.emplace_back(std::istream_iterator<std::string>(words), std::istream_iterator<std::string>());
        }
        return lines;
    }
};

// Where a line of the log says its object is. The place follows the frame,
// the id, whether it is shown and the three columns that turn it.
glm::vec3 placeIn(const std::vector<std::string> &line) {
    return glm::vec3(std::strtof(line[12].c_str(), nullptr), std::strtof(line[13].c_str(), nullptr), std::strtof(line[14].c_str(), nullptr));
}

const std::string &partsIn(const std::vector<std::string> &line) {
    return line[15];
}

} // namespace

TEST(PositionLog, tells_a_moved_object_from_one_with_a_moved_part) {
    LogFixture fixture;
    // Not a value a short decimal holds.
    const glm::vec3 place {0.1f, 1.0f / 3.0f, -2.0f};
    {
        PositionLog log(fixture.path);
        log.writeFrame(fixture.objects, *fixture.graph);
        log.writeFrame(fixture.objects, *fixture.graph);
        scene::holdNode(*fixture.model, "emitter", {.place = glm::vec3(1.0f, 0.0f, 0.0f)});
        log.writeFrame(fixture.objects, *fixture.graph);
        fixture.objects[0]->setPosition(place);
        fixture.objects[1]->setPosition(place);
        log.writeFrame(fixture.objects, *fixture.graph);
    }

    const auto lines = fixture.read();
    ASSERT_EQ(8u, lines.size());
    for (size_t i = 0; i < lines.size(); ++i) {
        EXPECT_EQ(std::to_string(i / 2), lines[i][0]) << "line " << i;
        EXPECT_EQ(std::to_string(fixture.objects[i % 2]->id()), lines[i][1]) << "line " << i;
        EXPECT_EQ(i < 6 ? glm::vec3(0.0f) : place, placeIn(lines[i])) << "line " << i;
    }
    EXPECT_EQ(partsIn(lines[0]), partsIn(lines[2])) << "nothing moved";
    EXPECT_NE(partsIn(lines[2]), partsIn(lines[4])) << "a part of a part moved";
    EXPECT_EQ("0", partsIn(lines[1])) << "a waypoint has no parts";
}

TEST(PositionLog, tells_when_a_particle_has_moved) {
    LogFixture fixture;
    fixture.emitter->update(0.0f);
    {
        PositionLog log(fixture.path);
        log.writeFrame(fixture.objects, *fixture.graph);
        fixture.emitter->update(0.0f);
        log.writeFrame(fixture.objects, *fixture.graph);
        fixture.emitter->update(0.5f);
        log.writeFrame(fixture.objects, *fixture.graph);
    }

    const auto lines = fixture.read();
    ASSERT_EQ(6u, lines.size());
    EXPECT_EQ(partsIn(lines[0]), partsIn(lines[2]));
    EXPECT_NE(partsIn(lines[2]), partsIn(lines[4]));
}

TEST(PositionLog, tells_when_what_hangs_from_a_model_has_moved_or_is_hidden) {
    LogFixture fixture;
    auto held = fixture.graph->newModel(scene::makeHookedModel("held", {}), scene::ModelUsage::Equipment);
    fixture.model->hang("hook", held);
    {
        PositionLog log(fixture.path);
        const auto write = [&] { log.writeFrame(std::span(fixture.objects).first(1), *fixture.graph); };
        write();
        write();
        held->setLocalTransform(glm::translate(glm::vec3(1.0f, 0.0f, 0.0f)));
        write();
        held->setEnabled(false);
        write();
        held->setEnabled(true);
        write();
        fixture.model->showNode(fixture.model->model().getNodeByName("hook")->index(), false);
        write();
    }

    const auto lines = fixture.read();
    ASSERT_EQ(6u, lines.size());
    EXPECT_EQ(partsIn(lines[0]), partsIn(lines[1]));
    EXPECT_NE(partsIn(lines[1]), partsIn(lines[2])) << "it moved";
    EXPECT_NE(partsIn(lines[2]), partsIn(lines[3])) << "it is hidden";
    EXPECT_EQ(partsIn(lines[2]), partsIn(lines[4]));
    EXPECT_NE(partsIn(lines[4]), partsIn(lines[5])) << "the node it hangs from is hidden";
}

TEST(PositionLog, says_whether_an_object_and_its_parts_are_shown) {
    LogFixture fixture;
    {
        PositionLog log(fixture.path);
        log.writeFrame(fixture.objects, *fixture.graph);
        fixture.emitter->setEnabled(false);
        log.writeFrame(fixture.objects, *fixture.graph);
        fixture.objects[0]->sceneNode()->setRendered(false);
        log.writeFrame(fixture.objects, *fixture.graph);
    }

    const auto lines = fixture.read();
    ASSERT_EQ(6u, lines.size());
    EXPECT_EQ("1", lines[0][2]);
    EXPECT_EQ("1", lines[2][2]);
    EXPECT_NE(partsIn(lines[0]), partsIn(lines[2])) << "a part hidden";
    EXPECT_EQ("0", lines[4][2]);
}

// A projectile or an effect is a model in the scene that no object holds.
TEST(PositionLog, holds_the_models_that_are_no_objects) {
    LogFixture fixture;
    auto root = std::make_shared<graphics::ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto model = fixture.graph->newModel(
        std::make_shared<graphics::Model>("w_grenade", 0, root, std::vector<std::shared_ptr<graphics::Animation>>(), "", 1.0f),
        scene::ModelUsage::Projectile);
    fixture.graph->addRoot(model);
    model->setLocalTransform(glm::translate(glm::vec3(1.0f, 2.0f, 3.0f)));
    {
        PositionLog log(fixture.path);
        log.writeFrame({}, *fixture.graph);
    }

    const auto lines = fixture.read();
    ASSERT_EQ(1u, lines.size());
    EXPECT_EQ("-", lines[0][1]);
    EXPECT_EQ(glm::vec3(1.0f, 2.0f, 3.0f), placeIn(lines[0]));
    EXPECT_EQ("w_grenade", lines[0][16]);

    // The model of an object takes the object's line, and none of its own.
    {
        PositionLog log(fixture.path);
        const std::vector<std::shared_ptr<Object>> objects {std::make_shared<NodeObject>(*fixture.game, fixture.engine.services(), model)};
        log.writeFrame(objects, *fixture.graph);
    }
    ASSERT_EQ(1u, fixture.read().size());
    EXPECT_EQ("2", fixture.read()[0][1]);
}

TEST(PositionLog, keeps_an_object_whose_tag_has_a_line_break_on_one_line) {
    LogFixture fixture;
    fixture.objects[0]->setTag("drive\r\nparts");
    {
        PositionLog log(fixture.path);
        log.writeFrame(fixture.objects, *fixture.graph);
    }

    const auto lines = fixture.read();
    ASSERT_EQ(2u, lines.size());
    ASSERT_EQ(18u, lines[0].size());
    EXPECT_EQ("drive", lines[0][16]);
    EXPECT_EQ("parts", lines[0][17]);
}

TEST(PositionLog, counts_the_frames_without_objects) {
    LogFixture fixture;
    {
        PositionLog log(fixture.path);
        log.writeFrame({}, *fixture.graph);
        log.writeFrame(fixture.objects, *fixture.graph);
    }

    const auto lines = fixture.read();
    ASSERT_EQ(2u, lines.size());
    EXPECT_EQ("1", lines[0][0]);
}

TEST(PositionLog, throws_where_it_cannot_write) {
    LogFixture fixture;

    EXPECT_THROW(PositionLog(fixture.path / "missing" / "log.txt"), std::runtime_error);
}
