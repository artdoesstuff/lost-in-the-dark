#pragma once
#include "GL.hpp"
#include "../Core/Config.hpp"
#include "../Core/Types.hpp"
#include <iostream>
#include <algorithm>

namespace litd {

// Manages the 3D World FBO (960x540 + depth), applies GLSL sanity/temperature/underwater
// post-processing ONLY to the 3D scene, then composites the crisp HUD overlay cleanly on top.
class SanityShader {
public:
    static constexpr int FBO_W = 960;
    static constexpr int FBO_H = 540;

    bool init(const GL& gl) {
        gl_ = &gl;

        const char* quadVS = R"GLSL(
            #version 330 core
            out vec2 vUV;
            void main() {
                vec2 pos = vec2((gl_VertexID == 1) ? 3.0 : -1.0,
                                (gl_VertexID == 2) ? 3.0 : -1.0);
                vUV = (pos + 1.0) * 0.5;
                gl_Position = vec4(pos, 0.0, 1.0);
            }
        )GLSL";

        const char* postFS = R"GLSL(
            #version 330 core
            in vec2 vUV;
            out vec4 FragColor;

            uniform sampler2D uFrame;
            uniform float uTime;
            uniform float uSanityLoss;
            uniform float uCold;
            uniform float uHeat;
            uniform float uUnderwater;
            uniform float uDamage;
            uniform float uFracture;

            float hash(vec2 p) {
                return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453123);
            }

            void main() {
                vec2 uv = vUV;
                vec2 centered = uv - 0.5;
                float dist = length(centered);

                // 1. Sanity breathing & tunnel warp
                if (uSanityLoss > 0.01) {
                    float breathe = sin(uTime * 2.1 + dist * 6.0) * 0.016 * uSanityLoss;
                    uv += centered * breathe;
                    float band = step(0.965 - 0.05 * uSanityLoss,
                                      hash(vec2(floor(uv.y * 45.0), floor(uTime * 9.0))));
                    uv.x += band * (hash(vec2(uTime, uv.y)) - 0.5) * 0.035 * uSanityLoss;
                }

                // 2. Hypothermia shiver
                if (uCold > 0.05) {
                    uv.x += sin(uTime * 40.0) * 0.0022 * uCold;
                    uv.y += cos(uTime * 35.0) * 0.0016 * uCold;
                }

                // 3. Hyperthermia heat-haze shimmer
                if (uHeat > 0.05) {
                    uv.x += sin(uv.y * 36.0 - uTime * 7.0) * 0.0055 * uHeat;
                }

                // 4. Flooded refraction ripple (smoothly blended by uUnderwater)
                if (uUnderwater > 0.02) {
                    uv.x += sin(uv.y * 22.0 + uTime * 3.0) * 0.0028 * uUnderwater;
                }

                // 5. Chromatic aberration (world only — HUD stays razor-sharp!)
                float ca = (0.001 + 0.009 * uSanityLoss + 0.014 * uFracture) * (0.35 + dist);
                float r = texture(uFrame, clamp(uv + vec2(ca, 0.0), 0.001, 0.999)).r;
                float g = texture(uFrame, clamp(uv, 0.001, 0.999)).g;
                float b = texture(uFrame, clamp(uv - vec2(ca, 0.0), 0.001, 0.999)).b;
                vec3 col = vec3(r, g, b);

                // 6. Low-sanity desaturation & subtle grain
                float luma = dot(col, vec3(0.299, 0.587, 0.114));
                col = mix(col, vec3(luma), uSanityLoss * 0.38);
                float grain = (hash(uv * vec2(960.0, 540.0) + fract(uTime)) - 0.5);
                col += grain * (0.025 + 0.085 * uSanityLoss);

                // 7. Hypothermia icy frost vignette
                if (uCold > 0.01) {
                    float frost = smoothstep(0.32, 0.76, dist + grain * 0.07);
                    col = mix(col, vec3(0.48, 0.76, 0.95), frost * uCold * 0.60);
                }

                // 8. Hyperthermia heat vignette
                if (uHeat > 0.01) {
                    float heatEdge = smoothstep(0.34, 0.78, dist);
                    col = mix(col, vec3(0.86, 0.28, 0.08), heatEdge * uHeat * 0.42);
                }

                // 9. Flooded cool tint
                if (uUnderwater > 0.01) {
                    col = mix(col, col * vec3(0.76, 0.96, 1.14), uUnderwater * 0.32);
                }

                // 10. Crimson reality fracture & damage vignette
                if (uFracture > 0.01) {
                    col = mix(col, vec3(luma * 1.45, luma * 0.12, luma * 0.15), uFracture * 0.70);
                }
                float vig = smoothstep(0.44, 0.94, dist);
                col *= (1.0 - vig * (0.34 + 0.30 * uSanityLoss));
                col = mix(col, vec3(0.78, 0.05, 0.06), vig * uDamage * 0.85);

                FragColor = vec4(clamp(col, 0.0, 1.0), 1.0);
            }
        )GLSL";

        // Crisp HUD overlay shader (flips Y for top-down CPU RGBA buffer)
        const char* hudFS = R"GLSL(
            #version 330 core
            in vec2 vUV;
            out vec4 FragColor;
            uniform sampler2D uHud;
            void main() {
                FragColor = texture(uHud, vec2(vUV.x, 1.0 - vUV.y));
            }
        )GLSL";

        postProg_ = gl.compileProgram(quadVS, postFS, "PostShader");
        hudProg_  = gl.compileProgram(quadVS, hudFS,  "HudShader");
        if (!postProg_ || !hudProg_) return false;

        gl.GenVertexArrays(1, &vao_);

        // Create World FBO (color texture + depth renderbuffer)
        gl.GenFramebuffers(1, &fbo_);
        gl.BindFramebuffer(GL_FRAMEBUFFER, fbo_);

        glGenTextures(1, &fboColor_);
        glBindTexture(GL_TEXTURE_2D, fboColor_);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, FBO_W, FBO_H, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, fboColor_, 0);

        gl.GenRenderbuffers(1, &fboDepth_);
        gl.BindRenderbuffer(GL_RENDERBUFFER, fboDepth_);
        gl.RenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, FBO_W, FBO_H);
        gl.FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, fboDepth_);

        if (gl.CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
            std::cerr << "[SanityShader] World FBO incomplete!\n";
            return false;
        }
        gl.BindFramebuffer(GL_FRAMEBUFFER, 0);

        // HUD texture (uploaded each frame)
        glGenTextures(1, &hudTex_);
        glBindTexture(GL_TEXTURE_2D, hudTex_);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, cfg::RENDER_W, cfg::RENDER_H, 0,
                     GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);

        uTime_       = gl.GetUniformLocation(postProg_, "uTime");
        uSanityLoss_ = gl.GetUniformLocation(postProg_, "uSanityLoss");
        uCold_       = gl.GetUniformLocation(postProg_, "uCold");
        uHeat_       = gl.GetUniformLocation(postProg_, "uHeat");
        uUnderwater_ = gl.GetUniformLocation(postProg_, "uUnderwater");
        uDamage_     = gl.GetUniformLocation(postProg_, "uDamage");
        uFracture_   = gl.GetUniformLocation(postProg_, "uFracture");

        return true;
    }

    void bindWorldFBO() const {
        gl_->BindFramebuffer(GL_FRAMEBUFFER, fbo_);
    }

    void present(int winW, int winH,
                 float elapsed,
                 const PlayerState& p,
                 const uint8_t* hudPixels) const {
        gl_->BindFramebuffer(GL_FRAMEBUFFER, 0);
        glViewport(0, 0, winW, winH);
        glDisable(GL_DEPTH_TEST);

        // Pass 1: Post-processed 3D world
        gl_->ActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, fboColor_);

        float sanityLoss = 1.0f - std::clamp(p.sanity / 100.0f, 0.0f, 1.0f);
        float cold = std::clamp((cfg::TEMP_COLD_WARN - p.bodyTemp) / 2.2f, 0.0f, 1.0f);
        float heat = std::clamp((p.bodyTemp - cfg::TEMP_HOT_WARN) / 2.2f, 0.0f, 1.0f);

        gl_->UseProgram(postProg_);
        gl_->Uniform1f(uTime_,       elapsed);
        gl_->Uniform1f(uSanityLoss_, sanityLoss);
        gl_->Uniform1f(uCold_,       cold);
        gl_->Uniform1f(uHeat_,       heat);
        gl_->Uniform1f(uUnderwater_, p.waterDepth);
        gl_->Uniform1f(uDamage_,     p.damageFlash);
        gl_->Uniform1f(uFracture_,   p.fractureFlash);

        gl_->BindVertexArray(vao_);
        glDrawArrays(GL_TRIANGLES, 0, 3);

        // Pass 2: Crisp alpha-blended HUD overlay (unaffected by chromatic aberration!)
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        gl_->ActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, hudTex_);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, cfg::RENDER_W, cfg::RENDER_H,
                        GL_RGBA, GL_UNSIGNED_BYTE, hudPixels);
        gl_->UseProgram(hudProg_);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        glDisable(GL_BLEND);
    }

    void shutdown() {
        if (!gl_) return;
        if (fboColor_) glDeleteTextures(1, &fboColor_);
        if (hudTex_)   glDeleteTextures(1, &hudTex_);
        if (fboDepth_) gl_->DeleteRenderbuffers(1, &fboDepth_);
        if (fbo_)      gl_->DeleteFramebuffers(1, &fbo_);
        if (vao_)      gl_->DeleteVertexArrays(1, &vao_);
        if (postProg_) gl_->DeleteProgram(postProg_);
        if (hudProg_)  gl_->DeleteProgram(hudProg_);
    }

private:
    const GL* gl_ = nullptr;
    GLuint postProg_ = 0, hudProg_ = 0, vao_ = 0;
    GLuint fbo_ = 0, fboColor_ = 0, fboDepth_ = 0, hudTex_ = 0;
    GLint  uTime_ = -1, uSanityLoss_ = -1, uCold_ = -1, uHeat_ = -1;
    GLint  uUnderwater_ = -1, uDamage_ = -1, uFracture_ = -1;
};

} // namespace litd
