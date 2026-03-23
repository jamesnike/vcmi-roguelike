# VCMI Roguelike

A roguelike campaign mode for [Heroes of Might & Magic III](https://en.wikipedia.org/wiki/Heroes_of_Might_and_Magic_III), built on the [VCMI](https://vcmi.eu/) open-source engine.

> **Requires original HoMM3 data files** — you need a copy of *Heroes of Might and Magic III: Shadow of Death* or *Complete Edition* (available on [GOG.com](https://www.gog.com/game/heroes_of_might_and_magic_3_complete_edition)).

---

## What is VCMI?

[VCMI](https://github.com/vcmi/vcmi) is an open-source reimplementation of the Heroes of Might & Magic III game engine. It faithfully recreates the original gameplay while enabling modding, modern platform support (Windows, macOS, Linux, Android, iOS), and engine-level extensions that the original game could never support.

## What is the Roguelike Campaign?

This fork adds a **roguelike campaign mode** — a new way to play HoMM3 as an infinitely replayable, progressively harder single-player run. Instead of following a fixed campaign storyline, you play through procedurally modified stages with persistent hero progression, random rewards, and escalating challenges.

### Core Mechanics

- **Draft System** — At the start of each run, pick your faction, hero, and a campaign rule (from 26 unique rules like *Dragon Lord*, *Pyromancer*, *Gladiator*) that fundamentally shapes your strategy.
- **Opening Rewards** — Before each stage, choose from randomized reward popups (5 options each). Rewards are rarity-tiered (Junk → Legendary) and span 36+ categories: gold, creatures, spells, artifacts, buildings, stat buffs, income bonuses, and more.
- **Persistent Progression** — Your hero's stats, skills, spells, artifacts, army, and buildings carry over between stages. Bonuses accumulate and stack across the entire run.
- **Stage Rules** — From Stage 1 onward, each stage gets random modifiers with both a negative and positive effect (e.g., *"Earth & Air cost ×4 / Fire & Water damage +30%"*). 56 unique rules dealt from a shuffled deck — no repeats.
- **Daily Events** — Random events (33 types) that shake up individual days: *Blood Moon* (double physical damage), *Plague* (halve town creatures), *Dimensional Rift* (teleport heroes), and more.
- **First Week Events** — Special interactive events during days 1–5 with strategic trade-offs: pay gold for AI ceasefire, accept no-combat challenges for delayed rewards, etc.
- **5 Difficulty Levels** — Pawn (Easy) through King (Impossible), using chess-piece naming. Higher difficulty = better rarity drops but tougher opposition.
- **Lives System** — 5 lives per run. Losing a battle or abandoning costs 1 life.
- **Completion Tickets** — Rare rewards that let you instantly win non-boss stages.
- **26 Campaign Rules** — Permanent modifiers chosen at the start: *One-Stack Army*, *Dimension Walker*, *Monster Hunter*, *Archer's Creed*, and more — each one a distinct playstyle.

For the full balance sheet with all numbers, drop rates, and formulas, see [`docs/modders/Roguelike_Balance_Sheet.md`](docs/modders/Roguelike_Balance_Sheet.md).

---

## Installation

### Prerequisites

You need the original **Heroes of Might and Magic III** data files (*Shadow of Death* or *Complete Edition*).

The easiest way to get them is to buy the game on [GOG.com](https://www.gog.com/game/heroes_of_might_and_magic_3_complete_edition) and download the offline installer (a `.exe` + `.bin` file pair). VCMI can extract data directly from the GOG installer — no Windows or Wine needed.

---

### macOS

#### Option A: Download Pre-Built DMG (Recommended)

1. Go to the [Releases](../../releases) page.
2. Download the `.dmg` file for your Mac:
   - **Apple Silicon** (M1/M2/M3/M4): `vcmi-roguelike-arm.dmg`
   - **Intel**: `vcmi-roguelike-intel.dmg`
3. Open the `.dmg` and drag **VCMI** to your Applications folder.
4. **First launch**: macOS may block the app. Fix it:
   - Right-click the app → select **Open** → click **Open**.
   - On macOS 15+: go to **System Settings → Privacy & Security**, scroll down, and click **Open Anyway**.
5. **Import HoMM3 data**: On first launch, the VCMI Launcher will prompt you to import game data. Select the GOG `.exe` installer file — the matching `.bin` is found automatically.

#### Option B: Build from Source

```bash
# 1. Clone the repo
git clone --recurse-submodules https://github.com/jamesnike/vcmi-roguelike.git
cd vcmi-roguelike

# 2. Install dependencies via Homebrew
brew install boost minizip sdl2 sdl2_image sdl2_mixer sdl2_ttf tbb libsquish fmt glaze qt
brew install ffmpeg  # optional, for in-game video playback

# 3. Configure and build
cmake -S . -B build -G Ninja -D CMAKE_BUILD_TYPE=RelWithDebInfo \
      -D "CMAKE_PREFIX_PATH=$(brew --prefix qt)"
cmake --build build

# 4. Run
./build/bin/vcmilauncher
```

For detailed build instructions, see [`docs/developers/Building_macOS.md`](docs/developers/Building_macOS.md).

---

### Android

#### Option A: Download Pre-Built APK (Recommended)

1. Go to the [Releases](../../releases) page.
2. Download the `.apk` file (ARM 64-bit, compatible with most modern Android devices).
3. Transfer the APK to your Android device and install it.
   - You may need to enable **Install from unknown sources** in your device settings.
4. Open **VCMI** and follow the on-screen instructions to import HoMM3 data:
   - **From GOG installer**: Select the `.exe` file, then the `.bin` file when prompted.
   - **From PC**: Copy the `Data`, `Maps`, and `Mp3` folders from your HoMM3 installation to your device (e.g., `Downloads/Heroes3`), then point VCMI to that folder.

#### Option B: Build from Source

Requires CMake 3.26+, JDK 17, Android SDK, and Android NDK r25c.

```bash
# 1. Clone the repo
git clone --recurse-submodules https://github.com/jamesnike/vcmi-roguelike.git
cd vcmi-roguelike

# 2. Set environment variables
export JAVA_HOME=/path/to/jdk17
export ANDROID_HOME=/path/to/android/sdk

# 3. Install Conan and get dependencies
pip install conan
conan install . --profile=dependencies/conan_profiles/android-64-ndk -of conan-generated --build=missing

# 4. Prepare Gradle
mkdir -p ~/.gradle
echo "android.bundle.enableUncompressedNativeLibs=true" > ~/.gradle/gradle.properties

# 5. Configure and build
cmake -S . -B build -G Ninja -D CMAKE_BUILD_TYPE=Release \
      --toolchain conan-generated/conan_toolchain.cmake
cmake --build build

# 6. Install APK
adb install -r build/android-build/vcmi-app/build/outputs/apk/release/*.apk
```

For detailed build instructions, see [`docs/developers/Building_Android.md`](docs/developers/Building_Android.md).

---

## How to Start a Roguelike Campaign

1. Launch **VCMI** (via Launcher or directly).
2. From the main menu, select **New Game → Campaign**.
3. Choose the **Roguelike** campaign.
4. Complete the 3-step draft:
   - **Step 1**: Choose your **faction** (Castle, Rampart, Tower, etc.)
   - **Step 2**: Choose your **hero**
   - **Step 3**: Choose one of 3 random **campaign rules**
5. Select your **difficulty** (Pawn / Knight / Rook / Queen / King).
6. Pick your opening rewards and begin Stage 1!

---

## Project Structure (Key Files)

| Path | Description |
|------|-------------|
| `lib/campaign/CampaignState.cpp` | Core roguelike logic: reward generation, rarity tables, bonus categories |
| `lib/campaign/CampaignState.h` | Stage rules, campaign rules, roguelike state declarations |
| `lib/gameState/CGameStateCampaign.cpp` | Stage initialization, rule application, hero bonuses |
| `server/processors/NewTurnProcessor.cpp` | Daily events, income modifiers, growth scaling |
| `client/lobby/CBonusSelection.cpp` | Draft UI, reward selection interface |
| `docs/modders/Roguelike_Balance_Sheet.md` | Complete balance reference with all numbers |

---

## Credits

- **VCMI Project** — the open-source HoMM3 engine this fork is built on: [vcmi.eu](https://vcmi.eu/) / [GitHub](https://github.com/vcmi/vcmi)
- **Heroes of Might and Magic III** — original game by New World Computing / 3DO

## License

This project inherits VCMI's licensing:

- **Source code**: [GNU GPL v2](https://www.gnu.org/licenses/old-licenses/gpl-2.0.html) or later
- **Assets**: [CC-BY-SA 4.0](https://creativecommons.org/licenses/by-sa/4.0/)
