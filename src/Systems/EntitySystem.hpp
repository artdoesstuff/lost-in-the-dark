#pragma once
#include "../Core/Config.hpp"
#include "../Core/Types.hpp"
#include "../World/CaveGenerator.hpp"
#include "AudioEngine.hpp"
#include <vector>
#include <cmath>
#include <random>
#include <algorithm>
#include <functional>

namespace litd {

class EntitySystem {
public:
    using MsgCallback = std::function<void(const std::string&, float)>;

    float update(float dt,
                 std::vector<Entity>& entities,
                 PlayerState& p,
                 const WorldMap& map,
                 AudioEngine& audio,
                 const MsgCallback& pushMsg) {
        float nearestDist = 99.0f;

        // 1. Low-sanity psychological hallucinations (Phantom spawns & phantom footsteps)
        updateHallucinations(dt, entities, p, map, audio, pushMsg);

        for (auto it = entities.begin(); it != entities.end(); ) {
            Entity& e = *it;
            if (!e.active) { ++it; continue; }

            Vec2 toPlayer = p.pos - e.pos;
            float dist = toPlayer.length();
            if (e.type != EntityType::Phantom)
                nearestDist = std::min(nearestDist, dist);

            // Check if player is looking near this entity
            float angleToEnt = std::atan2(e.pos.y - p.pos.y, e.pos.x - p.pos.x);
            float diff = wrapAngle(angleToEnt - p.angle);
            bool inView = std::fabs(diff) < 0.42f && dist < 11.0f && hasLineOfSight(p.pos, e.pos, map);
            bool inBeam = inView && p.flashlightOn && p.flashlightFlicker > 0.5f && std::fabs(diff) < 0.24f;
            e.seenThisFrame = inView;

            // Distance to nearest active flare
            float flareDist = 99.0f;
            Vec2 nearestFlare{0, 0};
            for (const auto& f : map.flares) {
                float fd = (f.pos - e.pos).length();
                if (fd < flareDist) { flareDist = fd; nearestFlare = f.pos; }
            }

            e.audioTimer -= dt;
            e.stateTimer += dt;

            // Handle Phantom hallucination removal
            if (e.type == EntityType::Phantom) {
                if (inBeam || p.blinkAmount > 0.7f || e.stateTimer > 6.5f || dist < 1.3f) {
                    if (dist < 1.5f) {
                        p.sanity = std::max(0.0f, p.sanity - 6.0f);
                        p.fractureFlash = 0.65f;
                        audio.playOneShot(SfxId::MimicWhisper, 0.7f);
                    }
                    it = entities.erase(it);
                    continue;
                }
                moveToward(e, p.pos, 1.3f, dt, map);
                ++it;
                continue;
            }

            // 2. Per-entity horror rules & counterplay
            switch (e.type) {
                case EntityType::StillHunter: {
                    // Hunts movement: freezes if you stand still
                    if (dist < 12.0f && e.audioTimer <= 0.0f) {
                        audio.playSpatial(SfxId::StillRumble, e.pos, p.pos, p.angle, 14.0f, 0.9f);
                        e.audioTimer = 3.2f;
                    }
                    if (dist < 11.0f && p.speed > 0.25f) {
                        moveToward(e, p.pos, p.sprinting ? 3.4f : 2.2f, dt, map);
                    } else if (dist < 14.0f) {
                        patrolHome(e, 0.7f, dt, map);
                    }
                    break;
                }

                case EntityType::BlinkFeeder: {
                    // Surges forward when player blinks or flashlight flickers off
                    bool canSurge = (p.blinkAmount > 0.5f) || !p.flashlightOn || (p.flashlightFlicker < 0.4f);
                    if (dist < 13.0f && canSurge) {
                        moveToward(e, p.pos, 6.2f, dt, map);
                        if (e.audioTimer <= 0.0f) {
                            audio.playSpatial(SfxId::BlinkScreech, e.pos, p.pos, p.angle, 13.0f, 0.85f);
                            e.audioTimer = 2.0f;
                        }
                    } else if (dist > 14.0f) {
                        patrolHome(e, 0.8f, dt, map);
                    }
                    break;
                }

                case EntityType::TorchHater: {
                    // Enraged by direct flashlight beam; passive if light is off
                    if (inBeam) {
                        e.aggro = std::min(1.0f, e.aggro + 1.1f * dt);
                        if (e.audioTimer <= 0.0f) {
                            audio.playSpatial(SfxId::TorchScrape, e.pos, p.pos, p.angle, 14.0f, 0.95f);
                            e.audioTimer = 1.8f;
                        }
                    } else {
                        e.aggro = std::max(0.0f, e.aggro - 0.55f * dt);
                    }

                    if (e.aggro > 0.25f) {
                        moveToward(e, p.pos, 3.3f + e.aggro * 1.1f, dt, map);
                    } else {
                        patrolHome(e, 0.9f, dt, map);
                    }
                    break;
                }

                case EntityType::Mimic: {
                    // Lurks and drains sanity if stared at; echoes whispers
                    if (dist < 12.0f && e.audioTimer <= 0.0f) {
                        audio.playSpatial(SfxId::MimicWhisper, e.pos, p.pos, p.angle, 13.0f, 0.8f);
                        e.audioTimer = 4.0f;
                    }
                    if (inView && dist < 8.5f) {
                        p.sanity = std::max(0.0f, p.sanity - 9.5f * dt);
                        if (p.sanity < 35.0f) p.fractureFlash = std::max(p.fractureFlash, 0.25f);
                    }
                    if (dist < 10.0f && !inView) {
                        moveToward(e, p.pos, 1.85f, dt, map);
                    } else {
                        patrolHome(e, 0.8f, dt, map);
                    }
                    break;
                }

                case EntityType::FrostWeep: {
                    // Flooded/cold stalker: drops player body temp when close; repelled by flares or geothermal vents
                    if (dist < 12.0f && e.audioTimer <= 0.0f) {
                        audio.playSpatial(SfxId::FrostWail, e.pos, p.pos, p.angle, 13.0f, 0.85f);
                        e.audioTimer = 3.8f;
                    }
                    if (flareDist < 5.0f) {
                        // Flee from flare heat
                        Vec2 away = (e.pos - nearestFlare).normalized();
                        moveToward(e, e.pos + away * 3.0f, 3.0f, dt, map);
                    } else if (dist < 11.0f && p.currentBiome != Biome::Geothermal) {
                        moveToward(e, p.pos, 1.95f, dt, map);
                        if (dist < 5.5f) {
                            p.bodyTemp = std::max(cfg::TEMP_MIN, p.bodyTemp - 0.65f * dt);
                        }
                    } else {
                        patrolHome(e, 0.8f, dt, map);
                    }
                    break;
                }

                case EntityType::VentLurker: {
                    // Heat/sound predator: drawn to flares or sprinting; loses track in cold water or crouching
                    if (dist < 12.0f && e.audioTimer <= 0.0f) {
                        audio.playSpatial(SfxId::VentHiss, e.pos, p.pos, p.angle, 13.0f, 0.85f);
                        e.audioTimer = 3.0f;
                    }
                    if (flareDist < 8.0f) {
                        moveToward(e, nearestFlare, 2.8f, dt, map); // distracted by flare heat!
                    } else if (dist < 11.0f && !p.inWater && (!p.crouching || p.sprinting)) {
                        moveToward(e, p.pos, p.sprinting ? 3.5f : 2.15f, dt, map);
                    } else {
                        patrolHome(e, 1.0f, dt, map);
                    }
                    break;
                }

                default: break;
            }

            // 3. Contact damage + knockback/reposition so it's tense without instant unfair stunlock
            if (dist < 0.72f) {
                p.hp -= 34.0f;
                p.sanity = std::max(0.0f, p.sanity - 14.0f);
                p.damageFlash = 1.0f;
                p.fractureFlash = 0.85f;
                audio.playOneShot(SfxId::HorrorStinger, 0.95f);
                pushMsg(std::string(entityName(e.type)) + " struck you in the dark!", 3.0f);
                // Retreat entity back toward home after a strike
                e.pos = e.homePos;
                e.aggro = 0.0f;
            }

            ++it;
        }

        return nearestDist;
    }

private:
    float hallucinationTimer_ = 9.0f;

    static float wrapAngle(float a) {
        while (a >  3.14159265f) a -= 6.2831853f;
        while (a < -3.14159265f) a += 6.2831853f;
        return a;
    }

    static bool hasLineOfSight(Vec2 a, Vec2 b, const WorldMap& map) {
        Vec2 d = b - a;
        float dist = d.length();
        int steps = static_cast<int>(dist * 5.0f);
        for (int i = 1; i < steps; ++i) {
            float t = static_cast<float>(i) / static_cast<float>(steps);
            int tx = static_cast<int>(std::floor(a.x + d.x * t));
            int ty = static_cast<int>(std::floor(a.y + d.y * t));
            if (isSolidTile(map.tileAt(tx, ty))) return false;
        }
        return true;
    }

    static void moveToward(Entity& e, Vec2 target, float spd, float dt, const WorldMap& map) {
        Vec2 dir = (target - e.pos).normalized();
        Vec2 step = dir * (spd * dt);
        if (map.isWalkable(e.pos.x + step.x, e.pos.y, 0.22f)) e.pos.x += step.x;
        if (map.isWalkable(e.pos.x, e.pos.y + step.y, 0.22f)) e.pos.y += step.y;
    }

    static void patrolHome(Entity& e, float spd, float dt, const WorldMap& map) {
        Vec2 target = e.homePos + Vec2{std::cos(e.stateTimer * 0.45f) * 2.2f,
                                       std::sin(e.stateTimer * 0.37f) * 2.2f};
        moveToward(e, target, spd, dt, map);
    }

    void updateHallucinations(float dt, std::vector<Entity>& entities,
                              PlayerState& p, const WorldMap& map,
                              AudioEngine& audio, const MsgCallback& pushMsg) {
        if (p.sanity > 62.0f) return;
        hallucinationTimer_ -= dt;
        if (hallucinationTimer_ > 0.0f) return;

        static std::mt19937 rng(std::random_device{}());
        float lowFactor = 1.0f - (p.sanity / 62.0f);
        hallucinationTimer_ = std::max(4.0f, 14.0f - lowFactor * 9.0f);

        int roll = std::uniform_int_distribution<int>(0, 2)(rng);
        if (roll == 0) {
            // Phantom footsteps right behind the player
            Vec2 behind = p.pos - Vec2{std::cos(p.angle), std::sin(p.angle)} * 2.2f;
            audio.playSpatial(SfxId::StepStone, behind, p.pos, p.angle, 10.0f, 0.8f);
            audio.playSpatial(SfxId::MimicWhisper, behind, p.pos, p.angle, 10.0f, 0.5f);
        } else if (roll == 1) {
            // Spawn a peripheral Phantom silhouette that vanishes when looked at with flashlight
            float side = (std::uniform_int_distribution<int>(0, 1)(rng) == 0 ? 0.55f : -0.55f);
            float ang = p.angle + side;
            Vec2 pos = p.pos + Vec2{std::cos(ang), std::sin(ang)} * 4.5f;
            if (map.isWalkable(pos.x, pos.y, 0.2f)) {
                Entity ph;
                ph.type = EntityType::Phantom;
                ph.pos  = pos;
                ph.homePos = pos;
                entities.push_back(ph);
            }
        } else {
            // Brief crimson "Shining" reality fracture + whispered thought
            p.fractureFlash = 0.55f;
            audio.playOneShot(SfxId::SanityMusicBox, 0.35f);
            static const char* thoughts[] = {
                "Did that wall just breathe?",
                "Someone is counting your footsteps.",
                "You've passed this chalk mark three times.",
                "Don't blink. Don't look behind you."
            };
            pushMsg(thoughts[std::uniform_int_distribution<int>(0, 3)(rng)], 3.0f);
        }
    }
};

} // namespace litd
