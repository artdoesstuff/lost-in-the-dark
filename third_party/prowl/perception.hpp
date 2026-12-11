#pragma once

#include "types.hpp"
#include "nav.hpp"
#include <vector>
#include <algorithm>
#include <cmath>

namespace prowl {

// -----------------------------------------------------------------------------
// World Stimulus Bus
// Games emit footsteps, sprints, lights, flares, heat, damage, etc.
// -----------------------------------------------------------------------------
class StimulusBus {
public:
    void emit(const Stimulus& s) {
        Stimulus copy = s;
        if (copy.maxTtl <= 0.0f) copy.maxTtl = std::max(0.05f, copy.ttl);
        stimuli_.push_back(copy);
    }

    void emitSound(Vec2 pos, float radius, float intensity = 1.0f,
                   float ttl = 0.65f, Vec2 vel = {0, 0}, uint32_t tag = 1) {
        emit({StimulusKind::Sound, pos, vel, radius, intensity, ttl, ttl, 0, tag});
    }

    void emitLight(Vec2 pos, float radius, float intensity = 1.0f,
                   float ttl = 0.15f, uint32_t tag = 2) {
        emit({StimulusKind::Light, pos, {0, 0}, radius, intensity, ttl, ttl, 0, tag});
    }

    void emitHeat(Vec2 pos, float radius, float intensity = 1.0f,
                  float ttl = 0.15f, uint32_t tag = 2) {
        emit({StimulusKind::Heat, pos, {0, 0}, radius, intensity, ttl, ttl, 0, tag});
    }

    void update(float dt) {
        for (auto it = stimuli_.begin(); it != stimuli_.end(); ) {
            it->ttl -= dt;
            if (it->ttl <= 0.0f) it = stimuli_.erase(it);
            else ++it;
        }
    }

    void clear() { stimuli_.clear(); }

    const std::vector<Stimulus>& all() const { return stimuli_; }

    // Finds the strongest perceived stimulus matching kindMask within range.
    bool strongestFor(Vec2 listenerPos, uint32_t kindMask, float rangeMult,
                      Stimulus& outStim, float& outStrength) const {
        bool  found = false;
        float best  = 0.0f;
        for (const auto& s : stimuli_) {
            if ((stimulusBit(s.kind) & kindMask) == 0) continue;
            float effR = s.radius * rangeMult;
            if (effR <= 0.01f) continue;
            float d = Vec2::dist(listenerPos, s.pos);
            if (d > effR) continue;
            float falloff = 1.0f - (d / effR);
            float ageFade = std::clamp(s.ttl / std::max(0.05f, s.maxTtl), 0.25f, 1.0f);
            float strength = s.intensity * falloff * ageFade;
            if (strength > best) {
                best    = strength;
                outStim = s;
                found   = true;
            }
        }
        outStrength = best;
        return found;
    }

private:
    std::vector<Stimulus> stimuli_;
};

// -----------------------------------------------------------------------------
// Per-Agent Sensory Memory & Corridor Sweep Generator
// -----------------------------------------------------------------------------
struct SensoryMemory {
    bool  hasTarget      = false;
    Vec2  lastKnownPos   = {0.0f, 0.0f};
    Vec2  lastKnownVel   = {0.0f, 0.0f};
    float confidence     = 0.0f;   // 0..1 certainty of target location
    float suspicion      = 0.0f;   // 0..1 alertness before full hunt
    float aggression     = 0.15f;  // 0..1 escalating ferocity
    float timeSinceSeen  = 999.0f;
    float timeSinceHeard = 999.0f;
    float searchTimer    = 0.0f;

    std::vector<Vec2> searchPoints;
    size_t            searchIndex = 0;

    void reset(float baseAggro = 0.15f) {
        hasTarget      = false;
        confidence     = 0.0f;
        suspicion      = 0.0f;
        aggression     = baseAggro;
        timeSinceSeen  = 999.0f;
        timeSinceHeard = 999.0f;
        searchTimer    = 0.0f;
        searchPoints.clear();
        searchIndex = 0;
    }

    void recordSighting(Vec2 pos, Vec2 vel) {
        hasTarget     = true;
        lastKnownPos  = pos;
        lastKnownVel  = vel;
        confidence    = 1.0f;
        timeSinceSeen = 0.0f;
        searchPoints.clear();
        searchIndex = 0;
    }

    void recordStimulus(Vec2 pos, Vec2 vel, float strength) {
        hasTarget      = true;
        lastKnownPos   = pos;
        if (vel.lengthSq() > 0.01f) lastKnownVel = vel;
        confidence     = std::max(confidence, std::clamp(strength * 0.9f, 0.25f, 0.92f));
        timeSinceHeard = 0.0f;
        searchPoints.clear();
        searchIndex = 0;
    }

    // Generates smart search/sweep points around the Last Known Position
    // along the target's predicted velocity vector + open side corridors.
    void buildCorridorSweep(const NavMap& map, Vec2 agentPos) {
        searchPoints.clear();
        searchIndex = 0;
        if (!hasTarget) return;

        auto pushIfValid = [&](Vec2 p) {
            GridCoord g = Pathfinder::nearestPassable(map, toGrid(p), 2);
            if (!map.inBounds(g.x, g.y) || !map.isPassable(g.x, g.y)) return;
            Vec2 wp = tileCenter(g);
            for (const auto& ex : searchPoints) {
                if (Vec2::distSq(ex, wp) < 2.25f) return;
            }
            searchPoints.push_back(wp);
        };

        // 1. Exact LKP first
        pushIfValid(lastKnownPos);

        // 2. Extrapolated along target's last known velocity (where they ran around the corner)
        Vec2 dir = lastKnownVel.lengthSq() > 0.04f
                 ? lastKnownVel.normalized()
                 : (lastKnownPos - agentPos).normalized();
        if (dir.lengthSq() > 0.01f) {
            pushIfValid(lastKnownPos + dir * 3.5f);
            Vec2 side = dir.perp();
            pushIfValid(lastKnownPos + dir * 2.0f + side * 3.0f);
            pushIfValid(lastKnownPos + dir * 2.0f - side * 3.0f);
        }
    }
};

} // namespace prowl
