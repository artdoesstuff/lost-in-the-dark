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
    Limestone    = 0,  // Classic damp dark cavern (+0.20m)
    MineShaft    = 1,  // Abandoned timber-framed shafts (+0.45m)
    Geode        = 2,  // Crystalline amethyst/quartz chambers (-0.20m)
    Flooded      = 3,  // Sunken icy water tunnels (-1.65m)
    Geothermal   = 4,  // Volcanic basalt & hydrothermal vents (-0.75m)
    FungalGrotto = 5,  // Bioluminescent spore cavern (-0.45m)
    IceCavern    = 6,  // High-elevation glacial frost ridge (+1.65m)
    AbyssalChasm = 7,  // Deepest void-slate sinkhole (-2.40m)
};

constexpr int BIOME_COUNT = 8;

// Smooth per-position biome blend weights (sum to 1.0)
struct BiomeWeights {
    std::array<float, BIOME_COUNT> w{1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};

    Biome dominant() const {
        int best = 0;
        for (int i = 1; i < BIOME_COUNT; ++i)
            if (w[i] > w[best]) best = i;
        return static_cast<Biome>(best);
    }
};

enum class TileType : uint8_t {
    Floor        = 0,
    RockWall     = 1,
    MineTimber   = 2,
    GeodeWall    = 3,
    FloodedWall  = 4,
    VentWall     = 5,
    CrackedWall  = 6,
    MineDoor     = 7,
    ExitLadder   = 8,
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
    Medkit,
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
    StillHunter = 0,
    BlinkFeeder = 1,
    TorchHater  = 2,
    Mimic       = 3,
    FrostWeep   = 4,
    VentLurker  = 5,
    Phantom     = 6,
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
    uint32_t   aiId          = 0;
};

struct PlayerState {
    Vec2  pos{12.5f, 12.5f};
    Vec2  vel{0.0f, 0.0f};
    float eyeY        = 1.35f;
    float angle       = 0.0f;
    float pitch       = 0.0f;
    float swimRoll    = 0.0f;
    float bobPhase    = 0.0f;
    float speed       = 0.0f;

    // One-shot world noise pulse (doors, cracked walls, flare ignite) for Prowl AI
    Vec2  noisePos{0.0f, 0.0f};
    float noiseRadius = 0.0f;

    // Survival vitals
    float hp          = 100.0f;
    float sanity      = 100.0f;
    float bodyTemp    = 37.0f;
    float stamina     = 100.0f;
    float battery     = 100.0f;

    // Mechanics
    bool  flashlightOn      = true;
    float flashlightFlicker = 1.0f;
    bool  crouching         = false;
    bool  sprinting         = false;
    bool  inWater           = false;
    float waterDepth        = 0.0f;

    // Blink mechanic
    float blinkTimer    = 0.0f;
    float blinkDuration = 0.0f;
    float blinkAmount   = 0.0f;

    // Inventory
    int batteries    = 3;
    int flares       = 4;
    int pills        = 2;
    int medkits      = 0;
    int chalk        = 12;
    int fuses        = 0;
    int fusesNeeded  = 3;
    int secretsFound = 0;
    int notesRead    = 0;

    // Feedback & psychological horror timers
    float damageFlash   = 0.0f;
    float fractureFlash = 0.0f;
    float hudGlitch     = 0.0f;
    float stepTimer     = 0.0f;
    Biome currentBiome  = Biome::Limestone;
    BiomeWeights biomeBlend{};
    uint32_t mapSeed    = 0;
    std::string interactPrompt;
};

struct Message {
    std::string text;
    float       timer   = 0.0f;
    float       maxTime = 3.5f;
};

enum class ScreenMode : uint8_t {
    Title,
    Paused,
    Playing,
    Dead,
    Escaped,
};

struct GameSettings {
    float mouseSens    = 1.0f;   // 0.4 .. 2.4 multiplier
    float masterVolume = 0.85f;  // 0.0 .. 1.0
    bool  invertY      = false;
    bool  fullscreen   = true;
};

enum class MenuPage : uint8_t {
    Main = 0,
    Options,
    Controls,
    EntityGuide,
};

inline const char* biomeName(Biome b) {
    switch (b) {
        case Biome::Limestone:    return "LIMESTONE CAVERN";
        case Biome::MineShaft:    return "ABANDONED MINE";
        case Biome::Geode:        return "GEODE CHAMBER";
        case Biome::Flooded:      return "SUBMERGED TUNNEL";
        case Biome::Geothermal:   return "HYDROTHERMAL VENTS";
        case Biome::FungalGrotto: return "FUNGAL GROTTO";
        case Biome::IceCavern:    return "GLACIAL ICE RIDGE";
        case Biome::AbyssalChasm: return "ABYSSAL CHASM";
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
