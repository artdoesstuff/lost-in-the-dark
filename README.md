# Lost in the Dark

A procedural 2.5D psychological survival horror game built in **C++20**, **SDL3**, **OpenGL 3.3**, and **[Wauvio-CPP](https://github.com/artdoesstuff/Wauvio-CPP/)**. Zero external art or audio files—every wall texture, sprite, cave layout, sound effect, ambience loop, and shader effect is generated procedurally.

## Objective
Explore five interconnected underground biomes, survive six distinct entities, manage your **Sanity**, **Body Temperature**, **Flashlight Battery**, and **Blinking**, and recover **3 Mine Fuses** to power the **Exit Lift** in the southeastern geothermal sector.

## Biomes
- **Limestone Cavern** — Damp, winding rock passages (cool).
- **Abandoned Mine Shafts** — Timber-framed galleries and rusted storage rooms behind interactive doors.
- **Geode Chambers** — Shimmering amethyst/quartz crystal walls that gently steady your sanity when lit.
- **Submerged / Flooded Tunnels** — Freezing knee-deep water that slows movement and rapidly triggers hypothermia.
- **Hydrothermal Vents** — Glowing basalt fissures that warm you up, but cause hyperthermia and heat-haze if you linger.
- **Secret Areas** — Cracked stone walls (`[E]` to pry open) hiding pills, batteries, flares, and lore logs.

## Entities
- **The Stillness** — Tracks your movement; freeze when you hear its low rumble.
- **The Blinker** — Surges forward whenever you blink or your flashlight flickers off.
- **The Moth** — Enraged by direct flashlight beams; kill your light (`[F]`) to slip past.
- **The Hollow** — Whispers from nearby shafts and drains sanity if stared at.
- **The Frost-Weep** — Stalks flooded tunnels and chills your core temperature; drive it back with lit flares or geothermal heat.
- **The Cinder** — Lurks near geothermal vents; drawn to sprinting and flares, loses track when you crouch or wade through cold water.

## Controls
| Key | Action |
|---|---|
| `W A S D` / Arrows | Move / Strafe |
| `Mouse` | Look |
| `Left Shift` | Sprint |
| `Left Ctrl` / `Alt` | Crouch (quiet) |
| `F` | Toggle Flashlight |
| `R` | Reload Flashlight Battery |
| `G` | Ignite & Drop Flare (light + warmth) |
| `Q` | Take Calming Pills (restore sanity) |
| `C` | Leave Chalk Mark on nearby wall |
| `E` | Open Mine Doors / Break Cracked Secret Walls / Use Exit Lift |
| `Space` | Manual Blink |
| `Tab` | Toggle Explored Cavern Sketch Map |
| `Esc` | Quit |

## Build (Linux)
```bash
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
./build/LostInTheDark
```
*(If SDL3 or Wauvio-CPP are not already installed/adjacent, CMake automatically fetches them via `FetchContent`. You can also pass `-DWAUVIO_DIR=/path/to/Wauvio-CPP`.)*
