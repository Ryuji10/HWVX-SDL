//! Ready-made rules for a level: each one adds the zones, pickups, counters, texts and triggers a
//! piece of gameplay takes, wired together, so nobody has to assemble "when airbox_entered, if
//! variable_value_check..." by hand (docs/triggers.md has what those mean).
//!
//! Where they come from (tallied over the PC release's 51 levels, 1326 triggers; RULES.md has
//! the counts): `Origin::Original` are shapes the game's own levels use; `Origin::Unused` are
//! tests the engine has and no level of the game ever used (parking in a zone, air time, the
//! car's damage); `Origin::New` are combinations of the same parts the game never shipped.
//!
//! How the engine runs them matters to how they are written (Trigger.c): a polled trigger fires
//! once each time its test turns true (a car enters; a counter reaches a value) and only again
//! after the test was false; its actions run once unless their `count` is "always"; a trigger
//! none of whose actions can run again is done for good. Event triggers (a pickup taken) fire on
//! every event. So anything that must happen more than once has "always" on its actions.
//!
//! Names are the rules' only memory: `checkpoint3` is the third checkpoint, `checkpoint3_mark`
//! its pickup, and so on (a level file holds nothing else of them).

use crate::items;
use crate::level_model::Project;
use serde_json::{Map, Value, json};

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Origin {
    Original,
    Unused,
    New,
}

impl Origin {
    pub const ALL: [Origin; 3] = [Origin::Original, Origin::Unused, Origin::New];
    pub fn title(self) -> &'static str {
        match self {
            Origin::Original => "From the game's own levels",
            Origin::Unused => "In the engine, never used by a level",
            Origin::New => "New",
        }
    }
}

/// One thing a rule asks before it is added. The value is in `Values` under `key`.
pub enum Input {
    Seconds { key: &'static str, label: &'static str, default: f64, max: f64 },
    Count { key: &'static str, label: &'static str, default: i64, min: i64, max: i64 },
    Text { key: &'static str, label: &'static str, default: &'static str },
    /// "" makes a new zone where the camera is; else one of the level's own
    Zone { key: &'static str, label: &'static str },
    /// "" makes a new wall across the road where the camera is; else one of the level's own
    Wall { key: &'static str, label: &'static str },
    /// "" makes a new cutscene; else one of the level's own
    Scene { key: &'static str, label: &'static str },
    /// "" makes a new pickup where the camera is (number in `key`_id); else one of the level's own
    Pickup { key: &'static str, label: &'static str, id: i64 },
    /// the level's own pickups ticked (a list of names)
    Pickups { key: &'static str, label: &'static str },
    Flag { key: &'static str, label: &'static str, default: bool },
    Choice { key: &'static str, label: &'static str, options: &'static [(&'static str, i64)], default: i64 },
}

impl Input {
    pub fn key(&self) -> &'static str {
        match self {
            Input::Seconds { key, .. } | Input::Count { key, .. } | Input::Text { key, .. } | Input::Zone { key, .. } | Input::Wall { key, .. } | Input::Scene { key, .. } => key,
            Input::Pickup { key, .. } | Input::Pickups { key, .. } | Input::Flag { key, .. } | Input::Choice { key, .. } => key,
        }
    }
}

pub struct Rule {
    pub id: &'static str,
    pub name: &'static str,
    pub origin: Origin,
    /// what it does, in a sentence or two
    pub what: &'static str,
    /// where the game does it (or why it never did)
    pub seen: &'static str,
    pub inputs: &'static [Input],
}

pub type Values = Map<String, Value>;

/// What the editor knows of the world when a rule is added.
#[derive(Clone, Debug, Default)]
pub struct Ctx {
    pub mode: String,
    /// the player's car (the base world's start with port 1)
    pub car: String,
    /// the world's own clock, when the level's mode has one that the base rules run
    pub base_clock: Option<String>,
    /// the world's own counter on the HUD (the variable whose id is 12: a Joyride world's gears,
    /// some missions' counts), when it has one
    pub base_counter: Option<String>,
    /// where that car starts, when the editor knows
    pub start: Option<[f64; 3]>,
    /// the ground under the camera
    pub here: [f64; 3],
    pub quad: i64,
    /// whether a pickup can be there (the place is in one of the world's quadrants)
    pub pickups_ok: bool,
    /// which way the camera looks (radians): a wall goes across it
    pub yaw: f64,
}

/// What a rule made, to show and to tell.
#[derive(Debug, Default)]
pub struct Made {
    /// (kind, name) to select: "volumes"/"items" or "triggers"
    pub select: Option<(String, String)>,
    pub notes: Vec<String>,
}

use Input::*;

/// A camera before a wall, on the side a place is on: some way back from its middle, looking at it.
fn before_wall(wall: &Value, from: [f64; 3]) -> Option<Value> {
    let l: Vec<[f64; 3]> = wall["posts"].as_array()?.iter().filter_map(|q| Some([q[0].as_f64()?, q[1].as_f64()?, q[2].as_f64()?])).collect();
    let (a, b) = (l.first()?, l.last().filter(|_| l.len() > 1)?);
    let mid: [f64; 3] = std::array::from_fn(|k| (a[k] + b[k]) / 2.0);
    let (x, z) = (b[0] - a[0], b[2] - a[2]);
    let wide = x.hypot(z).max(1.0);
    let (nx, nz) = (-z / wide, x / wide);
    let side = if (from[0] - mid[0]) * nx + (from[2] - mid[2]) * nz >= 0.0 { 1.0 } else { -1.0 };
    let back = (wide * 0.8).clamp(50.0, 200.0);
    Some(json!({"eye": [round1(mid[0] + nx * side * back + x / wide * 12.0), round1(mid[1] + 14.0), round1(mid[2] + nz * side * back + z / wide * 12.0)], "look": [round1(mid[0]), round1(mid[1] + 9.0), round1(mid[2])]}))
}

const MARK: Input = Flag { key: "mark", label: "Mark it with a pickup to aim for", default: true };

pub const RULES: [Rule; 23] = [
    Rule {
        id: "finish",
        name: "Finish line",
        origin: Origin::Original,
        what: "Reaching the zone wins the level. With checkpoints, the HUD arrow points here after the last one.",
        seen: "How most challenges and every drag race end.",
        inputs: &[Zone { key: "zone", label: "The finish" }, MARK],
    },
    Rule {
        id: "checkpoint",
        name: "Checkpoint",
        origin: Origin::Original,
        what: "A zone to pass, in the order the checkpoints were added. It can put seconds on the clock. The HUD arrow points at the next one.",
        seen: "Zones on the way are most of what the game's levels are made of (573 of their 1326 triggers wait for a car in a zone); its missions step through their stages with a counter, as these do.",
        inputs: &[
            Zone { key: "zone", label: "The checkpoint" },
            Seconds { key: "seconds", label: "Seconds it adds to the clock", default: 0.0, max: 600.0 },
            MARK,
            Flag { key: "last", label: "Reaching it wins the level", default: false },
        ],
    },
    Rule {
        id: "time_limit",
        name: "Time limit",
        origin: Origin::Original,
        what: "A clock counts down from the time given; at zero the level is lost.",
        seen: "Every challenge and most missions run against a clock.",
        inputs: &[Seconds { key: "seconds", label: "Time", default: 60.0, max: 3600.0 }],
    },
    Rule {
        id: "clock_pickup",
        name: "Clock pickup",
        origin: Origin::Original,
        what: "A stopwatch that puts seconds on the clock when taken.",
        seen: "The game has 254 Time Bonus stopwatches in 12 levels; in Monument City's second mission each one adds 10 seconds.",
        inputs: &[
            Pickup { key: "pickup", label: "The pickup", id: 70 },
            Seconds { key: "seconds", label: "Seconds it adds", default: 10.0, max: 600.0 },
            Seconds { key: "respawn", label: "Comes back after (0: never)", default: 0.0, max: 600.0 },
        ],
    },
    Rule {
        id: "penalty_pickup",
        name: "Penalty pickup",
        origin: Origin::Original,
        what: "A red stopwatch that takes seconds off the clock when touched: something to steer around.",
        seen: "33 Time Penalty stopwatches in three missions.",
        inputs: &[
            Pickup { key: "pickup", label: "The pickup", id: 76 },
            Seconds { key: "seconds", label: "Seconds it takes", default: 5.0, max: 600.0 },
            Seconds { key: "respawn", label: "Comes back after (0: never)", default: 0.0, max: 600.0 },
        ],
    },
    Rule {
        id: "collect",
        name: "Collect them all",
        origin: Origin::Original,
        what: "Counts the pickups ticked as they are taken, and wins the level (or only says so) when none is left. The count is on the HUD, under the clock, where Joyride counts its gears.",
        seen: "Joyride's ten gears and its hidden key.",
        inputs: &[Pickups { key: "pickups", label: "The pickups to collect" }, Flag { key: "win", label: "The last one wins the level", default: true }],
    },
    Rule {
        id: "deliver",
        name: "Carry it home",
        origin: Origin::Original,
        what: "A thing rides on the car that takes it; bringing it into the zone wins. The HUD arrow points at the thing, then at the zone, and back at the thing if it is dropped.",
        seen: "What the missions do with their Money Bag, Nuclear Power Cell and Data Disk. The same parts are a flag to capture.",
        inputs: &[Pickup { key: "pickup", label: "The thing to carry", id: 16 }, Zone { key: "zone", label: "Where it goes" }, MARK],
    },
    Rule {
        id: "stunt_goal",
        name: "Stunt score",
        origin: Origin::Original,
        what: "Wins the level when the car's stunt points reach the score.",
        seen: "Three of the challenges: 3000 points wins one, 6000 the other two.",
        inputs: &[Count { key: "points", label: "Points to reach", default: 5000, min: 100, max: 1000000 }],
    },
    Rule {
        id: "message",
        name: "Message in a zone",
        origin: Origin::Original,
        what: "Shows a line of text the first time the car enters the zone. About 25 letters fit across the top; the small line holds more.",
        seen: "The game names stunts and pickups this way; its levels' own lines are on the screens before and after.",
        inputs: &[
            Zone { key: "zone", label: "The zone" },
            Text { key: "text", label: "The text", default: "Keep going!" },
            Choice { key: "style", label: "Shown", options: &[("big, at the top", 2), ("big and red, at the top", 6), ("small, where pickups are named", 1)], default: 2 },
        ],
    },
    Rule {
        id: "difficulty",
        name: "Harder, less time",
        origin: Origin::Original,
        what: "Changes the clock at the start by the difficulty the player chose.",
        seen: "Every challenge: 3 seconds more on the easiest setting, 1 to 20 fewer on the two hardest.",
        inputs: &[
            Seconds { key: "easy", label: "Easiest: seconds more", default: 3.0, max: 600.0 },
            Seconds { key: "hard", label: "Hard: seconds fewer", default: 3.0, max: 600.0 },
            Seconds { key: "expert", label: "Hardest: seconds fewer", default: 6.0, max: 600.0 },
        ],
    },
    Rule {
        id: "park",
        name: "Parking spot",
        origin: Origin::Unused,
        what: "Coming to a stop inside the zone wins the level: driving through it isn't enough.",
        seen: "The engine can tell a car at rest in a zone (airbox_stop_in). No level of the game asks.",
        inputs: &[Zone { key: "zone", label: "The spot" }, MARK],
    },
    Rule {
        id: "air_time",
        name: "Big air",
        origin: Origin::Unused,
        what: "Every jump that keeps the car off the ground this long puts seconds on the clock.",
        seen: "The engine times the player's car in the air (player_vehicle_in_air). No level of the game uses it.",
        inputs: &[
            Seconds { key: "air", label: "Seconds in the air", default: 1.5, max: 30.0 },
            Seconds { key: "seconds", label: "Seconds it adds to the clock", default: 5.0, max: 600.0 },
        ],
    },
    Rule {
        id: "fragile",
        name: "Fragile",
        origin: Origin::Unused,
        what: "The level is lost when the car's health falls below the part given.",
        seen: "The engine can watch a car's damage (vehicle_damage). No level of the game uses it.",
        inputs: &[Choice { key: "below", label: "Lost below", options: &[("half its health", 2), ("a third", 3), ("a quarter", 4)], default: 2 }],
    },
    Rule {
        id: "laps",
        name: "Laps",
        origin: Origin::New,
        what: "Turns the level's checkpoints into a circuit: after the last one the first counts again, and the laps given win. The laps done are on the HUD, under the clock. Add the checkpoints first.",
        seen: "The game has no lap races: its drag races are one way.",
        inputs: &[Count { key: "laps", label: "Laps", default: 3, min: 2, max: 99 }],
    },
    Rule {
        id: "race",
        name: "Race the rivals",
        origin: Origin::New,
        what: "A rival that gets to the finish before you, or does the laps first, beats you. It is for the rivals that race: first the finish line or the laps, the route they take, and the rivals (+ Add > Rival, here). Add the rule again when there are more of them.",
        seen: "The game races only down a drag strip; its missions have drivers to chase, never one to beat round a course.",
        inputs: &[],
    },
    Rule {
        id: "locked_gate",
        name: "Locked gate",
        origin: Origin::New,
        what: "A wall of light closes the road, to you and to every rival, until its key is taken.",
        seen: "The game's levels have doors that open in the world's own geometry; this one stands wherever you put it.",
        inputs: &[Pickup { key: "pickup", label: "The key", id: 53 }, Wall { key: "wall", label: "The wall" }, Flag { key: "scene", label: "Show it open: the camera goes there for a moment", default: true }],
    },
    Rule {
        id: "cutscene",
        name: "Cutscene in a zone",
        origin: Origin::New,
        what: "The first time the car enters the zone everybody stops, and the camera shows something. As it is made it goes round the car; pick the cutscene to show what you want instead.",
        seen: "The game's own films play before and after a level, never in one.",
        inputs: &[Zone { key: "zone", label: "The zone" }, Scene { key: "scene", label: "The cutscene" }, Text { key: "text", label: "What it says", default: "" }],
    },
    Rule {
        id: "hold",
        name: "Hold the zone",
        origin: Origin::New,
        what: "A clock of its own runs down only while the car is inside the zone; at zero the level is won.",
        seen: "King of the hill, built from a zone's enter and exit tests and a second clock.",
        inputs: &[Zone { key: "zone", label: "The zone" }, Seconds { key: "seconds", label: "Seconds to hold it", default: 20.0, max: 3600.0 }, MARK],
    },
    Rule {
        id: "bomb_run",
        name: "Bomb run",
        origin: Origin::New,
        what: "Taking the bomb starts its fuse; getting it into the zone before the fuse runs out wins, the fuse running out loses.",
        seen: "The Time Bomb is one of the things the game's missions carry; the fuse is new.",
        inputs: &[
            Pickup { key: "pickup", label: "The bomb", id: 51 },
            Zone { key: "zone", label: "Where it goes" },
            Seconds { key: "seconds", label: "The fuse", default: 30.0, max: 3600.0 },
            MARK,
        ],
    },
    Rule {
        id: "pit_stop",
        name: "Pit stop",
        origin: Origin::Original,
        what: "Driving through the zone repairs the car and fills its turbo, every time.",
        seen: "Crankshaft Bay's missions repair the car by script the same way; filling the turbo too is new.",
        inputs: &[Zone { key: "zone", label: "The pit" }, MARK],
    },
    Rule {
        id: "hazard",
        name: "Danger zone",
        origin: Origin::Original,
        what: "Each time the car enters the zone it loses a share of the health it has left: a wrong turn that costs. With Fragile, a way to lose.",
        seen: "Crankshaft Bay's missions take health by script (500 at a time); this takes a share, since cars differ in how much they have.",
        inputs: &[Zone { key: "zone", label: "The zone" }, Choice { key: "keeps", label: "It takes", options: &[("a quarter of its health", 75), ("a third", 67), ("half", 50)], default: 75 }],
    },
    Rule {
        id: "start_gadget",
        name: "Start with a gadget",
        origin: Origin::Original,
        what: "A pickup that is handed to the car as the level starts, wherever it was put: the car begins with the gadget.",
        seen: "Turbine Sands' second and third missions hand the car a pickup the same way.",
        inputs: &[Pickup { key: "pickup", label: "The gadget", id: 3 }],
    },
    Rule {
        id: "gadget_gate",
        name: "Gadget gate",
        origin: Origin::New,
        what: "The zone wins the level only for a car that holds the gadget: find it first.",
        seen: "The game's missions ask \"does the car hold this?\" before a delivery counts; the same test knows gadgets.",
        inputs: &[Pickup { key: "pickup", label: "The gadget to hold", id: 3 }, Zone { key: "zone", label: "The gate" }, MARK],
    },
];

pub fn rule(id: &str) -> Option<&'static Rule> {
    RULES.iter().find(|r| r.id == id)
}

/// A rule's questions answered the usual way.
pub fn defaults(r: &Rule, p: &Project) -> Values {
    let mut v = Values::new();
    for i in r.inputs {
        match i {
            Seconds { key, default, .. } => v.insert((*key).into(), json!(default)),
            Count { key, default, .. } => v.insert((*key).into(), json!(default)),
            Text { key, default, .. } => v.insert((*key).into(), json!(default)),
            Zone { key, .. } | Wall { key, .. } | Scene { key, .. } => v.insert((*key).into(), json!("")),
            Pickup { key, id, .. } => {
                v.insert(format!("{key}_id"), json!(id));
                v.insert((*key).into(), json!(""))
            }
            // every pickup that does nothing by itself: the ones a level places to be collected
            Pickups { key, .. } => v.insert(
                (*key).into(),
                json!(p.own("items").iter().filter(|(_, it)| items::by_id(it["id"].as_i64().unwrap_or(-1)).is_some_and(|i| i.group == items::Group::Collectible)).map(|(n, _)| n.as_str()).collect::<Vec<_>>()),
            ),
            Flag { key, default, .. } => v.insert((*key).into(), json!(default)),
            Choice { key, default, .. } => v.insert((*key).into(), json!(default)),
        };
    }
    v
}

/// Whether adding the rule as answered puts something new where the camera is.
pub fn places(r: &Rule, v: &Values) -> bool {
    r.inputs.iter().any(|i| matches!(i, Zone { key, .. } | Wall { key, .. } | Pickup { key, .. } if v.get(*key).and_then(Value::as_str).unwrap_or("").is_empty()))
}

// ---- the parts ---------------------------------------------------------------------------------

fn round1(x: f64) -> f64 {
    (x * 10.0).round() / 10.0
}

fn ms(v: &Values, key: &str) -> i64 {
    (v.get(key).and_then(Value::as_f64).unwrap_or(0.0) * 1000.0).round() as i64
}

fn secs_text(ms: i64) -> String {
    let s = ms as f64 / 1000.0;
    if s.fract() == 0.0 { format!("{}", s as i64) } else { format!("{s}") }
}

fn own_mut<'a>(p: &'a mut Project, kind: &str) -> &'a mut Map<String, Value> {
    if !p.level[kind].is_object() {
        p.level[kind] = json!({});
    }
    p.level[kind].as_object_mut().unwrap()
}

fn has(p: &Project, kind: &str, name: &str) -> bool {
    p.level[kind].get(name).is_some()
}

/// The id the HUD finds its one counter by (WorldVariable.id): every mode's HUD has the same
/// two places for a level's numbers, the clock (a timer of type 12) and, under it, a small
/// orange number: the first variable of the world with this id, when it is active and shown.
/// Joyride counts its gears there.
const HUD_COUNTER: i64 = 12;

/// The counter a rule counts in, on the HUD when its place is free: the link to use.
/// * the world has a counter there of its own and its rules run (a Joyride level's gears): the
///   rule's own, not shown (the game shows the world's first);
/// * the world has one and its rules are off or picked (a level made on a Joyride world, its
///   gears taken out): that one, so the count is where the gears' was;
/// * else the level's own, bound to the HUD and shown from the start.
/// The HUD has one such place: the first rule to ask has it.
fn counter(p: &mut Project, cx: &Ctx, name: &str, m: &mut Made) -> Result<String, String> {
    let own = format!("level://variables/{name}");
    if let Some(base) = &cx.base_counter {
        if p.level["baseTriggers"] == "all" {
            m.notes.push("the HUD's counter is the world's own here: this count isn't on screen".into());
            return Ok(var(p, name));
        }
        let taken = p.triggers.iter().any(|t| t.value.to_string().contains(&format!("\"{base}\"")));
        if !taken {
            m.notes.push("the count is on the HUD, under the clock".into());
            return Ok(base.clone());
        }
        m.notes.push("the HUD has one counter and another rule has it: this count isn't on screen".into());
        return Ok(var(p, name));
    }
    if let Some((other, _)) = p.own("variables").into_iter().find(|(n, v)| v["id"] == HUD_COUNTER && n.as_str() != name) {
        m.notes.push(format!("the HUD has one counter and {other} is on it: this count isn't on screen"));
        return Ok(var(p, name));
    }
    let value = match &p.level["variables"][name] {
        Value::Number(n) => json!(n),
        v => v["value"].clone(),
    };
    // (its mode is a byte of its own, 0 at first: shown by the start trigger)
    own_mut(p, "variables").insert(name.into(), json!({"value": if value.is_number() { value } else { json!(0) }, "active": 1, "id": HUD_COUNTER, "mode": {}}));
    at_start(p, cx, act("variable_change_mode", json!({"mode": "show", "variables": [own]})))?;
    m.notes.push("the count is on the HUD, under the clock".into());
    Ok(own)
}

/// A counter of the level's, made at 0 if it has none of the name.
fn var(p: &mut Project, name: &str) -> String {
    if !has(p, "variables", name) {
        own_mut(p, "variables").insert(name.into(), json!(0));
    }
    format!("level://variables/{name}")
}

fn text(p: &mut Project, name: &str, s: &str) -> String {
    own_mut(p, "strings").insert(name.into(), json!(s));
    format!("level://strings/{name}")
}

fn act(ty: &str, data: Value) -> Value {
    json!({"type": ty, "data": data})
}

fn after(mut a: Value, ms: i64) -> Value {
    a["delayInit"] = json!(ms);
    a
}

/// Every time, not only the first.
fn always(mut a: Value) -> Value {
    a["count"] = json!("always");
    a
}

fn var_is(link: &str, n: i64) -> Value {
    json!({"type": "variable_value_check", "param": {"variables": [link], "value": {"const": n}, "op": "equal"}})
}

fn var_op(op: &str, link: &str, n: i64) -> Value {
    act("variable_change_value", json!({"op": op, "variables": [link], "value": {"const": n}}))
}

/// A line of text on the HUD while driving. print_debug_string's `what`, as tried in the game:
/// 2 big and blue at the top (where stunts are named), 6 the same in red, 1 small at the bottom
/// left (where a pickup is named). 4 isn't shown in play: it is the line on the screens that
/// open and close a level (`screen_line`).
fn say(link: &str) -> Value {
    act("print_debug_string", json!({"what": 2, "countdown": 60, "value": link}))
}

fn warn(link: &str) -> Value {
    act("print_debug_string", json!({"what": 6, "countdown": 60, "value": link}))
}

/// The small line at the bottom left (it holds more than the big ones: about 25 letters fit
/// across the top of the screen).
fn small(link: &str) -> Value {
    act("print_debug_string", json!({"what": 1, "countdown": 60, "value": link}))
}

fn screen_line(link: &str) -> Value {
    act("print_debug_string", json!({"what": 4, "countdown": 60, "value": link}))
}

fn clock_op(op: &str, clock: &str, ms: i64) -> Value {
    act("timer_change_value", json!({"op": op, "timers": [clock], "value": {"const": ms}}))
}

fn clock_mode(clock: &str, show: bool, run: bool) -> Value {
    act("timer_change_mode", json!({"show": if show { "show" } else { "hide" }, "run": if run { "resume" } else { "pause" }, "timers": [clock]}))
}

fn arrow(item: Option<&str>) -> Value {
    match item {
        Some(i) => act("target_arrow_set_target", json!({"type": 3, "target": format!("level://items/{i}")})),
        None => act("target_arrow_set_target", json!({"type": 0, "target": null})),
    }
}

fn trigger(ty: &str, param: Value, conditions: Vec<Value>, actions: Vec<Value>) -> Value {
    let mut t = json!({"$schema": "../../../../schemas/Trigger.schema.json", "format_version": 1, "type": ty});
    if !param.is_null() {
        t["param"] = param;
    }
    if !conditions.is_empty() {
        t["conditions"] = Value::Array(conditions);
        t["mode"] = json!("all");
    }
    t["actions"] = Value::Array(actions);
    t
}

fn add(p: &mut Project, name: &str, t: Value) -> Result<(), String> {
    if p.trigger(name).is_some() || p.broken.iter().any(|(b, _)| b == name) {
        return Err(format!("the level already has a trigger named {name}"));
    }
    p.add_trigger(name, t);
    Ok(())
}

fn enters(zone: &str, cx: &Ctx) -> Value {
    json!({"volumes": [format!("level://volumes/{zone}")], "cars": [cx.car]})
}

fn takes(item: &str, cx: &Ctx) -> Value {
    json!({"items": [format!("level://items/{item}")], "cars": [cx.car]})
}

/// Battles and drag races are played in rounds: a rule there wins or loses the round, each round.
fn rounds(cx: &Ctx) -> bool {
    matches!(cx.mode.as_str(), "battle" | "drag")
}

/// The level's start trigger that the rules share: the game keeps ten level_start triggers at
/// once, and a world's own script has several.
const START: &str = "rules_start";

fn at_start(p: &mut Project, cx: &Ctx, a: Value) -> Result<(), String> {
    // (a round-based mode starts every round)
    let a = if rounds(cx) { always(a) } else { a };
    match p.trigger_mut(START) {
        Some(t) => {
            let list = t.value["actions"].as_array_mut().ok_or(format!("the trigger {START} isn't the rules' any more"))?;
            if !list.contains(&a) {
                list.push(a);
            }
            Ok(())
        }
        None => add(p, START, trigger("level_start", Value::Null, vec![], vec![a])),
    }
}

/// Where the HUD arrow points when the level starts (it has one target: the last rule to say).
fn start_arrow(p: &mut Project, cx: &Ctx, item: &str) -> Result<(), String> {
    if let Some(t) = p.trigger_mut(START) {
        drop_actions(&mut t.value, "target_arrow_set_target");
    }
    at_start(p, cx, arrow(Some(item)))
}

/// How a rule ends the level, won or lost: the conditions and actions for its trigger.
/// * a battle or a drag race: the round goes to the player (1) or to the next one (2);
/// * a level with the mode's own screens (one made on a Joyride world: its `won` trigger waits
///   for the counter `goal`, its `timeout` plays Objective Failed): those, so it ends as the
///   game's levels do, the line of text on that screen;
/// * else the line of text, then the level ends there (end_level: the game's own screens call
///   the same when they close).
fn ending(p: &mut Project, cx: &Ctx, won: bool, line: (&str, &str)) -> Result<(Vec<Value>, Vec<Value>), String> {
    if rounds(cx) {
        return Ok((vec![], vec![always(act("round_complete", json!({"player": if won { 1 } else { 2 }})))]));
    }
    let done = var(p, "done");
    let open = var_is(&done, 0);
    if won && has(p, "variables", "goal") && p.trigger("won").is_some() {
        let said = text(p, line.0, line.1);
        return Ok((vec![open], vec![screen_line(&said), var_op("set", "level://variables/goal", 1)]));
    }
    let failed = p.trigger("timeout").map(|t| t.value["actions"].clone()).filter(|a| a.as_array().is_some_and(|a| a.iter().any(|x| x["type"] == "interface_play")));
    if let (false, Some(actions)) = (won, failed) {
        let fail = var(p, "fail");
        if p.trigger("failed").is_none() {
            // what the level's clock running out does, for the rules that lose it
            let t = trigger("variable_value_check", json!({"variables": [fail], "value": {"const": 1}, "op": "equal"}), vec![open.clone()], actions.as_array().cloned().unwrap_or_default());
            add(p, "failed", t)?;
        }
        let said = text(p, line.0, line.1);
        return Ok((vec![open], vec![screen_line(&said), var_op("set", &fail, 1)]));
    }
    let said = text(p, line.0, line.1);
    let shown = if won { say(&said) } else { warn(&said) };
    if won {
        // (what its medal times go by: xdlrs level_play.rs)
        let w = var(p, "won");
        let end = after(act("end_level", json!({"result": 4, "arg": 0})), 1500);
        return Ok((vec![open], vec![var_op("set", &done, 1), var_op("set", &w, 1), shown, end]));
    }
    Ok((vec![open], vec![var_op("set", &done, 1), shown, after(act("end_level", json!({"result": 0, "arg": 0})), 1500)]))
}

/// The zone answered, or a new one where the camera is. (name, new)
fn zone(p: &mut Project, cx: &Ctx, v: &Values, key: &str, stem: &str, radius: f64, shift: f64) -> Result<(String, bool), String> {
    let given = v.get(key).and_then(Value::as_str).unwrap_or("");
    if !given.is_empty() {
        return if has(p, "volumes", given) { Ok((given.into(), false)) } else { Err(format!("the level has no zone named {given}")) };
    }
    let name = p.free_name("volumes", stem);
    own_mut(p, "volumes").insert(name.clone(), json!({"center": [round1(cx.here[0] + shift), round1(cx.here[1] + 5.0), round1(cx.here[2])], "radius": radius}));
    Ok((name, true))
}

fn zone_center(p: &Project, zone: &str) -> Option<[f64; 3]> {
    let z = &p.level["volumes"][zone];
    let c = if let Some(c) = z["center"].as_array() {
        c.clone()
    } else {
        // a box: its middle
        let (lo, hi) = (z["box"]["min"].as_array()?, z["box"]["max"].as_array()?);
        (0..3).map(|k| json!((lo[k].as_f64().unwrap_or(0.0) + hi[k].as_f64().unwrap_or(0.0)) / 2.0)).collect()
    };
    Some([c.first()?.as_f64()?, c.get(1)?.as_f64()?, c.get(2)?.as_f64()?])
}

fn no_pickup_here() -> String {
    "that place is in none of the world's quadrants, so a pickup can't be there: aim at the track".into()
}

/// A zone the car starts in: the game arms a zone's trigger only once its test is false (every
/// polled trigger starts as if it had just fired, Trigger_AddTrigger), so the start doesn't count
/// as coming in.
fn starts_in(p: &Project, cx: &Ctx, zone: &str) -> bool {
    let (Some(s), Some(c)) = (cx.start, zone_center(p, zone)) else { return false };
    let z = &p.level["volumes"][zone];
    match z["radius"].as_f64() {
        Some(r) => (0..3).map(|k| (s[k] - c[k]).powi(2)).sum::<f64>() < r * r,
        None => (0..3).all(|k| z["box"]["min"][k].as_f64().is_some_and(|lo| s[k] >= lo) && z["box"]["max"][k].as_f64().is_some_and(|hi| s[k] <= hi)),
    }
}

fn car_var(op: &str, var: i64, cx: &Ctx, n: i64) -> Value {
    act("code_variable_modify_value", json!({"op": op, "var": {"var": var, "cars": [cx.car]}, "value": {"const": n}}))
}

fn new_item(p: &mut Project, cx: &Ctx, name: &str, id: i64, at: [f64; 3], respawn: i64) {
    let mut it = json!({"pos": [round1(at[0]), round1(at[1]), round1(at[2])], "quad": cx.quad, "id": id});
    if respawn > 0 {
        it["respawn"] = json!(respawn);
    }
    own_mut(p, "items").insert(name.into(), it);
}

/// The pickup answered, or a new one where the camera is. (name, new)
fn pickup(p: &mut Project, cx: &Ctx, v: &Values, key: &str, respawn: i64) -> Result<(String, bool), String> {
    let given = v.get(key).and_then(Value::as_str).unwrap_or("");
    if !given.is_empty() {
        return if has(p, "items", given) { Ok((given.into(), false)) } else { Err(format!("the level has no pickup named {given}")) };
    }
    if !cx.pickups_ok {
        return Err(no_pickup_here());
    }
    let id = v.get(&format!("{key}_id")).and_then(Value::as_i64).unwrap_or(0);
    let name = p.free_name("items", &items::stem(id));
    new_item(p, cx, &name, id, [cx.here[0], cx.here[1] + 2.0, cx.here[2]], respawn);
    Ok((name, true))
}

/// A pickup in the middle of a new zone, to see it by and for the HUD arrow: Some(name), or None
/// with a note when the game allows none there (or the zone wasn't made here).
#[allow(clippy::too_many_arguments)]
fn mark(p: &mut Project, cx: &Ctx, v: &Values, zone: &str, new_zone: bool, name: &str, id: i64, m: &mut Made) -> Option<String> {
    if v.get("mark").and_then(Value::as_bool) != Some(true) {
        return None;
    }
    if !new_zone {
        m.notes.push(format!("{zone} was there already: no pickup added to mark it"));
        return None;
    }
    if !cx.pickups_ok {
        m.notes.push(format!("{zone} has no pickup to mark it: it is in none of the world's quadrants"));
        return None;
    }
    let c = zone_center(p, zone)?;
    new_item(p, cx, name, id, [c[0], c[1] - 3.0, c[2]], 0);
    Some(name.into())
}

/// The number the HUD finds a clock by (WorldTimer.type): every level of the game has its
/// countdown as 12; a drag race counts its time up as 13. A challenge's HUD shows 12 only (tried),
/// so a rule's second clock isn't on screen there: what it has left is said.
const CLOCK: i64 = 12;
const CLOCK2: i64 = 13;

fn own_clock(p: &Project) -> Option<String> {
    p.own("timers").into_iter().map(|(n, _)| n.as_str()).find(|n| !matches!(*n, "hold" | "fuse")).map(|n| format!("level://timers/{n}"))
}

/// Starts a clock that the level's rules run: on screen from the first moment, running once the
/// car drives off its start (a level's opening screens used it up otherwise: tried in Joyride,
/// 9 of 14 seconds gone before the first turn of a wheel). Where the start isn't known, and in
/// a mode of rounds, it runs from the first moment.
fn run_clock(p: &mut Project, cx: &Ctx, c: &str) -> Result<(), String> {
    let Some(s) = cx.start.filter(|_| !rounds(cx)) else { return at_start(p, cx, clock_mode(c, true, true)) };
    at_start(p, cx, clock_mode(c, true, false))?;
    if !has(p, "volumes", START_LINE) {
        own_mut(p, "volumes").insert(START_LINE.into(), json!({"center": [round1(s[0]), round1(s[1]), round1(s[2])], "radius": 12.0}));
    }
    let go = clock_mode(c, true, true);
    match p.trigger_mut("clock_go") {
        Some(t) => {
            let list = t.value["actions"].as_array_mut().ok_or("the trigger clock_go isn't the rules' any more")?;
            if !list.contains(&go) {
                list.push(go);
            }
            Ok(())
        }
        None => add(p, "clock_go", trigger("airbox_exited", enters(START_LINE, cx), vec![], vec![go])),
    }
}

/// The zone around the car's start that `run_clock` waits for it to leave.
const START_LINE: &str = "start_line";

/// The clock rules act on: the level's own if it has one, else the world's (run by the level
/// when the world's own rules may be off), else a new one of a minute.
fn clock(p: &mut Project, cx: &Ctx, m: &mut Made) -> Result<String, String> {
    if let Some(c) = own_clock(p) {
        return Ok(c);
    }
    if let Some(c) = &cx.base_clock {
        if p.level["baseTriggers"] != "all" {
            run_clock(p, cx, c)?;
        }
        return Ok(c.clone());
    }
    own_mut(p, "timers").insert("clock".into(), json!({"time": 60000, "countUp": 0, "type": CLOCK}));
    let c = "level://timers/clock".to_string();
    run_clock(p, cx, &c)?;
    m.notes.push("the level had no clock: one of a minute was added (the Time limit rule sets it, and what happens at zero)".into());
    Ok(c)
}

/// Whether a rival (a start's `rival`, or one of `rivals`) is out to win the race.
fn races(r: &Value) -> bool {
    r["does"].as_str().is_some_and(|d| d.starts_with("race"))
}

fn checkpoints(p: &Project) -> Vec<String> {
    let mut n = 1;
    let mut out = vec![];
    while p.trigger(&format!("checkpoint{n}")).is_some() {
        out.push(format!("checkpoint{n}"));
        n += 1;
    }
    out
}

fn drop_actions(t: &mut Value, ty: &str) {
    if let Some(a) = t["actions"].as_array_mut() {
        a.retain(|x| x["type"] != ty);
    }
}

/// The HUD arrow from goal to goal: the first checkpoint's pickup at the start, each checkpoint
/// to the next one's, the last to the finish's (or the first again with laps). A goal without a
/// pickup turns the arrow off.
fn arrows(p: &mut Project, cx: &Ctx) -> Result<(), String> {
    let cps = checkpoints(p);
    let mark_of = |p: &Project, n: &str| Some(format!("{n}_mark")).filter(|m| has(p, "items", m));
    let finish = Some("finish_mark".to_string()).filter(|m| has(p, "items", m));
    let laps = p.trigger("lap").is_some();
    let first = cps.first().and_then(|c| mark_of(p, c)).or(if cps.is_empty() { finish.clone() } else { None });
    for (i, c) in cps.iter().enumerate() {
        let next = match cps.get(i + 1) {
            Some(n) => mark_of(p, n),
            None if laps => mark_of(p, &cps[0]),
            None => finish.clone(),
        };
        let a = arrow(next.as_deref());
        let a = if laps || rounds(cx) { always(a) } else { a };
        let t = &mut p.trigger_mut(c).unwrap().value;
        drop_actions(t, "target_arrow_set_target");
        t["actions"].as_array_mut().unwrap().push(a);
    }
    match first {
        Some(f) => start_arrow(p, cx, &f),
        None => Ok(()),
    }
}

// ---- the rules ---------------------------------------------------------------------------------

/// Adds a rule to the level as answered. On an error the level may be half changed: apply to a
/// copy (the editor does).
pub fn apply(id: &str, p: &mut Project, cx: &Ctx, v: &Values) -> Result<Made, String> {
    let mut m = Made::default();
    let flag = |k: &str| v.get(k).and_then(Value::as_bool).unwrap_or(false);
    let num = |k: &str| v.get(k).and_then(Value::as_i64).unwrap_or(0);
    let zero = |c: &str| json!({"timers": [c], "value": {"const": 0}, "op": "equal"});
    let before: Vec<String> = p.triggers.iter().map(|t| t.name.clone()).collect();
    match id {
        "finish" => {
            if p.trigger("finish").is_some() {
                return Err("the level has a finish line already (the trigger finish)".into());
            }
            let (z, new) = zone(p, cx, v, "zone", "finish", 60.0, 0.0)?;
            mark(p, cx, v, &z, new, "finish_mark", 53, &mut m);
            let (conds, a) = ending(p, cx, true, ("finish_text", "Finish!"))?;
            add(p, "finish", trigger("airbox_entered", enters(&z, cx), conds, a))?;
            arrows(p, cx)?;
            m.select = Some(("volumes".into(), z));
        }
        "checkpoint" => {
            let n = checkpoints(p).len() as i64 + 1;
            let name = format!("checkpoint{n}");
            let (z, new) = zone(p, cx, v, "zone", "checkpoint", 60.0, 0.0)?;
            let laps = p.trigger("lap").is_some();
            if let Some(mk) = mark(p, cx, v, &z, new, &format!("{name}_mark"), 23, &mut m) {
                if laps {
                    p.level["items"][&mk]["respawn"] = json!(5000);
                }
            }
            let progress = var(p, "progress");
            let line = text(p, &format!("{name}_text"), &format!("Checkpoint {n}"));
            let mut a = vec![var_op("add", &progress, 1), say(&line)];
            if ms(v, "seconds") > 0 {
                let c = clock(p, cx, &mut m)?;
                a.push(clock_op("add", &c, ms(v, "seconds")));
            }
            let mut conds = vec![var_is(&progress, n - 1)];
            if flag("last") {
                let (c2, a2) = ending(p, cx, true, ("finish_text", "Finish!"))?;
                conds.extend(c2);
                a.extend(a2);
            }
            if laps || rounds(cx) {
                a = a.into_iter().map(always).collect();
            }
            if laps {
                // the lap is over at this one now
                let t = &mut p.trigger_mut("lap").unwrap().value;
                t["param"]["value"] = json!({"const": n});
            }
            add(p, &name, trigger("airbox_entered", enters(&z, cx), conds, a))?;
            arrows(p, cx)?;
            m.select = Some(("volumes".into(), z));
        }
        "time_limit" => {
            let t = ms(v, "seconds").max(1000);
            let world_runs_it = own_clock(p).is_none() && cx.base_clock.is_some() && p.level["baseTriggers"] == "all";
            let c = clock(p, cx, &mut m)?;
            m.notes.clear();
            match c.strip_prefix("level://timers/") {
                Some(n) => p.level["timers"][n]["time"] = json!(t),
                None => {
                    let path = format!("{}/to", c.strip_prefix(&p.base_prefix()).ok_or("the world's clock isn't in this world")?);
                    p.set_patch(&path, "time", Some(json!(t)));
                }
            }
            if world_runs_it {
                m.notes.push("the world's own clock was set: its own rules end the level at zero".into());
            } else if p.trigger("timeout").is_some() || p.trigger("time_up").is_some() {
                m.notes.push("the level's clock was set (it ends the level at zero already)".into());
            } else {
                let (conds, a) = ending(p, cx, false, ("time_up_text", "Out of time!"))?;
                add(p, "time_up", trigger("timer_value_check", zero(&c), conds, a))?;
                m.select = Some(("triggers".into(), "time_up".into()));
            }
        }
        "clock_pickup" | "penalty_pickup" => {
            let bonus = id == "clock_pickup";
            let t = ms(v, "seconds").max(100);
            let (it, _) = pickup(p, cx, v, "pickup", ms(v, "respawn"))?;
            let c = clock(p, cx, &mut m)?;
            // one trigger for every pickup of the same seconds: the game keeps ten pickup triggers
            let name = format!("{}_{}s", if bonus { "time_bonus" } else { "time_penalty" }, secs_text(t).replace('.', "_"));
            let link = format!("level://items/{it}");
            match p.trigger_mut(&name) {
                Some(tr) => {
                    let list = tr.value["param"]["items"].as_array_mut().ok_or(format!("the trigger {name} isn't the rule's any more"))?;
                    if !list.iter().any(|x| x == &json!(link)) {
                        list.push(json!(link));
                    }
                }
                None => {
                    let line = text(p, &format!("{name}_text"), &format!("{}{} seconds", if bonus { "+" } else { "-" }, secs_text(t)));
                    let a = vec![always(clock_op(if bonus { "add" } else { "subtract" }, &c, t)), always(if bonus { say(&line) } else { warn(&line) })];
                    add(p, &name, trigger("item_pickup", takes(&it, cx), vec![], a))?;
                }
            }
            m.select = Some(("items".into(), it));
        }
        "collect" => {
            let names: Vec<String> = v.get("pickups").and_then(Value::as_array).map(|a| a.iter().filter_map(|x| x.as_str().map(str::to_string)).collect()).unwrap_or_default();
            if names.is_empty() {
                return Err("tick the pickups to collect. A level with none yet: place them first (+ Add > Pickup, here), then add this rule".into());
            }
            if let Some(n) = names.iter().find(|n| !has(p, "items", n)) {
                return Err(format!("the level has no pickup named {n}"));
            }
            if p.trigger("collect").is_some() {
                return Err("the level counts pickups already (the trigger collect): add to its list, or take it out first".into());
            }
            for n in &names {
                // one that came back would count twice
                if let Some(o) = p.level["items"][n].as_object_mut() {
                    o.remove("respawn");
                }
            }
            let got = counter(p, cx, "collected", &mut m)?;
            let one = text(p, "collect_text", "Got one!");
            let links: Vec<String> = names.iter().map(|n| format!("level://items/{n}")).collect();
            add(p, "collect", trigger("item_pickup", json!({"items": links, "cars": [cx.car]}), vec![], vec![always(var_op("add", &got, 1)), always(say(&one))]))?;
            let (conds, a) = if flag("win") {
                ending(p, cx, true, ("collect_all_text", "That's all of them!"))?
            } else {
                (vec![], vec![say(&text(p, "collect_all_text", "That's all of them!"))])
            };
            add(p, "collect_all", trigger("variable_value_check", json!({"variables": [got], "value": {"const": names.len()}, "op": "equal"}), conds, a))?;
            m.select = Some(("triggers".into(), "collect".into()));
        }
        "deliver" | "bomb_run" | "gadget_gate" => {
            let stem = match id {
                "deliver" => "carry",
                "bomb_run" => "bomb",
                _ => "gate",
            };
            if p.trigger(&format!("{stem}_home")).is_some() {
                return Err(format!("the level has this rule already (the trigger {stem}_home)"));
            }
            let (it, new_it) = pickup(p, cx, v, "pickup", 0)?;
            // a new zone beside a new pickup, not on it: it is for somewhere else
            let (z, new_z) = zone(p, cx, v, "zone", if id == "gadget_gate" { "gate" } else { "home" }, 50.0, if new_it { 120.0 } else { 0.0 })?;
            let mk = mark(p, cx, v, &z, new_z, &format!("{stem}_mark"), 53, &mut m);
            if new_it && new_z {
                m.notes.push(format!("{z} was put beside {it}: move it to where the thing should go"));
            }
            let holds = json!({"type": "item_pickup", "param": takes(&it, cx)});
            let mut taken = vec![always(arrow(mk.as_deref()))];
            let (mut conds, mut home) = ending(
                p,
                cx,
                true,
                match id {
                    "deliver" => ("carry_home_text", "Delivered!"),
                    "bomb_run" => ("bomb_home_text", "Defused!"),
                    _ => ("gate_open_text", "The gate opens!"),
                },
            )?;
            conds.insert(0, holds.clone());
            if id == "gadget_gate" {
                let what = items::label(p.level["items"][&it]["id"].as_i64().unwrap_or(0));
                let shut = text(p, "gate_text", "Gate closed!");
                let need = text(p, "gate_needs_text", &format!("It opens for a car with the {what}"));
                // said only to a car without it: "none" of the conditions holds
                let mut closed = trigger("airbox_entered", enters(&z, cx), vec![holds], vec![always(warn(&shut)), always(small(&need))]);
                closed["mode"] = json!("none");
                add(p, "gate_closed", closed)?;
            } else {
                let got = text(p, &format!("{stem}_text"), if id == "bomb_run" { "It's ticking!" } else { "Got it! Bring it home" });
                taken.push(always(if id == "bomb_run" { warn(&got) } else { say(&got) }));
                add(p, &format!("{stem}_dropped"), trigger("item_dropped", takes(&it, cx), vec![], vec![always(arrow(Some(&it)))]))?;
            }
            if id == "bomb_run" {
                own_mut(p, "timers").insert("fuse".into(), json!({"time": ms(v, "seconds").max(1000), "countUp": 0, "type": CLOCK2}));
                let fuse = "level://timers/fuse";
                // (the fuse starts once: it doesn't stop when the bomb is dropped)
                taken.push(clock_mode(fuse, true, true));
                home.insert(0, clock_mode(fuse, true, false));
                let (c2, a2) = ending(p, cx, false, ("bomb_off_text", "Boom!"))?;
                add(p, "bomb_off", trigger("timer_value_check", zero(fuse), c2, a2))?;
                // no HUD of the game's shows a second clock: the last seconds are said
                let left = (ms(v, "seconds").max(1000) / 2).min(10000);
                let hurry = text(p, "bomb_hurry_text", &format!("{} seconds!", secs_text(left)));
                add(p, "bomb_hurry", trigger("timer_value_check", json!({"timers": [fuse], "value": {"const": left}, "op": "less"}), vec![], vec![warn(&hurry)]))?;
                at_start(p, cx, clock_mode(fuse, false, false))?;
            }
            start_arrow(p, cx, &it)?;
            add(p, &format!("{stem}_taken"), trigger("item_pickup", takes(&it, cx), vec![], taken))?;
            add(p, &format!("{stem}_home"), trigger("airbox_entered", enters(&z, cx), conds, home))?;
            m.select = Some(if new_z { ("volumes".into(), z) } else { ("items".into(), it) });
        }
        "stunt_goal" => {
            if p.trigger("stunt_goal").is_some() {
                return Err("the level has a stunt score already (the trigger stunt_goal)".into());
            }
            let (conds, a) = ending(p, cx, true, ("stunt_goal_text", "Score reached!"))?;
            let param = json!({"op": "greater", "var": {"var": 2, "cars": [cx.car]}, "value": {"const": (num("points") - 1).max(0)}});
            add(p, "stunt_goal", trigger("code_variable_value_check", param, conds, a))?;
            m.select = Some(("triggers".into(), "stunt_goal".into()));
        }
        "message" => {
            let (z, _) = zone(p, cx, v, "zone", "message", 40.0, 0.0)?;
            let name = p.free_name("triggers", "message");
            let line = text(p, &format!("{name}_text"), v.get("text").and_then(Value::as_str).unwrap_or(""));
            let mut shown = say(&line);
            shown["data"]["what"] = json!(if matches!(num("style"), 1 | 6) { num("style") } else { 2 });
            add(p, &name, trigger("airbox_entered", enters(&z, cx), vec![], vec![shown]))?;
            m.select = Some(("volumes".into(), z));
        }
        "difficulty" => {
            if ["difficulty_easy", "difficulty_hard", "difficulty_expert"].iter().any(|n| p.trigger(n).is_some()) {
                return Err("the level has this rule already (the triggers difficulty_...)".into());
            }
            if own_clock(p).is_none() && cx.base_clock.is_some() && p.level["baseTriggers"] == "all" && cx.mode == "challenge" {
                m.notes.push("this world's own rules change its clock by the difficulty too: these come on top".into());
            }
            let c = clock(p, cx, &mut m)?;
            for (name, level, op, key) in [("difficulty_easy", 0, "add", "easy"), ("difficulty_hard", 2, "subtract", "hard"), ("difficulty_expert", 3, "subtract", "expert")] {
                if ms(v, key) > 0 {
                    let cond = json!({"type": "code_variable_value_check", "param": {"op": "equal", "var": {"var": 200, "arg": 0}, "value": {"const": level}}});
                    add(p, name, trigger("level_start", Value::Null, vec![cond], vec![clock_op(op, &c, ms(v, key))]))?;
                    m.select.get_or_insert(("triggers".into(), name.into()));
                }
            }
            if m.select.is_none() {
                return Err("every difficulty at 0 seconds: nothing to add".into());
            }
        }
        "park" => {
            let (z, new) = zone(p, cx, v, "zone", "parking", 25.0, 0.0)?;
            let name = p.free_name("triggers", "park");
            mark(p, cx, v, &z, new, &format!("{name}_mark"), 54, &mut m);
            let (conds, a) = ending(p, cx, true, (&format!("{name}_text"), "Parked!"))?;
            add(p, &name, trigger("airbox_stop_in", enters(&z, cx), conds, a))?;
            m.select = Some(("volumes".into(), z));
        }
        "air_time" => {
            if p.trigger("big_air").is_some() {
                return Err("the level has this rule already (the trigger big_air)".into());
            }
            let c = clock(p, cx, &mut m)?;
            let t = ms(v, "seconds").max(100);
            let line = text(p, "big_air_text", &format!("Big air! +{} seconds", secs_text(t)));
            let flying = var(p, "airborne");
            let mut tr = trigger(
                "player_vehicle_in_air",
                json!({"unused": 0, "time": ms(v, "air").max(100), "inAir": 0}),
                vec![],
                vec![always(clock_op("add", &c, t)), always(say(&line)), always(var_op("set", &flying, 1))],
            );
            // run when the car lands; without one that can run again the trigger would be done after the first jump
            tr["elseActions"] = json!([always(var_op("set", &flying, 0))]);
            add(p, "big_air", tr)?;
            m.select = Some(("triggers".into(), "big_air".into()));
        }
        "fragile" => {
            if p.trigger("fragile").is_some() {
                return Err("the level has this rule already (the trigger fragile)".into());
            }
            let (conds, a) = ending(p, cx, false, ("fragile_text", "Too much damage!"))?;
            // saved: the game's own note of each car's health, one a car
            add(p, "fragile", trigger("vehicle_damage", json!({"cars": [cx.car], "test": "damage_below", "amount": num("below").clamp(2, 100), "saved": [0]}), conds, a))?;
            m.select = Some(("triggers".into(), "fragile".into()));
        }
        "laps" => {
            let cps = checkpoints(p);
            if cps.len() < 2 {
                return Err("laps go through the level's checkpoints: add two or more first (the Checkpoint rule)".into());
            }
            if p.trigger("lap").is_some() {
                return Err("the level has laps already (the triggers lap and laps_done)".into());
            }
            let progress = var(p, "progress");
            let laps = counter(p, cx, "laps", &mut m)?;
            for c in &cps {
                // every lap, not only the first; their pickups back in time for the next
                let t = &mut p.trigger_mut(c).unwrap().value;
                if let Some(a) = t["actions"].as_array_mut() {
                    for x in a.iter_mut() {
                        x["count"] = json!("always");
                    }
                }
                let mk = format!("{c}_mark");
                if has(p, "items", &mk) {
                    p.level["items"][&mk]["respawn"] = json!(5000);
                }
            }
            let line = text(p, "lap_text", "Lap!");
            add(
                p,
                "lap",
                trigger("variable_value_check", json!({"variables": [progress], "value": {"const": cps.len()}, "op": "equal"}), vec![], vec![always(var_op("set", &progress, 0)), always(var_op("add", &laps, 1)), always(say(&line))]),
            )?;
            let (conds, a) = ending(p, cx, true, ("laps_done_text", "Race over!"))?;
            add(p, "laps_done", trigger("variable_value_check", json!({"variables": [laps], "value": {"const": num("laps").max(1)}, "op": "equal"}), conds, a))?;
            arrows(p, cx)?;
            m.select = Some(("triggers".into(), "lap".into()));
        }
        "hold" => {
            if p.trigger("hold_won").is_some() {
                return Err("the level has this rule already (the trigger hold_won)".into());
            }
            let (z, new) = zone(p, cx, v, "zone", "hill", 50.0, 0.0)?;
            mark(p, cx, v, &z, new, "hold_mark", 19, &mut m);
            own_mut(p, "timers").insert("hold".into(), json!({"time": ms(v, "seconds").max(1000), "countUp": 0, "type": CLOCK2}));
            let hold = "level://timers/hold";
            let line = text(p, "hold_text", "Hold it!");
            at_start(p, cx, clock_mode(hold, true, false))?;
            add(p, "hold_in", trigger("airbox_entered", enters(&z, cx), vec![], vec![always(clock_mode(hold, true, true)), always(say(&line))]))?;
            let back = text(p, "hold_out_text", "Get back in the zone!");
            add(p, "hold_out", trigger("airbox_exited", enters(&z, cx), vec![], vec![always(clock_mode(hold, true, false)), always(warn(&back))]))?;
            // no HUD of the game's shows a second clock: halfway is said
            let half = text(p, "hold_half_text", "Halfway there!");
            add(p, "hold_half", trigger("timer_value_check", json!({"timers": [hold], "value": {"const": ms(v, "seconds").max(1000) / 2}, "op": "less"}), vec![], vec![say(&half)]))?;
            let (conds, a) = ending(p, cx, true, ("hold_won_text", "The zone is yours!"))?;
            add(p, "hold_won", trigger("timer_value_check", zero(hold), conds, a))?;
            m.select = Some(("volumes".into(), z));
        }
        "pit_stop" => {
            let (z, new) = zone(p, cx, v, "zone", "pit", 40.0, 0.0)?;
            let name = p.free_name("triggers", "pit_stop");
            if let Some(mk) = mark(p, cx, v, &z, new, &format!("{name}_mark"), 1, &mut m) {
                p.level["items"][&mk]["respawn"] = json!(5000);
            }
            let line = text(p, "pit_stop_text", "Repaired and refuelled!");
            // health far over full, then the turbo: setting the turbo is what brings the health
            // back down to the car's most (SetCodeVariable 3, as in the original)
            add(p, &name, trigger("airbox_entered", enters(&z, cx), vec![], vec![always(car_var("set", 1, cx, 100000)), always(car_var("set", 3, cx, 30000)), always(say(&line))]))?;
            m.select = Some(("volumes".into(), z));
        }
        "locked_gate" => {
            let (it, new_it) = pickup(p, cx, v, "pickup", 0)?;
            let given = v.get("wall").and_then(Value::as_str).unwrap_or("").to_string();
            let wall = if given.is_empty() {
                // across the way the camera looks, and some way past a key put here too
                let (s, c) = cx.yaw.sin_cos();
                let on = if new_it { 90.0 } else { 0.0 };
                let post = |side: f64| json!([round1(cx.here[0] + c * side - s * on), round1(cx.here[1]), round1(cx.here[2] - s * side - c * on)]);
                let n = p.free_name("walls", "gate");
                own_mut(p, "walls").insert(n.clone(), json!({"posts": [post(-45.0), post(45.0)], "ring": false, "show": "always", "color": "#30a0ff"}));
                if new_it {
                    m.notes.push(format!("{n} was put just past {it}: move it across the road it is to close (Every post to the ground sets it on it), and the key to where it is to be found"));
                }
                n
            } else if has(p, "walls", &given) {
                given
            } else {
                return Err(format!("the level has no wall named {given}"));
            };
            let open = p.free_name("variables", &format!("{wall}_open"));
            let link = var(p, &open);
            own_mut(p, "walls")[&wall]["opens"] = json!({"variable": link, "at": 1});
            let shown = if v.get("scene") == Some(&json!(true)) { before_wall(&p.level["walls"][&wall], cx.here) } else { None };
            let name = p.free_name("triggers", "gate_key");
            let mut a = vec![var_op("set", &link, 1)];
            if shown.is_none() {
                let line = text(p, "gate_opens_text", "The gate is open!");
                a.push(say(&line));
            }
            if rounds(cx) {
                // (shut again for the next round)
                at_start(p, cx, var_op("set", &link, 0))?;
                a = a.into_iter().map(always).collect();
            }
            add(p, &name, trigger("item_pickup", takes(&it, cx), vec![], a))?;
            if let Some(view) = shown {
                let n = p.free_name("cutscenes", &format!("{wall}_opens"));
                own_mut(p, "cutscenes").insert(n.clone(), json!({"plays": {"variable": link, "at": 1}, "back": "glide", "shots": [{"seconds": 3.5, "in": "glide", "text": "The gate is open!", "views": [view]}]}));
                m.notes.push(format!("the cutscene {n} shows it open. Move the wall, and its camera stays: pick {n} to place it again"));
            }
            m.select = Some(("walls".into(), wall));
        }
        "cutscene" => {
            let (z, _) = zone(p, cx, v, "zone", "scene", 60.0, 0.0)?;
            let given = v.get("scene").and_then(Value::as_str).unwrap_or("").to_string();
            let n = if given.is_empty() {
                let n = p.free_name("cutscenes", "scene");
                own_mut(p, "cutscenes").insert(n.clone(), json!({"back": "glide", "shots": [{"seconds": 5, "in": "glide", "orbit": {"around": cx.car, "radius": 28, "height": 8, "from": 140, "turn": 80}}]}));
                n
            } else if has(p, "cutscenes", &given) {
                given
            } else {
                return Err(format!("the level has no cutscene named {given}"));
            };
            if let Some(t) = v.get("text").and_then(Value::as_str).map(str::trim).filter(|t| !t.is_empty()) {
                if t.chars().count() > 120 {
                    return Err("what a cutscene says has 120 letters at most: put the rest into another shot".into());
                }
                p.level["cutscenes"][&n]["shots"][0]["text"] = json!(t);
            }
            let seen = p.free_name("variables", &format!("{n}_plays"));
            let link = var(p, &seen);
            p.level["cutscenes"][&n]["plays"] = json!({"variable": link, "at": 1});
            let name = p.free_name("triggers", &format!("{n}_zone"));
            let mut a = vec![var_op("set", &link, 1)];
            if rounds(cx) {
                at_start(p, cx, var_op("set", &link, 0))?;
                a = a.into_iter().map(always).collect();
            }
            add(p, &name, trigger("airbox_entered", enters(&z, cx), vec![], a))?;
            m.notes.push(format!("{n} plays as the car drives into {z}. Its shots are your camera's: fly to a place, pick {n}, and press Take what I see now"));
            m.select = Some(("cutscenes".into(), n));
        }
        "race" => {
            let mut rivals: Vec<String> = p.own("starts").iter().filter(|(_, s)| races(&s["rival"])).map(|(n, _)| format!("level://starts/{n}")).collect();
            rivals.extend(p.own("rivals").iter().filter(|(_, r)| races(r)).map(|(l, _)| l.to_string()));
            if rivals.is_empty() {
                return Err("no rival of the level races yet: add one (+ Add > Rival, here) and have it race (It does: Races)".into());
            }
            // as it was made before, for fewer of them
            let old: Vec<String> = p.triggers.iter().map(|t| t.name.clone()).filter(|n| n.strip_prefix("rival").is_some_and(|r| r.trim_start_matches(|c: char| c.is_ascii_digit()).trim_start_matches('_').len() < r.len() && ["_won", "_half", "_lap"].iter().any(|e| r.ends_with(e)))).collect();
            for n in &old {
                p.remove_trigger(n);
            }
            let zone_of = |p: &Project, t: &str| p.trigger(t).and_then(|t| t.value["param"]["volumes"][0].as_str().map(str::to_string));
            let cps = checkpoints(p);
            let by = |zone: &str, cars: &[String]| json!({"volumes": [zone], "cars": cars});
            if let Some(laps) = p.trigger("laps_done").and_then(|t| t.value["param"]["value"]["const"].as_i64()) {
                // a rival's lap: past the checkpoint half way, then past the last one
                let (half, end) = match (cps.get((cps.len().max(1) - 1) / 2).and_then(|c| zone_of(p, c)), cps.last().and_then(|c| zone_of(p, c))) {
                    (Some(a), Some(b)) if a != b => (a, b),
                    _ => return Err("the laps go through two checkpoints or more, each with a zone of its own: they aren't as the rule made them".into()),
                };
                for (i, r) in rivals.iter().enumerate() {
                    let n = i + 1;
                    let (at, done) = (var(p, &format!("rival{n}_half")), var(p, &format!("rival{n}_laps")));
                    let one = std::slice::from_ref(r);
                    add(p, &format!("rival{n}_half"), trigger("airbox_entered", by(&half, one), vec![], vec![always(var_op("set", &at, 1))]))?;
                    add(p, &format!("rival{n}_lap"), trigger("airbox_entered", by(&end, one), vec![var_is(&at, 1)], vec![always(var_op("set", &at, 0)), always(var_op("add", &done, 1))]))?;
                    let (conds, a) = ending(p, cx, false, ("rival_won_text", "A rival beat you!"))?;
                    add(p, &format!("rival{n}_won"), trigger("variable_value_check", json!({"variables": [done], "value": {"const": laps}, "op": "equal"}), conds, a))?;
                }
                m.select = Some(("triggers".into(), "rival1_lap".into()));
            } else {
                let last = cps.last().filter(|c| p.trigger(c).is_some_and(|t| t.value.to_string().contains("finish_text")));
                let Some(z) = zone_of(p, "finish").or_else(|| last.and_then(|c| zone_of(p, c))) else {
                    return Err("there is nothing to win yet: add the Finish line, or checkpoints and Laps, first".into());
                };
                let (conds, a) = ending(p, cx, false, ("rival_won_text", "A rival beat you!"))?;
                add(p, "rival_won", trigger("airbox_entered", by(&z, &rivals), conds, a))?;
                m.select = Some(("triggers".into(), "rival_won".into()));
            }
            m.notes.push(format!("{} to beat", if rivals.len() == 1 { "1 rival".to_string() } else { format!("{} rivals", rivals.len()) }));
            if !p.own("routes").iter().any(|(_, r)| r["race"] == true) {
                m.notes.push("they have no route yet: + Add > Wall or route > Route, along the course (tick \"the race goes along it\")".into());
            }
        }
        "hazard" => {
            let (z, _) = zone(p, cx, v, "zone", "danger", 40.0, 0.0)?;
            let name = p.free_name("triggers", "hazard");
            let line = text(p, "hazard_text", "Danger!");
            // a share, not points: cars differ in how much health they have (the one tried has 1000)
            let keeps = num("keeps").clamp(1, 99) as f64 / 100.0;
            let hit = act("code_variable_modify_value", json!({"op": "multiply", "var": {"var": 1, "cars": [cx.car]}, "value": {"const": keeps}}));
            add(p, &name, trigger("airbox_entered", enters(&z, cx), vec![], vec![always(hit), always(warn(&line))]))?;
            m.select = Some(("volumes".into(), z));
        }
        "start_gadget" => {
            // a pickup of the level's own: the game loads only the gadgets a level has pickups of
            // (tried: one handed over by its number alone never arrives)
            let (it, _) = pickup(p, cx, v, "pickup", 0)?;
            at_start(p, cx, after(act("vehicle_give_item", json!({"what": 0, "item": format!("level://items/{it}"), "cars": [cx.car]})), 500))?;
            m.select = Some(("items".into(), it));
        }
        _ => return Err(format!("no rule named {id}")),
    }
    // a zone the car starts in (tried in the game: it never fired there until the car had left)
    let zones: Vec<String> = p.triggers.iter().filter(|t| !before.contains(&t.name)).flat_map(|t| t.value["param"]["volumes"].as_array().cloned().unwrap_or_default()).filter_map(|z| z.as_str()?.strip_prefix("level://volumes/").map(str::to_string)).filter(|z| z != START_LINE).collect();
    for z in zones.iter().collect::<std::collections::BTreeSet<_>>() {
        if starts_in(p, cx, z) {
            m.notes.push(format!("the car starts inside {z}: the game notices a car coming in, so this counts once the car has left and come back. Move the zone off the start"));
        }
    }
    Ok(m)
}

#[cfg(test)]
mod tests {
    use super::*;

    fn project() -> Project {
        let d = std::env::temp_dir().join(format!("hwvx-rules-{}-{:?}", std::process::id(), std::thread::current().id()));
        let _ = std::fs::remove_dir_all(&d);
        std::fs::create_dir_all(&d).unwrap();
        std::fs::write(d.join("level.jsonc"), r#"{"format_version": 1, "id": "uid://t", "name": "T", "mode": "challenge", "extends": "base://mcp/track/39", "world": "worlds_\\sp_\\chal1_\\ch1_l2", "baseTriggers": "all", "triggers": []}"#).unwrap();
        Project::load(&d).unwrap()
    }

    fn cx() -> Ctx {
        Ctx { mode: "challenge".into(), car: "base://ch1_l2/world_0/World/0/tileCars/0".into(), base_clock: None, base_counter: None, start: Some([0.0, 2.0, -700.0]), here: [100.0, 4.0, -700.0], quad: 18, pickups_ok: true, yaw: 0.0 }
    }

    /// The rule with its questions answered the usual way.
    fn plain(p: &mut Project, cx: &Ctx, id: &str) -> Result<Made, String> {
        let v = defaults(rule(id).unwrap(), p);
        apply(id, p, cx, &v)
    }

    fn go(p: &mut Project, id: &str, change: impl FnOnce(&mut Values)) -> Made {
        let mut v = defaults(rule(id).unwrap(), p);
        change(&mut v);
        apply(id, p, &cx(), &v).unwrap_or_else(|e| panic!("{id}: {e}"))
    }

    #[test]
    fn every_rule_has_its_questions_once() {
        for r in &RULES {
            let keys: Vec<&str> = r.inputs.iter().map(Input::key).collect();
            let mut u = keys.clone();
            u.sort();
            u.dedup();
            assert_eq!(u.len(), keys.len(), "{}", r.id);
            assert!(!r.what.is_empty() && !r.seen.is_empty());
        }
        let mut ids: Vec<&str> = RULES.iter().map(|r| r.id).collect();
        ids.sort();
        ids.dedup();
        assert_eq!(ids.len(), RULES.len());
    }

    #[test]
    fn checkpoints_chain_and_point_on() {
        let mut p = project();
        go(&mut p, "checkpoint", |_| {});
        go(&mut p, "checkpoint", |v| {
            v.insert("seconds".into(), json!(5));
        });
        go(&mut p, "finish", |_| {});
        let c1 = &p.trigger("checkpoint1").unwrap().value;
        let c2 = &p.trigger("checkpoint2").unwrap().value;
        assert_eq!(c1["conditions"][0]["param"]["value"]["const"], 0);
        assert_eq!(c2["conditions"][0]["param"]["value"]["const"], 1);
        // each points at the next goal's pickup, the start at the first
        let to = |t: &Value| t["actions"].as_array().unwrap().iter().find(|a| a["type"] == "target_arrow_set_target").unwrap()["data"]["target"].clone();
        assert_eq!(to(c1), "level://items/checkpoint2_mark");
        assert_eq!(to(c2), "level://items/finish_mark");
        let start = &p.trigger("rules_start").unwrap().value;
        assert_eq!(to(start), "level://items/checkpoint1_mark");
        // the seconds made a clock, as the level had none: shown by the same trigger, running
        // once the car is off its start
        assert!(p.level["timers"]["clock"].is_object());
        assert!(start["actions"].as_array().unwrap().iter().any(|a| a["type"] == "timer_change_mode" && a["data"]["run"] == "pause"));
        assert_eq!(p.triggers.iter().filter(|t| t.value["type"] == "level_start").count(), 1);
        let go = &p.trigger("clock_go").unwrap().value;
        assert_eq!((go["type"].as_str(), go["actions"][0]["data"]["run"].as_str()), (Some("airbox_exited"), Some("resume")));
        assert_eq!(p.level["volumes"]["start_line"]["center"], json!([0.0, 2.0, -700.0]));
        assert_eq!(c2["actions"].as_array().unwrap().iter().filter(|a| a["type"] == "timer_change_value").count(), 1);
    }

    #[test]
    fn laps_make_the_checkpoints_count_again() {
        let mut p = project();
        assert!(plain(&mut p, &cx(), "laps").is_err());
        go(&mut p, "checkpoint", |_| {});
        go(&mut p, "checkpoint", |_| {});
        go(&mut p, "laps", |_| {});
        for c in ["checkpoint1", "checkpoint2"] {
            assert!(p.trigger(c).unwrap().value["actions"].as_array().unwrap().iter().all(|a| a["count"] == "always"), "{c}");
            assert_eq!(p.level["items"][format!("{c}_mark")]["respawn"], 5000);
        }
        assert_eq!(p.trigger("lap").unwrap().value["param"]["value"]["const"], 2);
        // the last one points at the first again; one added later moves the lap's end
        let last = &p.trigger("checkpoint2").unwrap().value;
        assert!(last["actions"].as_array().unwrap().iter().any(|a| a["data"]["target"] == "level://items/checkpoint1_mark"));
        go(&mut p, "checkpoint", |_| {});
        assert_eq!(p.trigger("lap").unwrap().value["param"]["value"]["const"], 3);
        assert!(p.trigger("checkpoint3").unwrap().value["actions"].as_array().unwrap().iter().all(|a| a["count"] == "always"));
    }

    #[test]
    fn rivals_race_by_the_finish_or_by_laps() {
        let mut p = project();
        p.level["starts"] = json!({"a": {"pos": [0, 0, 0], "port": 0, "rival": {"does": "race"}}, "b": {"pos": [9, 0, 0], "port": 0, "rival": {"does": "race and fight"}}, "c": {"pos": [9, 0, 0], "port": 0, "rival": {"does": "hunt"}}});
        assert!(plain(&mut p, &cx(), "race").unwrap_err().contains("nothing to win"));
        go(&mut p, "finish", |_| {});
        let m = go(&mut p, "race", |_| {});
        let t = &p.trigger("rival_won").unwrap().value;
        assert_eq!(t["param"], json!({"volumes": ["level://volumes/finish1"], "cars": ["level://starts/a", "level://starts/b"]}));
        assert!(t["actions"].as_array().unwrap().iter().any(|a| a["type"] == "end_level" && a["data"]["result"] == 0));
        assert!(m.notes.iter().any(|n| n.contains("2 rivals")) && m.notes.iter().any(|n| n.contains("no route yet")));
        // round a circuit: each counts its own laps, by the checkpoint half way and the last
        let mut p = project();
        for _ in 0..3 {
            go(&mut p, "checkpoint", |_| {});
        }
        go(&mut p, "laps", |v| {
            v.insert("laps".into(), json!(4));
        });
        p.level["starts"] = json!({"a": {"pos": [0, 0, 0], "port": 0, "rival": {"does": "race"}}});
        go(&mut p, "race", |_| {});
        assert_eq!(p.trigger("rival1_half").unwrap().value["param"]["volumes"][0], "level://volumes/checkpoint2");
        assert_eq!(p.trigger("rival1_lap").unwrap().value["param"]["volumes"][0], "level://volumes/checkpoint3");
        assert_eq!(p.trigger("rival1_won").unwrap().value["param"]["value"]["const"], 4);
        // one more, and the rule again: worked out anew, nothing twice
        p.level["starts"]["b"] = json!({"pos": [9, 0, 0], "port": 0, "rival": {"does": "race"}});
        go(&mut p, "race", |_| {});
        let n = |e: &str| p.triggers.iter().filter(|t| t.name.starts_with("rival") && t.name.ends_with(e)).count();
        assert_eq!((n("_half"), n("_lap"), n("_won")), (2, 2, 2));
        assert_eq!(p.trigger("rival2_lap").unwrap().value["param"]["cars"], json!(["level://starts/b"]));
    }

    #[test]
    fn a_locked_gate_opens_by_its_key() {
        let mut p = project();
        let m = go(&mut p, "locked_gate", |_| {});
        assert_eq!(m.select, Some(("walls".into(), "gate1".into())));
        let w = &p.level["walls"]["gate1"];
        assert_eq!(w["opens"], json!({"variable": "level://variables/gate1_open1", "at": 1}));
        // past the key, across the view
        assert_eq!(w["posts"], json!([[55.0, 4.0, -790.0], [145.0, 4.0, -790.0]]));
        let t = &p.trigger("gate_key1").unwrap().value;
        assert_eq!((t["type"].as_str(), t["actions"][0]["data"]["variables"][0].as_str()), (Some("item_pickup"), Some("level://variables/gate1_open1")));
        // one that is there already
        p.level["walls"]["mine"] = json!({"posts": [[0, 0, 0], [9, 0, 0]]});
        go(&mut p, "locked_gate", |v| {
            v.insert("wall".into(), json!("mine"));
        });
        assert!(p.level["walls"]["mine"]["opens"].is_object() && p.level["walls"].as_object().unwrap().len() == 2);
        // seen as it opens, from the side the key is on
        let c = &p.level["cutscenes"]["gate1_opens1"];
        assert_eq!(c["plays"], json!({"variable": "level://variables/gate1_open1", "at": 1}));
        let v = &c["shots"][0]["views"][0];
        assert_eq!(v["look"], json!([100.0, 13.0, -790.0]));
        assert!(v["eye"][2].as_f64().unwrap() > -790.0 && c["shots"][0]["text"] == "The gate is open!");
        assert!(p.level["strings"].get("gate_opens_text").is_none());
        let mut p = project();
        go(&mut p, "locked_gate", |v| {
            v.insert("scene".into(), json!(false));
        });
        assert!(p.level.get("cutscenes").is_none() && p.level["strings"]["gate_opens_text"] == "The gate is open!");
    }

    #[test]
    fn a_cutscene_plays_in_a_zone() {
        let mut p = project();
        let m = go(&mut p, "cutscene", |v| {
            v.insert("text".into(), json!("Look at that!"));
        });
        assert_eq!(m.select, Some(("cutscenes".into(), "scene1".into())));
        let c = p.level["cutscenes"]["scene1"].clone();
        assert_eq!(c["plays"], json!({"variable": "level://variables/scene1_plays1", "at": 1}));
        assert!(c["shots"][0]["text"] == "Look at that!" && c["shots"][0]["orbit"]["around"] == cx().car);
        let t = &p.trigger("scene1_zone1").unwrap().value;
        assert_eq!((t["type"].as_str(), t["actions"][0]["data"]["variables"][0].as_str()), (Some("airbox_entered"), Some("level://variables/scene1_plays1")));
        // for one that is there: its shots stay, it plays as this says
        p.level["cutscenes"]["mine"] = json!({"plays": "start", "shots": [{"views": [{"eye": [0, 0, 0], "look": [0, 0, 9]}]}]});
        go(&mut p, "cutscene", |v| {
            v.insert("scene".into(), json!("mine"));
        });
        assert_eq!(p.level["cutscenes"]["mine"], json!({"plays": {"variable": "level://variables/mine_plays1", "at": 1}, "shots": [{"views": [{"eye": [0, 0, 0], "look": [0, 0, 9]}]}]}));
        assert_eq!(p.level["cutscenes"].as_object().unwrap().len(), 2);
    }

    #[test]
    fn stopwatches_of_the_same_seconds_share_a_trigger() {
        let mut p = project();
        go(&mut p, "clock_pickup", |_| {});
        go(&mut p, "clock_pickup", |_| {});
        go(&mut p, "clock_pickup", |v| {
            v.insert("seconds".into(), json!(2.5));
        });
        go(&mut p, "penalty_pickup", |_| {});
        assert_eq!(p.trigger("time_bonus_10s").unwrap().value["param"]["items"].as_array().unwrap().len(), 2);
        assert!(p.trigger("time_bonus_2_5s").is_some() && p.trigger("time_penalty_5s").is_some());
        assert_eq!(p.level["items"]["time_bonus1"]["id"], 70);
        assert_eq!(p.level["items"]["time_penalty1"]["id"], 76);
        assert_eq!(p.level["strings"]["time_bonus_2_5s_text"], "+2.5 seconds");
        assert_eq!(p.triggers.iter().filter(|t| t.value["type"] == "item_pickup").count(), 3);
    }

    #[test]
    fn a_place_without_pickups_is_said_not_made() {
        let mut p = project();
        let dry = Ctx { pickups_ok: false, ..cx() };
        let e = plain(&mut p, &dry, "clock_pickup").unwrap_err();
        assert!(e.contains("none of the world's quadrants"), "{e}");
        // a zone still goes there, without its mark, and says so
        let mut q = project();
        let m = plain(&mut q, &dry, "park").unwrap();
        assert!(q.level["items"].as_object().is_none_or(|i| i.is_empty()));
        assert!(m.notes.iter().any(|n| n.contains("no pickup to mark it")), "{:?}", m.notes);
    }

    #[test]
    fn the_level_ends_once_and_by_its_mode() {
        let mut p = project();
        go(&mut p, "finish", |_| {});
        go(&mut p, "fragile", |_| {});
        let f = &p.trigger("finish").unwrap().value;
        assert_eq!(f["conditions"][0]["param"]["variables"][0], "level://variables/done");
        assert!(f["actions"].as_array().unwrap().iter().any(|a| a["type"] == "end_level" && a["data"]["result"] == 4));
        assert!(p.trigger("fragile").unwrap().value["actions"].as_array().unwrap().iter().any(|a| a["type"] == "end_level" && a["data"]["result"] == 0));
        let mut b = project();
        let battle = Ctx { mode: "battle".into(), ..cx() };
        plain(&mut b, &battle, "finish").unwrap();
        assert!(b.trigger("finish").unwrap().value["actions"].as_array().unwrap().iter().any(|a| a["type"] == "round_complete" && a["data"]["player"] == 1));
    }

    /// The game arms a zone only once its car is outside it: a zone the car starts in says so.
    #[test]
    fn a_zone_the_car_starts_in() {
        let mut p = project();
        let here = Ctx { here: [10.0, 2.0, -700.0], ..cx() };
        let m = apply("message", &mut p, &here, &defaults(rule("message").unwrap(), &project())).unwrap();
        assert!(m.notes.iter().any(|n| n.contains("starts inside")), "{:?}", m.notes);
        let v = defaults(rule("hold").unwrap(), &p);
        let m = apply("hold", &mut p, &here, &v).unwrap();
        assert_eq!(m.notes.iter().filter(|n| n.contains("starts inside hill1")).count(), 1, "{:?}", m.notes);
        // away from the start: no word of it
        let mut q = project();
        assert!(go(&mut q, "message", |_| {}).notes.is_empty());
        assert!(go(&mut q, "hold", |_| {}).notes.is_empty());
    }

    /// The HUD's one counter: a level's own variable bound to it, or the world's when its rules
    /// are off; the first rule to ask has it.
    #[test]
    fn counts_go_on_the_hud() {
        let mut p = project();
        go(&mut p, "clock_pickup", |_| {});
        let m = go(&mut p, "collect", |v| {
            v.insert("pickups".into(), json!(["time_bonus1"]));
        });
        assert!(m.notes.iter().any(|n| n.contains("on the HUD")), "{:?}", m.notes);
        assert_eq!(p.level["variables"]["collected"], json!({"value": 0, "active": 1, "id": 12, "mode": {}}));
        assert!(p.trigger("rules_start").unwrap().value["actions"].as_array().unwrap().iter().any(|a| a["type"] == "variable_change_mode" && a["data"]["mode"] == "show"));
        // the laps come second: counted, not shown
        go(&mut p, "checkpoint", |_| {});
        go(&mut p, "checkpoint", |_| {});
        let m = go(&mut p, "laps", |_| {});
        assert!(m.notes.iter().any(|n| n.contains("collected is on it")), "{:?}", m.notes);
        assert_eq!(p.level["variables"]["laps"], 0);
        // a world with a counter of its own there: used when its rules are off, left to it when they run
        let world = Ctx { base_counter: Some("base://world1/world_0/World/0/variables/0".into()), ..cx() };
        for (base, uses) in [(json!([0, 1, 2]), true), (json!("all"), false)] {
            let mut q = project();
            q.level["baseTriggers"] = base;
            let v = defaults(rule("checkpoint").unwrap(), &q);
            apply("checkpoint", &mut q, &world, &v).unwrap();
            apply("checkpoint", &mut q, &world, &v).unwrap();
            apply("laps", &mut q, &world, &defaults(rule("laps").unwrap(), &project())).unwrap();
            let counts = q.trigger("laps_done").unwrap().value["param"]["variables"][0].clone();
            assert_eq!(counts == "base://world1/world_0/World/0/variables/0", uses, "{counts}");
        }
    }

    /// A level with the mode's own screens (New level on a Joyride world makes them): the rules
    /// end it through those.
    #[test]
    fn a_level_with_its_own_screens_ends_by_them() {
        let mut p = project();
        own_mut(&mut p, "variables").insert("goal".into(), json!(0));
        p.add_trigger("won", trigger("variable_value_check", json!({"variables": ["level://variables/goal"], "value": {"const": 1}, "op": "equal"}), vec![], vec![]));
        let play = act("interface_play", json!({"interface": "base://ch1_l2/world_0/trigger/15/actions/12/data/p4"}));
        p.add_trigger("timeout", trigger("timer_value_check", json!({"timers": ["level://timers/clock"], "value": {"const": 0}, "op": "equal"}), vec![], vec![play.clone()]));
        own_mut(&mut p, "timers").insert("clock".into(), json!({"time": 60000, "countUp": 0, "type": 12}));
        go(&mut p, "finish", |_| {});
        go(&mut p, "fragile", |_| {});
        go(&mut p, "time_limit", |v| {
            v.insert("seconds".into(), json!(45));
        });
        let f = &p.trigger("finish").unwrap().value;
        // (the line of text is the one on the screen that follows)
        assert_eq!(f["actions"], json!([screen_line("level://strings/finish_text"), var_op("set", "level://variables/goal", 1)]));
        assert_eq!(p.trigger("fragile").unwrap().value["actions"], json!([screen_line("level://strings/fragile_text"), var_op("set", "level://variables/fail", 1)]));
        assert_eq!(p.trigger("failed").unwrap().value["actions"], json!([play]));
        // its clock set, and no second way out of time
        assert_eq!(p.level["timers"]["clock"]["time"], 45000);
        assert!(p.trigger("time_up").is_none());
        assert!(!p.trigger("rules_start").unwrap().value.to_string().contains("timer_change_mode"));
    }

    #[test]
    fn every_rule_applies_to_an_empty_level() {
        for r in &RULES {
            let mut p = project();
            if r.id == "laps" {
                go(&mut p, "checkpoint", |_| {});
                go(&mut p, "checkpoint", |_| {});
            }
            if r.id == "race" {
                assert!(plain(&mut p, &cx(), "race").is_err());
                go(&mut p, "finish", |_| {});
                p.level["starts"] = json!({"start1": {"pos": [0, 0, 0], "port": 0, "rival": {"does": "race"}}});
            }
            if r.id == "collect" {
                go(&mut p, "clock_pickup", |_| {});
                let m = go(&mut p, "collect", |v| {
                    v.insert("pickups".into(), json!(["time_bonus1"]));
                });
                assert!(m.select.is_some());
                continue;
            }
            let m = go(&mut p, r.id, |_| {});
            assert!(m.select.is_some() || r.id == "time_limit", "{}", r.id);
            // and not twice where it is one of a kind
            let again = plain(&mut p, &cx(), r.id);
            let many = ["checkpoint", "clock_pickup", "penalty_pickup", "message", "park", "time_limit", "pit_stop", "hazard", "start_gadget", "race", "locked_gate", "cutscene"].contains(&r.id);
            assert_eq!(again.is_ok(), many, "{} twice: {:?}", r.id, again.err());
        }
    }
}
