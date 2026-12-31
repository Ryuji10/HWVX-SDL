//! Walls and routes in the level editor: things made of points on the ground, one after the other.
//! A wall's posts and a route's points are drawn by clicking in the 3D view, picked and moved like
//! anything else (the selection is the wall or the route, `EditState::point` which of its points),
//! and a route can be the way the last test drive went (driven.rs). Here too: what a rival does,
//! which belongs to the start it begins at, and the level's medal times. What each means to the
//! game: xdlrs/src/level_play.rs, src/game/Port_LevelPlay.h.

use crate::level_edit::{AddKind, Sel, round, set_own, vec3};
use crate::sky_ui::{colour_of, swatches};
use crate::{Browser, Pending};
use eframe::egui;
use hwvx_browser::cars;
use hwvx_browser::driven::Driven;
use hwvx_browser::level_model::Project;
use serde_json::{Value, json};
use xdlrs::level_play::{ROLES, usual_speed};

/// The points of a kind that is made of them; None: another kind.
pub(crate) fn points_key(kind: &str) -> Option<&'static str> {
    match kind {
        "walls" => Some("posts"),
        "routes" => Some("points"),
        _ => None,
    }
}

fn list<'a>(p: &'a Project, kind: &str, name: &str) -> Option<&'a Vec<Value>> {
    p.level[kind][name][points_key(kind)?].as_array()
}

fn list_mut<'a>(p: &'a mut Project, kind: &str, name: &str) -> Option<&'a mut Vec<Value>> {
    p.level.get_mut(kind)?.get_mut(name)?.get_mut(points_key(kind)?)?.as_array_mut()
}

pub(crate) fn point_at(p: &Project, kind: &str, name: &str, i: usize) -> Option<[f32; 3]> {
    let l = list(p, kind, name)?;
    vec3(l.get(i.min(l.len().checked_sub(1)?))?)
}

pub(crate) fn set_point(p: &mut Project, kind: &str, name: &str, i: usize, c: [f32; 3]) {
    if let Some(l) = list_mut(p, kind, name)
        && let Some(last) = l.len().checked_sub(1)
    {
        l[i.min(last)] = json!([round(c[0]), round(c[1]), round(c[2])]);
    }
}

/// Whether the last point leads back to the first.
fn closed(kind: &str, v: &Value) -> bool {
    v[if kind == "walls" { "ring" } else { "loop" }] == true
}

fn length(l: &[[f32; 3]], closed: bool) -> f32 {
    let d = |a: [f32; 3], b: [f32; 3]| (a[0] - b[0]).hypot(a[2] - b[2]);
    l.windows(2).map(|w| d(w[0], w[1])).sum::<f32>() + if closed && l.len() > 2 { d(l[l.len() - 1], l[0]) } else { 0.0 }
}

/// What the 3D view shows of the level's walls and routes: lines, and a mark at each point.
pub(crate) fn marks(p: &Project, sel: &Option<Sel>, point: usize, out: &mut Vec<Value>) {
    const YELLOW: [u8; 3] = [255, 240, 40];
    for kind in ["walls", "routes"] {
        for (name, v) in p.own(kind) {
            let l: Vec<[f32; 3]> = list(p, kind, name).map(|l| l.iter().filter_map(vec3).collect()).unwrap_or_default();
            let mine = *sel == Some(Sel::Own(kind.into(), name.clone()));
            let wall = kind == "walls";
            let col = if wall { colour_of(&json!({"color": v["color"].as_str().unwrap_or("#ff7a18")})) } else if v["race"] == true { [90, 255, 140] } else { [120, 170, 255] };
            let up = |q: [f32; 3], y: f32| [q[0], q[1] + y, q[2]];
            let n = l.len();
            let lines = if closed(kind, v) && n > 2 { n } else { n.saturating_sub(1) };
            for i in 0..lines {
                let (a, b) = (l[i], l[(i + 1) % n]);
                out.push(json!({"kind": "line", "pos": up(a, 1.5), "to": up(b, 1.5), "color": if mine { YELLOW } else { col }}));
                if wall {
                    out.push(json!({"kind": "line", "pos": up(a, 22.0), "to": up(b, 22.0), "color": col}));
                } else if i % (n / 60 + 1) == 0 {
                    // which way it goes: a small arrow in the middle
                    let d = [b[0] - a[0], b[2] - a[2]];
                    let s = d[0].hypot(d[1]).max(0.01);
                    let (x, z) = (d[0] / s, d[1] / s);
                    let m = [(a[0] + b[0]) / 2.0, (a[1] + b[1]) / 2.0 + 1.5, (a[2] + b[2]) / 2.0];
                    let size = (s * 0.25).clamp(3.0, 14.0);
                    for side in [-1.0f32, 1.0] {
                        let to = [m[0] - x * size + z * size * 0.5 * side, m[1], m[2] - z * size - x * size * 0.5 * side];
                        out.push(json!({"kind": "line", "pos": m, "to": to, "color": if mine { YELLOW } else { col }}));
                    }
                }
            }
            for (i, q) in l.iter().enumerate() {
                if wall {
                    out.push(json!({"kind": "line", "pos": q, "to": up(*q, 22.0), "color": col}));
                }
                if mine && i == point.min(n - 1) {
                    out.push(json!({"kind": "sphere", "pos": up(*q, 1.5), "radius": 5.0, "color": YELLOW}));
                } else if mine || i == 0 {
                    out.push(json!({"kind": "cross", "pos": up(*q, 1.5), "radius": if mine { 3.0 } else { 2.0 }, "color": col}));
                }
            }
        }
    }
}

/// Every point there is to click on: kind, name, which, where.
pub(crate) fn pickable(p: &Project) -> Vec<(&'static str, String, usize, [f32; 3])> {
    let mut out = vec![];
    for kind in ["walls", "routes"] {
        for (name, _) in p.own(kind) {
            out.extend(list(p, kind, name).into_iter().flatten().enumerate().filter_map(|(i, q)| Some((kind, name.clone(), i, vec3(q)?))));
        }
    }
    out
}

/// What a rival that is told nothing else does, by the level's mode.
pub(crate) fn usual_role(p: &Project) -> &'static str {
    let races = p.own("routes").iter().any(|(_, r)| r["race"] == true);
    match p.level["mode"].as_str().unwrap_or("") {
        "battle" => "fight",
        "joyride" => "roam",
        _ if races => "race",
        _ => "hunt",
    }
}

fn weak(ui: &mut egui::Ui, text: impl Into<String>) {
    ui.add(egui::Label::new(egui::RichText::new(text).small().weak()).wrap());
}

fn put(v: &mut Value, key: &str, to: Option<Value>) {
    match to {
        Some(x) => v[key] = x,
        None => {
            if let Some(o) = v.as_object_mut() {
                o.remove(key);
            }
        }
    }
}

/// "opens when COUNTER reaches N", ticked or not. `kind` is the member it is.
fn when(ui: &mut egui::Ui, v: &mut Value, key: &str, label: &str, tip: &str, counters: &[String], make: &mut bool) -> bool {
    let mut changed = false;
    ui.horizontal(|ui| {
        let mut on = v[key].is_object();
        if ui.checkbox(&mut on, label).on_hover_text(tip).changed() {
            if on && counters.is_empty() {
                *make = true;
            }
            let first = counters.first().map(|n| format!("level://variables/{n}")).unwrap_or_default();
            put(v, key, (on && !counters.is_empty()).then(|| json!({"variable": first, "at": 1})));
            changed = true;
        }
        if !v[key].is_object() {
            return;
        }
        let now = v[key]["variable"].as_str().and_then(|s| s.strip_prefix("level://variables/")).unwrap_or("?").trim_end_matches("/to").to_string();
        egui::ComboBox::from_id_salt(("wall_when", key)).selected_text(&now).show_ui(ui, |ui| {
            for n in counters {
                if ui.selectable_label(*n == now, n).clicked() {
                    v[key]["variable"] = json!(format!("level://variables/{n}"));
                    changed = true;
                }
            }
        });
        ui.label("reaches");
        let mut at = v[key]["at"].as_i64().unwrap_or(1);
        if ui.add(egui::DragValue::new(&mut at).range(-9999..=9999)).changed() {
            v[key]["at"] = json!(at);
            changed = true;
        }
    });
    changed
}

impl Browser {
    /// The wall or route selected.
    pub(crate) fn path_selected(&self) -> Option<(&'static str, String)> {
        match self.level.edit.sel.as_ref()? {
            Sel::Own(k, n) if k == "walls" => Some(("walls", n.clone())),
            Sel::Own(k, n) if k == "routes" => Some(("routes", n.clone())),
            _ => None,
        }
    }

    /// A click while drawing: the next point goes there.
    pub(crate) fn path_click(&mut self, x: f32, y: f32) -> bool {
        self.level.edit.drawing && self.path_selected().is_some() && self.request("raycast", json!({"x": x, "y": y}), Pending::PathClick)
    }

    pub(crate) fn path_click_reply(&mut self, r: Value) {
        let Some(g) = vec3(&r["point"]).filter(|_| r["hit"] == true) else {
            self.note("no ground there".into());
            return;
        };
        self.path_insert(g);
    }

    /// A point after the one selected, and that one selected.
    fn path_insert(&mut self, at: [f32; 3]) {
        let Some((kind, name)) = self.path_selected() else { return };
        let i = self.level.edit.point;
        let Some(p) = self.level.edit.proj.as_mut() else { return };
        let before = p.snapshot();
        let Some(l) = list_mut(p, kind, &name) else { return };
        let i = (i + 1).min(l.len());
        l.insert(i, json!([round(at[0]), round(at[1]), round(at[2])]));
        self.level.edit.point = i;
        self.edited(before);
    }

    /// The points onto the ground (each asks for what is under it; part of the edit before): first from just above it, a
    /// roof over it being no ground, then for one below the ground from higher up.
    pub(crate) fn path_ground(&mut self, kind: &str, name: &str) {
        let Some(l) = self.level.edit.proj.as_ref().and_then(|p| list(p, kind, name)).cloned() else { return };
        for (i, q) in l.iter().enumerate() {
            if let Some(c) = vec3(q) {
                self.ground_ray(kind, name, i, c, 8.0);
            }
        }
    }

    fn ground_ray(&mut self, kind: &str, name: &str, i: usize, c: [f32; 3], up: f32) {
        self.request("raycast", json!({"from": [c[0], c[1] + up, c[2]], "to": [c[0], c[1] - 600.0, c[2]]}), Pending::PathGround(kind.into(), name.into(), i, [c[0], c[1], c[2], up]));
    }

    pub(crate) fn path_ground_reply(&mut self, kind: &str, name: &str, i: usize, at: [f32; 4], r: Value) {
        let [x, y, z, up] = at;
        // (a ray that begins in the ground ends where it begins, or never)
        let Some(g) = vec3(&r["point"]).filter(|g| r["hit"] == true && g[1] < y + up - 0.3) else {
            if up < 300.0 {
                self.ground_ray(kind, name, i, [x, y, z], up * 2.5);
            }
            return;
        };
        let at = [x, z];
        let Some(p) = self.level.edit.proj.as_mut() else { return };
        // (moved or gone since: not it)
        let still = list(p, kind, name).and_then(|l| l.get(i)).and_then(vec3).is_some_and(|c| (c[0] - at[0]).abs() < 0.2 && (c[2] - at[1]).abs() < 0.2 && (c[1] - g[1]).abs() > 0.05);
        if still {
            set_point(p, kind, name, i, [at[0], g[1], at[1]]);
            self.level.edit.generation += 1;
        }
    }

    /// "+ Add" of one, on the ground at g, `yaw` the camera's: what is made, and its name.
    pub(crate) fn path_new(p: &Project, kind: AddKind, g: [f32; 3], yaw: f32) -> Option<(&'static str, String, Value)> {
        let at = |side: f32, on: f32| json!([round(g[0] + yaw.cos() * side - yaw.sin() * on), round(g[1]), round(g[2] - yaw.sin() * side - yaw.cos() * on)]);
        Some(match kind {
            AddKind::Wall => ("walls", p.free_name("walls", "wall"), json!({"posts": [at(-45.0, 0.0), at(45.0, 0.0)], "ring": false, "show": "always", "color": "#30a0ff"})),
            AddKind::Ring => {
                let posts: Vec<Value> = (0..12).map(|i| (i as f32 * std::f32::consts::TAU / 12.0).sin_cos()).map(|(s, c)| at(300.0 * c, 300.0 * s)).collect();
                ("walls", p.free_name("walls", "edge"), json!({"posts": posts, "ring": true, "keep": "in", "show": "near", "color": "#ff7a18"}))
            }
            AddKind::Route => {
                let race = p.level["mode"] != "battle" && p.level["mode"] != "joyride" && !p.own("routes").iter().any(|(_, r)| r["race"] == true);
                ("routes", p.free_name("routes", "route"), json!({"points": [at(0.0, 0.0), at(0.0, 60.0)], "loop": false, "race": race}))
            }
            _ => return None,
        })
    }

    /// The way the last test drive went, as the route `name` (None: a new one).
    pub(crate) fn path_from_drive(&mut self, name: Option<&str>) {
        let way = Driven::last(&self.testdrive_scratch_dir()).and_then(|d| d.way());
        let Some(way) = way else {
            self.toast("No test drive to take the way from yet: start one, drive it, and quit the game.", true);
            return;
        };
        let Some(p) = self.level.edit.proj.as_mut() else { return };
        let before = p.snapshot();
        let race = p.level["mode"] != "battle" && p.level["mode"] != "joyride" && !p.own("routes").iter().any(|(_, r)| r["race"] == true);
        let n = name.map_or_else(|| p.free_name("routes", "route"), str::to_string);
        let mut v = p.level["routes"].get(&n).cloned().unwrap_or(json!({"race": race}));
        v["points"] = json!(way.points);
        v["loop"] = json!(way.closed);
        set_own(p, "routes", &n, v);
        self.edited(before);
        self.edit_select(Sel::Own("routes".into(), n.clone()));
        self.toast(
            format!("{n}: {} points, {:.0} feet in {:.1} s{}.", way.points.len(), way.length, way.seconds, if way.closed { ", and round again" } else { "" }),
            false,
        );
    }

    /// "Show every road the rivals know": the viewer's overlay.
    fn roads_box(&mut self, ui: &mut egui::Ui) {
        let mut on = self.world.status["overlays"]["paths"].as_bool().unwrap_or(false);
        if ui.checkbox(&mut on, "show every road the rivals know, in the 3D view").on_hover_text("the game's own roads of this place and the level's routes, as the rivals have them. They are read from your copy of the game when the level is shown, and there once the level has a rival or a route.").changed() {
            self.world.status["overlays"]["paths"] = json!(on);
            self.request("overlays", json!({"paths": on}), Pending::Quiet);
        }
    }

    fn play_warnings(&self, ui: &mut egui::Ui, place: &str) {
        for w in self.level.edit.warnings.iter().filter(|w| w.path == place) {
            ui.add(egui::Label::new(egui::RichText::new(format!("⚠ {}", w.message)).color(egui::Color32::from_rgb(255, 180, 60))).wrap());
        }
    }

    pub(crate) fn inspect_path(&mut self, ui: &mut egui::Ui, kind: &'static str, name: &str) {
        let wall = kind == "walls";
        let what = if wall { "post" } else { "point" };
        let errs = self.errors_for("level.jsonc", &format!("{kind}/{name}"));
        Self::show_errors(ui, &errs);
        let Some(mut v) = self.level.edit.proj.as_ref().map(|p| p.level[kind][name].clone()) else { return };
        let key = points_key(kind).unwrap();
        let mut pts: Vec<[f32; 3]> = v[key].as_array().map(|a| a.iter().filter_map(vec3).collect()).unwrap_or_default();
        let round_it = closed(kind, &v);
        let mut changed = false;
        weak(ui, if wall { "A wall of light no car gets through, yours or a rival's. Two posts close a road; joined up all round, it is an arena's edge." } else { "A way for the rivals. Where one passes near the game's own roads or another route, they can turn from one to the other." });

        ui.add_space(4.0);
        let drawing = self.level.edit.drawing;
        let b = egui::Button::new(if drawing { format!("✔ Done drawing ({what}s go where you click)") } else { "✏ Draw it: click in the 3D view".into() });
        if ui.add(if drawing { b.fill(egui::Color32::from_rgb(150, 90, 20)) } else { b }).on_hover_text(format!("each click on the ground adds a {what} after the one selected; the right mouse button still looks round. Esc: done")).clicked() {
            self.level.edit.drawing = !drawing;
        }
        let i = self.level.edit.point.min(pts.len().saturating_sub(1));
        let mut go: Option<usize> = None;
        let mut take = false;
        ui.horizontal(|ui| {
            if ui.small_button("◀").on_hover_text("the one before").clicked() {
                go = Some((i + pts.len() - 1) % pts.len().max(1));
            }
            ui.label(format!("{what} {} of {}", i + 1, pts.len()));
            if ui.small_button("▶").on_hover_text("the one after").clicked() {
                go = Some((i + 1) % pts.len().max(1));
            }
            let next = (i + 1 < pts.len()).then_some(i + 1).or((round_it && pts.len() > 2).then_some(0));
            if ui.add_enabled(next.is_some(), egui::Button::new("+ between").small()).on_hover_text(format!("another {what} half way to the next")).clicked()
                && let Some(n) = next
            {
                let m = std::array::from_fn(|k| (pts[i][k] + pts[n][k]) / 2.0);
                pts.insert(i + 1, m);
                go = Some(i + 1);
                changed = true;
            }
            let least = if wall && round_it { 3 } else { 2 };
            if ui.add_enabled(pts.len() > least, egui::Button::new("take out").small()).on_hover_text(format!("this {what} goes; a click on another in the 3D view selects it")).clicked() {
                pts.remove(i);
                go = Some(i.saturating_sub(1));
                changed = true;
            }
        });
        let mut ground = false;
        ui.horizontal(|ui| {
            ground = ui.button(format!("Every {what} to the ground")).clicked();
            if !wall {
                if ui.button("Turn it round").on_hover_text("the other way").clicked() {
                    pts.reverse();
                    if round_it && !pts.is_empty() {
                        pts.rotate_right(1); // (it begins where it began)
                    }
                    changed = true;
                }
                take = ui.button("Take my last test drive").on_hover_text("this route becomes the way you drove last: start a test drive, drive the way, quit the game, press this. Where you came round again, it is closed").clicked();
            }
        });
        if pts.len() > 1 && ui.small_button("See all of it from above").clicked() {
            let (lo, hi) = pts.iter().fold(([f32::MAX; 3], [f32::MIN; 3]), |(lo, hi), c| (std::array::from_fn(|k| lo[k].min(c[k])), std::array::from_fn(|k| hi[k].max(c[k]))));
            let wide = (hi[0] - lo[0]).hypot(hi[2] - lo[2]);
            // (from that far the game would draw none of it)
            (self.world.no_clip, self.world.all_quads, self.world.no_fog) = (true, true, true);
            self.send_view3d();
            self.look_at(std::array::from_fn(|k| (lo[k] + hi[k]) / 2.0), (wide * 1.05).clamp(120.0, 9000.0), Some(65.0));
        }
        weak(ui, format!("{:.0} feet long. Drag an axis of the gizmo, or Ctrl/Cmd + drag over the ground, to move the {what} selected; click another to select it.", length(&pts, round_it)));
        ui.add_space(4.0);

        let counters: Vec<String> = self.level.edit.proj.as_ref().map(|p| p.own("variables").into_iter().map(|(n, _)| n.clone()).collect()).unwrap_or_default();
        let mut make_counter = false;
        egui::Grid::new(("own_path", kind, name)).num_columns(2).show(ui, |ui| {
            if let Some(c) = pts.get_mut(i) {
                ui.label("pos");
                ui.horizontal(|ui| {
                    for (k, a) in ["x", "y", "z"].iter().enumerate() {
                        ui.label(*a);
                        changed |= ui.add(egui::DragValue::new(&mut c[k]).speed(0.5)).changed();
                    }
                });
                ui.end_row();
            }
            if wall {
                ui.label("joined up");
                let mut on = round_it;
                if ui.add_enabled(pts.len() > 2 || on, egui::Checkbox::new(&mut on, "a ring")).on_hover_text("the last post joins the first").changed() {
                    v["ring"] = json!(on);
                    if !on {
                        put(&mut v, "keep", None);
                    }
                    changed = true;
                }
                ui.end_row();
                if round_it {
                    ui.label("");
                    let mut keep = v["keep"] == "in";
                    if ui.checkbox(&mut keep, "keeps every car inside").on_hover_text("a car that gets out some way is put back in, as in an arena. Without it a car stays on the side it is on: a ring to keep out of").changed() {
                        put(&mut v, "keep", keep.then(|| json!("in")));
                        changed = true;
                    }
                    ui.end_row();
                }
                ui.label("height");
                ui.horizontal(|ui| {
                    let mut h = v["height"].as_f64().unwrap_or(0.0);
                    let mut all = h == 0.0;
                    if ui.checkbox(&mut all, "nothing gets over it").changed() {
                        h = if all { 0.0 } else { 40.0 };
                        put(&mut v, "height", (h > 0.0).then(|| json!(h)));
                        changed = true;
                    }
                    if !all && ui.add(egui::DragValue::new(&mut h).range(5.0..=2000.0).suffix(" ft")).on_hover_text("a car that jumps higher gets over; one on a road that far under it passes too").changed() {
                        v["height"] = json!(h.round());
                        changed = true;
                    }
                });
                ui.end_row();
                ui.label("colour");
                changed |= swatches(ui, &mut v, "#ff7a18");
                ui.end_row();
                ui.label("seen");
                let mut show = v["show"].as_str().unwrap_or("near").to_string();
                ui.horizontal(|ui| {
                    for (k, l, t) in [("near", "as you come near", "faint from afar, bright close up, as an arena's edge"), ("always", "always", "bright from afar: a closed road"), ("never", "never", "it only stops the cars")] {
                        if ui.radio_value(&mut show, k.to_string(), l).on_hover_text(t).changed() {
                            v["show"] = json!(show);
                            changed = true;
                        }
                    }
                });
                ui.end_row();
            } else {
                ui.label("the way");
                ui.vertical(|ui| {
                    let mut on = v["race"] == true;
                    if ui.checkbox(&mut on, "the race goes along it").on_hover_text("the rivals that race follow this one, from its first point. One route of the level's is").changed() {
                        v["race"] = json!(on);
                        changed = true;
                    }
                    let mut on = round_it;
                    if ui.checkbox(&mut on, "goes round").on_hover_text("the last point leads to the first: laps").changed() {
                        v["loop"] = json!(on);
                        changed = true;
                    }
                    let mut on = v["oneWay"] == true;
                    if ui.checkbox(&mut on, "one way only").on_hover_text("no rival drives it backwards").changed() {
                        put(&mut v, "oneWay", on.then(|| json!(true)));
                        changed = true;
                    }
                });
                ui.end_row();
                ui.label("speed limit");
                ui.horizontal(|ui| {
                    let mut s = v["speed"].as_f64().unwrap_or(0.0);
                    if ui.add(egui::DragValue::new(&mut s).range(0.0..=300.0).suffix(" mph")).on_hover_text("no rival is faster than this on it; 0: as fast as each one goes").changed() {
                        put(&mut v, "speed", (s > 0.0).then(|| json!(s.round())));
                        changed = true;
                    }
                    if s == 0.0 {
                        ui.weak("none");
                    }
                });
                ui.end_row();
            }
        });
        if wall {
            ui.add_space(4.0);
            changed |= when(ui, &mut v, "opens", "goes away when", "a gate: it is there until a counter of the level's reaches the number (a key taken, a checkpoint passed). The rule \"Locked gate\" sets one up with its key.", &counters, &mut make_counter);
            changed |= when(ui, &mut v, "closes", "is only there once", "a trap: the road shuts behind you as a counter of the level's reaches the number", &counters, &mut make_counter);
        } else {
            ui.add_space(4.0);
            let mut game = self.level.edit.proj.as_ref().is_some_and(|p| p.level["roads"] != "routes");
            if ui.checkbox(&mut game, "the rivals know the game's own roads here too").on_hover_text("for the whole level. Off: they only know the level's routes").changed() {
                let before = self.level.edit.before();
                if let Some(p) = self.level.edit.proj.as_mut() {
                    put(&mut p.level, "roads", (!game).then(|| json!("routes")));
                    self.edited(before);
                }
            }
            self.roads_box(ui);
            self.play_warnings(ui, "rivals");
        }

        if changed || make_counter {
            v[key] = json!(pts.iter().map(|c| [round(c[0]), round(c[1]), round(c[2])]).collect::<Vec<_>>());
            let before = self.level.edit.before();
            let Some(p) = self.level.edit.proj.as_mut() else { return };
            if v["race"] == true && p.level[kind][name]["race"] != true {
                // the others aren't any more
                for r in p.level["routes"].as_object_mut().into_iter().flatten() {
                    if r.0 != name {
                        r.1["race"] = json!(false);
                    }
                }
            }
            if make_counter {
                let n = p.free_name("variables", "gate");
                set_own(p, "variables", &n, json!(0));
            }
            p.level[kind][name] = v;
            self.edited(before);
        }
        if let Some(g) = go {
            self.level.edit.point = g;
            if !changed {
                self.look_at_selected(); // (stepping through them)
            }
        }
        if ground {
            let before = self.level.edit.before();
            self.edited(before);
            self.path_ground(kind, name);
        }
        if take {
            self.path_from_drive(Some(name));
        }
    }

    // ---- a rival -----------------------------------------------------------------------------------

    /// Who a start is for, and what a rival there does. `v`: the start's record (or a base start's
    /// rival under `rival`); true when changed.
    pub(crate) fn rival_fields(ui: &mut egui::Ui, v: &mut Value, salt: &str, usual: &str, own: bool) -> bool {
        let mut changed = false;
        ui.label("it does");
        let does = v["rival"]["does"].as_str().unwrap_or("").to_string();
        let role = ROLES.iter().find(|r| r.0 == does);
        ui.vertical(|ui| {
            egui::ComboBox::from_id_salt(("rival", salt)).selected_text(role.map_or(if own { "nothing: it only stands there" } else { "what the level it is from had it do" }, |r| r.1)).width(230.0).show_ui(ui, |ui| {
                for (id, label, more) in ROLES {
                    if ui.selectable_label(does == id, label).on_hover_text(more).clicked() && does != id {
                        if v["rival"].is_object() {
                            v["rival"]["does"] = json!(id);
                        } else {
                            v["rival"] = json!({"does": id});
                        }
                        changed = true;
                    }
                }
                if !own && ui.selectable_label(does.is_empty(), "what the level it is from had it do").clicked() && !does.is_empty() {
                    put(v, "rival", None);
                    changed = true;
                }
            });
            match role {
                Some(r) => weak(ui, r.2),
                None if own && ui.small_button("give it something to do").clicked() => {
                    v["rival"] = json!({"does": usual});
                    changed = true;
                }
                None => {}
            }
        });
        ui.end_row();
        let Some(role) = role.filter(|_| v["rival"].is_object()) else { return changed };
        if role.0 != "stand" {
            ui.label("top speed");
            ui.horizontal(|ui| {
                let usual = usual_speed(role.0);
                let mut s = v["rival"]["speed"].as_f64().unwrap_or(usual);
                if ui.add(egui::DragValue::new(&mut s).range(0.0..=300.0).suffix(" mph")).on_hover_text("on Normal; a little less on Easy, more on Hard. 0: as fast as its car goes").changed() {
                    v["rival"]["speed"] = json!(s.round());
                    changed = true;
                }
                if v["rival"].get("speed").is_none() {
                    ui.weak("as usual");
                } else if ui.small_button("as usual").on_hover_text(format!("{usual:.0} mph")).clicked() {
                    put(&mut v["rival"], "speed", None);
                    changed = true;
                }
            });
            ui.end_row();
        }
        ui.label("takes");
        let tough = v["rival"]["tough"].as_f64().unwrap_or(1.0);
        const TOUGH: [(&str, f64); 5] = [("next to nothing", 0.3), ("as much as any rival", 1.0), ("twice as much", 2.0), ("a lot: a boss", 6.0), ("nearly everything", 40.0)];
        let near = TOUGH.iter().find(|t| (t.1 - tough).abs() < 0.01).map_or(format!("{tough} times as much"), |t| t.0.to_string());
        egui::ComboBox::from_id_salt(("rival_tough", salt)).selected_text(near).width(230.0).show_ui(ui, |ui| {
            for (l, t) in TOUGH {
                if ui.selectable_label((t - tough).abs() < 0.01, l).clicked() {
                    put(&mut v["rival"], "tough", (t != 1.0).then(|| json!(t)));
                    changed = true;
                }
            }
        });
        ui.end_row();
        changed
    }

    /// The car a rival drives: any, or one by name.
    pub(crate) fn rival_car(ui: &mut egui::Ui, v: &mut Value, salt: &str) -> bool {
        let mut changed = false;
        ui.label("its car");
        let now = v["vehicle"].as_u64().filter(|n| *n < 0xFFFF);
        egui::ComboBox::from_id_salt(("rival_car", salt)).selected_text(now.map_or("any, a different one each time".into(), |n| cars::RETAIL.get(n as usize).map_or(cars::label(n as u32), |c| c.to_string()))).width(230.0).height(300.0).show_ui(ui, |ui| {
            if ui.selectable_label(now.is_none(), "any, a different one each time").clicked() {
                put(v, "vehicle", None);
                changed = true;
            }
            for (i, c) in cars::RETAIL.iter().enumerate() {
                if ui.selectable_label(now == Some(i as u64), *c).clicked() {
                    v["vehicle"] = json!(i);
                    changed = true;
                }
            }
        });
        ui.end_row();
        changed
    }

    /// Below a rival's fields: what the whole level knows of it.
    pub(crate) fn rival_notes(&mut self, ui: &mut egui::Ui) {
        self.play_warnings(ui, "rivals");
        self.roads_box(ui);
    }

    /// A car of the base world's own that the game drives: what it does in this level.
    pub(crate) fn inspect_base_rival(&mut self, ui: &mut egui::Ui, path: &str) {
        let Some(p) = self.level.edit.proj.as_ref() else { return };
        let link = format!("{}{path}", p.base_prefix());
        let port = p.patch(path, "port").and_then(Value::as_i64).or_else(|| self.level.edit.base.get("tileCars")?.iter().find(|e| e["path"] == path)?["port"].as_i64());
        if port.is_none_or(|n| (1..=4).contains(&n)) {
            return; // a player's
        }
        let usual = usual_role(p);
        let mut v = json!({});
        if let Some(r) = p.level["rivals"].get(&link) {
            v["rival"] = r.clone();
        }
        let mut changed = false;
        egui::Grid::new(("base_rival", path)).num_columns(2).show(ui, |ui| changed = Self::rival_fields(ui, &mut v, path, usual, false));
        self.rival_notes(ui);
        ui.separator();
        if changed {
            let before = self.level.edit.before();
            let Some(p) = self.level.edit.proj.as_mut() else { return };
            if !p.level["rivals"].is_object() {
                p.level["rivals"] = json!({});
            }
            put(&mut p.level["rivals"], &link, v.get("rival").cloned());
            if p.level["rivals"].as_object().is_some_and(|o| o.is_empty()) {
                put(&mut p.level, "rivals", None);
            }
            self.edited(before);
        }
    }

    // ---- medals --------------------------------------------------------------------------------------

    /// The level's medal times, in its settings.
    pub(crate) fn inspect_medals(&mut self, ui: &mut egui::Ui) {
        let Some(p) = self.level.edit.proj.as_ref() else { return };
        if !matches!(p.level["mode"].as_str(), Some("challenge" | "mission")) {
            return;
        }
        let was = p.level["medals"].clone();
        let mut m = was.clone();
        let errs = self.errors_for("level.jsonc", "medals");
        ui.separator();
        ui.strong("Medals");
        Self::show_errors(ui, &errs);
        let mut on = m.is_object();
        if ui.checkbox(&mut on, "a gold, a silver and a bronze time").on_hover_text("shown before the start and after the finish, with your best time, which is kept with the save").changed() {
            m = if on { json!({"gold": 45, "silver": 55, "bronze": 70}) } else { Value::Null };
        }
        if on {
            egui::Grid::new("medals").num_columns(2).show(ui, |ui| {
                for (k, c) in [("gold", egui::Color32::from_rgb(255, 205, 70)), ("silver", egui::Color32::from_rgb(200, 210, 220)), ("bronze", egui::Color32::from_rgb(215, 140, 80))] {
                    ui.colored_label(c, k);
                    let mut t = m[k].as_f64().unwrap_or(0.0);
                    ui.horizontal(|ui| {
                        if ui.add(egui::DragValue::new(&mut t).range(0.0..=3600.0).speed(0.25).max_decimals(1).suffix(" s")).on_hover_text("0: there is none").changed() {
                            put(&mut m, k, (t > 0.0).then(|| json!((t * 10.0).round() / 10.0)));
                        }
                        ui.weak(if t > 0.0 { format!("{}:{:04.1}", (t / 60.0) as i64, t % 60.0) } else { "none".into() });
                    });
                    ui.end_row();
                }
            });
            if ui.button("From my last test drive").on_hover_text("gold is a little faster than you just drove it, silver a little slower, bronze an easy run").clicked() {
                match Driven::last(&self.testdrive_scratch_dir()).and_then(|d| d.seconds()) {
                    Some(s) => {
                        m = medals_of(s);
                        self.toast(format!("Your drive took {s:.1} s: medals set by it."), false);
                    }
                    None => self.toast("No test drive to take the time from yet: start one, finish the level, and quit the game.", true),
                }
            }
        }
        self.play_warnings(ui, "medals");
        if m != was {
            let before = self.level.edit.before();
            let Some(p) = self.level.edit.proj.as_mut() else { return };
            put(&mut p.level, "medals", m.is_object().then_some(m));
            self.edited(before);
        }
    }
}

/// Medal times by a run of so many seconds.
fn medals_of(s: f64) -> Value {
    let r = |x: f64| (x * 2.0).round() / 2.0;
    json!({"gold": r(s * 0.96), "silver": r(s * 1.1), "bronze": r(s * 1.35)})
}

#[cfg(test)]
mod tests {
    use super::*;

    fn project() -> Project {
        let d = std::env::temp_dir().join(format!("hwvx-paths-{}-{:?}", std::process::id(), std::thread::current().id()));
        let _ = std::fs::remove_dir_all(&d);
        std::fs::create_dir_all(&d).unwrap();
        std::fs::write(d.join("level.jsonc"), r##"{"mode": "challenge", "routes": {"a": {"points": [[0,0,0],[100,0,0],[100,0,100]], "loop": true}}, "walls": {"w": {"posts": [[0,0,0],[50,0,0]], "color": "#112233"}}}"##).unwrap();
        Project::load(&d).unwrap()
    }

    #[test]
    fn points_are_found_and_moved() {
        let mut p = project();
        assert_eq!(point_at(&p, "routes", "a", 1), Some([100.0, 0.0, 0.0]));
        // one past the end is the last (one was just taken out)
        assert_eq!(point_at(&p, "walls", "w", 9), Some([50.0, 0.0, 0.0]));
        assert_eq!(point_at(&p, "walls", "gone", 0), None);
        set_point(&mut p, "walls", "w", 0, [1.25, 2.0, 3.0]);
        assert_eq!(p.level["walls"]["w"]["posts"][0], json!([1.25, 2.0, 3.0]));
        assert_eq!(pickable(&p).len(), 5);
        assert_eq!(length(&[[0.0; 3], [100.0, 0.0, 0.0], [100.0, 0.0, 100.0]], false), 200.0);
    }

    #[test]
    fn marks_close_a_ring() {
        let p = project();
        let mut m = vec![];
        marks(&p, &Some(Sel::Own("routes".into(), "a".into())), 2, &mut m);
        let yellow = |x: &&Value| x["color"] == json!([255, 240, 40]);
        // the route: three lines, three arrows of two strokes, its selected point
        assert_eq!(m.iter().filter(yellow).count(), 3 + 6 + 1);
        assert_eq!(m.iter().filter(|x| x["kind"] == "sphere").count(), 1);
        // the wall in its colour
        assert!(m.iter().any(|x| x["color"] == json!([0x11, 0x22, 0x33])));
    }

    #[test]
    fn a_new_wall_is_across_the_view() {
        let p = project();
        let (k, n, v) = Browser::path_new(&p, AddKind::Wall, [10.0, 5.0, 20.0], 0.0).unwrap();
        assert_eq!((k, n.as_str()), ("walls", "wall1"));
        assert_eq!(v["posts"], json!([[-35.0, 5.0, 20.0], [55.0, 5.0, 20.0]]));
        let (_, n, v) = Browser::path_new(&p, AddKind::Ring, [0.0; 3], 1.0).unwrap();
        assert_eq!((n.as_str(), v["posts"].as_array().unwrap().len(), &v["keep"]), ("edge1", 12, &json!("in")));
        let (_, _, v) = Browser::path_new(&p, AddKind::Route, [0.0; 3], 0.0).unwrap();
        assert_eq!(v["race"], true);
        assert!(Browser::path_new(&p, AddKind::Start, [0.0; 3], 0.0).is_none());
    }

    #[test]
    fn medals_by_a_run() {
        assert_eq!(medals_of(40.0), json!({"gold": 38.5, "silver": 44.0, "bronze": 54.0}));
    }
}
