//! Whole worlds (the viewer's `worlds`, `world`, `overlays`, `goto`; src/port/viewer_world.c):
//! the left panel's Worlds tab (every level of the MCP's progression scripts, by mode; a
//! double-click loads one as the game does, its quadrants streaming around the camera), the
//! world's overlay toggles, the camera mode (orbit / free fly: WASD, Q/E down/up, shift faster,
//! the wheel sets the speed, a left drag looks), go to the start, focus the selected object, and
//! the world's numbers (quadrants loaded, the camera's, fps).

use crate::{Browser, Page, Pending};
use eframe::egui;
use hwvx_browser::content_tracks;
use serde_json::{Value, json};
use std::time::Instant;

/// The overlays `overlays` takes, with what they show.
pub const OVERLAYS: [(&str, &str); 7] = [
    ("regions", "quadrant regions (BSPN0, as boxes)"),
    ("loaded", "loaded quadrants: green in view, blue loaded, yellow the camera's"),
    ("collision", "the collision pack's crease edges"),
    ("volumes", "fog / reverb / trigger volumes"),
    ("spawns", "tile cars (green: players), creatures, pickups, teleporters, lights"),
    ("paths", "the AI's nav graph (yellow: way points)"),
    ("objects", "placed instances and effect points"),
];

#[derive(Clone)]
pub struct WorldEntry {
    pub mode: String,
    pub name: String,
    pub world: String,
    /// as the game's menus have it: "Challenge 4", "Turbine City"
    pub title: String,
}

/// The viewer's lists, as the main menu calls them (the multi-player battles are the same worlds
/// as the others).
const GROUPS: [(&str, &str); 6] = [
    ("joyride", "Joyride"),
    ("adventure", "Adventure missions"),
    ("challenge", "Challenges"),
    ("battle", "Battle arenas"),
    ("drag", "Drag races"),
    ("mpdrag", "Drag races, more players"),
];

fn title_of(mode: &str, at: usize, name: &str) -> String {
    let m = match mode {
        "adventure" => "mission",
        "mpdrag" => "drag",
        "mpbattle" => "battle",
        m => m,
    };
    let track = content_tracks::mode_named(m).map(|m| m.first as usize + at);
    track.and_then(|t| content_tracks::RETAIL.get(t)).filter(|t| !t.is_empty()).map_or(name.to_string(), |t| t.to_string())
}

#[derive(Default)]
pub struct WorldState {
    pub list: Vec<WorldEntry>,
    pub filter: String,
    pub status: Value,     // the viewer's "world" (null: none loaded)
    pub tab_worlds: bool,  // the left panel shows the worlds
    pub fly: bool,
    pub last_move: Option<Instant>,
    /// the 3D view's switches (the viewer's view3d; off: as the game draws)
    pub no_clip: bool,
    pub all_quads: bool,
    pub no_fog: bool,
    /// where the camera was last in each world, to go back to
    pub cameras: std::collections::HashMap<String, Value>,
}

impl Browser {
    /// The 3D view's switches to the viewer (view3d; the game's own play never has them).
    pub(crate) fn send_view3d(&mut self) {
        let v = json!({"clip": !self.world.no_clip, "allQuads": self.world.all_quads, "fog": !self.world.no_fog});
        self.request("view3d", v, Pending::Quiet);
    }

    pub(crate) fn worlds_reply(&mut self, r: Value) {
        self.world.list = r["worlds"]
            .as_array()
            .map(|a| {
                let mut seen: std::collections::HashMap<String, usize> = Default::default();
                a.iter()
                    .map(|w| {
                        let (mode, name) = (w["mode"].as_str().unwrap_or("").to_string(), w["name"].as_str().unwrap_or("").to_string());
                        let at = seen.entry(mode.clone()).or_default();
                        *at += 1;
                        WorldEntry { title: title_of(&mode, *at - 1, &name), mode, name, world: w["world"].as_str().unwrap_or("").into() }
                    })
                    .collect()
            })
            .unwrap_or_default();
    }

    /// A world loaded (or the status's): its outline when it is new.
    pub(crate) fn world_status(&mut self, w: &Value) {
        let new_pack = w["pack"].as_str().map(str::to_string);
        let old_pack = self.world.status["pack"].as_str().map(str::to_string);
        self.world.status = w.clone();
        if let Some(p) = new_pack {
            // not again while one is on its way: status and input replies come every frame
            let asked = self.pending.values().any(|(w, _)| matches!(w, crate::Pending::Outline(x) if *x == p));
            if !asked && (Some(&p) != old_pack.as_ref() || self.outline.as_ref().map(|o| &o.pack) != Some(&p)) {
                self.selected = None;
                self.detail = None;
                self.request("outline", json!({"pack": p}), Pending::Outline(p.clone()));
            }
        }
    }

    pub(crate) fn load_world(&mut self, w: &WorldEntry) {
        self.note(format!("opening {}…", w.title));
        self.request("world", json!({"name": w.world}), Pending::World);
    }

    /// The list down the left of a page with the 3D view.
    pub(crate) fn left_panel(&mut self, ui: &mut egui::Ui, page: Page) {
        ui.add_space(4.0);
        match page {
            Page::Cars => self.car_list(ui),
            Page::Worlds => self.world_list(ui),
            Page::Level => {
                egui::ScrollArea::vertical().id_salt("level-side").auto_shrink([false, false]).show(ui, |ui| self.level_panel(ui));
            }
            Page::Mods => {
                egui::ScrollArea::vertical().id_salt("mods-side").auto_shrink([false, false]).show(ui, |ui| self.content_panel(ui));
            }
            Page::Media => {
                ui.horizontal(|ui| {
                    ui.selectable_value(&mut self.movies.audio_tab, true, "Music and sounds");
                    ui.selectable_value(&mut self.movies.audio_tab, false, "Movies");
                });
                ui.separator();
                if self.media.view == crate::View::Scene || self.media.view == crate::View::Audio {
                    // (what is picked on the left is what the middle shows)
                    self.media.view = if self.movies.audio_tab { crate::View::Audio } else { crate::View::Scene };
                }
                if self.movies.audio_tab { self.audio_side(ui) } else { self.movie_list(ui) }
            }
            _ => self.pack_list(ui),
        }
    }

    /// What the menus call a world of the game ("Challenge 4"), by its path; a file's own name
    /// for one they don't list.
    pub(crate) fn world_name(&self, world: &str) -> String {
        self.world.list.iter().find(|w| w.world.eq_ignore_ascii_case(world)).map(|w| w.title.clone()).unwrap_or_else(|| world.rsplit(['\\', '/']).next().unwrap_or(world).to_string())
    }

    fn world_list(&mut self, ui: &mut egui::Ui) {
        ui.add(egui::TextEdit::singleline(&mut self.world.filter).hint_text("🔍 Find a level").desired_width(f32::INFINITY));
        let loaded = self.world.status["world"].as_str().map(str::to_string);
        if loaded.is_some() {
            egui::CollapsingHeader::new("What the view shows").id_salt("world-controls").show(ui, |ui| self.world_controls(ui));
        }
        let find = hwvx_browser::art::plain(&self.world.filter);
        let mut load = None;
        egui::ScrollArea::vertical().id_salt("worlds").auto_shrink([false, false]).show(ui, |ui| {
            if self.world.list.is_empty() {
                ui.weak(if self.viewer.is_some() { "reading the levels…" } else { "The 3D view is starting…" });
            }
            for (mode, label) in GROUPS {
                let rows: Vec<&WorldEntry> = self
                    .world
                    .list
                    .iter()
                    .filter(|w| w.mode == mode)
                    .filter(|w| find.is_empty() || hwvx_browser::art::plain(&format!("{} {label} {}", w.title, w.name)).contains(&find))
                    .collect();
                if rows.is_empty() {
                    continue;
                }
                egui::CollapsingHeader::new(egui::RichText::new(label).strong()).id_salt(mode).default_open(mode == "joyride").open((!find.is_empty()).then_some(true)).show(ui, |ui| {
                    for w in rows {
                        let on = loaded.as_deref().is_some_and(|l| l.eq_ignore_ascii_case(&w.world));
                        let r = ui.add_sized([ui.available_width(), 24.0], egui::Button::selectable(on, &w.title).right_text(egui::RichText::new(&w.name).small().weak()));
                        if r.clicked() {
                            load = Some(w.clone());
                        }
                    }
                });
            }
        });
        if let Some(w) = load {
            self.load_world(&w);
        }
    }

    fn world_controls(&mut self, ui: &mut egui::Ui) {
        let st = self.world.status.clone();
        ui.label(
            egui::RichText::new(format!(
                "{} quadrants · {} loaded ({} in view) · camera in {} · loaded in {:.0} ms",
                st["quads"],
                st["loaded"],
                st["visible"],
                st["cameraQuad"],
                st["loadMs"].as_f64().unwrap_or(0.0)
            ))
            .small()
            .weak(),
        );
        ui.horizontal(|ui| {
            if ui.button("Start").on_hover_text("go to player 1's start (G)").clicked() {
                self.request("goto", json!({"port": 1}), Pending::Camera);
            }
            if ui.add_enabled(self.selected.is_some(), egui::Button::new("Focus")).on_hover_text("the camera on the selected object (F)").clicked() {
                if let (Some(n), Some(o)) = (self.selected.clone(), &self.outline) {
                    let pack = o.pack.clone();
                    self.request("focus", json!({"pack": pack, "node": n}), Pending::Quiet);
                }
            }
        });
        ui.label("Overlays");
        let ov = st["overlays"].clone();
        let mut changes = serde_json::Map::new();
        ui.horizontal_wrapped(|ui| {
            for (name, tip) in OVERLAYS {
                let mut on = ov[name].as_bool().unwrap_or(false);
                if ui.checkbox(&mut on, name).on_hover_text(tip).changed() {
                    changes.insert(name.to_string(), Value::Bool(on));
                }
            }
            // hooks other layers add (trigger volumes ...): whatever else the viewer lists
            if let Some(o) = ov.as_object() {
                for (name, v) in o {
                    if OVERLAYS.iter().any(|(n, _)| n == name) {
                        continue;
                    }
                    let mut on = v.as_bool().unwrap_or(false);
                    if ui.checkbox(&mut on, name.as_str()).changed() {
                        changes.insert(name.clone(), Value::Bool(on));
                    }
                }
            }
        });
        if !changes.is_empty() {
            for (k, v) in &changes {
                self.world.status["overlays"][k] = v.clone();
            }
            self.request("overlays", Value::Object(changes), Pending::Quiet);
        }
        ui.label("View");
        ui.horizontal_wrapped(|ui| {
            let mut clip = !self.world.no_clip;
            let mut all = self.world.all_quads;
            let mut fog = !self.world.no_fog;
            let a = ui.checkbox(&mut clip, "Geometry clipping")
                .on_hover_text("off: nothing disappears with distance (no far clipping plane, no draw distances, no culling)")
                .changed();
            let b = ui.checkbox(&mut all, "Load all quadrants")
                .on_hover_text("every quadrant loaded at once, not only those around the camera")
                .changed();
            let c = ui.checkbox(&mut fog, "Fog").on_hover_text("off: no distance fog (the sky keeps its haze)").changed();
            if a || b || c {
                self.world.no_clip = !clip;
                self.world.all_quads = all;
                self.world.no_fog = !fog;
                self.send_view3d();
            }
        });
        if ui.button("Unload world").clicked() {
            self.request("world_unload", json!({}), Pending::Quiet);
            self.world.status = Value::Null;
            self.outline = None;
            self.selected = None;
            self.detail = None;
        }
    }

    /// Held fly keys over the preview: one `move` event a UI frame (the time since the last).
    pub(crate) fn fly_keys(&mut self, ui: &egui::Ui, events: &mut Vec<Value>) {
        use egui::Key;
        let (w, s, a, d, q, e, shift) = ui.input(|i| {
            (i.key_down(Key::W), i.key_down(Key::S), i.key_down(Key::A), i.key_down(Key::D), i.key_down(Key::Q), i.key_down(Key::E), i.modifiers.shift)
        });
        let fwd = (w as i32 - s as i32) as f32;
        let right = (d as i32 - a as i32) as f32;
        let up = (e as i32 - q as i32) as f32;
        let now = Instant::now();
        if fwd == 0.0 && right == 0.0 && up == 0.0 {
            self.world.last_move = None;
            return;
        }
        let dt = self.world.last_move.map(|t| now.duration_since(t).as_secs_f32()).unwrap_or(1.0 / 60.0).min(0.1);
        self.world.last_move = Some(now);
        self.world.fly = true;
        events.push(json!({"type": "move", "forward": fwd, "right": right, "up": up, "dt": dt, "fast": shift}));
        ui.ctx().request_repaint();
    }
}

#[cfg(test)]
mod tests {
    #[test]
    fn worlds_as_the_menus_name_them() {
        assert_eq!(super::title_of("challenge", 3, "ch1_l8"), "Challenge 4");
        assert_eq!(super::title_of("adventure", 0, "world1l1"), "Mission 1");
        assert_eq!(super::title_of("joyride", 4, "world5"), "Underworld");
        assert_eq!(super::title_of("mpdrag", 0, "race1l1"), "Downtown Race");
        assert_eq!(super::title_of("other", 0, "x"), "x");
        assert_eq!(super::title_of("joyride", 99, "x"), "x");
    }
}
