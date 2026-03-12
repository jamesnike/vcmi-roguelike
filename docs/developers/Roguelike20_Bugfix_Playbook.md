# Roguelike20 Bugfix Playbook

This document records bugs fixed during Roguelike20 campaign integration and the guardrails added to avoid repeating the same mistakes.

## Fixed Issues (Symptom -> Root Cause -> Fix)

1) Custom campaign list was empty
- Symptom: `Campaign -> Custom` did not show the roguelike campaign.
- Root cause: UI list only included physical campaign files, while roguelike campaign was virtual (`virtual:roguelike20`).
- Fix:
  - Inject virtual campaign entry in `client/lobby/SelectionTab.cpp`.
  - Support `virtual:` campaign init path in `lib/mapping/CMapInfo.cpp`.

2) Crash when opening/starting from campaign lobby (port already in use)
- Symptom: startup failure with `bind: Address already in use`.
- Root cause: stale/duplicate client-server process using the same local port.
- Fix:
  - Ensure old `vcmiclient`/`vcmiserver` processes are stopped before starting.
  - Prefer launcher startup path for consistent process lifecycle.

3) Crash on game start due to missing AI shared libraries
- Symptom: dynamic loader failures for AI libraries.
- Root cause: build cache had AI flags disabled (notably `ENABLE_BATTLE_AI=OFF`, `ENABLE_STUPID_AI=OFF`).
- Fix:
  - Reconfigure and rebuild smoke profile with:
    - `ENABLE_LAUNCHER=ON`
    - `ENABLE_NULLKILLER2_AI=ON`
    - `ENABLE_BATTLE_AI=ON`
    - `ENABLE_STUPID_AI=ON`
  - Verify outputs in `out/build/smoke/bin/AI/` include `libBattleAI.dylib`.

4) AI-turn crash when battle started
- Symptom: crash at AI turn when combat begins, with BattleAI load error.
- Root cause: `CAdventureAI::battleStart` assumed configured combat AI was always loadable.
- Fix:
  - Add fallback in `lib/callback/CAdventureAI.cpp`:
    - try configured battle AI first
    - fallback to `StupidAI` on load failure.

5) Crash on turn start: `No hero with index 0`
- Symptom: entering map and receiving turn could crash before player action.
- Root cause: `AdventureMapInterface::onPlayerTurnStarted` forced `getWanderingHero(0)` even when player had no heroes and no towns.
- Fix:
  - Guard against empty hero/town lists in `client/adventureMap/AdventureMapInterface.cpp`.
  - Skip forced selection and avoid calling selection callbacks with null army.

6) Drafted faction/hero did not carry into gameplay
- Symptom: selected draft faction/hero in roguelike pre-start did not appear in-game.
- Root cause: lobby validation (`allowedFactions`, `allowedHeroes`) rejected choices from roguelike draft pool.
- Fix in `server/CVCMIServer.cpp`:
  - In roguelike campaign mode, allow draft faction assignment outside map-header faction suggestions.
  - In roguelike campaign mode, skip `allowedHeroes/disposedHeroes` checks after base safety checks (valid ID, faction match, uniqueness).

7) Bonus selection could not be confirmed reliably
- Symptom: selection UI allowed start flow to stall or lose chosen items.
- Root cause: selection state reset during UI refresh; confirmation interaction was weak.
- Fix in `client/lobby/CBonusSelection.cpp`:
  - Persist `selectedBonuses` across icon refresh.
  - Make list click path trigger confirm reliably.
  - Support sequential multi-group reward picks and keep cumulative selections.

8) Roguelike bonus layout overlap when multiple groups exist
- Symptom: pre-start bonus area became overcrowded/overlapping for >3 choices.
- Root cause: legacy single-group visual layout used for multi-group flow.
- Fix:
  - Replace crowded buttons with concise guidance text.
  - Use step-by-step popups after Start for multi-group choices.

---

## Session 2 — ABANDON_STAGE Death-Retry Flow Bugs

### 9) Crash on "Restart Map" button after ABANDON_STAGE

- **Symptom**: Clicking the "Restart Map" button in `CBonusSelection` after dying and returning to the opening screen caused a SIGSEGV at address `0x68` inside `CPlayerInterface::showYesNoDialog` → `movementController->requestMovementAbort()`.
- **Root cause**: After `ABANDON_STAGE` ends the game session, `CPlayerInterface` is destroyed and `GAME->interface()` returns `nullptr`. `CBonusSelection::restartMap()` unconditionally called `GAME->interface()->showYesNoDialog(...)`, dereferencing null.  
  Additionally, the "Restart Map" button was enabled because `updateAfterStateChange()` was never called on the newly-created `CBonusSelection` — both `buttonStart` and `buttonRestart` occupy the same screen position `(475, 536)` and one must be disabled. Since `buttonRestart` is created last (higher z-order), it was receiving all clicks.
- **Fix**:
  - `client/NetPacksLobbyClient.cpp` — in `visitLobbyCampaignAction` for `ABANDON_STAGE`, after pushing the new `CBonusSelection` window, immediately disable `buttonRestart` and `buttonVideo`, and enable `buttonStart`. This prevents the crash without touching `selectedBonuses`.
  - `server/NetPacksLobbyServer.cpp` — in `ApplyOnServerAfterAnnounceNetPackVisitor::visitLobbyCampaignAction`, call `srv.updateAndPropagateLobbyState()` for `ABANDON_STAGE` so the client receives a `LobbyUpdateState` with the cleared server campState, which then triggers a full `updateAfterStateChange()` with clean data.

---

### 10) Opening reward selection skipped after ABANDON_STAGE

- **Symptom**: After dying and returning to the opening screen, clicking "Start" immediately launched the game without showing any bonus popup.
- **Root cause**: When `LobbyUpdateState` arrived from the server, `updateAfterStateChange()` → `createBonusesIcons()` was correctly called. But between ABANDON_STAGE and `LobbyUpdateState` arriving, an earlier version of the fix called the full `updateAfterStateChange()` immediately on the new `CBonusSelection`. At that moment, `handler.si->campState` still held the **old** state with the previous run's bonus selections. `createBonusesIcons()` pre-populated all 3 `selectedBonuses` slots from the stale campState. When `LobbyUpdateState` later arrived and `createBonusesIcons()` re-ran, the `if(selectedBonuses[i] < 0)` guard kept the stale values unchanged — so `promptMissingBonusSelection()` saw all groups already chosen and skipped the popup.
- **Fix**:
  - `client/NetPacksLobbyClient.cpp` — Replace the full `updateAfterStateChange()` call with a targeted three-line button fix (`buttonRestart->disable()`, `buttonVideo->disable()`, `buttonStart->enable()`). This avoids touching `selectedBonuses` before clean server state arrives. The `LobbyUpdateState` then drives the real `updateAfterStateChange()` call with an empty `presetSelections`, leaving `selectedBonuses` all at `-1` so the popup sequence runs.
- **Invariant to maintain**: Never call `updateAfterStateChange()` on a freshly-created `CBonusSelection` before the server has sent `LobbyUpdateState` with the authoritative campState. Button states can be fixed immediately; bonus selections must wait for server truth.

---

### 11) Crash when selecting first opening reward bonus

- **Symptom**: Selecting the first item in the opening reward popup caused an unhandled C++ exception: `CHandlerBase::getObjectImpl` throw → `onTerminate` → process abort.
- **Root cause**: `getBonusDisplayText()` for `CampaignBonusType::RESOURCE` unconditionally called `value.resource.toResource()->getNameTranslated()`. For the "common resource" and "rare resource" bonus variants, `value.resource` holds virtual IDs `EGameResID::COMMON (-3)` and `EGameResID::RARE (-2)`. These are not real entity indices — `getByIndex(-3)` throws because no resource entity exists at a negative index.  
  Note: `createBonusesIcons()` already handled COMMON/RARE correctly with a `switch` (using text IDs 721/722 and icon slots 7/8). Only `getBonusDisplayText()` was missing the guard.
- **Fix**:
  - `client/lobby/CBonusSelection.cpp` — In the `CampaignBonusType::RESOURCE` case of `getBonusDisplayText()`, add a `switch` on `value.resource.toEnum()` before calling `toResource()`:
    - `EGameResID::COMMON` → display `"Wood & Ore"`
    - `EGameResID::RARE` → display `"Rare resources"`
    - `default` → call `toResource()->getNameTranslated()` as before
- **Rule to maintain**: Any code that calls `GameResID::toResource()` or `GameResID::toEntity()` must guard against COMMON (-3) and RARE (-2) first; those IDs are campaign-only pseudo-resources with no entity backing.

---

### 12) Campaign music path double-prefix ("MUSIC/MUSIC/AI Theme not found")

- **Symptom**: Lobby log showed `Failed to load music. musicURI=MUSIC/MUSIC/AI Theme` / `Resource with name MUSIC/MUSIC/AI THEME and type SOUND wasn't found` every time `CBonusSelection` opened.
- **Root cause**: `CMusicHandler::loadMusicFile` adds a `"MUSIC/"` prefix as a fallback when the direct resource lookup fails. The campaign JSON builder set `campaign["music"] = "MUSIC/AI Theme"`, which already contained the prefix. The fallback doubled it to `"MUSIC/MUSIC/AI Theme"`, which does not exist.
- **Fix**:
  - `lib/campaign/CampaignHandler.cpp` — Change `campaign["music"].String() = "MUSIC/AI Theme"` to `campaign["music"].String() = "AI Theme"`. The audio loader's fallback then produces `"MUSIC/AI Theme"` which resolves correctly.
- **Rule to maintain**: Campaign/scenario music identifiers stored in JSON should be bare names (e.g., `"AI Theme"`), not prefixed paths. `CMusicHandler` handles the `MUSIC/` directory prefix automatically.

---

---

## Session 3 — Selected Opening Bonus Display / Persistent Bonus Integrity

### 13) `selectedBonuses` not reset on stage transition → bonuses double-shown in summary

- **Symptom**: In the Stage 2 opening screen, the "Selected opening bonuses" panel showed each Stage 1 bonus twice: once from `persistentBonuses` (correct) and once from stale `selectedBonuses` entries carried over from Stage 1 (wrong).
- **Root cause**: `createBonusesIcons()` only reset `selectedBonuses` when its *size* differed from `groupCount`. When Stage 1 and Stage 2 both had 3 bonus groups, the size matched → no reset → the old indices ([0, 3, 6] from Stage 1) were silently applied to Stage 2's bonus list and displayed alongside persistent bonuses.  
  `promptMissingBonusSelection()` already had a `lastBonusScenario` reset guard, but `createBonusesIcons()` (called earlier via `updateAfterStateChange()`) did not.
- **Fix**:
  - `client/lobby/CBonusSelection.h` — Added `size_t lastBonusListHash = 0`.
  - `client/lobby/CBonusSelection.cpp` — `createBonusesIcons()` now resets `selectedBonuses` when either:
    1. `GAME->server().campaignMap != lastBonusScenario` (stage changed), or
    2. A hash of `bonusesToChoose` content changed (bonus list was regenerated — see §14).
  - `promptMissingBonusSelection()` simplified to a defensive size-only guard; the scenario-change reset is handled upstream in `createBonusesIcons()`.
- **Invariant**: `createBonusesIcons()` is the single authoritative place that resets `selectedBonuses` and updates `lastBonusScenario` / `lastBonusListHash`. `promptMissingBonusSelection()` must not duplicate this logic.

---

### 14) `selectedBonuses` not reset after ABANDON_STAGE → stale picks shown / selection skipped

- **Symptom**: After dying (ABANDON_STAGE) and returning to the same stage's lobby, the "Selected opening bonuses" panel showed the previous (failed) attempt's bonus picks. Worse, because `selectedBonuses` was still populated with the previous run's indices (now pointing to a re-rolled bonus list), `promptMissingBonusSelection()` treated all groups as already chosen and skipped the popup entirely.
- **Root cause**: ABANDON_STAGE keeps the *same* `campaignMap` ID, so the `lastBonusScenario` check never triggered a reset. The server re-generates `bonusesToChoose` (new bonus list with different content), but the client had no way to detect this.
- **Fix**:
  - `client/lobby/CBonusSelection.cpp` — `createBonusesIcons()` computes a hash over `bonusesToChoose` (`getType()` of each entry × position × constant). If the hash changes between calls for the *same* scenario, `selectedBonuses` is reset. This hash is stable during normal mid-selection (same list, only `chosenBonusesGroups` changes), so it does not disturb in-progress picks.
  - `client/lobby/CBonusSelection.h` — `lastBonusListHash` field stores the previous hash.
- **Rule**: Never use "server has no committed bonuses" (`getBonusIDs().empty()`) as a proxy for ABANDON detection — this condition is also true during ordinary mid-selection (player chose group 0 but not groups 1 and 2 yet). Use content hash instead.

---

### 15) Persistent bonus duplicates for SECONDARY_SKILL / ARTIFACT / BUILDING / SPELL at higher difficulties

- **Symptom**: After clearing a stage at medium/hard difficulty, one selected bonus (e.g., "Basic Offense") would appear 2 or 3 times in the "Selected opening bonuses" summary for all future stages.
- **Root cause**: `setCurrentMapAsConquered()` applied a `rewardMultiplier` (1–3 based on difficulty) by calling `addPersistentBonus(bonus)` in a loop. `addPersistentBonus` merges duplicates for `RESOURCE`, `PRIMARY_SKILL`, and `MONSTER` (accumulating amounts). But `SECONDARY_SKILL`, `ARTIFACT`, `BUILDING`, and `SPELL` had no merge/dedup logic — they fell through to `push_back`, creating 2 or 3 identical entries.
- **Fix** (two-part):
  1. `lib/campaign/CampaignState.cpp` — Removed `rewardMultiplier` loop entirely. Each selected bonus is added exactly once at face value (see §16 for why).
  2. `lib/campaign/CampaignState.cpp` — Added dedup cases to `addPersistentBonus` for the previously unhandled types (defensive, guards future multiplier-style code):
     - `SECONDARY_SKILL`: keep highest mastery; skip if same skill+hero already present at ≥ mastery.
     - `SPELL`: idempotent — skip if same spell+hero already present.
     - `ARTIFACT`: idempotent — skip if same artifact+hero already present.
     - `BUILDING`: idempotent — skip if same `buildingDecoded` already present.
- **Invariant**: Every branch of `addPersistentBonus` must either merge into an existing entry and `return`, or fall through to the final `push_back`. No type may silently accumulate duplicates.

---

### 16) `rewardMultiplier` caused bonus values to double/triple at higher difficulty (design misalignment)

- **Symptom**: A player who selected "30 Holy Angels" at difficulty 2 found "60 Holy Angels" in Stage 2's persistent summary. Abandoning once and re-selecting the same bonus made this look like double-counting from the ABANDON flow, but the cause was purely the multiplier.
- **Root cause**: `setCurrentMapAsConquered()` computed `rewardMultiplier = 1 + (difficulty / 2)` (range 1–3) and looped `addPersistentBonus`. For `MONSTER`, the merge logic accumulated amounts: 30 + 30 = 60. The multiplier was intended to reward higher difficulty, but the original design specification stated that difficulty should affect the **rarity distribution of the next stage's bonus draws** — not multiply the raw values of the current stage's selected bonuses.
- **Fix**: Removed the `rewardMultiplier` loop from `setCurrentMapAsConquered()`. Each selected bonus is committed to `persistentBonuses` exactly once. Difficulty's influence on rewards is already handled by `rarityWeightsByDifficulty` in `buildRoguelikeBonuses` (higher difficulty → higher probability of Rare/Epic/Legendary rolls for the next stage).
- **Rule**: Do not re-introduce value multiplication in `setCurrentMapAsConquered`. If reward scaling for difficulty is desired, implement it inside `buildRoguelikeBonuses` by adjusting the rarity weights or the base values within each rarity tier — not by replaying `addPersistentBonus` multiple times.

---

## Guardrails Added

- Always keep a runtime fallback path when loading optional dynamic AI modules.
- Never assume at least one hero exists at turn start (UI must handle empty controllable set).
- For roguelike campaign draft, prefer campaign-owned constraints over map-header defaults.
- Keep build profile checks explicit after CMake reconfigure:
  - inspect `CMakeCache.txt` for AI flags
  - verify generated `.dylib` files in output.
- Preserve lobby transient state (`selected bonuses`, draft picks) across widget redraws.
- **`CBonusSelection::restartMap()` is only safe during gameplay** (`EClientState::GAMEPLAY`). Never call it from lobby/campaign state — `GAME->interface()` is null.
- **`buttonStart` and `buttonRestart` share position `(475, 536)`.** Exactly one must be disabled at all times. After any game-end flow (ABANDON, win, lose) that shows `CBonusSelection` in lobby mode, disable `buttonRestart` before the first render frame.
- **`updateAfterStateChange()` must not be called on a new `CBonusSelection` before the server sends `LobbyUpdateState`.** Only fix button states immediately; let `LobbyUpdateState` drive `createBonusesIcons()` with authoritative campState so `selectedBonuses` starts clean.
- **`GameResID::toResource()` throws for virtual IDs** `COMMON (-3)` and `RARE (-2)`. Any display or serialization code touching resource bonuses must guard these with a `switch` before calling `toResource()`.
- **Campaign music keys in JSON must be bare names** (e.g. `"AI Theme"`), not prefixed with `"MUSIC/"`. The audio subsystem adds the prefix automatically as a fallback.
- **After `ABANDON_STAGE` on the server**, call `srv.updateAndPropagateLobbyState()` so the client receives a fresh `LobbyUpdateState` with cleared bonus selections. Without it, the client's campState is stale and pre-fills the bonus popup as "already chosen".
- **`createBonusesIcons()` is the sole owner of `selectedBonuses` reset logic.** It resets when (a) the scenario changes (`lastBonusScenario`) or (b) the bonus list content changes (`lastBonusListHash`). Do not add reset logic in `promptMissingBonusSelection()` beyond a defensive size guard.
- **Never use `getBonusIDs().empty()` to detect ABANDON.** This is also true during ordinary mid-selection (groups 1 and 2 not yet confirmed). Use the `lastBonusListHash` comparison instead.
- **`addPersistentBonus` must handle all `CampaignBonusType` values.** Any type without an explicit merge/dedup case silently accumulates duplicates on every call. When adding a new bonus type, always add a corresponding dedup branch.
- **Do not multiply bonus values by difficulty in `setCurrentMapAsConquered`.** Difficulty scaling is expressed through `rarityWeightsByDifficulty` in `buildRoguelikeBonuses`. Looping `addPersistentBonus` N times creates subtle stacking bugs for merge-capable types (MONSTER, RESOURCE) and duplicate entries for non-merge types.

## Quick Regression Checklist

Before merging related changes, run this minimal matrix:

1. Campaign appears in `Campaign -> Custom`.
2. Start flow works through:
   - draft faction/hero
   - sequential reward groups (3 popups, one per group)
   - map load.
3. Enter game, end turn, AI turn runs, and AI can start combat without crash.
4. Drafted faction/hero is reflected in the started scenario.
5. Start a case with no immediate controllable hero/town and confirm no crash on `PlayerStartsTurn`.
6. Confirm smoke build contains required AI libs:
   - `libBattleAI.dylib`
   - `libStupidAI.dylib`
   - `libNullkiller2.dylib`
7. **Death / ABANDON flow** (regression for Session 2 bugs):
   - Die in-game or use the Abandon option.
   - Confirm `CBonusSelection` reappears (not a crash).
   - Confirm the 3 bonus-group popups all appear in sequence (not skipped).
   - Select all 3 bonuses and confirm the game re-starts on the same scenario.
   - Confirm music loads without `MUSIC/MUSIC/` double-prefix in the log.

## Files Touched in This Bugfix Cycle

### Session 1
- `client/lobby/SelectionTab.cpp`
- `client/lobby/CBonusSelection.cpp`
- `client/lobby/CBonusSelection.h`
- `client/Client.cpp`
- `client/adventureMap/AdventureMapInterface.cpp`
- `lib/mapping/CMapInfo.cpp`
- `lib/callback/CAdventureAI.cpp`
- `server/CVCMIServer.cpp`
- `lib/campaign/CampaignState.cpp`
- `lib/campaign/CampaignState.h`

### Session 2
- `client/NetPacksLobbyClient.cpp` — ABANDON_STAGE button fix; avoid premature updateAfterStateChange
- `server/NetPacksLobbyServer.cpp` — send LobbyUpdateState after ABANDON_STAGE
- `client/lobby/CBonusSelection.cpp` — guard COMMON/RARE in getBonusDisplayText
- `lib/campaign/CampaignHandler.cpp` — bare music key "AI Theme" (no MUSIC/ prefix)

### Session 3
- `client/lobby/CBonusSelection.h` — added `lastBonusListHash` field
- `client/lobby/CBonusSelection.cpp` — `createBonusesIcons()`: scenario-change + bonus-list-hash reset of `selectedBonuses`; `promptMissingBonusSelection()`: simplified to size-only guard
- `lib/campaign/CampaignState.cpp` — `addPersistentBonus()`: dedup cases for SECONDARY_SKILL, SPELL, ARTIFACT, BUILDING; `setCurrentMapAsConquered()`: removed `rewardMultiplier` loop

