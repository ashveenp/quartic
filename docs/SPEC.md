# QUARTIC: specification (draft 0.1)

Draft. Written in the scaffold session from Ashveen's one-paragraph brief. Everything under "Open questions" is undecided.

## What it is

A generative, improvisational electronic quartet in a box. Four players, each with its own sound and its own
personality: drums, bass, keys, melodist. They are not a sequencer playing back fixed patterns. Each player listens
to the others (what was just played, how dense it is, who is leading) and decides what to do next.

The model for the interaction is the ECM label's small groups: space left on purpose, call and response, a player
dropping out so another can speak, slow-building shared tension, nobody steamrolling. The sound is not jazz-acoustic:
it is ambient and IDM, meaning soft pads and long reverbs, glitchy and detailed percussion, warm sub bass, odd
meters and textures that shift.

The idea in one sentence: you do not program a song, you set a room and listen to four players find a piece in it.

## Platform and licence

Same as Pirogue: M-VAVE FM-1, fm1-base, GPL-3.0-only, all sound synthesized, no samples in v1, render works on one core and two, save only on SAVE.

## Design principles (draft)

1. The players matter more than the patterns. State and listening come first, note data second.
2. Space is a feature. Silence, sparseness and dropping out are normal and must be easy to get.
3. Always musical. Random choices are constrained by scale, meter, register and what the others are doing, so nothing is ever "wrong".
4. Repeatable when wanted. A seed (a number that fixes the random choices) lets a good performance be replayed or varied.
5. Few controls with large effects, described in musical terms.

## Players (draft, to be settled)

- Drums: soft, detailed, glitchy percussion; texture over groove; ghost notes, brushed hats, subtle kick. Pirogue's DUST drum sounds are a candidate to port (GPL, same author).
- Bass: warm, low, slow; roots and long notes, sometimes a pedal tone; leaves room.
- Keys: harmony and colour; sustained voicings, slow chord changes, sparse stabs.
- Melodist: lead line, phrases with breaths; answers the others; also the player the physical keys might control.

## Interplay model (draft)

Each player has: a mood (sparse to busy), a role at the moment (lead, support, comp, rest), and a short memory of what the others just did. Every bar or half-bar each player picks its next move from rules and weighted dice. Examples of rules: when the melodist rests, keys may step forward; if drums get busy, bass thins out; after a long dense stretch, everyone drops to near silence for a bar; two players may echo one phrase.

## Decisions (milestone 0)

1. **The human's role (decided 2026-12-15).** Conductor is primary: you steer the quartet with a few large gestures and never choose notes. Examples: more space (everyone thins out), build (tension rises slowly over a minute or two), melodist take it / step back, hush (a near-silent bar, only a pad or one bass note left). Rule-setter is secondary and lives on a setup screen visited before performing: key and mode, tempo range, seed. Ensemble member (you play the melodist on the keys) is parked for a later milestone, possibly as a mode where the melodist is muted and the keys play through to you.

2. **Sound, and the four-knob rule (partly decided 2026-12-15).** No AGE, and no single big ROOM knob. Quartic has a ROOM screen, reached with the GLO button, that holds four parameters (reverb is one of them) describing the room the quartet plays in. General design principle, the quadratic archetype: every screen has exactly four knob parameters, one per knob K1 to K4. **Decided names (2026-12-15):** the four ROOM parameters, all shown as plain numbers: K1 ROOM (the reverb: from a small room with a short tail to a cathedral), K2 DISTANCE (how far back the quartet sits: close and dry to washed and soft), K3 MATTER (what the walls are made of: bright stone and glass to wool and curtains, so the highs fade and the room warms), K4 ORBIT (how the four players are spread across the stereo field: huddled in the middle to circling wide). An echo effect, if wanted, gets its own four-knob screen under the FX button.

3. **Time (decided 2026-12-15).** Meters 4 and 6 first; odd meters (5, 7, 9) in a later milestone. Tempo is set on the setup screen, with a slight slow drift of a few BPM on top. Looseness differs by player: the drums keep a fairly steady grid (glitchy percussion needs one to be glitchy against), bass and keys sit slightly behind or ahead of it by different amounts, and the melodist is the loosest. The pulse can dissolve into free time (drums drop out for a bar or two) on the conductor's space and hush gestures, then re-form.

4. **Harmony (decided 2026-12-15).** Modal and ambiguous, not chromatic. Modes to start: Dorian, Lydian, Aeolian, Phrygian. Keys play open voicings (3 or 4 notes, built from fourths and fifths, so they do not announce major or minor) and change only every several bars, often by one note moving a step. Bass mostly holds the root or a pedal tone. Ashveen picks the key and mode on the setup screen; the quartet generates the chord order, the melodist's phrases and the bass moves inside it. The conductor's build gesture may briefly borrow one note from outside the mode and then resolve it; nowhere else.

5. **Form (decided 2026-12-15).** The quartet follows a slow arc of 10 module types, 160 bars in all, which is 8 minutes at the default tempo of 80 BPM in 4/4 (a bar lasts 3 seconds). Module lengths are defined in bars, so tempo and meter change the real length; a LENGTH knob (screen to be settled) scales the cycle. Each module has one natural successor, so the default progression is the chain of successors, starting from OPEN and looping back to it.

| Module | What happens | Bars | Natural next |
|---|---|---|---|
| OPEN | Two players feel out the mode: a pad, a single bass note, maybe a few ghost taps. No beat yet. | 16 | THEME |
| THEME | The melodist states a short motif (2 to 4 bars) and the quartet remembers it. Others support lightly. | 16 | VARIATION |
| VARIATION | The motif comes back changed: shifted in rhythm, moved to another register, or played by a different player. | 16 | CALL & RESPONSE |
| CALL & RESPONSE | Phrases pass between players in 2-bar exchanges; one asks, another answers, sometimes a third echoes. | 24 | FEATURE |
| FEATURE | One player steps forward, the other three accompany; it rotates through drums, bass, keys and melodist. | 24 | SWELL |
| SWELL | Everyone gets busier and louder; the borrowed note appears; ends in the peak (around bar 112, about 5.6 minutes). | 16 | STROLL |
| STROLL | The release after the peak: loose, light, nobody leading, walking bass, brushed percussion. | 16 | HUSH |
| HUSH | Near silence and free time; the pulse dissolves, only a pad or a single note remains. | 8 | REPRISE |
| REPRISE | The theme returns, with everything that has happened since sitting behind it. | 16 | DRIFT |
| DRIFT | Players drop out one by one and the room takes over. | 8 | OPEN |

**The conductor and modules.** When Ashveen asks for a module, the current one finishes its phrase (the next 4-bar boundary), the requested one plays at its default length, and the quartet then follows that module's natural successor; it does not rejoin the default progression where it left off. Gestures map onto modules: build requests SWELL, hush requests HUSH, melodist take it requests a FEATURE for the melodist. More space is not a module: it lowers the density of whatever is playing.

**To do later (not milestone 1):** some successors get probabilities, so the quartet sometimes takes a different branch (for example CALL & RESPONSE sometimes going to STROLL). Fixed successors first; dice once the basics work. Also to test: how the default progression fares with more ambient and IDM material, since the module names and shape lean jazz-like. The module names and the progression are working names and order, open to revision after listening.

6. **Memory (decided 2026-12-15).** SAVE stores a "room" in one of a handful of slots (probably 8; confirm in milestone 1 once the memory the base gives us is known): key, mode, tempo and meter, the four ROOM knobs (ROOM, DISTANCE, MATTER, ORBIT) and the settings of the other four-knob screens, each player's personality settings, the cycle LENGTH, and a seed. Saving happens only on SAVE, never on knob turns. Loading a room and pressing PLAY starts the quartet from OPEN with the same character; with the conductor's hands off, the same seed gives the same performance, and with gestures the performance diverges from the first gesture. The seed is visible and editable on screen. The default seed 0000-0000 means "roll a new random seed when PLAY is pressed" (the rolled seed is then shown, so a performance worth keeping can be saved with its seed). Performances are not stored in v1. A later option: save the seed together with the list of conductor gestures and when they happened (a few dozen numbers), which replays an exact performance.

7. **Porting (decided 2026-12-15).** Nothing is ported from Pirogue now: Pirogue is also at the scaffold stage (its `app.c` is still the template; drum voices, effects and mixing exist only as plans in its SPEC). Quartic's voices come from Felucca (github.com/hugelton/Felucca, GPL-3.0-only), as Pirogue's do, but tuned differently: Pirogue is soft, dull, heavy and worn; Quartic's drums are crisp, small and detailed (audible ghost notes, glitch), and bass, keys and melodist are warm and clean. Reverb is the piece to plan around, because the ROOM screen rests on it and it is the most expensive effect: a feedback delay network (short echoes feeding each other) at a reduced rate, with DISTANCE, MATTER and ORBIT on top. Quartic and Pirogue should share one reverb. Quartic will probably reach sound first, so Pirogue will likely borrow from Quartic; check with Ashveen before copying code between the two. Every ported file keeps its original header and gets a line in `LICENSING.md`. Each voice must be cheap enough for the render to work on one core and on two. Placement: drums in milestone 2 (with a simple early reverb so the quartet is heard in a room from the start), the full ROOM reverb in milestone 4.

## Open questions for milestone 0

1. ~~What does the human control?~~ Decided, see above.
2. ~~Sound and the AGE idea~~ Decided, see above (the ROOM screen).
3. ~~Time~~ Decided, see above.
4. ~~Harmony~~ Decided, see above.
5. ~~Form~~ Decided, see above.
6. ~~Memory~~ Decided, see above.
7. ~~Porting~~ Decided, see above.
8. Screens: what the 4 players' state looks like on the FM-1's display.

## Milestones (draft)

0. Spec: answer the open questions, plan milestone 1.
1. Skeleton: renamed app, screens drawn, one voice playing from the keys, controls wired to something visible.
2. Four voices: drums, bass, keys and melodist each make sound, with fixed test patterns.
3. Listening: the players' state and the interplay rules; the first piece that evolves on its own.
4. Character: personalities, form, ambient and IDM texture, effects.
5. Controls and saving: the human's role, seed, SAVE.
6. Polish: manual, screen reader words, site.

Each milestone ends with the emulator published and Ashveen listening.
