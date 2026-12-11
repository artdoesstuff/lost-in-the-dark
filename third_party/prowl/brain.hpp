#pragma once

#include "types.hpp"
#include "nav.hpp"
#include "perception.hpp"
#include <vector>
#include <random>
#include <cmath>
#include <algorithm>

namespace prowl {

struct StepInput {
    float        dt             = 0.016f;
    Vec2         pos            = {0.0f, 0.0f};
    Vec2         homePos        = {0.0f, 0.0f};
    Vec2         targetPos      = {0.0f, 0.0f};
    Vec2         targetVel      = {0.0f, 0.0f};
    bool         hasDirectSight = false;
    bool         canMove        = true;   // e.g. false when frozen by flashlight/gaze
    bool         forceHunt      = false;  // external trigger (e.g. enraged by beam/blink)
    bool         hasThreat      = false;  // e.g. flare or danger zone to flee from
    Vec2         threatPos      = {0.0f, 0.0f};
    float        speedOverride  = -1.0f;  // >0 overrides profile speed for this tick
    const FlowField* targetFlow = nullptr;
    const std::vector<std::pair<AgentId, Vec2>>* neighbors = nullptr;
};

struct StepOutput {
    Vec2    nextPos         = {0.0f, 0.0f};
    Vec2    desiredVelocity = {0.0f, 0.0f};
    Vec2    moveTarget      = {0.0f, 0.0f};
    AiState state           = AiState::Patrol;
    float   aggression      = 0.0f;
    float   suspicion       = 0.0f;
    bool    justAlerted     = false;
    bool    wasStuck        = false;
};

// -----------------------------------------------------------------------------
// Stateful Per-Agent Brain
// Combines sensory memory, escalating aggression, A* + flow-field navigation,
// tactical flanking, corridor sweeping, and stuck recovery.
// -----------------------------------------------------------------------------
class AgentBrain {
public:
    AgentId           id      = 0;
    AggressionProfile profile = {};
    SensoryMemory     memory  = {};
    AiState           state   = AiState::Patrol;
    TacticalRole      role    = TacticalRole::Unassigned;

    explicit AgentBrain(AgentId agentId = 0, const AggressionProfile& prof = {})
        : id(agentId), profile(prof) {
        memory.reset(prof.baseAggression);
        rng_.seed(0x9E3779B9u ^ (agentId * 2654435761u));
    }

    void reset(Vec2 pos) {
        state = AiState::Patrol;
        role  = TacticalRole::Unassigned;
        memory.reset(profile.baseAggression);
        path_.clear();
        waypointIdx_  = 0;
        repathTimer_  = 0.0f;
        patrolWait_   = 0.0f;
        hasPatrolDst_ = false;
        stuck_.reset(pos);
    }

    StepOutput step(const NavMap& map, const StimulusBus& bus,
                    Pathfinder& pathfinder, const StepInput& in) {
        StepOutput out;
        out.nextPos = in.pos;
        const float dt = std::max(0.0001f, in.dt);

        const AiState prevState = state;
        memory.timeSinceSeen  += dt;
        memory.timeSinceHeard += dt;

        // ---------------------------------------------------------------------
        // 1. Perception & Aggression Update
        // ---------------------------------------------------------------------
        bool activeContact = false;

        if (in.hasDirectSight && Vec2::dist(in.pos, in.targetPos) <= profile.sightRange) {
            memory.recordSighting(in.targetPos, in.targetVel);
            memory.suspicion  = std::min(1.0f, memory.suspicion + profile.suspicionGain * 1.8f * dt);
            memory.aggression = std::min(1.0f, memory.aggression + profile.escalationRate * dt);
            activeContact = true;
        }

        if (in.forceHunt) {
            memory.recordSighting(in.targetPos, in.targetVel);
            memory.suspicion  = 1.0f;
            memory.aggression = std::min(1.0f, memory.aggression + profile.escalationRate * 1.4f * dt);
            activeContact = true;
        }

        // Listen for sound stimuli
        if (profile.hearingSensitivity > 0.01f) {
            Stimulus soundStim;
            float sStrength = 0.0f;
            if (bus.strongestFor(in.pos, stimulusBit(StimulusKind::Sound),
                                 profile.hearingRange / 10.0f, soundStim, sStrength)) {
                float eff = sStrength * profile.hearingSensitivity;
                if (eff > 0.12f) {
                    memory.recordStimulus(soundStim.pos, soundStim.vel, eff);
                    memory.suspicion  = std::min(1.0f, memory.suspicion + eff * profile.suspicionGain * 2.2f * dt);
                    memory.aggression = std::min(1.0f, memory.aggression + eff * profile.escalationRate * 0.7f * dt);
                    activeContact = true;
                }
            }
        }

        // Check light / heat attraction or repulsion
        bool repelledByStimulus = false;
        Vec2 repelOrigin{0.0f, 0.0f};

        if (std::fabs(profile.lightAffinity) > 0.05f) {
            Stimulus lightStim;
            float lStr = 0.0f;
            if (bus.strongestFor(in.pos, stimulusBit(StimulusKind::Light),
                                 profile.lightRange / 10.0f, lightStim, lStr)) {
                if (profile.lightAffinity > 0.0f && lStr > 0.15f) {
                    memory.recordStimulus(lightStim.pos, {0, 0}, lStr * profile.lightAffinity);
                    memory.suspicion  = std::min(1.0f, memory.suspicion + lStr * profile.lightAffinity * 1.6f * dt);
                    memory.aggression = std::min(1.0f, memory.aggression + lStr * profile.escalationRate * dt);
                    activeContact = true;
                } else if (profile.lightAffinity < 0.0f && lStr * (-profile.lightAffinity) > 0.28f) {
                    repelledByStimulus = true;
                    repelOrigin = lightStim.pos;
                }
            }
        }

        if (std::fabs(profile.heatAffinity) > 0.05f) {
            Stimulus heatStim;
            float hStr = 0.0f;
            if (bus.strongestFor(in.pos, stimulusBit(StimulusKind::Heat),
                                 profile.heatRange / 10.0f, heatStim, hStr)) {
                if (profile.heatAffinity > 0.0f && hStr > 0.15f) {
                    memory.recordStimulus(heatStim.pos, {0, 0}, hStr * profile.heatAffinity);
                    memory.suspicion = std::min(1.0f, memory.suspicion + hStr * 1.5f * dt);
                    activeContact = true;
                } else if (profile.heatAffinity < 0.0f && hStr * (-profile.heatAffinity) > 0.25f) {
                    repelledByStimulus = true;
                    repelOrigin = heatStim.pos;
                }
            }
        }

        if (!activeContact) {
            memory.confidence = std::max(0.0f, memory.confidence - (dt / std::max(1.0f, profile.persistenceSeconds)));
            memory.suspicion  = std::max(0.0f, memory.suspicion - profile.suspicionDecay * dt);
            memory.aggression = std::max(profile.baseAggression,
                                         memory.aggression - profile.cooldownRate * dt);
        }

        // ---------------------------------------------------------------------
        // 2. State Machine (with Hysteresis)
        // ---------------------------------------------------------------------
        bool shouldFlee = in.hasThreat || repelledByStimulus;
        Vec2 fleeFrom   = in.hasThreat ? in.threatPos : repelOrigin;

        if (shouldFlee) {
            state = AiState::Flee;
        } else if (in.forceHunt || (in.hasDirectSight && memory.suspicion > 0.35f) ||
                   (memory.hasTarget && memory.timeSinceSeen < 1.8f && memory.aggression > 0.30f)) {
            if (role == TacticalRole::Flanker || role == TacticalRole::CutOff) {
                state = AiState::Flank;
            } else if (profile.boldness < 0.45f && memory.aggression < 0.65f &&
                       Vec2::dist(in.pos, in.targetPos) > std::max(3.5f, profile.preferredRange)) {
                state = AiState::Stalk;
            } else {
                state = AiState::Hunt;
            }
        } else if (memory.hasTarget && (memory.confidence > 0.12f || memory.suspicion > 0.22f)) {
            if (state == AiState::Hunt || state == AiState::Flank || state == AiState::Stalk) {
                // Just lost direct contact -> build corridor sweep around LKP
                if (memory.searchPoints.empty()) {
                    memory.buildCorridorSweep(map, in.pos);
                }
            }
            state = AiState::Investigate;
        } else if (memory.suspicion > 0.08f) {
            state = AiState::Suspicious;
        } else {
            state = AiState::Patrol;
            memory.hasTarget = false;
            memory.searchPoints.clear();
        }

        out.justAlerted = (prevState == AiState::Patrol || prevState == AiState::Idle ||
                           prevState == AiState::Suspicious) &&
                          (state == AiState::Hunt || state == AiState::Flank ||
                           state == AiState::Investigate);

        // ---------------------------------------------------------------------
        // 3. Choose Navigation Goal & Speed for Current State
        // ---------------------------------------------------------------------
        if (!in.canMove) {
            stuck_.update(in.pos, dt, false);
            out.state      = state;
            out.aggression = memory.aggression;
            out.suspicion  = memory.suspicion;
            return out;
        }

        Vec2  goalPos = in.pos;
        float speed   = profile.patrolSpeed;
        bool  wantMove = true;

        switch (state) {
            case AiState::Flee: {
                speed = profile.fleeSpeed;
                if (in.targetFlow) {
                    goalPos = in.targetFlow->findEscapeTarget(map, in.pos, fleeFrom, 9.0f);
                } else {
                    Vec2 away = (in.pos - fleeFrom).normalized();
                    goalPos   = in.pos + away * 6.0f;
                }
                break;
            }

            case AiState::Hunt: {
                goalPos = memory.lastKnownPos;
                speed   = profile.huntSpeed + memory.aggression * profile.huntAggroBoost;
                break;
            }

            case AiState::Flank: {
                float dTarget = Vec2::dist(in.pos, in.targetPos);
                if (dTarget < 3.2f) {
                    // Close enough to commit directly
                    goalPos = in.targetPos;
                } else if (in.targetFlow) {
                    goalPos = in.targetFlow->findFlankTarget(
                        map, in.pos, memory.lastKnownPos, memory.lastKnownVel, 5.5f);
                } else {
                    goalPos = memory.lastKnownPos + memory.lastKnownVel * 1.5f;
                }
                speed = profile.huntSpeed + memory.aggression * (profile.huntAggroBoost * 0.9f);
                break;
            }

            case AiState::Stalk: {
                float dTarget = Vec2::dist(in.pos, in.targetPos);
                if (profile.preferredRange > 0.5f && dTarget < profile.preferredRange * 0.85f) {
                    wantMove = false;
                } else {
                    goalPos = memory.lastKnownPos;
                    speed   = profile.stalkSpeed;
                }
                break;
            }

            case AiState::Investigate: {
                if (memory.searchPoints.empty()) {
                    memory.buildCorridorSweep(map, in.pos);
                }
                if (memory.searchIndex < memory.searchPoints.size()) {
                    goalPos = memory.searchPoints[memory.searchIndex];
                    if (Vec2::dist(in.pos, goalPos) < 0.85f) {
                        ++memory.searchIndex;
                        repathTimer_ = 0.0f;
                    }
                } else {
                    // Finished sweeping all corridor points without re-acquiring target
                    memory.confidence = 0.0f;
                    memory.suspicion *= 0.4f;
                    memory.hasTarget  = false;
                    wantMove          = false;
                }
                speed = profile.investigateSpeed + memory.aggression * 0.45f;
                break;
            }

            case AiState::Suspicious: {
                goalPos = memory.hasTarget ? memory.lastKnownPos : in.pos;
                speed   = profile.patrolSpeed * 1.15f;
                wantMove = memory.hasTarget && (Vec2::dist(in.pos, goalPos) > 1.2f);
                break;
            }

            case AiState::Patrol:
            default: {
                if (patrolWait_ > 0.0f) {
                    patrolWait_ -= dt;
                    wantMove = false;
                } else {
                    if (!hasPatrolDst_ || Vec2::dist(in.pos, patrolDst_) < 0.85f) {
                        patrolDst_    = pickPatrolPoint(map, in.homePos, profile.patrolRadius);
                        hasPatrolDst_ = true;
                        patrolWait_   = 0.4f;
                        repathTimer_  = 0.0f;
                    }
                    goalPos = patrolDst_;
                    speed   = profile.patrolSpeed;
                }
                break;
            }
        }

        if (in.speedOverride > 0.0f) speed = in.speedOverride;
        out.moveTarget = goalPos;

        // ---------------------------------------------------------------------
        // 4. Pathfinding + Steering + Stuck Recovery
        // ---------------------------------------------------------------------
        if (wantMove) {
            repathTimer_ -= dt;
            bool needRepath = (repathTimer_ <= 0.0f) ||
                              path_.empty() ||
                              waypointIdx_ >= path_.size() ||
                              (Vec2::distSq(lastGoal_, goalPos) > 2.25f) ||
                              stuck_.stuck;

            if (needRepath) {
                Pathfinder::Options opt;
                opt.clearanceRadius = profile.bodyRadius * 0.85f;
                opt.smoothPath      = true;
                bool ok = pathfinder.findPath(map, in.pos, goalPos, path_, opt);
                waypointIdx_ = 0;
                lastGoal_    = goalPos;
                repathTimer_ = ok ? profile.repathInterval : (profile.repathInterval * 1.5f);

                if (!ok && state == AiState::Patrol) {
                    hasPatrolDst_ = false;
                }
            }

            Vec2 steerDir{0.0f, 0.0f};

            if (waypointIdx_ < path_.size()) {
                // Advance through reached waypoints
                while (waypointIdx_ + 1 < path_.size() &&
                       Vec2::dist(in.pos, path_[waypointIdx_]) < 0.48f) {
                    ++waypointIdx_;
                }
                steerDir = (path_[waypointIdx_] - in.pos).normalized();
            } else if (state == AiState::Hunt && in.targetFlow) {
                steerDir = in.targetFlow->sampleDirection(map, in.pos, false);
            } else if (state == AiState::Flee && in.targetFlow) {
                steerDir = in.targetFlow->sampleDirection(map, in.pos, true);
            } else {
                steerDir = (goalPos - in.pos).normalized();
            }

            // Agent-to-agent separation so monsters don't stack on one pixel
            if (in.neighbors && profile.separationWeight > 0.01f) {
                Vec2 sep = computeSeparation(in.pos, id, *in.neighbors, profile.separationRadius);
                if (sep.lengthSq() > 1e-5f) {
                    steerDir = (steerDir + sep * profile.separationWeight).normalized();
                }
            }

            Vec2 vel = steerDir * speed;
            Vec2 next = moveWithSlide(map, in.pos, vel, dt, profile.bodyRadius);

            bool isStuck = stuck_.update(next, dt, true);
            if (isStuck) {
                // Force immediate repath and nudge toward current tile center
                repathTimer_ = 0.0f;
                path_.clear();
                Vec2 tc = tileCenter(toGrid(in.pos));
                Vec2 nudge = (tc - in.pos).normalized() * (speed * 0.7f);
                next = moveWithSlide(map, in.pos, nudge, dt, profile.bodyRadius);
                if (state == AiState::Patrol) hasPatrolDst_ = false;
            }

            out.desiredVelocity = vel;
            out.nextPos         = next;
            out.wasStuck        = isStuck;
        } else {
            stuck_.update(in.pos, dt, false);
        }

        out.state      = state;
        out.aggression = memory.aggression;
        out.suspicion  = memory.suspicion;
        return out;
    }

    const std::vector<Vec2>& currentPath() const { return path_; }

private:
    Vec2 pickPatrolPoint(const NavMap& map, Vec2 home, float radius) {
        std::uniform_real_distribution<float> angDist(0.0f, 6.2831853f);
        std::uniform_real_distribution<float> radDist(1.8f, std::max(2.2f, radius));

        for (int attempt = 0; attempt < 16; ++attempt) {
            float a = angDist(rng_);
            float r = radDist(rng_);
            Vec2 cand = home + Vec2{std::cos(a) * r, std::sin(a) * r};
            GridCoord g = toGrid(cand);
            if (map.inBounds(g.x, g.y) && map.isPassable(g.x, g.y)) {
                return tileCenter(g);
            }
        }
        return home;
    }

    std::vector<Vec2> path_;
    size_t            waypointIdx_  = 0;
    Vec2              lastGoal_     = {0.0f, 0.0f};
    float             repathTimer_  = 0.0f;
    Vec2              patrolDst_    = {0.0f, 0.0f};
    bool              hasPatrolDst_ = false;
    float             patrolWait_   = 0.0f;
    StuckTracker      stuck_;
    std::mt19937      rng_;
};

} // namespace prowl
