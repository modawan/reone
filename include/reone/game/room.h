/*
 * Copyright (c) 2020-2023 The reone project contributors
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

#pragma once

#include "reone/audio/types.h"
#include "reone/scene/node/model.h"
#include "reone/scene/node/walkmesh.h"
#include "reone/scene/user.h"

namespace reone {

namespace scene {

class GrassSceneNode;

}

namespace game {

class Object;

class Room : public scene::IUser {
public:
    /** The corners of a box that holds nothing, which every mesh widens. */
    static constexpr glm::vec3 kEmptyBoxMin {100000.0f};
    static constexpr glm::vec3 kEmptyBoxMax {-100000.0f};

    Room(
        std::string name,
        glm::vec3 position,
        std::shared_ptr<scene::ModelSceneNode> model,
        std::shared_ptr<scene::WalkmeshSceneNode> walkmesh) :
        _name(std::move(name)),
        _position(std::move(position)),
        _model(std::move(model)),
        _walkmesh(std::move(walkmesh)) {
        computeBox();
        markStaticParts();
    }

    bool isVisible() const { return _visible; }
    /**
     * Whether the room's box holds a point seen from above, edges included.
     * The box spans the room's meshes, but for animated meshes and background
     * geometry; a room without such a mesh, or whose model has no walkmesh,
     * holds no point.
     */
    bool boxHolds(const glm::vec2 &point) const;

    const std::string &name() const { return _name; }
    const glm::vec3 &position() const { return _position; }

    /**
     * Shows or hides the room's model and grass; its walkmesh and the objects
     * in it are left as they are. A model with an animation root, a node named
     * for the model with an "a" after it, keeps that node and everything under
     * it shown, as the animated part is drawn from every room.
     */
    void setVisible(bool visible);

    // Scene Nodes

    std::shared_ptr<scene::ModelSceneNode> model() const { return _model; }
    std::shared_ptr<scene::WalkmeshSceneNode> walkmesh() const { return _walkmesh; }
    std::shared_ptr<scene::GrassSceneNode> grass() const { return _grass; }
    /** Give the room its grass, shown while the room is. */
    void setGrass(std::shared_ptr<scene::GrassSceneNode> grass);

    // END Scene Nodes

    // Tenants

    /** The objects found standing over the room (see Area::determineObjectRoom); it does not decide what is drawn. */
    void addTenant(Object *object);
    void removeTenant(Object *object);
    const std::set<Object *> tenants() const { return _tenants; }

    // END Tenants

private:
    std::string _name;
    glm::vec3 _position {0.0f};
    /** See boxHolds. */
    glm::vec3 _boxMin {kEmptyBoxMin};
    glm::vec3 _boxMax {kEmptyBoxMax};

    std::set<Object *> _tenants;
    bool _visible {true};
    /** Whether the model has an animation root (see setVisible). */
    bool _animationRoot {false};
    /** The nodes of the model, by index, whose branches lie outside its animation root and are hidden with the room. */
    std::vector<uint32_t> _staticNodes;

    // Scene Nodes

    std::shared_ptr<scene::ModelSceneNode> _model;
    std::shared_ptr<scene::WalkmeshSceneNode> _walkmesh;
    std::shared_ptr<scene::GrassSceneNode> _grass;

    // END Scene Nodes

    void computeBox();
    void markStaticParts();
};

/**
 * The environment an ARE room's EnvAudio names. 0 to 22 are the EAX room types
 * in order, and 23 repeats GENERIC, though soundeax.2da labels that row
 * NOREVERB. Any other value names none, and whatever environment was loaded
 * before stays.
 */
std::optional<audio::Environment> environmentOfEnvAudio(int envAudio);

/**
 * Whether a room's EnvAudio lets unstreamed positional sounds into the reverb.
 * GENERIC's room type keeps them dry, and so do 23 and every value that names
 * no EAX room type.
 */
bool envAudioReverberates(int envAudio);

} // namespace game

} // namespace reone
