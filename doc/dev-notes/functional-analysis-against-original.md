# Functional analysis against the original

A list of places where reone behaves differently from the original game in a way a player can
notice, and where the difference does not look like a deliberate choice of the project. Each entry
says what the original does, what reone does and where, how far the difference reaches, and a
suggested change that would bring reone into line.

## Scope and limits

- KOTOR II unless an entry says otherwise. Data counts are from the game's stock archives unless an
  entry names a mod.
- reone was read at `master` `b4b3223f5`. Paths are under `src/libs/game/` unless they begin with
  `include/`, `src/` or `test/`.
- **None of this has been compared in a side-by-side play session.** Each "Original" line is a
  claim to check before code changes on its strength. Entries marked *wants a play check* are the
  ones where a session would settle most.
- Confidence: **high** means two independent reviews of the behaviour agree; **medium** means one.
- A suggested change names the function to change and what already exists to build it from. Sizes
  are rough: *small* is one function, *medium* several functions or a new helper, *large* a new
  feature. Where a test pins today's behaviour, the entry names it.
- Three entries (17, 19 and 22) go against a comment or a test in reone that says the present
  behaviour is intended. They are marked, and want a play check before anything else.
- Left out on purpose: rendering choices that are plainly reone's own (shadow maps, anti-aliasing,
  the lighting model, draw distance, the music boost), and anything that was not reviewed in full.
  The list is not exhaustive.
- Section J lists differences where reone may be right not to follow the original.

Small changes with high confidence, for anyone who wants a place to start: 1, 2, 4, 9, 14, 15, 16,
18, 21, 23, 24, 25 (dialogues), 29, 49 (the Defense figure) and 52 (the Tiebreaker).

## A. Rules and combat numbers

### 1. Many enemies do not scale with the player's level

- **Original:** a creature record with no `MultiplierSet` field is balanced with set 3. A field
  that is present is used as written, 0 included. Party members are never balanced.
- **reone:** the default is 0, which means no balancing, and the field is read only when present
  (`include/reone/game/object/creature.h:473-475`, `object/creature.cpp:11943-11944`; the test is
  `isAutoBalanceEligible`, `include/reone/game/physicalcombatrules.h:122-126`).
- **Reach:** 268 creature templates lack the field (banthas, rakghouls, rancors, krayt dragons,
  assassin droids and more): about 70 placed creatures and 148 of 377 encounter list entries.
- **Suggested change:** in `Creature::deserializeAll`, set `_autoBalanceContext.multiplierSet` to 3
  when the field is absent and the game is KOTOR II. reone's save writer always writes the field
  (`modulesnapshot.cpp:1401-1402`), so a saved 0 stays 0. *Small.* No test covers it.
- **Confidence:** high.

### 2. Scaled enemies get one point too much at some levels

- **Original:** each balanced figure is the player's level at spawn times the table multiplier,
  truncated. The product is not rounded to single precision first, so 10 x 0.9 gives 8.
- **reone:** multiplies two floats, so the product rounds to 9.0 before it is truncated
  (`getAutoBalanceLevelBonus` and `getAutoBalanceDamageFactor`,
  `include/reone/game/physicalcombatrules.h:132-150`).
- **Reach:** with the stock `autobalance.2da`, the save, attack and defense bonuses differ for set
  2 at spawn levels 10, 20, 30, 40 and 50 and for set 5 at 20 and 40; the unarmed damage factor
  differs for set 5 at level 41. 414 templates use set 2 and 70 use set 5.
- **Suggested change:** in both functions widen to double before multiplying
  (`static_cast<double>(factor) * multiplier`). `getAutoBalanceVitalityFactor` in the same header
  carries a comment that its single-precision product is deliberate; this review read the original
  as computing that figure in the same way as the others, so one play check would settle both.
  *Small.* No test covers them.
- **Confidence:** high. *Wants a play check.*

### 3. Scaled enemies' maximum vitality and Force points

- **Original:** for a balanced creature, the level used in the per-level terms of maximum vitality
  and in maximum Force points is its class levels, minus 1, plus the truncated product of the spawn
  level and its set's `LevelMult` (a result below 0 becomes 1). The scaling of base hit points at
  spawn is in addition to this.
- **reone:** scales the base hit points at spawn (`object/creature.cpp:6323-6329`), but uses the
  plain class levels for the per-level terms (Constitution, Toughness and the like;
  `d20/attributes.cpp:203-224`) and for the Force point maximum (`object/creature.cpp:12777-12830`).
- **Suggested change:** pass a balanced level into `Creature::maxHitPointsWith` and
  `Creature::maxForcePoints` in place of `getAggregateLevel()`; `object/creature.cpp:13697-13709`
  already builds such a level for spell level. `CreatureAttributes::getMaxHitPoints` would need a
  level parameter. *Medium.*
- **Confidence:** medium.

### 4. Force power cost by alignment

- **Original:** the base cost is multiplied by the alignment multiplier and truncated without first
  rounding the product to single precision. The Charisma reduction (0.05 a point, applied only
  while the multiplier is above 1.0 and never taking it below 1.0) is computed at the higher
  precision too before the multiplier is stored.
- **reone:** multiplies in single precision (`alignedForcePointCost`,
  `include/reone/game/forcerules.h:218-233`; the multiplier at `:200-206`), and so charges one point
  more in 148 power and alignment combinations.
- **Suggested change:** do the product in double at `include/reone/game/forcerules.h:222`. *Small.*
  No test covers it; a table-driven test over the combinations would be natural.
- **Confidence:** high. *Wants a play check.*

### 5. Treat Injury against poison

- **Original:** the roll plus rank must reach the poison's own difficulty: the `Save_DC` column of
  `poison.2da` for the poison's row, at least 1. The skill treats disease in the same way, against
  `disease.2da`.
- **reone:** always uses difficulty 1 (`UseSkillAction::resolveHeal`,
  `action/useskill.cpp:681-714`). reone has no disease effect at all.
- **Suggested change:** take the difficulty from the poison's row;
  `combatTables.poison(row).difficultyClass` already supplies it for the poison's own save
  (`effect/poison.cpp:186-193`). *Small.* Disease needs a disease effect first. *Large.*
- **Confidence:** medium.

### 6. Weapon Finesse with a lightsaber

- **Original:** either of the two finesse feats (193 and 194) qualifies a lightsaber.
- **reone:** only 193, Finesse: Lightsabers (`qualifiesForWeaponFinesse`,
  `include/reone/game/physicalcombatrules.h:42-44`).
- **Reach:** Kreia has 194 alone.
- **Suggested change:** let the lightsaber branch return
  `!tsl || hasFinesseLightsabers || hasFinesseMeleeWeapons`; the caller already passes both
  (`object/creature.cpp:8448-8453`). *Small.*
- **Confidence:** medium.

### 7. "Is stunned" on a target that is immune by feat

- **Original:** when a stun or knockdown special lands on a target protected by a Force Immunity
  feat, the combat summary says "is not stunned": the negated twin of the ordinary line, 41 above
  it in the string table (42073 against 42032 for a stun; for a knockdown 48177 against 48178).
- **reone:** a target protected by an immunity *effect* gets no line, which is right. A target
  protected by a *feat* still reads "is stunned" (`attack.cpp:2924-2928`), because the feats are
  tested only later, when the stun is applied (`effect/creaturestate.cpp:97-102`). The twin strings
  are unused.
- **Reach:** the feats are on Sion, Traya, Vrook, Vash, Visas and Mandalore.
- **Suggested change:** where the stun and knockdown are set up (`attack.cpp:889-914`), test
  `hasStateSpecificImmunity` and store a distinct outcome; extend `getEffectOutcomeLabelStrRef`
  (`include/reone/game/combatfeedback.h:196`) with the twin strings. *Small to medium.*
- **Confidence:** medium.

## B. Party, movement and AI

### 8. Party followers

- **Original:** each follower walks to its own follow point, a point back along the leader's
  recorded path, and does not stop short of it. Its pace is the pace the leader had at that point
  (capped at 0.9 of the follower's top speed) times a factor by its distance from the point: 0.9
  within 1 m, 1.2 up to 15 m, 1.5 beyond.
- **reone:** `FollowLeaderAction::execute` walks straight to the leader's position, running beyond
  4 m, and stops 5 m away (`action/movement.cpp:924-951`). The trail and formation data in
  `party.cpp` is kept and used for other things (recovery teleports, followers' facing,
  `ForceFollowObject`), but not by this action.
- **Suggested change:** head for the follower's own point (`Party::followPoint` or `formationSpot`
  by `creature.followSlot()`) with distance 0, as `FollowAction` (`action/movement.cpp:823`)
  already does for `ForceFollowObject`. The speed rule needs a per-walk speed factor, which
  `Creature::walkSpeed` and `runSpeed` do not take today. *Large.* Tests: `test/game/action.cpp`,
  `test/game/actionactor.cpp`, `test/game/partycontrol.cpp`.
- **Confidence:** high. *Wants a play check.*

### 9. Who notices first

- **Original:** the player's own character looks around every 0.2 s and everyone else every 4 s,
  whoever leads. (The separate rule that one creature sees a target outright stays with the
  creature being controlled, as in reone.)
- **reone:** gives the 0.2 s pass to the current leader (`object/area.cpp:4259`, `4270`), so with a
  companion leading the two intervals are swapped.
- **Suggested change:** in `Area::updatePerceptionPasses`, choose the interval by the player
  character (`_game.party().player()`), leaving the `controlled` test at `:4544` as it is. *Small.*
- **Confidence:** high.

### 10. A goal that cannot be reached

- **Original:** when no path is found, a creature acting on an order (not on a click) tests the
  straight line to the goal and walks to the farthest point along it that a direct walk reaches,
  found by halving the line. The order completes on arrival. Exactly when a wall on the line
  cancels this fallback was not pinned down.
- **reone:** the walk fails (`Creature::navigateTo`, `object/creature.cpp:10283-10292`;
  `pathfinder.cpp:640-702`).
- **Suggested change:** in the failed-plan branch of `navigateTo`, test the line with
  `Area::testDirectLine`, which already reports a `stopPoint`, and walk there. Missing today: a way
  to give a creature a path of plain points without a successful search (`setPathPoints` needs a
  path slot, which `createPath` claims only after `findPath` succeeds). *Medium.* Tests:
  `test/game/pathfinder.cpp`.
- **Confidence:** high.

### 11. A companion or scripted creature that jumps into a trigger

- **Original:** after any creature's jump (a scripted teleport), the game works out which triggers,
  encounters, door outlines and areas of effect hold the new point, and at once raises the entered
  event for each one newly entered and the left event for each one left. This holds for every
  creature, not only the leader.
- **reone:** `jumpToPositionFacing` (`action/doors.cpp:264-293`) updates encounters, areas of
  effect and door outlines (`updateSubAreaOccupancy`) but does not test triggers. The leader's
  triggers are caught on the next area update (`object/area.cpp:3740-3749`); any other creature
  enters a trigger only on its next walked step (`:3414`), so one that jumps onto trigger ground
  and stands there fires nothing.
- **Reach:** scripted jumps onto trigger ground (cutscene actors, companions); low.
- **Suggested change:** after the creature is placed, call the trigger test with the new position
  and no previous position. `Area::checkTriggersIntersection` (`object/area.cpp:3689`) is private:
  add a public wrapper beside `updateSubAreaOccupancy`. *Small.*
- **Confidence:** high.

### 12. A watched creature that disappears

- **Original:** when a creature is removed from its area (destroyed, or moved to another area),
  every creature there that perceived it is sent "inaudible" if it had heard it and "vanished" if
  it had seen it. A corpse that stays in the area is not removed, so nothing is sent for it.
- **reone:** forgets it silently (`object/area.cpp:4322-4330`). The two events are raised only
  while both creatures still exist (`:4635-4647`), and `dispatchPerceptionNotices` drops a notice
  whose target is no longer live (`:4483`).
- **Reach:** the stock AI script reads the vanished event.
- **Suggested change:** in `Area::detachObjectRuntime` (`object/area.cpp:1589`), for a creature,
  notify each observer whose perception holds it before the forget, and relax the live-target test
  in `dispatchPerceptionNotices` for these two events. *Medium.*
- **Confidence:** high.

### 13. Where a puppet stands on entering a module

- **Original:** at a safe spot within 10 m of its owner, with its owner's facing.
- **reone:** at the next formation place after the party, with the leader's facing
  (`object/area.cpp:3120-3128`, `3199-3203`; the placement is in `loadPartyMember`, `:2971-3002`).
- **Reach:** Bao-Dur's remote.
- **Suggested change:** in `Area::loadPartyMember` and `repositionPartyMember`, anchor a puppet on
  `Party::puppetOwner(creature)` (`party.cpp:1560-1579`), after the owner itself has been placed.
  *Small.* Tests: `test/game/entrylifecycle.cpp`, `test/game/rostermaterialization.cpp`.
- **Confidence:** high.

## C. Script engine and script routines

### 14. String comparison

- **Original:** the script machine's string equals and not-equals ignore letter case (ASCII
  letters).
- **reone:** compares exactly (`src/libs/script/virtualmachine.cpp:539`, `621`).
- **Reach:** 663 shipped scripts use the two opcodes.
- **Suggested change:** fold case in `executeEQUALSS` and `executeNEQUALSS`. *Small.* Tests:
  `test/script/virtualmachine.cpp`.
- **Confidence:** high.

### 15. Float division by a negative number gives a wrong result

- **reone:** `executeDIVIF` and `executeDIVFF` replace the divisor by the larger of 1e-5 and itself
  (`src/libs/script/virtualmachine.cpp:937`, `953`), so every negative divisor becomes +0.00001.
  `executeDIVFI` divides plainly.
- **Original:** divides normally; a division by zero stops the script with an error.
- **Reach:** 429 shipped scripts divide floats.
- **Suggested change:** divide by `right` as it is, and handle a zero divisor on its own. *Small.*
  Tests: `test/script/virtualmachine.cpp`.
- **Confidence:** high. A defect whatever the original does.

### 16. Float equality

- **Original:** exact.
- **reone:** `executeEQUALFF` tests within 1e-5 (`src/libs/script/virtualmachine.cpp:531`) while
  `executeNEQUALFF` is exact (`:613`), so `a == b` and `a != b` can both be true.
- **Suggested change:** use `left == right`. *Small.*
- **Confidence:** high; small reach.

### 17. IncrementGlobalNumber and DecrementGlobalNumber at the ends of the range

- **Original:** the result is clamped to 127 and -128.
- **reone:** leaves the value unchanged when the result would leave the range
  (`applyGlobalNumberDelta`, `script/routine/impl/main.cpp:7640-7650`). **The comment there and
  the tests in `test/game/globalnumber.cpp` say this is intended.**
- **Suggested change:** clamp and store. *Small.* The tests named would need rewriting.
- **Confidence:** high in this review, against reone's stated intent. *Wants a play check* first.

### 18. GetFirstObjectInArea and GetNextObjectInArea

- **Original:** walk the area's objects in ascending order of their X coordinate; among objects
  with the same X, the one added later comes first.
- **reone:** in the order they were added (`script/routine/impl/main.cpp:1181-1258`).
- **Reach:** 34 shipped scripts call the pair; one that stops at the first match can pick a
  different object.
- **Suggested change:** sort the collected ids by X in `GetFirstObjectInArea` before the first and
  rest are split; `GetNextObjectInArea` pops the stored list and needs no change. *Small.* No test
  exists for the two routines.
- **Confidence:** high.

### 19. GetSubString, GetStringRight and GetStringLeft with a count past the end

- **Original:** `GetSubString`: a count that runs past the end is cut at the end, and a negative
  count means "to the end" (the result is empty for an empty string, a start below 0 or past the
  end, or a count of 0). `GetStringRight` and `GetStringLeft`: a count longer than the string
  returns the whole string; a negative count returns nothing.
- **reone:** all three return an empty string when the count runs past the end
  (`script/routine/impl/main.cpp:900-918`, `854-867`, `869-881`). **The comment says the empty
  result is intended.**
- **Reach:** `GetSubString` has 824 call sites in 184 shipped scripts.
- **Suggested change:** clamp the count in the three routines. *Small.*
  `test/game/stringroutines.cpp` pins the present answer near `:116`.
- **Confidence:** medium, against reone's stated intent. *Wants a play check* first.

### 20. The swoop upgrade terminal does nothing

- **Original:** `ShowSwoopUpgradeScreen` opens the swoop upgrade bench (GUI `swoopup_p`): three
  slots filled from `swoopupgrade.2da`, each offering "none", the part fitted and the parts the
  party holds; OK stores the three values that `SWMG_GetSwoopUpgrade` reads. With the stock data no
  item matches a row of that table, so every slot offers only "none". `SetInputClass(n)` switches
  the input mode (0 ordinary play, 1 minigame, 2 GUI) and empties the input queue.
- **reone:** both routines throw "not implemented" and return
  (`script/routine/impl/main.cpp:7449-7452`, `8243-8251`), so the terminal (`k_ptar_swoopup`) opens
  nothing.
- **Suggested change:** a new screen over `Party::swoopUpgrades`
  (`include/reone/game/party.h:131`). *Large*, and of little use with stock data.
- **Confidence:** medium.

## D. Conversations and text

### 21. A conversation whose start has no passing line

- **Original:** when no start line passes its condition the conversation never starts, and only
  the dialogue's abort script runs. Once a conversation has begun, any ending runs the end script.
- **reone:** calls `finish()` with its defaults (`gui/conversation.cpp:401-402`; defaults at
  `include/reone/game/gui/conversation.h:388`), which runs the end script and the end-of-dialogue
  script of every creature and placeable in the area (`gui/conversation.cpp:596-607`), and never
  the abort script.
- **Reach:** 626 of 2,382 shipped dialogues have no unconditional start line; 61 of them carry an
  abort script.
- **Suggested change:** call `finish(true, /*aborted=*/true)` at `gui/conversation.cpp:402`; the
  abort branch already exists. *Small.* Tests: `test/game/conversation.cpp`.
- **Confidence:** high.

### 22. One-line barks

- **Original:** the line is spoken by the speaker of entry 0 of the dialogue's entry list, not of
  the start line that passed. A one-liner always runs the dialogue's end script and the owner's own
  end-of-dialogue script, even when the line has no text.
- **reone:** takes the speaker from the chosen entry (`currentEntrySpeaker`,
  `gui/conversation.cpp:1446-1452`; this differs in about five dialogues) and runs the two scripts
  only when the line has text (`:701-731`; 13 entries). **The comment at `:690-697` says the skip
  is intended.**
- **Suggested change:** in the one-liner branch of `Conversation::loadEntry` (`:687-740`), resolve
  the speaker from `_dialog->entries.front()` and move the two script calls out of the
  `if (!text.empty())` block. *Small.* Tests: `test/game/conversation.cpp` (`makeOneLinerDialog`).
- **Confidence:** medium; the script half goes against reone's stated intent. *Wants a play check.*

### 23. A bark's voice

- **Original:** the voice of a bark is played without a position: as loud from across the room as
  beside the speaker.
- **reone:** `Game::playBarkSound` plays it at the speaker's position (`game.cpp:10713-10719`).
- **Suggested change:** pass `std::nullopt` to `startBarkVoice`, as `Game::bark(int)` already does
  at `game.cpp:10701`. *Small.*
- **Confidence:** high.

### 24. Names

- **Original:** a creature's displayed name (the target label, the dialogue speaker) is its first
  name. The full name is used by the `<FullName>` token, for the pazaak player and on the party
  selection screen.
- **reone:** `Creature::setFirstAndLastName` joins first and last name into the one stored name
  (`object/creature.cpp:12139-12149`), shown wherever `name()` is used (`gui/selectoverlay.cpp:663`,
  the dialogue log), giving "Atton Rand" and "Sith Commando Sith Commando".
- **Suggested change:** store the first name alone as `_name`; `firstName()` and `lastName()`
  remain for the places that want the full name. *Small.*
- **Confidence:** high.

### 25. [mod support] Text written into a dialogue or item file

- **Original:** every localized text field first looks for text embedded in the file for the
  player's language and gender, and falls back to the string table only when there is none.
- **reone:** dialogue lines read the string reference only, and come out empty when it is -1 even
  if the file holds text (`src/libs/resource/provider/dialogs.cpp:115-119`; the embedded text is
  already parsed, as `dlg.Text.second`). Other fields go through `LocString`, which uses the
  embedded text only when the reference is -1 (`include/reone/resource/strings.h:95-96`).
- **Reach:** no stock dialogue is affected. With TSLRCM's module files, 461 lines in 78 dialogues
  come out empty (the HK factory terminals, Kreia in the crystal cave, Grenn and others). Two stock
  items (`a_light_x02`, `a_light_x09`) show the string table's description instead of the written
  one.
- **Suggested change:** in `getEntryReply`, use `dlg.Text.second` when it is not empty. *Small.*
  For items, prefer a non-empty embedded text in the `LocString` constructor, or in
  `Item::deserialize` alone (`object/item.cpp:198-202`) to limit the reach. *Medium.* Note that
  reone keeps only the first embedded substring (`src/libs/resource/format/gffreader.cpp:114-120`),
  not the one for the language. Tests: `test/resource/provider/dialogs.cpp`,
  `test/resource/strings.cpp`.
- **Confidence:** high for dialogues, medium for items.

### 26. After a conversation

- **Original:** a party member taking part has its position and facing saved when the conversation
  starts. When it ends, a member that has not moved is turned back to the saved facing.
- **reone:** `DialogGUI::turnToward` turns the participants (`gui/dialog.cpp:552-586`) and nothing
  turns them back (`DialogGUI::onFinish`, `gui/dialog.cpp:1083-1105`).
- **Suggested change:** remember each turned party member's position and facing in `turnToward`,
  and restore the facing in `onFinish` when the position is unchanged. *Medium.*
- **Confidence:** medium.

## E. World, saving and loading

### 27. Holograms are drawn as solid people

- **Original:** a creature whose template sets `Hologram` is drawn as a hologram.
- **reone:** nothing reads the field.
- **Reach:** 144 template entries set it (Goto's hologram, the Peragus log recordings, Atris,
  Bastila's recording).
- **Suggested change:** read the flag in `Creature::deserializeAll` beside `WillNotRender`, apply
  it in `finalizeModel` (`object/creature.cpp:11475`) and write it in `writeCreature`
  (`modulesnapshot.cpp`). The look needs a new style in `src/libs/scene/node/mesh.cpp`; this review
  did not establish the original's exact look. *Medium to large.*
- **Confidence:** high.

### 28. No screen shake

- **Original:** `visualeffects.2da` has the columns `ShakeType`, `ShakeDelay` and `ShakeDuration`.
  Type 2 shakes the camera after the delay and for the duration, in seconds: small random yaw and
  pitch kicks, up to about 0.7 degrees, fading out. In the stock table only row 6002, the screen
  shake effect (duration 1), uses it.
- **reone:** does not read the columns (`visualeffects.cpp:37-76`), and the cameras have no shake.
- **Reach:** 19 shipped scripts apply the screen shake effect.
- **Suggested change:** read the three columns into `VisualEffectDesc`, and give the camera classes
  a timed offset that the effect starts. *Medium.*
- **Confidence:** high.

### 29. Ambient sounds sit too high, and some play at a random pitch

- **Original:** does not read a sound template's `Elevation`. A template with no `FixedVariance`
  field takes 1.0, and a fixed variance takes precedence over `PitchVariation`, so such a sound
  plays at its recorded pitch.
- **reone:** raises each sound by its `Elevation` (`object/sound.cpp:107`, `360`), and defaults the
  fixed variance to 0, so `nextPitch` draws a random pitch whenever `PitchVariation` is above 0
  (`object/sound.cpp:191-196`).
- **Reach:** all 2,701 shipped sound templates carry `Elevation` (0.5 to 5 m) and none carries
  `FixedVariance`; about 776 of them have a `PitchVariation` above 0.
- **Suggested change:** drop the `Elevation` translate, and default the fixed variance to 1.0 when
  the field is absent. *Small.* Tests: `test/game/soundobject.cpp`.
- **Confidence:** high.

### 30. Saber contact sparks and footstep effects

- **Original:** when an animation fires its "Contact" event, the creature plays visual effect 4011
  at its model's `LightSaberHook` node. Footsteps while walking or running raise a dust puff on
  dirt (`fx_step_dust`), a splash on water, puddles, swamp and mud (`fx_step_splash`), and leaves
  (`fx_step_leaf`).
- **reone:** shows sparks from the swing's "hit" event (`presentSwingSparks`,
  `object/creature.cpp:1789`), but has no handler for "contact" (`Creature::onEventSignalled`,
  `object/creature.cpp:9742-9815`) and no footstep effect.
- **Reach:** 575 "contact" events in 67 shipped defend and parry clips.
- **Suggested change:** add a "contact" branch that calls `Area::presentHitSpark` at the blade
  node; in the "snd_footstep" branch, which already finds the surface, present the effect for that
  surface. *Medium.*
- **Confidence:** high for the contact sparks, medium for the footsteps.

### 31. Doors

- **Original:** a lock blasted open by a mine opens through the ordinary path, which runs the
  door's open script. A linked door that is destroyed stays as an object: only its blocking is
  removed, and it is marked destroyed.
- **reone:** the mine path calls `open()` without `onOpen` (`Door::updateMineBlast`,
  `object/door.cpp:1094-1114`); a destroyed door is removed whole (`Module::deliverDestruction`,
  `object/module.cpp:1399-1443`).
- **Suggested change:** call `onOpen(blast->setter)` after `open()`. *Small.* Give
  `deliverDestruction` a door branch that calls `enterDestroyedState()` (`object/door.cpp:966`)
  in place of `destroyObject`. *Medium.*
- **Confidence:** medium.

### 32. Journal

- **Original:** one chosen sort (by date, by name or by planet) is kept and saved with the game;
  entries with the same date sort earliest first.
- **reone:** keeps the chosen sort in the menu object only
  (`include/reone/game/gui/ingame/journal.h:120`; the save writes plot, state, date and time,
  `savewidesnapshot.cpp:389-398`), and sorts latest first (`gui/ingame/journal.cpp:275-282`).
- **Suggested change:** move the chosen sort into the journal model, save it beside `JNL_Entries`
  and restore it in `Game::deserializeJournal`; flip the tiebreak. The saved field's name was not
  established. *Medium.* Tests: `test/game/journal.cpp`, `test/game/savewidesnapshot.cpp`.
- **Confidence:** high.

### 33. Loading

- **Original:** shows the loading screen and starts a module's load movies over it, shows a hint,
  and moves the bar through many stages.
- **reone:** plays the movies first and opens the loading screen afterwards (`game.cpp:6057-6122`,
  `6931-6951`); blanks the hint label and never sets it (`gui/loadscreen.cpp:44-50`); sets the bar
  to 0, 50 and 100 only (`game.cpp:6937`, `2441`, `2565`).
- **Suggested change:** call `setProgress` at each `endPhase(...)` of the load (`game.cpp:2438`,
  `2485`, `2560`). *Small.* Set `LBL_HINT` from the hint table (not identified in this review).
  *Small.* Start the load while the movie plays. *Large.*
- **Confidence:** medium.

### 34. Finished games

- **Original:** the moment a script queues either ending movie (`malmov12`, `malmov14`), the game
  adds 1 to its completed-games record, writes the new value into the global `GBL_GAME_COMPLETE`
  and saves the options. The end dialogue queues the movie before its script reads the global.
- **reone:** raises its record only from that global, when the player leaves to the main menu
  (`game.cpp:6980-6992`); nothing is tied to queuing a movie. By this review the two counts part
  from the second finished game on.
- **Suggested change:** in `Game::queueMovie`, on either name, add 1 to
  `_options.game.gameCompleted`, set the global through `tellGameCompleted()` and save. *Small.*
  Tests: `test/game/mainmenu.cpp`.
- **Confidence:** medium. *Wants a play check.*

### 35. Weather across a save

- **Original:** an area's saved state carries `CurrentWeather` and `WeatherStarted` (two bytes),
  restored when a saved game is loaded.
- **reone:** rolls the weather itself every 300 s (`Area::updateWeather`,
  `object/area.cpp:855-886`) but saves neither the state nor the timer, so it is rolled anew after
  a load.
- **Suggested change:** write the two fields in `ModuleSnapshotBuilder::buildGit` and read them
  back with the area's other saved properties. *Medium.* Tests: `test/game/modulesnapshot.cpp`.
- **Confidence:** medium; small.

### 36. Autosave with the whole party down

- **Original:** a script's autosave request is carried out only if at least one party member has
  more than 1 hit point; otherwise it is dropped silently.
- **reone:** `Game::saveEligibility` has no hit-point test (`savegame.cpp:223-237`).
- **Reach:** rare.
- **Suggested change:** refuse an autosave in `saveEligibility` when no party member has more than
  1 hit point. *Small.* Tests: `test/game/savegame.cpp`.
- **Confidence:** medium.

## F. Controls

### 37. Default keys that do nothing

- **Original:** the stock `keymap.2da` binds, in ordinary play: U Equipment, I Inventory, P
  Character, K Skills and Feats, J Journal, L Messages, M Map, O Options; Escape the game menu; V
  Solo Mode; T tooltips; H switch weapons; F4 quick save and F5 quick load.
- **reone:** binds F4 (`game.cpp:1840-1843`) and, since `09842d299`, 1 to 7. U, I, P, K, J, L, M, O
  and Escape only hurry the death scene or leave free look (`game.cpp:4177-4262`); V and T are
  developer chords; H is unbound; F5 toggles the profiler (`src/apps/engine/profiler.cpp:64`), and
  there is no quick load.
- **Suggested change:** in `Game::handleKeyDown`, when in play with no conversation or popup up,
  open the matching in-game menu tab (`Game::consoleOpenMenu`, `game.cpp:11165`, already opens each
  by name); H calls `swapWeaponSets`, V `showSoloModeQuery(false)`; add a `requestQuickLoad` beside
  `requestQuickSave` and move the profiler off F5. Adding them as `Keybind` members of
  `KeybindOptions` keeps them rebindable. *Medium* for the menu keys, *small* each for the rest.
  Tests: `test/game/hudinput.cpp`.
- **Confidence:** high.

### 38. World clicks act on the press

- **Original:** a click on an object, or on a target menu entry, acts when the button is released.
- **reone:** acts on the press (`Module::handleMouseButtonDown`, `object/module.cpp:623-659`;
  `SelectionOverlay::handleMouseButtonDown`, `gui/selectoverlay.cpp:333`). GUI buttons already act
  on release, and the first click on an object selects it, as in the original.
- **Suggested change:** remember the pressed object or column, and act in a `MouseButtonUp` case
  when the release is on the same one. *Medium.* Tests: `test/game/hudinput.cpp`.
- **Confidence:** medium; small.

### 39. Message boxes ignore Escape

- **Original:** Escape answers a message box: Cancel where the box offers it, OK otherwise.
- **reone:** the popup takes every input event (`game.cpp:1346-1356`) and has no key handler
  (`gui/confirmpopup.cpp`). `ConfirmPopup::close()` (`gui/confirmpopup.cpp:509`) already does the
  right thing, but no key calls it.
- **Suggested change:** in the popup branch of `Game::handleInput`, call `popup->close()` on a
  non-repeat Escape. *Small.*
- **Confidence:** medium.

### 40. Skipping a movie

- **Original:** four input events end a movie early. Which keys and buttons they are was not
  established in this review.
- **reone:** only a left button press skips (`Game::handleMouseButtonDown`, `game.cpp:1938-1954`);
  no key does.
- **Suggested change:** also call `_movie->finish()` from `Game::handleKeyDown` when
  `_movieSkippable`, for the keys a play check finds (Escape is the likely one). *Small.*
- **Confidence:** medium. *Wants a play check* for the keys.

### 41. Key Mapping

- **Original:** the options screen's Key Mapping page rebinds the actions of `keymap.2da`.
- **reone:** `BTN_KEYMAP` has no handler (`gui/ingame/options.cpp:377` is its only mention). reone
  has 22 bindable actions of its own, saved in `reone.cfg` (`menupresentation.cpp:105-128`,
  `421-446`), and reads `keymap.2da` only to name keys in text.
- **Suggested change:** a Key Mapping page opened from `BTN_KEYMAP` that lists the binds and takes
  the next key press. *Large.* Tests: `test/game/options.cpp`.
- **Confidence:** high.

## G. HUD and screens

### 42. The status summary does not pause play

- **Original:** the game is paused while the summary is open, by the same hold the automatic
  pauses use; closing it releases the pause unless the game was paused before it opened.
- **reone:** only steering stops (`gui/hud.cpp:975-977`). The summary is neither a pause
  (`Game::holdsWorld`, `game.cpp:574-576`) nor a modal panel (`hasModalPanel`,
  `game.cpp:4027-4051`), so enemies act behind it.
- **Suggested change:** hold the world while the summary is visible (a pause reason set in
  `presentPending` and released in `StatusSummary::acknowledge`, `gui/statussummary.cpp:195`), and
  count it in `hasModalPanel()`. *Medium.* Tests: `test/game/statussummary.cpp`.
- **Confidence:** high. *Wants a play check.*

### 43. Clicking the minimap

- **Original:** opens the map.
- **reone:** `BTN_MINIMAP` is shown and has no click handler (`gui/hud.cpp:1114`).
- **Suggested change:** give it the handler `BTN_MAP` has at `gui/hud.cpp:466`. *Small.*
- **Confidence:** medium.

### 44. Target menu

- **Original:** a hostile creature's first column lists feats and then Attack. The grenade column
  lists grenades, and rockets only while a launcher is worn, in inventory order. The title shows
  the hovered action's name.
- **reone:** pushes Attack first (`Module::getContextActions`, `object/module.cpp:1691-1721`). The
  column lists every item whose power is hostile, rockets without a launcher and droid devices
  included (11 and 19 stock items), in pointer order, because `ItemAttributes::_attackingSpells` is
  a map keyed by `shared_ptr` (`include/reone/game/d20/itemattributes.h:35`;
  `object/module.cpp:1725`, `1796`). `SelectionOverlay::titleText` never shows the hovered action
  (`gui/selectoverlay.cpp:675-686`).
- **Suggested change:** move the Attack push after the feat chains; keep the item list in
  inventory order and skip a rocket unless the leader wears a launcher (the test exists as
  `wearsWristLauncher`, `castspell.cpp:96`, a file-local function today); return the hovered
  entry's name from `titleText`. *Medium.* Tests: `test/game/hudinput.cpp`.
- **Confidence:** high for the grenade column, medium for the rest.

### 45. Target reticle

- **Original:** in combat the selected creature's reticle pulses, over half a second. A target
  near the screen's edge or behind the camera is marked by a 32-pixel arrow at the margin, turned
  toward it. The reticle is sized by distance: 64 pixels within 5 m, shrinking to 16 at 30 m for a
  creature and to 32 at 10 m for anything else.
- **reone:** applies that distance sizing to the hover reticle (`hoverReticleSize`,
  `gui/selectoverlay.cpp:99-113`) and draws the selected target's reticle at its texture's size,
  with no pulse (`gui/selectoverlay.cpp:608-620`). An off-screen target is simply not drawn, and
  the HUD's `LBL_ARROW` is hidden (`gui/hud.cpp:418`).
- **Suggested change:** show `LBL_ARROW` on the `LBL_ARROW_MARGIN` rectangle for an off-screen
  selected target, and pulse the selected reticle in combat (`pulsingAlpha` exists for the
  minimap). This review read the distance sizing as the selected target's; that *wants a play
  check* before the sizing is moved. *Medium.*
- **Confidence:** medium.

### 46. Floating numbers

- **Original:** drawn with a black outline, at the game's own size.
- **reone:** draws no outline (#703 proposes one), and `floatingtext.cpp:215` applies the KOTOR I
  size factor (`kK1CombatTextScale`, 2.0) without testing the game, so the numbers are doubled in
  KOTOR II as well; the constant's other users apply it for KOTOR I only.
- **Suggested change:** use `_game.isTSL() ? 1.0f : kK1CombatTextScale`, as
  `gui/selectoverlay.cpp:691` does. *Small.*
- **Confidence:** medium.

### 47. Party portraits

- **Original:** a member with no Force shows an empty Force bar; the vitality bar is tinted while
  the member is poisoned; a click on a fallen member's portrait steps to the next standing member.
- **reone:** hides the Force bar (`gui/hud.cpp:1061`), has no tint (`gui/hud.cpp:1053-1058`), and
  a click on a fallen member does nothing (`selectMember`, `gui/hud.cpp:517-534`).
- **Suggested change:** show the bar at 0; swap the vitality bar's fill while
  `member->isPoisoned()`, as `SelectionOverlay::renderHealthBar` does
  (`gui/selectoverlay.cpp:810-815`); call `Party::selectNextStandingMember()` for a fallen member.
  *Small* each. Tests: `test/game/hudinput.cpp`.
- **Confidence:** medium.

### 48. Feedback lines that never appear

- **Original shows and reone does not:** Journal Updated (reone shows a status summary row
  instead, `game.cpp:1117-1123`); a party member leaving; no line of sight for a power or a use
  (the attack's line exists, `attack.cpp:3264`); talk target busy; no feat uses left; the weapon
  proficiency refusal (`equipmentRefusalFeedback` has no Proficiency case,
  `equipmentrules.cpp:111-132`); experience lost (`Party::awardXP` returns early for a loss,
  `party.cpp:957-960`); "Closing to attack range" while a character walks to use a power
  (`action/castspell.cpp:168`); the refusal of an attack order on a friend (`combat.cpp:1459`).
- **Suggested change:** one `addFeedbackMessage` call at each point. The string for each has to be
  found in `dialog.tlk`; this review did not list them. *Medium* in all.
- **Confidence:** medium.

### 49. Inventory and equipment

- **Original:** grenades, rockets and kits are listed under Misc; hovering an item on the
  equipment screen equips it at once and Cancel reverts; the equipment screen's Defense includes
  the Wisdom bonus of Battle Precognition.
- **reone:** any item with an activate power is under Useable
  (`gui/ingame/itembacking.cpp:154-290`); equips on the button or a double click, with no preview
  (`gui/ingame/equip.cpp:171-173`, `225-227`); the equipment screen's Defense uses `getDefense()`
  (`gui/ingame/itembacking.cpp:719`), while the character sheet's `sheetDefense()` includes the
  bonus.
- **Suggested change:** `subject->sheetDefense()` at `gui/ingame/itembacking.cpp:719`. *Small.* An
  item-type test ahead of the activate-power test in the filters. *Small.* A hover preview that
  remembers the prior equipment. *Medium.*
- **Confidence:** high for the Defense figure, medium for the rest.

### 50. Party selection

- **Original:** shows the hovered companion's name, level and class and a 3D model; a click on a
  portrait toggles the pick.
- **reone:** binds `LBL_NPC_NAME`, `LBL_NPC_LEVEL` and `LBL_3D` and never fills them; a click only
  selects, and Accept adds or removes (`gui/partyselect.cpp:436-444`, `364-385`); on a forced-party
  screen it also preselects the current members (`gui/partyselect.cpp:203-222`).
- **Suggested change:** a hover handler on each `BTN_NPC*` that fills the three controls from the
  companion's creature; make `onNpcButtonClick` run the add or remove logic directly. *Medium.*
  Tests: `test/game/partyselection.cpp`.
- **Confidence:** high for the hover panel, medium for the click.

### 51. "Hide InGame GUI" does nothing

- **Original:** hides the eight quick menu buttons (equipment, inventory, character, abilities,
  messages, journal, map, options) and their background.
- **reone:** stores the option, and nothing reads it (`gui/ingame/options.cpp:299`;
  `hideInGameGui`, `include/reone/game/menupresentation.h:98`).
- **Suggested change:** hide those buttons in the HUD while the option is on. *Small.* Tests:
  `test/game/options.cpp`.
- **Confidence:** medium.

## H. Minigames

### 52. Pazaak

- **Original:** the sign switch is offered on plus-or-minus cards, on the Tiebreaker and on the
  Value Change card. A standing player's cards on the table are tinted grey, and the hand is
  tinted grey when it is not the player's turn. With fewer than ten cards owned, the side deck
  screen still opens, with empty slots, and Accept answers "You must select ten cards to form your
  side deck before the match can begin." (string 38630).
- **reone:** shows the switch only for plus-or-minus cards (`gui/pazaak.cpp:969-970`), so a
  Tiebreaker can only be played as +1, though the rules layer already allows its sign choice
  (`include/reone/game/pazaak.h:76-92`). (The Value Change card's own four-value button reaches the
  same values as the original's two controls.) A card that cannot be played is disabled, but not
  drawn differently. With fewer than ten cards the game logs an error and opens nothing
  (`game.cpp:9521-9523`).
- **Suggested change:** test `definition->isSignSelectable()` at `gui/pazaak.cpp:969`. *Small.*
  Tint a disabled card in `setCardFace`. *Small.* Open the setup screen with what the player owns,
  and show the message on Accept. *Medium.* Tests: `test/game/pazaak.cpp`,
  `test/game/pazaaksession.cpp`.
- **Confidence:** high for the Tiebreaker, medium for the rest.

### 53. Swoop racing and the turret

- **Original:** `SWMG_PlayerApplyForce(x, y, z)` sets the bike's sideways motion from x and its
  vertical speed from z; y is ignored. The Onderon race's pads use it. Turret mouse aim: each
  frame's step is (pixels moved / 20, limited to -1..1) x the area's `MovementPerSec` x the frame
  time, in degrees. At 60 frames a second that is 0.0625 degrees a pixel on Peragus (75) and 0.125
  on Dxun and Onderon (150).
- **reone:** the routine is a stub, by its own comment
  (`script/routine/impl/minigame.cpp:2093-2101`). The turret turns pi/4000 radians (0.045 degrees)
  a pixel, the first-person camera's constant (`turret.cpp:88-90`, `2138-2160`).
- **Suggested change:** feed the push into the session's lateral velocity (`_lateralVelocity`,
  `include/reone/game/minigame.h:645`). *Medium.* Scale the turret's per-pixel angle by the area's
  `MovementPerSec`. *Small.* Tests: `test/game/swooprace.cpp`, `test/game/turret.cpp`.
- **Confidence:** medium.

## J. For the maintainers' judgment

These differ from the original, but the original's behaviour may not be worth copying, or reone's
is deliberate.

- **Orders whose walk fails.** *Original:* when a walk finds no path, the creature waits 2 to 4 s
  (0.1 s for the controlled character) and the order asks for the walk again; when a walk ends
  short of its use range, the order puts the walk back after 0.3 s. Orders that approach an object
  (move to object, open, close, use) repeat this without a limit, until the actor or target is gone
  or dead, the queue is cleared or the action is cancelled. Whether pick up, drop and talk do the
  same was not established. *reone:* completes or gives up at once (`action/movement.cpp:207-213`,
  `507-512`; `action/doors.cpp:312-318`, `368-372`, `415-420`, `481-488`;
  `action/items.cpp:263-325`; `action/conversation.cpp:95-110`), on purpose: the comments at
  `action/movement.cpp:200-224` say an impossible order must not hold a queue. The cost is that an
  order blocked for a moment is lost where the original would try again. If wanted: one shared
  helper that, on `navigationFailed()`, queues a `WaitAction` in front of the action
  (`addActionBefore`, as `action/doors.cpp:325` does) in place of `complete()`. *Medium.*
- **Global variables that are not in `globalcat.2da`.** The original ignores them: a set stores
  nothing and a get returns 0. reone stores any name (`game.cpp:6291-6294`, `6848-6851`) and never
  reads the table. Shipped scripts use names the table lacks, some both set and read:
  `301NAR_Geeda_Dantooin(e)`, `301NAR_Geeda_Dxun`, `800dro_padawan_32`, `_33`,
  `102PER_Atton_Com3`, `302_AngryExchangeThugs`; and set only: `000_RareItemChange`,
  `000_RandomItemChance`, `203tel_cs_priority`, `601dan_jorran`, `squad`. reone does what the
  script authors meant; the original plays as if they were always 0.
- **Clearing the action queue from a script.** In the original, `ClearAllActions` and
  `CancelCombat` end an attack in mid-swing. In reone a locked attack stays queued
  (`script/routine/impl/main.cpp:311-315`, `771-778`; `Creature::cancelCombat`,
  `object/creature.cpp:7651-7661`; `object.cpp:1040-1080`), and the comment in `cancelCombat` says
  so on purpose. The change would be `clearAllActions(true)` in the two places; the work is making
  an interrupted swing end cleanly.
- **The original's own slips, which reone does not copy:** unequipping an item with two or more
  save or deflection properties leaves half of their effects on the wearer; a piercing damage bonus
  is filed under slashing (and three more such pairs); a timed item use can return up to five
  minutes late after a day of play.
