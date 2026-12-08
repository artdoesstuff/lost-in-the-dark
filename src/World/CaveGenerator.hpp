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
    static constexpr float WATER_LEVEL = -1.35f; // Water fills any basin below -1.35m naturally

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
    std::vector<Vec2>        fungalLights;
    Vec2                     spawnPos{12.5f, 12.5f};
    Vec2                     exitPos{95.5f, 95.5f};
    uint32_t                 mapSeed   = 0;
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
        for (int i = 0; i < BIOME_COUNT; ++i) {
            float v = (a.w[i] * (1.0f - tx) + b.w[i] * tx) * (1.0f - tz)
                    + (c.w[i] * (1.0f - tx) + d.w[i] * tx) * tz;
            out.w[i] = v;
            sum += v;
        }
        if (sum > 1e-5f) for (float& v : out.w) v /= sum;
        return out;
    }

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

    bool isWaterAt(float wx, float wz) const {
        return sampleFloorY(wx, wz) < WATER_LEVEL - 0.05f;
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

    float ambientTempAt(float wx, float wz) const {
        // Limestone, MineShaft, Geode, Flooded, Geothermal, FungalGrotto, IceCavern, AbyssalChasm
        static constexpr float temps[BIOME_COUNT] = {
            36.3f, 36.8f, 35.6f, 32.0f, 41.4f, 36.5f, 31.8f, 34.2f
        };
        BiomeWeights bw = sampleBiomeWeights(wx, wz);
        float t = 0.0f;
        for (int i = 0; i < BIOME_COUNT; ++i) t += bw.w[i] * temps[i];
        return t;
    }

    static const std::vector<std::string>& loreNotes() {
        static const std::vector<std::string> notes = {
            "LOG 01: The lift breaker blew. Three fuses went missing down the shafts.",
            "LOG 02: If the dark rumbles, STOP MOVING. The Stillness only hunts motion.",
            "LOG 03: Don't shine your lamp on The Moth. Kill the beam [F] to slip past.",
            "LOG 04: The sunken water cave & ice ridge freeze you. Drop a flare [G] to thaw.",
            "LOG 05: Cracked stone hides the old survey caches. Press [E] to break in.",
            "LOG 06: Flares repel The Frost-Weep, but The Cinder hunts heat—crouch or wade.",
            "LOG 07: The Fungal Grotto spores rot your focus. Keep moving through the glow.",
            "LOG 08: The Abyssal Chasm drops two meters below the vents. Watch your footing."
        };
        return notes;
    }
};

class CaveGenerator {
public:
    static void generate(WorldMap& map, std::vector<Entity>& entities, uint32_t mapSeed = 0) {
        if (mapSeed == 0) mapSeed = std::random_device{}();
        map.mapSeed = mapSeed;
        std::mt19937 rng(mapSeed);

        map.tiles.fill(TileType::RockWall);
        map.biomes.fill(Biome::Limestone);
        map.visited.fill(false);
        map.items.clear();
        map.flares.clear();
        map.chalkMarks.clear();
        map.ventLights.clear();
        map.geodeLights.clear();
        map.fungalLights.clear();
        entities.clear();

        auto randInt = [&](int lo, int hi) {
            return std::uniform_int_distribution<int>(lo, hi)(rng);
        };
        auto randF = [&](float lo, float hi) {
            return std::uniform_real_distribution<float>(lo, hi)(rng);
        };

        // 1. Distribute all 8 Biomes across the 112x112 cavern
        std::array<Vec2, BIOME_COUNT> biomeCenters{};
        std::array<int, 7> perm = {1, 2, 3, 4, 5, 6, 7};
        std::shuffle(perm.begin(), perm.end(), rng);

        // Limestone spawn zone in NW sector; 7 other biomes randomized across 7 macro slots
        biomeCenters[0] = {randF(14.0f, 22.0f), randF(14.0f, 22.0f)};
        const Vec2 slots[7] = {
            {randF(52.0f, 64.0f), randF(14.0f, 26.0f)}, // N-mid
            {randF(86.0f, 98.0f), randF(14.0f, 26.0f)}, // NE
            {randF(16.0f, 28.0f), randF(52.0f, 64.0f)}, // W-mid
            {randF(50.0f, 62.0f), randF(50.0f, 62.0f)}, // Center
            {randF(84.0f, 96.0f), randF(52.0f, 64.0f)}, // E-mid
            {randF(18.0f, 32.0f), randF(84.0f, 96.0f)}, // SW
            {randF(78.0f, 94.0f), randF(82.0f, 96.0f)}, // SE
        };
        for (int i = 0; i < 7; ++i) biomeCenters[perm[i]] = slots[i];

        float p1 = randF(0.11f, 0.19f);
        float p2 = randF(0.11f, 0.19f);
        for (int y = 0; y < WorldMap::H; ++y) {
            for (int x = 0; x < WorldMap::W; ++x) {
                float wx = static_cast<float>(x) + std::sin(y * p1) * 4.5f;
                float wy = static_cast<float>(y) + std::cos(x * p2) * 4.5f;
                int best = 0;
                float bestD = 1e9f;
                for (int i = 0; i < BIOME_COUNT; ++i) {
                    float dx = wx - biomeCenters[i].x;
                    float dy = wy - biomeCenters[i].y;
                    float d = dx * dx + dy * dy;
                    if (d < bestD) { bestD = d; best = i; }
                }
                map.setBiome(x, y, static_cast<Biome>(best));
            }
        }

        // 2. Smooth Gaussian biome weights (radius 5) + dramatic multi-tier Y elevation!
        //    IceCavern (+1.65m) -> MineShaft (+0.45m) -> Limestone (+0.20m) -> Geode (-0.20m)
        //    -> FungalGrotto (-0.45m) -> Geothermal (-0.75m) -> Flooded (-1.65m) -> AbyssalChasm (-2.40m)
        for (int y = 0; y < WorldMap::H; ++y) {
            for (int x = 0; x < WorldMap::W; ++x) {
                BiomeWeights bw{};
                bw.w.fill(0.0f);
                float total = 0.0f;
                for (int dy = -5; dy <= 5; ++dy) {
                    for (int dx = -5; dx <= 5; ++dx) {
                        int nx = std::clamp(x + dx, 0, WorldMap::W - 1);
                        int ny = std::clamp(y + dy, 0, WorldMap::H - 1);
                        float dist2 = static_cast<float>(dx * dx + dy * dy);
                        float weight = std::exp(-dist2 / 9.5f);
                        bw.w[static_cast<int>(map.biomeAt(nx, ny))] += weight;
                        total += weight;
                    }
                }
                for (float& v : bw.w) v /= total;
                map.smoothBiomes[y * WorldMap::W + x] = bw;

                static constexpr float baseFloor[BIOME_COUNT] = {
                     0.20f,  0.45f, -0.20f, -2.15f, -0.75f, -0.45f,  1.65f, -1.10f
                };
                static constexpr float baseCeil[BIOME_COUNT] = {
                     3.00f,  2.85f,  3.70f,  0.65f,  2.75f,  2.85f,  4.45f,  3.10f
                };
                float fy = 0.0f, cy = 0.0f;
                for (int i = 0; i < BIOME_COUNT; ++i) {
                    fy += bw.w[i] * baseFloor[i];
                    cy += bw.w[i] * baseCeil[i];
                }
                // Multi-octave natural rock ridges & dips (flattened inside MineShafts)
                float organic = 1.0f - bw.w[static_cast<int>(Biome::MineShaft)];
                float ridge = std::sin(x * 0.24f) * std::cos(y * 0.22f) * 0.34f
                            + std::sin(x * 0.51f + y * 0.43f) * 0.14f;
                fy += ridge * organic;
                cy += (std::cos(x * 0.29f - y * 0.27f) * 0.32f) * organic;

                map.floorY[y * WorldMap::W + x] = fy;
                map.ceilY[y * WorldMap::W + x]  = std::max(fy + 1.95f, cy);
            }
        }

        auto carveCircle = [&](int cx, int cy, int r) {
            for (int y = cy - r; y <= cy + r; ++y) {
                for (int x = cx - r; x <= cx + r; ++x) {
                    if (x <= 2 || y <= 2 || x >= WorldMap::W - 3 || y >= WorldMap::H - 3) continue;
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
            while ((cx != x1 || cy != y1) && guard++ < 1300) {
                carveCircle(cx, cy, width);
                int dx = x1 - cx;
                int dy = y1 - cy;
                if (randInt(0, 3) == 0) {
                    cx += randInt(-1, 1);
                    cy += randInt(-1, 1);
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

        // 3. Carve randomized chambers across all 8 biomes
        struct Chamber { int x, y; Biome b; };
        std::vector<Chamber> chambers;

        auto addChamber = [&](int cx, int cy, int r, Biome b) {
            cx = std::clamp(cx, 6, WorldMap::W - 7);
            cy = std::clamp(cy, 6, WorldMap::H - 7);
            carveCircle(cx, cy, r);
            chambers.push_back({cx, cy, b});
        };

        int sx = static_cast<int>(biomeCenters[0].x);
        int sy = static_cast<int>(biomeCenters[0].y);
        addChamber(sx, sy, 4, Biome::Limestone);
        map.spawnPos = {sx + 0.5f, sy + 0.5f};

        for (int b = 0; b < BIOME_COUNT; ++b) {
            int count = (b == 0) ? 2 : 3;
            for (int k = 0; k < count; ++k) {
                int cx = static_cast<int>(biomeCenters[b].x) + randInt(-14, 14);
                int cy = static_cast<int>(biomeCenters[b].y) + randInt(-14, 14);
                addChamber(cx, cy, randInt(3, 5), static_cast<Biome>(b));
            }
        }

        // Straight abandoned mine corridors & gated storage rooms
        int mx = std::clamp(static_cast<int>(biomeCenters[1].x), 14, WorldMap::W - 15);
        int my = std::clamp(static_cast<int>(biomeCenters[1].y), 14, WorldMap::H - 15);
        carveRect(mx - 10, my - 1, mx + 10, my + 1);
        carveRect(mx - 1, my - 10, mx + 1, my + 10);
        carveRect(mx - 8, my - 7, mx - 4, my - 3);
        map.setTile(mx - 6, my - 2, TileType::MineDoor);
        carveRect(mx + 4, my + 3, mx + 8, my + 7);
        map.setTile(mx + 6, my + 2, TileType::MineDoor);
        chambers.push_back({mx, my, Biome::MineShaft});

        // 4. Connect all chambers + extra loopbacks + dead-end branches
        for (size_t i = 0; i + 1 < chambers.size(); ++i) {
            carveWindingTunnel(chambers[i].x, chambers[i].y,
                               chambers[i + 1].x, chambers[i + 1].y, 1);
        }
        for (int i = 0; i < 10; ++i) {
            int a = randInt(0, static_cast<int>(chambers.size()) - 1);
            int b = randInt(0, static_cast<int>(chambers.size()) - 1);
            if (a != b)
                carveWindingTunnel(chambers[a].x, chambers[a].y, chambers[b].x, chambers[b].y, 1);
        }
        for (int i = 0; i < 10; ++i) {
            const auto& c = chambers[randInt(0, static_cast<int>(chambers.size()) - 1)];
            int tx = std::clamp(c.x + randInt(-14, 14), 4, WorldMap::W - 5);
            int ty = std::clamp(c.y + randInt(-14, 14), 4, WorldMap::H - 5);
            carveWindingTunnel(c.x, c.y, tx, ty, 1);
        }

        // 5. Place Exit Lift in the farthest Geothermal or Abyssal chamber from spawn
        Chamber exitCham = chambers.back();
        float bestExitD = -1.0f;
        for (const auto& c : chambers) {
            if (c.b == Biome::Geothermal || c.b == Biome::AbyssalChasm) {
                float d = (Vec2{static_cast<float>(c.x), static_cast<float>(c.y)} - map.spawnPos).lengthSq();
                if (d > bestExitD) { bestExitD = d; exitCham = c; }
            }
        }
        carveCircle(exitCham.x, exitCham.y, 3);
        int exWallX = std::clamp(exitCham.x + 2, 3, WorldMap::W - 3);
        map.setTile(exWallX, exitCham.y, TileType::ExitLadder);
        map.setTile(exWallX - 1, exitCham.y, TileType::Floor);
        map.exitPos = {exWallX - 0.5f, exitCham.y + 0.5f};

        // 6. Carve up to 5 randomized secret alcoves sealed by CrackedWall
        int secretsPlaced = 0;
        for (int tries = 0; tries < 400 && secretsPlaced < 5; ++tries) {
            int wx = randInt(6, WorldMap::W - 7);
            int wy = randInt(6, WorldMap::H - 7);
            if (!isSolidTile(map.tileAt(wx, wy))) continue;
            if (map.tileAt(wx, wy - 1) == TileType::Floor &&
                isSolidTile(map.tileAt(wx, wy + 1)) &&
                isSolidTile(map.tileAt(wx, wy + 2)) &&
                isSolidTile(map.tileAt(wx - 1, wy + 2)) &&
                isSolidTile(map.tileAt(wx + 1, wy + 2))) {
                carveRect(wx - 1, wy + 1, wx + 1, wy + 3);
                map.setTile(wx, wy, TileType::CrackedWall);
                ItemType rew = (secretsPlaced == 0) ? ItemType::Medkit : ((secretsPlaced % 3 == 0) ? ItemType::Pills
                             : ((secretsPlaced % 3 == 1) ? ItemType::Battery : ItemType::Flare));
                map.items.push_back({{wx + 0.5f, wy + 2.5f}, rew, false, -1});
                map.items.push_back({{wx + 0.2f, wy + 2.2f}, ItemType::Note, false, (secretsPlaced + 3) % 8});
                secretsPlaced++;
            }
        }

        // 7. Paint remaining solid walls
        for (int y = 0; y < WorldMap::H; ++y) {
            for (int x = 0; x < WorldMap::W; ++x) {
                if (map.tileAt(x, y) != TileType::RockWall) continue;
                switch (map.biomeAt(x, y)) {
                    case Biome::Limestone:    map.setTile(x, y, TileType::RockWall);    break;
                    case Biome::MineShaft:    map.setTile(x, y, TileType::MineTimber);  break;
                    case Biome::Geode:        map.setTile(x, y, TileType::GeodeWall);   break;
                    case Biome::Flooded:      map.setTile(x, y, TileType::FloodedWall); break;
                    case Biome::Geothermal:   map.setTile(x, y, TileType::VentWall);    break;
                    case Biome::FungalGrotto: map.setTile(x, y, TileType::RockWall);    break;
                    case Biome::IceCavern:    map.setTile(x, y, TileType::FloodedWall); break;
                    case Biome::AbyssalChasm: map.setTile(x, y, TileType::RockWall);    break;
                }
            }
        }

        // 8. Register ambient biome point lights
        for (int y = 2; y < WorldMap::H - 2; y += 3) {
            for (int x = 2; x < WorldMap::W - 2; x += 3) {
                if (map.tileAt(x, y) != TileType::Floor) continue;
                Biome b = map.biomeAt(x, y);
                if (b == Biome::Geothermal && (x + y) % 2 == 0)
                    map.ventLights.push_back({x + 0.5f, y + 0.5f});
                else if (b == Biome::Geode && (x * 3 + y) % 5 == 0)
                    map.geodeLights.push_back({x + 0.5f, y + 0.5f});
                else if (b == Biome::FungalGrotto && (x + y * 2) % 4 == 0)
                    map.fungalLights.push_back({x + 0.5f, y + 0.5f});
            }
        }

        // 9. Place 3 Fuses + survival pickups & lore
        auto pickFloorInBiome = [&](Biome target, float minDistFromSpawn) -> Vec2 {
            std::vector<Vec2> candidates;
            for (int y = 3; y < WorldMap::H - 3; ++y) {
                for (int x = 3; x < WorldMap::W - 3; ++x) {
                    if (map.tileAt(x, y) != TileType::Floor) continue;
                    Vec2 p{x + 0.5f, y + 0.5f};
                    if ((p - map.spawnPos).length() < minDistFromSpawn) continue;
                    if (map.biomeAt(x, y) == target) candidates.push_back(p);
                }
            }
            if (candidates.empty()) {
                for (const auto& c : chambers)
                    if (c.b == target) return {c.x + 0.5f, c.y + 0.5f};
                return map.exitPos;
            }
            return candidates[randInt(0, static_cast<int>(candidates.size()) - 1)];
        };

        map.items.push_back({{static_cast<float>(mx - 6) + 0.5f, static_cast<float>(my - 5) + 0.5f}, ItemType::Fuse, false, -1});
        map.items.push_back({pickFloorInBiome(Biome::Flooded, 20.0f),   ItemType::Fuse, false, -1});
        map.items.push_back({pickFloorInBiome(Biome::IceCavern, 20.0f), ItemType::Fuse, false, -1});

        map.items.push_back({map.spawnPos + Vec2{1.0f, 0.0f}, ItemType::Note, false, 0});

        for (int i = 0; i < 11; ++i) {
            Biome b = static_cast<Biome>(i % BIOME_COUNT);
            map.items.push_back({pickFloorInBiome(b, 8.0f), ItemType::Battery, false, -1});
            map.items.push_back({pickFloorInBiome(b, 8.0f), ItemType::Flare,   false, -1});
        }
        for (int i = 0; i < 6; ++i)
            map.items.push_back({pickFloorInBiome(static_cast<Biome>((i + 1) % BIOME_COUNT), 12.0f), ItemType::Pills, false, -1});
        // Scarce Medkits (only 2 placed in dangerous sectors)
        map.items.push_back({pickFloorInBiome(Biome::AbyssalChasm, 20.0f), ItemType::Medkit, false, -1});
        map.items.push_back({pickFloorInBiome(Biome::MineShaft, 18.0f),    ItemType::Medkit, false, -1});
        for (int n = 1; n < 8; ++n)
            map.items.push_back({pickFloorInBiome(static_cast<Biome>(n % BIOME_COUNT), 10.0f), ItemType::Note, false, n});

        // 10. Non-deterministic entity positions even if same mapSeed
        spawnEntitiesRandomly(map, entities);

        map.meshDirty = true;
    }

    static void spawnEntitiesRandomly(const WorldMap& map, std::vector<Entity>& entities) {
        entities.clear();
        std::mt19937 entRng(std::random_device{}());

        auto pickEntityPos = [&](Biome preferred, float minDistFromSpawn) -> Vec2 {
            std::vector<Vec2> pref;
            std::vector<Vec2> fallback;
            for (int y = 3; y < WorldMap::H - 3; ++y) {
                for (int x = 3; x < WorldMap::W - 3; ++x) {
                    if (map.tileAt(x, y) != TileType::Floor) continue;
                    Vec2 p{x + 0.5f, y + 0.5f};
                    if ((p - map.spawnPos).length() < minDistFromSpawn) continue;
                    fallback.push_back(p);
                    if (map.biomeAt(x, y) == preferred) pref.push_back(p);
                }
            }
            const auto& pool = !pref.empty() ? pref : fallback;
            if (pool.empty()) return map.exitPos;
            return pool[std::uniform_int_distribution<size_t>(0, pool.size() - 1)(entRng)];
        };

        auto addEnt = [&](EntityType type, Biome preferred, float minDist) {
            Entity e;
            e.type    = type;
            e.pos     = pickEntityPos(preferred, minDist);
            e.homePos = e.pos;
            e.stateTimer = std::uniform_real_distribution<float>(0.0f, 10.0f)(entRng);
            entities.push_back(e);
        };

        // 10 active entities patrolling the 112x112 8-biome cavern
        addEnt(EntityType::StillHunter, Biome::Limestone,    15.0f);
        addEnt(EntityType::StillHunter, Biome::AbyssalChasm, 24.0f);
        addEnt(EntityType::BlinkFeeder, Biome::Geode,        18.0f);
        addEnt(EntityType::BlinkFeeder, Biome::AbyssalChasm, 22.0f);
        addEnt(EntityType::TorchHater,  Biome::MineShaft,    18.0f);
        addEnt(EntityType::Mimic,       Biome::FungalGrotto, 18.0f);
        addEnt(EntityType::Mimic,       Biome::Geode,        20.0f);
        addEnt(EntityType::FrostWeep,   Biome::Flooded,      18.0f);
        addEnt(EntityType::FrostWeep,   Biome::IceCavern,    18.0f);
        addEnt(EntityType::VentLurker,  Biome::Geothermal,   20.0f);
    }
};

} // namespace litd
