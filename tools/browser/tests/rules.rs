//! Every ready-made rule (src/rules.rs) added to a level of a real world and compiled as the
//! editor's check compiles it: none of them makes a level the level tools refuse. Needs the game's
//! data (HWVX_DATA: a release folder with ch1_l2 and world1) and hwvx-x on the PATH; skipped without
//! the data.
//! HWVX_RULES_KEEP=DIR keeps the projects there, one folder a rule (for test drives).

use hwvx_browser::level_model::Project;
use hwvx_browser::rules::{self, Ctx};
use hwvx_browser::testdrive::level_env;
use serde_json::{Value, json};
use std::path::{Path, PathBuf};

fn tools() -> PathBuf {
    Path::new(env!("CARGO_MANIFEST_DIR")).parent().unwrap().to_path_buf()
}

/// A level with nothing of its own on a world.
fn level(dir: &Path, mode: &str, extends: u32, world: &str, base: Value) -> Project {
    let _ = std::fs::remove_dir_all(dir);
    std::fs::create_dir_all(dir).unwrap();
    let id: String = dir.file_name().unwrap().to_string_lossy().chars().filter(char::is_ascii_alphanumeric).take(12).collect();
    let lv = json!({"$schema": "../../schemas/Level.schema.json", "format_version": 1, "id": format!("uid://r{}", id.to_lowercase()), "name": dir.file_name().unwrap().to_string_lossy(),
        "mode": mode, "extends": format!("base://mcp/track/{extends}"), "world": world, "unlocked": true, "baseTriggers": base, "triggers": []});
    std::fs::write(dir.join("level.jsonc"), serde_json::to_string_pretty(&lv).unwrap()).unwrap();
    Project::load(dir).unwrap()
}

/// One rule added `at` units along from where the context stands.
fn step(target: &mut Project, cx: &Ctx, tag: &str, id: &str, change: &dyn Fn(&mut rules::Values), at: f64) {
    let mut v = rules::defaults(rules::rule(id).unwrap(), target);
    change(&mut v);
    let here = Ctx { here: [cx.here[0], cx.here[1], cx.here[2] + at], ..cx.clone() };
    rules::apply(id, target, &here, &v).unwrap_or_else(|e| panic!("{tag} {id}: {e}"));
}

fn compiles(p: &mut Project, data: &Path, cache: &Path) -> Result<(), String> {
    p.save()?;
    let env = level_env(&tools())?;
    let base = xdlrs::level::BaseOpts { base: None, data: Some(data.to_path_buf()), cache: Some(cache.to_path_buf()) };
    let out = p.dir.join("build").join("level.json");
    let c = xdlrs::level::compile(&env, &p.dir, Some(&out), &base, false, None).map_err(|e| xdlrs::level::top_message(&e))?;
    if c.ok { Ok(()) } else { Err(c.errors.iter().map(|e| format!("{} {}: {}", e.file, e.path, e.message)).collect::<Vec<_>>().join("\n")) }
}

#[test]
fn every_rule_compiles_on_a_real_world() {
    let Some(data) = std::env::var_os("HWVX_DATA").map(PathBuf::from) else {
        eprintln!("HWVX_DATA not set: skipped");
        return;
    };
    let root = std::env::var_os("HWVX_RULES_KEEP").map(PathBuf::from).unwrap_or_else(|| std::env::temp_dir().join(format!("hwvx-rules-it-{}", std::process::id())));
    let cache = root.join("base-cache");
    // the start line of the first challenge: a quadrant with pickups; a Joyride world, which has no clock
    let ch = Ctx { mode: "challenge".into(), car: "base://ch1_l2/world_0/World/0/tileCars/0".into(), base_clock: Some("base://ch1_l2/world_0/World/0/timers/0".into()), base_counter: None, start: Some([-364.6, 2.2, -780.6]), here: [-364.0, 2.2, -700.0], quad: 18, pickups_ok: true, yaw: 0.0 };
    let joy = Ctx { mode: "joyride".into(), car: "base://world1/world_0/World/0/tileCars/0".into(), base_clock: None, base_counter: Some("base://world1/world_0/World/0/variables/0".into()), start: None, here: [-3660.0, 44.0, -1540.0], quad: 20, pickups_ok: true, yaw: 0.0 };
    let mut failed = vec![];
    for (cx, mode, extends, world, tag) in [(&ch, "challenge", 39, "worlds_\\sp_\\chal1_\\ch1_l2", "ch"), (&joy, "joyride", 0, "worlds_\\sp_\\joyride_\\world1", "joy")] {
        let mut all = level(&root.join(format!("{tag}-everything")), mode, extends, world, json!("all"));
        for r in &rules::RULES {
            let mut p = level(&root.join(format!("{tag}-{}", r.id)), mode, extends, world, json!("all"));
            for target in [&mut p, &mut all] {
                match r.id {
                    "laps" => {
                        if target.trigger("checkpoint2").is_none() {
                            step(target, cx, tag, "checkpoint", &|_| {}, 60.0);
                            step(target, cx, tag, "checkpoint", &|_| {}, 120.0);
                        }
                        step(target, cx, tag, "laps", &|_| {}, 0.0);
                    }
                    "collect" => {
                        step(target, cx, tag, "clock_pickup", &|_| {}, 30.0);
                        let names: Vec<String> = target.own("items").iter().map(|(n, _)| n.to_string()).filter(|n| n.starts_with("time_bonus")).collect();
                        step(target, cx, tag, "collect", &|v| drop(v.insert("pickups".into(), json!(names))), 0.0);
                    }
                    "race" => {
                        if target.trigger("laps_done").is_none() {
                            step(target, cx, tag, "finish", &|_| {}, 60.0);
                        }
                        let at = |x: f64| json!([cx.here[0] + x, cx.here[1], cx.here[2] - 60.0]);
                        target.level["starts"] = json!({"start1": {"pos": at(20.0), "port": 0, "rival": {"does": "race"}}, "start2": {"pos": at(-20.0), "port": 0, "vehicle": 5, "rival": {"does": "race and fight", "speed": 140}}});
                        target.level["routes"] = json!({"course": {"points": [at(0.0), at(80.0), at(160.0)], "race": true, "loop": true}});
                        step(target, cx, tag, "race", &|_| {}, 0.0);
                    }
                    id => step(target, cx, tag, id, &|_| {}, 0.0),
                }
            }
            if let Err(e) = compiles(&mut p, &data, &cache) {
                failed.push(format!("{tag} {}:\n{e}", r.id));
            }
        }
        if let Err(e) = compiles(&mut all, &data, &cache) {
            failed.push(format!("{tag} everything:\n{e}"));
        }
    }
    assert!(failed.is_empty(), "{}", failed.join("\n\n"));
    if std::env::var_os("HWVX_RULES_KEEP").is_none() {
        let _ = std::fs::remove_dir_all(&root);
    }
}
