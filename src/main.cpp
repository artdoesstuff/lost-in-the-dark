#include "Core/Config.hpp"
#include "Core/Types.hpp"
#include "World/ProceduralTextures.hpp"
#include "World/CaveGenerator.hpp"
#include "Systems/AudioEngine.hpp"
#include "Systems/PlayerSystem.hpp"
#include "Systems/EntitySystem.hpp"
#include "Render/GL.hpp"
#include "Render/CaveMeshRenderer.hpp"
#include "Render/HudOverlay.hpp"
#include "Render/SanityShader.hpp"

#include <SDL3/SDL.h>
#include <iostream>
#include <vector>

using namespace litd;

int main(int /*argc*/, char** /*argv*/) {
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO)) {
        std::cerr << "SDL_Init failed: " << SDL_GetError() << "\n";
        return 1;
    }

    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);

    SDL_Window* window = SDL_CreateWindow(
        "Lost in the Dark",
        cfg::WINDOW_W, cfg::WINDOW_H,
        SDL_WINDOW_OPENGL | SDL_WINDOW_FULLSCREEN
    );
    if (!window) {
        std::cerr << "SDL_CreateWindow failed: " << SDL_GetError() << "\n";
        SDL_Quit();
        return 1;
    }
    SDL_SetWindowFullscreen(window, true);

    SDL_GLContext glCtx = SDL_GL_CreateContext(window);
    if (!glCtx) {
        std::cerr << "SDL_GL_CreateContext failed: " << SDL_GetError() << "\n";
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 1;
    }
    SDL_GL_SetSwapInterval(1);

    GL gl;
    if (!gl.init()) {
        std::cerr << "Failed to load OpenGL 3.3 Core functions.\n";
        SDL_GL_DestroyContext(glCtx);
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 1;
    }

    std::cout << "[Lost in the Dark] Generating procedural assets & Wauvio-CPP audio...\n";
    ProceduralAssets assets;
    assets.generate();

    CaveMeshRenderer worldRenderer;
    SanityShader     postShader;
    if (!worldRenderer.init(gl, assets) || !postShader.init(gl)) {
        worldRenderer.shutdown();
        postShader.shutdown();
        SDL_GL_DestroyContext(glCtx);
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 1;
    }

    GameSettings settings;
    AudioEngine audio;
    audio.init();
    audio.setMasterVolume(settings.masterVolume);

    WorldMap            map;
    std::vector<Entity> entities;
    PlayerState         player;
    PlayerSystem        playerSys;
    EntitySystem        entitySys;
    HudOverlay          hud;
    Message             activeMsg;
    ScreenMode          mode      = ScreenMode::Title;
    MenuPage            menuPage  = MenuPage::Main;
    int                 menuIndex = 0;
    int                 optIndex  = 0;
    bool                showMap   = false;
    bool                showGuide = false;

    auto pushMsg = [&](const std::string& text, float dur) {
        activeMsg.text    = text;
        activeMsg.timer   = dur;
        activeMsg.maxTime = dur;
    };

    auto startNewRun = [&]() {
        CaveGenerator::generate(map, entities, 0);
        entitySys.reset();
        player = PlayerState{};
        player.pos        = map.spawnPos;
        player.eyeY       = map.sampleFloorY(player.pos.x, player.pos.y) + 1.18f;
        player.biomeBlend = map.sampleBiomeWeights(player.pos.x, player.pos.y);
        player.mapSeed    = map.mapSeed;
        mode              = ScreenMode::Playing;
        menuPage          = MenuPage::Main;
        showGuide         = false;
        showMap           = false;
        SDL_SetWindowRelativeMouseMode(window, true);
        pushMsg("Find 3 Mine Fuses to power the Exit Lift. Press [H] for Entity Guide.", 5.0f);
    };

    auto handleOptionsInput = [&](SDL_Scancode sc) {
        if (sc == SDL_SCANCODE_ESCAPE) {
            menuPage = MenuPage::Main;
            return;
        }
        if (sc == SDL_SCANCODE_UP || sc == SDL_SCANCODE_W) {
            optIndex = (optIndex + 4) % 5;
            audio.playOneShot(SfxId::FlashlightClick, 0.45f);
        } else if (sc == SDL_SCANCODE_DOWN || sc == SDL_SCANCODE_S) {
            optIndex = (optIndex + 1) % 5;
            audio.playOneShot(SfxId::FlashlightClick, 0.45f);
        } else if (sc == SDL_SCANCODE_LEFT || sc == SDL_SCANCODE_A ||
                   sc == SDL_SCANCODE_RIGHT || sc == SDL_SCANCODE_D ||
                   sc == SDL_SCANCODE_RETURN || sc == SDL_SCANCODE_KP_ENTER) {
            int dir = (sc == SDL_SCANCODE_LEFT || sc == SDL_SCANCODE_A) ? -1 : 1;
            bool confirm = (sc == SDL_SCANCODE_RETURN || sc == SDL_SCANCODE_KP_ENTER);
            if (optIndex == 0 && !confirm) {
                settings.mouseSens = std::clamp(settings.mouseSens + dir * 0.2f, 0.4f, 2.4f);
            } else if (optIndex == 1 && !confirm) {
                settings.masterVolume = std::clamp(settings.masterVolume + dir * 0.1f, 0.0f, 1.0f);
                audio.setMasterVolume(settings.masterVolume);
            } else if (optIndex == 2) {
                settings.invertY = !settings.invertY;
            } else if (optIndex == 3) {
                settings.fullscreen = !settings.fullscreen;
                SDL_SetWindowFullscreen(window, settings.fullscreen);
            } else if (optIndex == 4 && confirm) {
                menuPage = MenuPage::Main;
            }
            audio.playOneShot(SfxId::FlashlightClick, 0.5f);
        }
    };

    CaveGenerator::generate(map, entities, 0);
    player.pos        = map.spawnPos;
    player.eyeY       = map.sampleFloorY(player.pos.x, player.pos.y) + 1.18f;
    player.biomeBlend = map.sampleBiomeWeights(player.pos.x, player.pos.y);
    player.mapSeed    = map.mapSeed;

    Uint64 lastCounter = SDL_GetPerformanceCounter();
    const double freq  = static_cast<double>(SDL_GetPerformanceFrequency());
    float elapsed      = 0.0f;
    bool running       = true;

    while (running) {
        Uint64 now = SDL_GetPerformanceCounter();
        float dt = static_cast<float>((now - lastCounter) / freq);
        lastCounter = now;
        dt = std::clamp(dt, 0.001f, 0.05f);
        elapsed += dt;

        float mouseDeltaX = 0.0f;
        float mouseDeltaY = 0.0f;
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_EVENT_QUIT) {
                running = false;
            } else if (ev.type == SDL_EVENT_MOUSE_MOTION && mode == ScreenMode::Playing) {
                mouseDeltaX += ev.motion.xrel;
                mouseDeltaY += ev.motion.yrel;
            } else if (ev.type == SDL_EVENT_KEY_DOWN && !ev.key.repeat) {
                SDL_Scancode sc = ev.key.scancode;

                if (mode == ScreenMode::Title) {
                    if (menuPage == MenuPage::Options) {
                        handleOptionsInput(sc);
                    } else if (menuPage != MenuPage::Main) {
                        if (sc == SDL_SCANCODE_ESCAPE || sc == SDL_SCANCODE_RETURN || sc == SDL_SCANCODE_KP_ENTER)
                            menuPage = MenuPage::Main;
                    } else {
                        if (sc == SDL_SCANCODE_UP || sc == SDL_SCANCODE_W) {
                            menuIndex = (menuIndex + 4) % 5;
                            audio.playOneShot(SfxId::FlashlightClick, 0.45f);
                        } else if (sc == SDL_SCANCODE_DOWN || sc == SDL_SCANCODE_S) {
                            menuIndex = (menuIndex + 1) % 5;
                            audio.playOneShot(SfxId::FlashlightClick, 0.45f);
                        } else if (sc == SDL_SCANCODE_RETURN || sc == SDL_SCANCODE_KP_ENTER) {
                            audio.playOneShot(SfxId::FlashlightClick, 0.65f);
                            if (menuIndex == 0) startNewRun();
                            else if (menuIndex == 1) { menuPage = MenuPage::Options; optIndex = 0; }
                            else if (menuIndex == 2) menuPage = MenuPage::Controls;
                            else if (menuIndex == 3) menuPage = MenuPage::EntityGuide;
                            else if (menuIndex == 4) running = false;
                        } else if (sc == SDL_SCANCODE_ESCAPE) {
                            running = false;
                        }
                    }
                } else if (mode == ScreenMode::Paused) {
                    if (menuPage == MenuPage::Options) {
                        handleOptionsInput(sc);
                    } else if (menuPage != MenuPage::Main) {
                        if (sc == SDL_SCANCODE_ESCAPE || sc == SDL_SCANCODE_RETURN || sc == SDL_SCANCODE_KP_ENTER)
                            menuPage = MenuPage::Main;
                    } else {
                        if (sc == SDL_SCANCODE_ESCAPE) {
                            mode = ScreenMode::Playing;
                            SDL_SetWindowRelativeMouseMode(window, true);
                        } else if (sc == SDL_SCANCODE_UP || sc == SDL_SCANCODE_W) {
                            menuIndex = (menuIndex + 5) % 6;
                            audio.playOneShot(SfxId::FlashlightClick, 0.45f);
                        } else if (sc == SDL_SCANCODE_DOWN || sc == SDL_SCANCODE_S) {
                            menuIndex = (menuIndex + 1) % 6;
                            audio.playOneShot(SfxId::FlashlightClick, 0.45f);
                        } else if (sc == SDL_SCANCODE_RETURN || sc == SDL_SCANCODE_KP_ENTER) {
                            audio.playOneShot(SfxId::FlashlightClick, 0.65f);
                            if (menuIndex == 0) {
                                mode = ScreenMode::Playing;
                                SDL_SetWindowRelativeMouseMode(window, true);
                            } else if (menuIndex == 1) { menuPage = MenuPage::Options; optIndex = 0; }
                            else if (menuIndex == 2) menuPage = MenuPage::Controls;
                            else if (menuIndex == 3) menuPage = MenuPage::EntityGuide;
                            else if (menuIndex == 4) {
                                mode = ScreenMode::Title;
                                menuIndex = 0;
                                menuPage = MenuPage::Main;
                            } else if (menuIndex == 5) {
                                running = false;
                            }
                        }
                    }
                } else if (mode == ScreenMode::Dead || mode == ScreenMode::Escaped) {
                    if (sc == SDL_SCANCODE_RETURN || sc == SDL_SCANCODE_KP_ENTER) {
                        startNewRun();
                    } else if (sc == SDL_SCANCODE_ESCAPE) {
                        mode = ScreenMode::Title;
                        menuIndex = 0;
                        menuPage = MenuPage::Main;
                    }
                } else if (mode == ScreenMode::Playing) {
                    if (sc == SDL_SCANCODE_ESCAPE) {
                        if (showGuide) {
                            showGuide = false;
                        } else {
                            mode = ScreenMode::Paused;
                            menuPage = MenuPage::Main;
                            menuIndex = 0;
                            SDL_SetWindowRelativeMouseMode(window, false);
                        }
                    } else if (sc == SDL_SCANCODE_TAB) {
                        showMap = !showMap;
                    } else if (sc == SDL_SCANCODE_H) {
                        showGuide = !showGuide;
                    } else {
                        bool escaped = false;
                        playerSys.handleActionKey(sc, player, map, audio, escaped, pushMsg);
                        if (escaped) {
                            mode = ScreenMode::Escaped;
                            SDL_SetWindowRelativeMouseMode(window, false);
                        }
                    }
                }
            }
        }

        if (mode == ScreenMode::Playing) {
            const bool* keys = SDL_GetKeyboardState(nullptr);
            bool escaped = false;
            playerSys.update(dt, player, map, audio, keys, mouseDeltaX, mouseDeltaY, settings, escaped, pushMsg);
            if (escaped) {
                mode = ScreenMode::Escaped;
                SDL_SetWindowRelativeMouseMode(window, false);
            } else {
                float nearestThreat = entitySys.update(dt, entities, player, map, audio, pushMsg);
                audio.updateContinuous(player.biomeBlend, player.sanity, player.bodyTemp, nearestThreat);
                if (player.hp <= 0.0f) {
                    player.hp = 0.0f;
                    mode = ScreenMode::Dead;
                    SDL_SetWindowRelativeMouseMode(window, false);
                    audio.playOneShot(SfxId::HorrorStinger, 1.0f);
                }
            }
            if (activeMsg.timer > 0.0f) activeMsg.timer = std::max(0.0f, activeMsg.timer - dt);
        } else {
            if (mode == ScreenMode::Title) player.angle += 0.14f * dt;
            audio.updateContinuous(player.biomeBlend, 85.0f, 37.0f, 20.0f);
        }

        postShader.bindWorldFBO();
        worldRenderer.renderWorld(SanityShader::FBO_W, SanityShader::FBO_H, elapsed, player, map, entities);

        hud.render(mode, menuPage, menuIndex, optIndex, elapsed, player, settings, map, activeMsg, showMap, showGuide);

        int winW = cfg::WINDOW_W, winH = cfg::WINDOW_H;
        SDL_GetWindowSizeInPixels(window, &winW, &winH);
        postShader.present(winW, winH, elapsed, player, hud.pixels.data());
        SDL_GL_SwapWindow(window);
    }

    audio.shutdown();
    worldRenderer.shutdown();
    postShader.shutdown();
    SDL_GL_DestroyContext(glCtx);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
