#pragma once

#include <cmath>
#include <cstdint>
#include <functional>
#include <algorithm>
#include <limits>

namespace prowl {

using AgentId = uint32_t;

struct Vec2 {
    float x = 0.0f;
    float y = 0.0f;

    constexpr Vec2() = default;
    constexpr Vec2(float x_, float y_) : x(x_), y(y_) {}

    constexpr Vec2 operator+(const Vec2& o) const { return {x + o.x, y + o.y}; }
    constexpr Vec2 operator-(const Vec2& o) const { return {x - o.x, y - o.y}; }
    constexpr Vec2 operator*(float s) const { return {x * s, y * s}; }
    constexpr Vec2 operator/(float s) const { return {x / s, y / s}; }
    Vec2& operator+=(const Vec2& o) { x += o.x; y += o.y; return *this; }
    Vec2& operator-=(const Vec2& o) { x -= o.x; y -= o.y; return *this; }

    constexpr float dot(const Vec2& o) const { return x * o.x + y * o.y; }
    constexpr float cross(const Vec2& o) const { return x * o.y - y * o.x; }
    constexpr Vec2  perp() const { return {-y, x}; }
    constexpr float lengthSq() const { return x * x + y * y; }
    float           length() const { return std::sqrt(lengthSq()); }

    Vec2 normalized() const {
        float l = length();
        return l > 1e-5f ? Vec2{x / l, y / l} : Vec2{0.0f, 0.0f};
    }

    static float distSq(const Vec2& a, const Vec2& b) { return (b - a).lengthSq(); }
    static float dist(const Vec2& a, const Vec2& b) { return (b - a).length(); }
    static Vec2  lerp(const Vec2& a, const Vec2& b, float t) { return a + (b - a) * t; }
};

struct GridCoord {
    int x = 0;
    int y = 0;

    constexpr bool operator==(const GridCoord& o) const { return x == o.x && y == o.y; }
    constexpr bool operator!=(const GridCoord& o) const { return !(*this == o); }
};

inline GridCoord toGrid(Vec2 p) {
    return {static_cast<int>(std::floor(p.x)), static_cast<int>(std::floor(p.y))};
}

inline Vec2 tileCenter(GridCoord c) {
    return {static_cast<float>(c.x) + 0.5f, static_cast<float>(c.y) + 0.5f};
}

// -----------------------------------------------------------------------------
// Navigation Map Adapter Interface
// Implement this or use LambdaNavMap to plug any tile/grid world into Prowl.
// -----------------------------------------------------------------------------
class NavMap {
public:
    virtual ~NavMap() = default;

    virtual int   width() const = 0;
    virtual int   height() const = 0;
    virtual bool  isPassable(int tx, int ty) const = 0;

    // Movement cost multiplier for a tile (>= 1.0f). Override to penalize water,
    // hazards, bright areas, rough terrain, etc.
    virtual float tileCost(int tx, int ty) const {
        (void)tx; (void)ty;
        return 1.0f;
    }

    // Continuous circle clearance check for local steering & LOS smoothing.
    // Default implementation tests the 4 bounding corners of the circle.
    virtual bool isPointClear(float wx, float wy, float radius) const {
        auto ok = [&](float px, float py) {
            int tx = static_cast<int>(std::floor(px));
            int ty = static_cast<int>(std::floor(py));
            return inBounds(tx, ty) && isPassable(tx, ty);
        };
        return ok(wx - radius, wy - radius) &&
               ok(wx + radius, wy - radius) &&
               ok(wx - radius, wy + radius) &&
               ok(wx + radius, wy + radius);
    }

    bool inBounds(int tx, int ty) const {
        return tx >= 0 && tx < width() && ty >= 0 && ty < height();
    }
};

// Zero-boilerplate adapter for plugging any game map via lambdas.
class LambdaNavMap final : public NavMap {
public:
    using PassableFn = std::function<bool(int, int)>;
    using CostFn     = std::function<float(int, int)>;
    using ClearFn    = std::function<bool(float, float, float)>;

    LambdaNavMap(int w, int h, PassableFn passable,
                 CostFn cost = nullptr, ClearFn clear = nullptr)
        : w_(w), h_(h), passable_(std::move(passable)),
          cost_(std::move(cost)), clear_(std::move(clear)) {}

    int   width() const override { return w_; }
    int   height() const override { return h_; }
    bool  isPassable(int tx, int ty) const override {
        return inBounds(tx, ty) && passable_(tx, ty);
    }
    float tileCost(int tx, int ty) const override {
        return cost_ ? std::max(0.1f, cost_(tx, ty)) : 1.0f;
    }
    bool  isPointClear(float wx, float wy, float radius) const override {
        return clear_ ? clear_(wx, wy, radius) : NavMap::isPointClear(wx, wy, radius);
    }

private:
    int        w_ = 0;
    int        h_ = 0;
    PassableFn passable_;
    CostFn     cost_;
    ClearFn    clear_;
};

// -----------------------------------------------------------------------------
// Stimuli & AI States
// -----------------------------------------------------------------------------
enum class StimulusKind : uint8_t {
    Sight  = 0,
    Sound  = 1,
    Light  = 2,
    Heat   = 3,
    Scent  = 4,
    Damage = 5,
    Custom = 6,
};

constexpr uint32_t stimulusBit(StimulusKind k) {
    return 1u << static_cast<uint8_t>(k);
}

constexpr uint32_t STIMULUS_ALL = 0xFFFFFFFFu;

struct Stimulus {
    StimulusKind kind      = StimulusKind::Sound;
    Vec2         pos       = {0.0f, 0.0f};
    Vec2         vel       = {0.0f, 0.0f};
    float        radius    = 10.0f;
    float        intensity = 1.0f;  // 0..1+ normalized loudness / brightness / strength
    float        ttl       = 1.0f;  // remaining lifetime in seconds
    float        maxTtl    = 1.0f;
    AgentId      sourceId  = 0;
    uint32_t     tag       = 0;     // user-defined tag (e.g., 1=player, 2=flare)
};

enum class AiState : uint8_t {
    Idle = 0,
    Patrol,
    Suspicious,
    Investigate,
    Stalk,
    Hunt,
    Flank,
    Ambush,
    Flee,
    Stunned,
};

inline const char* aiStateName(AiState s) {
    switch (s) {
        case AiState::Idle:        return "Idle";
        case AiState::Patrol:      return "Patrol";
        case AiState::Suspicious:  return "Suspicious";
        case AiState::Investigate: return "Investigate";
        case AiState::Stalk:       return "Stalk";
        case AiState::Hunt:        return "Hunt";
        case AiState::Flank:       return "Flank";
        case AiState::Ambush:      return "Ambush";
        case AiState::Flee:        return "Flee";
        case AiState::Stunned:     return "Stunned";
    }
    return "Unknown";
}

enum class TacticalRole : uint8_t {
    Unassigned = 0,
    Pursuer,   // direct pressure along shortest path
    Flanker,   // intercepts ahead of target's trajectory
    CutOff,    // holds / pinches nearby junction
    Stalker,   // shadows at preferred distance
};

// -----------------------------------------------------------------------------
// Configurable Aggression & Behavior Profile
// Tune this per enemy archetype (horror stalker, guard, rusher, sniper, etc.)
// -----------------------------------------------------------------------------
struct AggressionProfile {
    // Perception ranges & affinities
    float sightRange         = 14.0f;
    float hearingRange       = 14.0f;
    float lightRange         = 10.0f;
    float heatRange          = 10.0f;
    float hearingSensitivity = 1.0f;   // multiplier on Sound stimuli
    float sightSensitivity   = 1.0f;   // multiplier on Sight stimuli
    float lightAffinity      = 0.0f;   // >0 drawn/enraged by light, <0 repelled by light
    float heatAffinity       = 0.0f;   // >0 drawn to heat, <0 repelled by heat

    // Escalation & persistence
    float baseAggression     = 0.15f;  // resting aggression floor [0..1]
    float escalationRate     = 0.45f;  // aggression gain/sec during active contact
    float cooldownRate       = 0.10f;  // aggression decay/sec when no contact
    float suspicionGain      = 0.85f;  // suspicion gain rate from stimuli
    float suspicionDecay     = 0.16f;  // suspicion decay/sec when quiet
    float persistenceSeconds = 8.5f;   // how long to sweep/search after losing target
    float boldness           = 0.70f;  // 0=cautious stalker, 1=relentless rusher
    float flankPreference    = 0.35f;  // 0=direct chase, 1=prefers cut-off/flank routes
    float fleeThreshold      = 0.0f;   // >0 enables fleeing when threat stimulus exceeds this

    // Movement & spacing
    float patrolRadius       = 6.5f;
    float patrolSpeed        = 1.10f;
    float investigateSpeed   = 1.85f;
    float stalkSpeed         = 2.15f;
    float huntSpeed          = 3.10f;
    float huntAggroBoost     = 0.85f;  // extra speed at aggression == 1.0
    float fleeSpeed          = 3.20f;
    float bodyRadius         = 0.24f;
    float preferredRange     = 0.0f;   // 0=melee contact, >0=maintain stalking distance
    float separationRadius   = 1.15f;
    float separationWeight   = 1.40f;
    float repathInterval     = 0.35f;  // seconds between A* refreshes while pursuing
};

} // namespace prowl
