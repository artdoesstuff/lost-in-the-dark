#pragma once
#include "../Core/Config.hpp"
#include "../Core/Types.hpp"
#include <array>
#include <vector>
#include <random>
#include <queue>
#include <cmath>
#include <algorithm>

namespace litd {

struct WorldMap {
    static constexpr int W = cfg::MAP_W;
    static constexpr int H = cfg::MAP_H;
    static constexpr float WATER_LEVEL = -0.52f;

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
    Vec2                     spawnPos{10.5f, 10.5f};
    Vec2                     exitPos{74.5f, 74.5f};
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
        for (int i = 0; i < 5; ++i) {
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
    // Generates a random 84x84 cave from mapSeed (0 = random seed).
    // Entity positions ALWAYS use a fresh random_device seed, even if mapSeed is reused!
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
        entities.clear();

        auto randInt = [&](int lo, int hi) {
            return std::uniform_int_distribution<int>(lo, hi)(rng);
        };
        auto randF = [&](float lo, float hi) {
            return std::uniform_real_distribution<float>(lo, hi)(rng);
        };

        // 1. Randomize the 5 Biome Voronoi seeds across the 84x84 cavern
        //    Order: Limestone (0), MineShaft (1), Geode (2), Flooded (3), Geothermal (4)
        std::array<Vec2, 5> biomeCenters{};
        std::array<int, 4> perm = {1, 2, 3, 4};
        std::shuffle(perm.begin(), perm.end(), rng);

        // Limestone spawn zone always in a corner-ish pocket, other 4 biomes distributed randomly
        biomeCenters[0] = {randF(11.0f, 18.0f), randF(11.0f, 18.0f)};
        const Vec2 slots[4] = {
            {randF(58.0f, 70.0f), randF(14.0f, 24.0f)},
            {randF(36.0f, 48.0f), randF(36.0f, 48.0f)},
            {randF(14.0f, 26.0f), randF(56.0f, 68.0f)},
            {randF(56.0f, 68.0f), randF(56.0f, 68.0f)},
        };
        for (int i = 0; i < 4; ++i) biomeCenters[perm[i]] = slots[i];

        float p1 = randF(0.14f, 0.24f);
        float p2 = randF(0.14f, 0.24f);
        for (int y = 0; y < WorldMap::H; ++y) {
            for (int x = 0; x < WorldMap::W; ++x) {
                float wx = static_cast<float>(x) + std::sin(y * p1) * 3.5f;
                float wy = static_cast<float>(y) + std::cos(x * p2) * 3.5f;
                int best = 0;
                float bestD = 1e9f;
                for (int i = 0; i < 5; ++i) {
                    float dx = wx - biomeCenters[i].x;
                    float dy = wy - biomeCenters[i].y;
                    float d = dx * dx + dy * dy;
                    if (d < bestD) { bestD = d; best = i; }
                }
                map.setBiome(x, y, static_cast<Biome>(best));
            }
        }

        // 2. Smooth Gaussian biome weights + continuous Y-elevation (sunken Flooded water caves)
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
                        float weight = std::exp(-dist2 / 6.8f);
                        bw.w[static_cast<int>(map.biomeAt(nx, ny))] += weight;
                        total += weight;
                    }
                }
                for (float& v : bw.w) v /= total;
                map.smoothBiomes[y * WorldMap::W + x] = bw;

                static constexpr float baseFloor[5] = { 0.00f,  0.10f, -0.15f, -1.25f, -0.35f };
                static constexpr float baseCeil[5]  = { 2.80f,  2.50f,  3.60f,  2.20f,  3.30f };
                float fy = 0.0f, cy = 0.0f;
                for (int i = 0; i < 5; ++i) {
                    fy += bw.w[i] * baseFloor[i];
                    cy += bw.w[i] * baseCeil[i];
                }
                float organic = 1.0f - bw.w[static_cast<int>(Biome::MineShaft)];
                fy += (std::sin(x * 0.43f) * std::cos(y * 0.39f)) * 0.14f * organic;
                cy += (std::cos(x * 0.35f + y * 0.31f)) * 0.22f * organic;

                map.floorY[y * WorldMap::W + x] = fy;
                map.ceilY[y * WorldMap::W + x]  = cy;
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
            while ((cx != x1 || cy != y1) && guard++ < 900) {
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

        // 3. Carve randomized chambers in each biome + intermediate waypoint pockets
        struct Chamber { int x, y; Biome b; };
        std::vector<Chamber> chambers;

        auto addChamber = [&](int cx, int cy, int r, Biome b) {
            cx = std::clamp(cx, 5, WorldMap::W - 6);
            cy = std::clamp(cy, 5, WorldMap::H - 6);
            carveCircle(cx, cy, r);
            chambers.push_back({cx, cy, b});
        };

        // Spawn pocket in Limestone
        int sx = static_cast<int>(biomeCenters[0].x);
        int sy = static_cast<int>(biomeCenters[0].y);
        addChamber(sx, sy, 3, Biome::Limestone);
        map.spawnPos = {sx + 0.5f, sy + 0.5f};

        // 2-3 randomized chambers per biome
        for (int b = 0; b < 5; ++b) {
            int count = (b == 0) ? 2 : 3;
            for (int k = 0; k < count; ++k) {
                int cx = static_cast<int>(biomeCenters[b].x) + randInt(-11, 11);
                int cy = static_cast<int>(biomeCenters[b].y) + randInt(-11, 11);
                addChamber(cx, cy, randInt(3, 4), static_cast<Biome>(b));
            }
        }

        // Straight abandoned mine corridors & gated storage rooms around MineShaft center
        int mx = std::clamp(static_cast<int>(biomeCenters[1].x), 12, WorldMap::W - 14);
        int my = std::clamp(static_cast<int>(biomeCenters[1].y), 12, WorldMap::H - 14);
        carveRect(mx - 8, my - 1, mx + 8, my + 1);
        carveRect(mx - 1, my - 8, mx + 1, my + 8);
        // 2 Abandoned storage rooms with MineDoors
        carveRect(mx - 7, my - 6, mx - 3, my - 3);
        map.setTile(mx - 5, my - 2, TileType::MineDoor);
        carveRect(mx + 3, my + 3, mx + 7, my + 6);
        map.setTile(mx + 5, my + 2, TileType::MineDoor);
        chambers.push_back({mx, my, Biome::MineShaft});

        // 4. Connect all chambers via spanning chain + random loop tunnels + dead-end branches
        for (size_t i = 0; i + 1 < chambers.size(); ++i) {
            carveWindingTunnel(chambers[i].x, chambers[i].y,
                               chambers[i + 1].x, chambers[i + 1].y, 1);
        }
        // Extra cross-connections so the cavern has creepy loops & flanking routes
        for (int i = 0; i < 6; ++i) {
            int a = randInt(0, static_cast<int>(chambers.size()) - 1);
            int b = randInt(0, static_cast<int>(chambers.size()) - 1);
            if (a != b)
                carveWindingTunnel(chambers[a].x, chambers[a].y, chambers[b].x, chambers[b].y, 1);
        }
        // Dead-end side branches for disorientation
        for (int i = 0; i < 6; ++i) {
            const auto& c = chambers[randInt(0, static_cast<int>(chambers.size()) - 1)];
            int tx = std::clamp(c.x + randInt(-10, 10), 4, WorldMap::W - 5);
            int ty = std::clamp(c.y + randInt(-10, 10), 4, WorldMap::H - 5);
            carveWindingTunnel(c.x, c.y, tx, ty, 1);
        }

        // 5. Place Exit Lift in the farthest Geothermal chamber from spawn
        Chamber exitCham = chambers.back();
        float bestExitD = -1.0f;
        for (const auto& c : chambers) {
            if (c.b == Biome::Geothermal) {
                float d = (Vec2{static_cast<float>(c.x), static_cast<float>(c.y)} - map.spawnPos).lengthSq();
                if (d > bestExitD) { bestExitD = d; exitCham = c; }
            }
        }
        carveCircle(exitCham.x, exitCham.y, 3);
        int exWallX = std::clamp(exitCham.x + 2, 3, WorldMap::W - 3);
        map.setTile(exWallX, exitCham.y, TileType::ExitLadder);
        map.setTile(exWallX - 1, exitCham.y, TileType::Floor);
        map.exitPos = {exWallX - 0.5f, exitCham.y + 0.5f};

        // 6. Carve 4 randomized secret alcoves sealed by CrackedWall
        std::vector<Vec2> floorTiles;
        for (int y = 4; y < WorldMap::H - 4; ++y)
            for (int x = 4; x < WorldMap::W - 4; ++x)
                if (map.tileAt(x, y) == TileType::Floor)
                    floorTiles.push_back({x + 0.5f, y + 0.5f});

        int secretsPlaced = 0;
        for (int tries = 0; tries < 250 && secretsPlaced < 4; ++tries) {
            int wx = randInt(5, WorldMap::W - 6);
            int wy = randInt(5, WorldMap::H - 6);
            if (!isSolidTile(map.tileAt(wx, wy))) continue;
            // Needs floor on north and solid on south (or vice versa) to carve a 3x3 alcove
            if (map.tileAt(wx, wy - 1) == TileType::Floor &&
                isSolidTile(map.tileAt(wx, wy + 1)) &&
                isSolidTile(map.tileAt(wx, wy + 2)) &&
                isSolidTile(map.tileAt(wx - 1, wy + 2)) &&
                isSolidTile(map.tileAt(wx + 1, wy + 2))) {
                carveRect(wx - 1, wy + 1, wx + 1, wy + 3);
                map.setTile(wx, wy, TileType::CrackedWall);
                ItemType rew = (secretsPlaced % 3 == 0) ? ItemType::Pills
                             : ((secretsPlaced % 3 == 1) ? ItemType::Battery : ItemType::Flare);
                map.items.push_back({{wx + 0.5f, wy + 2.5f}, rew, false, -1});
                map.items.push_back({{wx + 0.2f, wy + 2.2f}, ItemType::Note, false, (secretsPlaced + 3) % 7});
                secretsPlaced++;
            }
        }

        // 7. Paint remaining solid walls to match their local biome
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

        // 8. Register ambient biome point lights
        for (int y = 2; y < WorldMap::H - 2; y += 3) {
            for (int x = 2; x < WorldMap::W - 2; x += 3) {
                if (map.tileAt(x, y) != TileType::Floor) continue;
                if (map.biomeAt(x, y) == Biome::Geothermal && (x + y) % 2 == 0)
                    map.ventLights.push_back({x + 0.5f, y + 0.5f});
                else if (map.biomeAt(x, y) == Biome::Geode && (x * 3 + y) % 5 == 0)
                    map.geodeLights.push_back({x + 0.5f, y + 0.5f});
            }
        }

        // 9. Place 3 Fuses (one each in Mine, Flooded, Geode/Geothermal) + survival pickups & lore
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

        // Mine fuse inside one of the mine rooms or mine sector
        map.items.push_back({{static_cast<float>(mx - 5) + 0.5f, static_cast<float>(my - 4) + 0.5f}, ItemType::Fuse, false, -1});
        map.items.push_back({pickFloorInBiome(Biome::Flooded, 16.0f),    ItemType::Fuse, false, -1});
        map.items.push_back({pickFloorInBiome(Biome::Geothermal, 16.0f), ItemType::Fuse, false, -1});

        // Starter note right near spawn
        map.items.push_back({map.spawnPos + Vec2{1.0f, 0.0f}, ItemType::Note, false, 0});

        // Scatter batteries, flares, pills, and notes across the 84x84 map
        for (int i = 0; i < 7; ++i) {
            Biome b = static_cast<Biome>(i % 5);
            map.items.push_back({pickFloorInBiome(b, 6.0f), ItemType::Battery, false, -1});
            map.items.push_back({pickFloorInBiome(b, 6.0f), ItemType::Flare,   false, -1});
        }
        for (int i = 0; i < 4; ++i)
            map.items.push_back({pickFloorInBiome(static_cast<Biome>((i + 1) % 5), 10.0f), ItemType::Pills, false, -1});
        for (int n = 1; n < 7; ++n)
            map.items.push_back({pickFloorInBiome(static_cast<Biome>(n % 5), 8.0f), ItemType::Note, false, n});

        // 10. Spawn entities using a FRESH non-deterministic RNG (always different even on same mapSeed!)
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

        // 8 active entities patrolling the bigger 84x84 cavern
        addEnt(EntityType::StillHunter, Biome::Limestone,  13.0f);
        addEnt(EntityType::StillHunter, Biome::MineShaft,  18.0f);
        addEnt(EntityType::BlinkFeeder, Biome::Geode,      15.0f);
        addEnt(EntityType::TorchHater,  Biome::MineShaft,  15.0f);
        addEnt(EntityType::Mimic,       Biome::Geode,      16.0f);
        addEnt(EntityType::FrostWeep,   Biome::Flooded,    16.0f);
        addEnt(EntityType::FrostWeep,   Biome::Flooded,    22.0f);
        addEnt(EntityType::VentLurker,  Biome::Geothermal, 18.0f);
    }
};

} // namespace litd
