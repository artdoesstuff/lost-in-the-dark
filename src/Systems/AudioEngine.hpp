#pragma once
#include "../Core/Config.hpp"
#include "../Core/Types.hpp"
#include <SDL3/SDL.h>
#include "wauvio/sfx.hpp"
#include "wauvio/fx.hpp"

#include <array>
#include <atomic>
#include <cmath>
#include <mutex>
#include <string>
#include <vector>
#include <algorithm>
#include <iostream>

namespace litd {

enum class SfxId : int {
    // Looping ambience / music beds
    AmbLimestone = 0,
    AmbMine,
    AmbGeode,
    AmbFlooded,
    AmbGeothermal,
    AmbFungal,
    AmbIce,
    AmbAbyss,
    DroneTension,
    Heartbeat,

    // One-shots (spatial or 2D)
    StepStone,
    StepWood,
    StepWater,
    FlashlightClick,
    FlareIgnite,
    DoorCreak,
    SecretCrack,
    NoteRustle,
    CrystalChime,
    StillRumble,
    BlinkScreech,
    TorchScrape,
    MimicWhisper,
    FrostWail,
    VentHiss,
    HorrorStinger,
    SanityMusicBox,

    COUNT
};

struct SoundClip {
    std::vector<float> L;
    std::vector<float> R;
    size_t frames() const { return std::min(L.size(), R.size()); }
    bool   empty()  const { return frames() == 0; }
};

class AudioEngine {
public:
    bool init() {
        synthesizeAll();

        SDL_AudioSpec spec{};
        spec.format   = SDL_AUDIO_F32;
        spec.channels = 2;
        spec.freq     = cfg::AUDIO_SAMPLE_RATE;

        stream_ = SDL_OpenAudioDeviceStream(
            SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK,
            &spec,
            &AudioEngine::audioCallback,
            this
        );
        if (!stream_) {
            std::cerr << "[AudioEngine] SDL_OpenAudioDeviceStream failed: " << SDL_GetError()
                      << " (continuing silently)\n";
            return false;
        }
        SDL_ResumeAudioStreamDevice(stream_);
        running_ = true;
        return true;
    }

    void setMasterVolume(float v) { masterVol_.store(std::clamp(v, 0.0f, 1.0f)); }

    void shutdown() {
        running_ = false;
        if (stream_) {
            SDL_DestroyAudioStream(stream_);
            stream_ = nullptr;
        }
    }

    // Play a 2D or spatially panned one-shot (pan in [-1, 1], gain in [0, 1])
    void playOneShot(SfxId id, float gain = 0.7f, float pan = 0.0f) {
        if (!running_) return;
        const auto& clip = clips_[static_cast<int>(id)];
        if (clip.empty()) return;

        std::lock_guard<std::mutex> lock(mtx_);
        if (voices_.size() >= 24) voices_.erase(voices_.begin());
        Voice v;
        v.id   = id;
        v.gain = std::clamp(gain, 0.0f, 1.5f);
        v.pan  = std::clamp(pan, -1.0f, 1.0f);
        voices_.push_back(v);
    }

    // Play a 3D/2.5D world-positioned sound relative to the player
    void playSpatial(SfxId id, Vec2 sourcePos, Vec2 playerPos, float playerAngle,
                     float maxDist = 14.0f, float baseGain = 0.85f) {
        Vec2 d = sourcePos - playerPos;
        float dist = d.length();
        if (dist > maxDist) return;
        float atten = 1.0f - (dist / maxDist);
        atten = atten * atten;

        float rightX = -std::sin(playerAngle);
        float rightY =  std::cos(playerAngle);
        float pan = (dist > 0.05f) ? ((d.x * rightX + d.y * rightY) / dist) : 0.0f;
        playOneShot(id, baseGain * atten, std::clamp(pan, -0.95f, 0.95f));
    }

    // Update continuous biome crossfades smoothly across all 8 biomes
    void updateContinuous(const BiomeWeights& blend, float sanity, float bodyTemp, float nearestThreatDist) {
        std::lock_guard<std::mutex> lock(mtx_);
        for (int i = 0; i < BIOME_COUNT; ++i)
            targetBiomeGain_[i] = 0.34f * blend.w[i];

        float sanityFactor = 1.0f - std::clamp(sanity / 100.0f, 0.0f, 1.0f);
        float threatFactor = std::clamp(1.0f - (nearestThreatDist / 12.0f), 0.0f, 1.0f);
        targetDroneGain_ = 0.08f + 0.30f * std::max(sanityFactor, threatFactor);

        float tempStress = 0.0f;
        if (bodyTemp < cfg::TEMP_COLD_WARN)
            tempStress = std::clamp((cfg::TEMP_COLD_WARN - bodyTemp) / 2.2f, 0.0f, 1.0f);
        else if (bodyTemp > cfg::TEMP_HOT_WARN)
            tempStress = std::clamp((bodyTemp - cfg::TEMP_HOT_WARN) / 2.2f, 0.0f, 1.0f);

        targetHeartGain_ = 0.55f * std::max({sanityFactor * 0.8f, threatFactor, tempStress});
    }

private:
    struct Voice {
        SfxId  id    = SfxId::StepStone;
        size_t pos   = 0;
        float  gain  = 0.7f;
        float  pan   = 0.0f;
    };

    SDL_AudioStream* stream_ = nullptr;
    std::atomic<bool>  running_{false};
    std::atomic<float> masterVol_{0.85f};
    std::mutex mtx_;

    std::array<SoundClip, static_cast<int>(SfxId::COUNT)> clips_{};
    std::vector<Voice> voices_;

    // Looping bed playback state
    std::array<size_t, BIOME_COUNT> biomePos_{};
    std::array<float,  BIOME_COUNT> biomeGain_{0.3f, 0, 0, 0, 0, 0, 0, 0};
    std::array<float,  BIOME_COUNT> targetBiomeGain_{0.3f, 0, 0, 0, 0, 0, 0, 0};
    size_t dronePos_ = 0;
    float  droneGain_ = 0.1f, targetDroneGain_ = 0.1f;
    size_t heartPos_ = 0;
    float  heartGain_ = 0.0f, targetHeartGain_ = 0.0f;

    static SoundClip renderPreset(const std::string& id,
                                  double duration,
                                  uint64_t seed,
                                  bool addCaveReverb = false,
                                  const std::vector<std::pair<std::string, double>>& overrides = {}) {
        SoundClip out;
        try {
            namespace sfx = wauvio::sfx;
            const sfx::Preset* info = sfx::find(id);
            if (!info) return out;

            sfx::Effect e = sfx::make(id);
            e.seed(seed);
            // Set duration if the preset supports it
            for (const auto& ps : info->params) {
                if (ps.name == "duration") {
                    double d = std::clamp(duration, ps.min, ps.max);
                    e.set("duration", d);
                }
            }
            for (const auto& [k, v] : overrides) {
                for (const auto& ps : info->params) {
                    if (ps.name == k) {
                        e.set(k, std::clamp(v, ps.min, ps.max));
                    }
                }
            }

            sfx::RenderSettings rs;
            rs.sample_rate = cfg::AUDIO_SAMPLE_RATE;
            rs.channels    = 2;
            rs.peak_db     = -3.0;
            sfx::Rendered r = e.render(rs);

            wauvio::StereoBuffer buf = r.to_stereo();
            if (addCaveReverb && !buf.empty()) {
                wauvio::fx::Chain chain;
                auto& rev = chain.add<wauvio::fx::FdnReverb>();
                rev.decay_s = 2.4;
                rev.size    = 1.25;
                rev.mix     = 0.32;
                chain.process(buf, cfg::AUDIO_SAMPLE_RATE);
            }
            out.L = std::move(buf.L);
            out.R = std::move(buf.R);
        } catch (const std::exception& ex) {
            std::cerr << "[AudioEngine] Wauvio preset '" << id << "' error: " << ex.what() << "\n";
        }
        return out;
    }

    void synthesizeAll() {
        auto set = [&](SfxId id, SoundClip c) {
            clips_[static_cast<int>(id)] = std::move(c);
        };

        // Biome ambience loops (shortened slightly for quick startup while remaining lush)
        set(SfxId::AmbLimestone,  renderPreset("cave_drips",    5.5, 101, false));
        set(SfxId::AmbMine,       renderPreset("haunted_house", 5.5, 102, false));
        set(SfxId::AmbGeode,      renderPreset("room_tone",     5.0, 103, true,  {{"brightness", 0.75}}));
        set(SfxId::AmbFlooded,    renderPreset("underwater",    5.5, 104, false));
        set(SfxId::AmbGeothermal, renderPreset("fire_crackle",  5.0, 105, true));
        set(SfxId::AmbFungal,     renderPreset("night_forest",  5.5, 111, true));
        set(SfxId::AmbIce,        renderPreset("howling_wind",  5.5, 112, true));
        set(SfxId::AmbAbyss,      renderPreset("deep_rumble",   5.5, 113, true));
        set(SfxId::DroneTension,  renderPreset("dark_drone",    6.0, 106, false, {{"pitch", 30.0}}));
        set(SfxId::Heartbeat,     renderPreset("heartbeat",     3.2, 107, false));

        // Player & world foley
        set(SfxId::StepStone,       renderPreset("footstep_gravel",  0.35, 201, true));
        set(SfxId::StepWood,        renderPreset("footstep_wood",    0.35, 202, true));
        set(SfxId::StepWater,       renderPreset("water_drop",       0.40, 203, true));
        set(SfxId::FlashlightClick, renderPreset("switch_click",     0.20, 204, false));
        set(SfxId::FlareIgnite,     renderPreset("match_strike",     0.90, 205, true));
        set(SfxId::DoorCreak,       renderPreset("door_creak",       1.10, 206, true));
        set(SfxId::SecretCrack,     renderPreset("distant_explosion",1.20, 207, true));
        set(SfxId::NoteRustle,      renderPreset("paper_rustle",     0.45, 208, false));
        set(SfxId::CrystalChime,    renderPreset("glass_clink",      0.55, 209, true));

        // Entity & psychological horror cues
        set(SfxId::StillRumble,    renderPreset("deep_rumble",      2.2, 301, false));
        set(SfxId::BlinkScreech,   renderPreset("string_screech",   0.9, 302, true));
        set(SfxId::TorchScrape,    renderPreset("metal_scrape",     1.3, 303, true));
        set(SfxId::MimicWhisper,   renderPreset("creepy_whisper",   2.2, 304, true));
        set(SfxId::FrostWail,      renderPreset("ghost_wail",       2.0, 305, true));
        set(SfxId::VentHiss,       renderPreset("fire_crackle",     1.4, 306, true));
        set(SfxId::HorrorStinger,  renderPreset("horror_stinger",   1.2, 307, true));
        set(SfxId::SanityMusicBox, renderPreset("creepy_music_box", 3.0, 308, true));
    }

    static void SDLCALL audioCallback(void* userdata, SDL_AudioStream* stream,
                                      int additional_amount, int /*total_amount*/) {
        auto* self = static_cast<AudioEngine*>(userdata);
        if (!self || additional_amount <= 0) return;

        int frames = additional_amount / (2 * static_cast<int>(sizeof(float)));
        if (frames <= 0) return;
        frames = std::min(frames, 2048);

        std::vector<float> out(static_cast<size_t>(frames) * 2, 0.0f);
        self->mixFrames(out.data(), static_cast<size_t>(frames));
        SDL_PutAudioStreamData(stream, out.data(), frames * 2 * static_cast<int>(sizeof(float)));
    }

    void mixFrames(float* outInterleaved, size_t frames) {
        std::lock_guard<std::mutex> lock(mtx_);

        const float smooth = 0.0008f;
        for (size_t i = 0; i < frames; ++i) {
            float l = 0.0f;
            float r = 0.0f;

            // 1. Biome ambience loops
            for (int b = 0; b < BIOME_COUNT; ++b) {
                biomeGain_[b] += (targetBiomeGain_[b] - biomeGain_[b]) * smooth;
                if (biomeGain_[b] > 0.001f) {
                    const auto& c = clips_[b];
                    if (!c.empty()) {
                        size_t idx = biomePos_[b] % c.frames();
                        l += c.L[idx] * biomeGain_[b];
                        r += c.R[idx] * biomeGain_[b];
                        biomePos_[b] = (idx + 1) % c.frames();
                    }
                }
            }

            // 2. Tension drone
            droneGain_ += (targetDroneGain_ - droneGain_) * smooth;
            if (droneGain_ > 0.001f) {
                const auto& c = clips_[static_cast<int>(SfxId::DroneTension)];
                if (!c.empty()) {
                    l += c.L[dronePos_] * droneGain_;
                    r += c.R[dronePos_] * droneGain_;
                    dronePos_ = (dronePos_ + 1) % c.frames();
                }
            }

            // 3. Heartbeat
            heartGain_ += (targetHeartGain_ - heartGain_) * smooth;
            if (heartGain_ > 0.005f) {
                const auto& c = clips_[static_cast<int>(SfxId::Heartbeat)];
                if (!c.empty()) {
                    l += c.L[heartPos_] * heartGain_;
                    r += c.R[heartPos_] * heartGain_;
                    heartPos_ = (heartPos_ + 1) % c.frames();
                }
            }

            // 4. Active spatial/2D one-shots
            for (auto it = voices_.begin(); it != voices_.end(); ) {
                const auto& c = clips_[static_cast<int>(it->id)];
                if (it->pos >= c.frames()) {
                    it = voices_.erase(it);
                    continue;
                }
                float gainL = it->gain * std::clamp(1.0f - it->pan, 0.0f, 1.0f);
                float gainR = it->gain * std::clamp(1.0f + it->pan, 0.0f, 1.0f);
                l += c.L[it->pos] * gainL;
                r += c.R[it->pos] * gainR;
                it->pos++;
                ++it;
            }

            // Soft limiter
            float mv = masterVol_.load();
            outInterleaved[i * 2 + 0] = std::tanh(l * 0.9f * mv);
            outInterleaved[i * 2 + 1] = std::tanh(r * 0.9f * mv);
        }
    }
};

} // namespace litd
