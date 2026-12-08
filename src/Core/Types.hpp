#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include <array>
#include <cmath>

namespace litd {

struct Vec2 {
    float x = 0.0f;
    float y = 0.0f;

    Vec2 operator+(const Vec2& o) const { return {x + o.x, y + o.y}; }
    Vec2 operator-(const Vec2& o) const { return {x - o.x, y - o.y}; }
    Vec2 operator*(float s) const { return {x * s, y * s}; }
    float lengthSq() const { return x * x + y * y; }
    float length() const { return std::sqrt(lengthSq()); }
    Vec2 normalized() const {
        float l = length();
        return l > 1e-5f ? Vec2{x / l, y / l} : Vec2{0.0f, 0.0f};
    }
};

enum class Biome : uint8_t {
    Limestone  = 0,  // Classic damp dark cavern (cool)
    MineShaft  = 1,  // Abandoned timber-framed shafts & storage rooms (cool-neutral)
    Geode      = 2,  // Crystalline amethyst/quartz chambers (chilly, shimmering)
    Flooded    = 3,  // Lower-elevation sunken icy water tunnels (freezing)
    Geothermal = 4,  // Volcanic basalt & scalding hydrothermal vents (hot)
};

// Smooth per-position biome blend weights (sum to 1.0)
struct BiomeWeights {
    std::array<float, 5> w{1.0f, 0.0f, 0.0f, 0.0f, 0.0f};

    Biome dominant() const {
        int best = 0;
        for (int i = 1; i < 5; ++i)
            if (w[i] > w[best]) best = i;
        return static_cast<Biome>(best);
    }
};

enum class TileType : uint8_t {
    Floor        = 0,
    RockWall     = 1,  // Standard limestone rock
    MineTimber   = 2,  // Abandoned mine shaft support wall
    GeodeWall    = 3,  // Crystalline geode wall
    FloodedWall  = 4,  // Wet mossy sunken cavern wall
    VentWall     = 5,  // Glowing basalt geothermal fissure wall
    CrackedWall  = 6,  // Breakable / passable secret wall (interact E to pry open)
    MineDoor     = 7,  // Rusted/wooden abandoned room door (interact E to open)
    ExitLadder   = 8,  // Surface ascent shaft (win objective once 3 fuses collected)
};

inline bool isSolidTile(TileType t) {
    return t != TileType::Floor;
}

enum class ItemType : uint8_t {
    Battery = 0,
    Flare,
    Pills,
    Note,
    Fuse,
};

struct WorldItem {
    Vec2     pos;
    ItemType type;
    bool     collected = false;
    int      noteIndex = -1;
};

struct ActiveFlare {
    Vec2  pos;
    float y       = 0.0f;
    float life    = 28.0f;
    float maxLife = 28.0f;
};

struct ChalkMark {
    int   tileX = 0;
    int   tileY = 0;
    float worldX = 0.0f;
    float worldY = 0.0f;
    float worldZ = 0.0f;
};

enum class EntityType : uint8_t {
    StillHunter = 0,  // Hunts movement: freeze when it rumbles nearby
    BlinkFeeder = 1,  // Advances rapidly when you blink or flashlight flickers
    TorchHater  = 2,  // Enraged by direct flashlight beams: kill light to pass
    Mimic       = 3,  // Echoes footsteps, drains sanity when stared at
    FrostWeep   = 4,  // Flooded/cold stalker: drains body temp, repelled by flares/vents
    VentLurker  = 5,  // Heat/sound predator: drawn to sprint/flares, loses you in cold water or crouch
    Phantom     = 6,  // Sanity hallucination: vanishes when flashlight hits it or on blink
};

struct Entity {
    EntityType type;
    Vec2       pos;
    Vec2       homePos;
    Vec2       vel;
    float      stateTimer    = 0.0f;
    float      audioTimer    = 0.0f;
    float      aggro         = 0.0f;
    float      visibility    = 1.0f;
    bool       active        = true;
    bool       seenThisFrame = false;
};

struct PlayerState {
    Vec2  pos{7.5f, 7.5f};
    float eyeY        = 1.15f;    // Smooth 3D vertical camera elevation (drops in lower water caves!)
    float angle       = 0.0f;     // Yaw (radians)
    float pitch       = 0.0f;     // Pitch (radians, mouse look up/down)
    float bobPhase    = 0.0f;
    float speed       = 0.0f;

    // Survival vitals
    float hp          = 100.0f;
    float sanity      = 100.0f;
    float bodyTemp    = 37.0f;    // Celsius
    float stamina     = 100.0f;
    float battery     = 100.0f;

    // Mechanics
    bool  flashlightOn      = true;
    float flashlightFlicker = 1.0f;
    bool  crouching         = false;
    bool  sprinting         = false;
    bool  inWater           = false;
    float waterDepth        = 0.0f; // 0..1 smooth submersion/wading factor

    // Blink mechanic
    float blinkTimer    = 0.0f;
    float blinkDuration = 0.0f;
    float blinkAmount   = 0.0f;

    // Inventory
    int batteries    = 2;
    int flares       = 3;
    int pills        = 1;
    int chalk        = 8;
    int fuses        = 0;
    int fusesNeeded  = 3;
    int secretsFound = 0;
    int notesRead    = 0;

    // Feedback timers
    float damageFlash   = 0.0f;
    float fractureFlash = 0.0f;
    float stepTimer     = 0.0f;
    Biome currentBiome  = Biome::Limestone;
    BiomeWeights biomeBlend{};
};

struct Message {
    std::string text;
    float       timer   = 0.0f;
    float       maxTime = 3.5f;
};

enum class ScreenMode : uint8_t {
    Title,
    Playing,
    Dead,
    Escaped,
};

inline const char* biomeName(Biome b) {
    switch (b) {
        case Biome::Limestone:  return "LIMESTONE CAVERN";
        case Biome::MineShaft:  return "ABANDONED MINE";
        case Biome::Geode:      return "GEODE CHAMBER";
        case Biome::Flooded:    return "SUBMERGED TUNNEL";
        case Biome::Geothermal: return "HYDROTHERMAL VENTS";
    }
    return "UNKNOWN";
}

inline const char* entityName(EntityType t) {
    switch (t) {
        case EntityType::StillHunter: return "The Stillness";
        case EntityType::BlinkFeeder: return "The Blinker";
        case EntityType::TorchHater:  return "The Moth";
        case EntityType::Mimic:       return "The Hollow";
        case EntityType::FrostWeep:   return "The Frost-Weep";
        case EntityType::VentLurker:  return "The Cinder";
        case EntityType::Phantom:     return "Hallucination";
    }
    return "Unknown";
}

} // namespace litd
