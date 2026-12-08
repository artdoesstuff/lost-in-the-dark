#pragma once
#include "GL.hpp"
#include "../Core/Config.hpp"
#include "../Core/Types.hpp"
#include "../World/CaveGenerator.hpp"
#include "../World/ProceduralTextures.hpp"

#include <vector>
#include <array>
#include <cmath>
#include <cstddef>
#include <algorithm>

namespace litd {

struct CaveVertex {
    float px, py, pz;          // world position
    float nx, ny, nz;          // world normal
    float b0, b1, b2, b3;      // Limestone, MineShaft, Geode, Flooded
    float b4, b5, b6, b7;      // Geothermal, FungalGrotto, IceCavern, AbyssalChasm
    float matType;             // 0=rock, 1=timber, 2=crystal, 3=door, 4=cracked, 5=exit, 6=chalk, 7=mushroom, 8=ice spire
};

struct SpriteVertex {
    float px, py, pz;
    float u, v;
};

class CaveMeshRenderer {
public:
    bool init(const GL& gl, const ProceduralAssets& assets) {
        gl_ = &gl;

        const char* caveVS = R"GLSL(
            #version 330 core
            layout(location=0) in vec3 aPos;
            layout(location=1) in vec3 aNormal;
            layout(location=2) in vec4 aBiomeA;
            layout(location=3) in vec4 aBiomeB;
            layout(location=4) in float aMatType;

            uniform mat4 uViewProj;

            out vec3  vWorldPos;
            out vec3  vNormal;
            out vec4  vBiomeA;
            out vec4  vBiomeB;
            out float vMatType;

            void main() {
                vWorldPos = aPos;
                vNormal   = aNormal;
                vBiomeA   = aBiomeA;
                vBiomeB   = aBiomeB;
                vMatType  = aMatType;
                gl_Position = uViewProj * vec4(aPos, 1.0);
            }
        )GLSL";

        const char* caveFS = R"GLSL(
            #version 330 core
            in vec3  vWorldPos;
            in vec3  vNormal;
            in vec4  vBiomeA;   // x:Limestone, y:Mine, z:Geode, w:Flooded
            in vec4  vBiomeB;   // x:Geothermal, y:FungalGrotto, z:IceCavern, w:AbyssalChasm
            in float vMatType;

            uniform float uTime;
            uniform vec3  uCamPos;
            uniform vec3  uCamDir;
            uniform float uFlashPower;
            uniform vec3  uFogColor;
            uniform int   uNumLights;
            uniform vec3  uLightPos[8];
            uniform vec3  uLightCol[8];

            out vec4 FragColor;

            float hash3(vec3 p) {
                p = fract(p * 0.3183099 + vec3(0.1, 0.2, 0.3));
                p *= 17.0;
                return fract(p.x * p.y * p.z * (p.x + p.y + p.z));
            }
            float noise3(vec3 p) {
                vec3 i = floor(p);
                vec3 f = fract(p);
                f = f * f * (3.0 - 2.0 * f);
                return mix(
                    mix(mix(hash3(i + vec3(0,0,0)), hash3(i + vec3(1,0,0)), f.x),
                        mix(hash3(i + vec3(0,1,0)), hash3(i + vec3(1,1,0)), f.x), f.y),
                    mix(mix(hash3(i + vec3(0,0,1)), hash3(i + vec3(1,0,1)), f.x),
                        mix(hash3(i + vec3(0,1,1)), hash3(i + vec3(1,1,1)), f.x), f.y),
                    f.z
                );
            }
            float fbm3(vec3 p) {
                return 0.55 * noise3(p) + 0.30 * noise3(p * 2.13) + 0.15 * noise3(p * 4.37);
            }

            void main() {
                vec3 N = normalize(vNormal);
                vec3 p = vWorldPos;

                float n0 = fbm3(p * 3.1);
                float nx = fbm3((p + vec3(0.06, 0.0, 0.0)) * 3.1) - n0;
                float ny = fbm3((p + vec3(0.0, 0.06, 0.0)) * 3.1) - n0;
                float nz = fbm3((p + vec3(0.0, 0.0, 0.06)) * 3.1) - n0;
                vec3 bumpN = normalize(N - vec3(nx, ny, nz) * 1.65);

                float strata = sin(p.y * 5.2 + n0 * 4.5) * 0.14;
                vec3 cLimestone = vec3(0.32, 0.33, 0.36) * (0.68 + n0 * 0.58 + strata);
                vec3 cMine      = vec3(0.34, 0.28, 0.23) * (0.65 + n0 * 0.55);

                float facet = abs(sin(p.x * 5.2 + p.y * 3.7 + n0 * 3.0))
                            * abs(cos(p.z * 5.1 - p.y * 4.3));
                vec3 cGeode = mix(vec3(0.18, 0.14, 0.28),
                                  vec3(0.62, 0.30, 0.88),
                                  smoothstep(0.38, 0.72, facet)) * (0.75 + n0 * 0.45);

                float wet = smoothstep(-0.40, -1.05, p.y);
                float moss = smoothstep(0.52, 0.75, n0) * (1.0 - wet * 0.5);
                vec3 cFlooded = mix(vec3(0.19, 0.29, 0.34), vec3(0.14, 0.34, 0.22), moss)
                              * (0.62 + n0 * 0.50) * (1.0 - wet * 0.35);

                float crack = abs(n0 - 0.50);
                float lavaGlow = smoothstep(0.055, 0.0, crack) * (0.75 + 0.25 * sin(uTime * 2.6 + p.x + p.z));
                vec3 cGeo = vec3(0.18, 0.14, 0.14) * (0.65 + n0 * 0.50);

                // Fungal Grotto: dark slate + bioluminescent cyan-teal mycelium veins
                float sporeVein = smoothstep(0.62, 0.78, n0);
                vec3 cFungal = mix(vec3(0.14, 0.18, 0.19), vec3(0.12, 0.56, 0.48), sporeVein) * (0.70 + n0 * 0.45);

                // Ice Cavern: high-elevation glacial blue-white frost & specular ice
                vec3 cIce = mix(vec3(0.45, 0.68, 0.88), vec3(0.82, 0.92, 0.99), smoothstep(0.35, 0.75, n0));

                // Abyssal Chasm: deep obsidian-slate void rock
                vec3 cAbyss = vec3(0.11, 0.10, 0.14) * (0.55 + n0 * 0.55 + strata * 0.5);

                vec3 albedo = cLimestone * vBiomeA.x
                            + cMine      * vBiomeA.y
                            + cGeode     * vBiomeA.z
                            + cFlooded   * vBiomeA.w
                            + cGeo       * vBiomeB.x
                            + cFungal    * vBiomeB.y
                            + cIce       * vBiomeB.z
                            + cAbyss     * vBiomeB.w;

                vec3 emissive = vec3(1.15, 0.34, 0.06) * lavaGlow * vBiomeB.x
                              + vec3(0.28, 0.12, 0.48) * smoothstep(0.55, 0.82, facet) * vBiomeA.z * 0.45
                              + vec3(0.06, 0.38, 0.32) * sporeVein * vBiomeB.y * (0.7 + 0.3 * sin(uTime * 1.8 + p.x));

                float specStrength = 0.12
                                   + vBiomeA.z * 0.65
                                   + vBiomeA.w * 0.55 * (0.4 + 0.6 * wet)
                                   + vBiomeB.z * 0.88;

                int mt = int(vMatType + 0.5);
                if (mt == 1) { // Timber
                    float grain = fbm3(vec3(p.x * 2.5, p.y * 9.0, p.z * 2.5));
                    albedo = vec3(0.36, 0.23, 0.14) * (0.62 + grain * 0.55);
                    emissive = vec3(0.0);
                    specStrength = 0.08;
                } else if (mt == 2) { // Geode crystal
                    albedo = vec3(0.65, 0.36, 0.95) * (0.75 + 0.25 * n0);
                    emissive = vec3(0.32, 0.14, 0.55) * (0.7 + 0.3 * sin(uTime * 2.2 + p.x * 2.0));
                    specStrength = 0.9;
                } else if (mt == 3) { // Mine door
                    float plank = sin(p.x * 18.0 + p.z * 18.0) * 0.08;
                    albedo = vec3(0.38, 0.22, 0.14) * (0.7 + n0 * 0.4 + plank);
                    emissive = vec3(0.04, 0.02, 0.01);
                } else if (mt == 4) { // Cracked secret wall
                    float fracLine = smoothstep(0.09, 0.0, abs(sin(p.y * 3.0 + p.x * 2.0 + p.z * 2.0)));
                    albedo *= (1.0 - fracLine * 0.72);
                    emissive += vec3(0.04, 0.05, 0.07) * (1.0 - fracLine);
                } else if (mt == 5) { // Exit Lift
                    float rung = smoothstep(0.85, 0.95, abs(sin(p.y * 8.0)));
                    albedo = mix(vec3(0.14, 0.17, 0.20), vec3(0.55, 0.60, 0.64), rung);
                    emissive = vec3(0.12, 0.58, 0.34) * (0.75 + 0.25 * sin(uTime * 3.5));
                } else if (mt == 6) { // Chalk mark
                    albedo = vec3(0.92, 0.94, 0.88);
                    emissive = vec3(0.12, 0.13, 0.11);
                } else if (mt == 7) { // Bioluminescent mushroom cap
                    albedo = vec3(0.16, 0.88, 0.72);
                    emissive = vec3(0.10, 0.62, 0.52) * (0.75 + 0.25 * sin(uTime * 2.4 + p.x + p.z));
                } else if (mt == 8) { // Glacial ice spire
                    albedo = vec3(0.66, 0.88, 1.00);
                    emissive = vec3(0.08, 0.18, 0.28);
                    specStrength = 0.95;
                }

                vec3 viewDir = normalize(uCamPos - p);
                float distToCam = length(uCamPos - p);
                vec3 lit = albedo * vec3(0.055, 0.060, 0.072);

                if (uFlashPower > 0.01) {
                    vec3 toFrag = normalize(p - uCamPos);
                    float spotCos = dot(toFrag, normalize(uCamDir));
                    float innerCone = smoothstep(0.76, 0.96, spotCos);
                    float softSpill = smoothstep(0.45, 0.88, spotCos) * 0.28;
                    float atten = 1.0 / (1.0 + 0.10 * distToCam + 0.032 * distToCam * distToCam);
                    float ndl = max(dot(bumpN, -toFrag), 0.12);
                    vec3 halfV = normalize(-toFrag + viewDir);
                    float spec = pow(max(dot(bumpN, halfV), 0.0), 28.0) * specStrength;
                    vec3 beamCol = vec3(1.05, 0.98, 0.86) * uFlashPower * (innerCone + softSpill) * atten;
                    lit += (albedo * ndl + vec3(spec)) * beamCol * 1.85;
                }

                for (int i = 0; i < uNumLights; ++i) {
                    vec3 L = uLightPos[i] - p;
                    float ld = length(L);
                    if (ld > 10.0) continue;
                    vec3 ldir = L / max(ld, 0.001);
                    float att = 1.0 / (1.0 + 0.25 * ld + 0.18 * ld * ld);
                    float ndl = max(dot(bumpN, ldir), 0.15);
                    vec3 halfV = normalize(ldir + viewDir);
                    float spec = pow(max(dot(bumpN, halfV), 0.0), 22.0) * specStrength;
                    lit += (albedo * ndl + vec3(spec * 0.7)) * uLightCol[i] * att;
                }

                lit += emissive;

                float fogFactor = 1.0 - exp(-0.0110 * distToCam * distToCam);
                vec3 finalCol = mix(lit, uFogColor, clamp(fogFactor, 0.0, 1.0));
                FragColor = vec4(finalCol, 1.0);
            }
        )GLSL";

        const char* waterVS = R"GLSL(
            #version 330 core
            layout(location=0) in vec3 aPos;
            uniform mat4  uViewProj;
            uniform float uTime;
            out vec3 vWorldPos;
            void main() {
                vec3 p = aPos;
                p.y += sin(p.x * 2.4 + uTime * 2.5) * 0.025 + cos(p.z * 2.7 - uTime * 2.1) * 0.025;
                vWorldPos = p;
                gl_Position = uViewProj * vec4(p, 1.0);
            }
        )GLSL";

        const char* waterFS = R"GLSL(
            #version 330 core
            in vec3 vWorldPos;
            uniform float uTime;
            uniform vec3  uCamPos;
            uniform vec3  uCamDir;
            uniform float uFlashPower;
            uniform vec3  uFogColor;
            out vec4 FragColor;

            void main() {
                vec3 p = vWorldPos;
                float dist = length(uCamPos - p);
                vec3 viewDir = normalize(uCamPos - p);
                vec3 n = normalize(vec3(
                    sin(p.x * 5.0 + uTime * 3.1) * 0.18,
                    1.0,
                    cos(p.z * 5.3 - uTime * 2.7) * 0.18
                ));

                vec3 baseCol = vec3(0.05, 0.16, 0.22);
                float fresnel = pow(1.0 - max(dot(n, viewDir), 0.0), 3.0);

                vec3 lit = baseCol;
                if (uFlashPower > 0.01) {
                    vec3 toFrag = normalize(p - uCamPos);
                    float spot = smoothstep(0.65, 0.96, dot(toFrag, normalize(uCamDir)));
                    float atten = 1.0 / (1.0 + 0.12 * dist + 0.03 * dist * dist);
                    vec3 halfV = normalize(-toFrag + viewDir);
                    float spec = pow(max(dot(n, halfV), 0.0), 48.0);
                    lit += (vec3(0.15, 0.38, 0.48) + vec3(spec * 1.4)) * spot * atten * uFlashPower;
                }
                lit += vec3(0.06, 0.15, 0.22) * fresnel;

                float fog = 1.0 - exp(-0.012 * dist * dist);
                vec3 col = mix(lit, uFogColor, clamp(fog, 0.0, 1.0));
                FragColor = vec4(col, 0.68);
            }
        )GLSL";

        const char* spriteVS = R"GLSL(
            #version 330 core
            layout(location=0) in vec3 aPos;
            layout(location=1) in vec2 aUV;
            uniform mat4 uViewProj;
            out vec2 vUV;
            out vec3 vWorldPos;
            void main() {
                vUV = aUV;
                vWorldPos = aPos;
                gl_Position = uViewProj * vec4(aPos, 1.0);
            }
        )GLSL";

        const char* spriteFS = R"GLSL(
            #version 330 core
            in vec2 vUV;
            in vec3 vWorldPos;
            uniform sampler2D uTex;
            uniform vec3  uCamPos;
            uniform vec3  uCamDir;
            uniform float uTime;
            uniform float uFlashPower;
            uniform float uSelfLit;
            uniform float uTwitch;
            uniform vec3  uFogColor;
            out vec4 FragColor;

            void main() {
                vec2 uv = vUV;
                if (uTwitch > 0.01) {
                    float band = step(0.65, fract(sin(floor(uv.y * 24.0) * 91.7 + floor(uTime * 18.0)) * 43758.5));
                    uv.x += band * (sin(uTime * 55.0) * 0.09 * uTwitch);
                }
                vec4 tex = texture(uTex, clamp(uv, 0.0, 1.0));
                if (tex.a < 0.22) discard;

                float dist = length(uCamPos - vWorldPos);
                vec3 toFrag = normalize(vWorldPos - uCamPos);
                float spot = smoothstep(0.62, 0.95, dot(toFrag, normalize(uCamDir)));
                float atten = 1.0 / (1.0 + 0.12 * dist + 0.035 * dist * dist);
                float light = max(0.14, uSelfLit * 0.95 + uFlashPower * spot * atten * 1.65);

                vec3 col = tex.rgb * light;
                float fog = 1.0 - exp(-0.0110 * dist * dist);
                col = mix(col, uFogColor, clamp(fog, 0.0, 1.0));
                FragColor = vec4(col, tex.a);
            }
        )GLSL";

        caveProg_   = gl.compileProgram(caveVS, caveFS, "CaveShader");
        waterProg_  = gl.compileProgram(waterVS, waterFS, "WaterShader");
        spriteProg_ = gl.compileProgram(spriteVS, spriteFS, "SpriteShader");
        if (!caveProg_ || !waterProg_ || !spriteProg_) return false;

        gl.GenVertexArrays(1, &caveVAO_);
        gl.GenBuffers(1, &caveVBO_);
        gl.GenVertexArrays(1, &waterVAO_);
        gl.GenBuffers(1, &waterVBO_);

        gl.GenVertexArrays(1, &spriteVAO_);
        gl.GenBuffers(1, &spriteVBO_);
        gl.BindVertexArray(spriteVAO_);
        gl.BindBuffer(GL_ARRAY_BUFFER, spriteVBO_);
        gl.BufferData(GL_ARRAY_BUFFER, sizeof(SpriteVertex) * 6, nullptr, GL_DYNAMIC_DRAW);
        gl.EnableVertexAttribArray(0);
        gl.VertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(SpriteVertex), reinterpret_cast<void*>(0));
        gl.EnableVertexAttribArray(1);
        gl.VertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(SpriteVertex), reinterpret_cast<void*>(3 * sizeof(float)));

        for (int i = 0; i < 7; ++i) entityGLTex_[i] = uploadTexture(assets.entityTex[i]);
        for (int i = 0; i < 6; ++i) itemGLTex_[i]   = uploadTexture(assets.itemTex[i]);
        flareGLTex_ = uploadTexture(assets.flareLitTex);

        return true;
    }

    void buildMesh(const WorldMap& map) {
        std::vector<CaveVertex> verts;
        verts.reserve(650000);
        std::vector<float> waterPos;
        waterPos.reserve(32000);

        auto pushTri = [&](const CaveVertex& a, const CaveVertex& b, const CaveVertex& c) {
            Vec3 p0{a.px, a.py, a.pz}, p1{b.px, b.py, b.pz}, p2{c.px, c.py, c.pz};
            Vec3 n = cross(p1 - p0, p2 - p0).normalized();
            CaveVertex va = a, vb = b, vc = c;
            va.nx = vb.nx = vc.nx = n.x;
            va.ny = vb.ny = vc.ny = n.y;
            va.nz = vb.nz = vc.nz = n.z;
            verts.push_back(va);
            verts.push_back(vb);
            verts.push_back(vc);
        };

        auto makeVert = [&](float x, float y, float z, float matType) -> CaveVertex {
            BiomeWeights bw = map.sampleBiomeWeights(x, z);
            return {x, y, z, 0, 1, 0,
                    bw.w[0], bw.w[1], bw.w[2], bw.w[3],
                    bw.w[4], bw.w[5], bw.w[6], bw.w[7],
                    matType};
        };

        auto rockOffset = [&](float x, float y, float z, float organicAmt) -> Vec3 {
            if (organicAmt <= 0.01f) return {0, 0, 0};
            float ox = (std::sin(y * 2.1f + z * 1.9f) * 0.14f + std::cos(y * 4.3f - z * 3.1f) * 0.06f) * organicAmt;
            float oz = (std::cos(y * 2.3f + x * 1.7f) * 0.14f + std::sin(y * 4.1f + x * 3.3f) * 0.06f) * organicAmt;
            float oy = (std::sin(x * 2.6f + z * 2.2f) * 0.05f) * organicAmt;
            return {ox, oy, oz};
        };

        auto addBox = [&](float x0, float y0, float z0, float x1, float y1, float z1, float matType) {
            CaveVertex v000 = makeVert(x0, y0, z0, matType);
            CaveVertex v100 = makeVert(x1, y0, z0, matType);
            CaveVertex v110 = makeVert(x1, y1, z0, matType);
            CaveVertex v010 = makeVert(x0, y1, z0, matType);
            CaveVertex v001 = makeVert(x0, y0, z1, matType);
            CaveVertex v101 = makeVert(x1, y0, z1, matType);
            CaveVertex v111 = makeVert(x1, y1, z1, matType);
            CaveVertex v011 = makeVert(x0, y1, z1, matType);
            pushTri(v001, v101, v111); pushTri(v001, v111, v011);
            pushTri(v100, v000, v010); pushTri(v100, v010, v110);
            pushTri(v000, v001, v011); pushTri(v000, v011, v010);
            pushTri(v101, v100, v110); pushTri(v101, v110, v111);
            pushTri(v011, v111, v110); pushTri(v011, v110, v010);
            pushTri(v000, v100, v101); pushTri(v000, v101, v001);
        };

        auto addSpire = [&](float cx, float baseY, float cz, float radius, float tipY, float matType) {
            CaveVertex tip = makeVert(cx, tipY, cz, matType);
            constexpr int SIDES = 5;
            CaveVertex ring[SIDES];
            for (int i = 0; i < SIDES; ++i) {
                float a = (static_cast<float>(i) / SIDES) * 6.2831853f;
                ring[i] = makeVert(cx + std::cos(a) * radius, baseY, cz + std::sin(a) * radius, matType);
            }
            bool pointingDown = (tipY < baseY);
            for (int i = 0; i < SIDES; ++i) {
                int j = (i + 1) % SIDES;
                if (pointingDown) pushTri(ring[i], ring[j], tip);
                else              pushTri(ring[j], ring[i], tip);
            }
        };

        for (int z = 1; z < WorldMap::H - 1; ++z) {
            for (int x = 1; x < WorldMap::W - 1; ++x) {
                if (isSolidTile(map.tileAt(x, z))) continue;

                constexpr int FSUB = 2;
                for (int sz = 0; sz < FSUB; ++sz) {
                    for (int sx = 0; sx < FSUB; ++sx) {
                        float x0 = x + static_cast<float>(sx) / FSUB;
                        float x1 = x + static_cast<float>(sx + 1) / FSUB;
                        float z0 = z + static_cast<float>(sz) / FSUB;
                        float z1 = z + static_cast<float>(sz + 1) / FSUB;

                        CaveVertex a = makeVert(x0, map.sampleFloorY(x0, z0), z0, 0.0f);
                        CaveVertex b = makeVert(x1, map.sampleFloorY(x1, z0), z0, 0.0f);
                        CaveVertex c = makeVert(x1, map.sampleFloorY(x1, z1), z1, 0.0f);
                        CaveVertex d = makeVert(x0, map.sampleFloorY(x0, z1), z1, 0.0f);
                        pushTri(a, d, c);
                        pushTri(a, c, b);

                        auto ceilAt = [&](float px, float pz) {
                            float cy = map.sampleCeilY(px, pz);
                            BiomeWeights bw = map.sampleBiomeWeights(px, pz);
                            float organic = 1.0f - bw.w[static_cast<int>(Biome::MineShaft)];
                            float vault = std::sin(px * 1.9f) * std::cos(pz * 1.9f) * 0.16f * organic;
                            return cy + vault;
                        };
                        CaveVertex ca = makeVert(x0, ceilAt(x0, z0), z0, 0.0f);
                        CaveVertex cb = makeVert(x1, ceilAt(x1, z0), z0, 0.0f);
                        CaveVertex cc = makeVert(x1, ceilAt(x1, z1), z1, 0.0f);
                        CaveVertex cd = makeVert(x0, ceilAt(x0, z1), z1, 0.0f);
                        pushTri(ca, cb, cc);
                        pushTri(ca, cc, cd);
                    }
                }

                // Natural water table: appears anywhere floor dips below WATER_LEVEL so edges always meet rock slopes
                float fMin = std::min({
                    map.sampleFloorY(static_cast<float>(x), static_cast<float>(z)),
                    map.sampleFloorY(x + 1.0f, static_cast<float>(z)),
                    map.sampleFloorY(static_cast<float>(x), z + 1.0f),
                    map.sampleFloorY(x + 1.0f, z + 1.0f)
                });
                BiomeWeights bw = map.sampleBiomeWeights(x + 0.5f, z + 0.5f);
                if (fMin < WorldMap::WATER_LEVEL + 0.05f) {
                    float wy = WorldMap::WATER_LEVEL;
                    float x0 = static_cast<float>(x), x1 = x + 1.0f;
                    float z0 = static_cast<float>(z), z1 = z + 1.0f;
                    auto pushW = [&](float px, float py, float pz) {
                        waterPos.push_back(px); waterPos.push_back(py); waterPos.push_back(pz);
                    };
                    pushW(x0, wy, z0); pushW(x0, wy, z1); pushW(x1, wy, z1);
                    pushW(x0, wy, z0); pushW(x1, wy, z1); pushW(x1, wy, z0);
                }

                uint32_t h = static_cast<uint32_t>(x * 73856093u ^ z * 19349663u);
                float cy = map.sampleCeilY(x + 0.5f, z + 0.5f);

                if ((h % 5 == 0) && bw.w[static_cast<int>(Biome::MineShaft)] < 0.45f) {
                    float len = 0.35f + static_cast<float>((h >> 4) % 10) * 0.055f;
                    float ox = ((h >> 8) % 5 - 2) * 0.14f;
                    float oz = ((h >> 12) % 5 - 2) * 0.14f;
                    float mat = (bw.w[static_cast<int>(Biome::IceCavern)] > 0.45f) ? 8.0f : 0.0f;
                    addSpire(x + 0.5f + ox, cy + 0.05f, z + 0.5f + oz, 0.14f, cy - len, mat);
                }
                if (bw.w[static_cast<int>(Biome::Geode)] > 0.42f && (h % 3 == 0)) {
                    float ox = ((h >> 6) % 5 - 2) * 0.15f;
                    float oz = ((h >> 10) % 5 - 2) * 0.15f;
                    addSpire(x + 0.5f + ox, cy + 0.05f, z + 0.5f + oz, 0.13f, cy - 0.65f, 2.0f);
                }
                // Bioluminescent mushroom clusters in FungalGrotto
                if (bw.w[static_cast<int>(Biome::FungalGrotto)] > 0.45f && (h % 4 == 0)) {
                    float ox = ((h >> 7) % 5 - 2) * 0.14f;
                    float oz = ((h >> 11) % 5 - 2) * 0.14f;
                    float mx = x + 0.5f + ox, mz = z + 0.5f + oz;
                    float mf = map.sampleFloorY(mx, mz);
                    addBox(mx - 0.04f, mf, mz - 0.04f, mx + 0.04f, mf + 0.28f, mz + 0.04f, 1.0f);
                    addSpire(mx, mf + 0.26f, mz, 0.18f, mf + 0.42f, 7.0f);
                }
                if (bw.w[static_cast<int>(Biome::MineShaft)] > 0.55f && ((x + z) % 3 == 0)) {
                    bool wallN = isSolidTile(map.tileAt(x, z - 1));
                    bool wallS = isSolidTile(map.tileAt(x, z + 1));
                    bool wallW = isSolidTile(map.tileAt(x - 1, z));
                    bool wallE = isSolidTile(map.tileAt(x + 1, z));
                    if (wallN || wallS)
                        addBox(x + 0.42f, cy - 0.22f, static_cast<float>(z), x + 0.58f, cy + 0.02f, z + 1.0f, 1.0f);
                    else if (wallW || wallE)
                        addBox(static_cast<float>(x), cy - 0.22f, z + 0.42f, x + 1.0f, cy + 0.02f, z + 0.58f, 1.0f);
                }

                const int dirs[4][2] = {{0, -1}, {0, 1}, {-1, 0}, {1, 0}};
                for (int d = 0; d < 4; ++d) {
                    int nx = x + dirs[d][0];
                    int nz = z + dirs[d][1];
                    TileType wt = map.tileAt(nx, nz);
                    if (!isSolidTile(wt)) continue;

                    float matType = 0.0f;
                    float organicAmt = 1.0f;
                    if (wt == TileType::MineDoor)        { matType = 3.0f; organicAmt = 0.0f; }
                    else if (wt == TileType::CrackedWall){ matType = 4.0f; organicAmt = 0.55f; }
                    else if (wt == TileType::ExitLadder) { matType = 5.0f; organicAmt = 0.0f; }
                    else if (wt == TileType::MineTimber) { organicAmt = 0.28f; }

                    float ax, az, bx, bz;
                    if (d == 0)      { ax = x;     az = z;     bx = x + 1; bz = z;     }
                    else if (d == 1) { ax = x + 1; az = z + 1; bx = x;     bz = z + 1; }
                    else if (d == 2) { ax = x;     az = z + 1; bx = x;     bz = z;     }
                    else             { ax = x + 1; az = z;     bx = x + 1; bz = z + 1; }

                    constexpr int SUBU = 3;
                    constexpr int SUBV = 3;
                    for (int iv = 0; iv < SUBV; ++iv) {
                        for (int iu = 0; iu < SUBU; ++iu) {
                            auto evalWall = [&](int uIdx, int vIdx) -> CaveVertex {
                                float u = static_cast<float>(uIdx) / SUBU;
                                float v = static_cast<float>(vIdx) / SUBV;
                                float px = ax + (bx - ax) * u;
                                float pz = az + (bz - az) * u;
                                float yBot = map.sampleFloorY(px, pz) - 0.15f;
                                float yTop = map.sampleCeilY(px, pz)  + 0.15f;
                                float py = yBot + (yTop - yBot) * v;
                                float arch = std::sin(v * 3.14159265f);
                                Vec3 disp = rockOffset(px, py, pz, organicAmt * (0.35f + 0.65f * arch));
                                return makeVert(px + disp.x, py + disp.y, pz + disp.z, matType);
                            };
                            CaveVertex v00 = evalWall(iu,     iv);
                            CaveVertex v10 = evalWall(iu + 1, iv);
                            CaveVertex v11 = evalWall(iu + 1, iv + 1);
                            CaveVertex v01 = evalWall(iu,     iv + 1);
                            pushTri(v00, v10, v11);
                            pushTri(v00, v11, v01);
                        }
                    }

                    if (wt == TileType::MineTimber) {
                        float yBot = map.sampleFloorY(ax, az);
                        float yTop = map.sampleCeilY(ax, az);
                        addBox(ax - 0.08f, yBot, az - 0.08f, ax + 0.08f, yTop, az + 0.08f, 1.0f);
                    }
                }
            }
        }

        for (const auto& cm : map.chalkMarks) {
            addBox(cm.worldX - 0.12f, cm.worldY - 0.12f, cm.worldZ - 0.12f,
                   cm.worldX + 0.12f, cm.worldY + 0.12f, cm.worldZ + 0.12f, 6.0f);
        }

        caveVertCount_ = static_cast<GLsizei>(verts.size());
        gl_->BindVertexArray(caveVAO_);
        gl_->BindBuffer(GL_ARRAY_BUFFER, caveVBO_);
        gl_->BufferData(GL_ARRAY_BUFFER,
                        static_cast<GLsizeiptr>(verts.size() * sizeof(CaveVertex)),
                        verts.data(), GL_STATIC_DRAW);

        gl_->EnableVertexAttribArray(0);
        gl_->VertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(CaveVertex), reinterpret_cast<void*>(offsetof(CaveVertex, px)));
        gl_->EnableVertexAttribArray(1);
        gl_->VertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(CaveVertex), reinterpret_cast<void*>(offsetof(CaveVertex, nx)));
        gl_->EnableVertexAttribArray(2);
        gl_->VertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, sizeof(CaveVertex), reinterpret_cast<void*>(offsetof(CaveVertex, b0)));
        gl_->EnableVertexAttribArray(3);
        gl_->VertexAttribPointer(3, 4, GL_FLOAT, GL_FALSE, sizeof(CaveVertex), reinterpret_cast<void*>(offsetof(CaveVertex, b4)));
        gl_->EnableVertexAttribArray(4);
        gl_->VertexAttribPointer(4, 1, GL_FLOAT, GL_FALSE, sizeof(CaveVertex), reinterpret_cast<void*>(offsetof(CaveVertex, matType)));

        waterVertCount_ = static_cast<GLsizei>(waterPos.size() / 3);
        gl_->BindVertexArray(waterVAO_);
        gl_->BindBuffer(GL_ARRAY_BUFFER, waterVBO_);
        gl_->BufferData(GL_ARRAY_BUFFER,
                        static_cast<GLsizeiptr>(waterPos.size() * sizeof(float)),
                        waterPos.data(), GL_STATIC_DRAW);
        gl_->EnableVertexAttribArray(0);
        gl_->VertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float), nullptr);
    }

    void renderWorld(int width, int height,
                     float elapsed,
                     const PlayerState& p,
                     WorldMap& map,
                     const std::vector<Entity>& entities) {
        if (map.meshDirty) {
            buildMesh(map);
            map.meshDirty = false;
        }

        static constexpr Vec3 fogTable[BIOME_COUNT] = {
            {0.025f, 0.028f, 0.036f}, // Limestone
            {0.032f, 0.024f, 0.018f}, // MineShaft
            {0.042f, 0.020f, 0.068f}, // Geode
            {0.016f, 0.048f, 0.068f}, // Flooded
            {0.062f, 0.024f, 0.012f}, // Geothermal
            {0.014f, 0.052f, 0.046f}, // FungalGrotto
            {0.045f, 0.068f, 0.095f}, // IceCavern
            {0.012f, 0.010f, 0.018f}, // AbyssalChasm
        };
        Vec3 fogCol{0, 0, 0};
        for (int i = 0; i < BIOME_COUNT; ++i) fogCol = fogCol + fogTable[i] * p.biomeBlend.w[i];

        glViewport(0, 0, width, height);
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_LESS);
        glClearColor(fogCol.x, fogCol.y, fogCol.z, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

        float aspect = static_cast<float>(width) / std::max(1, height);
        Vec3 camPos{p.pos.x, p.eyeY, p.pos.y};
        Vec3 camDir{
            std::cos(p.angle) * std::cos(p.pitch),
            std::sin(p.pitch),
            std::sin(p.angle) * std::cos(p.pitch)
        };
        Vec3 rightRoll{-std::sin(p.angle), 0.0f, std::cos(p.angle)};
        Vec3 upVec = (Vec3{0.0f, 1.0f, 0.0f} * std::cos(p.swimRoll) + rightRoll * std::sin(p.swimRoll)).normalized();
        Mat4 proj = Mat4::perspective(cfg::FOV, aspect, 0.08f, 44.0f);
        Mat4 view = Mat4::lookAt(camPos, camPos + camDir, upVec);
        Mat4 vp   = proj * view;

        float flashPower = p.flashlightOn
                         ? (p.flashlightFlicker * (0.45f + 0.55f * (p.battery / 100.0f)))
                         : 0.0f;

        struct PtLight { Vec3 pos; Vec3 col; float distSq; };
        std::vector<PtLight> lights;
        for (const auto& f : map.flares) {
            float flk = 0.85f + 0.15f * std::sin(elapsed * 21.0f + f.pos.x);
            Vec3 lp{f.pos.x, f.y + 0.25f, f.pos.y};
            lights.push_back({lp, {2.8f * flk, 0.95f * flk, 0.35f * flk}, (lp - camPos).length()});
        }
        for (const auto& vl : map.ventLights) {
            float d = (vl - p.pos).length();
            if (d < 13.0f) {
                float pulse = 0.8f + 0.2f * std::sin(elapsed * 2.8f + vl.x);
                float vy = map.sampleFloorY(vl.x, vl.y) + 0.45f;
                lights.push_back({{vl.x, vy, vl.y}, {1.35f * pulse, 0.42f * pulse, 0.10f * pulse}, d});
            }
        }
        for (const auto& glp : map.geodeLights) {
            float d = (glp - p.pos).length();
            if (d < 12.0f) {
                float vy = map.sampleFloorY(glp.x, glp.y) + 1.4f;
                lights.push_back({{glp.x, vy, glp.y}, {0.55f, 0.22f, 0.95f}, d});
            }
        }
        for (const auto& flp : map.fungalLights) {
            float d = (flp - p.pos).length();
            if (d < 12.0f) {
                float vy = map.sampleFloorY(flp.x, flp.y) + 0.45f;
                lights.push_back({{flp.x, vy, flp.y}, {0.16f, 0.82f, 0.68f}, d});
            }
        }
        std::sort(lights.begin(), lights.end(), [](const PtLight& a, const PtLight& b) { return a.distSq < b.distSq; });
        int numLights = std::min<int>(8, static_cast<int>(lights.size()));
        float lightPosArr[24]{};
        float lightColArr[24]{};
        for (int i = 0; i < numLights; ++i) {
            lightPosArr[i * 3 + 0] = lights[i].pos.x;
            lightPosArr[i * 3 + 1] = lights[i].pos.y;
            lightPosArr[i * 3 + 2] = lights[i].pos.z;
            lightColArr[i * 3 + 0] = lights[i].col.x;
            lightColArr[i * 3 + 1] = lights[i].col.y;
            lightColArr[i * 3 + 2] = lights[i].col.z;
        }

        gl_->UseProgram(caveProg_);
        gl_->UniformMatrix4fv(gl_->GetUniformLocation(caveProg_, "uViewProj"), 1, GL_FALSE, vp.m.data());
        gl_->Uniform1f(gl_->GetUniformLocation(caveProg_, "uTime"), elapsed);
        gl_->Uniform3f(gl_->GetUniformLocation(caveProg_, "uCamPos"), camPos.x, camPos.y, camPos.z);
        gl_->Uniform3f(gl_->GetUniformLocation(caveProg_, "uCamDir"), camDir.x, camDir.y, camDir.z);
        gl_->Uniform1f(gl_->GetUniformLocation(caveProg_, "uFlashPower"), flashPower);
        gl_->Uniform3f(gl_->GetUniformLocation(caveProg_, "uFogColor"), fogCol.x, fogCol.y, fogCol.z);
        gl_->Uniform1i(gl_->GetUniformLocation(caveProg_, "uNumLights"), numLights);
        if (numLights > 0) {
            gl_->Uniform3fv(gl_->GetUniformLocation(caveProg_, "uLightPos"), numLights, lightPosArr);
            gl_->Uniform3fv(gl_->GetUniformLocation(caveProg_, "uLightCol"), numLights, lightColArr);
        }
        gl_->BindVertexArray(caveVAO_);
        glDrawArrays(GL_TRIANGLES, 0, caveVertCount_);

        gl_->UseProgram(spriteProg_);
        gl_->UniformMatrix4fv(gl_->GetUniformLocation(spriteProg_, "uViewProj"), 1, GL_FALSE, vp.m.data());
        gl_->Uniform1f(gl_->GetUniformLocation(spriteProg_, "uTime"), elapsed);
        gl_->Uniform3f(gl_->GetUniformLocation(spriteProg_, "uCamPos"), camPos.x, camPos.y, camPos.z);
        gl_->Uniform3f(gl_->GetUniformLocation(spriteProg_, "uCamDir"), camDir.x, camDir.y, camDir.z);
        gl_->Uniform1f(gl_->GetUniformLocation(spriteProg_, "uFlashPower"), flashPower);
        gl_->Uniform3f(gl_->GetUniformLocation(spriteProg_, "uFogColor"), fogCol.x, fogCol.y, fogCol.z);

        Vec3 rightVec{-std::sin(p.angle), 0.0f, std::cos(p.angle)};
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

        auto drawBillboard = [&](Vec3 basePos, float w, float h, GLuint tex, float selfLit, float twitch) {
            gl_->ActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, tex);
            gl_->Uniform1f(gl_->GetUniformLocation(spriteProg_, "uSelfLit"), selfLit);
            gl_->Uniform1f(gl_->GetUniformLocation(spriteProg_, "uTwitch"), twitch);

            Vec3 hw = rightVec * (w * 0.5f);
            Vec3 bl = basePos - hw;
            Vec3 br = basePos + hw;
            Vec3 tl = bl + Vec3{0.0f, h, 0.0f};
            Vec3 tr = br + Vec3{0.0f, h, 0.0f};

            SpriteVertex quad[6] = {
                {bl.x, bl.y, bl.z, 0, 1}, {br.x, br.y, br.z, 1, 1}, {tr.x, tr.y, tr.z, 1, 0},
                {bl.x, bl.y, bl.z, 0, 1}, {tr.x, tr.y, tr.z, 1, 0}, {tl.x, tl.y, tl.z, 0, 0},
            };
            gl_->BindVertexArray(spriteVAO_);
            gl_->BindBuffer(GL_ARRAY_BUFFER, spriteVBO_);
            gl_->BufferData(GL_ARRAY_BUFFER, sizeof(quad), quad, GL_DYNAMIC_DRAW);
            glDrawArrays(GL_TRIANGLES, 0, 6);
        };

        for (const auto& e : entities) {
            if (!e.active) continue;
            float fy = map.sampleFloorY(e.pos.x, e.pos.y);
            float w = 1.25f, h = 1.85f, yOff = 0.0f, twitch = 0.0f;
            float breath = std::sin(elapsed * 2.8f + e.stateTimer);

            switch (e.type) {
                case EntityType::FrostWeep:
                    yOff = 0.18f + std::sin(elapsed * 2.2f + e.stateTimer) * 0.10f;
                    h += breath * 0.05f;
                    break;
                case EntityType::TorchHater:
                    w += e.aggro * 0.35f + std::sin(elapsed * 14.0f) * 0.04f * e.aggro;
                    yOff = 0.12f + std::sin(elapsed * 5.0f) * 0.06f * (0.3f + e.aggro);
                    twitch = e.aggro * 0.65f;
                    break;
                case EntityType::BlinkFeeder:
                    twitch = 0.35f;
                    h += std::sin(elapsed * 9.0f) * 0.04f;
                    break;
                case EntityType::Phantom:
                    twitch = 1.0f;
                    w += std::sin(elapsed * 16.0f) * 0.08f;
                    break;
                default:
                    h += breath * 0.06f;
                    w -= breath * 0.03f;
                    break;
            }

            float selfLit = (e.type == EntityType::VentLurker || e.type == EntityType::FrostWeep)
                          ? 0.68f : (e.type == EntityType::TorchHater ? 0.22f + e.aggro * 0.45f : 0.14f);
            drawBillboard({e.pos.x, fy + yOff, e.pos.y}, w, h,
                          entityGLTex_[static_cast<int>(e.type)], selfLit, twitch);
        }
        for (const auto& it : map.items) {
            if (it.collected) continue;
            float fy = map.sampleFloorY(it.pos.x, it.pos.y);
            float bob = std::sin(elapsed * 2.6f + it.pos.x) * 0.05f;
            float selfLit = (it.type == ItemType::Fuse) ? 0.85f : 0.25f;
            drawBillboard({it.pos.x, fy + 0.06f + bob, it.pos.y}, 0.55f, 0.55f,
                          itemGLTex_[static_cast<int>(it.type)], selfLit, 0.0f);
        }
        for (const auto& fl : map.flares) {
            drawBillboard({fl.pos.x, fl.y, fl.pos.y}, 0.52f, 0.52f, flareGLTex_, 1.25f, 0.0f);
        }

        if (waterVertCount_ > 0) {
            glDepthMask(GL_FALSE);
            gl_->UseProgram(waterProg_);
            gl_->UniformMatrix4fv(gl_->GetUniformLocation(waterProg_, "uViewProj"), 1, GL_FALSE, vp.m.data());
            gl_->Uniform1f(gl_->GetUniformLocation(waterProg_, "uTime"), elapsed);
            gl_->Uniform3f(gl_->GetUniformLocation(waterProg_, "uCamPos"), camPos.x, camPos.y, camPos.z);
            gl_->Uniform3f(gl_->GetUniformLocation(waterProg_, "uCamDir"), camDir.x, camDir.y, camDir.z);
            gl_->Uniform1f(gl_->GetUniformLocation(waterProg_, "uFlashPower"), flashPower);
            gl_->Uniform3f(gl_->GetUniformLocation(waterProg_, "uFogColor"), fogCol.x, fogCol.y, fogCol.z);
            gl_->BindVertexArray(waterVAO_);
            glDrawArrays(GL_TRIANGLES, 0, waterVertCount_);
            glDepthMask(GL_TRUE);
        }

        glDisable(GL_BLEND);
        glDisable(GL_DEPTH_TEST);
    }

    void shutdown() {
        if (!gl_) return;
        if (caveProg_)   gl_->DeleteProgram(caveProg_);
        if (waterProg_)  gl_->DeleteProgram(waterProg_);
        if (spriteProg_) gl_->DeleteProgram(spriteProg_);
        if (caveVAO_)    gl_->DeleteVertexArrays(1, &caveVAO_);
        if (caveVBO_)    gl_->DeleteBuffers(1, &caveVBO_);
        if (waterVAO_)   gl_->DeleteVertexArrays(1, &waterVAO_);
        if (waterVBO_)   gl_->DeleteBuffers(1, &waterVBO_);
        if (spriteVAO_)  gl_->DeleteVertexArrays(1, &spriteVAO_);
        if (spriteVBO_)  gl_->DeleteBuffers(1, &spriteVBO_);
        for (GLuint t : entityGLTex_) if (t) glDeleteTextures(1, &t);
        for (GLuint t : itemGLTex_)   if (t) glDeleteTextures(1, &t);
        if (flareGLTex_) glDeleteTextures(1, &flareGLTex_);
    }

private:
    const GL* gl_ = nullptr;
    GLuint caveProg_ = 0, waterProg_ = 0, spriteProg_ = 0;
    GLuint caveVAO_ = 0, caveVBO_ = 0;
    GLuint waterVAO_ = 0, waterVBO_ = 0;
    GLuint spriteVAO_ = 0, spriteVBO_ = 0;
    GLsizei caveVertCount_ = 0, waterVertCount_ = 0;

    std::array<GLuint, 7> entityGLTex_{};
    std::array<GLuint, 6> itemGLTex_{};
    GLuint flareGLTex_ = 0;

    static GLuint uploadTexture(const Texture& t) {
        GLuint id = 0;
        glGenTextures(1, &id);
        glBindTexture(GL_TEXTURE_2D, id);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, Texture::S, Texture::S, 0,
                     GL_RGBA, GL_UNSIGNED_BYTE, t.px.data());
        return id;
    }
};

} // namespace litd
