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

        p.hudGlitch = std::max(0.0f, p.hudGlitch - dt);
        updateHallucinations(dt, entities, p, map, audio, pushMsg);

        for (auto it = entities.begin(); it != entities.end(); ) {
            Entity& e = *it;
            if (!e.active) { ++it; continue; }

            Vec2 toPlayer = p.pos - e.pos;
            float dist = toPlayer.length();
            if (e.type != EntityType::Phantom)
                nearestDist = std::min(nearestDist, dist);

            float angleToEnt = std::atan2(e.pos.y - p.pos.y, e.pos.x - p.pos.x);
            float diff = wrapAngle(angleToEnt - p.angle);
            bool inView = std::fabs(diff) < 0.44f && dist < 12.0f && hasLineOfSight(p.pos, e.pos, map);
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

            // Phantom hallucination behavior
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
                moveToward(e, p.pos, 1.4f, dt, map);
                ++it;
                continue;
            }

            // Per-entity AI & counterplay
            switch (e.type) {
                case EntityType::StillHunter: {
                    if (dist < 13.0f && e.audioTimer <= 0.0f) {
                        audio.playSpatial(SfxId::StillRumble, e.pos, p.pos, p.angle, 15.0f, 0.9f);
                        e.audioTimer = 3.0f;
                    }
                    if (dist < 11.5f && p.speed > 0.25f) {
                        moveToward(e, p.pos, p.sprinting ? 3.5f : 2.25f, dt, map);
                    } else if (dist < 15.0f) {
                        patrolHome(e, 0.75f, dt, map);
                    }
                    break;
                }

                case EntityType::BlinkFeeder: {
                    bool canSurge = (p.blinkAmount > 0.5f) || !p.flashlightOn || (p.flashlightFlicker < 0.4f);
                    if (dist < 14.0f && canSurge) {
                        moveToward(e, p.pos, 6.4f, dt, map);
                        if (e.audioTimer <= 0.0f) {
                            audio.playSpatial(SfxId::BlinkScreech, e.pos, p.pos, p.angle, 14.0f, 0.88f);
                            e.audioTimer = 1.9f;
                        }
                    } else if (dist > 15.0f) {
                        patrolHome(e, 0.85f, dt, map);
                    }
                    break;
                }

                case EntityType::TorchHater: {
                    if (inBeam) {
                        e.aggro = std::min(1.0f, e.aggro + 1.15f * dt);
                        if (e.audioTimer <= 0.0f) {
                            audio.playSpatial(SfxId::TorchScrape, e.pos, p.pos, p.angle, 15.0f, 0.95f);
                            e.audioTimer = 1.7f;
                        }
                    } else {
                        e.aggro = std::max(0.0f, e.aggro - 0.55f * dt);
                    }
                    if (e.aggro > 0.25f) {
                        moveToward(e, p.pos, 3.35f + e.aggro * 1.1f, dt, map);
                    } else {
                        patrolHome(e, 0.9f, dt, map);
                    }
                    break;
                }

                case EntityType::Mimic: {
                    if (dist < 13.0f && e.audioTimer <= 0.0f) {
                        audio.playSpatial(SfxId::MimicWhisper, e.pos, p.pos, p.angle, 14.0f, 0.85f);
                        e.audioTimer = 3.8f;
                    }
                    if (inView && dist < 9.0f) {
                        p.sanity = std::max(0.0f, p.sanity - 10.5f * dt);
                        if (p.sanity < 40.0f) {
                            p.fractureFlash = std::max(p.fractureFlash, 0.28f);
                            p.hudGlitch = std::max(p.hudGlitch, 0.6f);
                        }
                    }
                    if (dist < 11.0f && !inView) {
                        moveToward(e, p.pos, 1.9f, dt, map);
                    } else {
                        patrolHome(e, 0.85f, dt, map);
                    }
                    break;
                }

                case EntityType::FrostWeep: {
                    if (dist < 13.0f && e.audioTimer <= 0.0f) {
                        audio.playSpatial(SfxId::FrostWail, e.pos, p.pos, p.angle, 14.0f, 0.85f);
                        e.audioTimer = 3.6f;
                    }
                    if (flareDist < 5.2f) {
                        Vec2 away = (e.pos - nearestFlare).normalized();
                        moveToward(e, e.pos + away * 3.0f, 3.1f, dt, map);
                    } else if (dist < 12.0f && p.currentBiome != Biome::Geothermal) {
                        moveToward(e, p.pos, 2.0f, dt, map);
                        if (dist < 5.5f)
                            p.bodyTemp = std::max(cfg::TEMP_MIN, p.bodyTemp - 0.68f * dt);
                    } else {
                        patrolHome(e, 0.85f, dt, map);
                    }
                    break;
                }

                case EntityType::VentLurker: {
                    if (dist < 13.0f && e.audioTimer <= 0.0f) {
                        audio.playSpatial(SfxId::VentHiss, e.pos, p.pos, p.angle, 14.0f, 0.85f);
                        e.audioTimer = 3.0f;
                    }
                    if (flareDist < 8.5f) {
                        moveToward(e, nearestFlare, 2.85f, dt, map);
                    } else if (dist < 11.5f && !p.inWater && (!p.crouching || p.sprinting)) {
                        moveToward(e, p.pos, p.sprinting ? 3.55f : 2.2f, dt, map);
                    } else {
                        patrolHome(e, 1.0f, dt, map);
                    }
                    break;
                }

                default: break;
            }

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
            }

            ++it;
        }

        return nearestDist;
    }

private:
    float hallucinationTimer_ = 8.0f;
    bool  blinkTrapArmed_     = false;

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
        Vec2 target = e.homePos + Vec2{std::cos(e.stateTimer * 0.45f) * 2.5f,
                                       std::sin(e.stateTimer * 0.37f) * 2.5f};
        moveToward(e, target, spd, dt, map);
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
            // Phantom footsteps + whisper right behind the player
            Vec2 behind = p.pos - Vec2{std::cos(p.angle), std::sin(p.angle)} * 2.0f;
            audio.playSpatial(SfxId::StepStone, behind, p.pos, p.angle, 10.0f, 0.85f);
            audio.playSpatial(SfxId::MimicWhisper, behind, p.pos, p.angle, 10.0f, 0.6f);
        } else if (roll == 1) {
            // Peripheral Phantom stalker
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
            // False entity / door audio cue to bait paranoia
            float ang = p.angle + std::uniform_real_distribution<float>(-2.8f, 2.8f)(rng);
            Vec2 fakePos = p.pos + Vec2{std::cos(ang), std::sin(ang)} * 5.5f;
            int cue = std::uniform_int_distribution<int>(0, 2)(rng);
            SfxId fakeId = (cue == 0) ? SfxId::StillRumble
                         : ((cue == 1) ? SfxId::DoorCreak : SfxId::TorchScrape);
            audio.playSpatial(fakeId, fakePos, p.pos, p.angle, 12.0f, 0.7f);
        } else if (roll == 3) {
            // HUD reality gaslighting + brief crimson fracture
            p.hudGlitch     = 2.6f;
            p.fractureFlash = 0.45f;
            audio.playOneShot(SfxId::SanityMusicBox, 0.35f);
        } else {
            // Unsettling whispered thoughts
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
