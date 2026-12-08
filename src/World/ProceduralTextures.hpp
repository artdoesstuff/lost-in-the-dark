#pragma once
#include "../Core/Config.hpp"
#include "../Core/Types.hpp"
#include <array>
#include <cstdint>
#include <cmath>
#include <algorithm>

namespace litd {

struct Color {
    uint8_t r = 0, g = 0, b = 0, a = 255;
};

struct Texture {
    static constexpr int S = cfg::TEX_SIZE;
    std::array<Color, S * S> px{};

    Color sample(int x, int y) const {
        x = ((x % S) + S) % S;
        y = ((y % S) + S) % S;
        return px[y * S + x];
    }
};

class ProceduralAssets {
public:
    // Wall textures indexed by TileType (1..8)
    std::array<Texture, 9> wallTex{};
    // Entity sprites indexed by EntityType (0..6)
    std::array<Texture, 7> entityTex{};
    // Item sprites indexed by ItemType (0..4)
    std::array<Texture, 6> itemTex{};
    // Active lit flare sprite
    Texture flareLitTex{};

    void generate() {
        genRockWall(wallTex[static_cast<int>(TileType::RockWall)]);
        genMineTimber(wallTex[static_cast<int>(TileType::MineTimber)]);
        genGeodeWall(wallTex[static_cast<int>(TileType::GeodeWall)]);
        genFloodedWall(wallTex[static_cast<int>(TileType::FloodedWall)]);
        genVentWall(wallTex[static_cast<int>(TileType::VentWall)]);
        genCrackedWall(wallTex[static_cast<int>(TileType::CrackedWall)]);
        genMineDoor(wallTex[static_cast<int>(TileType::MineDoor)]);
        genExitLadder(wallTex[static_cast<int>(TileType::ExitLadder)]);

        genEntityStillHunter(entityTex[static_cast<int>(EntityType::StillHunter)]);
        genEntityBlinkFeeder(entityTex[static_cast<int>(EntityType::BlinkFeeder)]);
        genEntityTorchHater(entityTex[static_cast<int>(EntityType::TorchHater)]);
        genEntityMimic(entityTex[static_cast<int>(EntityType::Mimic)]);
        genEntityFrostWeep(entityTex[static_cast<int>(EntityType::FrostWeep)]);
        genEntityVentLurker(entityTex[static_cast<int>(EntityType::VentLurker)]);
        genEntityPhantom(entityTex[static_cast<int>(EntityType::Phantom)]);

        genItemBattery(itemTex[static_cast<int>(ItemType::Battery)]);
        genItemFlare(itemTex[static_cast<int>(ItemType::Flare)]);
        genItemPills(itemTex[static_cast<int>(ItemType::Pills)]);
        genItemNote(itemTex[static_cast<int>(ItemType::Note)]);
        genItemFuse(itemTex[static_cast<int>(ItemType::Fuse)]);
        genItemMedkit(itemTex[static_cast<int>(ItemType::Medkit)]);
        genLitFlare(flareLitTex);
    }

private:
    static constexpr int S = cfg::TEX_SIZE;

    static float hash2(int x, int y, uint32_t seed = 1337) {
        uint32_t h = (static_cast<uint32_t>(x) * 374761393u + static_cast<uint32_t>(y) * 668265263u) ^ (seed * 1442695041u);
        h = (h ^ (h >> 13)) * 1274126177u;
        return static_cast<float>((h ^ (h >> 16)) & 0xFFFFu) / 65535.0f;
    }

    static float fbm(float x, float y, uint32_t seed) {
        auto vnoise = [&](float fx, float fy, uint32_t s) {
            int ix = static_cast<int>(std::floor(fx));
            int iy = static_cast<int>(std::floor(fy));
            float tx = fx - ix;
            float ty = fy - iy;
            tx = tx * tx * (3.0f - 2.0f * tx);
            ty = ty * ty * (3.0f - 2.0f * ty);
            auto wrap = [](int v) { return ((v % 16) + 16) % 16; };
            float a = hash2(wrap(ix),     wrap(iy),     s);
            float b = hash2(wrap(ix + 1), wrap(iy),     s);
            float c = hash2(wrap(ix),     wrap(iy + 1), s);
            float d = hash2(wrap(ix + 1), wrap(iy + 1), s);
            return (a * (1 - tx) + b * tx) * (1 - ty) + (c * (1 - tx) + d * tx) * ty;
        };
        return 0.55f * vnoise(x, y, seed)
             + 0.30f * vnoise(x * 2.0f, y * 2.0f, seed + 17)
             + 0.15f * vnoise(x * 4.0f, y * 4.0f, seed + 53);
    }

    static uint8_t clamp8(float v) {
        return static_cast<uint8_t>(std::clamp(v, 0.0f, 255.0f));
    }

    void genRockWall(Texture& t) {
        for (int y = 0; y < S; ++y) {
            for (int x = 0; x < S; ++x) {
                float n = fbm(x * 0.14f, y * 0.14f, 11);
                float strata = std::sin(y * 0.28f + n * 4.0f) * 0.12f;
                float grain = (hash2(x, y, 29) - 0.5f) * 0.12f;
                float v = std::clamp(0.32f + n * 0.42f + strata + grain, 0.08f, 0.85f);
                // Crevices
                if (std::fabs(n - 0.5f) < 0.025f) v *= 0.45f;
                t.px[y * S + x] = {clamp8(v * 112), clamp8(v * 116), clamp8(v * 124), 255};
            }
        }
    }

    void genMineTimber(Texture& t) {
        genRockWall(t);
        for (int y = 0; y < S; ++y) {
            for (int x = 0; x < S; ++x) {
                bool post = (x < 9 || x >= S - 9);
                bool beam = (y < 10 || (y >= 28 && y < 35));
                if (post || beam) {
                    float wood = fbm(x * (post ? 0.45f : 0.09f), y * (post ? 0.09f : 0.45f), 71);
                    float dark = ((post && (x == 8 || x == S - 9)) || (beam && (y == 9 || y == 34))) ? 0.55f : 1.0f;
                    float v = (0.35f + wood * 0.45f) * dark;
                    t.px[y * S + x] = {clamp8(v * 135), clamp8(v * 92), clamp8(v * 58), 255};
                }
                // Iron bolts
                if ((x == 4 || x == S - 5) && (y == 5 || y == 31)) {
                    t.px[y * S + x] = {75, 70, 68, 255};
                }
            }
        }
    }

    void genGeodeWall(Texture& t) {
        for (int y = 0; y < S; ++y) {
            for (int x = 0; x < S; ++x) {
                float n = fbm(x * 0.16f, y * 0.16f, 103);
                // Faceted crystalline spikes
                float crystal = std::fabs(std::sin((x * 0.25f + y * 0.18f) + n * 3.2f))
                              * std::fabs(std::cos((x * 0.17f - y * 0.29f) - n * 2.5f));
                bool facet = crystal > 0.48f;
                if (facet) {
                    float glow = (crystal - 0.48f) * 2.1f;
                    t.px[y * S + x] = {
                        clamp8(110 + glow * 135),
                        clamp8(55  + glow * 95),
                        clamp8(165 + glow * 85),
                        255
                    };
                } else {
                    float v = 0.22f + n * 0.32f;
                    t.px[y * S + x] = {clamp8(v * 85), clamp8(v * 70), clamp8(v * 115), 255};
                }
            }
        }
    }

    void genFloodedWall(Texture& t) {
        for (int y = 0; y < S; ++y) {
            for (int x = 0; x < S; ++x) {
                float n = fbm(x * 0.15f, y * 0.15f, 211);
                float wet = (y > 38) ? 0.65f : 1.0f; // darkened waterline
                float moss = (n > 0.58f && y > 24) ? 1.0f : 0.0f;
                float v = (0.28f + n * 0.42f) * wet;
                float r = v * (72 - moss * 22);
                float g = v * (108 + moss * 36);
                float b = v * (126 - moss * 18);
                // Shimmering drip streaks
                if (hash2(x / 2, 0, 99) > 0.88f && y > 10) {
                    r += 16; g += 26; b += 34;
                }
                t.px[y * S + x] = {clamp8(r), clamp8(g), clamp8(b), 255};
            }
        }
    }

    void genVentWall(Texture& t) {
        for (int y = 0; y < S; ++y) {
            for (int x = 0; x < S; ++x) {
                float n = fbm(x * 0.15f, y * 0.15f, 307);
                float crack = std::fabs(n - 0.50f);
                if (crack < 0.042f) {
                    float heat = 1.0f - (crack / 0.042f);
                    t.px[y * S + x] = {
                        clamp8(190 + heat * 65),
                        clamp8(65  + heat * 145),
                        clamp8(15  + heat * 50),
                        255
                    };
                } else {
                    float v = 0.16f + n * 0.28f;
                    t.px[y * S + x] = {clamp8(v * 95), clamp8(v * 72), clamp8(v * 68), 255};
                }
            }
        }
    }

    void genCrackedWall(Texture& t) {
        genRockWall(t);
        // Distinct branching fracture lines so observant players spot secret passages
        for (int y = 0; y < S; ++y) {
            int cx = 32 + static_cast<int>(std::sin(y * 0.22f) * 9.0f);
            for (int dx = -1; dx <= 1; ++dx) {
                int x = std::clamp(cx + dx, 0, S - 1);
                t.px[y * S + x] = {12, 10, 14, 255};
            }
            if (y > 20 && y < 44) {
                int bx = std::clamp(cx + (y - 20) / 2, 0, S - 1);
                t.px[y * S + bx] = {14, 12, 16, 255};
            }
        }
    }

    void genMineDoor(Texture& t) {
        for (int y = 0; y < S; ++y) {
            for (int x = 0; x < S; ++x) {
                bool frame = (x < 6 || x >= S - 6 || y < 6);
                float plank = fbm(x * 0.35f, y * 0.08f, 409);
                bool seam = (x % 12 == 0) && !frame;
                float v = (frame ? 0.25f : 0.38f) + plank * 0.30f;
                if (seam) v *= 0.35f;
                // Rusted iron bands
                bool band = (y >= 16 && y <= 20) || (y >= 44 && y <= 48);
                if (band && !frame) {
                    t.px[y * S + x] = {clamp8(95 + plank * 40), clamp8(56 + plank * 20), clamp8(42), 255};
                } else {
                    t.px[y * S + x] = {clamp8(v * 125), clamp8(v * 82), clamp8(v * 52), 255};
                }
                // Handle
                if (x >= 47 && x <= 51 && y >= 30 && y <= 36) {
                    t.px[y * S + x] = {170, 145, 90, 255};
                }
            }
        }
    }

    void genExitLadder(Texture& t) {
        genMineTimber(t);
        // Steel elevator/shaft grate + ladder rungs + emerald/amber indicator light
        for (int y = 4; y < S; ++y) {
            for (int x = 18; x < S - 18; ++x) {
                bool rail = (x <= 21 || x >= S - 22);
                bool rung = ((y % 10) >= 0 && (y % 10) <= 2);
                if (rail || rung) {
                    t.px[y * S + x] = {150, 158, 165, 255};
                } else {
                    t.px[y * S + x] = {16, 20, 24, 255};
                }
            }
        }
        // Beacon lamp at top center
        for (int y = 6; y <= 13; ++y)
            for (int x = 28; x <= 35; ++x)
                t.px[y * S + x] = {80, 235, 145, 255};
    }

    // ---- Procedural 2.5D Entity Sprites ----
    static void clearTransparent(Texture& t) {
        for (auto& c : t.px) c = {0, 0, 0, 0};
    }

    static void fillEllipse(Texture& t, float cx, float cy, float rx, float ry, Color col) {
        for (int y = 0; y < S; ++y) {
            for (int x = 0; x < S; ++x) {
                float dx = (x - cx) / rx;
                float dy = (y - cy) / ry;
                if (dx * dx + dy * dy <= 1.0f) t.px[y * S + x] = col;
            }
        }
    }

    void genEntityStillHunter(Texture& t) {
        clearTransparent(t);
        // Tall gaunt silhouette with elongated limbs and faint sunken eyes
        fillEllipse(t, 32, 12, 6, 8, {26, 24, 28, 255});
        fillEllipse(t, 32, 33, 8, 17, {20, 18, 22, 255});
        for (int y = 20; y < 60; ++y) {
            int armL = 22 - (y - 20) / 6;
            int armR = 42 + (y - 20) / 6;
            for (int w = 0; w < 3; ++w) {
                if (armL + w >= 0) t.px[y * S + armL + w] = {18, 16, 20, 255};
                if (armR - w < S)  t.px[y * S + armR - w] = {18, 16, 20, 255};
            }
        }
        // Faint hollow eyes
        t.px[11 * S + 29] = {200, 195, 185, 255};
        t.px[11 * S + 35] = {200, 195, 185, 255};
    }

    void genEntityBlinkFeeder(Texture& t) {
        clearTransparent(t);
        // Pale hunched figure with a cluster of staring white-red eyes
        fillEllipse(t, 32, 26, 13, 18, {42, 36, 44, 255});
        fillEllipse(t, 32, 48, 9, 14, {32, 28, 36, 255});
        const int eyes[][2] = {{27, 20}, {36, 20}, {31, 25}, {25, 28}, {38, 27}, {32, 16}};
        for (auto& e : eyes) {
            fillEllipse(t, static_cast<float>(e[0]), static_cast<float>(e[1]), 2.5f, 2.0f, {235, 230, 230, 255});
            t.px[e[1] * S + e[0]] = {195, 30, 35, 255};
        }
    }

    void genEntityTorchHater(Texture& t) {
        clearTransparent(t);
        // Moth-like winged shadow horror with jagged silhouette & amber-red eyes
        fillEllipse(t, 32, 30, 7, 20, {28, 22, 24, 255});
        fillEllipse(t, 18, 28, 12, 16, {38, 28, 32, 230});
        fillEllipse(t, 46, 28, 12, 16, {38, 28, 32, 230});
        // Eye spots on wings
        fillEllipse(t, 17, 26, 3.2f, 3.2f, {165, 50, 35, 255});
        fillEllipse(t, 47, 26, 3.2f, 3.2f, {165, 50, 35, 255});
        // Glowing eyes
        t.px[17 * S + 29] = {255, 110, 40, 255};
        t.px[17 * S + 35] = {255, 110, 40, 255};
    }

    void genEntityMimic(Texture& t) {
        clearTransparent(t);
        // Humanoid silhouette with a stark, featureless pale mask
        fillEllipse(t, 32, 36, 10, 22, {22, 22, 26, 255});
        fillEllipse(t, 32, 14, 7.5f, 9.5f, {205, 200, 192, 255});
        // Hollow black sockets + vertical mouth crack
        fillEllipse(t, 29, 13, 1.8f, 2.4f, {10, 10, 12, 255});
        fillEllipse(t, 35, 13, 1.8f, 2.4f, {10, 10, 12, 255});
        for (int y = 17; y <= 22; ++y) t.px[y * S + 32] = {12, 10, 14, 255};
    }

    void genEntityFrostWeep(Texture& t) {
        clearTransparent(t);
        // Translucent glacial blue-white weeping figure with icicle shards
        fillEllipse(t, 32, 30, 11, 22, {125, 185, 225, 210});
        fillEllipse(t, 32, 14, 7, 8, {185, 225, 250, 235});
        for (int i = 0; i < 6; ++i) {
            int sx = 22 + i * 4;
            for (int y = 44; y < 58 - (i % 2) * 5; ++y)
                t.px[y * S + sx] = {160, 220, 255, 190};
        }
        // Dark frost tears
        t.px[13 * S + 29] = {25, 45, 70, 255};
        t.px[13 * S + 35] = {25, 45, 70, 255};
        for (int y = 14; y < 22; ++y) {
            t.px[y * S + 29] = {80, 160, 220, 255};
            t.px[y * S + 35] = {80, 160, 220, 255};
        }
    }

    void genEntityVentLurker(Texture& t) {
        clearTransparent(t);
        // Charred obsidian crawler with glowing magma veins
        fillEllipse(t, 32, 38, 15, 14, {32, 20, 18, 255});
        fillEllipse(t, 32, 24, 10, 9, {38, 22, 18, 255});
        for (int y = 20; y < 50; ++y) {
            int vx = 32 + static_cast<int>(std::sin(y * 0.45f) * 6.0f);
            t.px[y * S + vx] = {255, 110, 25, 255};
            if (y % 4 == 0) t.px[y * S + std::clamp(vx + 4, 0, S - 1)] = {255, 175, 45, 255};
        }
        t.px[23 * S + 28] = {255, 220, 90, 255};
        t.px[23 * S + 36] = {255, 220, 90, 255};
    }

    void genEntityPhantom(Texture& t) {
        clearTransparent(t);
        // Static-ridden shadow figure that feels unstable
        for (int y = 8; y < 60; ++y) {
            for (int x = 20; x < 44; ++x) {
                float dx = (x - 32.0f) / 10.0f;
                float dy = (y - 34.0f) / 24.0f;
                if (dx * dx + dy * dy < 1.0f && hash2(x, y, 777) > 0.35f) {
                    uint8_t a = static_cast<uint8_t>(140 + hash2(x, y, 888) * 90);
                    t.px[y * S + x] = {20, 12, 28, a};
                }
            }
        }
        t.px[16 * S + 29] = {225, 40, 75, 255};
        t.px[16 * S + 35] = {225, 40, 75, 255};
    }

    // ---- Procedural Item Sprites ----
    void genItemBattery(Texture& t) {
        clearTransparent(t);
        for (int y = 24; y < 52; ++y)
            for (int x = 24; x < 40; ++x)
                t.px[y * S + x] = (y < 32) ? Color{210, 165, 45, 255} : Color{45, 48, 56, 255};
        for (int y = 20; y < 24; ++y)
            for (int x = 28; x < 36; ++x)
                t.px[y * S + x] = {190, 195, 200, 255};
    }

    void genItemFlare(Texture& t) {
        clearTransparent(t);
        for (int y = 22; y < 54; ++y)
            for (int x = 28; x < 36; ++x)
                t.px[y * S + x] = (y < 27) ? Color{230, 210, 150, 255} : Color{195, 42, 38, 255};
    }

    void genItemPills(Texture& t) {
        clearTransparent(t);
        for (int y = 26; y < 52; ++y)
            for (int x = 25; x < 39; ++x)
                t.px[y * S + x] = (y < 31) ? Color{230, 230, 235, 255} : Color{215, 130, 55, 255};
        for (int y = 35; y < 46; ++y)
            for (int x = 27; x < 37; ++x)
                t.px[y * S + x] = {240, 240, 240, 255};
    }

    void genItemNote(Texture& t) {
        clearTransparent(t);
        for (int y = 22; y < 52; ++y)
            for (int x = 21; x < 43; ++x)
                t.px[y * S + x] = {225, 216, 192, 255};
        for (int row = 27; row < 48; row += 5)
            for (int x = 24; x < 40; ++x)
                t.px[row * S + x] = {60, 52, 46, 255};
    }

    void genItemFuse(Texture& t) {
        clearTransparent(t);
        for (int y = 22; y < 52; ++y)
            for (int x = 26; x < 38; ++x) {
                bool cap = (y < 28 || y >= 46);
                t.px[y * S + x] = cap ? Color{195, 175, 95, 255} : Color{70, 215, 185, 255};
            }
    }

    void genItemMedkit(Texture& t) {
        clearTransparent(t);
        for (int y = 24; y < 50; ++y)
            for (int x = 18; x < 46; ++x)
                t.px[y * S + x] = {225, 228, 232, 255};
        // Red medical cross
        for (int y = 29; y < 45; ++y)
            for (int x = 29; x < 35; ++x)
                t.px[y * S + x] = {205, 36, 38, 255};
        for (int y = 34; y < 40; ++y)
            for (int x = 24; x < 40; ++x)
                t.px[y * S + x] = {205, 36, 38, 255};
    }

    void genLitFlare(Texture& t) {
        clearTransparent(t);
        fillEllipse(t, 32, 46, 10, 8, {255, 120, 45, 170});
        fillEllipse(t, 32, 47, 5, 4, {255, 230, 175, 255});
        for (int y = 48; y < 56; ++y)
            for (int x = 29; x < 35; ++x)
                t.px[y * S + x] = {185, 38, 32, 255};
    }
};

} // namespace litd
