//! How a level is played, beside its triggers (src/game/Port_LevelPlay.h): walls no car gets
//! through, the roads its rivals know and what each of them does, and its medal times.
//!
//! In level.jsonc:
//!
//! ```jsonc
//! "walls":  {"edge": {"posts": [[x, y, z], ...], "ring": true, "keep": "in", "height": 0, "color": "#ff7a18", "show": "near",
//!                     "opens": {"variable": "level://variables/keys", "at": 3}}},
//! "pieces": {"ramp1": {"model": "models/Ramp.glb", "pos": [x, y, z], "rotY": 0, "tiltX": 0, "tiltZ": 0, "scale": 1,
//!                      "is": "solid", "draw": 0, "back": false}},      // scenery of the level's own (Port_Pieces.h)
//! "routes": {"course": {"points": [[x, y, z], ...], "loop": true, "oneWay": false, "speed": 0, "chance": 100, "race": true}},
//! "roads":  "game",                    // or "routes": only those; without it the game's when there are rivals
//! "starts": {"rival1": {"pos": [...], "rotY": 0, "port": 0, "rival": {"does": "race", "speed": 150, "tough": 1}}},
//! "rivals": {"base://world1l1/world_0/World/0/tileCars/3": {"does": "roam"}},    // a car of the base world's
//! "medals": {"gold": 36, "silver": 42, "bronze": 50},
//! "cutscenes": {"intro": {"plays": "start",                       // or {"variable": "level://variables/seen", "at": 1}
//!                         "then": {"variable": "level://variables/over", "set": 1}, "back": "glide",
//!                         "shots": [{"seconds": 4, "in": "fade", "text": "...", "views": [{"eye": [x, y, z], "look": [x, y, z], "fov": 60}],
//!                                    "watches": "level://starts/rival1"},
//!                                   {"seconds": 3, "rides": "level://starts/rival1", "views": [...]},     // places as the car sees them
//!                                   {"seconds": 5, "orbit": {"around": "level://starts/rival1", "radius": 30, "height": 8, "from": 180, "turn": 90}}]}}
//! ```
//!
//! [`prepare`] readies the document for the compiler (what the game keeps elsewhere comes out of the
//! starts; the medals get a line of the intro box); [`play`] checks it and makes what the game reads.

use crate::level::{BaseWorld, read_jsonc};
use serde_json::{Map, Value, json};
use std::collections::HashMap;

/// What a rival can do (Port_Rivals.c s_roles): what the file says, what it is called, and more about it.
pub const ROLES: [(&str, &str, &str); 7] = [
    ("fight", "Fights everyone", "goes for weapons, then for the nearest car, whoever drives it"),
    ("hunt", "Hunts the player", "goes for weapons, then for you"),
    ("race", "Races", "follows the race's route as fast as it is told"),
    ("race and fight", "Races and fights", "follows the race's route and fires at who comes near"),
    ("roam", "Drives about", "goes from place to place along the roads, and leaves everyone alone"),
    ("guard", "Guards the place", "drives about nearby until you come close, then goes for you"),
    ("stand", "Stands still", "a parked car: a target, or in the way"),
];

/// The usual top speed of a role, mph (Port_Rivals.c s_usual).
pub fn usual_speed(role: &str) -> f64 {
    match role {
        "fight" => 130.0,
        "hunt" => 125.0,
        "race" => 155.0,
        "race and fight" => 145.0,
        "roam" => 70.0,
        "guard" => 110.0,
        _ => 0.0,
    }
}

/// The most a level can have (Port_Walls.c, Port_Rivals.c).
pub const MAX_WALLS: usize = 64;
pub const MAX_POSTS: usize = 2048;
pub const MAX_ROUTE_POINTS: usize = 600;
pub const MAX_RIVALS: usize = 40;
/// Port_Pieces.c.
pub const MAX_PIECES: usize = 200;
/// Port_Cutscene.c.
pub const MAX_CUTSCENES: usize = 16;
pub const MAX_SHOTS: usize = 128;
pub const MAX_VIEWS: usize = 512;

/// The name of the line the medal times are on: an objective of the level's own.
const LINE: &str = "medal_times";

type Checked<T> = Result<T, String>;

/// The variable that says the level is won: the counter `goal` a level made on a free-roam world waits for (its
/// trigger `won`), else the counter `won` the ready-made rules set.
fn won_variable(lv: &Value) -> Option<&'static str> {
    let has = |n: &str| lv.get("variables").and_then(|v| v.get(n)).is_some();
    let template = lv.get("modeWorld").is_some();
    if template && has("goal") {
        Some("goal")
    } else if has("won") {
        Some("won")
    } else {
        None
    }
}

/// Objective line numbers taken in the intro box: the base world's (not those removed) and the level's own. None: not
/// known (a level on a world of the game's own that isn't at hand).
fn lines_taken(lv: &Value, base: Option<&BaseWorld>) -> Option<Vec<i64>> {
    let d = match base {
        Some(b) => read_jsonc(&b.dir.join("World").join("0").join("objectives.base.jsonc")).ok()?,
        None => {
            // every free-roam world has the same two: its gears on line 2, its key on line 1
            let world = lv["world"].as_str()?.replace('/', "\\").to_lowercase();
            let (path, name) = world.rsplit_once('\\')?;
            if !path.ends_with("joyride_") {
                return None;
            }
            let at = |i: i32| format!("base://{name}/world_0/World/0/objectives/{i}/info");
            json!({"children": {at(0): {"bytes": "00170200"}, at(1): {"bytes": "00170100"}}})
        }
    };
    let gone: Vec<String> = lv["remove"]["objectives"].as_array().map(|a| a.iter().filter_map(|x| x.as_str().map(str::to_lowercase)).collect()).unwrap_or_default();
    let mut out = vec![];
    for (k, c) in d.get("children").and_then(Value::as_object).into_iter().flatten() {
        let Some(rec) = k.strip_suffix("/info") else { continue };
        if gone.contains(&rec.to_lowercase()) {
            continue;
        }
        let first = match c.get("bytes") {
            Some(Value::Array(a)) => a.first().and_then(Value::as_str),
            Some(Value::String(s)) => Some(s.as_str()),
            _ => None,
        };
        out.extend(first.and_then(|h| h.get(4..6)).and_then(|x| i64::from_str_radix(x, 16).ok()));
    }
    for o in lv["objectives"].as_object().into_iter().flatten() {
        out.extend(o.1["hud"].as_i64());
    }
    Some(out)
}

/// The document as the compiler takes it: the rivals out of the starts into `rivals` by link, and an objective line for
/// the medal times where the intro box has one free.
pub fn prepare(mut lv: Value, base: Option<&BaseWorld>) -> Value {
    let mut rivals = lv.get("rivals").and_then(Value::as_object).cloned().unwrap_or_default();
    if let Some(starts) = lv.get_mut("starts").and_then(Value::as_object_mut) {
        for (n, st) in starts.iter_mut() {
            if let Some(o) = st.as_object_mut()
                && let Some(r) = o.remove("rival").filter(|r| !r.is_null())
            {
                // a racer is there wherever you are; another comes and goes with you, as the game's own do
                if r["does"].as_str().is_some_and(|d| d.starts_with("race")) {
                    o.entry("nearDist").or_insert(json!(100000.0));
                    o.entry("farDist").or_insert(json!(100000.0));
                }
                rivals.insert(format!("level://starts/{n}"), r);
            }
        }
    }
    if !rivals.is_empty() {
        lv["rivals"] = Value::Object(rivals);
    }
    let won = won_variable(&lv);
    if lv.get("medals").is_some_and(Value::is_object)
        && let Some(taken) = lines_taken(&lv, base)
        && let Some(line) = (1..=3).find(|n| !taken.contains(n))
    {
        if !lv["objectives"].is_object() {
            lv["objectives"] = json!({});
        }
        if !lv["strings"].is_object() {
            lv["strings"] = json!({});
        }
        let text = format!("level://strings/{LINE}");
        lv["strings"][LINE] = json!("     ");
        lv["objectives"][LINE] = json!({"text": text, "doneText": text, "kind": "none", "hud": line});
        if let Some(won) = won {
            lv["objectives"][LINE]["done"] = json!(format!("level://variables/{won}/to"));
        }
    }
    lv
}

fn point(v: &Value) -> bool {
    v.as_array().is_some_and(|p| p.len() == 3 && p.iter().all(|x| x.as_f64().is_some_and(|x| x.abs() < 20000.0)))
}

fn points(v: Option<&Value>, w: &str, least: usize, what: &str) -> Checked<Value> {
    let a = v.and_then(Value::as_array).ok_or_else(|| format!("{w}: a list of [x, y, z]"))?;
    if let Some(i) = a.iter().position(|p| !point(p)) {
        return Err(format!("{w}: {what} {}: [x, y, z]", i + 1));
    }
    if a.len() < least {
        return Err(format!("{w}: {} of them; it takes {least}", a.len()));
    }
    Ok(json!(a))
}

fn number(v: &Value, w: &str, lo: f64, hi: f64) -> Checked<f64> {
    v.as_f64().filter(|x| (lo..=hi).contains(x)).ok_or_else(|| format!("{w}: a number from {lo} to {hi}"))
}

fn yes(v: Option<&Value>, w: &str) -> Checked<bool> {
    match v {
        None => Ok(false),
        Some(v) => v.as_bool().ok_or_else(|| format!("{w}: true or false")),
    }
}

fn only(o: &Map<String, Value>, w: &str, known: &[&str]) -> Checked<()> {
    match o.keys().find(|k| !known.contains(&k.as_str())) {
        Some(k) => Err(format!("{w}/{k}: one of {}", known.join(", "))),
        None => Ok(()),
    }
}

fn walls(lv: &Value, ids: &HashMap<String, i64>) -> Checked<Option<Value>> {
    let Some(l) = lv.get("walls").filter(|l| !l.is_null()) else { return Ok(None) };
    let l = l.as_object().ok_or("walls: an object, name: {posts, ring, ...}")?;
    let mut out = vec![];
    let mut posts = 0;
    for (n, v) in l {
        let w = format!("walls/{n}");
        let v = v.as_object().ok_or_else(|| format!("{w}: an object with posts"))?;
        only(v, &w, &["posts", "ring", "keep", "height", "color", "show", "opens", "closes"])?;
        let ring = yes(v.get("ring"), &format!("{w}/ring"))?;
        let p = points(v.get("posts"), &format!("{w}/posts"), if ring { 3 } else { 2 }, "post")?;
        posts += p.as_array().map_or(0, Vec::len);
        let mut o = Map::new();
        o.insert("posts".into(), p);
        o.insert("ring".into(), json!(ring));
        match v.get("keep").map(|k| k.as_str().unwrap_or("")) {
            None | Some("both") => {}
            Some("in") if ring => {
                o.insert("hold".into(), json!(true));
            }
            Some("in") => return Err(format!("{w}/keep: only a ring keeps the cars in")),
            Some(_) => return Err(format!("{w}/keep: in or both")),
        }
        if let Some(h) = v.get("height") {
            o.insert("height".into(), json!(number(h, &format!("{w}/height"), 0.0, 5000.0)?));
        }
        if let Some(c) = v.get("color") {
            let ok = c.as_str().is_some_and(|c| c.len() == 7 && c.starts_with('#') && c[1..].bytes().all(|b| b.is_ascii_hexdigit()));
            if !ok {
                return Err(format!("{w}/color: \"#rrggbb\""));
            }
            o.insert("color".into(), c.clone());
        }
        if let Some(s) = v.get("show") {
            if !matches!(s.as_str(), Some("near" | "always" | "never")) {
                return Err(format!("{w}/show: near, always or never"));
            }
            o.insert("show".into(), s.clone());
        }
        for k in ["opens", "closes"] {
            let Some(x) = v.get(k) else { continue };
            let id = counter(x, &format!("{w}/{k}"), ids)?;
            let at = x.get("at").map_or(Ok(1.0), |a| number(a, &format!("{w}/{k}/at"), -1e6, 1e6))?;
            o.insert(k.into(), json!({"var": id, "at": at}));
        }
        out.push(Value::Object(o));
    }
    if out.len() > MAX_WALLS || posts > MAX_POSTS {
        return Err(format!("walls: {} walls, {posts} posts: {MAX_WALLS} and {MAX_POSTS} at most", out.len()));
    }
    Ok((!out.is_empty()).then_some(Value::Array(out)))
}

/// The edition of the game (src/port/versions.h) a compiled level needs; None: any.
pub fn needs(level: &Map<String, Value>) -> Option<u32> {
    level.contains_key("pieces").then_some(28)
}

/// What a piece of scenery of the level's own can be: what the file says, what it is called, and more about it.
pub const PIECES: [(&str, &str, &str); 6] = [
    ("solid", "Solid", "its own shape, down to the last corner: cars drive on it and into it"),
    ("breaks", "Breaks", "falls to pieces when a car hits it"),
    ("loose", "Loose", "gets knocked about, and stands again where it comes to rest"),
    ("look", "To look at", "cars pass through it"),
    ("pickup", "Pickup", "it turns in the air, and a car that touches it has it"),
    ("pad", "Pad", "stays where it is: cars get what it gives each time they drive over it"),
];

/// What a pickup or a pad gives: what the file says, what it is called, how much of it (100, or gears; the most).
pub const GIVES: [(&str, &str, &str); 6] = [
    ("nitro", "Nitro", "of a full tank"),
    ("repair", "Repair", "of the car's armor"),
    ("boost", "A push forward", "how fast; 100 is about 170 mph"),
    ("jump", "A jump", "how high; 100 clears a truck"),
    ("gears", "Gold gears", "for the shop"),
    ("gadget", "A gadget", ""),
];

/// A model's file as a level can name it: a .glb in its folder.
pub fn model_path(f: &str) -> bool {
    f.len() < 200 && f.to_lowercase().ends_with(".glb") && !f.starts_with('/') && !f.contains(['\\', ':', '"', '\n']) && f.split('/').all(|p| !p.is_empty() && !p.starts_with('.'))
}

/// level.jsonc's `pieces` (by name), checked, as the list the game reads; None: none.
pub fn pieces(lv: &Value) -> Checked<Option<Value>> {
    let Some(l) = lv.get("pieces").filter(|l| !l.is_null()) else { return Ok(None) };
    let l = l.as_object().ok_or("pieces: an object, name: {model, pos, ...}")?;
    let mut out = vec![];
    for (n, v) in l {
        let w = format!("pieces/{n}");
        let v = v.as_object().ok_or_else(|| format!("{w}: an object with model and pos"))?;
        only(v, &w, &["model", "pos", "rotY", "tiltX", "tiltZ", "scale", "is", "draw", "back", "gives", "much", "after", "gadget"])?;
        let model = v.get("model").and_then(Value::as_str).filter(|f| model_path(f)).ok_or_else(|| format!("{w}/model: a .glb file in the level's folder"))?;
        let pos = v.get("pos").filter(|p| point(p)).ok_or_else(|| format!("{w}/pos: [x, y, z]"))?;
        for k in ["rotY", "tiltX", "tiltZ"] {
            if let Some(x) = v.get(k) {
                number(x, &format!("{w}/{k}"), -360.0, 360.0)?;
            }
        }
        let mut o = Map::new();
        o.insert("model".into(), json!(model));
        o.insert("pos".into(), pos.clone());
        let q = crate::level::prop_quat(&Value::Object(v.clone())).map(|x| (x * 1e6).round() / 1e6);
        o.insert("quat".into(), json!(q));
        if let Some(x) = v.get("scale") {
            o.insert("scale".into(), json!(number(x, &format!("{w}/scale"), 0.01, 100.0)?));
        }
        let is = v.get("is").map_or("solid", |x| x.as_str().unwrap_or(""));
        if !PIECES.iter().any(|p| p.0 == is) {
            return Err(format!("{w}/is: {}", PIECES.map(|p| p.0).join(", ")));
        }
        o.insert("is".into(), json!(is));
        if let Some(x) = v.get("draw") {
            o.insert("draw".into(), json!(number(x, &format!("{w}/draw"), 0.0, 20000.0)?));
        }
        let taken = is == "pickup";
        if v.contains_key("back") && yes(v.get("back"), &format!("{w}/back"))? != taken {
            o.insert("back".into(), json!(!taken));
        }
        if taken || is == "pad" {
            let gives = v.get("gives").map_or("nitro", |x| x.as_str().unwrap_or(""));
            if !GIVES.iter().any(|g| g.0 == gives) {
                return Err(format!("{w}/gives: {}", GIVES.map(|g| g.0).join(", ")));
            }
            o.insert("gives".into(), json!(gives));
            if let Some(x) = v.get("much") {
                o.insert("much".into(), json!(number(x, &format!("{w}/much"), 1.0, 1000.0)?));
            }
            if let Some(x) = v.get("after") {
                o.insert("after".into(), json!(number(x, &format!("{w}/after"), 0.5, 3600.0)?));
            }
            if gives == "gadget" {
                o.insert("gadget".into(), json!(v.get("gadget").map_or(Some("any weapon"), Value::as_str).filter(|g| g.len() < 48).ok_or_else(|| format!("{w}/gadget: a gadget's name"))?));
            }
        }
        out.push(Value::Object(o));
    }
    if out.len() > MAX_PIECES {
        return Err(format!("pieces: {} of them, {MAX_PIECES} at most", out.len()));
    }
    Ok((!out.is_empty()).then_some(Value::Array(out)))
}

fn routes(lv: &Value) -> Checked<(Option<Value>, bool)> {
    let Some(l) = lv.get("routes").filter(|l| !l.is_null()) else { return Ok((None, false)) };
    let l = l.as_object().ok_or("routes: an object, name: {points, loop, ...}")?;
    let mut out = vec![];
    let (mut num, mut race): (usize, Option<&String>) = (0, None);
    for (n, v) in l {
        let w = format!("routes/{n}");
        let v = v.as_object().ok_or_else(|| format!("{w}: an object with points"))?;
        only(v, &w, &["points", "loop", "oneWay", "speed", "chance", "race"])?;
        let mut o = Map::new();
        let p = points(v.get("points"), &format!("{w}/points"), 2, "point")?;
        num += p.as_array().map_or(0, Vec::len);
        o.insert("points".into(), p);
        for k in ["loop", "oneWay", "race"] {
            if yes(v.get(k), &format!("{w}/{k}"))? {
                o.insert(k.into(), json!(true));
            }
        }
        if let Some(s) = v.get("speed") {
            o.insert("speed".into(), json!(number(s, &format!("{w}/speed"), 0.0, 400.0)?));
        }
        if let Some(c) = v.get("chance") {
            o.insert("chance".into(), json!(number(c, &format!("{w}/chance"), 1.0, 100.0)?));
        }
        if o.contains_key("race") {
            if let Some(other) = race {
                return Err(format!("{w}/race: {other} is the race's way already: one is"));
            }
            race = Some(n);
        }
        out.push(Value::Object(o));
    }
    if num > MAX_ROUTE_POINTS {
        return Err(format!("routes: {num} points in all, {MAX_ROUTE_POINTS} at most"));
    }
    Ok(((!out.is_empty()).then_some(Value::Array(out)), race.is_some()))
}

/// The number in the world of a car named by its start: the base world's cars, then the level's starts in their order.
fn car_number(lv: &Value, link: &str, base_cars: usize) -> Option<usize> {
    match link.strip_prefix("level://starts/") {
        Some(n) => lv.get("starts")?.as_object()?.keys().position(|k| k == n).map(|i| base_cars + i),
        None => link.rsplit_once("World/0/tileCars/").and_then(|(_, n)| n.parse().ok()).filter(|n| *n < base_cars),
    }
}

/// A counter of the level's own, by its link: the id the game finds it by.
fn counter(x: &Value, w: &str, ids: &HashMap<String, i64>) -> Checked<i64> {
    let name = x["variable"].as_str().and_then(|l| l.strip_prefix("level://variables/")).map(|n| n.trim_end_matches("/to"));
    name.and_then(|n| ids.get(n)).copied().ok_or_else(|| format!("{w}/variable: a counter of the level's own (level://variables/NAME)"))
}

fn one_of(o: &Map<String, Value>, k: &str, w: &str, known: &[&str], out: &mut Map<String, Value>) -> Checked<()> {
    if let Some(v) = o.get(k) {
        if !v.as_str().is_some_and(|s| known.contains(&s)) {
            return Err(format!("{w}/{k}: one of {}", known.join(", ")));
        }
        out.insert(k.into(), v.clone());
    }
    Ok(())
}

fn view(v: &Value, w: &str) -> Checked<Value> {
    let v = v.as_object().ok_or_else(|| format!("{w}: an object with eye and look"))?;
    only(v, w, &["eye", "look", "fov"])?;
    let mut o = Map::new();
    for k in ["eye", "look"] {
        let p = v.get(k).filter(|p| point(p)).ok_or_else(|| format!("{w}/{k}: [x, y, z]"))?;
        o.insert(k.into(), p.clone());
    }
    if let Some(f) = v.get("fov") {
        o.insert("fov".into(), json!(number(f, &format!("{w}/fov"), 8.0, 120.0)?));
    }
    Ok(Value::Object(o))
}

fn shot(lv: &Value, v: &Value, w: &str, base_cars: usize, views: &mut usize) -> Checked<Value> {
    let v = v.as_object().ok_or_else(|| format!("{w}: an object with seconds, and views or orbit"))?;
    only(v, w, &["seconds", "in", "text", "views", "watches", "rides", "orbit"])?;
    let mut o = Map::new();
    o.insert("seconds".into(), json!(v.get("seconds").map_or(Ok(4.0), |s| number(s, &format!("{w}/seconds"), 0.2, 120.0))?));
    one_of(v, "in", w, &["cut", "glide", "fade"], &mut o)?;
    if let Some(t) = v.get("text") {
        let t = t.as_str().ok_or_else(|| format!("{w}/text: a text"))?;
        if t.chars().count() > 120 {
            return Err(format!("{w}/text: {} letters, 120 at most (it has two lines at the foot of the screen)", t.chars().count()));
        }
        o.insert("text".into(), json!(t));
    }
    let car = |x: &Value, w: &str| x.as_str().and_then(|l| car_number(lv, l, base_cars)).ok_or_else(|| format!("{w}: a car, by its start (level://starts/NAME, or one of the world's)"));
    if let Some(r) = v.get("orbit") {
        let w = format!("{w}/orbit");
        let r = r.as_object().ok_or_else(|| format!("{w}: an object with around"))?;
        only(r, &w, &["around", "radius", "height", "from", "turn", "fov"])?;
        let mut q = Map::new();
        match r.get("around") {
            Some(p) if point(p) => q.insert("at".into(), p.clone()),
            Some(x) => q.insert("car".into(), json!(car(x, &format!("{w}/around"))?)),
            None => return Err(format!("{w}/around: a car or a place")),
        };
        for (k, lo, hi) in [("radius", 1.0, 5000.0), ("height", -2000.0, 5000.0), ("from", -3600.0, 3600.0), ("turn", -3600.0, 3600.0), ("fov", 8.0, 120.0)] {
            if let Some(x) = r.get(k) {
                q.insert(k.into(), json!(number(x, &format!("{w}/{k}"), lo, hi)?));
            }
        }
        o.insert("orbit".into(), Value::Object(q));
        return Ok(Value::Object(o));
    }
    let l = v.get("views").and_then(Value::as_array).filter(|l| !l.is_empty()).ok_or_else(|| format!("{w}: nothing to see yet: give it a view"))?;
    *views += l.len();
    o.insert("views".into(), l.iter().enumerate().map(|(i, x)| view(x, &format!("{w}/views/{i}"))).collect::<Checked<Vec<_>>>()?.into());
    if let Some(x) = v.get("watches") {
        o.insert("car".into(), json!(car(x, &format!("{w}/watches"))?));
    }
    if let Some(x) = v.get("rides") {
        o.insert("rides".into(), json!(car(x, &format!("{w}/rides"))?));
    }
    Ok(Value::Object(o))
}

fn cutscenes(lv: &Value, ids: &HashMap<String, i64>, base_cars: usize) -> Checked<Option<Value>> {
    let Some(l) = lv.get("cutscenes").filter(|l| !l.is_null()) else { return Ok(None) };
    let l = l.as_object().ok_or("cutscenes: an object, name: {plays, shots}")?;
    let mut out = vec![];
    let (mut shots, mut views, mut starts): (usize, usize, Option<&String>) = (0, 0, None);
    for (n, v) in l {
        let w = format!("cutscenes/{n}");
        let v = v.as_object().ok_or_else(|| format!("{w}: an object with plays and shots"))?;
        only(v, &w, &["plays", "then", "waits", "freeze", "again", "bars", "back", "shots"])?;
        let mut o = Map::new();
        o.insert("name".into(), json!(n));
        match v.get("plays") {
            Some(p) if p == "start" => {
                if let Some(other) = starts {
                    return Err(format!("{w}/plays: {other} plays as the level starts already: put its shots into one"));
                }
                starts = Some(n);
                o.insert("start".into(), json!(true));
            }
            Some(p) if p.is_object() => {
                let at = p.get("at").map_or(Ok(1.0), |a| number(a, &format!("{w}/plays/at"), -1e6, 1e6))?;
                o.insert("when".into(), json!({"var": counter(p, &format!("{w}/plays"), ids)?, "at": at}));
            }
            None => {}
            Some(_) => return Err(format!("{w}/plays: \"start\", or a counter and the number it gets to: {{\"variable\": \"level://variables/NAME\", \"at\": 1}}")),
        }
        if let Some(t) = v.get("then") {
            let set = t.get("set").map_or(Ok(1.0), |a| number(a, &format!("{w}/then/set"), -1e6, 1e6))?;
            o.insert("then".into(), json!({"var": counter(t, &format!("{w}/then"), ids)?, "set": set}));
        }
        for k in ["waits", "freeze", "again", "bars"] {
            if v.contains_key(k) {
                o.insert(k.into(), json!(yes(v.get(k), &format!("{w}/{k}"))?));
            }
        }
        one_of(v, "back", &w, &["cut", "glide", "fade"], &mut o)?;
        let list = v.get("shots").and_then(Value::as_array).filter(|l| !l.is_empty()).ok_or_else(|| format!("{w}/shots: no shot yet"))?;
        shots += list.len();
        o.insert("shots".into(), list.iter().enumerate().map(|(i, s)| shot(lv, s, &format!("{w}/shots/{i}"), base_cars, &mut views)).collect::<Checked<Vec<_>>>()?.into());
        out.push(Value::Object(o));
    }
    if out.len() > MAX_CUTSCENES || shots > MAX_SHOTS || views > MAX_VIEWS {
        return Err(format!("cutscenes: {} of them, {shots} shots, {views} views: {MAX_CUTSCENES}, {MAX_SHOTS} and {MAX_VIEWS} at most", out.len()));
    }
    Ok((!out.is_empty()).then_some(Value::Array(out)))
}

/// The rivals by their car's number in the world.
fn rivals(lv: &Value, base_cars: usize) -> Checked<Option<Vec<Value>>> {
    let Some(l) = lv.get("rivals").filter(|l| !l.is_null()) else { return Ok(None) };
    let l = l.as_object().ok_or("rivals: an object, a car's link: {does, speed, tough}")?;
    let mut out = vec![];
    for (link, v) in l {
        let own = link.strip_prefix("level://starts/");
        // (said where the editor shows it)
        let w = own.map_or(format!("rivals/{link}"), |n| format!("starts/{n}/rival"));
        let car = car_number(lv, link, base_cars).ok_or_else(|| format!("{w}: a start of the level's, or a car of the base world's (base://.../World/0/tileCars/N)"))?;
        let v = v.as_object().ok_or_else(|| format!("{w}: an object with does"))?;
        only(v, &w, &["does", "speed", "tough"])?;
        let does = v.get("does").and_then(Value::as_str).unwrap_or("");
        if !ROLES.iter().any(|r| r.0 == does) {
            return Err(format!("{w}/does: one of {}", ROLES.map(|r| r.0).join(", ")));
        }
        if let Some(n) = own
            && (1..=4).contains(&lv["starts"][n]["port"].as_i64().unwrap_or(0))
        {
            return Err(format!("{w}: this start is a player's (port {}): a rival's is port 0", lv["starts"][n]["port"]));
        }
        let mut o = Map::new();
        o.insert("car".into(), json!(car));
        o.insert("does".into(), json!(does));
        if let Some(s) = v.get("speed") {
            o.insert("speed".into(), json!(number(s, &format!("{w}/speed"), 0.0, 400.0)?));
        }
        if let Some(t) = v.get("tough") {
            o.insert("tough".into(), json!(number(t, &format!("{w}/tough"), 0.05, 100.0)?));
        }
        out.push(Value::Object(o));
    }
    if out.len() > MAX_RIVALS {
        return Err(format!("rivals: {} of them, {MAX_RIVALS} at most", out.len()));
    }
    Ok((!out.is_empty()).then_some(out))
}

fn medals(lv: &Value, ids: &HashMap<String, i64>) -> Checked<Option<Value>> {
    let Some(m) = lv.get("medals").filter(|m| !m.is_null()) else { return Ok(None) };
    let m = m.as_object().ok_or("medals: an object with gold, silver and bronze, in seconds")?;
    only(m, "medals", &["gold", "silver", "bronze"])?;
    let mut o = Map::new();
    let mut last = 0.0;
    for k in ["gold", "silver", "bronze"] {
        let Some(v) = m.get(k) else { continue };
        let t = number(v, &format!("medals/{k}"), 1.0, 36000.0)?;
        if t < last {
            return Err(format!("medals/{k}: less than the medal above it: gold is the shortest time, bronze the longest"));
        }
        last = t;
        o.insert(k.into(), json!(t));
    }
    if o.is_empty() {
        return Ok(None);
    }
    if !matches!(lv["mode"].as_str(), Some("challenge" | "mission")) {
        return Err("medals: only a challenge or a mission is won against the clock".into());
    }
    if let Some(id) = won_variable(lv).and_then(|n| ids.get(n)) {
        o.insert("won".into(), json!(id));
    }
    if let Some(n) = lv["objectives"][LINE]["hud"].as_i64() {
        o.insert("line".into(), json!(n));
    }
    Ok(Some(Value::Object(o)))
}

/// What the game reads of it, to go into the level file or on the mod's track: name and value. `lv` as [`prepare`] left
/// it; `ids`: the level's variables by name; `base_cars`: how many cars the base world has. The errors and warnings
/// begin with the place in level.jsonc.
pub fn play(lv: &Value, ids: &HashMap<String, i64>, base_cars: usize) -> (Vec<(&'static str, Value)>, Vec<String>, Vec<String>) {
    let (mut out, mut errors, mut warnings) = (vec![], vec![], vec![]);
    let mut take = |name: &'static str, r: Checked<Option<Value>>| match r {
        Ok(Some(v)) => out.push((name, v)),
        Ok(None) => {}
        Err(e) => errors.push(e),
    };
    take("walls", walls(lv, ids));
    take("pieces", pieces(lv));
    let mut race = false;
    take("routes", routes(lv).map(|(v, r)| {
        race = r;
        v
    }));
    let r = rivals(lv, base_cars);
    let racers = r.as_ref().ok().and_then(Option::as_ref).is_some_and(|l| l.iter().any(|x| x["does"].as_str().is_some_and(|d| d.starts_with("race"))));
    let any = matches!(&r, Ok(Some(_)));
    if racers && !race {
        warnings.push("rivals: one races, but no route is the race's: draw one, or it stands still".into());
    }
    take("rivals", r.map(|r| r.map(Value::Array)));
    match lv.get("roads").map(|r| r.as_str().unwrap_or("")) {
        None if any => take("roads", Ok(Some(json!({"game": true, "world": lv["world"]})))),
        None => {}
        Some("game") => take("roads", Ok(Some(json!({"game": true, "world": lv["world"]})))),
        Some("routes") => take("roads", Ok(Some(json!({"game": false, "world": lv["world"]})))),
        Some(_) => take("roads", Err("roads: \"game\" (the game's own of this place, and the routes) or \"routes\" (only those)".into())),
    }
    let m = medals(lv, ids);
    if let Ok(Some(m)) = &m
        && m.get("won").is_none()
    {
        warnings.push("medals: the level has no ready-made finish (+ Add > Rule): the time is taken when the level ends, but its last screen doesn't say which medal it was".into());
    }
    take("medals", m);
    take("cutscenes", cutscenes(lv, ids, base_cars));
    if let Some((n, _)) = lv["cutscenes"].as_object().into_iter().flatten().find(|(_, c)| c.get("plays").is_none()) {
        warnings.push(format!("cutscenes/{n}: nothing plays it yet: say when it does"));
    }
    (out, errors, warnings)
}

/// What a mod's track says of these (the compiled form, as [`play`] made it): the first thing the game would not
/// take, None: nothing.
pub fn check_track(track: &Map<String, Value>) -> Option<String> {
    let list = |k: &str| track.get(k).map(|v| v.as_array().ok_or_else(|| format!("{k}: a list")));
    let mut points = 0;
    for (k, inner, least, most) in [("walls", "posts", 2, MAX_WALLS), ("routes", "points", 2, MAX_ROUTE_POINTS)] {
        let l = match list(k) {
            None => continue,
            Some(Err(e)) => return Some(e),
            Some(Ok(l)) => l,
        };
        if l.len() > most {
            return Some(format!("{k}: {} of them, {most} at most", l.len()));
        }
        for (i, v) in l.iter().enumerate() {
            let p = v.get(inner).and_then(Value::as_array);
            if !p.is_some_and(|p| p.len() >= least && p.iter().all(point)) {
                return Some(format!("{k}/{i}/{inner}: a list of [x, y, z]"));
            }
            points += p.map_or(0, Vec::len);
        }
    }
    if points > MAX_POSTS + MAX_ROUTE_POINTS {
        return Some(format!("walls and routes: {points} posts and points: too many"));
    }
    match list("pieces") {
        Some(Err(e)) => return Some(e),
        Some(Ok(l)) => {
            if l.len() > MAX_PIECES {
                return Some(format!("pieces: {} of them, {MAX_PIECES} at most", l.len()));
            }
            if let Some(i) = l.iter().position(|v| !v["model"].as_str().is_some_and(model_path) || !point(&v["pos"])) {
                return Some(format!("pieces/{i}: an object with model (a .glb inside the mod) and pos ([x, y, z])"));
            }
        }
        None => {}
    }
    match list("rivals") {
        Some(Err(e)) => return Some(e),
        Some(Ok(l)) => {
            for (i, v) in l.iter().enumerate() {
                if v["car"].as_u64().is_none() || !v["does"].as_str().is_some_and(|d| ROLES.iter().any(|r| r.0 == d)) {
                    return Some(format!("rivals/{i}: an object with car (a number) and does ({})", ROLES.map(|r| r.0).join(", ")));
                }
            }
        }
        None => {}
    }
    match list("cutscenes") {
        Some(Err(e)) => return Some(e),
        Some(Ok(l)) => {
            if let Some(i) = l.iter().position(|c| !c.is_object() || !c["shots"].is_array()) {
                return Some(format!("cutscenes/{i}: an object with shots"));
            }
        }
        None => {}
    }
    for k in ["roads", "medals"] {
        if track.get(k).is_some_and(|v| !v.is_object()) {
            return Some(format!("{k}: an object"));
        }
    }
    None
}

#[cfg(test)]
mod tests {
    use super::*;

    fn ids() -> HashMap<String, i64> {
        HashMap::from([("goal".into(), 246), ("keys".into(), 245)])
    }

    fn level(more: Value) -> Value {
        let mut lv = json!({"mode": "challenge", "world": "worlds_\\sp_\\joyride_\\world4", "modeWorld": "x", "variables": {"goal": 0, "keys": 0}});
        for (k, v) in more.as_object().unwrap() {
            lv[k] = v.clone();
        }
        prepare(lv, None)
    }

    fn first_error(more: Value) -> String {
        play(&level(more), &ids(), 1).1.first().cloned().unwrap_or_default()
    }

    fn made(more: Value, key: &str) -> Value {
        let (out, e, _) = play(&level(more), &ids(), 1);
        assert_eq!(e, Vec::<String>::new());
        out.into_iter().find(|x| x.0 == key).map_or(Value::Null, |x| x.1)
    }

    #[test]
    fn pieces_checked() {
        let p = |v: Value| pieces(&json!({"pieces": {"a": v}}));
        let good = p(json!({"model": "models/Big Ramp.glb", "pos": [1, 2.5, 3], "rotY": 0, "is": "breaks", "back": true, "scale": 2})).unwrap().unwrap();
        assert_eq!(good, json!([{"model": "models/Big Ramp.glb", "pos": [1, 2.5, 3], "quat": [0.0, 0.0, 0.0, 1.0], "scale": 2.0, "is": "breaks", "back": true}]));
        assert_eq!(pieces(&json!({})), Ok(None));
        for (v, at) in [
            (json!({"pos": [0, 0, 0]}), "pieces/a/model"),
            (json!({"model": "../x.glb", "pos": [0, 0, 0]}), "pieces/a/model"),
            (json!({"model": "C:/x.glb", "pos": [0, 0, 0]}), "pieces/a/model"),
            (json!({"model": "x.obj", "pos": [0, 0, 0]}), "pieces/a/model"),
            (json!({"model": "x.glb", "pos": [0, 0]}), "pieces/a/pos"),
            (json!({"model": "x.glb", "pos": [0, 0, 0], "is": "soft"}), "pieces/a/is"),
            (json!({"model": "x.glb", "pos": [0, 0, 0], "scale": 0}), "pieces/a/scale"),
            (json!({"model": "x.glb", "pos": [0, 0, 0], "size": 1}), "pieces/a/size"),
        ] {
            assert!(p(v.clone()).unwrap_err().starts_with(at), "{v}");
        }
        let mut t = Map::new();
        t.insert("pieces".into(), good);
        assert_eq!(check_track(&t), None);
        t["pieces"][0]["model"] = json!("..\\x.glb");
        assert!(check_track(&t).unwrap().starts_with("pieces/0"));
    }

    #[test]
    fn walls_checked() {
        let sq = json!([[0, 0, 0], [10, 0, 0], [10, 0, 10]]);
        let w = made(json!({"walls": {"a": {"posts": sq, "ring": true, "keep": "in", "color": "#ff7a18", "opens": {"variable": "level://variables/keys", "at": 3}}}}), "walls");
        assert_eq!(w[0]["hold"], true);
        assert_eq!(w[0]["opens"], json!({"var": 245, "at": 3.0}));
        assert!(first_error(json!({"walls": {"a": {"posts": [[0, 0, 0]]}}})).starts_with("walls/a/posts: 1 of them"));
        assert!(first_error(json!({"walls": {"a": {"posts": [[0, 0, 0], [1, 1]]}}})).starts_with("walls/a/posts: post 2"));
        assert!(first_error(json!({"walls": {"a": {"posts": sq, "keep": "in"}}})).starts_with("walls/a/keep"));
        assert!(first_error(json!({"walls": {"a": {"posts": sq, "opens": {"variable": "level://variables/nope"}}}})).starts_with("walls/a/opens/variable"));
        assert!(first_error(json!({"walls": {"a": {"posts": sq, "colour": "#fff"}}})).starts_with("walls/a/colour: one of"));
    }

    #[test]
    fn routes_and_rivals_checked() {
        let line = json!([[0, 0, 0], [100, 0, 0]]);
        let lv = json!({"routes": {"r": {"points": line, "race": true}},
            "starts": {"p2": {"pos": [0, 0, 0], "port": 2}, "bad": {"pos": [0, 0, 0], "port": 0, "rival": {"does": "race", "speed": 150}}}});
        let r = made(lv.clone(), "rivals");
        // the base world's one car, then the starts in order
        assert_eq!(r, json!([{"car": 2, "does": "race", "speed": 150.0}]));
        // it is out of the start, which only holds what a car's record does
        assert!(level(lv.clone())["starts"]["bad"].get("rival").is_none());
        assert_eq!(made(lv, "roads")["game"], true);
        assert!(first_error(json!({"routes": {"a": {"points": line, "race": true}, "b": {"points": line, "race": true}}})).starts_with("routes/b/race"));
        assert!(first_error(json!({"starts": {"x": {"pos": [0, 0, 0], "port": 0, "rival": {"does": "dance"}}}})).starts_with("starts/x/rival/does: one of fight"));
        assert!(first_error(json!({"starts": {"x": {"pos": [0, 0, 0], "port": 1, "rival": {"does": "fight"}}}})).starts_with("starts/x/rival: this start is a player's"));
        let (_, _, w) = play(&level(json!({"starts": {"x": {"pos": [0, 0, 0], "port": 0, "rival": {"does": "race"}}}})), &ids(), 1);
        assert!(w[0].contains("no route is the race's"));
        for (id, ..) in ROLES {
            assert!(id == "stand" || usual_speed(id) > 0.0);
        }
    }

    #[test]
    fn cutscenes_checked() {
        let view = json!({"eye": [0, 10, 0], "look": [0, 0, 50]});
        let c = |more: Value| {
            let mut lv = json!({"starts": {"x": {"pos": [0, 0, 0], "port": 0}}, "cutscenes": {"intro": {"plays": "start", "shots": [{"seconds": 3, "views": [view]}]}}});
            for (k, v) in more.as_object().unwrap() {
                lv["cutscenes"]["intro"][k] = v.clone();
            }
            lv
        };
        let m = made(c(json!({"back": "glide", "then": {"variable": "level://variables/keys"}})), "cutscenes");
        assert_eq!(m, json!([{"name": "intro", "start": true, "then": {"var": 245, "set": 1.0}, "back": "glide", "shots": [{"seconds": 3.0, "views": [view]}]}]));
        let m = made(c(json!({"plays": {"variable": "level://variables/keys", "at": 2}, "shots": [
            {"rides": "level://starts/x", "views": [view], "in": "fade", "text": "Go!"},
            {"orbit": {"around": "base://world4/world_0/World/0/tileCars/0", "radius": 20}},
            {"orbit": {"around": [1, 2, 3]}},
            {"views": [view, view], "watches": "level://starts/x"}]})), "cutscenes");
        assert_eq!(m[0]["when"], json!({"var": 245, "at": 2.0}));
        assert_eq!(m[0]["shots"][0]["rides"], 1);
        assert_eq!(m[0]["shots"][1]["orbit"], json!({"car": 0, "radius": 20.0}));
        assert_eq!(m[0]["shots"][2]["orbit"], json!({"at": [1, 2, 3]}));
        assert_eq!(m[0]["shots"][3]["car"], 1);
        for (bad, says) in [
            (json!({"shots": []}), "cutscenes/intro/shots: no shot yet"),
            (json!({"shots": [{"seconds": 3}]}), "cutscenes/intro/shots/0: nothing to see"),
            (json!({"shots": [{"views": [{"eye": [0, 0], "look": [0, 0, 0]}]}]}), "cutscenes/intro/shots/0/views/0/eye"),
            (json!({"shots": [{"views": [view], "watches": "level://starts/gone"}]}), "cutscenes/intro/shots/0/watches: a car"),
            (json!({"shots": [{"views": [view], "in": "wipe"}]}), "cutscenes/intro/shots/0/in: one of cut, glide, fade"),
            (json!({"plays": "never"}), "cutscenes/intro/plays"),
        ] {
            let e = first_error(c(bad));
            assert!(e.starts_with(says), "{e}");
        }
        let (_, _, w) = play(&level(json!({"cutscenes": {"a": {"shots": [{"views": [view]}]}}})), &ids(), 1);
        assert!(w[0].starts_with("cutscenes/a: nothing plays it"));
        let mut two = c(json!({}));
        two["cutscenes"]["b"] = two["cutscenes"]["intro"].clone();
        assert!(first_error(two).starts_with("cutscenes/b/plays: intro plays"));
    }

    #[test]
    fn what_it_makes_a_track_may_hold() {
        let line = json!([[0, 0, 0], [100, 0, 0]]);
        let lv = json!({"walls": {"w": {"posts": line}}, "routes": {"r": {"points": line}}, "medals": {"gold": 30},
            "starts": {"x": {"pos": [0, 0, 0], "port": 0, "rival": {"does": "fight"}}}});
        let mut t: Map<String, Value> = play(&level(lv), &ids(), 1).0.into_iter().map(|(k, v)| (k.to_string(), v)).collect();
        assert_eq!(t.len(), 5);
        assert_eq!(check_track(&t), None);
        t["rivals"][0]["does"] = json!("dance");
        assert!(check_track(&t).unwrap().starts_with("rivals/0"));
        t.remove("rivals");
        t["walls"][0]["posts"][1] = json!([1, 2]);
        assert!(check_track(&t).unwrap().starts_with("walls/0/posts"));
    }

    #[test]
    fn medals_checked() {
        let m = made(json!({"medals": {"gold": 36, "silver": 42.5, "bronze": 50}}), "medals");
        // (the world's own two lines are taken)
        assert_eq!(m, json!({"gold": 36.0, "silver": 42.5, "bronze": 50.0, "won": 246, "line": 3}));
        // the template's out, a briefing of the level's own in: the one that is left
        let gone = |n: i32| format!("base://world4/world_0/World/0/objectives/{n}");
        let lv = level(json!({"medals": {"gold": 36}, "remove": {"objectives": [gone(0), gone(1)]}, "objectives": {"brief": {"hud": 1}}}));
        assert_eq!(lv["objectives"][LINE]["hud"], 2);
        assert_eq!(lv["objectives"][LINE]["done"], "level://variables/goal/to");
        // a world that isn't at hand: none
        assert!(level(json!({"medals": {"gold": 36}, "world": "worlds_\\sp_\\chal1_\\ch1_l2"}))["objectives"].is_null());
        assert!(first_error(json!({"medals": {"gold": 36, "silver": 30}})).starts_with("medals/silver: less"));
        assert!(first_error(json!({"mode": "battle", "medals": {"gold": 36}})).starts_with("medals: only"));
        assert_eq!(made(json!({"medals": {}}), "medals"), Value::Null);
    }
}
