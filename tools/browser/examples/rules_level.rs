//! A level made of ready-made rules, from a list (for trying the rules in the game without the
//! editor's window): rules_level SPEC.json
//!
//! {"project": DIR, "new": {"mode", "extends", "world", "baseTriggers"} (left out: DIR is a level
//!  already, as `xdlrs level new` makes one), "car": link, "baseClock": link or null, "baseCounter": link or null, "start": [x, y, z] (the car's),
//!  "steps": [{"rule": id, "at": [x, y, z], "quad": n, "values": {...}} or {"set": [path...], "value": v}],
//!  "level": {...merged in first}}
//! Prints each step's notes, and the level's triggers in order (their numbers in HWVX_SCRIPT_LOG).

use hwvx_browser::level_model::Project;
use hwvx_browser::rules::{self, Ctx};
use serde_json::{Value, json};
use std::path::PathBuf;

fn main() {
    let spec: Value = serde_json::from_str(&std::fs::read_to_string(std::env::args().nth(1).expect("a spec file")).unwrap()).unwrap();
    let dir = PathBuf::from(spec["project"].as_str().unwrap());
    if let Some(n) = spec.get("new") {
        let _ = std::fs::remove_dir_all(&dir);
        std::fs::create_dir_all(&dir).unwrap();
        let name = dir.file_name().unwrap().to_string_lossy().to_string();
        let id: String = name.chars().filter(char::is_ascii_alphanumeric).collect::<String>().to_lowercase();
        let lv = json!({"$schema": "../../schemas/Level.schema.json", "format_version": 1, "id": format!("uid://rt{id}"), "name": name, "mode": n["mode"],
            "extends": format!("base://mcp/track/{}", n["extends"]), "world": n["world"], "unlocked": true, "baseTriggers": n["baseTriggers"], "triggers": []});
        std::fs::write(dir.join("level.jsonc"), serde_json::to_string_pretty(&lv).unwrap()).unwrap();
    }
    let mut p = Project::load(&dir).unwrap();
    let mode = p.level["mode"].as_str().unwrap().to_string();
    if let Some(extra) = spec["level"].as_object() {
        for (k, x) in extra {
            p.level[k] = x.clone();
        }
    }
    for s in spec["steps"].as_array().unwrap() {
        // {"set": ["volumes", "home1", "center"], "value": [...]}: a field of the level, as a hand would set it
        // (with "trigger": name, a field of that trigger)
        if let Some(path) = s["set"].as_array() {
            let mut at = match s["trigger"].as_str() {
                Some(n) => &mut p.trigger_mut(n).unwrap_or_else(|| panic!("no trigger {n}")).value,
                None => &mut p.level,
            };
            for k in path {
                at = match k.as_u64() {
                    Some(i) => &mut at[i as usize],
                    None => &mut at[k.as_str().unwrap()],
                };
            }
            *at = s["value"].clone();
            continue;
        }
        let id = s["rule"].as_str().unwrap();
        let r = rules::rule(id).unwrap_or_else(|| panic!("no rule {id}"));
        let mut v = rules::defaults(r, &p);
        for (k, x) in s["values"].as_object().cloned().unwrap_or_default() {
            v.insert(k, x);
        }
        let at = |i: usize| s["at"][i].as_f64().unwrap_or(0.0);
        let quad = s["quad"].as_i64().unwrap_or(-1);
        let cx = Ctx { mode: mode.clone(), car: spec["car"].as_str().unwrap().into(), base_clock: spec["baseClock"].as_str().map(str::to_string), base_counter: spec["baseCounter"].as_str().map(str::to_string), start: spec["start"].as_array().map(|a| [a[0].as_f64().unwrap(), a[1].as_f64().unwrap(), a[2].as_f64().unwrap()]), here: [at(0), at(1), at(2)], quad, pickups_ok: quad >= 0, yaw: s["yaw"].as_f64().unwrap_or(0.0) };
        let mut copy = p.clone();
        match rules::apply(id, &mut copy, &cx, &v) {
            Ok(m) => {
                p = copy;
                println!("{id}: ok {:?} {}", m.select, m.notes.join(" | "));
            }
            Err(e) => println!("{id}: REFUSED: {e}"),
        }
    }
    p.save().unwrap();
    for (i, t) in p.level["triggers"].as_array().unwrap().iter().enumerate() {
        println!("own {i}: {}", t.as_str().unwrap_or("?"));
    }
}
