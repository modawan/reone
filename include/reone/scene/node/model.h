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

#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "reone/graphics/model.h"
#include "reone/graphics/types.h"
#include "reone/system/functionref.h"

#include "../animeventlistener.h"
#include "../animproperties.h"
#include "../cliphost.h"
#include "../node.h"
#include "../types.h"

namespace reone {

namespace graphics {

class Animation;
class LipAnimation;
class ModelNode;
class Texture;

} // namespace graphics

namespace scene {

class ClipPlayer;
class EmitterSceneNode;
class Hook;
class LightSceneNode;
class MeshSceneNode;
class ModelNodeSceneNode;
struct AnimationChannel;
struct NodePose;

class ModelSceneNode : public SceneNode, public std::enable_shared_from_this<ModelSceneNode>, private IClipHost {
public:
    /**
     * How the model looks under Force Sight: grey, grey and see-through, or
     * glowing in its glow colour.
     */
    enum class ForceSightStyle {
        Grey,
        Translucent,
        Glow
    };

    /**
     * Which line a hit test follows: a scene line, a camera's or a
     * conversation shot's, or the pointer's. The pointer meets a triangle
     * only from its front, and meets a model classified as an effect.
     */
    enum class HitTest {
        Scene,
        Pointer
    };

    /**
     * The meshes a segment can meet. Alpha-tested (punch-through) meshes count
     * as opaque: the triangle test has no per-pixel alpha, so skipping such a
     * mesh would let a segment through its solid parts as well as its holes.
     */
    enum class SegmentMeshes {
        All,    /**< drawn or not */
        Drawn,  /**< see-through ones too */
        Opaque, /**< drawn, and not see-through */
    };

    /** Where a segment first meets a model. */
    struct SegmentHit {
        float share {0.0f};      /**< of the segment's length */
        glm::vec3 normal {0.0f}; /**< of the face as the mesh is posed, by the order of its corners; of length 1 */
        const MeshSceneNode *mesh {nullptr};
    };

    /** What is below a model: a part of it, or what hangs from it. Exactly one of the two is set. */
    struct Below {
        ModelNodeSceneNode *part {nullptr};
        SceneNode *hung {nullptr};
        bool hidden {false}; /**< with the node it is at, or one above that */

        /** What hangs there, if it is a model, or null. */
        ModelSceneNode *model() const;
    };

    ModelSceneNode(
        std::shared_ptr<graphics::Model> model,
        ModelUsage usage,
        ISceneGraph &sceneGraph,
        graphics::GraphicsServices &graphicsSvc,
        audio::AudioServices &audioSvc,
        resource::ResourceServices &resourceSvc);
    ~ModelSceneNode() override;

    void init();

    void update(float dt) override;

    void renderAABB(IRenderPass &pass);

    void computeAABB();

    /**
     * Prewarm every continuous emitter in this model, so a scene that is shown
     * rather than entered does not have to build its effects up from nothing
     * in front of the viewer.
     *
     * Opt-in: nothing calls this on an ordinary model.
     */
    void prewarmEmitters();

    bool isPickable() const { return _pickable; }
    /**
     * Whether a camera passes through the model whatever it is classified
     * as: an open door's, or a placeable's whose appearance is not hit
     * checked.
     */
    bool cameraPassesThrough() const { return _cameraPassesThrough; }
    /**
     * Whether the pointer passes through the model when it cannot be
     * picked, rather than stopping there: a placeable's whose appearance
     * ignores static hit checks.
     */
    bool pointerPassesThrough() const { return _pointerPassesThrough; }

    /** The mesh, light or emitter at the node of the name, or null when there is none. A bone or a hook is no part. */
    ModelNodeSceneNode *findPart(const std::string &name);
    /** The model's own meshes, in the order of its nodes. Those of the models on it are theirs. */
    const std::vector<MeshSceneNode *> &meshes() const { return _meshes; }
    /** The model's own lights, as meshes gives its meshes. */
    const std::vector<LightSceneNode *> &lights() const { return _lights; }
    /** The model's own emitters, as meshes gives its meshes. */
    const std::vector<EmitterSceneNode *> &emitters() const { return _emitters; }
    /**
     * What is below the model in the order it is drawn, which see-through
     * geometry is composited in: a node's part, what the model's file refers
     * to there, what is below the node, and what was hung from it.
     * Skinned meshes come after the rest, and what hangs from the model itself
     * last.
     */
    const std::vector<Below> &below() const { return _below; }
    /** Visits this model, the models that hang from it, as part of it or not, those that hang from them, and so on. */
    void forEachModel(FunctionRef<void(const ModelSceneNode &)> visit) const;

    /**
     * Hides or shows nodes, by index, each with all that is below it. A skinned
     * mesh stands under the model itself, so only its own index hides it.
     */
    void showNodes(std::span<const uint32_t> indices, bool shown);
    void showNode(uint32_t index, bool shown) { showNodes({&index, 1}, shown); }

    /** Where the node of \p index is in the world, by where the model is and how it is posed now. */
    glm::mat4 nodeTransform(uint32_t index) const;
    glm::mat4 nodeTransformInverse(uint32_t index) const;
    /** Where the node of \p index is on the model, as that is posed now. */
    glm::mat4 nodeTransformOnModel(uint32_t index) const;
    glm::mat4 nodeTransformOnModelInverse(uint32_t index) const;
    /** Where the node of \p index is on its parent, as the model is posed now. */
    glm::mat4 nodeTransformOnParent(uint32_t index) const;

    /** The hook at the node of the name, or one that is gone when there is no such node. */
    Hook findHook(const std::string &name);
    /** The hook at the model's root node. */
    Hook rootHook();

    /**
     * Where the segment from \p from to \p to first meets a triangle of the
     * model's own meshes as they are posed; none when it meets none. Skinned
     * meshes, lightsaber blades and attached models are not tested; of the
     * others, those \p meshes names are, and with \p under only those at or
     * below the node of that name. With \p frontFacesOnly, a triangle is met
     * only from the side its face normal points to.
     */
    std::optional<SegmentHit> findSegmentHit(const glm::vec3 &from, const glm::vec3 &to, const std::string &under = "", SegmentMeshes meshes = SegmentMeshes::All, bool frontFacesOnly = false) const;
    /** The share of its length at which the segment first meets the model, as findSegmentHit gives it. */
    std::optional<float> intersectSegment(const glm::vec3 &from, const glm::vec3 &to, SegmentMeshes meshes = SegmentMeshes::All, bool frontFacesOnly = false) const;
    /**
     * Where the segment first meets one of the shown models attached to this
     * one that take hits of \p test, and theirs in turn, as intersectSegment
     * gives it; the model attached at \p skipped, when given, left out.
     */
    std::optional<float> intersectAttachments(const glm::vec3 &from, const glm::vec3 &to, const std::string &skipped = "", HitTest test = HitTest::Scene) const;
    /**
     * The nearer of where the segment meets the model's own meshes
     * (intersectSegment) and where it meets its attached models
     * (intersectAttachments), for \p test.
     */
    std::optional<float> intersectWithAttachments(const glm::vec3 &from, const glm::vec3 &to, HitTest test = HitTest::Scene) const;
    /**
     * Whether a hit test of \p test can meet the model: not one classified as
     * a tile or excluded from scene hits, nor, but for the pointer's, one
     * classified as an effect; nor one that stands in every room, nor one
     * faded to a quarter or less.
     */
    bool takesSceneHits(HitTest test = HitTest::Scene) const;

    const graphics::Model &model() const { return *_model; }
    ModelUsage usage() const { return _usage; }
    float drawDistance() const { return _drawDistance; }

    /**
     * Shows \p model in place of the current one. A look-at carries over
     * when the new model has its bone and ends otherwise.
     */
    void setModel(std::shared_ptr<graphics::Model> model);
    void setDrawDistance(float distance) { _drawDistance = distance; }
    void setMainTexture(std::shared_ptr<graphics::Texture> texture);
    void setEnvironmentMap(std::shared_ptr<graphics::Texture> texture);
    /**
     * Whether the alpha of the model's textures masks a reflection. It then
     * doesn't put a mesh among the blended ones, even with none to show.
     */
    void setTextureAlphaMasksReflection(bool masks) { _textureAlphaMasksReflection = masks; }
    bool textureAlphaMasksReflection() const { return _textureAlphaMasksReflection; }
    /**
     * Draws a copy of every mesh pushed out along its normals by \p offset,
     * in \p texture, over the model.
     */
    void setBumpedOutShell(std::shared_ptr<graphics::Texture> texture, float offset);
    /** Stops drawing the shell. */
    void clearBumpedOutShell();
    bool hasBumpedOutShell() const { return static_cast<bool>(_bumpedOutShellTexture); }
    const std::shared_ptr<graphics::Texture> &bumpedOutShellTexture() const { return _bumpedOutShellTexture; }
    float bumpedOutShellOffset() const { return _bumpedOutShellOffset; }
    void setPickable(bool pickable) { _pickable = pickable; }
    void setCameraPassesThrough(bool passes) { _cameraPassesThrough = passes; }
    void setPointerPassesThrough(bool passes) { _pointerPassesThrough = passes; }
    void setAnimationEventListener(IAnimationEventListener &listener) { _animEventListener = &listener; }
    /** Stops sending animation events to the listener. */
    void clearAnimationEventListener() { _animEventListener = nullptr; }
    /** Hears of the events its clips reach, once the scene's models have all moved; null when nothing listens. */
    IAnimationEventListener *animationEventListener() const { return _animEventListener; }

    // Animation

    void playAnimation(const std::string &name, std::shared_ptr<graphics::LipAnimation> lipAnim = nullptr, AnimationProperties properties = AnimationProperties());
    void playAnimation(std::shared_ptr<graphics::Animation> anim, std::shared_ptr<graphics::LipAnimation> lipAnim = nullptr, AnimationProperties properties = AnimationProperties());
    bool restartAnimation(const std::string &name);
    /**
     * Let the channels under the layers that loop the named animation, here
     * and on the attachments, play to the end of the current loop and stop
     * there, holding the last pose.
     */
    void endAnimationLoop(const std::string &name);

    void pauseAnimation();
    void resumeAnimation();
    void setAnimationTime(float time);
    /**
     * Change the speed of the channels under the layers that play the named
     * animation, here and on the attachments, without starting them over.
     */
    void setAnimationSpeed(const std::string &name, float speed);

    /**
     * Stop the channel playing the named animation, leaving every other channel
     * alone.
     *
     * Overlay animations are additive by design: playing one pushes a channel
     * and nothing ever pops it. That is fine for a fixed set of layers, but a
     * model whose overlay state changes over time - a HUD that swaps one pose
     * for another while unrelated layers keep running - would otherwise grow a
     * channel per change. Removing the outgoing animation by name keeps the set
     * bounded without disturbing the layers that should persist.
     *
     * Safe and idempotent: removing an animation that is not playing is a no-op.
     *
     * @return true if a channel was removed
     */
    bool removeAnimation(const std::string &name);

    /**
     * Let the named layer blend out from where it is, as a finished layer
     * does, leaving every other channel alone. The layer is erased once it
     * has blended out; played again before then, it starts over and blends
     * back in.
     *
     * @return true if a layer was found
     */
    bool fadeOutLayer(const std::string &name);

    /**
     * Stop every layer of this model, leaving the animations underneath and
     * the attachments' layers alone.
     */
    void removeLayers();

    /**
     * Show the base clip blending in at full weight at once, and start one
     * played before the next update at full weight, here and on the attached
     * models. For a model moved to new staging, whose last pose was shown
     * somewhere else.
     */
    void skipTransitions();

    bool isAnimationPlaying(const std::string &name) const;

    size_t animationChannelCount() const;

    bool isAnimationFinished() const;

    std::string activeAnimationName() const;

    /** The clips that play, the layers first and the newest leading. They go when the model shows another (setModel). */
    const std::vector<AnimationChannel> &animationChannels() const;

    /** The front channel under any layers, if there is one. */
    std::optional<std::reference_wrapper<const AnimationChannel>> baseAnimationChannel() const;

    // END Animation

    // Attachments

    // A model holds what it wears and what hangs from it, and they go with it
    // unless something else holds them too. Each hangs in one place: put
    // on or hung somewhere else, it comes off where it hung. One that stands in
    // the scene by itself has to leave it first (ISceneGraph::removeRoot). A
    // model without the node it is to hang from does not take it.

    /**
     * Puts a model on at the node of the name, as part of this one: a head, a
     * mask, a weapon. It takes the fade, hologram, hilite and clips given to
     * this one from then on, and counts for its size and for hits on it.
     */
    void attach(const std::string &hook, std::shared_ptr<ModelSceneNode> model);
    /** Hangs a node from that of the name, to go and turn with it and nothing more: an effect, a camera. */
    void hang(const std::string &hook, std::shared_ptr<SceneNode> node);
    /** Hangs a node from that of the index (ModelNode::index). */
    void hang(uint32_t index, std::shared_ptr<SceneNode> node);
    /** Hangs a node from the model itself, whatever its own nodes do. */
    void hang(std::shared_ptr<SceneNode> node);
    /** Takes off a node this model wears or that hangs from it. Any other stays where it is. */
    void detach(SceneNode &node);
    /** Takes off all that is at the node of the name. */
    void clearHook(const std::string &hook);

    /** The first model worn at the node of the name, or null when there is none. */
    ModelSceneNode *getAttachment(const std::string &hook);

    /** The model this one is part of by its file, which refers to this one; or this one. */
    const ModelSceneNode &wholeModel() const;
    /** Whether the file gives partial alpha to a mesh of this model or of one it refers to. An animation that changes a mesh's alpha leaves this as it was. */
    bool hasSeeThroughMesh() const;

    /** A whole-object fade applied over every mesh alpha, attachments included. */
    float fadeAlpha() const { return _fadeAlpha; }
    /** Sets the whole-object fade of this model and its attached models. */
    void setFadeAlpha(float alpha);

    // END Attachments

    // Head look-at

    /**
     * Turn the named bone toward a world point, within the horizontal and
     * vertical arcs (degrees), easing toward it over \p seconds, a time
     * constant. False when this model has no such bone. The look ends if
     * setModel swaps in a model without the bone. With \p returnViaRest, the
     * bone turns back to rest before it is let go when the look ends.
     */
    bool beginLookAt(const std::string &bone, float arcH, float arcV, bool returnViaRest, float seconds = 0.25f);
    /** Whether a look-at runs, one returning to rest not counted. */
    bool isLookingAt() const { return _lookAt && !_lookAt->returning; }
    /** Moves the world point a running look-at turns toward. */
    void setLookAtPoint(const glm::vec3 &point);
    /**
     * Let the bone go: it turns back to rest over a quarter second, if the
     * look said so, then eases into its animated pose over a quarter second.
     */
    void endLookAt();

    // END Head look-at

    // Hologram

    /**
     * Draws the model and its attached models as a hologram, in the colours
     * and lines of \p texture; without one they are drawn as usual.
     */
    void setHologramTexture(std::shared_ptr<graphics::Texture> texture);
    const std::shared_ptr<graphics::Texture> &hologramTexture() const { return _hologramTexture; }

    // END Hologram

    // Hilite

    /** Multiply the diffuse colour and add to the emissive colour of every mesh, attachments included. */
    void setHiliteColor(std::optional<glm::vec3> color);
    const std::optional<glm::vec3> &hiliteColor() const { return _hiliteColor; }

    /**
     * The model's own illumination colour: its lighting moves by twice the
     * colour less one. Attachments keep theirs.
     */
    void setIllumination(std::optional<glm::vec3> color) { _illumination = std::move(color); }
    const std::optional<glm::vec3> &illumination() const { return _illumination; }

    /** Sets how the model looks under Force Sight and, for a glowing model, its glow colour. */
    void setForceSightStyle(ForceSightStyle style, glm::vec4 glowColor = glm::vec4 {0.0f}) {
        _forceSightStyle = style;
        _forceGlowColor = glowColor;
    }
    ForceSightStyle forceSightStyle() const { return _forceSightStyle; }
    const glm::vec4 &forceGlowColor() const { return _forceGlowColor; }

    // END Hilite

private:
    friend class ModelNodeSceneNode; /**< takes the services from its model */

    /** A bone turned toward a world point, or returning to rest from one. */
    struct LookAt {
        std::string bone;
        uint32_t node {0}; /**< the bone by its index (ModelNode::index) */
        float arcH {0.0f};
        float arcV {0.0f};
        glm::vec3 point {0.0f};
        float seconds {0.25f}; /**< the time constant of the turn */
        bool returnViaRest {false};
        bool returning {false};
        float returnTime {0.0f};
        glm::quat rotation {1.0f, 0.0f, 0.0f, 0.0f};
        glm::quat returnFrom {1.0f, 0.0f, 0.0f, 0.0f};
        std::optional<glm::mat4> hungAt; /**< where in the world what the bone hangs from was as the look last turned it */
    };

    std::shared_ptr<graphics::Model> _model;
    ModelUsage _usage;

    IAnimationEventListener *_animEventListener {nullptr};
    float _drawDistance {std::numeric_limits<float>::max()};

    /** A node held at one of this model's, or at the model itself. */
    struct Link {
        std::optional<uint32_t> at; /**< by its index (ModelNode::index); none at the model itself */
        std::shared_ptr<SceneNode> node;
        ModelSceneNode *worn {nullptr}; /**< the node again when it is part of this model (attach) */
        bool ofFile {false};            /**< the model's file refers to it */
    };

    // Lookups

    std::vector<std::unique_ptr<ModelNodeSceneNode>> _parts; /**< a mesh, light or emitter each, in the order of their nodes */
    std::vector<MeshSceneNode *> _meshes;
    std::vector<LightSceneNode *> _lights;
    std::vector<EmitterSceneNode *> _emitters;
    std::vector<Link> _links; /**< in the order they were made */
    std::vector<Below> _below;
    std::vector<uint32_t> _hiddenNodes; /**< in ascending order */

    // END Lookups

    /**
     * The transform of each node on the model, by its index
     * (ModelNode::index), so a parent comes first. Made when a clip first
     * poses the model; until then each is where the model's file has it.
     */
    std::vector<glm::mat4x3> _posed;

    std::unique_ptr<ClipPlayer> _clips; /**< never null */

    // Head look-at

    std::optional<LookAt> _lookAt;

    // END Head look-at

    float _fadeAlpha {1.0f};
    bool _textureAlphaMasksReflection {false};
    std::shared_ptr<graphics::Texture> _hologramTexture;
    int _numMeshes {0}; /**< the meshes made so far, each numbered as its model's file holds it, a model it refers to included */
    std::optional<glm::vec3> _hiliteColor;
    std::optional<glm::vec3> _illumination;
    ForceSightStyle _forceSightStyle {ForceSightStyle::Grey};
    glm::vec4 _forceGlowColor {0.0f};

    // Flags

    bool _pickable {false};
    bool _cameraPassesThrough {false};
    bool _pointerPassesThrough {false};
    std::shared_ptr<graphics::Texture> _bumpedOutShellTexture;
    float _bumpedOutShellOffset {0.0f};

    // END Flags

    /** Makes the parts of the model, and those of the models its file refers to. */
    void buildParts();
    /** The place in _parts of the part at \p node, which must have one. */
    uint32_t partAt(uint32_t node) const;

    void link(Link link);
    /** The name of the node something is worn at. */
    const std::string &hookName(const Link &link) const;
    /** Whether this model's file refers to \p model, which is on it and part of it then. */
    bool refersTo(const ModelSceneNode &model) const;
    /** Puts what is below the model in order. Call it when something is hung, taken off, hidden or shown. */
    void orderBelow();

    /** Lets go of all that hangs from the model. What something else holds stays where it last was and hangs from nothing. */
    void dropLinks();
    /** Visits the models this one wears, but not those that they wear. */
    void forEachWorn(FunctionRef<void(ModelSceneNode &)> visit) const;

    // The steps of an update. Each is done by this model and those on it before
    // the next, as a part follows its node and a head turns after what it is on.

    void moveClips(float dt);
    void moveLooks(float dt);
    void moveParts(float dt);

    /** Poses the nodes as the clips have them now, a looking bone as it was last turned. */
    void pose();
    /**
     * Turns the look by \p dt seconds. \p shown is how the clips have the bone
     * on its parent, which stands at \p parent in the world. Gives how the bone
     * is posed with the look, and ends one that has let go of it.
     */
    NodePose turnLook(float dt, const NodePose &shown, const glm::mat4 &parent);

    // IClipHost

    void onClipEvent(const std::string &name) override;
    void onClipLooped(const std::string &root) override;
    AnimatedKeys animatedKeys(uint32_t node) const override;
    glm::vec3 animatedValue(uint32_t node, graphics::ControllerType type) const override;
    void setAnimatedValue(uint32_t node, graphics::ControllerType type, const glm::vec3 &value) override;

    // END IClipHost
};

} // namespace scene

} // namespace reone
