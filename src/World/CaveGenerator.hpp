#pragma once
#include "../Core/Config.hpp"
#include "../Core/Types.hpp"
#include <array>
#include <vector>
#include <random>
#include <cmath>
#include <algorithm>

namespace litd {

struct WorldMap {
    static constexpr int W = cfg::MAP_W;
    static constexpr int H = cfg::MAP_H;
    static constexpr float WATER_LEVEL = -0.52f; // Water surface sits in the sunken lower-Y basin

    std::array<TileType,     W * H> tiles{};
    std::array<Biome,        W * H> biomes{};
    std::array<BiomeWeights, W * H> smoothBiomes{};
    std::array<float,        W * H> floorY{};
    std::array<float,        W * H> ceilY{};
    std::array<bool,         W * H> visited{};

    std::vector<WorldItem>   items;
    std::vector<ActiveFlare> flares;
    std::vector<ChalkMark>   chalkMarks;
    std::vector<Vec2>        ventLights;
    std::vector<Vec2>        geodeLights;
    Vec2                     spawnPos{7.5f, 7.5f};
    Vec2                     exitPos{49.5f, 48.5f};
    bool                     meshDirty = true;

    bool inBounds(int x, int y) const { return x >= 0 && x < W && y >= 0 && y < H; }

    TileType tileAt(int x, int y) const {
        if (!inBounds(x, y)) return TileType::RockWall;
        return tiles[y * W + x];
    }

    void setTile(int x, int y, TileType t) {
        if (inBounds(x, y)) {
            tiles[y * W + x] = t;
            meshDirty = true;
        }
    }

    Biome biomeAt(int x, int y) const {
        if (!inBounds(x, y)) return Biome::Limestone;
        return biomes[y * W + x];
    }

    void setBiome(int x, int y, Biome b) {
        if (inBounds(x, y)) biomes[y * W + x] = b;
    }

    // Bilinearly sampled smooth biome weights at any world (x, z)
    BiomeWeights sampleBiomeWeights(float wx, float wz) const {
        float fx = std::clamp(wx - 0.5f, 0.0f, static_cast<float>(W - 1));
        float fz = std::clamp(wz - 0.5f, 0.0f, static_cast<float>(H - 1));
        int x0 = std::clamp(static_cast<int>(std::floor(fx)), 0, W - 1);
        int z0 = std::clamp(static_cast<int>(std::floor(fz)), 0, H - 1);
        int x1 = std::min(x0 + 1, W - 1);
        int z1 = std::min(z0 + 1, H - 1);
        float tx = fx - x0;
        float tz = fz - z0;

        const auto& a = smoothBiomes[z0 * W + x0];
        const auto& b = smoothBiomes[z0 * W + x1];
        const auto& c = smoothBiomes[z1 * W + x0];
        const auto& d = smoothBiomes[z1 * W + x1];

        BiomeWeights out;
        float sum = 0.0f;
        for (int i = 0; i < 5; ++i) {
            float v = (a.w[i] * (1.0f - tx) + b.w[i] * tx) * (1.0f - tz)
                    + (c.w[i] * (1.0f - tx) + d.w[i] * tx) * tz;
            out.w[i] = v;
            sum += v;
        }
        if (sum > 1e-5f) for (float& v : out.w) v /= sum;
        return out;
    }

    // Smoothly interpolated floor elevation Y at any world (x, z)
    float sampleFloorY(float wx, float wz) const {
        float fx = std::clamp(wx - 0.5f, 0.0f, static_cast<float>(W - 1));
        float fz = std::clamp(wz - 0.5f, 0.0f, static_cast<float>(H - 1));
        int x0 = std::clamp(static_cast<int>(std::floor(fx)), 0, W - 1);
        int z0 = std::clamp(static_cast<int>(std::floor(fz)), 0, H - 1);
        int x1 = std::min(x0 + 1, W - 1);
        int z1 = std::min(z0 + 1, H - 1);
        float tx = fx - x0;
        float tz = fz - z0;

        float a = floorY[z0 * W + x0];
        float b = floorY[z0 * W + x1];
        float c = floorY[z1 * W + x0];
        float d = floorY[z1 * W + x1];
        return (a * (1.0f - tx) + b * tx) * (1.0f - tz)
             + (c * (1.0f - tx) + d * tx) * tz;
    }

    float sampleCeilY(float wx, float wz) const {
        float fx = std::clamp(wx - 0.5f, 0.0f, static_cast<float>(W - 1));
        float fz = std::clamp(wz - 0.5f, 0.0f, static_cast<float>(H - 1));
        int x0 = std::clamp(static_cast<int>(std::floor(fx)), 0, W - 1);
        int z0 = std::clamp(static_cast<int>(std::floor(fz)), 0, H - 1);
        int x1 = std::min(x0 + 1, W - 1);
        int z1 = std::min(z0 + 1, H - 1);
        float tx = fx - x0;
        float tz = fz - z0;

        float a = ceilY[z0 * W + x0];
        float b = ceilY[z0 * W + x1];
        float c = ceilY[z1 * W + x0];
        float d = ceilY[z1 * W + x1];
        return (a * (1.0f - tx) + b * tx) * (1.0f - tz)
             + (c * (1.0f - tx) + d * tx) * tz;
    }

    bool isWalkable(float wx, float wy, float radius = cfg::PLAYER_RADIUS) const {
        const float ox[4] = {-radius, radius, -radius, radius};
        const float oy[4] = {-radius, -radius, radius, radius};
        for (int i = 0; i < 4; ++i) {
            int tx = static_cast<int>(std::floor(wx + ox[i]));
            int ty = static_cast<int>(std::floor(wy + oy[i]));
            if (isSolidTile(tileAt(tx, ty))) return false;
        }
        return true;
    }

    // Smoothly blended ambient temperature across biome transitions
    float ambientTempAt(float wx, float wz) const {
        static constexpr float temps[5] = {36.3f, 36.8f, 35.8f, 32.0f, 41.2f};
        BiomeWeights bw = sampleBiomeWeights(wx, wz);
        float t = 0.0f;
        for (int i = 0; i < 5; ++i) t += bw.w[i] * temps[i];
        return t;
    }

    static const std::vector<std::string>& loreNotes() {
        static const std::vector<std::string> notes = {
            "LOG 01: The lift breaker blew. Three fuses went missing down the shafts.",
            "LOG 02: If the dark rumbles, STOP MOVING. The Stillness only hunts motion.",
            "LOG 03: Don't shine your lamp on The Moth. Kill the beam [F] to slip past.",
            "LOG 04: The sunken water cave will freeze you. Drop a flare [G] to thaw.",
            "LOG 05: Cracked stone hides the old survey caches. Press [E] to break in.",
            "LOG 06: Flares repel The Frost-Weep, but The Cinder hunts heat—crouch or wade.",
            "LOG 07: My eyes burn. Every time I blink, The Blinker is two steps closer."
        };
        return notes;
    }
};

class CaveGenerator {
public:
    static void generate(WorldMap& map, std::vector<Entity>& entities, uint32_t seed = 0) {
        if (seed == 0) seed = std::random_device{}();
        std::mt19937 rng(seed);

        map.tiles.fill(TileType::RockWall);
        map.biomes.fill(Biome::Limestone);
        map.visited.fill(false);
        map.items.clear();
        map.flares.clear();
        map.chalkMarks.clear();
        map.ventLights.clear();
        map.geodeLights.clear();
        entities.clear();

        // 1. Assign macro biome zones with organic boundaries
        for (int y = 0; y < WorldMap::H; ++y) {
            for (int x = 0; x < WorldMap::W; ++x) {
                float dxC = (x - 28.0f) / 11.5f;
                float dyC = (y - 28.0f) / 11.5f;
                float wobble = std::sin(x * 0.22f) * 2.2f + std::cos(y * 0.22f) * 2.2f;
                Biome b = Biome::Limestone;
                if (dxC * dxC + dyC * dyC < 1.0f + wobble * 0.045f) {
                    b = Biome::Geode;
                } else if (x >= 28 && y < 28) {
                    b = Biome::MineShaft;
                } else if (x < 28 && y >= 28) {
                    b = Biome::Flooded;
                } else if (x >= 28 && y >= 28) {
                    b = Biome::Geothermal;
                }
                map.setBiome(x, y, b);
            }
        }

        // 2. Compute smooth Gaussian-like blended biome weights (radius 4)
        //    so transitions between every biome are gradual rather than instant!
        for (int y = 0; y < WorldMap::H; ++y) {
            for (int x = 0; x < WorldMap::W; ++x) {
                BiomeWeights bw{};
                bw.w = {0, 0, 0, 0, 0};
                float total = 0.0f;
                for (int dy = -4; dy <= 4; ++dy) {
                    for (int dx = -4; dx <= 4; ++dx) {
                        int nx = std::clamp(x + dx, 0, WorldMap::W - 1);
                        int ny = std::clamp(y + dy, 0, WorldMap::H - 1);
                        float dist2 = static_cast<float>(dx * dx + dy * dy);
                        float weight = std::exp(-dist2 / 6.5f);
                        bw.w[static_cast<int>(map.biomeAt(nx, ny))] += weight;
                        total += weight;
                    }
                }
                for (float& v : bw.w) v /= total;
                map.smoothBiomes[y * WorldMap::W + x] = bw;

                // Continuous floor elevation Y & ceiling height driven by smooth biome weights:
                // Flooded water caves sink down to Y = -1.25 (below water surface at -0.52),
                // creating natural descending slopes into the submerged tunnels!
                static constexpr float baseFloor[5] = { 0.00f,  0.10f, -0.15f, -1.25f, -0.35f };
                static constexpr float baseCeil[5]  = { 2.75f,  2.45f,  3.55f,  2.15f,  3.25f };
                float fy = 0.0f, cy = 0.0f;
                for (int i = 0; i < 5; ++i) {
                    fy += bw.w[i] * baseFloor[i];
                    cy += bw.w[i] * baseCeil[i];
                }
                // Subtle natural rock undulation (flattened in MineShafts)
                float organic = 1.0f - bw.w[static_cast<int>(Biome::MineShaft)];
                fy += (std::sin(x * 0.45f) * std::cos(y * 0.41f)) * 0.14f * organic;
                cy += (std::cos(x * 0.37f + y * 0.29f)) * 0.22f * organic;

                map.floorY[y * WorldMap::W + x] = fy;
                map.ceilY[y * WorldMap::W + x]  = cy;
            }
        }

        auto carveCircle = [&](int cx, int cy, int r) {
            for (int y = cy - r; y <= cy + r; ++y) {
                for (int x = cx - r; x <= cx + r; ++x) {
                    if (x <= 1 || y <= 1 || x >= WorldMap::W - 2 || y >= WorldMap::H - 2) continue;
                    if ((x - cx) * (x - cx) + (y - cy) * (y - cy) <= r * r)
                        map.setTile(x, y, TileType::Floor);
                }
            }
        };

        auto carveRect = [&](int x0, int y0, int x1, int y1) {
            for (int y = std::max(2, y0); y <= std::min(WorldMap::H - 3, y1); ++y)
                for (int x = std::max(2, x0); x <= std::min(WorldMap::W - 3, x1); ++x)
                    map.setTile(x, y, TileType::Floor);
        };

        auto carveWindingTunnel = [&](int x0, int y0, int x1, int y1, int width) {
            int cx = x0, cy = y0;
            int guard = 0;
            while ((cx != x1 || cy != y1) && guard++ < 600) {
                carveCircle(cx, cy, width);
                int dx = x1 - cx;
                int dy = y1 - cy;
                if (std::uniform_int_distribution<int>(0, 3)(rng) == 0) {
                    cx += std::uniform_int_distribution<int>(-1, 1)(rng);
                    cy += std::uniform_int_distribution<int>(-1, 1)(rng);
                } else if (std::abs(dx) > std::abs(dy)) {
                    cx += (dx > 0 ? 1 : -1);
                } else {
                    cy += (dy > 0 ? 1 : -1);
                }
                cx = std::clamp(cx, 3, WorldMap::W - 4);
                cy = std::clamp(cy, 3, WorldMap::H - 4);
            }
            carveCircle(x1, y1, width);
        };

        // 3. Carve main chambers in every biome
        carveCircle(7, 7, 3);
        carveCircle(16, 12, 3);
        carveCircle(28, 28, 4);
        carveCircle(12, 42, 4);
        carveCircle(18, 34, 3);
        carveCircle(42, 43, 4);
        carveCircle(48, 48, 3);

        // Straight abandoned mine shafts + side storage rooms (NE quadrant)
        carveRect(31, 9, 49, 11);
        carveRect(38, 6, 40, 23);
        carveRect(46, 11, 48, 25);
        carveRect(32, 4, 36, 7);
        map.setTile(34, 8, TileType::MineDoor);
        carveRect(42, 4, 47, 7);
        map.setTile(44, 8, TileType::MineDoor);
        carveRect(32, 14, 36, 19);
        map.setTile(37, 16, TileType::MineDoor);

        // Connect all biomes with winding organic tunnels
        carveWindingTunnel(7, 7, 16, 12, 1);
        carveWindingTunnel(16, 12, 28, 28, 1);
        carveWindingTunnel(16, 12, 31, 10, 1);
        carveWindingTunnel(28, 28, 39, 22, 1);
        carveWindingTunnel(28, 28, 18, 34, 1);
        carveWindingTunnel(18, 34, 12, 42, 1);
        carveWindingTunnel(12, 42, 42, 43, 1);
        carveWindingTunnel(28, 28, 42, 43, 1);
        carveWindingTunnel(47, 24, 42, 43, 1);
        carveWindingTunnel(42, 43, 48, 48, 1);

        // 4. Carve 3 secret alcoves sealed by CrackedWall
        auto addSecret = [&](int wallX, int wallY, int rx, int ry, ItemType reward, int noteIdx) {
            carveRect(rx - 1, ry - 1, rx + 1, ry + 1);
            map.setTile(wallX, wallY, TileType::CrackedWall);
            map.items.push_back({{rx + 0.5f, ry + 0.5f}, reward, false, -1});
            if (noteIdx >= 0)
                map.items.push_back({{rx + 0.2f, ry + 0.8f}, ItemType::Note, false, noteIdx});
        };
        carveRect(14, 15, 16, 17);
        addSecret(15, 18, 15, 20, ItemType::Pills, 4);

        carveRect(27, 22, 29, 24);
        addSecret(28, 21, 28, 19, ItemType::Battery, 6);

        carveRect(10, 45, 12, 47);
        addSecret(11, 48, 11, 50, ItemType::Flare, 3);

        // 5. Paint solid walls to match their biome
        for (int y = 0; y < WorldMap::H; ++y) {
            for (int x = 0; x < WorldMap::W; ++x) {
                if (map.tileAt(x, y) != TileType::RockWall) continue;
                switch (map.biomeAt(x, y)) {
                    case Biome::Limestone:  map.setTile(x, y, TileType::RockWall);    break;
                    case Biome::MineShaft:  map.setTile(x, y, TileType::MineTimber);  break;
                    case Biome::Geode:      map.setTile(x, y, TileType::GeodeWall);   break;
                    case Biome::Flooded:    map.setTile(x, y, TileType::FloodedWall); break;
                    case Biome::Geothermal: map.setTile(x, y, TileType::VentWall);    break;
                }
            }
        }

        map.setTile(50, 48, TileType::ExitLadder);
        map.spawnPos = {7.5f, 7.5f};
        map.exitPos  = {49.5f, 48.5f};

        // 6. Register ambient biome point lights
        for (int y = 2; y < WorldMap::H - 2; y += 3) {
            for (int x = 2; x < WorldMap::W - 2; x += 3) {
                if (map.tileAt(x, y) != TileType::Floor) continue;
                if (map.biomeAt(x, y) == Biome::Geothermal && (x + y) % 2 == 0)
                    map.ventLights.push_back({x + 0.5f, y + 0.5f});
                else if (map.biomeAt(x, y) == Biome::Geode && (x * 3 + y) % 5 == 0)
                    map.geodeLights.push_back({x + 0.5f, y + 0.5f});
            }
        }

        // 7. Objective Fuses & Survival Items
        map.items.push_back({{44.5f, 5.5f},  ItemType::Fuse, false, -1});
        map.items.push_back({{12.5f, 42.5f}, ItemType::Fuse, false, -1});
        map.items.push_back({{42.5f, 43.5f}, ItemType::Fuse, false, -1});

        map.items.push_back({{8.5f,  7.5f},  ItemType::Note,    false, 0});
        map.items.push_back({{16.5f, 12.5f}, ItemType::Battery, false, -1});
        map.items.push_back({{15.5f, 11.5f}, ItemType::Note,    false, 1});
        map.items.push_back({{34.5f, 5.5f},  ItemType::Battery, false, -1});
        map.items.push_back({{35.5f, 6.5f},  ItemType::Note,    false, 2});
        map.items.push_back({{34.5f, 16.5f}, ItemType::Pills,   false, -1});
        map.items.push_back({{33.5f, 17.5f}, ItemType::Flare,   false, -1});
        map.items.push_back({{28.5f, 28.5f}, ItemType::Flare,   false, -1});
        map.items.push_back({{27.5f, 29.5f}, ItemType::Battery, false, -1});
        map.items.push_back({{18.5f, 34.5f}, ItemType::Flare,   false, -1});
        map.items.push_back({{41.5f, 42.5f}, ItemType::Note,    false, 5});
        map.items.push_back({{43.5f, 44.5f}, ItemType::Pills,   false, -1});

        // 8. Entities
        auto addEnt = [&](EntityType type, float x, float y) {
            Entity e;
            e.type    = type;
            e.pos     = {x, y};
            e.homePos = {x, y};
            entities.push_back(e);
        };
        addEnt(EntityType::StillHunter, 20.5f, 16.5f);
        addEnt(EntityType::BlinkFeeder, 28.5f, 26.5f);
        addEnt(EntityType::TorchHater,  39.5f, 11.5f);
        addEnt(EntityType::Mimic,       46.5f, 18.5f);
        addEnt(EntityType::FrostWeep,   13.5f, 40.5f);
        addEnt(EntityType::VentLurker,  42.5f, 40.5f);

        map.meshDirty = true;
    }
};

} // namespace litd
