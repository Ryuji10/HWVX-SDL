//! Gadgets of the player's own, changed: what one fires, how hard, how it sits on the roof (gadget.rs, Port_Gadgets.h);
//! and looks for the nitro, made by picking colours (Port_Nitro.h). Both are windows over My game.

use crate::Browser;
use crate::shell::{self, main_button, weak_small};
use eframe::egui::{self, Color32, RichText};
use hwvx_browser::art::Image;
use hwvx_browser::gadget;
use hwvx_browser::install;
use hwvx_browser::testdrive::{Prepared, TestDrive};
use serde_json::{Value, json};
use std::path::{Path, PathBuf};
use std::sync::mpsc::{Receiver, channel};
use std::time::Instant;

const W: usize = 340;
const H: usize = 230;

#[derive(Default)]
pub(crate) struct GadgetUi {
    edit: Option<Edit>,
    nitro: Option<Look>,
    /// the player's gadgets, and when they were read
    made: Vec<(String, String)>,
    read: Option<Instant>,
}

struct Edit {
    file: PathBuf,
    doc: Value,
    saved: Value,
    glb: Vec<u8>,
    objects: Vec<String>,
    own_clip: bool,
    picture: Option<egui::TextureHandle>,
    /// what the picture shows, and one being drawn
    shown: Value,
    drawing: Option<Receiver<Option<Image>>>,
    said: Option<String>,
}

/// A nitro look being made or changed.
struct Look {
    file: Option<PathBuf>,
    name: String,
    /// flame, trail: there, its three colours, going through all colours in so many seconds (0: not)
    part: [Part; 2],
    size: f32,
    said: Option<String>,
}

#[derive(Clone)]
struct Part {
    on: bool,
    colors: [[u8; 3]; 3],
    cycle: f32,
    picture: String,
    recolor: bool,
    /// the rest of the file's, as it was
    rest: Value,
}

pub(crate) fn kind_picker(ui: &mut egui::Ui, kind: &mut String) -> bool {
    let was = kind.clone();
    egui::ComboBox::from_id_salt("gadget_kind").width(150.0).selected_text(gadget::kind(kind).map_or("pick one", |k| &k.label)).show_ui(ui, |ui| {
        for k in gadget::kinds() {
            ui.selectable_value(kind, k.key.clone(), &k.label).on_hover_text(&k.about);
        }
    });
    *kind != was
}

fn n(v: &Value, o: f64) -> f64 {
    v.as_f64().unwrap_or(o)
}

/// A number of the gadget's as a slider: its place, what it is when it isn't there, how far it goes, decimals.
fn slide(ui: &mut egui::Ui, d: &mut Value, at: &str, words: (&str, &str, &str), otherwise: f64, range: (f64, f64), to: usize, log: bool) {
    let mut x = n(d.pointer(at).unwrap_or(&Value::Null), otherwise);
    ui.label(words.0).on_hover_text(words.2);
    if ui.add(egui::Slider::new(&mut x, range.0..=range.1).logarithmic(log).max_decimals(to).clamping(egui::SliderClamping::Edits).suffix(words.1)).on_hover_text(words.2).changed() {
        put(d, at, json!(if to == 0 { json!(x.round() as i64) } else { json!((x * 1000.0).round() / 1000.0) }));
    }
    ui.end_row();
}

/// `v` at a path like /fire/speed, its object made if it isn't there.
fn put(d: &mut Value, at: &str, v: Value) {
    let (up, k) = at.rsplit_once('/').unwrap_or(("", at));
    if !up.is_empty() && d.pointer(up).is_none_or(|x| !x.is_object() && !x.is_array()) {
        put(d, up, json!({}));
    }
    let Some(o) = (if up.is_empty() { Some(d) } else { d.pointer_mut(up) }) else { return };
    if let Ok(i) = k.parse::<usize>()
        && let Some(x) = o.get_mut(i)
    {
        *x = v;
    } else if let Some(m) = o.as_object_mut() {
        m.insert(k.into(), v);
    }
}

fn take(d: &mut Value, at: &str) {
    let (up, k) = at.rsplit_once('/').unwrap_or(("", at));
    if let Some(m) = (if up.is_empty() { Some(d) } else { d.pointer_mut(up) }).and_then(Value::as_object_mut) {
        m.remove(k);
    }
}

impl Browser {
    /// The player's gadgets and those that come with the game: the name the game finds each by, what it is called.
    pub(crate) fn made_gadgets(&mut self) -> Vec<(String, String)> {
        if self.gadgets.read.is_none_or(|t| t.elapsed().as_secs() >= 3) {
            self.gadgets.read = Some(Instant::now());
            let mut l: Vec<(String, String)> = self.shell.own_dir.iter().flat_map(|d| gadget::list(&d.join(gadget::GADGETS))).map(|x| (x.0, x.1)).collect();
            l.extend(gadget::SHIPPED.iter().filter(|s| !l.iter().any(|x| x.0 == s.0)).map(|s| (s.0.to_string(), s.1.to_string())).collect::<Vec<_>>());
            self.gadgets.made = l;
        }
        self.gadgets.made.clone()
    }

    /// The window to change a gadget's file in.
    pub(crate) fn gadget_open(&mut self, file: &Path) {
        let doc = match std::fs::read_to_string(file).map_err(|e| e.to_string()).and_then(|t| xdlrs::jsonc::loads(&t).map_err(|e| e.to_string())) {
            Ok(d) => d,
            Err(e) => return self.toast(format!("{}: {e}", file.display()), true),
        };
        let model = file.with_file_name(doc["model"].as_str().unwrap_or(""));
        let Ok(glb) = std::fs::read(&model) else { return self.toast(format!("{} isn't there", model.display()), true) };
        self.gadgets.edit = Some(Edit {
            file: file.to_path_buf(),
            saved: doc.clone(),
            objects: gadget::objects(&glb),
            own_clip: gadget::own_clip(&glb),
            doc,
            glb,
            picture: None,
            shown: Value::Null,
            drawing: None,
            said: None,
        });
    }

    pub(crate) fn gadget_windows(&mut self, ctx: &egui::Context) {
        self.gadget_window(ctx);
        self.nitro_window(ctx);
    }

    fn gadget_window(&mut self, ctx: &egui::Context) {
        let Some(mut e) = self.gadgets.edit.take() else { return };
        // its picture, drawn beside whenever what it shows is another
        if let Some(rx) = e.drawing.take() {
            match rx.try_recv() {
                Ok(Some(i)) => e.picture = Some(ctx.load_texture("gadget", egui::ColorImage::from_rgba_unmultiplied([i.w, i.h], &i.rgba), egui::TextureOptions::LINEAR)),
                Ok(None) | Err(std::sync::mpsc::TryRecvError::Disconnected) => {}
                Err(_) => e.drawing = Some(rx),
            }
        }
        let now = json!([e.doc["scale"], e.doc["turn"], e.doc["place"]]);
        if e.drawing.is_none() && e.shown != now {
            e.shown = now;
            let (tx, rx) = channel();
            let (glb, doc, c) = (e.glb.clone(), e.doc.clone(), ctx.clone());
            std::thread::spawn(move || {
                let _ = tx.send(gadget::on_a_roof(&glb, &doc, W * 2, H * 2).map(|i| install::thumbnail(&i, W * 2)));
                c.request_repaint();
            });
            e.drawing = Some(rx);
        }
        let (mut open, mut save, mut try_it, mut close) = (true, false, false, false);
        let changed = e.doc != e.saved;
        egui::Window::new("Gadget").open(&mut open).collapsible(false).resizable(true).default_width(820.0).default_pos([200.0, 60.0]).show(ctx, |ui| {
            ui.columns(2, |c| {
                let ui = &mut c[0];
                let (rect, _) = ui.allocate_exact_size(egui::vec2(ui.available_width(), H as f32), egui::Sense::hover());
                ui.painter().rect_filled(rect, 6.0, Color32::from_rgb(38, 41, 51));
                if let Some(t) = &e.picture {
                    let s = t.size_vec2() * (rect.width() / t.size_vec2().x).min(rect.height() / t.size_vec2().y);
                    ui.painter().image(t.id(), egui::Rect::from_center_size(rect.center(), s), egui::Rect::from_min_max(egui::pos2(0.0, 0.0), egui::pos2(1.0, 1.0)), Color32::WHITE);
                } else {
                    ui.painter().text(rect.center(), egui::Align2::CENTER_CENTER, "...", egui::FontId::proportional(14.0), Color32::GRAY);
                }
                ui.add_space(4.0);
                egui::Grid::new("gadget_seat").num_columns(2).show(ui, |ui| {
                    ui.label("Name");
                    let mut name = e.doc["name"].as_str().unwrap_or("").to_string();
                    if ui.add(egui::TextEdit::singleline(&mut name).desired_width(200.0).char_limit(39)).changed() {
                        e.doc["name"] = json!(name);
                    }
                    ui.end_row();
                    let scale = n(&e.doc["scale"], 1.0);
                    let mut pc = scale / gadget::METRE * 100.0;
                    ui.label("Size");
                    if ui.add(egui::Slider::new(&mut pc, 1.0..=1000.0).logarithmic(true).max_decimals(0).suffix(" %")).on_hover_text("100 %: as large as it is in Blender, where a car is 2 m wide").changed() {
                        // (its foot stays on the roof, its middle where it was)
                        let k = pc / 100.0 * gadget::METRE / scale;
                        e.doc["scale"] = json!((scale * k * 1000.0).round() / 1000.0);
                        for i in 0..3 {
                            let p = n(&e.doc["place"][i], 0.0);
                            put(&mut e.doc, &format!("/place/{i}"), json!((p * k * 100.0).round() / 100.0));
                        }
                    }
                    ui.end_row();
                    ui.label("Points");
                    ui.horizontal(|ui| {
                        let mut t = n(&e.doc["turn"], 0.0);
                        let was = t;
                        for (d, l) in [(0.0, "Ahead"), (90.0, "Left"), (180.0, "Back"), (-90.0, "Right")] {
                            ui.selectable_value(&mut t, d, l);
                        }
                        if t != was {
                            e.doc["turn"] = json!(t);
                            // its middle back over the middle
                            if let Some((_, p)) = gadget::seat(&e.glb) {
                                let k = n(&e.doc["scale"], 1.0) / gadget::seat(&e.glb).map_or(1.0, |s| s.0);
                                let (s, c) = t.to_radians().sin_cos();
                                let y = n(&e.doc["place"][1], p[1]);
                                e.doc["place"] = json!([((p[0] * c + p[2] * s) * k * 100.0).round() / 100.0, y, ((p[2] * c - p[0] * s) * k * 100.0).round() / 100.0]);
                            }
                        }
                    });
                    ui.end_row();
                    for (i, l, r) in [(1, "Up", -4.0..=8.0), (2, "Forward", -12.0..=12.0)] {
                        ui.label(l);
                        let mut x = n(&e.doc["place"][i], 0.0);
                        if ui.add(egui::Slider::new(&mut x, r).max_decimals(1).clamping(egui::SliderClamping::Edits)).changed() {
                            put(&mut e.doc, &format!("/place/{i}"), json!((x * 100.0).round() / 100.0));
                        }
                        ui.end_row();
                    }
                });
                ui.add_space(2.0);
                let has = |w: &str| e.objects.iter().any(|o| o.to_lowercase().starts_with(w));
                let mut tips = vec![];
                if !has("muzzle") {
                    tips.push("An empty object named Muzzle says where shots come out; now it is the middle of the front.");
                }
                if !e.own_clip && !has("spin") && !has("slide") {
                    tips.push("Objects named Spin... turn while it fires, and those named Slide... jump back.");
                }
                for t in tips {
                    ui.add(egui::Label::new(RichText::new(t).small().weak()).wrap());
                }

                let ui = &mut c[1];
                ui.horizontal(|ui| {
                    ui.label("It is a");
                    let mut k = e.doc["kind"].as_str().unwrap_or("").to_string();
                    if kind_picker(ui, &mut k) {
                        gadget::become_kind(&mut e.doc, &k);
                    }
                    weak_small(ui, gadget::kind(&k).map_or(String::new(), |k| k.about.clone()));
                });
                ui.separator();
                egui::ScrollArea::vertical().max_height((ctx.content_rect().height() - 260.0).clamp(240.0, 520.0)).auto_shrink([false, true]).show(ui, |ui| {
                    egui::Grid::new("gadget_does").num_columns(2).show(ui, |ui| self::numbers(ui, &mut e));
                });
            });
            if let Some(s) = &e.said {
                ui.colored_label(shell::BAD, s);
            }
            ui.separator();
            ui.horizontal(|ui| {
                save = ui.add_enabled(changed, main_button("Save")).clicked();
                try_it = ui.button("Try it in a battle").on_hover_text("the game opens in an arena, with this on the roof").clicked();
                if changed && ui.button("Put it back").on_hover_text("as it was when last saved").clicked() {
                    e.doc = e.saved.clone();
                }
                close = ui.button("Close").clicked();
                if changed {
                    weak_small(ui, "not saved yet".into());
                }
            });
        });
        if save {
            match gadget::save(&e.file, &e.doc) {
                Ok(()) => {
                    e.saved = e.doc.clone();
                    e.said = None;
                    self.gadgets.read = None;
                    self.mine.refresh();
                    self.version_note();
                    self.toast(format!("{} is saved. The game has it the next time it starts.", e.doc["name"].as_str().unwrap_or("It")), false);
                }
                Err(s) => e.said = Some(s),
            }
        }
        if try_it {
            e.said = self.gadget_try(&e.file, &e.doc, &e.glb).err();
        }
        // (closed by the cross with changes: they are saved, as an undo of My game's is of files)
        if (close || !open) && e.doc != e.saved {
            match gadget::save(&e.file, &e.doc) {
                Ok(()) => self.toast(format!("{} is saved.", e.doc["name"].as_str().unwrap_or("It")), false),
                Err(s) => self.toast(s, true),
            }
            self.gadgets.read = None;
            self.mine.refresh();
        }
        if !(close || !open) {
            self.gadgets.edit = Some(e);
        }
    }

    /// The game, straight into an arena with it: from a copy, saved or not.
    fn gadget_try(&mut self, file: &Path, doc: &Value, glb: &[u8]) -> Result<(), String> {
        let mut o = self.testdrive_options();
        let dir = o.scratch.join("gadget-try");
        let _ = std::fs::remove_dir_all(&dir);
        std::fs::create_dir_all(&dir).map_err(|e| e.to_string())?;
        // (what it names besides its model: its own sounds)
        for f in std::fs::read_dir(file.parent().unwrap_or(Path::new("."))).into_iter().flatten().flatten().map(|f| f.path()).filter(|f| f.extension().is_some_and(|e| e.eq_ignore_ascii_case("wav"))) {
            let _ = std::fs::copy(&f, dir.join(f.file_name().unwrap_or_default()));
        }
        std::fs::write(dir.join(doc["model"].as_str().unwrap_or("model.glb")), glb).map_err(|e| e.to_string())?;
        let copy = dir.join(file.file_name().unwrap_or_default());
        gadget::save(&copy, doc)?;
        o.gadgets = Some(1);
        o.env.retain(|x| x.0 != "HWVX_GADGETS_DIR");
        o.env.push(("HWVX_GADGETS_DIR".into(), dir.display().to_string()));
        if let Some(d) = self.level.drive.as_mut() {
            d.stop();
        }
        let key = copy.file_stem().unwrap_or_default().to_string_lossy().into_owned();
        let mods = o.scratch.join("no-mods");
        std::fs::create_dir_all(&mods).map_err(|e| e.to_string())?;
        let p = Prepared { start: format!("race:mode=battle,world=0,car={},item=uid://hwvx-gadget-{key}", o.car.unwrap_or(3)), mods, level: PathBuf::new(), cached: false, tool_ms: 0.0, ms: 0.0 };
        self.level.drive = Some(TestDrive::launch(&o, &p, Instant::now())?);
        Ok(())
    }

    // ---- nitro looks ------------------------------------------------------------------------------

    pub(crate) fn nitro_open(&mut self, file: Option<&Path>) {
        let doc = file.and_then(|f| std::fs::read_to_string(f).ok()).and_then(|t| xdlrs::jsonc::loads(&t).ok()).unwrap_or(json!({"flame": {"colors": ["#0a2cff", "#1fa8ff", "#ffffff"]}}));
        let part = |k: &str| {
            let v = &doc[k];
            let c = |i: usize| v["colors"][i].as_str().and_then(unhex).unwrap_or([[255, 40, 10], [255, 200, 40], [255, 255, 255]][i]);
            Part { on: v.is_object(), colors: [c(0), c(1), c(2)], cycle: n(&v["cycle"], 0.0) as f32, picture: v["picture"].as_str().unwrap_or("").into(), recolor: v["recolor"] == true, rest: v.clone() }
        };
        let mut t = part("trail");
        let f = part("flame");
        if !t.on {
            t.colors = f.colors;
        }
        self.gadgets.nitro = Some(Look { file: file.map(Path::to_path_buf), name: file.and_then(|f| f.file_stem()).map_or("My Look".into(), |s| s.to_string_lossy().into_owned()), size: n(&doc["flame"]["size"], 1.0) as f32, part: [f, t], said: None });
    }

    fn nitro_window(&mut self, ctx: &egui::Context) {
        let Some(mut l) = self.gadgets.nitro.take() else { return };
        let (mut open, mut save, mut close) = (true, false, false);
        let t = ctx.input(|i| i.time) as f32;
        egui::Window::new("Nitro look").open(&mut open).collapsible(false).resizable(false).default_width(520.0).default_pos([260.0, 90.0]).show(ctx, |ui| {
            let (rect, _) = ui.allocate_exact_size(egui::vec2(500.0, 150.0), egui::Sense::hover());
            preview(ui, rect, &l, t);
            ctx.request_repaint_after(std::time::Duration::from_millis(33));
            ui.add_space(4.0);
            ui.horizontal(|ui| {
                ui.label("Name");
                ui.add_enabled(l.file.is_none(), egui::TextEdit::singleline(&mut l.name).desired_width(200.0).char_limit(47));
            });
            for (k, title) in [(0, "Flames"), (1, "Trail")] {
                ui.separator();
                ui.horizontal(|ui| {
                    ui.checkbox(&mut l.part[k].on, RichText::new(title).strong()).on_hover_text(if k == 0 { "it is there to pick for the flames" } else { "it is there to pick for the trail; without this the trail has the flames' colors" });
                    let p = &mut l.part[k];
                    ui.add_enabled_ui(p.on && p.cycle <= 0.0, |ui| {
                        for (i, w) in ["outside", "ring", "middle"].iter().enumerate() {
                            ui.color_edit_button_srgb(&mut p.colors[i]);
                            weak_small(ui, w.to_string());
                        }
                    });
                });
                let p = &mut l.part[k];
                if !p.on {
                    continue;
                }
                ui.horizontal(|ui| {
                    ui.add_space(22.0);
                    let mut all = p.cycle > 0.0;
                    if ui.checkbox(&mut all, "through all the colors").changed() {
                        p.cycle = if all { 3.0 } else { 0.0 };
                    }
                    if all {
                        ui.add(egui::DragValue::new(&mut p.cycle).range(0.3..=60.0).speed(0.1).max_decimals(1).prefix("in ").suffix(" s"));
                    }
                });
                ui.horizontal(|ui| {
                    ui.add_space(22.0);
                    ui.label(if k == 0 { "Sparks look like" } else { "It is made of" });
                    let own = "the game's own";
                    let r = egui::ComboBox::from_id_salt(("nitro_picture", k)).width(170.0).selected_text(if p.picture.is_empty() { own } else { p.picture.trim_end_matches(".png") }).show_ui(ui, |ui| {
                        let mut to = None;
                        if ui.selectable_label(p.picture.is_empty(), own).clicked() {
                            to = Some(String::new());
                        }
                        for (f, trail) in PICTURES {
                            if (k == 1) == trail && ui.selectable_label(p.picture == f, f.trim_end_matches(".png")).clicked() {
                                to = Some(f.to_string());
                            }
                        }
                        to
                    });
                    if let Some(Some(f)) = r.inner {
                        p.recolor = !f.is_empty();
                        p.picture = f;
                    }
                    if k == 0 {
                        ui.label("size");
                        ui.add(egui::DragValue::new(&mut l.size).range(0.3..=5.0).speed(0.05).max_decimals(1));
                    }
                });
            }
            if let Some(s) = &l.said {
                ui.colored_label(shell::BAD, s);
            }
            ui.separator();
            ui.horizontal(|ui| {
                save = ui.add_enabled(l.part[0].on || l.part[1].on, main_button("Save")).clicked();
                close = ui.button("Cancel").clicked();
                weak_small(ui, "then pick it after the car, on the vehicle select".into());
            });
        });
        if save {
            match self.nitro_save(&l) {
                Ok(name) => {
                    self.toast(format!("{name} is in the game: pick it after the car, on the vehicle select."), false);
                    self.mine.refresh();
                    self.version_note();
                    close = true;
                }
                Err(e) => l.said = Some(e),
            }
        }
        if open && !close {
            self.gadgets.nitro = Some(l);
        }
    }

    fn nitro_save(&mut self, l: &Look) -> Result<String, String> {
        let dir = self.shell.own_dir.as_ref().ok_or("no folder to put it in")?.join(install::NITRO);
        let name = install::safe_name(&l.name, "My Look");
        let file = l.file.clone().unwrap_or_else(|| dir.join(format!("{name}.jsonc")));
        if l.file.is_none() && file.exists() {
            return Err(format!("there is a look named {name} already"));
        }
        std::fs::create_dir_all(&dir).map_err(|e| e.to_string())?;
        let mut d = json!({});
        for (k, p) in [("flame", &l.part[0]), ("trail", &l.part[1])] {
            if !p.on {
                continue;
            }
            let mut v = if p.rest.is_object() { p.rest.clone() } else { json!({}) };
            v["colors"] = json!(p.colors.map(|c| format!("#{:02x}{:02x}{:02x}", c[0], c[1], c[2])));
            let o = v.as_object_mut().unwrap();
            for f in ["cycle", "picture", "recolor", "size"] {
                o.remove(f);
            }
            if p.cycle > 0.0 {
                o.insert("cycle".into(), json!((p.cycle * 10.0).round() / 10.0));
            }
            if !p.picture.is_empty() {
                o.insert("picture".into(), json!(p.picture));
                if p.recolor {
                    o.insert("recolor".into(), json!(true));
                }
                if k == "flame" && p.picture == "Heart.png" {
                    o.insert("upright".into(), json!(true));
                }
                // the picture beside it: one of those that come with the game, unless there is one of that name
                if !dir.join(&p.picture).is_file()
                    && let Some(b) = self.shipped_extras("nitro").map(|d| d.join(&p.picture)).filter(|f| f.is_file())
                {
                    std::fs::copy(b, dir.join(&p.picture)).map_err(|e| e.to_string())?;
                }
            }
            if k == "flame" && (l.size - 1.0).abs() > 0.01 {
                o.insert("size".into(), json!((l.size as f64 * 10.0).round() / 10.0));
            }
            d[k] = v;
        }
        let text = xdlrs::jsonc_edit::new_text(&d, "A nitro look made with HWVX Editor.");
        std::fs::write(&file, text).map_err(|e| format!("{}: {e}", file.display()))?;
        Ok(file.file_stem().unwrap_or_default().to_string_lossy().into_owned())
    }

    /// A folder that comes with the game (extras/ beside it), or its source in a checkout.
    pub(crate) fn shipped_extras(&self, what: &str) -> Option<PathBuf> {
        let game = self.args.game.clone().unwrap_or_else(crate::default_game);
        let d = game.parent().unwrap_or(Path::new(".")).join("extras").join(what);
        if d.is_dir() { Some(d) } else { hwvx_browser::resources::root().map(|s| s.join("assets").join(what)).filter(|d| d.is_dir()) }
    }
}

/// The pictures that come with the game (assets/nitro), and whether each is a trail's.
const PICTURES: [(&str, bool); 17] = [
    ("Bolt.png", false),
    ("Bubble.png", false),
    ("Candy.png", false),
    ("Checker.png", false),
    ("Coin.png", false),
    ("Heart.png", false),
    ("Note.png", false),
    ("Pixel.png", false),
    ("Snowflake.png", false),
    ("Star.png", false),
    ("Bolt Trail.png", true),
    ("Bubble Trail.png", true),
    ("Candy Trail.png", true),
    ("Checker Trail.png", true),
    ("Heart Trail.png", true),
    ("Note Trail.png", true),
    ("Pixel Trail.png", true),
];

fn unhex(s: &str) -> Option<[u8; 3]> {
    let s = s.trim().trim_start_matches('#');
    let n = u32::from_str_radix(s, 16).ok().filter(|_| s.len() == 6)?;
    Some([(n >> 16) as u8, (n >> 8) as u8, n as u8])
}

/// The colours a part has now: its own, or on their way round the wheel.
fn now(p: &Part, t: f32) -> [Color32; 3] {
    if p.cycle > 0.0 {
        let h = (t / p.cycle).fract();
        return [(h, 1.0, 1.0), (h, 0.6, 1.0), (h, 0.08, 1.0)].map(|(h, s, v)| egui::ecolor::Hsva::new(h, s, v, 1.0).into());
    }
    p.colors.map(|c| Color32::from_rgb(c[0], c[1], c[2]))
}

/// A flame that flickers out of a pipe at the right, and the trail under it: about what the game makes of the colours.
fn preview(ui: &egui::Ui, r: egui::Rect, l: &Look, t: f32) {
    let p = ui.painter().with_clip_rect(r);
    p.rect_filled(r, 6.0, Color32::from_rgb(16, 17, 24));
    let flame = if l.part[0].on { now(&l.part[0], t) } else { [Color32::from_rgb(255, 40, 10), Color32::from_rgb(255, 200, 40), Color32::WHITE] };
    let trail = if l.part[1].on { now(&l.part[1], t) } else { flame };
    let glow = |c: Color32, a: f32| Color32::from_rgba_premultiplied((c.r() as f32 * a) as u8, (c.g() as f32 * a) as u8, (c.b() as f32 * a) as u8, 0);
    // the trail: a band, brighter in the middle, fading behind
    let (y, x1) = (r.bottom() - 26.0, r.right() - 40.0);
    for (wide, c, a) in [(13.0, trail[0], 0.55), (8.0, trail[1], 0.55), (3.0, trail[2], 0.6)] {
        for i in 0..40 {
            let u = i as f32 / 40.0;
            let x = r.left() + 10.0 + (x1 - r.left() - 10.0) * u;
            p.rect_filled(egui::Rect::from_min_max(egui::pos2(x, y - wide), egui::pos2(x + (x1 - r.left() - 10.0) / 40.0, y + wide)), 0.0, glow(c, a * u));
        }
    }
    // the flame: rounds, larger and fainter further out
    let mouth = egui::pos2(r.right() - 46.0, r.top() + 58.0);
    for (k, long, wide) in [(0, 210.0, 25.0), (1, 150.0, 17.0), (2, 85.0, 9.0)] {
        for i in 0..26 {
            let u = i as f32 / 26.0;
            let shake = ((t * 23.0 + i as f32 * 1.7 + k as f32).sin() + (t * 37.0 + i as f32 * 0.9).sin()) * 1.6 * u;
            let w = wide * (0.55 + 1.1 * u) * (1.0 - u).powf(0.6);
            p.circle_filled(mouth - egui::vec2(long * u * (0.93 + 0.07 * (t * 19.0).sin()), shake), w.max(0.5), glow(flame[k], 0.17 * (1.0 - u * 0.5)));
        }
    }
    p.rect_filled(egui::Rect::from_center_size(mouth + egui::vec2(18.0, 0.0), egui::vec2(38.0, 24.0)), 4.0, Color32::from_gray(90));
    p.rect_filled(egui::Rect::from_center_size(mouth + egui::vec2(1.0, 0.0), egui::vec2(6.0, 28.0)), 2.0, Color32::from_gray(140));
    for i in 0..9 {
        let u = (t * 0.9 + i as f32 * 0.137).fract();
        let a = i as f32 * 2.4;
        p.circle_filled(mouth - egui::vec2(60.0 + 260.0 * u, a.sin() * 46.0 * u), 3.0 * l.size.clamp(0.5, 3.0) * (1.0 - u * 0.6), glow(flame[1], 0.9 * (1.0 - u)));
    }
}

/// What it fires and how, one below the other.
fn numbers(ui: &mut egui::Ui, e: &mut Edit) {
    let d = &mut e.doc;
    slide(ui, d, "/shots", ("Shots", "", "how many it comes with"), 8.0, (1.0, 100.0), 0, false);
    slide(ui, d, "/max_shots", ("Most", "", "how many the car can hold, from more pickups"), 16.0, (1.0, 150.0), 0, false);
    if e.own_clip {
        ui.label("Next shot after");
        weak_small(ui, "as long as the model's clip \"fire\"".into());
        ui.end_row();
    } else {
        slide(ui, d, "/reload", ("Next shot after", " s", "from one shot to the next"), 1.0, (0.1, 10.0), 2, true);
        slide(ui, d, "/kick", ("Kicks", "", "how far a shot throws it back"), 1.0, (0.0, 5.0), 1, false);
    }
    // the shots
    ui.label("Fires");
    let mut model = d["fire"]["model"].as_str().unwrap_or("").to_string();
    let was = model.clone();
    egui::ComboBox::from_id_salt("gadget_fires").width(150.0).selected_text(gadget::SHOTS.iter().find(|s| s.0 == model).map_or(if model.is_empty() { "nothing to see" } else { model.as_str() }, |s| s.1)).show_ui(ui, |ui| {
        for (k, l) in gadget::SHOTS {
            ui.selectable_value(&mut model, k.to_string(), l);
        }
        if !e.objects.is_empty() {
            ui.separator();
            weak_small(ui, "an object of the model, on its own".into());
            for o in e.objects.iter().filter(|o| !o.to_lowercase().starts_with("muzzle")) {
                ui.selectable_value(&mut model, o.clone(), o);
            }
        }
    });
    if model != was {
        put(d, "/fire/model", json!(model));
    }
    ui.end_row();
    slide(ui, d, "/fire/size", ("  so large", "", ""), 1.0, (0.2, 6.0), 1, true);
    slide(ui, d, "/fire/count", ("At once", "", "how many leave it together"), 1.0, (1.0, 40.0), 0, false);
    let (mut b, mut gap) = gadget::burst(d);
    let old = (b, gap);
    ui.label("In a row").on_hover_text("each time the button is pressed");
    ui.horizontal(|ui| {
        ui.add(egui::DragValue::new(&mut b).range(1..=10).speed(0.05));
        if b > 1 {
            ui.add(egui::DragValue::new(&mut gap).range(0.03..=2.0).speed(0.01).max_decimals(2).suffix(" s apart"));
        }
    });
    ui.end_row();
    if (b, gap) != old {
        if b > 1 {
            put(d, "/fire/burst", json!([b, (gap * 1000.0).round() / 1000.0]));
        } else {
            take(d, "/fire/burst");
        }
        let f = d["sounds"].as_array().into_iter().flatten().find(|s| s["clip"] == "fire").and_then(|s| s["file"].as_str()).unwrap_or("fx/blaster.wav").to_string();
        d["sounds"] = gadget::sounds(&f, (b, gap));
    }
    ui.label("Spread").on_hover_text("how far to the sides they go, in degrees");
    ui.horizontal(|ui| {
        for (i, l) in [(1, "sideways"), (0, "up, down")] {
            let mut x = n(&d["fire"]["spread"][i], 0.0);
            if ui.add(egui::DragValue::new(&mut x).range(0.0..=45.0).speed(0.1).max_decimals(1).suffix("°")).changed() {
                let mut s = [n(&d["fire"]["spread"][0], 0.0), n(&d["fire"]["spread"][1], 0.0)];
                s[i] = (x * 10.0).round() / 10.0;
                put(d, "/fire/spread", json!(s));
            }
            weak_small(ui, l.into());
        }
    });
    ui.end_row();
    ui.label("Goes");
    let mut back = d["fire"]["back"] == true;
    ui.horizontal(|ui| {
        if ui.selectable_label(!back, "ahead").clicked() && back {
            back = false;
            take(d, "/fire/back");
        }
        if ui.selectable_label(back, "out of the back").clicked() && !back {
            put(d, "/fire/back", json!(true));
        }
    });
    ui.end_row();
    slide(ui, d, "/fire/speed", ("Speed", "", "a fast car goes about 250; a bullet here 1300"), 1200.0, (0.0, 3000.0), 0, false);
    // how long it lasts: by how far it gets, or by time
    let timed = d["fire"]["life"].as_f64().is_some_and(|l| l > 0.0);
    if timed {
        slide(ui, d, "/fire/life", ("Lasts", " s", "then it is gone, or goes off"), 4.0, (0.2, 60.0), 1, true);
    } else {
        slide(ui, d, "/fire/range", ("Reaches", "", "a car is about 18 long, a wide road about 100"), 300.0, (20.0, 3000.0), 0, true);
    }
    slide(ui, d, "/fire/drop", ("Falls", "", "0: straight on; a thrown thing about 230"), 0.0, (0.0, 600.0), 0, false);
    ui.label("Bounces");
    let mut on = d["fire"]["bounce"] == true;
    if ui.checkbox(&mut on, "").on_hover_text("off the ground and walls, till its time is up").changed() {
        if on {
            put(d, "/fire/bounce", json!(true));
            if !timed {
                put(d, "/fire/life", json!(3.0));
            }
        } else {
            take(d, "/fire/bounce");
        }
    }
    ui.end_row();
    slide(ui, d, "/fire/homing", ("Homes in", "", "how sharply it turns after a car ahead; 0: not at all"), 0.0, (0.0, 5.0), 1, false);
    slide(ui, d, "/fire/near", ("Goes off near a car", "", "this near; 0: only when it hits"), 0.0, (0.0, 60.0), 0, false);
    slide(ui, d, "/fire/damage", ("Damage", "", "of each; the game's homing missile: 50, and 50 more from the blast"), 50.0, (0.0, 500.0), 0, false);
    ui.label("Explodes");
    let mut on = d["fire"]["blast"].is_object();
    if ui.checkbox(&mut on, "").changed() {
        if on {
            put(d, "/fire/blast", json!({"size": 60, "damage": 50, "push": 500}));
            d["hit_sound"] = json!({"file": "fx/boom.wav", "volume": 0.95, "far": 1200});
        } else {
            take(d, "/fire/blast");
            d["hit_sound"] = json!({"file": "fx/pellet-hit.wav", "volume": 0.25, "far": 300});
        }
    }
    ui.end_row();
    if on {
        slide(ui, d, "/fire/blast/size", ("  so far around", "", ""), 60.0, (10.0, 300.0), 0, false);
        slide(ui, d, "/fire/blast/damage", ("  damage", "", "in its middle"), 50.0, (0.0, 500.0), 0, false);
        slide(ui, d, "/fire/blast/push", ("  throws cars", "", ""), 500.0, (0.0, 3000.0), 0, false);
    }
    ui.label("Color").on_hover_text("of the flash, the sparks and bolts of light");
    let g = &d["fire"]["glow"];
    let mut c = [0, 1, 2].map(|i| n(&g[i], [255.0, 190.0, 90.0][i]) as u8);
    if ui.color_edit_button_srgb(&mut c).changed() {
        put(d, "/fire/glow", json!(c));
    }
    ui.end_row();
    slide(ui, d, "/fire/flash", ("Flash", "", ""), 1.0, (0.0, 5.0), 1, false);
    slide(ui, d, "/fire/smoke", ("Smoke", "", ""), 1.0, (0.0, 5.0), 1, false);
    slide(ui, d, "/fire/trail", ("Trail of smoke", "", "behind what it fires"), 0.0, (0.0, 4.0), 1, false);
    ui.label("Sound");
    let now = d["sounds"].as_array().into_iter().flatten().find(|s| s["clip"] == "fire").and_then(|s| s["file"].as_str()).unwrap_or("").to_string();
    let mut f = now.clone();
    egui::ComboBox::from_id_salt("gadget_sound").width(150.0).selected_text(gadget::SOUNDS.iter().find(|s| s.0 == f).map_or(if f.is_empty() { "none" } else { f.as_str() }, |s| s.1)).show_ui(ui, |ui| {
        for (k, l) in gadget::SOUNDS {
            ui.selectable_value(&mut f, k.to_string(), l);
        }
    });
    if f != now {
        d["sounds"] = gadget::sounds(&f, gadget::burst(d));
    }
    ui.end_row();
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn numbers_into_their_place() {
        let mut d = json!({"place": [1, 2, 3]});
        put(&mut d, "/fire/blast/size", json!(5));
        put(&mut d, "/place/1", json!(9));
        put(&mut d, "/shots", json!(4));
        assert_eq!(d, json!({"place": [1, 9, 3], "fire": {"blast": {"size": 5}}, "shots": 4}));
        take(&mut d, "/fire/blast");
        take(&mut d, "/shots");
        assert_eq!(d, json!({"place": [1, 9, 3], "fire": {}}));
    }
}
