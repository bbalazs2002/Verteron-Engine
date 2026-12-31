#include "physics/PhysicsScene.h"

// Jolt must come first: its headers configure the platform for everything that follows.
#include <Jolt/Jolt.h>

#include <Jolt/Core/Factory.h>
#include <Jolt/Core/JobSystemSingleThreaded.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/ContactListener.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/RotatedTranslatedShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/RegisterTypes.h>

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <mutex>
#include <unordered_map>
#include <vector>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include "core/Log.h"
#include "physics/PhysicsComponents.h"
#include "scene/Hierarchy.h"
#include "scene/SceneComponents.h"

namespace vt {
namespace {

// --- Jolt's process-wide state: registered while at least one scene exists ------------------------------

std::mutex g_joltMutex;
u32 g_joltUsers = 0;

void JoltTrace(const char* format, ...) {
    char buffer[512];
    va_list args;
    va_start(args, format);
    std::vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);
    VT_LOG_INFO("physics: {}", buffer);
}

void AcquireJolt() {
    const std::lock_guard lock(g_joltMutex);
    if (g_joltUsers++ == 0) {
        JPH::RegisterDefaultAllocator();
        JPH::Trace = JoltTrace;
        JPH::Factory::sInstance = new JPH::Factory();
        JPH::RegisterTypes();
    }
}

void ReleaseJolt() {
    const std::lock_guard lock(g_joltMutex);
    if (--g_joltUsers == 0) {
        JPH::UnregisterTypes();
        delete JPH::Factory::sInstance;
        JPH::Factory::sInstance = nullptr;
    }
}

// --- Layers: static bodies never test against each other -------------------------------------------------

namespace layers {
constexpr JPH::ObjectLayer kNonMoving = 0;
constexpr JPH::ObjectLayer kMoving = 1;
} // namespace layers

class BroadPhaseLayers final : public JPH::BroadPhaseLayerInterface {
public:
    JPH::uint GetNumBroadPhaseLayers() const override { return 2; }
    JPH::BroadPhaseLayer GetBroadPhaseLayer(JPH::ObjectLayer layer) const override {
        return JPH::BroadPhaseLayer(static_cast<JPH::BroadPhaseLayer::Type>(layer == layers::kNonMoving ? 0 : 1));
    }
#if defined(JPH_EXTERNAL_PROFILE) || defined(JPH_PROFILE_ENABLED)
    const char* GetBroadPhaseLayerName(JPH::BroadPhaseLayer layer) const override {
        return layer.GetValue() == 0 ? "NonMoving" : "Moving";
    }
#endif
};

class ObjectVsBroadPhase final : public JPH::ObjectVsBroadPhaseLayerFilter {
public:
    bool ShouldCollide(JPH::ObjectLayer layer, JPH::BroadPhaseLayer broadPhase) const override {
        return layer == layers::kMoving || broadPhase.GetValue() == 1;
    }
};

class ObjectPairs final : public JPH::ObjectLayerPairFilter {
public:
    bool ShouldCollide(JPH::ObjectLayer a, JPH::ObjectLayer b) const override {
        return a == layers::kMoving || b == layers::kMoving;
    }
};

class NoTriggers final : public JPH::BodyFilter {
public:
    bool ShouldCollideLocked(const JPH::Body& body) const override { return !body.IsSensor(); }
};

// --- Conversions ------------------------------------------------------------------------------------------

JPH::Vec3 ToJolt(const glm::vec3& v) { return {v.x, v.y, v.z}; }
JPH::Quat ToJolt(const glm::quat& q) { return JPH::Quat(q.x, q.y, q.z, q.w).Normalized(); }
glm::vec3 ToGlm(const JPH::Vec3& v) { return {v.GetX(), v.GetY(), v.GetZ()}; }
glm::quat ToGlm(const JPH::Quat& q) { return glm::quat(q.GetW(), q.GetX(), q.GetY(), q.GetZ()); }

u64 PackEntity(Entity e) { return (static_cast<u64>(e.generation) << 32) | e.index; }
Entity UnpackEntity(u64 packed) { return Entity{static_cast<u32>(packed & 0xffffffffu), static_cast<u32>(packed >> 32)}; }

bool SamePose(const glm::vec3& p0, const glm::quat& r0, const glm::vec3& p1, const glm::quat& r1) {
    const f32 tolerance = 1e-4f * std::max(1.0f, glm::length(p0));
    return glm::length(p0 - p1) <= tolerance && std::abs(glm::dot(r0, r1)) >= 1.0f - 1e-6f;
}

bool SameScale(const glm::vec3& a, const glm::vec3& b) {
    return glm::length(a - b) <= 1e-5f * std::max(1.0f, glm::length(a));
}

// The collision shape of a collider at a world scale (absolute values; a mirrored node is not mirrored).
JPH::ShapeRefC MakeShape(const Collider& collider, const glm::vec3& worldScale, std::string& error) {
    const glm::vec3 scale = glm::max(glm::abs(worldScale), glm::vec3(1e-4f));
    JPH::ShapeRefC shape;
    switch (static_cast<ColliderShape>(collider.shape)) {
    case ColliderShape::Box: {
        const glm::vec3 half = glm::max(0.5f * collider.size * scale, glm::vec3(1e-3f));
        const f32 convexRadius = std::min(JPH::cDefaultConvexRadius, 0.5f * std::min({half.x, half.y, half.z}));
        shape = new JPH::BoxShape(ToJolt(half), convexRadius);
        break;
    }
    case ColliderShape::Sphere:
        shape = new JPH::SphereShape(std::max(collider.radius * std::max({scale.x, scale.y, scale.z}), 1e-3f));
        break;
    case ColliderShape::Capsule: {
        const f32 radius = std::max(collider.radius * std::max(scale.x, scale.z), 1e-3f);
        const f32 halfHeight = std::max(0.5f * collider.height * scale.y, 1e-3f);
        shape = new JPH::CapsuleShape(halfHeight, radius);
        break;
    }
    default:
        error = "unknown collider shape";
        return nullptr;
    }
    const glm::vec3 offset = collider.offset * worldScale;
    if (glm::length(offset) > 0.0f) {
        JPH::RotatedTranslatedShapeSettings moved(ToJolt(offset), JPH::Quat::sIdentity(), shape);
        const JPH::ShapeSettings::ShapeResult result = moved.Create();
        if (result.HasError()) {
            error = result.GetError().c_str();
            return nullptr;
        }
        shape = result.Get();
    }
    return shape;
}

// Collects contact events from Jolt's callbacks (called inside PhysicsSystem::Update).
class ContactCollector final : public JPH::ContactListener {
public:
    void OnContactAdded(const JPH::Body& a, const JPH::Body& b, const JPH::ContactManifold& manifold,
                        JPH::ContactSettings& /*settings*/) override {
        ContactEvent event;
        event.kind = ContactEventKind::Begin;
        event.a = UnpackEntity(a.GetUserData());
        event.b = UnpackEntity(b.GetUserData());
        event.normal = ToGlm(manifold.mWorldSpaceNormal);
        event.point = manifold.mRelativeContactPointsOn1.empty() ? ToGlm(manifold.mBaseOffset)
                                                                 : ToGlm(manifold.GetWorldSpaceContactPointOn1(0));
        const std::lock_guard lock(m_mutex);
        m_events.push_back(event);
    }

    void OnContactRemoved(const JPH::SubShapeIDPair& pair) override {
        const std::lock_guard lock(m_mutex);
        const auto a = m_bodies->find(pair.GetBody1ID().GetIndexAndSequenceNumber());
        const auto b = m_bodies->find(pair.GetBody2ID().GetIndexAndSequenceNumber());
        if (a == m_bodies->end() || b == m_bodies->end()) {
            return; // a body removed in this update
        }
        ContactEvent event;
        event.kind = ContactEventKind::End;
        event.a = a->second;
        event.b = b->second;
        m_events.push_back(event);
    }

    void SetBodies(const std::unordered_map<u32, Entity>* bodies) { m_bodies = bodies; }
    void TakeInto(std::vector<ContactEvent>& out) {
        const std::lock_guard lock(m_mutex);
        out.insert(out.end(), m_events.begin(), m_events.end());
        m_events.clear();
    }

private:
    std::mutex m_mutex;
    std::vector<ContactEvent> m_events;
    const std::unordered_map<u32, Entity>* m_bodies = nullptr;
};

// One entity's body and what it was made from (a change rebuilds it).
struct BodyRecord {
    JPH::BodyID id;
    bool hasRigidBody = false;
    RigidBody body;
    Collider collider;
    glm::vec3 scale{1.0f};
    glm::vec3 position{0.0f}; // the world pose the body and the node last agreed on
    glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
    bool kinematicTarget = false; // a kinematic body moves to (position, rotation) during the next steps
    bool seen = false;
};

BodyMotion MotionOf(const BodyRecord& record) {
    return record.hasRigidBody ? static_cast<BodyMotion>(std::min(record.body.motion, 2u)) : BodyMotion::Static;
}

} // namespace

struct PhysicsScene::Impl {
    explicit Impl(const PhysicsSettings& s) : settings(s), temp(8u << 20), jobs(JPH::cMaxPhysicsJobs) {
        system.Init(settings.maxBodies, 0, 65536, 16384, broadPhase, objectVsBroadPhase, objectPairs);
        system.SetGravity(ToJolt(settings.gravity));
        system.SetContactListener(&contacts);
        contacts.SetBodies(&bodyEntities);
    }

    ~Impl() {
        JPH::BodyInterface& bodies = system.GetBodyInterface();
        for (auto& [entity, record] : records) {
            bodies.RemoveBody(record.id);
            bodies.DestroyBody(record.id);
        }
    }

    JPH::BodyInterface& Bodies() { return system.GetBodyInterface(); }
    const JPH::BodyInterface& Bodies() const { return system.GetBodyInterface(); }

    // The dynamic body of `entity`, if it has one.
    std::optional<JPH::BodyID> Dynamic(Entity entity) const {
        const auto it = records.find(entity);
        if (it == records.end() || MotionOf(it->second) != BodyMotion::Dynamic) {
            return std::nullopt;
        }
        return it->second.id;
    }

    std::optional<JPH::BodyID> Any(Entity entity) const {
        const auto it = records.find(entity);
        return it == records.end() ? std::nullopt : std::optional<JPH::BodyID>(it->second.id);
    }

    void Destroy(BodyRecord& record) {
        bodyEntities.erase(record.id.GetIndexAndSequenceNumber());
        Bodies().RemoveBody(record.id);
        Bodies().DestroyBody(record.id);
    }

    bool Create(Entity entity, BodyRecord& record) {
        std::string error;
        const JPH::ShapeRefC shape = MakeShape(record.collider, record.scale, error);
        if (shape == nullptr) {
            VT_LOG_WARN("physics: entity {} has no body: {}", entity.index, error);
            return false;
        }
        const BodyMotion motion = MotionOf(record);
        const JPH::EMotionType type = motion == BodyMotion::Dynamic     ? JPH::EMotionType::Dynamic
                                      : motion == BodyMotion::Kinematic ? JPH::EMotionType::Kinematic
                                                                        : JPH::EMotionType::Static;
        JPH::BodyCreationSettings create(shape, ToJolt(record.position), ToJolt(record.rotation), type,
                                         motion == BodyMotion::Static ? layers::kNonMoving : layers::kMoving);
        create.mUserData = PackEntity(entity);
        create.mIsSensor = record.collider.trigger;
        create.mCollideKinematicVsNonDynamic = record.collider.trigger && motion == BodyMotion::Kinematic;
        if (record.hasRigidBody) {
            const RigidBody& rb = record.body;
            create.mFriction = std::max(rb.friction, 0.0f);
            create.mRestitution = std::clamp(rb.restitution, 0.0f, 1.0f);
            create.mLinearDamping = std::max(rb.linearDamping, 0.0f);
            create.mAngularDamping = std::max(rb.angularDamping, 0.0f);
            create.mGravityFactor = rb.gravityScale;
            create.mAllowSleeping = rb.allowSleeping;
            create.mMotionQuality = rb.continuous ? JPH::EMotionQuality::LinearCast : JPH::EMotionQuality::Discrete;
            if (motion == BodyMotion::Dynamic && rb.lockRotation) {
                create.mAllowedDOFs = JPH::EAllowedDOFs::TranslationX | JPH::EAllowedDOFs::TranslationY |
                                      JPH::EAllowedDOFs::TranslationZ;
            }
            if (motion == BodyMotion::Dynamic) {
                create.mOverrideMassProperties = JPH::EOverrideMassProperties::CalculateInertia;
                create.mMassPropertiesOverride.mMass = std::max(rb.mass, 1e-3f);
            }
        }
        const JPH::BodyID id = Bodies().CreateAndAddBody(create, motion == BodyMotion::Static ? JPH::EActivation::DontActivate
                                                                                             : JPH::EActivation::Activate);
        if (id.IsInvalid()) {
            VT_LOG_WARN("physics: entity {} has no body: the body limit ({}) is reached", entity.index, settings.maxBodies);
            return false;
        }
        record.id = id;
        bodyEntities[id.GetIndexAndSequenceNumber()] = entity;
        return true;
    }

    void Sync(World& world) {
        for (auto& [entity, record] : records) {
            record.seen = false;
        }
        std::vector<Entity> colliders;
        world.Select<Collider, LocalTransform>().EachWithEntity(
            [&](Entity entity, const Collider&, const LocalTransform&) { colliders.push_back(entity); });
        for (const Entity entity : colliders) {
            const Collider& collider = *world.GetConst<Collider>(entity);
            const RigidBody* rigidBody = world.GetConst<RigidBody>(entity);
            const LocalTransform pose = Decompose(WorldMatrix(world, entity));
            auto it = records.find(entity);
            const bool changed = it == records.end() || it->second.collider != collider ||
                                 it->second.hasRigidBody != (rigidBody != nullptr) ||
                                 (rigidBody != nullptr && it->second.body != *rigidBody) ||
                                 !SameScale(it->second.scale, pose.scale);
            if (changed) {
                if (it != records.end()) {
                    Destroy(it->second);
                    records.erase(it);
                }
                BodyRecord record;
                record.collider = collider;
                record.hasRigidBody = rigidBody != nullptr;
                record.body = rigidBody != nullptr ? *rigidBody : RigidBody{};
                record.scale = pose.scale;
                record.position = pose.position;
                record.rotation = pose.rotation;
                record.seen = true;
                if (Create(entity, record)) {
                    records.emplace(entity, record);
                }
                continue;
            }
            BodyRecord& record = it->second;
            record.seen = true;
            if (SamePose(record.position, record.rotation, pose.position, pose.rotation)) {
                continue;
            }
            // Moved from outside: follow the node.
            record.position = pose.position;
            record.rotation = pose.rotation;
            if (MotionOf(record) == BodyMotion::Kinematic) {
                record.kinematicTarget = true;
            } else {
                Bodies().SetPositionAndRotation(record.id, ToJolt(pose.position), ToJolt(pose.rotation),
                                                MotionOf(record) == BodyMotion::Dynamic ? JPH::EActivation::Activate
                                                                                        : JPH::EActivation::DontActivate);
            }
        }
        for (auto it = records.begin(); it != records.end();) {
            if (!it->second.seen) {
                Destroy(it->second);
                it = records.erase(it);
            } else {
                ++it;
            }
        }
    }

    void Step(f32 seconds) {
        const bool pushing = globalAcceleration != glm::vec3(0.0f) || globalForce != glm::vec3(0.0f);
        for (auto& [entity, record] : records) {
            if (record.kinematicTarget) {
                Bodies().MoveKinematic(record.id, ToJolt(record.position), ToJolt(record.rotation), seconds);
            }
            if (pushing && MotionOf(record) == BodyMotion::Dynamic) {
                // Jolt clears the accumulated force after each step: the scene's forces are added every step
                // (this also keeps the pushed bodies awake).
                const f32 mass = std::max(record.body.mass, 1e-3f);
                Bodies().AddForce(record.id, ToJolt(globalAcceleration * mass + globalForce));
            }
        }
        const JPH::EPhysicsUpdateError result = system.Update(seconds, 1, &temp, &jobs);
        if (result != JPH::EPhysicsUpdateError::None) {
            VT_LOG_WARN("physics: the step ran out of room (error {}); raise the limits", static_cast<u32>(result));
        }
    }

    // Writes the poses of active dynamic and kinematic bodies back to their nodes.
    void WriteBack(World& world) {
        for (auto& [entity, record] : records) {
            const BodyMotion motion = MotionOf(record);
            if (motion == BodyMotion::Static) {
                continue;
            }
            if (motion == BodyMotion::Kinematic) {
                if (record.kinematicTarget && !Bodies().IsActive(record.id)) {
                    record.kinematicTarget = false; // arrived
                }
                continue; // the node leads a kinematic body
            }
            if (!Bodies().IsActive(record.id) || !world.IsAlive(entity)) {
                continue;
            }
            JPH::RVec3 position;
            JPH::Quat rotation;
            Bodies().GetPositionAndRotation(record.id, position, rotation);
            record.position = ToGlm(position);
            record.rotation = glm::normalize(ToGlm(rotation));
            const glm::mat4 target = glm::translate(glm::mat4(1.0f), record.position) * glm::mat4_cast(record.rotation) *
                                     glm::scale(glm::mat4(1.0f), record.scale);
            LocalTransform* local = world.Get<LocalTransform>(entity);
            if (local != nullptr) {
                *local = LocalForWorld(world, ParentOf(world, entity), target);
            }
        }
    }

    PhysicsSettings settings;
    BroadPhaseLayers broadPhase;
    ObjectVsBroadPhase objectVsBroadPhase;
    ObjectPairs objectPairs;
    JPH::TempAllocatorImplWithMallocFallback temp;
    JPH::JobSystemSingleThreaded jobs;
    JPH::PhysicsSystem system;
    ContactCollector contacts;
    std::unordered_map<Entity, BodyRecord> records;
    std::unordered_map<u32, Entity> bodyEntities; // Jolt body id -> entity (contact removal events)
    std::vector<ContactEvent> frameContacts;
    f32 accumulator = 0.0f;
    u32 stepsLastUpdate = 0;
    glm::vec3 globalAcceleration{0.0f}; // the scene's acceleration-mode forces, summed
    glm::vec3 globalForce{0.0f};        // the scene's force-mode forces, summed (newtons)
};

// Jolt is registered before the Impl (and its PhysicsSystem) exists and unregistered after it is gone.
PhysicsScene::PhysicsScene(const PhysicsSettings& settings) {
    AcquireJolt();
    m_impl = std::make_unique<Impl>(settings);
}

PhysicsScene::~PhysicsScene() {
    m_impl.reset();
    ReleaseJolt();
}

void PhysicsScene::Sync(World& world) {
    m_impl->Sync(world);
}

void PhysicsScene::Update(World& world, f32 deltaSeconds) {
    Impl& s = *m_impl;
    s.frameContacts.clear();
    s.Sync(world);
    const f32 step = s.settings.stepSeconds;
    s.accumulator += std::clamp(deltaSeconds, 0.0f, step * static_cast<f32>(kMaxStepsPerUpdate));
    s.stepsLastUpdate = 0;
    while (s.accumulator >= step && s.stepsLastUpdate < kMaxStepsPerUpdate) {
        s.Step(step);
        s.accumulator -= step;
        ++s.stepsLastUpdate;
    }
    s.accumulator = std::min(s.accumulator, step); // a long frame drops time instead of spiralling
    s.contacts.TakeInto(s.frameContacts);
    if (s.stepsLastUpdate > 0) {
        s.WriteBack(world);
    }
}

void PhysicsScene::SetScenePhysics(const ScenePhysics& physics) {
    m_impl->system.SetGravity(ToJolt(physics.Gravity()));
    m_impl->globalAcceleration = glm::vec3(0.0f);
    m_impl->globalForce = glm::vec3(0.0f);
    for (const GlobalForce& force : physics.forces) {
        (force.mode == GlobalForceMode::Force ? m_impl->globalForce : m_impl->globalAcceleration) += force.Vector();
    }
}

PhysicsStats PhysicsScene::Stats() const {
    PhysicsStats stats;
    stats.bodies = m_impl->system.GetNumBodies();
    stats.activeBodies = m_impl->system.GetNumActiveBodies(JPH::EBodyType::RigidBody);
    stats.stepsLastUpdate = m_impl->stepsLastUpdate;
    return stats;
}

std::optional<RayHit> PhysicsScene::Raycast(const glm::vec3& origin, const glm::vec3& direction, f32 maxDistance) const {
    const f32 length = glm::length(direction);
    if (!(length > 0.0f) || !(maxDistance > 0.0f) || !std::isfinite(maxDistance)) {
        return std::nullopt;
    }
    const glm::vec3 reach = direction / length * maxDistance;
    const JPH::RRayCast ray(ToJolt(origin), ToJolt(reach));
    JPH::RayCastResult result;
    const NoTriggers filter;
    if (!m_impl->system.GetNarrowPhaseQuery().CastRay(ray, result, {}, {}, filter)) {
        return std::nullopt;
    }
    const JPH::BodyLockRead lock(m_impl->system.GetBodyLockInterface(), result.mBodyID);
    if (!lock.Succeeded()) {
        return std::nullopt;
    }
    const JPH::Body& body = lock.GetBody();
    const JPH::RVec3 point = ray.GetPointOnRay(result.mFraction);
    RayHit hit;
    hit.entity = UnpackEntity(body.GetUserData());
    hit.point = ToGlm(point);
    hit.normal = ToGlm(body.GetWorldSpaceSurfaceNormal(result.mSubShapeID2, point));
    hit.distance = result.mFraction * maxDistance;
    return hit;
}

std::span<const ContactEvent> PhysicsScene::Contacts() const {
    return m_impl->frameContacts;
}

bool PhysicsScene::AddForce(Entity entity, const glm::vec3& force) {
    const std::optional<JPH::BodyID> id = m_impl->Dynamic(entity);
    if (id) {
        m_impl->Bodies().AddForce(*id, ToJolt(force));
    }
    return id.has_value();
}

bool PhysicsScene::AddTorque(Entity entity, const glm::vec3& torque) {
    const std::optional<JPH::BodyID> id = m_impl->Dynamic(entity);
    if (id) {
        m_impl->Bodies().AddTorque(*id, ToJolt(torque));
    }
    return id.has_value();
}

bool PhysicsScene::AddImpulse(Entity entity, const glm::vec3& impulse) {
    const std::optional<JPH::BodyID> id = m_impl->Dynamic(entity);
    if (id) {
        m_impl->Bodies().AddImpulse(*id, ToJolt(impulse));
    }
    return id.has_value();
}

bool PhysicsScene::SetLinearVelocity(Entity entity, const glm::vec3& velocity) {
    const std::optional<JPH::BodyID> id = m_impl->Dynamic(entity);
    if (id) {
        m_impl->Bodies().SetLinearVelocity(*id, ToJolt(velocity));
    }
    return id.has_value();
}

bool PhysicsScene::SetAngularVelocity(Entity entity, const glm::vec3& velocity) {
    const std::optional<JPH::BodyID> id = m_impl->Dynamic(entity);
    if (id) {
        m_impl->Bodies().SetAngularVelocity(*id, ToJolt(velocity));
    }
    return id.has_value();
}

std::optional<glm::vec3> PhysicsScene::LinearVelocity(Entity entity) const {
    const std::optional<JPH::BodyID> id = m_impl->Any(entity);
    return id ? std::optional<glm::vec3>(ToGlm(m_impl->Bodies().GetLinearVelocity(*id))) : std::nullopt;
}

std::optional<glm::vec3> PhysicsScene::AngularVelocity(Entity entity) const {
    const std::optional<JPH::BodyID> id = m_impl->Any(entity);
    return id ? std::optional<glm::vec3>(ToGlm(m_impl->Bodies().GetAngularVelocity(*id))) : std::nullopt;
}

glm::vec3 PhysicsScene::Gravity() const {
    return ToGlm(m_impl->system.GetGravity());
}

void PhysicsScene::SetGravity(const glm::vec3& gravity) {
    m_impl->system.SetGravity(ToJolt(gravity));
}

} // namespace vt
