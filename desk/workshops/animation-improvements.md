# Animation workshop: make every move shine

[Open the interactive workshop in Rogue Desk](http://127.0.0.1:8765/workshops/animation-improvements-that-really-shine) · [Open the roadmap card](http://127.0.0.1:8765/#roadmap/item/animation-improvements-that-really-shine)

Compare four original move clips, try half speed and choose how the animations should feel. The seven questions save as you go. **Only record** sends your decisions to the card. **Read and build** asks the selected agent to begin work.

**Goal:** make Rogue Mercenaries' moves feel deliberate, readable, characterful and satisfying, while keeping the game's familiar RE5 rhythm. This is a design document with ideas and a recommended first step. It does not choose a character or change any animation yet.

## What we already have

The project has a solid base for animation work:

- `scripts/motion_sheet.py` makes contact sheets from the game's motion lists.
- `scripts/move_clip.py` renders a move on the character's real model, with the original list, motion name, frame range, model fit and foot reach recorded beside the clip.
- The optional RE5 Animation Workbench can edit motion frames, attack timing, hitboxes, cameras and sound assignments.
- The runtime motion-edit loader accepts validated motion-list edits from the mod folder and checks that an edit still matches the game's source list.
- Stage-clear poses already wait for players to settle, then play the chosen pose with a timeout so the tally cannot hang.

That means the strongest next gain is not a blind animation swap. It is a tight loop: **pick a move → preview it on the real rig → line up contact and gameplay → try it in game → check it online**.

## My design direction

### 1. Give each move a clear shape

The player should understand the move from its silhouette and timing before the hit lands. Keep the anticipation short enough to stay responsive, make the contact pose easy to read, and give the character a clean recovery back to control.

For a signature melee or skill move, tune these beats together:

1. **Tell:** a compact wind-up that shows where the attack is going.
2. **Commit:** the body and weapon travel through one clear path.
3. **Contact:** the hitbox, sound and impact effect agree on the same moment.
4. **Recover:** the character returns to a usable stance without a visible snap.

The feel should come from timing, silhouette and contact. Keep camera shake, flashes and trails restrained so the move stays readable in a crowded arena.

### 2. Make the character own the move

Borrowed motions are useful prototypes, but the final move should fit the character's proportions, weapon, personality and role. A move that looks great on one rig may twist hands, slide feet or miss the target on another.

Start with one move for one character. Check the real rig first, then decide whether it needs a different motion, a shortened start, a new recovery, a hitbox adjustment or only a better sound and impact cue. This gives us a clean before/after and keeps the first pass small enough to finish well.

### 3. Preview the gameplay, not just the pose

The preview should answer more than “does the model look cool?” For each candidate, show:

- the original and proposed move side by side;
- a scrub-able timeline with the tell, first contact, active hit window and recovery marked;
- the character's root path and foot contact so sliding or drifting is obvious;
- the hitbox at contact, with the expected target direction;
- the move on its intended character and outfit, plus a short in-game clip after approval.

Most of this can grow from the existing real-model clip workflow. The first useful improvement is better review evidence and frame markers; a full interactive editor can come later if that saves real iteration time.

### 4. Make the impact read without burying the fight

Use a coordinated, compact hit-confirm: the move reaches contact, the sound lands with it, and one focused visual cue marks the hit. Use a stronger cue for a finisher or boss hit than for an ordinary strike. Avoid adding long hit-stop or large camera movement to every attack; it can make controls feel late and obscure nearby enemies.

For co-op, both screens should agree on whether the attack connected and when. Cosmetic camera and impact effects may be local, but damage, target selection and attack timing must follow the existing online authority rules.

## First-work options

| Pick | What the first pass does | Player-facing result | Cost and trade-off |
|---|---|---|---|
| **A. One signature move — my pick** | Choose one character and one melee or skill move. Preview it, tune contact and recovery, then test solo and online. | One move feels noticeably more intentional, with a clear before/after. | Small and measurable; other characters wait for later passes. |
| B. Stage-clear pose polish | Improve the pose beat after an arena: settle timing, pose selection and the hand-off into the results panel. | The end of each arena gets a cleaner character moment. | Low gameplay risk; does not improve combat feel. |
| C. A move-preview bench | Expand the clip tool into a review page with timeline markers, hitbox/contact notes and side-by-side comparison. | Better decisions before an animation reaches the game. | Helps every later move, but the first visible in-game payoff comes later. |
| D. Broad animation pass | Review many characters and moves, then make a batch of changes. | Wider coverage if every change lands well. | Harder to isolate regressions and keep each character's identity; I would not start here. |

**Recommendation:** A first, with the preview evidence from C kept deliberately small. Pick one candidate from a character whose current move has a clear problem or a strong opportunity. Do not select the whole cast in one batch.

## How I would judge a candidate

Score the before and after against the same clip and in-game situation:

| Check | A good result looks like |
|---|---|
| Readability | The attack's direction and target are clear before contact. |
| Control | The tell is fair; the player regains control at the expected time. |
| Contact | The hitbox, pose, sound and visual cue line up. |
| Fit | Hands meet the weapon or target; the feet do not skate; the body does not twist through itself. |
| Character | The move feels like this character rather than a generic replacement. |
| Co-op | Host and guest see the same meaningful hit and damage result under ordinary latency. |
| Performance | The move adds no recurring work in the frame loop and no avoidable online traffic. |

## A safe build path

1. Capture the original clip and note its list, slot, frame count and model fit.
2. Pick one intended character, outfit and combat situation. Keep the original file untouched.
3. Make the smallest edit that addresses the chosen feel problem.
4. Preview the full move and its contact frames on the real rig. Reject it if fit, root travel or recovery looks wrong.
5. Test the move in a local match first, then in two-player online with host and guest roles reversed.
6. Compare logs and frame timing; keep the existing motion as an easy rollback.
7. Only then decide whether to extend the pass to another character or to the preview tooling.

## Open picks for the next step

1. **Where should the first visible improvement land?** A. One signature move *(my pick)* · B. Stage-clear pose · C. Preview bench.
2. **What should define the feel?** A. Faster and sharper · B. Heavier, with a stronger contact beat *(my pick for finishers)* · C. More acrobatic and expressive.
3. **How should online polish work?** A. Keep presentation local while gameplay stays authoritative *(my pick)* · B. Synchronize more presentation detail if testing proves it stays smooth.

After those picks, I would make a separate build plan for the selected move or tool. Until then, the current motion-edit and preview workflow stays the baseline.

## Project references

- [Move clips](../guides/move-clips.md)
- [Motion sheets](../guides/motion-sheet.md)
- [RE5 Animation Workbench](../guides/re5-workbench.md)
- [First animation walkthrough](../walkthroughs/first-animation.md)
- Runtime motion edit format: `core/include/rm/motion_edits.h` and `adapters/re5/src/motion_edits.cpp`
- Stage-clear pose state: `adapters/re5/src/clear_pose.h`
