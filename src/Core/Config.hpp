#pragma once

namespace litd::cfg {

// Internal HUD & FBO resolution (upscaled cleanly to fullscreen via OpenGL)
constexpr int   RENDER_W   = 640;
constexpr int   RENDER_H   = 360;
constexpr int   WINDOW_W   = 1280;
constexpr int   WINDOW_H   = 720;

// Massive 112x112 procedural map
constexpr int   MAP_W      = 112;
constexpr int   MAP_H      = 112;
constexpr int   TEX_SIZE   = 64;

// Camera / movement
constexpr float FOV           = 1.15f;     // ~66 degrees
constexpr float WALK_SPEED    = 2.85f;
constexpr float SPRINT_SPEED  = 4.40f;
constexpr float CROUCH_SPEED  = 1.55f;
constexpr float WATER_MULT    = 0.64f;
constexpr float PLAYER_RADIUS = 0.24f;
constexpr float MOUSE_SENS    = 0.0024f;
constexpr float TURN_KEY_SPD  = 2.1f;

// Temperature tuning (Celsius)
constexpr float TEMP_NORMAL    = 37.0f;
constexpr float TEMP_COLD_WARN = 35.4f;
constexpr float TEMP_COLD_DANG = 34.2f;
constexpr float TEMP_HOT_WARN  = 38.6f;
constexpr float TEMP_HOT_DANG  = 39.8f;
constexpr float TEMP_MIN       = 31.5f;
constexpr float TEMP_MAX       = 42.5f;

// Blinking
constexpr float AUTO_BLINK_INTERVAL = 7.5f;
constexpr float BLINK_CLOSE_TIME    = 0.22f;

// Audio
constexpr int   AUDIO_SAMPLE_RATE = 44100;

} // namespace litd::cfg
