#pragma once
#include "../Core/Config.hpp"
#include "../Core/Types.hpp"
#include "../World/CaveGenerator.hpp"
#include "AudioEngine.hpp"
#include <SDL3/SDL.h>
#include <cmath>
#include <algorithm>
#include <functional>

namespace litd {

class PlayerSystem {
public:
    using MsgCallback = std::function<void(const std::string&, float)>;

    void update(float dt,
                PlayerState& p,
                WorldMap& map,
                AudioEngine& audio,
                const bool* keys,
                float mouseDeltaX,
                float mouseDeltaY,
                const GameSettings& settings,
                bool& escapedOut,
                const MsgCallback& pushMsg) {
        // 1. Turning (mouse yaw + pitch, plus arrow-key turn)
        float sens = cfg::MOUSE_SENS * settings.mouseSens;
        float ySign = settings.invertY ? 1.0f : -1.0f;
        p.angle += mouseDeltaX * sens;
        p.pitch = std::clamp(p.pitch + mouseDeltaY * sens * 0.85f * ySign, -0.58f, 0.58f);
        if (keys[SDL_SCANCODE_LEFT])  p.angle -= cfg::TURN_KEY_SPD * dt;
        if (keys[SDL_SCANCODE_RIGHT]) p.angle += cfg::TURN_KEY_SPD * dt;

        // 2. Smooth biome blend & floor elevation
        p.biomeBlend   = map.sampleBiomeWeights(p.pos.x, p.pos.y);
        p.currentBiome = p.biomeBlend.dominant();

        float floorH = map.sampleFloorY(p.pos.x, p.pos.y);
        float submerge = std::clamp((WorldMap::WATER_LEVEL - floorH) / 0.65f, 0.0f, 1.0f);
        p.waterDepth += (submerge - p.waterDepth) * std::min(1.0f, 6.0f * dt);
        p.inWater = (p.waterDepth > 0.25f);

        // 3. Movement & stance
        p.crouching = keys[SDL_SCANCODE_LCTRL] || keys[SDL_SCANCODE_LALT];
        bool wantSprint = keys[SDL_SCANCODE_LSHIFT] && !p.crouching && p.stamina > 8.0f;

        float fwd = 0.0f, strafe = 0.0f;
        if (keys[SDL_SCANCODE_W] || keys[SDL_SCANCODE_UP])   fwd += 1.0f;
        if (keys[SDL_SCANCODE_S] || keys[SDL_SCANCODE_DOWN]) fwd -= 1.0f;
        if (keys[SDL_SCANCODE_D]) strafe += 1.0f;
        if (keys[SDL_SCANCODE_A]) strafe -= 1.0f;

        Vec2 moveDir{
            std::cos(p.angle) * fwd - std::sin(p.angle) * strafe,
            std::sin(p.angle) * fwd + std::cos(p.angle) * strafe
        };
        float len = moveDir.length();
        bool moving = len > 0.01f;
        if (moving) moveDir = moveDir * (1.0f / len);

        p.sprinting = moving && wantSprint;
        float baseSpd = p.crouching ? cfg::CROUCH_SPEED
                      : (p.sprinting ? cfg::SPRINT_SPEED : cfg::WALK_SPEED);
        if (p.inWater) baseSpd *= (1.0f - (1.0f - cfg::WATER_MULT) * p.waterDepth);
        if (p.bodyTemp < cfg::TEMP_COLD_DANG) baseSpd *= 0.74f;

        Vec2 prevPos = p.pos;
        Vec2 delta = moveDir * (baseSpd * dt);
        if (map.isWalkable(p.pos.x + delta.x, p.pos.y)) p.pos.x += delta.x;
        if (map.isWalkable(p.pos.x, p.pos.y + delta.y)) p.pos.y += delta.y;

        p.vel   = (p.pos - prevPos) * (1.0f / std::max(0.001f, dt));
        p.speed = moving ? baseSpd : 0.0f;

        // Smooth 3D eye height & swimming breaststroke / walking bob
        float bob = 0.0f;
        float targetRoll = 0.0f;
        if (p.inWater) {
            float swimRate = moving ? (p.sprinting ? 5.2f : 3.6f) : 1.8f;
            p.bobPhase += swimRate * dt;
            bob = std::sin(p.bobPhase) * (moving ? 0.085f : 0.032f);
            targetRoll = moving ? std::cos(p.bobPhase * 0.5f) * 0.048f : std::sin(p.bobPhase) * 0.015f;
        } else if (moving) {
            float bobRate = p.sprinting ? 11.5f : (p.crouching ? 5.5f : 7.8f);
            p.bobPhase += bobRate * dt;
            bob = std::sin(p.bobPhase) * (p.sprinting ? 0.065f : 0.038f);
        }
        p.swimRoll += (targetRoll - p.swimRoll) * std::min(1.0f, 6.0f * dt);

        float targetEyeY = floorH + (p.crouching ? 0.72f : 1.18f) + bob;
        if (p.inWater) {
            float swimSurface = std::max(floorH + 0.90f, WorldMap::WATER_LEVEL + 0.28f);
            targetEyeY = targetEyeY * (1.0f - p.waterDepth) + (swimSurface + bob) * p.waterDepth;
        }
        p.eyeY += (targetEyeY - p.eyeY) * std::min(1.0f, 10.0f * dt);

        // Mark tile visited
        int tx = static_cast<int>(p.pos.x);
        int ty = static_cast<int>(p.pos.y);
        if (map.inBounds(tx, ty)) map.visited[ty * WorldMap::W + tx] = true;

        // Stamina
        if (p.sprinting) {
            p.stamina = std::max(0.0f, p.stamina - 22.0f * dt);
        } else {
            float regen = p.bodyTemp < cfg::TEMP_COLD_WARN ? 8.0f : 15.0f;
            p.stamina = std::min(100.0f, p.stamina + regen * dt);
        }

        // Footsteps
        if (moving) {
            p.stepTimer -= dt * (p.sprinting ? 1.45f : (p.crouching ? 0.65f : 1.0f));
            if (p.stepTimer <= 0.0f) {
                p.stepTimer = p.inWater ? 0.72f : 0.52f;
                SfxId stepSfx = p.inWater ? SfxId::StepWater
                              : (p.currentBiome == Biome::MineShaft ? SfxId::StepWood : SfxId::StepStone);
                float vol = p.inWater ? 0.65f : (p.crouching ? 0.25f : (p.sprinting ? 0.85f : 0.50f));
                audio.playOneShot(stepSfx, vol, (std::sin(p.bobPhase) > 0 ? 0.30f : -0.30f));
            }
        }

        // 4. Flashlight battery & flicker
        if (p.flashlightOn) {
            p.battery = std::max(0.0f, p.battery - 0.85f * dt);
            if (p.battery <= 0.0f) {
                p.flashlightOn = false;
                audio.playOneShot(SfxId::FlashlightClick, 0.7f);
                pushMsg("Flashlight dead. Press [R] to load a battery.", 3.0f);
            }
        }
        if (p.flashlightOn && (p.battery < 20.0f || p.sanity < 30.0f)) {
            float chaos = std::sin(p.bobPhase * 7.0f + p.blinkTimer * 31.0f)
                        * std::cos(p.blinkTimer * 47.0f);
            p.flashlightFlicker = (chaos > 0.62f) ? 0.15f : 1.0f;
        } else {
            p.flashlightFlicker = p.flashlightOn ? 1.0f : 0.0f;
        }

        // 5. Blink mechanic
        float blinkInterval = cfg::AUTO_BLINK_INTERVAL;
        if (p.currentBiome == Biome::Geothermal) blinkInterval *= 0.65f;
        if (p.sanity < 40.0f) blinkInterval *= 0.75f;

        if (p.blinkDuration > 0.0f) {
            p.blinkDuration -= dt;
            p.blinkAmount = std::min(1.0f, p.blinkAmount + 12.0f * dt);
        } else {
            p.blinkAmount = std::max(0.0f, p.blinkAmount - 9.0f * dt);
            p.blinkTimer += dt;
            if (p.blinkTimer >= blinkInterval) {
                p.blinkTimer = 0.0f;
                p.blinkDuration = cfg::BLINK_CLOSE_TIME;
            }
        }

        // 6. Smooth Temperature simulation
        float targetTemp = map.ambientTempAt(p.pos.x, p.pos.y);
        for (const auto& f : map.flares) {
            float d = (f.pos - p.pos).length();
            if (d < 4.5f) {
                float warm = (1.0f - d / 4.5f) * 3.8f;
                targetTemp = std::max(targetTemp, 37.2f + warm * 0.45f);
            }
        }
        float tempRate = 0.09f + 0.16f * std::max({p.biomeBlend.w[3], p.biomeBlend.w[4], p.biomeBlend.w[6]});
        p.bodyTemp += (targetTemp - p.bodyTemp) * tempRate * dt;
        p.bodyTemp = std::clamp(p.bodyTemp, cfg::TEMP_MIN, cfg::TEMP_MAX);

        if (p.bodyTemp < cfg::TEMP_COLD_DANG) {
            p.hp     -= 3.0f * dt;
            p.sanity -= 2.0f * dt;
        } else if (p.bodyTemp > cfg::TEMP_HOT_DANG) {
            p.hp     -= 3.4f * dt;
            p.sanity -= 2.5f * dt;
        }

        // 7. Darkness & Geode sanity drift
        if (!p.flashlightOn) {
            bool nearLight = false;
            for (const auto& f : map.flares)
                if ((f.pos - p.pos).length() < 5.0f) nearLight = true;
            if (!nearLight) p.sanity -= 1.35f * dt;
        } else if (p.biomeBlend.w[static_cast<int>(Biome::Geode)] > 0.4f) {
            p.sanity = std::min(100.0f, p.sanity + 0.50f * dt);
        }
        if (p.biomeBlend.w[static_cast<int>(Biome::FungalGrotto)] > 0.45f && p.speed < 0.2f) {
            p.sanity -= 0.70f * dt; // breathing fungal spores when lingering still
        }
        p.sanity = std::clamp(p.sanity, 0.0f, 100.0f);

        // 8. Active flares
        for (auto it = map.flares.begin(); it != map.flares.end(); ) {
            it->life -= dt;
            if (it->life <= 0.0f) it = map.flares.erase(it);
            else ++it;
        }

        p.damageFlash   = std::max(0.0f, p.damageFlash - 1.8f * dt);
        p.fractureFlash = std::max(0.0f, p.fractureFlash - 2.4f * dt);

        // 8b. Contextual [E] prompt when looking at interactive tiles
        p.interactPrompt.clear();
        for (float d = 0.35f; d <= 2.1f; d += 0.12f) {
            float wx = p.pos.x + std::cos(p.angle) * d;
            float wz = p.pos.y + std::sin(p.angle) * d;
            TileType t = map.tileAt(static_cast<int>(std::floor(wx)), static_cast<int>(std::floor(wz)));
            if (t == TileType::MineDoor) {
                p.interactPrompt = "[E] PRY OPEN DOOR";
                break;
            } else if (t == TileType::CrackedWall) {
                p.interactPrompt = "[E] BREAK CRACKED WALL";
                break;
            } else if (t == TileType::ExitLadder) {
                if (p.fuses >= p.fusesNeeded)
                    p.interactPrompt = "[E] ASCEND EXIT LIFT";
                else
                    p.interactPrompt = "EXIT LIFT UNPOWERED (NEED "
                                     + std::to_string(p.fusesNeeded - p.fuses) + " FUSE)";
                break;
            } else if (isSolidTile(t)) {
                break;
            }
        }

        // 9. Item pickups
        for (auto& item : map.items) {
            if (item.collected) continue;
            if ((item.pos - p.pos).length() < 0.80f) {
                item.collected = true;
                switch (item.type) {
                    case ItemType::Battery:
                        p.batteries++;
                        audio.playOneShot(SfxId::FlashlightClick, 0.6f);
                        pushMsg("Picked up a Battery. [R] to reload flashlight.", 2.8f);
                        break;
                    case ItemType::Flare:
                        p.flares++;
                        audio.playOneShot(SfxId::NoteRustle, 0.5f);
                        pushMsg("Picked up a Road Flare. [G] to ignite & drop.", 2.8f);
                        break;
                    case ItemType::Pills:
                        p.pills++;
                        audio.playOneShot(SfxId::CrystalChime, 0.55f);
                        pushMsg("Found Calming Pills. [Q] to steady your mind.", 2.8f);
                        break;
                    case ItemType::Medkit:
                        p.medkits++;
                        audio.playOneShot(SfxId::CrystalChime, 0.7f);
                        pushMsg("Found a Medkit! Press [V] to heal wounds.", 3.2f);
                        break;
                    case ItemType::Fuse:
                        p.fuses++;
                        audio.playOneShot(SfxId::CrystalChime, 0.85f);
                        pushMsg("MINE FUSE ACQUIRED (" + std::to_string(p.fuses) + "/"
                                + std::to_string(p.fusesNeeded) + ")", 3.8f);
                        break;
                    case ItemType::Note:
                        p.notesRead++;
                        audio.playOneShot(SfxId::NoteRustle, 0.8f);
                        if (item.noteIndex >= 0 &&
                            item.noteIndex < static_cast<int>(WorldMap::loreNotes().size())) {
                            pushMsg(WorldMap::loreNotes()[item.noteIndex], 5.5f);
                        }
                        break;
                }
            }
        }
    }

    void handleActionKey(SDL_Scancode sc,
                         PlayerState& p,
                         WorldMap& map,
                         AudioEngine& audio,
                         bool& escapedOut,
                         const MsgCallback& pushMsg) {
        switch (sc) {
            case SDL_SCANCODE_F:
                if (p.battery > 0.0f) {
                    p.flashlightOn = !p.flashlightOn;
                    audio.playOneShot(SfxId::FlashlightClick, 0.75f);
                } else {
                    pushMsg("Battery depleted. Press [R] to reload.", 2.5f);
                }
                break;

            case SDL_SCANCODE_R:
                if (p.batteries > 0 && p.battery < 98.0f) {
                    p.batteries--;
                    p.battery = 100.0f;
                    p.flashlightOn = true;
                    audio.playOneShot(SfxId::FlashlightClick, 0.85f);
                    pushMsg("Loaded fresh battery.", 2.2f);
                } else if (p.batteries == 0) {
                    pushMsg("No spare batteries.", 2.0f);
                }
                break;

            case SDL_SCANCODE_G:
                if (p.flares > 0) {
                    p.flares--;
                    Vec2 drop = p.pos + Vec2{std::cos(p.angle), std::sin(p.angle)} * 0.85f;
                    if (!map.isWalkable(drop.x, drop.y, 0.1f)) drop = p.pos;
                    float fy = map.isWaterAt(drop.x, drop.y)
                             ? (WorldMap::WATER_LEVEL - 0.04f)
                             : map.sampleFloorY(drop.x, drop.y);
                    map.flares.push_back({drop, fy, 30.0f, 30.0f});
                    p.noisePos    = drop;
                    p.noiseRadius = std::max(p.noiseRadius, 14.0f);
                    audio.playOneShot(SfxId::FlareIgnite, 0.85f);
                    pushMsg("Flare lit. Warmth & light radiate outward.", 2.5f);
                } else {
                    pushMsg("No flares left.", 2.0f);
                }
                break;

            case SDL_SCANCODE_Q:
                if (p.pills > 0) {
                    p.pills--;
                    p.sanity = std::min(100.0f, p.sanity + 40.0f);
                    audio.playOneShot(SfxId::CrystalChime, 0.6f);
                    pushMsg("Swallowed calming pills. The walls stop breathing.", 3.0f);
                } else {
                    pushMsg("No calming pills left.", 2.0f);
                }
                break;

            case SDL_SCANCODE_V:
                if (p.medkits > 0 && p.hp < 99.0f) {
                    p.medkits--;
                    p.hp = std::min(100.0f, p.hp + 55.0f);
                    audio.playOneShot(SfxId::CrystalChime, 0.7f);
                    pushMsg("Patched wounds with Medkit (+55 HP).", 2.8f);
                } else if (p.medkits == 0) {
                    pushMsg("No medkits left.", 2.0f);
                } else {
                    pushMsg("Health is already full.", 2.0f);
                }
                break;

            case SDL_SCANCODE_SPACE:
                p.blinkTimer = 0.0f;
                p.blinkDuration = cfg::BLINK_CLOSE_TIME;
                break;

            case SDL_SCANCODE_C:
                placeChalkMark(p, map, audio, pushMsg);
                break;

            case SDL_SCANCODE_E:
                interactAhead(p, map, audio, escapedOut, pushMsg);
                break;

            default: break;
        }
    }

private:
    void placeChalkMark(PlayerState& p, WorldMap& map, AudioEngine& audio, const MsgCallback& pushMsg) {
        if (p.chalk <= 0) {
            pushMsg("Out of chalk.", 2.0f);
            return;
        }
        for (float d = 0.3f; d <= 1.8f; d += 0.08f) {
            float wx = p.pos.x + std::cos(p.angle) * d;
            float wz = p.pos.y + std::sin(p.angle) * d;
            int tx = static_cast<int>(std::floor(wx));
            int ty = static_cast<int>(std::floor(wz));
            if (isSolidTile(map.tileAt(tx, ty))) {
                p.chalk--;
                float bx = p.pos.x + std::cos(p.angle) * (d - 0.08f);
                float bz = p.pos.y + std::sin(p.angle) * (d - 0.08f);
                map.chalkMarks.push_back({tx, ty, bx, p.eyeY - 0.05f, bz});
                map.meshDirty = true;
                audio.playOneShot(SfxId::NoteRustle, 0.45f);
                pushMsg("Marked wall with chalk (" + std::to_string(p.chalk) + " left).", 2.2f);
                return;
            }
        }
        pushMsg("Move closer to a wall to leave a chalk mark.", 2.0f);
    }

    void interactAhead(PlayerState& p, WorldMap& map, AudioEngine& audio,
                       bool& escapedOut, const MsgCallback& pushMsg) {
        for (float d = 0.3f; d <= 1.9f; d += 0.12f) {
            float wx = p.pos.x + std::cos(p.angle) * d;
            float wy = p.pos.y + std::sin(p.angle) * d;
            int tx = static_cast<int>(std::floor(wx));
            int ty = static_cast<int>(std::floor(wy));
            TileType t = map.tileAt(tx, ty);
            if (t == TileType::MineDoor) {
                map.setTile(tx, ty, TileType::Floor);
                p.noisePos    = {wx, wy};
                p.noiseRadius = std::max(p.noiseRadius, 22.0f);
                audio.playOneShot(SfxId::DoorCreak, 0.85f);
                pushMsg("Pried open the rusted mine door.", 2.5f);
                return;
            }
            if (t == TileType::CrackedWall) {
                map.setTile(tx, ty, TileType::Floor);
                p.secretsFound++;
                p.noisePos    = {wx, wy};
                p.noiseRadius = std::max(p.noiseRadius, 24.0f);
                audio.playOneShot(SfxId::SecretCrack, 0.9f);
                audio.playOneShot(SfxId::SanityMusicBox, 0.45f);
                pushMsg("SECRET AREA DISCOVERED! Loose rock gives way...", 3.5f);
                return;
            }
            if (t == TileType::ExitLadder) {
                if (p.fuses >= p.fusesNeeded) {
                    escapedOut = true;
                    audio.playOneShot(SfxId::CrystalChime, 0.9f);
                } else {
                    int need = p.fusesNeeded - p.fuses;
                    pushMsg("Exit Lift unpowered. Need " + std::to_string(need)
                            + " more Mine Fuse(s).", 3.2f);
                }
                return;
            }
        }
    }
};

} // namespace litd
