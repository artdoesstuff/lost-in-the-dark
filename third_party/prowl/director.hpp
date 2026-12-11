#pragma once

#include "types.hpp"
#include "brain.hpp"
#include <vector>
#include <algorithm>

namespace prowl {

enum class PacingPhase : uint8_t {
    BuildUp = 0,
    Peak,
    Relax,
};

// -----------------------------------------------------------------------------
// Optional Pack Coordinator & Pacing Director
// Coordinates nearby agents so they flank/cut off instead of conga-lining,
// and tracks global tension pacing.
// -----------------------------------------------------------------------------
class Director {
public:
    struct Config {
        int   maxDirectPursuers = 2;
        float flankRadius       = 18.0f;
        float tensionRiseRate   = 0.18f;
        float tensionDecayRate  = 0.08f;
    };

    Director() = default;
    explicit Director(const Config& cfg) : cfg_(cfg) {}

    struct AgentEntry {
        AgentBrain* brain = nullptr;
        Vec2        pos   = {0.0f, 0.0f};
    };

    void coordinate(float dt, Vec2 targetPos, std::vector<AgentEntry>& agents) {
        // 1. Collect active hunters sorted by distance to target
        struct Candidate {
            AgentBrain* brain;
            float       dist;
        };
        std::vector<Candidate> active;
        active.reserve(agents.size());

        float nearestDist = 999.0f;
        int   huntingCount = 0;

        for (auto& a : agents) {
            if (!a.brain) continue;
            float d = Vec2::dist(a.pos, targetPos);
            nearestDist = std::min(nearestDist, d);

            bool engaged = (a.brain->state == AiState::Hunt ||
                            a.brain->state == AiState::Flank ||
                            a.brain->state == AiState::Stalk ||
                            a.brain->memory.suspicion > 0.45f);
            if (engaged && d <= cfg_.flankRadius) {
                active.push_back({a.brain, d});
                ++huntingCount;
            } else {
                a.brain->role = TacticalRole::Unassigned;
            }
        }

        std::sort(active.begin(), active.end(),
                  [](const Candidate& a, const Candidate& b) { return a.dist < b.dist; });

        // 2. Assign roles: closest agents pursue directly; secondary agents flank/cut-off
        int pursuers = 0;
        for (const auto& c : active) {
            bool wantsFlank = (c.brain->profile.flankPreference >= 0.45f) && (c.dist > 4.0f);
            if (pursuers < cfg_.maxDirectPursuers && (!wantsFlank || pursuers == 0)) {
                c.brain->role = TacticalRole::Pursuer;
                ++pursuers;
            } else if (c.brain->profile.flankPreference > 0.15f) {
                c.brain->role = TacticalRole::Flanker;
            } else {
                c.brain->role = TacticalRole::CutOff;
            }
        }

        // 3. Update global pacing tension
        float pressure = (huntingCount > 0 || nearestDist < 8.0f) ? 1.0f : 0.0f;
        if (pressure > 0.0f) {
            tension_ = std::min(1.0f, tension_ + cfg_.tensionRiseRate * dt);
        } else {
            tension_ = std::max(0.0f, tension_ - cfg_.tensionDecayRate * dt);
        }

        if (tension_ > 0.75f)      phase_ = PacingPhase::Peak;
        else if (tension_ < 0.25f) phase_ = PacingPhase::Relax;
        else                       phase_ = PacingPhase::BuildUp;
    }

    float       tension() const { return tension_; }
    PacingPhase phase() const { return phase_; }

private:
    Config      cfg_{};
    float       tension_ = 0.0f;
    PacingPhase phase_   = PacingPhase::BuildUp;
};

} // namespace prowl
