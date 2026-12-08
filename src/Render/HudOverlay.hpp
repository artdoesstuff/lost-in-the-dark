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

class HudOverlay {
public:
    static constexpr int W = cfg::RENDER_W;
    static constexpr int H = cfg::RENDER_H;

    std::vector<uint8_t> pixels; // RGBA8 (W * H * 4)

    HudOverlay() : pixels(W * H * 4, 0) {}

    void render(ScreenMode mode,
                MenuPage menuPage,
                int menuIndex,
                int optIndex,
                float elapsed,
                const PlayerState& p,
                const GameSettings& settings,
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
            renderMenuOrEndScreen(mode, menuPage, menuIndex, optIndex, elapsed, p, settings);
            return;
        }

        // Crosshair
        fillRect(W / 2 - 1, H / 2 - 1, 2, 2, 215, 220, 230, 190);

        // Contextual [E] interact prompt right below crosshair
        if (!p.interactPrompt.empty()) {
            int pw = static_cast<int>(p.interactPrompt.size()) * 6 + 14;
            fillRect((W - pw) / 2, H / 2 + 12, pw, 15, 6, 8, 12, 195);
            drawTextCentered(H / 2 + 16, p.interactPrompt, 1, 240, 220, 145);
        }

        // Top-left: Biome, depth/elevation, and objective (with low-sanity HUD gaslighting)
        bool glitch = (p.hudGlitch > 0.01f);
        const char* bLabel = biomeName(p.currentBiome);
        if (glitch) {
            static const char* lies[] = {"BEHIND YOU", "DON'T BLINK", "YOU NEVER LEFT", "IT IS WATCHING"};
            bLabel = lies[static_cast<int>(elapsed * 5.0f) % 4];
        }

        fillRect(8, 8, 254, 38, 6, 8, 12, 180);
        drawText(14, 13, bLabel, 1, glitch ? 235 : 215, glitch ? 75 : 220, glitch ? 85 : 235);
        char objBuf[72];
        int dispFuses = glitch ? 0 : p.fuses;
        std::snprintf(objBuf, sizeof(objBuf), "FUSES:%d/%d  SECRETS:%d  Y:%+.1fM",
                      dispFuses, p.fusesNeeded, p.secretsFound, p.eyeY - 1.18f);
        drawText(14, 24, objBuf, 1, glitch ? 225 : 115, glitch ? 95 : 225, glitch ? 95 : 180);
        drawText(14, 35, "[H] GUIDE  [TAB] MAP  [ESC] PAUSE", 1, 145, 150, 165);

        // Bottom-left: Vitals (HP, SANITY, TEMP, BATT, STAM)
        fillRect(8, H - 76, 216, 68, 6, 8, 12, 185);
        drawText(14, H - 70, "HP", 1, 225, 95, 95);
        drawBar (64, H - 69, 94, 6, p.hp / 100.0f, 210, 68, 68);

        drawText(14, H - 58, "SANITY", 1, 185, 138, 235);
        drawBar (64, H - 57, 94, 6, p.sanity / 100.0f, 162, 108, 225);

        uint8_t tr = 110, tg = 220, tb = 170;
        if (p.bodyTemp < cfg::TEMP_COLD_WARN)     { tr = 100; tg = 195; tb = 255; }
        else if (p.bodyTemp > cfg::TEMP_HOT_WARN) { tr = 250; tg = 120; tb = 55;  }
        char tempStr[32];
        std::snprintf(tempStr, sizeof(tempStr), "%.1fC", p.bodyTemp);
        drawText(14, H - 46, "TEMP", 1, tr, tg, tb);
        float tempNorm = (p.bodyTemp - cfg::TEMP_MIN) / (cfg::TEMP_MAX - cfg::TEMP_MIN);
        drawBar (64, H - 45, 94, 6, tempNorm, tr, tg, tb);
        drawText(164, H - 46, tempStr, 1, tr, tg, tb);

        drawText(14, H - 34, "BATT", 1, 235, 200, 95);
        drawBar (64, H - 33, 94, 6, p.battery / 100.0f, 225, 190, 75);

        drawText(14, H - 22, "STAM", 1, 115, 215, 235);
        drawBar (64, H - 21, 94, 6, p.stamina / 100.0f,
                 p.stamina < 25.0f ? 235 : 95,
                 p.stamina < 25.0f ? 145 : 205,
                 p.stamina < 25.0f ? 65  : 230);
        if (p.inWater) drawText(164, H - 22, "SWIM", 1, 110, 205, 250);

        // Bottom-right: Inventory
        fillRect(W - 196, H - 52, 188, 44, 6, 8, 12, 185);
        char inv1[64], inv2[64], inv3[64];
        std::snprintf(inv1, sizeof(inv1), "[R]BATT:%d  [G]FLARE:%d", p.batteries, p.flares);
        std::snprintf(inv2, sizeof(inv2), "[Q]PILL:%d  [V]MEDKIT:%d", p.pills, p.medkits);
        std::snprintf(inv3, sizeof(inv3), "[C]CHALK:%d", p.chalk);
        drawText(W - 190, H - 46, inv1, 1, 220, 215, 205);
        drawText(W - 190, H - 34, inv2, 1, 220, 215, 205);
        drawText(W - 190, H - 22, inv3, 1, 220, 215, 205);

        // Narrative / feedback banner
        if (msg.timer > 0.0f && !msg.text.empty()) {
            int tw = std::min(W - 20, static_cast<int>(msg.text.size()) * 6 + 18);
            fillRect((W - tw) / 2, H - 88, tw, 18, 6, 8, 12, 215);
            drawTextCentered(H - 83, msg.text, 1, 240, 234, 212);
        }

        // Toggleable Explored Map ([TAB])
        if (showMap) {
            const int cell = 1;
            const int ox = W - WorldMap::W * cell - 10;
            const int oy = 10;
            fillRect(ox - 3, oy - 3, WorldMap::W * cell + 6, WorldMap::H * cell + 6, 5, 6, 10, 215);
            for (int y = 0; y < WorldMap::H; ++y) {
                for (int x = 0; x < WorldMap::W; ++x) {
                    if (!map.visited[y * WorldMap::W + x]) continue;
                    uint8_t r = 95, g = 95, b = 105;
                    switch (map.biomeAt(x, y)) {
                        case Biome::Limestone:    r = 100; g = 102; b = 112; break;
                        case Biome::MineShaft:    r = 145; g = 106; b = 72;  break;
                        case Biome::Geode:        r = 158; g = 92;  b = 205; break;
                        case Biome::Flooded:      r = 62;  g = 140; b = 198; break;
                        case Biome::Geothermal:   r = 215; g = 98;  b = 46;  break;
                        case Biome::FungalGrotto: r = 45;  g = 195; b = 165; break;
                        case Biome::IceCavern:    r = 165; g = 220; b = 250; break;
                        case Biome::AbyssalChasm: r = 68;  g = 56;  b = 88;  break;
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

        if (showGuide) {
            drawEntityGuideBox();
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

    void drawEntityGuideBox() {
        fillRect(50, 48, W - 100, 244, 6, 8, 14, 240);
        drawTextCentered(60, "ENTITY FIELD GUIDE  ([H] OR [ESC] TO CLOSE)", 1, 235, 195, 105);
        drawText(66,  84, "THE STILLNESS   - HEARS RUMBLE? STOP MOVING COMPLETELY.", 1, 215, 215, 225);
        drawText(66, 106, "THE BLINKER     - SURGES WHEN YOU BLINK OR LIGHT FLICKERS.", 1, 215, 215, 225);
        drawText(66, 118, "                  KEEP FLASHLIGHT HEALTHY & BACK AWAY.", 1, 155, 165, 180);
        drawText(66, 138, "THE MOTH        - AGGROS ON FLASHLIGHT BEAM. KILL LIGHT [F].", 1, 215, 215, 225);
        drawText(66, 160, "THE HOLLOW      - DRAINS SANITY IF STARED AT. LOOK AWAY", 1, 215, 215, 225);
        drawText(66, 172, "                  AND WALK PAST; USE [Q] PILLS IF LOW.", 1, 155, 165, 180);
        drawText(66, 192, "THE FROST-WEEP  - FREEZES YOU IN FLOODED CAVES. DROP A", 1, 130, 205, 255);
        drawText(66, 204, "                  FLARE [G] OR RETREAT TO VENTS TO REPEL.", 1, 155, 165, 180);
        drawText(66, 224, "THE CINDER      - HUNTS SPRINTING & FLARES. CROUCH [CTRL]", 1, 250, 140, 80);
        drawText(66, 236, "                  OR WADE IN WATER, OR BAIT IT WITH A FLARE.", 1, 155, 165, 180);
        drawText(66, 256, "PHANTOMS        - SHINE FLASHLIGHT OR BLINK TO VANISH.", 1, 195, 145, 235);
    }

    void drawControlsBox() {
        fillRect(72, 68, W - 144, 210, 6, 8, 14, 240);
        drawTextCentered(82, "CONTROLS  ([ESC] / [ENTER] TO BACK)", 1, 235, 195, 105);
        drawText(92, 108, "W A S D / ARROWS   MOVE & STRAFE", 1, 215, 215, 225);
        drawText(92, 124, "MOUSE              LOOK (YAW & PITCH)", 1, 215, 215, 225);
        drawText(92, 140, "LEFT SHIFT         SPRINT", 1, 215, 215, 225);
        drawText(92, 156, "LEFT CTRL / ALT    CROUCH (QUIET)", 1, 215, 215, 225);
        drawText(92, 172, "F / R              TOGGLE FLASHLIGHT / RELOAD BATTERY", 1, 215, 215, 225);
        drawText(92, 188, "G / Q / V          FLARE / PILLS / MEDKIT (+55 HP)", 1, 215, 215, 225);
        drawText(92, 204, "E / C              INTERACT (DOORS, CRACKS, LIFT) / CHALK", 1, 215, 215, 225);
        drawText(92, 220, "SPACE              MANUAL BLINK", 1, 215, 215, 225);
        drawText(92, 236, "TAB / H / ESC      MAP / ENTITY GUIDE / PAUSE", 1, 215, 215, 225);
    }

    void drawOptionsBox(int optIndex, const GameSettings& st) {
        fillRect(108, 72, W - 216, 204, 6, 8, 14, 240);
        drawTextCentered(86, "OPTIONS  ([A/D] ADJUST   [ESC] BACK)", 1, 235, 195, 105);

        char row0[64], row1[64], row2[64], row3[64];
        std::snprintf(row0, sizeof(row0), "MOUSE SENSITIVITY :  %.1fX", st.mouseSens);
        std::snprintf(row1, sizeof(row1), "MASTER VOLUME     :  %d%%", static_cast<int>(st.masterVolume * 100.0f + 0.5f));
        std::snprintf(row2, sizeof(row2), "INVERT Y-AXIS     :  %s", st.invertY ? "ON" : "OFF");
        std::snprintf(row3, sizeof(row3), "FULLSCREEN        :  %s", st.fullscreen ? "ON" : "OFF");

        const char* rows[5] = {row0, row1, row2, row3, "BACK"};
        for (int i = 0; i < 5; ++i) {
            bool sel = (i == optIndex);
            int y = 116 + i * 26;
            if (sel) {
                fillRect(136, y - 4, W - 272, 19, 32, 36, 50, 230);
                drawTextCentered(y + 1, std::string("> ") + rows[i] + " <", 1, 245, 202, 105);
            } else {
                drawTextCentered(y + 1, rows[i], 1, 185, 188, 200);
            }
        }
    }

    void renderMenuOrEndScreen(ScreenMode mode, MenuPage page, int menuIndex, int optIndex,
                               float elapsed, const PlayerState& p, const GameSettings& settings) {
        fillRect(0, 0, W, H, 4, 5, 9, 175);

        if (mode == ScreenMode::Title) {
            if (page == MenuPage::Options)     { drawOptionsBox(optIndex, settings); return; }
            if (page == MenuPage::Controls)    { drawControlsBox(); return; }
            if (page == MenuPage::EntityGuide) { drawEntityGuideBox(); return; }

            fillRect(140, 32, W - 280, 290, 5, 6, 11, 205);
            drawTextCentered(48, "LOST IN THE DARK", 3, 235, 235, 242);
            drawTextCentered(86, "PROCEDURAL CAVERN SURVIVAL HORROR", 1, 155, 145, 175);
            drawTextCentered(104, "FIND 3 MINE FUSES. WATCH YOUR SANITY & TEMP.", 1, 115, 215, 175);

            const char* items[5] = {"DESCEND", "OPTIONS", "CONTROLS", "ENTITY GUIDE", "QUIT"};
            for (int i = 0; i < 5; ++i) {
                bool sel = (i == menuIndex);
                int y = 136 + i * 26;
                if (sel) {
                    fillRect(210, y - 4, W - 420, 20, 32, 36, 50, 230);
                    drawTextCentered(y + 1, std::string("> ") + items[i] + " <", 2, 245, 202, 105);
                } else {
                    drawTextCentered(y + 1, items[i], 2, 175, 178, 190);
                }
            }
            drawTextCentered(292, "[W/S] OR ARROWS TO SELECT   [ENTER] TO CONFIRM", 1, 130, 134, 148);
        } else if (mode == ScreenMode::Paused) {
            if (page == MenuPage::Options)     { drawOptionsBox(optIndex, settings); return; }
            if (page == MenuPage::Controls)    { drawControlsBox(); return; }
            if (page == MenuPage::EntityGuide) { drawEntityGuideBox(); return; }

            fillRect(160, 44, W - 320, 264, 5, 6, 11, 225);
            drawTextCentered(60, "PAUSED", 2, 232, 232, 240);
            char seedStr[48];
            std::snprintf(seedStr, sizeof(seedStr), "CAVERN SEED: %u", p.mapSeed);
            drawTextCentered(88, seedStr, 1, 135, 145, 165);

            const char* items[6] = {"RESUME", "OPTIONS", "CONTROLS", "ENTITY GUIDE", "MAIN MENU", "QUIT"};
            for (int i = 0; i < 6; ++i) {
                bool sel = (i == menuIndex);
                int y = 112 + i * 25;
                if (sel) {
                    fillRect(210, y - 3, W - 420, 19, 32, 36, 50, 235);
                    drawTextCentered(y + 1, std::string("> ") + items[i] + " <", 2, 245, 202, 105);
                } else {
                    drawTextCentered(y + 1, items[i], 2, 175, 178, 190);
                }
            }
        } else if (mode == ScreenMode::Dead) {
            drawTextCentered(98, "YOU WERE LOST IN THE DARK", 2, 225, 62, 62);
            char buf[96];
            std::snprintf(buf, sizeof(buf), "FUSES:%d/%d   SECRETS:%d   NOTES:%d",
                          p.fuses, p.fusesNeeded, p.secretsFound, p.notesRead);
            drawTextCentered(152, buf, 1, 200, 195, 205);
            drawTextCentered(208, "PRESS [ENTER] TO DESCEND AGAIN   [ESC] MENU", 1, 230, 220, 185);
        } else if (mode == ScreenMode::Escaped) {
            drawTextCentered(94, "YOU REACHED THE SURFACE", 2, 110, 240, 160);
            char buf[96];
            std::snprintf(buf, sizeof(buf), "SANITY:%d%%   TEMP:%.1fC   SECRETS:%d   NOTES:%d",
                          static_cast<int>(p.sanity), p.bodyTemp, p.secretsFound, p.notesRead);
            drawTextCentered(148, buf, 1, 205, 220, 210);
            drawTextCentered(206, "PRESS [ENTER] FOR A NEW CAVERN   [ESC] MENU", 1, 230, 220, 185);
        }
    }
};

} // namespace litd
