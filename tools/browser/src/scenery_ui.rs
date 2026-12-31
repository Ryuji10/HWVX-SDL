//! The level editor's scenery: "+ Add > Scenery..." shows every kind of object the level's world
//! has (its barrels, signs, fences, parked cars), each by a picture the game behind the 3D view
//! draws of it (the viewer's screenshot `objects`), since the game has no names for them. The one
//! chosen goes on the ground under the camera. A piece of scenery (level.jsonc `props`) is a copy
//! of one the world has, placed, turned and tilted; it does what the one it copies does: breaks,
//! blocks a car, or is only looked at.

use crate::level_edit::{AddKind, Sel, round, set_own, table_of, vec3};
use crate::{Browser, Pending};
use eframe::egui;
use serde_json::{Value, json};

/// Pictures asked for at once (a square sheet of them, five to a row).
const SHEET: usize = 25;
const COLS: usize = 5;

#[derive(Clone, Copy, PartialEq, Default)]
pub enum Show {
    #[default]
    All,
    Breaks,
    Solid,
    Look,
}

/// A kind of object of the world: one of them to copy, and how it is used there.
pub struct Kind {
    pub path: String,
    kind: i64,
    count: usize,
    /// a car breaks it; else it blocks a car; else it is only looked at
    breaks: bool,
    solid: bool,
    size: [f32; 3],
    /// None: not asked for yet, or nothing was seen of it from the front
    picture: Option<egui::TextureHandle>,
    hash: u64,
    /// no picture from either side (a light's glow): left out of the window
    blank: bool,
}

#[derive(Default)]
pub struct SceneryState {
    pub open: bool,
    /// the world the kinds are of
    world: String,
    kinds: Vec<Kind>,
    sel: Option<usize>,
    show: Show,
    /// the sheet asked for: its kinds, and seen from behind (those the front showed nothing of)
    asked: Option<(Vec<usize>, bool)>,
    /// the kinds still to draw, from the front, then from behind
    todo: Vec<usize>,
    behind: Vec<usize>,
    said: String,
}

impl Show {
    fn has(self, k: &Kind) -> bool {
        match self {
            Show::All => true,
            Show::Breaks => k.breaks,
            Show::Solid => k.solid && !k.breaks,
            Show::Look => !k.solid && !k.breaks,
        }
    }
}

fn does(breaks: bool, solid: bool) -> &'static str {
    match (breaks, solid) {
        (true, _) => "breaks when hit",
        (_, true) => "solid: stops a car",
        _ => "to look at: cars pass through",
    }
}

fn metres(s: [f32; 3]) -> String {
    format!("{:.0} wide, {:.0} high, {:.0} deep", s[0], s[1], s[2])
}

/// (breaks, solid) of a record of the viewer's `instances`.
fn nature(e: &Value) -> (bool, bool) {
    let solid = e["static"] == 0 && e["collides"] != 0 && e["shape"].as_i64().is_some_and(|s| s != 4);
    (solid && e["breaks"].as_i64().unwrap_or(0) != 0, solid)
}

/// What a record of the viewer's `instances` does, in words.
pub(crate) fn words(e: &Value) -> &'static str {
    let (b, s) = nature(e);
    does(b, s)
}

impl Browser {
    /// A piece of scenery the world has already: what it is, taken out of the level or not, and
    /// another like it.
    pub(crate) fn inspect_standing(&mut self, ui: &mut egui::Ui, path: &str) {
        let Some(e) = self.level.edit.base.get("instances").and_then(|l| l.iter().find(|e| e["path"] == path)).cloned() else { return };
        if let Some(t) = self.level.edit.scenery.kinds.iter().find(|k| Some(k.kind) == e["kind"].as_i64()).and_then(|k| k.picture.as_ref()) {
            ui.add(egui::Image::new(t).fit_to_exact_size(egui::vec2(110.0, 110.0)).corner_radius(5.0));
        }
        ui.label(words(&e));
        let look = e["static"] == 1;
        let Some(p) = self.level.edit.proj.as_ref() else { return };
        // hidden: a solid one is switched off (here, and as each round starts); one only looked
        // at is never near enough to be drawn
        let was = if look { p.patch(path, "drawDist").and_then(Value::as_f64) == Some(0.0) } else { p.patch(path, "mode").is_some_and(|m| m == "off" || m == 0) };
        let mut out = was;
        ui.horizontal(|ui| {
            ui.checkbox(&mut out, "Take it out of this level").on_hover_text("only here: the world itself, and its other levels, keep it");
            if ui.button("Copy it").on_hover_text("a piece of the level's own like it, in the same place: move it where you want it").clicked() {
                self.prop_of_standing(&e);
            }
        });
        if out != was {
            let before = self.level.edit.before();
            let Some(p) = self.level.edit.proj.as_mut() else { return };
            let fields = if look { [("hasDrawDist", json!(1)), ("drawDist", json!(0.0))] } else { [("mode", json!("off")), ("defMode", json!(0))] };
            for (f, v) in fields {
                p.set_patch(path, f, out.then_some(v));
            }
            self.edited(before);
        }
        ui.separator();
    }

    fn prop_of_standing(&mut self, e: &Value) {
        let (Some(path), Some(c)) = (e["path"].as_str(), vec3(&e["pos"])) else { return };
        let q = path.split('/').nth(3).and_then(|q| q.parse::<i64>().ok()).unwrap_or(-1);
        // its heading (one that is tilted too comes upright)
        let n = |i: usize| e["quat"][i].as_f64().unwrap_or(0.0);
        let rot = (2.0 * (n(0) * n(2) + n(3) * n(1))).atan2(1.0 - 2.0 * (n(0) * n(0) + n(1) * n(1)));
        let Some(p) = self.level.edit.proj.as_mut() else { return };
        let before = p.snapshot();
        let name = p.free_name("props", "prop");
        let t = format!("{}{path}", p.base_prefix());
        set_own(p, "props", &name, json!({"pos": [round(c[0]), round(c[1]), round(c[2])], "rotY": (rot * 10000.0).round() / 10000.0, "quad": q, "template": t}));
        self.edited(before);
        self.edit_select(Sel::Own("props".into(), name));
    }

    /// The record a prop copies.
    fn prop_source(&self, v: &Value) -> Option<&Value> {
        let path = v["template"].as_str()?.rsplit_once("/world_0/")?.1;
        self.level.edit.base.get(table_of(path))?.iter().find(|e| e["path"] == path)
    }

    /// Its model's box, in the model's own axes.
    pub(crate) fn prop_box(&self, v: &Value) -> Option<([f32; 3], [f32; 3])> {
        if v["model"].is_string() {
            return self.piece_box(v); // (a model of the level's own)
        }
        let e = self.prop_source(v)?;
        Some((vec3(&e["min"])?, vec3(&e["max"])?))
    }

    /// How far above the ground its place is when it stands on it.
    pub(crate) fn prop_rest(&self, v: &Value) -> f32 {
        self.prop_box(v).map_or(0.0, |(lo, _)| -lo[1])
    }

    /// What it does, for the lists.
    pub(crate) fn prop_words(&self, v: &Value) -> String {
        self.prop_source(v).map(nature).map_or(String::new(), |(b, s)| format!("  ·  {}", does(b, s)))
    }

    /// The kinds of the world on show, found again when the world changes; their pictures asked
    /// for a sheet at a time while the window is open.
    fn scenery_kinds(&mut self) {
        let world = self.level.edit.base_world.clone();
        let Some(list) = self.level.edit.base.get("instances").filter(|l| !l.is_empty()) else { return };
        if self.level.edit.scenery.world != world {
            let mut kinds: Vec<Kind> = Vec::new();
            for e in list.iter().filter(|e| e["model"] == 1) {
                let (Some(kind), Some(path)) = (e["kind"].as_i64(), e["path"].as_str()) else { continue };
                if let Some(k) = kinds.iter_mut().find(|k| k.kind == kind) {
                    k.count += 1;
                    continue;
                }
                let (Some(lo), Some(hi)) = (vec3(&e["min"]), vec3(&e["max"])) else { continue };
                let (breaks, solid) = nature(e);
                kinds.push(Kind { path: path.into(), kind, count: 1, breaks, solid, size: [hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2]], picture: None, hash: 0, blank: false });
            }
            kinds.sort_by_key(|k| std::cmp::Reverse(k.count));
            let st = &mut self.level.edit.scenery;
            st.todo = (0..kinds.len()).rev().collect();
            st.kinds = kinds;
            st.behind.clear();
            st.asked = None;
            st.sel = None;
            st.world = world;
        }
        let st = &mut self.level.edit.scenery;
        if st.asked.is_some() || (st.todo.is_empty() && st.behind.is_empty()) {
            return;
        }
        let back = st.todo.is_empty();
        let from = if back { &mut st.behind } else { &mut st.todo };
        let at = from.len().saturating_sub(SHEET);
        let mut some = from.split_off(at);
        some.reverse();
        let paths: Vec<&str> = some.iter().map(|&i| st.kinds[i].path.as_str()).collect();
        let file = self.args.pref.clone().unwrap_or_else(hwvx_browser::resources::default_pref).join("scenery-sheet.png");
        let args = json!({"path": file.display().to_string(), "objects": paths, "cols": COLS, "turn": if back { 215 } else { 35 }});
        st.asked = Some((some, back));
        if !self.request("screenshot", args, Pending::PropSheet) {
            self.sheet_reply(None);
        }
    }

    /// A sheet is drawn (None: it couldn't be): cut into its pictures.
    pub(crate) fn sheet_reply(&mut self, r: Option<Value>) {
        let Some((some, back)) = self.level.edit.scenery.asked.take() else { return };
        let img = r.as_ref().and_then(|r| {
            let data = std::fs::read(r["path"].as_str()?).ok()?;
            xdlrs::modcheck::image::read_png(&data).ok()
        });
        let tile = r.as_ref().and_then(|r| r["tile"].as_u64()).unwrap_or(0) as usize;
        let ctx = self.ctx.clone();
        let st = &mut self.level.edit.scenery;
        let Some(img) = img.filter(|i| tile >= 8 && i.w >= tile * COLS) else {
            // (tried once: the window says so, its tiles stay without pictures)
            st.said = "the pictures couldn't be drawn; the pieces can still be placed".into();
            st.todo.clear();
            st.behind.clear();
            return;
        };
        for (n, i) in some.into_iter().enumerate() {
            let (x0, y0) = (n % COLS * tile, n / COLS * tile);
            let mut px = Vec::with_capacity(tile * tile * 4);
            for y in y0..(y0 + tile).min(img.h) {
                let a = (y * img.w + x0) * 4;
                px.extend_from_slice(&img.px[a..a + tile * 4]);
            }
            px.resize(tile * tile * 4, 0);
            px.chunks_exact_mut(4).for_each(|p| p[3] = 255);
            // seen at all: enough of the tile isn't its background
            let bg: [u8; 3] = [px[0], px[1], px[2]];
            let seen = px.chunks_exact(4).filter(|p| (0..3).any(|k| p[k].abs_diff(bg[k]) > 6)).count();
            let k = &mut st.kinds[i];
            if seen < tile * tile / 200 {
                if back { k.blank = true } else { st.behind.push(i) }
                continue;
            }
            use std::hash::{Hash, Hasher};
            let mut h = std::collections::hash_map::DefaultHasher::new();
            px.hash(&mut h);
            k.hash = h.finish();
            k.picture = Some(ctx.load_texture(format!("prop_{i}"), egui::ColorImage::from_rgba_unmultiplied([tile, tile], &px), egui::TextureOptions::LINEAR));
            // the same thing twice (the world's file has some objects several times over)
            let (hash, breaks, solid, count) = (k.hash, k.breaks, k.solid, k.count);
            if let Some(o) = st.kinds.iter().position(|o| o.hash == hash && !o.blank && o.breaks == breaks && o.solid == solid).filter(|&o| o != i) {
                st.kinds[o].count += count;
                st.kinds[i].blank = true;
            }
        }
        ctx.request_repaint();
    }

    pub(crate) fn scenery_window(&mut self, ui: &mut egui::Ui) {
        if !self.level.edit.scenery.open || self.level.edit.proj.is_none() {
            return;
        }
        let shown = self.shows_level_world();
        if shown {
            self.scenery_kinds();
        }
        let mut open = true;
        let mut add = false;
        let changing = matches!(&self.level.edit.sel, Some(Sel::Own(k, _)) if k == "props");
        let mut change = false;
        let mut put = false;
        egui::Window::new("Add scenery").open(&mut open).collapsible(false).default_pos([452.0, 70.0]).default_size([600.0, 560.0]).min_width(560.0).show(ui.ctx(), |ui| {
            ui.horizontal(|ui| {
                for (i, t) in ["This world's", "Ready-made", "My models"].into_iter().enumerate() {
                    ui.selectable_value(&mut self.level.edit.pieces.tab, i, egui::RichText::new(t).size(15.0));
                }
            });
            if self.level.edit.pieces.tab != 0 {
                put = self.piece_page(ui, shown);
                return;
            }
            let st = &mut self.level.edit.scenery;
            ui.label("Everything standing in this world. Pick one, then put it where the camera looks.");
            ui.horizontal(|ui| {
                for (s, t) in [(Show::All, "All"), (Show::Breaks, "Breaks"), (Show::Solid, "Solid"), (Show::Look, "To look at")] {
                    let n = st.kinds.iter().filter(|k| !k.blank && s.has(k)).count();
                    ui.selectable_value(&mut st.show, s, format!("{t} ({n})"));
                }
                if st.asked.is_some() {
                    ui.spinner();
                    ui.label(egui::RichText::new("drawing the pictures").small().weak());
                }
            });
            if !st.said.is_empty() {
                ui.label(egui::RichText::new(&st.said).small().weak());
            }
            ui.separator();
            let side = 92.0;
            egui::ScrollArea::vertical().id_salt("scenery").max_height(400.0).auto_shrink([false, false]).show(ui, |ui| {
                if !shown {
                    ui.label("Open the level's world in the 3D view first.");
                }
                ui.horizontal_wrapped(|ui| {
                    ui.spacing_mut().item_spacing = egui::vec2(6.0, 6.0);
                    for i in 0..st.kinds.len() {
                        let k = &st.kinds[i];
                        if k.blank || !st.show.has(k) {
                            continue;
                        }
                        let on = st.sel == Some(i);
                        let (rect, r) = ui.allocate_exact_size(egui::vec2(side, side), egui::Sense::click());
                        let p = ui.painter();
                        p.rect_filled(rect, 5.0, egui::Color32::from_rgb(38, 41, 51));
                        if let Some(t) = &k.picture {
                            p.image(t.id(), rect.shrink(2.0), egui::Rect::from_min_max(egui::pos2(0.0, 0.0), egui::pos2(1.0, 1.0)), egui::Color32::WHITE);
                        } else {
                            p.text(rect.center(), egui::Align2::CENTER_CENTER, "...", egui::FontId::proportional(14.0), ui.visuals().weak_text_color());
                        }
                        let line = if on { ui.visuals().selection.bg_fill } else if r.hovered() { ui.visuals().weak_text_color() } else { egui::Color32::TRANSPARENT };
                        p.rect_stroke(rect, 5.0, egui::Stroke::new(2.0, line), egui::StrokeKind::Inside);
                        let r = r.on_hover_text(format!("{}\n{}\n{} in this world", does(k.breaks, k.solid), metres(k.size), k.count));
                        if r.clicked() {
                            st.sel = Some(i);
                        }
                        if r.double_clicked() {
                            add = true;
                        }
                    }
                });
            });
            ui.separator();
            ui.horizontal(|ui| {
                add |= ui.add_enabled(shown && st.sel.is_some(), egui::Button::new("Put it here")).on_hover_text("on the ground under the camera (or double-click its picture)").clicked();
                if changing {
                    change = ui.add_enabled(st.sel.is_some(), egui::Button::new("Swap the selected one for it")).clicked();
                }
                if let Some(k) = st.sel.and_then(|i| st.kinds.get(i)) {
                    ui.label(egui::RichText::new(format!("{}  ·  {}", does(k.breaks, k.solid), metres(k.size))).small().weak());
                }
            });
        });
        self.level.edit.scenery.open = open;
        if put {
            self.add_piece_here();
        }
        if add {
            self.add_placed(AddKind::Prop);
        }
        if change {
            self.prop_swap();
        }
    }

    /// The template link of the kind chosen.
    fn prop_chosen(&self) -> Option<String> {
        let st = &self.level.edit.scenery;
        Some(format!("{}{}", self.level.edit.proj.as_ref()?.base_prefix(), st.kinds.get(st.sel?)?.path))
    }

    /// The kind chosen, on the ground at g, its front to the camera.
    pub(crate) fn prop_add(&mut self, g: [f32; 3], quad: i64) {
        let Some(t) = self.prop_chosen() else { return };
        if quad < 0 {
            self.note("that place is outside the world: look at the track and try again".into());
            return;
        }
        let mut v = json!({"pos": [0, 0, 0], "rotY": 0.0, "quad": quad, "template": t});
        let yaw = self.camera["yaw"].as_f64().unwrap_or(0.0).to_radians();
        v["rotY"] = json!((yaw.sin().atan2(yaw.cos()) * 10000.0).round() / 10000.0);
        v["pos"] = json!([round(g[0]), round(g[1] + self.prop_rest(&v)), round(g[2])]);
        let Some(p) = self.level.edit.proj.as_mut() else { return };
        let before = p.snapshot();
        let name = p.free_name("props", "prop");
        set_own(p, "props", &name, v);
        self.edited(before);
        self.edit_select(Sel::Own("props".into(), name));
    }

    /// The selected piece becomes the kind chosen, standing where it stood.
    fn prop_swap(&mut self) {
        let (Some(t), Some(Sel::Own(k, n))) = (self.prop_chosen(), self.level.edit.sel.clone()) else { return };
        let Some(old) = self.level.edit.proj.as_ref().map(|p| p.level["props"][n.as_str()].clone()).filter(|v| k == "props" && v.is_object()) else { return };
        let mut v = old.clone();
        v["template"] = json!(t);
        if let Some(c) = vec3(&old["pos"]) {
            v["pos"] = json!([round(c[0]), round(c[1] - self.prop_rest(&old) + self.prop_rest(&v)), round(c[2])]);
        }
        let Some(p) = self.level.edit.proj.as_mut() else { return };
        let before = p.snapshot();
        p.level["props"][n.as_str()] = v;
        self.edited(before);
    }

    pub(crate) fn inspect_prop(&mut self, ui: &mut egui::Ui, name: &str) {
        let errs = self.errors_for("level.jsonc", &format!("props/{name}"));
        Self::show_errors(ui, &errs);
        let Some(mut v) = self.level.edit.proj.as_ref().map(|p| p.level["props"][name].clone()) else { return };
        let source = self.prop_source(&v).cloned();
        if let Some(e) = &source {
            let (b, s) = nature(e);
            let kind = e["kind"].as_i64();
            if let Some(t) = self.level.edit.scenery.kinds.iter().find(|k| Some(k.kind) == kind).and_then(|k| k.picture.as_ref()) {
                ui.add(egui::Image::new(t).fit_to_exact_size(egui::vec2(110.0, 110.0)).corner_radius(5.0));
            }
            ui.label(does(b, s));
        }
        ui.horizontal(|ui| {
            if ui.button("To the ground").clicked() {
                self.snap_down();
            }
            if ui.button("Copy beside it").on_hover_text("another one, a width to its side").clicked() {
                self.prop_copy(name);
            }
            if ui.button("Swap...").on_hover_text("for another kind, from the scenery window").clicked() {
                self.level.edit.scenery.open = true;
            }
        });
        ui.add(egui::Label::new(egui::RichText::new("drag an axis of the gizmo, or Ctrl/Cmd + drag over the ground, to move it; Ctrl/Cmd + wheel turns it").small().weak()).wrap());
        let mut changed = false;
        let mut moved = false;
        egui::Grid::new(("own_prop", name)).num_columns(2).show(ui, |ui| {
            let mut c = vec3(&v["pos"]).unwrap_or([0.0; 3]);
            ui.label("pos");
            ui.horizontal(|ui| {
                for (i, a) in ["x", "y", "z"].iter().enumerate() {
                    ui.label(*a);
                    moved |= ui.add(egui::DragValue::new(&mut c[i]).speed(0.5)).changed();
                }
            });
            if moved {
                v["pos"] = json!([round(c[0]), round(c[1]), round(c[2])]);
                changed = true;
            }
            ui.end_row();
            ui.label("facing");
            let mut deg = v["rotY"].as_f64().unwrap_or(0.0).to_degrees().clamp(-180.0, 180.0); // (-3.1416 is just past -180: the field would change it every frame)
            if ui.add(egui::DragValue::new(&mut deg).speed(1.0).range(-180.0..=180.0).suffix("°")).changed() {
                v["rotY"] = json!((deg.to_radians() * 10000.0).round() / 10000.0);
                changed = true;
            }
            ui.end_row();
            ui.label("tilt");
            ui.horizontal(|ui| {
                for (k, l) in [("tiltX", "forward"), ("tiltZ", "sideways")] {
                    let mut d = v[k].as_f64().unwrap_or(0.0);
                    ui.label(l);
                    if ui.add(egui::DragValue::new(&mut d).speed(0.5).range(-180.0..=180.0).suffix("°")).on_hover_text("for a slope, or to lay it on its side").changed() {
                        v[k] = json!((d * 10.0).round() / 10.0);
                        changed = true;
                    }
                }
            });
            ui.end_row();
            if source.as_ref().map(nature).is_some_and(|(b, _)| b) {
                ui.label("comes back");
                let mut on = v["respawn"].as_bool().unwrap_or_else(|| v["respawn"].as_i64().unwrap_or(0) != 0);
                if ui.checkbox(&mut on, "").on_hover_text("once broken, it stands again the next time a car drives into this part of the world").changed() {
                    v["respawn"] = json!(on);
                    changed = true;
                }
                ui.end_row();
            }
        });
        if changed {
            let before = self.level.edit.before();
            let pos = vec3(&v["pos"]);
            let Some(p) = self.level.edit.proj.as_mut() else { return };
            p.level["props"][name] = v;
            self.edited(before);
            if let (true, Some(c)) = (moved, pos) {
                self.item_quad("props", name, c);
            }
        }
    }

    /// Another one like it, its own width to the side.
    fn prop_copy(&mut self, name: &str) {
        let Some(mut v) = self.level.edit.proj.as_ref().map(|p| p.level["props"][name].clone()).filter(Value::is_object) else { return };
        let (Some(c), Some((lo, hi))) = (vec3(&v["pos"]), self.prop_box(&v)) else { return };
        let wide = hi[0] - lo[0];
        let mut flat = json!({"rotY": v["rotY"]});
        flat["rotY"] = v["rotY"].clone();
        let at = crate::level_edit::prop_point(&flat, c, [wide * 1.02, 0.0, 0.0]);
        v["pos"] = json!([round(at[0]), round(at[1]), round(at[2])]);
        let Some(p) = self.level.edit.proj.as_mut() else { return };
        let before = p.snapshot();
        let new = p.free_name("props", "prop");
        set_own(p, "props", &new, v);
        self.edited(before);
        self.edit_select(Sel::Own("props".into(), new.clone()));
        self.item_quad("props", &new, at);
    }
}
