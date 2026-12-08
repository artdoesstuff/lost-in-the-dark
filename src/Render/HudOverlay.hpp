#pragma once
#include "../Core/Config.hpp"
#include "../Core/Types.hpp"
#include "../World/CaveGenerator.hpp"
#include "Font5x7.hpp"
#include <vector>
#include <string>
#include <cstdio>
#include <algorithm>
#include <cstring>

namespace litd {

// Crisp transparent RGBA8 HUD & Overlay buffer composited AFTER the sanity shader
// so UI text, vitals, messages, and the [H] Entity Field Guide stay 100% readable.
class HudOverlay {
public:
    static constexpr int W = cfg::RENDER_W;
    static constexpr int H = cfg::RENDER_H;

    std::vector<uint8_t> pixels; // RGBA8 (W * H * 4)

    HudOverlay() : pixels(W * H * 4, 0) {}

    void render(ScreenMode mode,
                const PlayerState& p,
                const WorldMap& map,
                const Message& msg,
                bool showMap,
                bool showGuide) {
        std::memset(pixels.data(), 0, pixels.size());

        // Blink eyelids over the world (before HUD text)
        if (mode == ScreenMode::Playing && p.blinkAmount > 0.01f) {
            int lidH = static_cast<int>((H * 0.52f) * p.blinkAmount);
            fillRect(0, 0, W, lidH, 4, 4, 6, 255);
            fillRect(0, H - lidH, W, lidH, 4, 4, 6, 255);
        }

        if (mode != ScreenMode::Playing) {
            renderOverlayScreen(mode, p);
            return;
        }

        // Crosshair
        fillRect(W / 2 - 1, H / 2 - 1, 2, 2, 215, 220, 230, 190);

        // Top-left: Biome, depth/elevation, and objective
        fillRect(8, 8, 250, 38, 6, 8, 12, 180);
        drawText(14, 13, biomeName(p.currentBiome), 1, 215, 220, 235);
        char objBuf[72];
        std::snprintf(objBuf, sizeof(objBuf), "FUSES:%d/%d  SECRETS:%d  Y:%+.1fM",
                      p.fuses, p.fusesNeeded, p.secretsFound, p.eyeY - 1.15f);
        drawText(14, 24, objBuf, 1, 115, 225, 180);
        drawText(14, 35, "[H] ENTITY GUIDE   [TAB] MAP", 1, 145, 150, 165);

        // Bottom-left: Vitals
        fillRect(8, H - 64, 216, 56, 6, 8, 12, 185);
        drawText(14, H - 58, "HP", 1, 225, 95, 95);
        drawBar (64, H - 57, 94, 6, p.hp / 100.0f, 210, 68, 68);

        drawText(14, H - 46, "SANITY", 1, 185, 138, 235);
        drawBar (64, H - 45, 94, 6, p.sanity / 100.0f, 162, 108, 225);

        uint8_t tr = 110, tg = 220, tb = 170;
        if (p.bodyTemp < cfg::TEMP_COLD_WARN)     { tr = 100; tg = 195; tb = 255; }
        else if (p.bodyTemp > cfg::TEMP_HOT_WARN) { tr = 250; tg = 120; tb = 55;  }
        char tempStr[32];
        std::snprintf(tempStr, sizeof(tempStr), "%.1fC", p.bodyTemp);
        drawText(14, H - 34, "TEMP", 1, tr, tg, tb);
        float tempNorm = (p.bodyTemp - cfg::TEMP_MIN) / (cfg::TEMP_MAX - cfg::TEMP_MIN);
        drawBar (64, H - 33, 94, 6, tempNorm, tr, tg, tb);
        drawText(164, H - 34, tempStr, 1, tr, tg, tb);

        drawText(14, H - 22, "BATT", 1, 235, 200, 95);
        drawBar (64, H - 21, 94, 6, p.battery / 100.0f, 225, 190, 75);

        // Bottom-right: Inventory
        fillRect(W - 196, H - 40, 188, 32, 6, 8, 12, 185);
        char inv1[64], inv2[64];
        std::snprintf(inv1, sizeof(inv1), "[R]BATT:%d  [G]FLARE:%d", p.batteries, p.flares);
        std::snprintf(inv2, sizeof(inv2), "[Q]PILL:%d  [C]CHALK:%d", p.pills, p.chalk);
        drawText(W - 190, H - 34, inv1, 1, 220, 215, 205);
        drawText(W - 190, H - 21, inv2, 1, 220, 215, 205);

        // Narrative / feedback banner
        if (msg.timer > 0.0f && !msg.text.empty()) {
            int tw = std::min(W - 20, static_cast<int>(msg.text.size()) * 6 + 18);
            fillRect((W - tw) / 2, H - 88, tw, 18, 6, 8, 12, 215);
            drawTextCentered(H - 83, msg.text, 1, 240, 234, 212);
        }

        // Toggleable Explored Map ([TAB])
        if (showMap) {
            const int cell = 2;
            const int ox = W - WorldMap::W * cell - 10;
            const int oy = 10;
            fillRect(ox - 3, oy - 3, WorldMap::W * cell + 6, WorldMap::H * cell + 6, 5, 6, 10, 215);
            for (int y = 0; y < WorldMap::H; ++y) {
                for (int x = 0; x < WorldMap::W; ++x) {
                    if (!map.visited[y * WorldMap::W + x]) continue;
                    uint8_t r = 95, g = 95, b = 105;
                    switch (map.biomeAt(x, y)) {
                        case Biome::Limestone:  r = 100; g = 102; b = 112; break;
                        case Biome::MineShaft:  r = 145; g = 106; b = 72;  break;
                        case Biome::Geode:      r = 158; g = 92;  b = 205; break;
                        case Biome::Flooded:    r = 62;  g = 140; b = 198; break;
                        case Biome::Geothermal: r = 215; g = 98;  b = 46;  break;
                    }
                    fillRect(ox + x * cell, oy + y * cell, cell, cell, r, g, b, 235);
                }
            }
            for (const auto& cm : map.chalkMarks)
                fillRect(ox + cm.tileX * cell, oy + cm.tileY * cell, cell, cell, 245, 248, 235, 255);
            int px = ox + static_cast<int>(p.pos.x) * cell;
            int py = oy + static_cast<int>(p.pos.y) * cell;
            fillRect(px - 1, py - 1, 3, 3, 95, 250, 160, 255);
        }

        // Toggleable [H] Entity Counterplay Field Guide
        if (showGuide) {
            fillRect(54, 52, W - 108, 224, 6, 8, 14, 235);
            drawTextCentered(62, "ENTITY FIELD GUIDE  ([H] TO CLOSE)", 1, 235, 195, 105);
            drawText(68,  84, "THE STILLNESS   - HEARS RUMBLE? STOP MOVING COMPLETELY.", 1, 215, 215, 225);
            drawText(68, 106, "THE BLINKER     - SURGES WHEN YOU BLINK OR LIGHT FLICKERS.", 1, 215, 215, 225);
            drawText(68, 118, "                  KEEP FLASHLIGHT HEALTHY & BACK AWAY.", 1, 155, 165, 180);
            drawText(68, 138, "THE MOTH        - AGGROS ON FLASHLIGHT BEAM. KILL LIGHT [F].", 1, 215, 215, 225);
            drawText(68, 160, "THE HOLLOW      - DRAINS SANITY IF STARED AT. LOOK AWAY", 1, 215, 215, 225);
            drawText(68, 172, "                  AND WALK PAST; USE [Q] PILLS IF LOW.", 1, 155, 165, 180);
            drawText(68, 192, "THE FROST-WEEP  - FREEZES YOU IN FLOODED CAVES. DROP A", 1, 130, 205, 255);
            drawText(68, 204, "                  FLARE [G] OR RETREAT TO VENTS TO REPEL.", 1, 155, 165, 180);
            drawText(68, 224, "THE CINDER      - HUNTS SPRINTING & FLARES. CROUCH [CTRL]", 1, 250, 140, 80);
            drawText(68, 236, "                  OR WADE IN WATER, OR BAIT IT WITH A FLARE.", 1, 155, 165, 180);
            drawText(68, 256, "PHANTOMS        - SHINE FLASHLIGHT OR BLINK TO VANISH.", 1, 195, 145, 235);
        }
    }

private:
    void setPixel(int x, int y, uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
        if (x < 0 || x >= W || y < 0 || y >= H) return;
        size_t idx = static_cast<size_t>(y * W + x) * 4;
        pixels[idx + 0] = r;
        pixels[idx + 1] = g;
        pixels[idx + 2] = b;
        pixels[idx + 3] = a;
    }

    void fillRect(int x0, int y0, int w, int h, uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
        for (int y = std::max(0, y0); y < std::min(H, y0 + h); ++y)
            for (int x = std::max(0, x0); x < std::min(W, x0 + w); ++x)
                setPixel(x, y, r, g, b, a);
    }

    void drawText(int x, int y, const std::string& text, int scale, uint8_t r, uint8_t g, uint8_t b) {
        int cx = x;
        for (char c : text) {
            const uint8_t* rows = font5x7::glyph(c);
            for (int ry = 0; ry < 7; ++ry) {
                for (int rx = 0; rx < 5; ++rx) {
                    if (rows[ry] & (1 << (4 - rx))) {
                        for (int sy = 0; sy < scale; ++sy)
                            for (int sx = 0; sx < scale; ++sx)
                                setPixel(cx + rx * scale + sx, y + ry * scale + sy, r, g, b, 255);
                    }
                }
            }
            cx += 6 * scale;
        }
    }

    void drawTextCentered(int y, const std::string& text, int scale, uint8_t r, uint8_t g, uint8_t b) {
        int totalW = static_cast<int>(text.size()) * 6 * scale;
        drawText((W - totalW) / 2, y, text, scale, r, g, b);
    }

    void drawBar(int x, int y, int w, int h, float frac, uint8_t r, uint8_t g, uint8_t b) {
        fillRect(x, y, w, h, 22, 24, 30, 220);
        int fw = static_cast<int>(w * std::clamp(frac, 0.0f, 1.0f));
        fillRect(x, y, fw, h, r, g, b, 255);
    }

    void renderOverlayScreen(ScreenMode mode, const PlayerState& p) {
        fillRect(0, 0, W, H, 5, 6, 10, 215);
        if (mode == ScreenMode::Title) {
            drawTextCentered(56, "LOST IN THE DARK", 3, 232, 232, 240);
            drawTextCentered(96, "PROCEDURAL 2.5D/3D CAVE SURVIVAL HORROR", 1, 155, 148, 175);
            drawTextCentered(132, "FIND 3 MINE FUSES TO POWER THE EXIT LIFT", 1, 120, 220, 180);
            drawTextCentered(162, "WASD: MOVE   MOUSE: LOOK   SHIFT: SPRINT   CTRL: CROUCH", 1, 195, 195, 205);
            drawTextCentered(178, "F: FLASHLIGHT   R: BATTERY   G: FLARE   Q: PILLS", 1, 195, 195, 205);
            drawTextCentered(194, "E: DOORS / CRACKED WALLS   C: CHALK   SPACE: BLINK", 1, 195, 195, 205);
            drawTextCentered(210, "H: ENTITY COUNTER GUIDE   TAB: MAP   ESC: QUIT", 1, 195, 195, 205);
            drawTextCentered(262, "PRESS [ENTER] OR CLICK TO DESCEND", 2, 240, 195, 100);
        } else if (mode == ScreenMode::Dead) {
            drawTextCentered(98, "YOU WERE LOST IN THE DARK", 2, 225, 62, 62);
            char buf[96];
            std::snprintf(buf, sizeof(buf), "FUSES:%d/%d   SECRETS:%d   NOTES:%d",
                          p.fuses, p.fusesNeeded, p.secretsFound, p.notesRead);
            drawTextCentered(152, buf, 1, 200, 195, 205);
            drawTextCentered(208, "PRESS [ENTER] TO DESCEND AGAIN", 1, 230, 220, 185);
        } else if (mode == ScreenMode::Escaped) {
            drawTextCentered(94, "YOU REACHED THE SURFACE", 2, 110, 240, 160);
            char buf[96];
            std::snprintf(buf, sizeof(buf), "SANITY:%d%%   TEMP:%.1fC   SECRETS:%d   NOTES:%d",
                          static_cast<int>(p.sanity), p.bodyTemp, p.secretsFound, p.notesRead);
            drawTextCentered(148, buf, 1, 205, 220, 210);
            drawTextCentered(206, "PRESS [ENTER] FOR A NEW PROCEDURAL CAVERN", 1, 230, 220, 185);
        }
    }
};

} // namespace litd
