//! Scenery of a level's own (level.jsonc `pieces`, src/game/Port_Pieces.h): models placed in a world. The scenery window
//! shows them beside the world's own objects: the ready-made ones that come with the editor (extras/scenery beside the
//! game) and the player's (a scenery folder in the game's own). One put in a level is copied into the level's folder, so
//! the level carries it wherever it goes.

use crate::level_edit::{AddKind, Sel, round, set_own, vec3};
use crate::{Browser, Pending};
use eframe::egui;
use hwvx_browser::carpic;
use serde_json::{Value, json};
use std::collections::HashMap;
use std::path::{Path, PathBuf};
use std::sync::mpsc::{Receiver, channel};
use std::time::SystemTime;
use xdlrs::level_play::{GIVES, PIECES};

/// How many units a metre of a model is (Port_Pieces.h PORT_PIECE_METRE).
const METRE: f32 = 4.25;
/// Its folder in the game's own, and beside the game.
pub(crate) const FOLDER: &str = "scenery";
const SIDE: usize = 184;

/// A model that can be placed.
struct Model {
    path: PathBuf,
    name: String,
    /// what it is when it is placed, unless told otherwise
    is: String,
    /// a pickup or a pad: what it gives
    gives: String,
    size: [f32; 3],
    picture: Option<egui::TextureHandle>,
    error: bool,
}

type Seen = (PathBuf, [String; 2], [f32; 3], Option<(usize, usize, Vec<u8>)>);

#[derive(Default)]
pub(crate) struct PiecesState {
    /// the window shows: 0 the world's own objects, 1 the ready-made models, 2 the player's
    pub tab: usize,
    lists: [Vec<Model>; 2],
    /// the folders as they were read
    stamp: [u64; 2],
    looking: Option<Receiver<Seen>>,
    sel: Option<(usize, usize)>,
    is: String,
    gives: String,
    scale: f32,
    /// a model's box by its file: when it was written, corner to corner
    boxes: HashMap<PathBuf, (Option<SystemTime>, Option<([f32; 3], [f32; 3])>)>,
}

fn called(is: &str) -> (&'static str, &'static str) {
    PIECES.iter().find(|p| p.0 == is).map_or(("?", ""), |p| (p.1, p.2))
}

fn metres(s: [f32; 3]) -> String {
    format!("{:.1} x {:.1} x {:.1} m", s[0], s[2], s[1])
}

/// What a folder of models is like now: another number when anything in it changed.
fn stamp(dir: &Path) -> u64 {
    use std::hash::{Hash, Hasher};
    let mut h = std::collections::hash_map::DefaultHasher::new();
    let mut l: Vec<(String, u64, Option<SystemTime>)> =
        std::fs::read_dir(dir).into_iter().flatten().flatten().filter_map(|e| e.metadata().ok().map(|m| (e.file_name().to_string_lossy().into_owned(), m.len(), m.modified().ok()))).collect();
    l.sort();
    l.hash(&mut h);
    h.finish() | 1
}

/// The models of a folder, by name.
pub(crate) fn models_in(dir: &Path) -> Vec<PathBuf> {
    let mut l: Vec<PathBuf> = std::fs::read_dir(dir).into_iter().flatten().flatten().map(|e| e.path()).filter(|p| p.extension().is_some_and(|e| e.eq_ignore_ascii_case("glb")) && p.is_file()).collect();
    l.sort_by_key(|p| p.file_name().map(|n| n.to_string_lossy().to_lowercase()));
    l
}

/// `from`, a model, into a level's folder as models/NAME.glb: its path there. Another model of the same name there keeps
/// its own.
pub(crate) fn copy_model(from: &Path, dir: &Path) -> Result<String, String> {
    let data = std::fs::read(from).map_err(|e| format!("{}: {e}", from.display()))?;
    let stem: String = from.file_stem().unwrap_or_default().to_string_lossy().chars().map(|c| if c.is_alphanumeric() || " -_().,&'+".contains(c) { c } else { '_' }).take(60).collect();
    let stem = stem.trim().trim_start_matches('.').to_string();
    let stem = if stem.is_empty() { "model".to_string() } else { stem };
    for i in 1..1000 {
        let f = if i == 1 { format!("models/{stem}.glb") } else { format!("models/{stem} {i}.glb") };
        let to = dir.join(&f);
        match std::fs::read(&to) {
            Ok(there) if there == data => return Ok(f),
            Ok(_) => continue,
            Err(_) => {}
        }
        std::fs::create_dir_all(dir.join("models")).map_err(|e| format!("{}: {e}", dir.join("models").display()))?;
        std::fs::write(&to, &data).map_err(|e| format!("{}: {e}", to.display()))?;
        return Ok(f);
    }
    Err("too many models of that name in the level".into())
}

/// A model's picture for the window: the .png beside it, else drawn; its size and what it says it is.
fn look(p: &Path) -> Seen {
    let data = std::fs::read(p).unwrap_or_default();
    let (lo, hi) = carpic::bounds(&data).unwrap_or(([0.0; 3], [0.0; 3]));
    let is = carpic::says(&data, "is").filter(|i| PIECES.iter().any(|p| p.0 == i)).unwrap_or_else(|| "solid".into());
    let px = hwvx_browser::install::read_picture(&p.with_extension("png")).ok().map(|i| hwvx_browser::install::thumbnail(&i, SIDE)).or_else(|| carpic::draw(&data, SIDE, SIDE));
    let gives = carpic::says(&data, "gives").filter(|i| GIVES.iter().any(|p| p.0 == i)).unwrap_or_else(|| "nitro".into());
    (p.to_path_buf(), [is, gives], [hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2]], px.map(|i| (i.w, i.h, i.rgba)))
}

impl Browser {
    /// Where the player's own models are.
    pub(crate) fn own_pieces(&self) -> Option<PathBuf> {
        self.shell.own_dir.as_ref().map(|d| d.join(FOLDER))
    }

    fn piece_folder(&self, tab: usize) -> Option<PathBuf> {
        if tab == 1 {
            return self.shipped_extras(FOLDER);
        }
        self.own_pieces()
    }

    /// The models of a tab, read again when its folder changed; their pictures come one by one.
    fn piece_models(&mut self, tab: usize) {
        let Some(dir) = self.piece_folder(tab) else { return };
        let now = stamp(&dir);
        let st = &mut self.level.edit.pieces;
        if st.stamp[tab - 1] != now {
            st.stamp[tab - 1] = now;
            st.sel = st.sel.filter(|s| s.0 != tab);
            let files = models_in(&dir);
            st.lists[tab - 1] = files
                .iter()
                .map(|p| Model { path: p.clone(), name: p.file_stem().unwrap_or_default().to_string_lossy().into_owned(), is: "solid".into(), gives: "nitro".into(), size: [0.0; 3], picture: None, error: false })
                .collect();
            let (tx, rx) = channel();
            let ctx = self.ctx.clone();
            std::thread::spawn(move || {
                for p in files {
                    if tx.send(look(&p)).is_err() {
                        break;
                    }
                    ctx.request_repaint();
                }
            });
            st.looking = Some(rx);
        }
        while let Some((path, [is, gives], size, px)) = st.looking.as_ref().and_then(|r| r.try_recv().ok()) {
            for m in st.lists.iter_mut().flatten().filter(|m| m.path == path) {
                m.is = is.clone();
                m.gives = gives.clone();
                m.size = size;
                m.error = px.is_none();
                m.picture = px.as_ref().map(|(w, h, p)| self.ctx.load_texture(format!("piece {}", path.display()), egui::ColorImage::from_rgba_unmultiplied([*w, *h], p), egui::TextureOptions::LINEAR));
            }
        }
    }

    /// The scenery window's page of models. True: put the chosen one there.
    pub(crate) fn piece_page(&mut self, ui: &mut egui::Ui, shown: bool) -> bool {
        let tab = self.level.edit.pieces.tab;
        self.piece_models(tab);
        let mut add = false;
        let dir = self.piece_folder(tab);
        if tab == 2 {
            ui.horizontal(|ui| {
                if ui.button("Add models...").on_hover_text("a .glb file: Blender's File > Export > glTF 2.0. A car is about 2 m wide there").clicked() {
                    self.ask_then(|| hwvx_browser::data_dir::choose_files_for("Models for scenery (.glb)"), |b, r| match r {
                        Ok(v) => b.bring_pieces(&v),
                        Err(e) => b.toast(e, true),
                    });
                }
                if let Some(d) = dir.as_ref().filter(|d| d.is_dir())
                    && ui.button("Open the folder").clicked()
                {
                    self.show_file(d);
                }
                ui.label(egui::RichText::new("or drop them on this window").small().weak());
            });
        } else {
            ui.label("These come with the editor. Pick one, then put it where the camera looks.");
        }
        ui.separator();
        let st = &mut self.level.edit.pieces;
        let side = 92.0;
        egui::ScrollArea::vertical().id_salt(("pieces", tab)).max_height(360.0).auto_shrink([false, false]).show(ui, |ui| {
            if st.lists[tab - 1].is_empty() {
                ui.add_space(20.0);
                ui.vertical_centered(|ui| ui.label(if tab == 2 { "No models of yours yet." } else { "They aren't beside the game: unzip the whole download again." }));
            }
            ui.horizontal_wrapped(|ui| {
                ui.spacing_mut().item_spacing = egui::vec2(6.0, 6.0);
                for (i, m) in st.lists[tab - 1].iter().enumerate() {
                    let on = st.sel == Some((tab, i));
                    let (rect, r) = ui.allocate_exact_size(egui::vec2(side, side + 16.0), egui::Sense::click());
                    let p = ui.painter();
                    let tile = egui::Rect::from_min_size(rect.min, egui::vec2(side, side));
                    p.rect_filled(tile, 5.0, egui::Color32::from_rgb(38, 41, 51));
                    if let Some(t) = &m.picture {
                        let k = (side - 6.0) / t.size_vec2().max_elem();
                        p.image(t.id(), egui::Rect::from_center_size(tile.center(), t.size_vec2() * k), egui::Rect::from_min_max(egui::pos2(0.0, 0.0), egui::pos2(1.0, 1.0)), egui::Color32::WHITE);
                    } else {
                        p.text(tile.center(), egui::Align2::CENTER_CENTER, if m.error { "can't be read" } else { "..." }, egui::FontId::proportional(12.0), ui.visuals().weak_text_color());
                    }
                    let g = ui.painter().layout(m.name.clone(), egui::FontId::proportional(11.0), ui.visuals().text_color(), side * 3.0);
                    ui.painter().with_clip_rect(rect).galley(egui::pos2(rect.center().x - (g.size().x / 2.0).min(side / 2.0), tile.bottom() + 1.0), g, ui.visuals().text_color());
                    let line = if on { ui.visuals().selection.bg_fill } else if r.hovered() { ui.visuals().weak_text_color() } else { egui::Color32::TRANSPARENT };
                    ui.painter().rect_stroke(tile, 5.0, egui::Stroke::new(2.0, line), egui::StrokeKind::Inside);
                    let r = r.on_hover_text(format!("{}\n{}\n{}", m.name, called(&m.is).0, metres(m.size)));
                    if (r.clicked() || r.double_clicked()) && !m.error {
                        if !on {
                            st.is = m.is.clone();
                            st.gives = m.gives.clone();
                            st.scale = 1.0;
                        }
                        st.sel = Some((tab, i));
                        add |= r.double_clicked();
                    }
                }
            });
        });
        ui.separator();
        let chosen = st.sel.filter(|s| s.0 == tab).and_then(|(t, i)| st.lists[t - 1].get(i));
        if chosen.is_some() {
            ui.horizontal(|ui| {
                what_it_is(ui, &mut st.is);
                if taken(&st.is) {
                    ui.label("gives");
                    what_it_gives(ui, &mut st.gives);
                }
                ui.label("Size");
                let mut pc = st.scale * 100.0;
                if ui.add(egui::DragValue::new(&mut pc).speed(1.0).range(5.0..=1000.0).suffix(" %")).changed() {
                    st.scale = pc / 100.0;
                }
            });
        }
        ui.horizontal(|ui| {
            add |= ui.add_enabled(shown && chosen.is_some(), egui::Button::new("Put it here")).on_hover_text("on the ground under the camera (or double-click its picture)").clicked();
            if let Some(m) = chosen {
                ui.label(egui::RichText::new(format!("{}  ·  {}", called(&st.is).1, metres(m.size.map(|s| s * st.scale)))).small().weak());
            }
            if !shown {
                ui.label(egui::RichText::new("Open the level's world in the 3D view first.").small());
            }
        });
        add && shown && chosen.is_some()
    }

    /// Models chosen or dropped, into the player's own folder.
    pub(crate) fn bring_pieces(&mut self, files: &[PathBuf]) {
        let Some(dir) = self.own_pieces() else { return };
        let mut n = 0;
        for f in files {
            let good = f.extension().is_some_and(|e| e.eq_ignore_ascii_case("glb")) && std::fs::read(f).ok().is_some_and(|d| carpic::bounds(&d).is_some());
            if !good {
                self.toast(format!("{}: not a .glb model with a shape in it", f.file_name().unwrap_or_default().to_string_lossy()), true);
                continue;
            }
            let to = dir.join(f.file_name().unwrap_or_default());
            if hwvx_browser::resources::canonical(f) != hwvx_browser::resources::canonical(&to)
                && let Err(e) = std::fs::create_dir_all(&dir).and_then(|()| std::fs::copy(f, &to).map(|_| ()))
            {
                self.toast(format!("{}: {e}", to.display()), true);
                continue;
            }
            n += 1;
        }
        if n > 0 {
            self.level.edit.scenery.open = true;
            self.level.edit.pieces.tab = 2;
            self.toast(format!("{} in your scenery: pick {} and put {} in the level.", hwvx_browser::install::plural(n, "model"), if n == 1 { "it" } else { "one" }, if n == 1 { "it" } else { "it" }), false);
        }
    }

    /// The model chosen, on the ground at g, its front to the camera.
    pub(crate) fn piece_add(&mut self, g: [f32; 3]) {
        let st = &self.level.edit.pieces;
        let Some((from, is, gives, scale)) = st.sel.and_then(|(t, i)| st.lists[t - 1].get(i)).map(|m| (m.path.clone(), st.is.clone(), st.gives.clone(), st.scale)) else { return };
        let yaw = self.camera["yaw"].as_f64().unwrap_or(0.0).to_radians();
        let Some(p) = self.level.edit.proj.as_mut() else { return };
        let before = p.snapshot();
        let model = match copy_model(&from, &p.dir) {
            Ok(m) => m,
            Err(e) => return self.toast(e, true),
        };
        let mut v = json!({"model": model, "pos": [0, 0, 0], "rotY": (yaw.sin().atan2(yaw.cos()) * 10000.0).round() / 10000.0, "is": is});
        if taken(&is) {
            v["gives"] = json!(gives);
        }
        if (scale - 1.0).abs() > 0.001 {
            v["scale"] = json!((scale as f64 * 1000.0).round() / 1000.0);
        }
        let rest = self.piece_box(&v).map_or(0.0, |(lo, _)| -lo[1]);
        v["pos"] = json!([round(g[0]), round(g[1] + rest), round(g[2])]);
        let Some(p) = self.level.edit.proj.as_mut() else { return };
        let stem: String = Path::new(&model).file_stem().unwrap_or_default().to_string_lossy().to_lowercase().chars().map(|c| if c.is_ascii_alphanumeric() { c } else { '_' }).take(24).collect();
        let name = p.free_name("pieces", if stem.starts_with(|c: char| c.is_ascii_alphabetic()) { &stem } else { "piece" });
        set_own(p, "pieces", &name, v);
        self.edited(before);
        self.edit_select(Sel::Own("pieces".into(), name));
    }

    /// A piece's box about its own place, in the world's units, in the model's own axes.
    pub(crate) fn piece_box(&self, v: &Value) -> Option<([f32; 3], [f32; 3])> {
        let p = self.level.edit.proj.as_ref()?.dir.join(v["model"].as_str()?);
        let (_, b) = self.level.edit.pieces.boxes.get(&p)?;
        let (lo, hi) = (*b)?;
        let k = v["scale"].as_f64().unwrap_or(1.0) as f32 * METRE;
        Some((lo.map(|x| x * k), hi.map(|x| x * k)))
    }

    /// The boxes of the level's models, read when they are new (every frame: cheap when nothing is).
    pub(crate) fn piece_boxes(&mut self) {
        let Some(p) = self.level.edit.proj.as_ref() else { return };
        let mut want: Vec<PathBuf> = p.own("pieces").iter().filter_map(|(_, v)| v["model"].as_str().map(|m| p.dir.join(m))).collect();
        want.dedup();
        for f in want {
            let when = std::fs::metadata(&f).ok().and_then(|m| m.modified().ok());
            if self.level.edit.pieces.boxes.get(&f).is_none_or(|b| b.0 != when) {
                let b = std::fs::read(&f).ok().and_then(|d| carpic::bounds(&d));
                self.level.edit.pieces.boxes.insert(f, (when, b));
            }
        }
    }

    pub(crate) fn piece_words(&self, v: &Value) -> String {
        let name = Path::new(v["model"].as_str().unwrap_or("")).file_stem().unwrap_or_default().to_string_lossy().into_owned();
        let is = v["is"].as_str().unwrap_or("solid");
        let gives = if taken(is) { format!(": {}", GIVES.iter().find(|g| v["gives"].as_str().unwrap_or("nitro") == g.0).map_or("?", |g| g.1).to_lowercase()) } else { String::new() };
        format!("  ·  {name}, {}{gives}", called(is).0.to_lowercase())
    }

    pub(crate) fn inspect_piece(&mut self, ui: &mut egui::Ui, name: &str) {
        let errs = self.errors_for("level.jsonc", &format!("pieces/{name}"));
        Self::show_errors(ui, &errs);
        let Some(mut v) = self.level.edit.proj.as_ref().map(|p| p.level["pieces"][name].clone()) else { return };
        let was = v.clone();
        let (mut copy, mut stack) = (false, false);
        ui.label(egui::RichText::new(v["model"].as_str().unwrap_or("").rsplit('/').next().unwrap_or("")).strong());
        ui.horizontal(|ui| {
            if ui.button("To the ground").clicked() {
                self.snap_down();
            }
            copy = ui.button("Copy beside it").on_hover_text("another one, a width to its side").clicked();
            stack = ui.button("Copy on top").on_hover_text("another one, standing on it").clicked();
        });
        ui.add(egui::Label::new(egui::RichText::new("drag an axis of the gizmo, or Ctrl/Cmd + drag over the ground, to move it; Ctrl/Cmd + wheel turns it").small().weak()).wrap());
        egui::Grid::new(("own_piece", name)).num_columns(2).show(ui, |ui| {
            ui.label("it is");
            let mut is = v["is"].as_str().unwrap_or("solid").to_string();
            if what_it_is(ui, &mut is) {
                v["is"] = json!(is);
            }
            ui.end_row();
            ui.label("");
            ui.add(egui::Label::new(egui::RichText::new(called(&is).1).small().weak()).wrap());
            ui.end_row();
            let mut c = vec3(&v["pos"]).unwrap_or([0.0; 3]);
            ui.label("pos");
            ui.horizontal(|ui| {
                for (i, a) in ["x", "y", "z"].iter().enumerate() {
                    ui.label(*a);
                    if ui.add(egui::DragValue::new(&mut c[i]).speed(0.5)).changed() {
                        v["pos"] = json!([round(c[0]), round(c[1]), round(c[2])]);
                    }
                }
            });
            ui.end_row();
            ui.label("facing");
            let mut deg = v["rotY"].as_f64().unwrap_or(0.0).to_degrees().clamp(-180.0, 180.0);
            if ui.add(egui::DragValue::new(&mut deg).speed(1.0).range(-180.0..=180.0).suffix("°")).changed() {
                v["rotY"] = json!((deg.to_radians() * 10000.0).round() / 10000.0);
            }
            ui.end_row();
            ui.label("tilt");
            ui.horizontal(|ui| {
                for (k, l) in [("tiltX", "forward"), ("tiltZ", "sideways")] {
                    let mut d = v[k].as_f64().unwrap_or(0.0);
                    ui.label(l);
                    if ui.add(egui::DragValue::new(&mut d).speed(0.5).range(-180.0..=180.0).suffix("°")).on_hover_text("for a slope, or to lay it on its side").changed() {
                        v[k] = json!((d * 10.0).round() / 10.0);
                    }
                }
            });
            ui.end_row();
            ui.label("size");
            let mut pc = v["scale"].as_f64().unwrap_or(1.0) * 100.0;
            if ui.add(egui::DragValue::new(&mut pc).speed(1.0).range(5.0..=1000.0).suffix(" %")).changed() {
                v["scale"] = json!((pc * 10.0).round() / 1000.0);
            }
            ui.end_row();
            if taken(&is) {
                ui.label("gives");
                let mut gives = v["gives"].as_str().unwrap_or("nitro").to_string();
                if what_it_gives(ui, &mut gives) {
                    v["gives"] = json!(gives);
                    v.as_object_mut().map(|o| o.remove("much"));
                }
                ui.end_row();
                if gives == "gadget" {
                    ui.label("which");
                    let mut g = v["gadget"].as_str().unwrap_or(ANY).to_string();
                    if self.gadget_picker(ui, &mut g) {
                        v["gadget"] = json!(g);
                    }
                    ui.end_row();
                } else {
                    let gears = gives == "gears";
                    ui.label(if gears { "how many" } else { "how much" });
                    ui.horizontal(|ui| {
                        let mut n = v["much"].as_f64().unwrap_or(if gears { 1.0 } else { 100.0 });
                        let most = if gears { 50.0 } else if matches!(gives.as_str(), "nitro" | "repair") { 100.0 } else { 300.0 };
                        if ui.add(egui::DragValue::new(&mut n).speed(if gears { 0.1 } else { 1.0 }).range(1.0..=most).max_decimals(0).suffix(if gears { "" } else { " %" })).changed() {
                            v["much"] = json!(n.round());
                        }
                        ui.label(egui::RichText::new(GIVES.iter().find(|g| g.0 == gives).map_or("", |g| g.2)).small().weak());
                    });
                    ui.end_row();
                }
            }
            if matches!(is.as_str(), "breaks" | "loose" | "pickup") {
                let pickup = is == "pickup";
                ui.label("comes back");
                ui.horizontal(|ui| {
                    let mut on = v["back"].as_bool().unwrap_or(pickup);
                    if ui.checkbox(&mut on, "").on_hover_text(if pickup { "after a while; without this it is there once" } else { "about 15 seconds after it is gone" }).changed() {
                        v["back"] = json!(on);
                    }
                    if pickup && on {
                        let mut t = v["after"].as_f64().unwrap_or(10.0);
                        ui.label("after");
                        if ui.add(egui::DragValue::new(&mut t).speed(0.5).range(0.5..=600.0).max_decimals(1).suffix(" s")).changed() {
                            v["after"] = json!((t * 10.0).round() / 10.0);
                        }
                    }
                });
                ui.end_row();
            }
        });
        if v != was {
            let before = self.level.edit.before();
            let Some(p) = self.level.edit.proj.as_mut() else { return };
            p.level["pieces"][name] = v;
            self.edited(before);
        } else if copy || stack {
            self.piece_copy(name, stack);
        }
    }

    fn piece_copy(&mut self, name: &str, on_top: bool) {
        let Some(mut v) = self.level.edit.proj.as_ref().map(|p| p.level["pieces"][name].clone()).filter(Value::is_object) else { return };
        let (Some(c), Some((lo, hi))) = (vec3(&v["pos"]), self.piece_box(&v)) else { return };
        let at = if on_top { crate::level_edit::prop_point(&v, c, [0.0, hi[1] - lo[1], 0.0]) } else { crate::level_edit::prop_point(&json!({"rotY": v["rotY"]}), c, [(hi[0] - lo[0]) * 1.02, 0.0, 0.0]) };
        v["pos"] = json!([round(at[0]), round(at[1]), round(at[2])]);
        let Some(p) = self.level.edit.proj.as_mut() else { return };
        let before = p.snapshot();
        let stem = name.trim_end_matches(|c: char| c.is_ascii_digit()).to_string();
        let new = p.free_name("pieces", if stem.is_empty() { "piece" } else { &stem });
        set_own(p, "pieces", &new, v);
        self.edited(before);
        self.edit_select(Sel::Own("pieces".into(), new));
    }

    /// The ground under a place, for what stands there: that itself, if it is a piece of the level's own, left out.
    pub(crate) fn piece_down(&mut self, c: [f32; 3]) -> bool {
        self.move_ray(json!({"from": [c[0], c[1] + 30.0, c[2]], "to": [c[0], c[1] - 3000.0, c[2]]}))
    }

    /// A ray for where the selection goes, past itself.
    pub(crate) fn move_ray(&mut self, mut ray: Value) -> bool {
        if let (Some(Sel::Own(k, _)), Some((c, _))) = (&self.level.edit.sel, self.sel_place())
            && k == "pieces"
        {
            ray["but"] = json!(c);
        }
        self.request("raycast", ray, Pending::EditMove)
    }

    /// A gadget to choose, by the name the game finds it by: one of its own, or of those made for the port. True: another.
    fn gadget_picker(&mut self, ui: &mut egui::Ui, g: &mut String) -> bool {
        let was = g.clone();
        let made = self.made_gadgets();
        let named = |g: &str| made.iter().find(|m| m.0 == g).map_or_else(|| title(g), |m| m.1.clone());
        egui::ComboBox::from_id_salt("piece_gadget").selected_text(if g == ANY { "Any weapon".to_string() } else { named(g) }).height(420.0).show_ui(ui, |ui| {
            ui.selectable_value(g, ANY.to_string(), "Any weapon");
            for (k, name) in &made {
                ui.selectable_value(g, k.clone(), name);
            }
            ui.separator();
            for k in OWN_NAMES {
                ui.selectable_value(g, k.to_string(), title(k));
            }
        });
        *g != was
    }

    pub(crate) fn add_piece_here(&mut self) {
        self.add_placed(AddKind::Piece);
    }
}

const ANY: &str = "any weapon";
/// The game's own gadgets a pickup can give, by the names the game knows them by here (src/game/Port_OwnLevels.c).
const OWN_NAMES: [&str; 11] = ["ripper wheels", "oil drum", "laser cannon", "sonic boom", "atom blaster", "freon bomb", "energy shield", "jet boosters", "super zapper", "magnet mine", "doom disks"];

/// Cars get something from it?
fn taken(is: &str) -> bool {
    matches!(is, "pickup" | "pad")
}

fn what_it_gives(ui: &mut egui::Ui, gives: &mut String) -> bool {
    let was = gives.clone();
    egui::ComboBox::from_id_salt("piece_gives").selected_text(GIVES.iter().find(|g| g.0 == gives).map_or("?", |g| g.1)).show_ui(ui, |ui| {
        for (k, name, _) in GIVES {
            ui.selectable_value(gives, k.to_string(), name);
        }
    });
    *gives != was
}

fn title(s: &str) -> String {
    s.split(' ').map(|w| w.chars().enumerate().map(|(i, c)| if i == 0 { c.to_ascii_uppercase() } else { c }).collect::<String>()).collect::<Vec<_>>().join(" ")
}

/// What a piece is, to choose. True: it changed.
fn what_it_is(ui: &mut egui::Ui, is: &mut String) -> bool {
    let was = is.clone();
    egui::ComboBox::from_id_salt("piece_is").selected_text(called(is).0).show_ui(ui, |ui| {
        for (k, name, more) in PIECES {
            ui.selectable_value(is, k.to_string(), name).on_hover_text(more);
        }
    });
    *is != was
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn a_model_into_the_level() {
        let d = std::env::temp_dir().join(format!("hwvx-piece-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&d);
        std::fs::create_dir_all(d.join("a")).unwrap();
        std::fs::create_dir_all(d.join("b")).unwrap();
        std::fs::write(d.join("a/Big: Ramp.glb"), b"1").or_else(|_| std::fs::write(d.join("a/Big_ Ramp.glb"), b"1")).unwrap();
        let first = models_in(&d.join("a")).remove(0);
        let level = d.join("level");
        assert_eq!(copy_model(&first, &level).unwrap(), "models/Big_ Ramp.glb");
        assert_eq!(copy_model(&first, &level).unwrap(), "models/Big_ Ramp.glb"); // (the same again: there already)
        std::fs::write(d.join("b/Big_ Ramp.glb"), b"2").unwrap();
        assert_eq!(copy_model(&d.join("b/Big_ Ramp.glb"), &level).unwrap(), "models/Big_ Ramp 2.glb");
        assert!(xdlrs::level_play::model_path("models/Big_ Ramp 2.glb"));
        assert_ne!(stamp(&d.join("a")), stamp(&d.join("b")));
        let _ = std::fs::remove_dir_all(d);
    }
}
