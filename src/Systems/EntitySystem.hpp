#pragma once
#include "../Core/Config.hpp"
#include "../Core/Types.hpp"
#include "../World/CaveGenerator.hpp"
#include "AudioEngine.hpp"
#include <prowl/prowl.hpp>
#include <vector>
#include <unordered_map>
#include <cmath>
#include <random>
#include <algorithm>
#include <functional>

namespace litd {

class EntitySystem {
public:
    using MsgCallback = std::function<void(const std::string&, float)>;

    void reset() {
        brains_.clear();
        stimuli_.clear();
        nextAiId_         = 1;
        flowRebuildTimer_ = 0.0f;
        hallucinationTimer_ = 8.0f;
        blinkTrapArmed_     = false;
    }

    float update(float dt,
                 std::vector<Entity>& entities,
                 PlayerState& p,
                 const WorldMap& map,
                 AudioEngine& audio,
                 const MsgCallback& pushMsg) {
        float nearestDist = 99.0f;

        p.hudGlitch = std::max(0.0f, p.hudGlitch - dt);
        updateHallucinations(dt, entities, p, map, audio, pushMsg);

        // 1. Build Prowl navigation adapter for the current WorldMap
        prowl::LambdaNavMap nav(
            WorldMap::W, WorldMap::H,
            [&map](int tx, int ty) {
                return !isSolidTile(map.tileAt(tx, ty));
            },
            [&map](int tx, int ty) {
                float wx = static_cast<float>(tx) + 0.5f;
                float wy = static_cast<float>(ty) + 0.5f;
                // Slightly penalize deep water so entities prefer dry tunnels when equal
                return map.isWaterAt(wx, wy) ? 1.45f : 1.0f;
            },
            [&map](float wx, float wy, float radius) {
                return map.isWalkable(wx, wy, radius);
            }
        );

        // 2. Update StimulusBus & emit player/world stimuli
        stimuli_.update(dt);
        emitWorldStimuli(p, map);

        // 3. Periodically refresh bounded Dijkstra FlowField around the player
        flowRebuildTimer_ -= dt;
        if (flowRebuildTimer_ <= 0.0f) {
            playerFlow_.build(nav, toProwl(p.pos), 38.0f);
            flowRebuildTimer_ = 0.25f;
        }

        // 4. Ensure every active non-Phantom entity has a Prowl AgentBrain & neighbor table
        neighbors_.clear();
        directorEntries_.clear();
        neighbors_.reserve(entities.size());
        directorEntries_.reserve(entities.size());

        for (auto& e : entities) {
            if (!e.active || e.type == EntityType::Phantom) continue;
            if (e.aiId == 0) e.aiId = nextAiId_++;
            auto it = brains_.find(e.aiId);
            if (it == brains_.end()) {
                it = brains_.emplace(e.aiId, prowl::AgentBrain(e.aiId, profileFor(e.type))).first;
                it->second.reset(toProwl(e.pos));
            }
            neighbors_.push_back({e.aiId, toProwl(e.pos)});
            directorEntries_.push_back({&it->second, toProwl(e.pos)});
        }

        // 5. Coordinate flanking / pursuit roles via Prowl Director
        director_.coordinate(dt, toProwl(p.pos), directorEntries_);

        // 6. Step each entity
        for (auto it = entities.begin(); it != entities.end(); ) {
            Entity& e = *it;
            if (!e.active) { ++it; continue; }

            Vec2 toPlayer = p.pos - e.pos;
            float dist = toPlayer.length();
            if (e.type != EntityType::Phantom)
                nearestDist = std::min(nearestDist, dist);

            float angleToEnt = std::atan2(e.pos.y - p.pos.y, e.pos.x - p.pos.x);
            float diff = wrapAngle(angleToEnt - p.angle);
            bool hasLos = prowl::hasLineOfSight(toProwl(p.pos), toProwl(e.pos), nav);
            bool inView = std::fabs(diff) < 0.44f && dist < 12.5f && hasLos;
            bool inBeam = inView && p.flashlightOn && p.flashlightFlicker > 0.5f && std::fabs(diff) < 0.26f;
            e.seenThisFrame = inView;

            float flareDist = 99.0f;
            Vec2 nearestFlare{0, 0};
            for (const auto& f : map.flares) {
                float fd = (f.pos - e.pos).length();
                if (fd < flareDist) { flareDist = fd; nearestFlare = f.pos; }
            }

            e.audioTimer -= dt;
            e.stateTimer += dt;

            // Phantom hallucination behavior (still lightweight & vanishes on gaze/blink)
            if (e.type == EntityType::Phantom) {
                if (inBeam || p.blinkAmount > 0.72f || e.stateTimer > 6.5f || dist < 1.25f) {
                    if (dist < 1.5f) {
                        p.sanity = std::max(0.0f, p.sanity - 7.0f);
                        p.fractureFlash = 0.75f;
                        p.hudGlitch = 2.0f;
                        audio.playOneShot(SfxId::MimicWhisper, 0.75f);
                    }
                    it = entities.erase(it);
                    continue;
                }
                prowl::Vec2 next = prowl::moveWithSlide(
                    nav, toProwl(e.pos), toProwl((p.pos - e.pos).normalized() * 1.45f), dt, 0.22f);
                e.pos = fromProwl(next);
                ++it;
                continue;
            }

            auto& brain = brains_.at(e.aiId);

            // Build Prowl StepInput tailored to each entity's signature counterplay
            prowl::StepInput in;
            in.dt         = dt;
            in.pos        = toProwl(e.pos);
            in.homePos    = toProwl(e.homePos);
            in.targetPos  = toProwl(p.pos);
            in.targetVel  = toProwl(p.vel);
            in.targetFlow = &playerFlow_;
            in.neighbors  = &neighbors_;

            switch (e.type) {
                case EntityType::StillHunter: {
                    // Blind to motionless players; hunts & sweeps corridors from footsteps/sprints
                    in.hasDirectSight = (dist < 11.5f && hasLos && p.speed > 0.35f);
                    if (p.sprinting && dist < 12.0f) in.speedOverride = 3.55f + brain.memory.aggression * 0.5f;
                    if (dist < 14.0f && e.audioTimer <= 0.0f) {
                        audio.playSpatial(SfxId::StillRumble, e.pos, p.pos, p.angle, 16.0f, 0.9f);
                        e.audioTimer = (brain.state == prowl::AiState::Hunt || brain.state == prowl::AiState::Flank) ? 2.1f : 3.4f;
                    }
                    break;
                }

                case EntityType::BlinkFeeder: {
                    // Surges around corners when player blinks or flashlight is off/flickering
                    bool canSurge = (p.blinkAmount > 0.5f) || !p.flashlightOn || (p.flashlightFlicker < 0.4f);
                    in.canMove        = canSurge || (dist > 16.0f);
                    in.hasDirectSight = hasLos && dist < 15.0f;
                    in.forceHunt      = canSurge && dist < 15.5f;
                    if (canSurge && dist < 15.5f && e.audioTimer <= 0.0f) {
                        audio.playSpatial(SfxId::BlinkScreech, e.pos, p.pos, p.angle, 15.0f, 0.88f);
                        e.audioTimer = 1.85f;
                    }
                    break;
                }

                case EntityType::TorchHater: {
                    // Enraged by direct flashlight beam; aggressively pursues & sweeps around corners
                    in.hasDirectSight = hasLos && dist < 14.0f && p.flashlightOn;
                    in.forceHunt      = inBeam;
                    if (inBeam && e.audioTimer <= 0.0f) {
                        audio.playSpatial(SfxId::TorchScrape, e.pos, p.pos, p.angle, 16.0f, 0.95f);
                        e.audioTimer = 1.6f;
                    }
                    break;
                }

                case EntityType::Mimic: {
                    // Drains sanity when seen; stalks & flanks through side corridors when not watched
                    if (inView && dist < 9.5f) {
                        p.sanity = std::max(0.0f, p.sanity - 10.5f * dt);
                        if (p.sanity < 40.0f) {
                            p.fractureFlash = std::max(p.fractureFlash, 0.28f);
                            p.hudGlitch = std::max(p.hudGlitch, 0.6f);
                        }
                    }
                    in.canMove        = !inView;
                    in.hasDirectSight = !inView && dist < 13.5f && hasLos;
                    if (dist < 14.0f && e.audioTimer <= 0.0f) {
                        audio.playSpatial(SfxId::MimicWhisper, e.pos, p.pos, p.angle, 15.0f, 0.85f);
                        e.audioTimer = 3.6f;
                    }
                    break;
                }

                case EntityType::FrostWeep: {
                    // Flees flares around corners; refuses to enter Geothermal biome; chills player
                    if (flareDist < 6.0f) {
                        in.hasThreat = true;
                        in.threatPos = toProwl(nearestFlare);
                    }
                    bool playerInHeat = (p.currentBiome == Biome::Geothermal);
                    in.hasDirectSight = !playerInHeat && hasLos && dist < 13.5f;
                    if (dist < 5.5f && !playerInHeat) {
                        p.bodyTemp = std::max(cfg::TEMP_MIN, p.bodyTemp - 0.68f * dt);
                    }
                    if (dist < 14.0f && e.audioTimer <= 0.0f) {
                        audio.playSpatial(SfxId::FrostWail, e.pos, p.pos, p.angle, 15.0f, 0.85f);
                        e.audioTimer = 3.5f;
                    }
                    break;
                }

                case EntityType::VentLurker: {
                    // Drawn to flares (heatAffinity > 0); avoids deep water; hunts dry footsteps
                    bool playerSafeInWater = p.inWater && !p.sprinting;
                    in.hasDirectSight = !playerSafeInWater && hasLos && dist < 12.5f && (!p.crouching || p.sprinting);
                    if (dist < 14.0f && e.audioTimer <= 0.0f) {
                        audio.playSpatial(SfxId::VentHiss, e.pos, p.pos, p.angle, 15.0f, 0.85f);
                        e.audioTimer = 2.9f;
                    }
                    break;
                }

                default: break;
            }

            prowl::StepOutput out = brain.step(nav, stimuli_, pathfinder_, in);

            // Keep FrostWeep out of Geothermal tiles
            Vec2 nextPos = fromProwl(out.nextPos);
            if (e.type == EntityType::FrostWeep &&
                map.sampleBiomeWeights(nextPos.x, nextPos.y).dominant() == Biome::Geothermal &&
                map.sampleBiomeWeights(e.pos.x, e.pos.y).dominant() != Biome::Geothermal) {
                nextPos = e.pos;
            }

            e.vel   = fromProwl(out.desiredVelocity);
            e.pos   = nextPos;
            e.aggro = out.aggression;

            // Play an immediate alert sting when an entity locks onto the player
            if (out.justAlerted && dist < 16.0f && e.audioTimer <= 0.4f) {
                audio.playSpatial(sfxFor(e.type), e.pos, p.pos, p.angle, 16.0f, 0.95f);
                e.audioTimer = 1.6f;
            }

            // Recompute post-move distance for contact strike
            dist = (p.pos - e.pos).length();
            if (dist < 0.72f) {
                p.hp -= 34.0f;
                p.sanity = std::max(0.0f, p.sanity - 15.0f);
                p.damageFlash   = 1.0f;
                p.fractureFlash = 0.88f;
                p.hudGlitch     = 1.8f;
                audio.playOneShot(SfxId::HorrorStinger, 0.95f);
                pushMsg(std::string(entityName(e.type)) + " struck you in the dark!", 3.0f);
                e.pos   = e.homePos;
                e.aggro = 0.0f;
                brain.reset(toProwl(e.homePos));
            }

            ++it;
        }

        return nearestDist;
    }

private:
    prowl::Pathfinder  pathfinder_;
    prowl::FlowField   playerFlow_;
    prowl::StimulusBus stimuli_;
    prowl::Director    director_;
    std::unordered_map<uint32_t, prowl::AgentBrain> brains_;
    std::vector<std::pair<prowl::AgentId, prowl::Vec2>> neighbors_;
    std::vector<prowl::Director::AgentEntry> directorEntries_;
    uint32_t nextAiId_          = 1;
    float    flowRebuildTimer_  = 0.0f;
    float    hallucinationTimer_ = 8.0f;
    bool     blinkTrapArmed_     = false;

    static prowl::Vec2 toProwl(Vec2 v) { return {v.x, v.y}; }
    static Vec2 fromProwl(prowl::Vec2 v) { return {v.x, v.y}; }

    void emitWorldStimuli(PlayerState& p, const WorldMap& map) {
        // Player movement sound stimulus
        if (p.speed > 0.25f) {
            if (p.sprinting) {
                stimuli_.emitSound(toProwl(p.pos), 18.0f, 1.0f, 0.45f, toProwl(p.vel), 1);
            } else if (p.inWater) {
                stimuli_.emitSound(toProwl(p.pos), 13.5f, 0.75f, 0.35f, toProwl(p.vel), 1);
            } else if (!p.crouching) {
                stimuli_.emitSound(toProwl(p.pos), 10.5f, 0.55f, 0.30f, toProwl(p.vel), 1);
            }
        }

        // One-shot loud world events (rusted mine door, cracked wall, flare ignition)
        if (p.noiseRadius > 0.5f) {
            stimuli_.emitSound(toProwl(p.noisePos), p.noiseRadius, 1.15f, 1.2f, {0.0f, 0.0f}, 1);
            p.noiseRadius = 0.0f;
        }

        // Flashlight beam light stimulus
        if (p.flashlightOn && p.flashlightFlicker > 0.5f) {
            Vec2 beamMid = p.pos + Vec2{std::cos(p.angle), std::sin(p.angle)} * 3.0f;
            stimuli_.emitLight(toProwl(beamMid), 11.0f, 0.75f, 0.12f, 1);
        }

        // Active flares emit both light and heat stimuli
        for (const auto& f : map.flares) {
            stimuli_.emitLight(toProwl(f.pos), 10.0f, 0.90f, 0.12f, 2);
            stimuli_.emitHeat(toProwl(f.pos), 9.5f, 1.00f, 0.12f, 2);
        }
    }

    static prowl::AggressionProfile profileFor(EntityType type) {
        prowl::AggressionProfile prof;
        prof.bodyRadius       = 0.22f;
        prof.separationRadius = 1.25f;
        prof.separationWeight = 1.35f;
        prof.repathInterval   = 0.32f;

        switch (type) {
            case EntityType::StillHunter:
                prof.sightRange         = 12.0f;
                prof.hearingRange       = 17.5f;
                prof.hearingSensitivity = 1.45f;
                prof.persistenceSeconds = 9.0f;
                prof.boldness           = 0.85f;
                prof.flankPreference    = 0.45f;
                prof.patrolSpeed        = 0.95f;
                prof.investigateSpeed   = 2.15f;
                prof.huntSpeed          = 2.60f;
                prof.huntAggroBoost     = 0.95f;
                break;

            case EntityType::BlinkFeeder:
                prof.sightRange         = 16.0f;
                prof.hearingRange       = 11.0f;
                prof.hearingSensitivity = 0.75f;
                prof.persistenceSeconds = 7.0f;
                prof.boldness           = 1.00f;
                prof.flankPreference    = 0.20f;
                prof.patrolSpeed        = 1.00f;
                prof.investigateSpeed   = 4.20f;
                prof.huntSpeed          = 6.40f;
                prof.huntAggroBoost     = 0.80f;
                prof.repathInterval     = 0.18f;
                break;

            case EntityType::TorchHater:
                prof.sightRange         = 14.5f;
                prof.hearingRange       = 12.0f;
                prof.lightRange         = 13.0f;
                prof.lightAffinity      = 0.95f; // enraged/drawn by light
                prof.escalationRate     = 0.85f;
                prof.cooldownRate       = 0.12f;
                prof.persistenceSeconds = 11.0f;
                prof.boldness           = 0.95f;
                prof.flankPreference    = 0.35f;
                prof.patrolSpeed        = 1.05f;
                prof.investigateSpeed   = 2.35f;
                prof.huntSpeed          = 3.45f;
                prof.huntAggroBoost     = 1.15f;
                break;

            case EntityType::Mimic:
                prof.sightRange         = 14.0f;
                prof.hearingRange       = 14.0f;
                prof.hearingSensitivity = 1.10f;
                prof.persistenceSeconds = 10.5f;
                prof.boldness           = 0.55f;
                prof.flankPreference    = 0.78f; // loves flanking behind the player
                prof.patrolSpeed        = 0.95f;
                prof.investigateSpeed   = 1.85f;
                prof.stalkSpeed         = 2.05f;
                prof.huntSpeed          = 2.35f;
                prof.huntAggroBoost     = 0.65f;
                break;

            case EntityType::FrostWeep:
                prof.sightRange         = 13.5f;
                prof.hearingRange       = 12.5f;
                prof.heatRange          = 8.0f;
                prof.heatAffinity       = -1.50f; // flees flares around corners
                prof.persistenceSeconds = 8.5f;
                prof.boldness           = 0.65f;
                prof.flankPreference    = 0.50f;
                prof.patrolSpeed        = 0.95f;
                prof.investigateSpeed   = 1.85f;
                prof.huntSpeed          = 2.25f;
                prof.huntAggroBoost     = 0.70f;
                prof.fleeSpeed          = 3.35f;
                break;

            case EntityType::VentLurker:
                prof.sightRange         = 13.0f;
                prof.hearingRange       = 15.0f;
                prof.hearingSensitivity = 1.15f;
                prof.heatRange          = 11.5f;
                prof.heatAffinity       = 1.35f; // drawn to flares & heat
                prof.persistenceSeconds = 9.5f;
                prof.boldness           = 0.80f;
                prof.flankPreference    = 0.55f;
                prof.patrolSpeed        = 1.10f;
                prof.investigateSpeed   = 2.55f;
                prof.huntSpeed          = 2.95f;
                prof.huntAggroBoost     = 0.90f;
                break;

            default:
                break;
        }
        return prof;
    }

    static SfxId sfxFor(EntityType t) {
        switch (t) {
            case EntityType::StillHunter: return SfxId::StillRumble;
            case EntityType::BlinkFeeder: return SfxId::BlinkScreech;
            case EntityType::TorchHater:  return SfxId::TorchScrape;
            case EntityType::Mimic:       return SfxId::MimicWhisper;
            case EntityType::FrostWeep:   return SfxId::FrostWail;
            case EntityType::VentLurker:  return SfxId::VentHiss;
            default:                      return SfxId::MimicWhisper;
        }
    }

    static float wrapAngle(float a) {
        while (a >  3.14159265f) a -= 6.2831853f;
        while (a < -3.14159265f) a += 6.2831853f;
        return a;
    }

    void updateHallucinations(float dt, std::vector<Entity>& entities,
                              PlayerState& p, const WorldMap& map,
                              AudioEngine& audio, const MsgCallback& pushMsg) {
        static std::mt19937 rng(std::random_device{}());

        // Blink ambush hallucination at low sanity: right as your eyes close, spawn a Phantom in front
        if (p.sanity < 42.0f && p.blinkAmount > 0.75f && !blinkTrapArmed_) {
            blinkTrapArmed_ = true;
            if (std::uniform_int_distribution<int>(0, 2)(rng) == 0) {
                Vec2 ahead = p.pos + Vec2{std::cos(p.angle), std::sin(p.angle)} * 3.2f;
                if (map.isWalkable(ahead.x, ahead.y, 0.2f)) {
                    Entity ph;
                    ph.type = EntityType::Phantom;
                    ph.pos  = ahead;
                    ph.homePos = ahead;
                    entities.push_back(ph);
                }
            }
        } else if (p.blinkAmount < 0.2f) {
            blinkTrapArmed_ = false;
        }

        if (p.sanity > 68.0f) return;
        hallucinationTimer_ -= dt;
        if (hallucinationTimer_ > 0.0f) return;

        float lowFactor = 1.0f - (p.sanity / 68.0f);
        hallucinationTimer_ = std::max(3.5f, 13.0f - lowFactor * 8.8f);

        int roll = std::uniform_int_distribution<int>(0, 4)(rng);
        if (roll == 0) {
            Vec2 behind = p.pos - Vec2{std::cos(p.angle), std::sin(p.angle)} * 2.0f;
            audio.playSpatial(SfxId::StepStone, behind, p.pos, p.angle, 10.0f, 0.85f);
            audio.playSpatial(SfxId::MimicWhisper, behind, p.pos, p.angle, 10.0f, 0.6f);
        } else if (roll == 1) {
            float side = (std::uniform_int_distribution<int>(0, 1)(rng) == 0 ? 0.60f : -0.60f);
            float ang = p.angle + side;
            Vec2 pos = p.pos + Vec2{std::cos(ang), std::sin(ang)} * 4.5f;
            if (map.isWalkable(pos.x, pos.y, 0.2f)) {
                Entity ph;
                ph.type = EntityType::Phantom;
                ph.pos  = pos;
                ph.homePos = pos;
                entities.push_back(ph);
            }
        } else if (roll == 2) {
            float ang = p.angle + std::uniform_real_distribution<float>(-2.8f, 2.8f)(rng);
            Vec2 fakePos = p.pos + Vec2{std::cos(ang), std::sin(ang)} * 5.5f;
            int cue = std::uniform_int_distribution<int>(0, 2)(rng);
            SfxId fakeId = (cue == 0) ? SfxId::StillRumble
                         : ((cue == 1) ? SfxId::DoorCreak : SfxId::TorchScrape);
            audio.playSpatial(fakeId, fakePos, p.pos, p.angle, 12.0f, 0.7f);
        } else if (roll == 3) {
            p.hudGlitch     = 2.6f;
            p.fractureFlash = 0.45f;
            audio.playOneShot(SfxId::SanityMusicBox, 0.35f);
        } else {
            p.fractureFlash = 0.55f;
            audio.playOneShot(SfxId::SanityMusicBox, 0.38f);
            static const char* thoughts[] = {
                "Did that wall just breathe?",
                "Someone is counting your footsteps.",
                "You've passed this chalk mark three times.",
                "Don't turn around. Keep walking.",
                "It knows when you close your eyes.",
                "Your footsteps aren't echoing alone."
            };
            pushMsg(thoughts[std::uniform_int_distribution<int>(0, 5)(rng)], 3.2f);
        }
    }
};

} // namespace litd
