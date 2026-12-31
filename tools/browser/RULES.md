# Ready-made rules and pickups by name

The level editor's **+ Add > Rule...** adds a piece of gameplay in one step: the zone, the
pickup, the counters, the texts and the triggers that tie them together. **+ Add > Pickup, here**
lists the game's 48 pickups by name, in groups, instead of by number. The code is
`src/rules.rs` and `src/items.rs` (the library), `src/rules_ui.rs` (the window).

A rule only writes what a hand could: own volumes, items, variables, timers, strings and trigger
files, named so they can be told apart (`checkpoint2`, `checkpoint2_mark`, `time_bonus_10s`).
Everything it made can be edited or deleted afterwards like anything else, and adding a rule is
one undo step.

## The rules

**From the game's own levels** (the shapes its 51 levels are built from)

| Rule | What it does |
| --- | --- |
| Finish line | reaching the zone wins the level |
| Checkpoint | zones to pass in the order they were added; can add seconds; the HUD arrow points at the next |
| Time limit | a countdown; at zero the level is lost |
| Clock pickup | a stopwatch (Time Bonus) that adds seconds |
| Penalty pickup | a red stopwatch (Time Penalty) that takes seconds |
| Collect them all | counts the pickups ticked; the last one wins (or only says so) |
| Carry it home | a thing rides on the car that takes it; into the zone wins |
| Stunt score | wins at a stunt score |
| Message in a zone | a line of text on the HUD: big, big and red, or small |
| Harder, less time | seconds more on the easiest difficulty, fewer on the two hardest |
| Pit stop | the zone repairs the car and fills its turbo, every time |
| Danger zone | each entry takes a quarter, a third or half of the health the car has left |
| Start with a gadget | a pickup handed to the car as the level starts |

**In the engine, never used by a level**

| Rule | What it does | The part no level used |
| --- | --- | --- |
| Parking spot | stopping inside the zone wins | `airbox_stop_in` |
| Big air | every long jump adds seconds | `player_vehicle_in_air` |
| Fragile | lost below half, a third or a quarter of the car's health | `vehicle_damage` |

**New**

| Rule | What it does |
| --- | --- |
| Laps | the checkpoints become a circuit; the laps given win |
| Hold the zone | a clock of its own runs only while the car is inside; at zero the level is won |
| Race the rivals | the first past the finish, or through the laps, wins: a rival that is, and the level is lost |
| Locked gate | a wall of light closes a road until its key is taken; the camera goes there to show it open |
| Cutscene in a zone | the first time the car enters the zone time stands still and the camera shows something |
| Bomb run | taking the Time Bomb starts a fuse; home before it runs out wins |
| Gadget gate | the zone wins only for a car that holds the gadget |

How a rule ends the level depends on the level:

* a battle or a drag race: the round goes to player 1 (won) or player 2 (lost), every round;
* a level made on a Joyride world (New level's templates): through its own `won` and `timeout`
  triggers, so it ends with the mode's Objective Complete or Objective Failed screen, the
  rule's line of text on it;
* any other: the line of text, then `end_level` (what the game's own screens call when closed).

## What the original levels use

Counted over the PC release (51 levels, 1326 triggers; `edt/sv.py` in the work folder):
`airbox_entered` 573, `level_start` 264, `interface_end` 123, `variable_value_check` 115,
`item_pickup` 71, `destructible_killed` 51, `vehicle_killed` 44, `timer_value_check` 40, the
round triggers 28, `item_dropped` 8, `code_variable_value_check` 4, `movable_volume_entered` 2,
`airbox_exited` 2, `item_volume_entered` 1.

Never used by any level: `airbox_stop_in`, `vehicle_damage`, `player_vehicle_gear`,
`player_vehicle_in_air`, the four creature triggers, `moveable_end`, `p2p_activated`,
`interface_pack_end`, `sound_seq_queue_end`; of the actions, `end_level`, `music_set_song`,
`pause_game`, `swap_ai_script`, `play_sound_sequence`, `mission_obj_change_mode`,
`set_player_vehicle`, `vehicle_ai_set_named_path`, the interface pack actions and the light,
speaker, creature and vertex color ones.

Used, but rarely: a car's health set by script (Crankshaft Bay's three missions take 500 and
give 10000; one Turbine Sands mission sets it), a pickup handed to a car (`vehicle_give_item`,
three times in two Turbine Sands missions), the stunt score as a goal (three challenges: 3000,
6000 and 6000 points). The levels' own texts all go to the screens before and after a level
(`print_debug_string` 4, 7 and 8): none puts a line on the HUD while driving.

Pickups in the game's files that no level places: the blue, bronze and gold gears; the red and
silver keys; three of the four Map Fragments; both Bombs Away; the 1000-point "Velocity X-mas
Tree". The Time Bonus (254 placed) and Time Penalty (33) stopwatches do nothing by themselves:
a level's triggers give them their seconds.

## What the game does with them (tried in test drives)

Each of these changed how a rule is written.

* **A zone the car starts in doesn't fire** until the car has left and come back: every polled
  trigger begins as if it had just fired (`Trigger_AddTrigger`) and is armed once its test is
  false. A rule whose zone holds the start says so.
* **Texts**: `print_debug_string` with `what` 2 is big and blue at the top of the HUD, 6 the same
  in red, 1 small at the bottom left where a pickup is named. 4, which the game's levels use,
  isn't shown while driving: it is the line on the screens before and after a level.
* **The HUD has two places for a level's numbers**, the same in all five modes
  (`HWVX_SCRIPT_LOG=1` lists each screen's): the clock, which shows the timer whose `type` is 12,
  and under it a small orange number, which shows the first variable whose `id` is 12 (Joyride
  counts its gears there; nine missions show and hide one with `variable_change_mode`). There is
  no second clock, no place for the key and no icon beside the number.
  * Collect them all and Laps put their count there: a variable of the level's own with id 12,
    or, in a level made on a Joyride world, the world's own gear counter (the game shows the
    first one, so a second would never be seen). The first rule to ask has it. In a Joyride
    level with the world's rules running the place stays the world's.
  * Hold the zone and Bomb run say what is left instead.
  * A clock a rule makes is on screen from the start and runs once the car drives off
    (`clock_go`: a level's opening screens used it up otherwise).
* **The box before a level** (the mission information window) has four places for objectives,
  by their `hud` numbers 1 to 4; an objective's text can hold a counter or a clock (`#`).
* **Health** is not out of 100: the car tried has 1000, the HUD shows percent. Danger zone
  multiplies; Fragile divides the car's most (`damage_below`'s amount).
* **Setting the turbo also brings health down to the car's most** (`SetCodeVariable` 3, as in
  the original): Pit stop sets health far too high, then the turbo.
* **A gadget by number never arrives** unless the level has a pickup of it (the game loads only
  the pickups a level places; the one mission that gives by number places that pickup too):
  Start with a gadget hands over a placed pickup.
* **The HUD arrow** is a model lying flat at the top of the screen: pointing down the screen is
  "ahead".
* **A level's trigger naming one of the world's own counters** was refused by the game whenever
  the level had counters of its own (the game makes a new table then, and only its slots
  counted): fixed in the game (0.5-tix21). A level the game refuses no longer crashes the world
  it was for (its script changed the music of a song that was never loaded).
* **Limits**: 10 `level_start`, 10 `item_pickup`, 10 `timer_value_check` triggers at once (a
  world's own count too). The rules share one `rules_start`, and pickups of the same seconds one
  trigger.

## Testing

* `cargo test --lib rules`: the rules on a bare project.
* `HWVX_DATA=<game data> cargo test --test rules` (with `hwvx-x` on the PATH): every rule added
  to a Challenge and to a Joyride level and compiled as the editor's check compiles it.
* `cargo run --example rules_level -- spec.json`: a level made of rules from a list, for a test
  drive without the editor's window.
* The game: `HWVX_SCRIPT_LOG=1` logs each trigger as it fires ("own 3": the level's fourth) and
  the places each screen has for a level's clock, counter and objectives;
  `HWVX_DUMP_EVERY=N` saves every Nth frame instead of every 60th.
