//! A mod's car in the 3D view of the Mods page, to work on: markers on it for its lights, nitro flames, boost trails, gadget
//! and topper, dragged where they belong; its wheels and materials in the panel beside it; and what shows how they come
//! out (the nitro fired, the lights on, a topper or a gadget on the roof, another skin). It is the game's own drawing of the
//! car (the viewer's `workshop` commands, src/port/viewer_car.c), made anew at each change. What is written is the entry's
//! "setup" in mod.jsonc, never the model (src/workshop.rs).

use crate::{Browser, Pending, shell};
use eframe::egui::{self, Color32, RichText};
use hwvx_browser::content::Kind;
use hwvx_browser::gizmo::{self, AxisDrag, View};
use hwvx_browser::workshop::{self as ws, Car, History, Place, Put, Spot};
use serde_json::{Map, Value, json};
use std::path::PathBuf;
use std::time::{Duration, Instant, SystemTime};

#[derive(Clone, Default, PartialEq)]
enum Roof {
    #[default]
    Nothing,
    Topper(String),
    Gadget(String),
}

/// A marker being dragged.
struct Drag {
    spot: Spot,
    i: usize,
    twin: Option<usize>,
    from: Place,
    /// along an axis, or over the car (where it was taken hold of, from its middle, in the picture's pixels)
    axis: Option<AxisDrag>,
    grab: [f32; 2],
}

#[derive(Default)]
pub(crate) struct Bench {
    /// what the viewer was asked to show last, and whether it has answered
    sent: Value,
    waiting: bool,
    car: Option<Car>,
    error: Option<String>,
    /// the model's file, when it was last looked at
    file: Option<(PathBuf, Option<SystemTime>, Instant)>,
    sel: Option<(Spot, usize)>,
    drag: Option<Drag>,
    hot: Option<(Spot, usize)>,
    hot_axis: Option<usize>,
    /// a place on the car asked for: under way, and wanted next
    asking: bool,
    ask: Option<[f32; 2]>,
    one_side: bool,
    no_marks: bool,
    nitro: bool,
    trails: bool,
    lights: bool,
    roof: Roof,
    skin: String,
    shown: Value,
    /// the toppers, and the gadgets (key, name), there are to try
    things: Option<(Vec<String>, Vec<(String, String)>)>,
    pub history: History,
    /// the mod the history is of
    of: Option<PathBuf>,
}

fn color(s: Spot) -> Color32 {
    match s {
        Spot::Headlight => Color32::from_rgb(0xFF, 0xF1, 0xB8),
        Spot::Taillight => Color32::from_rgb(0xFF, 0x4D, 0x45),
        Spot::Flame => Color32::from_rgb(0xFF, 0x9A, 0x2E),
        Spot::Trail => Color32::from_rgb(0x58, 0xC4, 0xFF),
        Spot::Gadget => Color32::from_rgb(0xC9, 0x8B, 0xFF),
        Spot::Topper => Color32::from_rgb(0x6F, 0xE0, 0x8C),
    }
}

const AXES: [(Color32, &str); 3] = [(Color32::from_rgb(0xFF, 0x6B, 0x6B), "left"), (Color32::from_rgb(0x7D, 0xE0, 0x6B), "up"), (Color32::from_rgb(0x6B, 0xA8, 0xFF), "forward")];

const LOOKS: [(&str, &str, &str); 6] = [
    ("paint", "Paint", "its picture, with a shine over it"),
    ("metal", "Metal", "its picture as a mirror, in the picture's colors"),
    ("chrome", "Chrome", "all reflection, in one color"),
    ("glass", "Glass", "darker, and more of a mirror"),
    ("plain", "Matte", "its picture alone"),
    ("glow", "Glowing", "its picture, as bright in the dark"),
];

fn to32(p: Place) -> [f32; 3] {
    [p[0] as f32, p[1] as f32, p[2] as f32]
}

fn plus(a: Place, b: Place) -> Place {
    [a[0] + b[0], a[1] + b[1], a[2] + b[2]]
}

fn minus(a: Place, b: Place) -> Place {
    [a[0] - b[0], a[1] - b[1], a[2] - b[2]]
}

fn place_of(v: &Value) -> Option<Place> {
    let a = v.as_array().filter(|a| a.len() == 3)?;
    Some([a[0].as_f64()?, a[1].as_f64()?, a[2].as_f64()?])
}

/// A word in a column of them.
fn word(ui: &mut egui::Ui, width: f32, text: &str) {
    ui.allocate_ui_with_layout(egui::vec2(width, 20.0), egui::Layout::left_to_right(egui::Align::Center), |ui| {
        ui.set_min_width(width);
        ui.add(egui::Label::new(text).truncate());
    });
}

/// A marker as it is drawn: where it is in the picture, and where its dot is (beside it, where another is in the same place).
struct Mark {
    spot: Spot,
    i: usize,
    at: egui::Pos2,
    dot: egui::Pos2,
    ends: Option<(egui::Pos2, egui::Pos2)>,
}

impl Browser {
    /// The mod's car that is picked: its entry, and its model's file (None: it has the game's).
    fn bench_entry(&self) -> Option<(String, &Value, Option<PathBuf>)> {
        let (kind, uid) = self.content.sel.as_ref()?;
        let p = self.content.proj.as_ref()?;
        if *kind != Kind::Car {
            return None;
        }
        let e = p.doc["cars"].get(uid)?;
        Some((uid.clone(), e, e["model"].as_str().map(|m| p.dir.join(m))))
    }

    /// The Mods page shows a car of the mod in the 3D view.
    pub(crate) fn bench_on(&self) -> bool {
        self.shell.page == shell::Page::Mods && !self.bench.sent.is_null()
    }

    /// What is on show there: the car's name.
    pub(crate) fn bench_title(&self) -> String {
        self.bench_entry().and_then(|(_, e, _)| e["name"].as_str().map(String::from)).unwrap_or_default()
    }

    /// The pack it is in, for the camera's Fit.
    pub(crate) fn bench_pack(&self) -> Option<String> {
        self.bench_on().then(|| format!("HW_Cars/car_{}", self.bench.sent["base"]))
    }

    /// Another pack or world is on show, or another game: the car is asked for again when it is wanted.
    pub(crate) fn bench_forgotten(&mut self) {
        self.bench.sent = Value::Null;
        self.bench.shown = Value::Null;
        self.bench.waiting = false;
        self.bench.asking = false;
        self.bench.drag = None;
    }

    pub(crate) fn bench_reply(&mut self, r: Result<Value, String>) {
        self.bench.waiting = false;
        match r {
            Ok(r) => {
                self.bench.error = None;
                self.bench.car = Car::read(&r);
                if r["fresh"] == true {
                    // (it took the place of whatever was on show)
                    self.outline = None;
                    self.selected = None;
                    self.detail = None;
                    self.world.status = Value::Null;
                    self.media.open = None;
                    self.media.view = crate::View::Scene;
                    self.request("status", json!({}), Pending::Camera);
                }
            }
            Err(e) => {
                self.bench.car = None;
                self.bench.error = Some(e);
            }
        }
    }

    pub(crate) fn bench_things(&mut self, r: &Value) {
        let names = |k: &str| r[k].as_array().into_iter().flatten().filter_map(|x| x.as_str().map(String::from)).collect::<Vec<_>>();
        let gadgets = r["gadgets"].as_array().into_iter().flatten().map(|g| (g["key"].as_str().unwrap_or("").to_string(), g["name"].as_str().unwrap_or("").to_string())).collect();
        self.bench.things = Some((names("toppers"), gadgets));
    }

    /// The place on the car under the pointer, asked for while a marker is dragged.
    pub(crate) fn bench_hit(&mut self, r: Option<Value>) {
        self.bench.asking = false;
        let (Some(d), Some(car)) = (self.bench.drag.as_ref(), self.bench.car.as_ref()) else { return };
        if d.axis.is_some() {
            return;
        }
        let to = match r.as_ref().and_then(|r| place_of(&r["at"])) {
            Some(at) => Some(minus(at, car.shift)),
            // beside the car: across the view, as far away as it was
            None => self.preview.view.zip(r.as_ref().and_then(|r| Some([r["x"].as_f64()? as f32, r["y"].as_f64()? as f32]))).and_then(|(v, q)| {
                let (o, w) = v.ray(q[0], q[1]);
                let at = to32(plus(d.from, car.shift));
                let along = gizmo::dot(w, v.dir);
                (along > 0.01).then(|| {
                    let p = gizmo::add(o, w, gizmo::dot(gizmo::sub(at, o), v.dir) / along);
                    minus([p[0] as f64, p[1] as f64, p[2] as f64], car.shift)
                })
            }),
        };
        if let Some(to) = to {
            self.bench_move(ws::centered(to, 0.3));
        }
    }

    /// The marker that is dragged, and its twin, go there.
    fn bench_move(&mut self, to: Place) {
        let Some((spot, i, twin)) = self.bench.drag.as_ref().map(|d| (d.spot, d.i, d.twin)) else { return };
        self.bench_change(spot, |l| ws::moved(l, i, twin, to));
    }

    /// A spot's list changed, in the mod.
    fn bench_change(&mut self, spot: Spot, f: impl FnOnce(&[Put]) -> Vec<Put>) {
        let Some((uid, e, _)) = self.bench_entry() else { return };
        let Some(car) = self.bench.car.as_ref() else { return };
        let was = ws::now(e, car, spot);
        let l = f(&was);
        if l != was
            && let Some(e) = self.content.proj.as_mut().and_then(|p| p.entry_mut(Kind::Car, &uid))
        {
            ws::set_places(e, spot, Some(&l));
        }
    }

    fn bench_edit(&mut self, f: impl FnOnce(&mut Map<String, Value>, &Car)) {
        let Some((uid, _, _)) = self.bench_entry() else { return };
        let Some(car) = self.bench.car.clone() else { return };
        if let Some(e) = self.content.proj.as_mut().and_then(|p| p.entry_mut(Kind::Car, &uid)) {
            f(e, &car);
        }
    }

    // ---- each frame ------------------------------------------------------------------------------

    /// What the page shows goes to the game: the car as the mod has it now, one change at a time.
    pub(crate) fn bench_tick(&mut self, ctx: &egui::Context) {
        if let Some(p) = &self.content.proj {
            if self.bench.of.as_ref() != Some(&p.dir) {
                self.bench.of = Some(p.dir.clone());
                self.bench.history.start(&p.doc);
                self.bench.sel = None;
                self.bench.skin.clear();
            }
            let busy = ctx.input(|i| i.pointer.any_down()) || crate::typing(ctx) || self.bench.drag.is_some();
            self.bench.history.settle(&p.doc, busy);
        }
        if self.shell.page != shell::Page::Mods || self.viewer.is_none() {
            return;
        }
        if self.bench.drag.is_some() && !ctx.input(|i| i.pointer.any_down()) {
            self.bench.drag = None; // (let go of where the view didn't see it)
        }
        let Some((_, e, model)) = self.bench_entry() else { return };
        let Some(base) = e["extends"].as_str().and_then(|x| Kind::Car.base_number(x)) else { return };
        let setup = e.get("setup").cloned().unwrap_or(json!({}));
        let skins = e["skins"].as_str().and_then(|s| self.content.proj.as_ref().map(|p| p.dir.join(s)));
        // (saved again from Blender: shown as it is now)
        let time = match (&model, &self.bench.file) {
            (Some(m), Some((f, t, at))) if f == m && at.elapsed() < Duration::from_secs(1) => *t,
            (Some(m), _) => {
                let t = std::fs::metadata(m).and_then(|x| x.modified()).ok();
                self.bench.file = Some((m.clone(), t, Instant::now()));
                t
            }
            _ => None,
        };
        let skin = skins.map(|s| s.join(&self.bench.skin)).filter(|_| !self.bench.skin.is_empty());
        let want = json!({
            "base": base,
            "model": model.map(|m| m.display().to_string()),
            "setup": setup,
            "skin": skin.map(|s| s.display().to_string()),
            "time": time.and_then(|t| t.duration_since(SystemTime::UNIX_EPOCH).ok()).map(|d| d.as_millis() as u64),
        });
        if want != self.bench.sent && !self.bench.waiting {
            if self.bench.sent["model"] != want["model"] || self.bench.sent["base"] != want["base"] {
                self.bench.sel = None;
            }
            if self.request("workshop", want.clone(), Pending::Workshop) {
                self.bench.sent = want;
                self.bench.waiting = true;
            }
        }
        if self.bench.things.is_none() {
            self.bench.things = Some(Default::default()); // (asked for once)
            let own = self.shell.own_dir.clone();
            let dir = |k: &str| own.as_ref().map(|o| o.join(k).display().to_string());
            self.request("workshop_things", json!({"toppers": dir("toppers"), "nitro": dir("nitro")}), Pending::WorkshopThings);
        }
        let (topper, gadget) = match &self.bench.roof {
            Roof::Nothing => ("", ""),
            Roof::Topper(t) => (t.as_str(), ""),
            Roof::Gadget(g) => ("", g.as_str()),
        };
        let show = json!({"flames": self.bench.nitro, "trails": self.bench.trails, "lights": self.bench.lights, "brake": 0.6, "topper": topper, "gadget": gadget});
        if show != self.bench.shown && self.request("workshop_show", show.clone(), Pending::Quiet) {
            self.bench.shown = show;
        }
        if let Some(q) = self.bench.ask.take() {
            if self.bench.asking {
                self.bench.ask = Some(q);
            } else if self.request("workshop_hit", json!({"x": q[0], "y": q[1]}), Pending::WorkshopHit) {
                self.bench.asking = true;
            }
        }
        if self.bench.drag.is_some() {
            ctx.request_repaint();
        }
    }

    pub(crate) fn content_undo(&mut self, redo: bool) {
        let Some(p) = self.content.proj.as_mut() else { return };
        if let Some(d) = self.bench.history.step(&p.doc, redo) {
            p.doc = d;
        }
    }

    // ---- in the 3D view --------------------------------------------------------------------------

    fn bench_marks(&self, rect: egui::Rect) -> Option<(View, Vec<Mark>)> {
        if !self.bench_on() || self.bench.no_marks || self.media.view != crate::View::Scene {
            return None;
        }
        let view = self.preview.view?;
        let car = self.bench.car.as_ref()?;
        let (_, e, _) = self.bench_entry()?;
        let screen = |p: Place| view.project(to32(plus(p, car.shift))).map(|q| egui::pos2(rect.min.x + q[0] * rect.width() / view.size[0], rect.min.y + q[1] * rect.height() / view.size[1]));
        let mut out: Vec<Mark> = vec![];
        for spot in Spot::ALL {
            for (i, p) in ws::now(e, car, spot).iter().enumerate() {
                let Some(at) = screen(p.at) else { continue };
                let mut dot = at;
                while out.iter().any(|m| m.dot.distance(dot) < 15.0) {
                    dot += egui::vec2(11.0, -14.0);
                }
                // (a trail's ends: as wide as it looks)
                let half = if spot == Spot::Trail { car.trail * p.size * 0.5 } else { 0.0 };
                let ends = screen(plus(p.at, [half, 0.0, 0.0])).zip(screen(plus(p.at, [-half, 0.0, 0.0]))).filter(|_| half > 0.0);
                out.push(Mark { spot, i, at, dot, ends });
            }
        }
        Some((view, out))
    }

    fn bench_gizmo(&self) -> Option<(View, [f32; 3], f32)> {
        let view = self.preview.view?;
        let car = self.bench.car.as_ref()?;
        let (_, e, _) = self.bench_entry()?;
        let (spot, i) = self.bench.sel?;
        let at = to32(plus(ws::now(e, car, spot).get(i)?.at, car.shift));
        let far = gizmo::dot(gizmo::sub(at, view.pos), view.dir);
        Some((view, at, far * view.tan[1] * 0.24))
    }

    /// The pointer over the car: a marker is taken hold of, dragged, clicked. True: the drag is the marker's, not the
    /// camera's.
    pub(crate) fn bench_pointer(&mut self, ui: &egui::Ui, resp: &egui::Response, rect: egui::Rect) -> bool {
        let Some((view, marks)) = self.bench_marks(rect) else {
            self.bench.drag = None;
            return false;
        };
        let to_view = |p: egui::Pos2| [(p.x - rect.min.x) * view.size[0] / rect.width().max(1.0), (p.y - rect.min.y) * view.size[1] / rect.height().max(1.0)];
        let px = view.size[1] / rect.height().max(1.0);
        let sel = self.bench.sel;
        let gizmo = self.bench_gizmo();
        let axis = |p: egui::Pos2| gizmo.and_then(|(v, at, len)| gizmo::axis_at(&v, at, len, to_view(p), 8.0 * px));
        // (the one picked before the others, and it is behind its arrows' ends)
        let mark = |p: egui::Pos2| {
            marks.iter().filter(|m| m.dot.distance(p) < 12.0).min_by(|a, b| {
                let d = |m: &Mark| m.dot.distance(p) - if sel == Some((m.spot, m.i)) { 6.0 } else { 0.0 };
                d(a).total_cmp(&d(b))
            })
        };
        let primary = egui::PointerButton::Primary;
        if resp.drag_started_by(primary)
            && let Some(press) = ui.input(|i| i.pointer.press_origin())
        {
            let taken = match (mark(press), axis(press)) {
                (Some(m), _) => Some((m.spot, m.i, None, [(press.x - m.at.x) * px, (press.y - m.at.y) * px])),
                (None, Some(k)) => sel.map(|(s, i)| (s, i, Some(k), [0.0; 2])),
                _ => None,
            };
            if let (Some((spot, i, k, grab)), Some((_, e, _)), Some(car)) = (taken, self.bench_entry(), self.bench.car.as_ref()) {
                let l = ws::now(e, car, spot);
                let from = l[i.min(l.len() - 1)].at;
                let (o, d) = view.ray(to_view(press)[0], to_view(press)[1]);
                let axis = k.map(|k| AxisDrag::start(k, to32(plus(from, car.shift)), None, o, d));
                let twin = if self.bench.one_side { None } else { ws::twin(&l, i) };
                if axis != Some(None) {
                    self.bench.sel = Some((spot, i));
                    self.bench.drag = Some(Drag { spot, i, twin, from, axis: axis.flatten(), grab });
                }
            }
        }
        if let Some(d) = &self.bench.drag {
            if !resp.dragged_by(primary) {
                self.bench.drag = None;
                self.bench.ask = None;
            } else if let Some(p) = resp.interact_pointer_pos() {
                let q = to_view(p);
                let shift = self.bench.car.as_ref().map_or([0.0; 3], |c| c.shift);
                match d.axis {
                    Some(a) => {
                        let (o, w) = view.ray(q[0], q[1]);
                        if let Some(to) = a.place(o, w, 40.0) {
                            let mut to = minus([to[0] as f64, to[1] as f64, to[2] as f64], shift);
                            for (k, x) in to.iter_mut().enumerate() {
                                if k != a.axis {
                                    *x = d.from[k]; // (not to lose a hundredth on the way)
                                }
                            }
                            self.bench_move(to);
                        }
                    }
                    None => self.bench.ask = Some([q[0] - d.grab[0], q[1] - d.grab[1]]),
                }
            }
            return true;
        }
        let over = resp.hover_pos().filter(|_| resp.hovered());
        self.bench.hot = over.and_then(mark).map(|m| (m.spot, m.i));
        self.bench.hot_axis = if self.bench.hot.is_some() { None } else { over.and_then(axis) };
        if self.bench.hot.is_some() || self.bench.hot_axis.is_some() {
            ui.ctx().set_cursor_icon(egui::CursorIcon::Grab);
        }
        if resp.clicked() {
            self.bench.sel = resp.interact_pointer_pos().and_then(mark).map(|m| (m.spot, m.i));
        }
        let delete = self.bench.sel.is_some_and(|(s, _)| !s.single()) && !crate::typing(ui.ctx()) && ui.input(|i| i.key_pressed(egui::Key::Delete));
        if delete {
            self.bench_remove();
        }
        false
    }

    /// The markers, over the picture.
    pub(crate) fn bench_draw(&self, painter: &egui::Painter, rect: egui::Rect) {
        let Some((view, marks)) = self.bench_marks(rect) else { return };
        let screen = |p: [f32; 3]| view.project(p).map(|q| egui::pos2(rect.min.x + q[0] * rect.width() / view.size[0], rect.min.y + q[1] * rect.height() / view.size[1]));
        // the right side's lamps, which go by the left's
        if let (Some(car), Some((_, e, _))) = (self.bench.car.as_ref(), self.bench_entry()) {
            for s in [Spot::Headlight, Spot::Taillight] {
                for p in ws::now(e, car, s).iter().map(|p| p.at).filter(|p| p[0].abs() > 0.02) {
                    if let Some(at) = screen(to32(plus([-p[0], p[1], p[2]], car.shift))) {
                        painter.circle_stroke(at, 4.5, egui::Stroke::new(1.5, color(s).gamma_multiply(0.6)));
                    }
                }
            }
        }
        for m in &marks {
            let (on, hot) = (self.bench.sel == Some((m.spot, m.i)), self.bench.hot == Some((m.spot, m.i)));
            let c = color(m.spot);
            if let Some((a, b)) = m.ends {
                painter.line_segment([a, b], egui::Stroke::new(4.0, Color32::from_black_alpha(150)));
                painter.line_segment([a, b], egui::Stroke::new(2.0, c));
            }
            if m.dot != m.at {
                painter.line_segment([m.at, m.dot], egui::Stroke::new(1.0, c));
                painter.circle_filled(m.at, 2.0, c);
            }
            let r = if on { 7.5 } else if hot { 7.0 } else { 5.5 };
            painter.circle(m.dot, r, c, egui::Stroke::new(if on { 2.5 } else { 1.5 }, if on { Color32::WHITE } else { Color32::from_black_alpha(190) }));
        }
        let arrows = self.bench_gizmo().filter(|_| self.bench.drag.as_ref().is_none_or(|d| d.axis.is_some()));
        if let Some((_, at, len)) = arrows
            && let Some(a) = screen(at)
        {
            let hot = self.bench.drag.as_ref().and_then(|d| d.axis.map(|a| a.axis)).or(self.bench.hot_axis);
            for (k, (c, _)) in AXES.iter().enumerate() {
                let Some(b) = screen(gizmo::add(at, gizmo::axis(k), len)) else { continue };
                let w = b - a;
                if w.length() < 4.0 {
                    continue;
                }
                let n = w.normalized();
                let side = egui::vec2(-n.y, n.x);
                let c = if hot == Some(k) { Color32::WHITE } else { *c };
                let from = a + n * 9.0;
                painter.line_segment([from, b], egui::Stroke::new(if hot == Some(k) { 4.0 } else { 3.0 }, c));
                painter.add(egui::Shape::convex_polygon(vec![b + n * 9.0, b + side * 4.5, b - side * 4.5], c, egui::Stroke::NONE));
            }
        }
        if let Some(m) = marks.iter().find(|m| self.bench.hot == Some((m.spot, m.i))).or_else(|| marks.iter().find(|m| self.bench.sel == Some((m.spot, m.i)))) {
            let g = painter.layout_no_wrap(m.spot.one().into(), egui::FontId::proportional(13.0), Color32::WHITE);
            let r = egui::Rect::from_min_size(m.dot + egui::vec2(12.0, 8.0), g.size() + egui::vec2(10.0, 4.0));
            painter.rect_filled(r, 4.0, Color32::from_black_alpha(190));
            painter.galley(r.min + egui::vec2(5.0, 2.0), g, Color32::WHITE);
        }
    }

    /// Over the 3D view: what is tried on the car.
    pub(crate) fn bench_tools(&mut self, ui: &mut egui::Ui) {
        if !self.bench_on() || self.bench.car.is_none() {
            return;
        }
        let skins = self.bench_skins();
        egui::Frame::new().fill(shell::panel_color()).inner_margin(egui::Margin { left: 8, right: 8, top: 0, bottom: 5 }).show(ui, |ui| {
            ui.horizontal_wrapped(|ui| {
                let s = &mut self.bench;
                let mut marks = !s.no_marks;
                if ui.selectable_label(marks, "Markers").on_hover_text("drag a dot over the car, or along one of its arrows").clicked() {
                    marks = !marks;
                    s.no_marks = !marks;
                }
                ui.separator();
                ui.label("Try:");
                for (on, label, tip) in [(&mut s.nitro, "🔥 Nitro", "fire the nitro"), (&mut s.trails, "Trails", "the boost trails, short, so that they fit in the view"), (&mut s.lights, "Lights", "headlights, and taillights with the brake on")] {
                    if ui.selectable_label(*on, label).on_hover_text(tip).clicked() {
                        *on = !*on;
                    }
                }
                let things = s.things.clone().unwrap_or_default();
                let text = match &s.roof {
                    Roof::Nothing => "Nothing on the roof".to_string(),
                    Roof::Topper(t) => t.clone(),
                    Roof::Gadget(k) => things.1.iter().find(|g| g.0 == *k).map_or(k.clone(), |g| g.1.clone()),
                };
                egui::ComboBox::from_id_salt("bench_roof").selected_text(text).height(420.0).show_ui(ui, |ui| {
                    ui.selectable_value(&mut s.roof, Roof::Nothing, "Nothing on the roof");
                    ui.label(RichText::new("Toppers").small().weak());
                    for t in &things.0 {
                        ui.selectable_value(&mut s.roof, Roof::Topper(t.clone()), t);
                    }
                    ui.label(RichText::new("Gadgets").small().weak());
                    for (k, name) in &things.1 {
                        ui.selectable_value(&mut s.roof, Roof::Gadget(k.clone()), name);
                    }
                });
                if !skins.is_empty() {
                    egui::ComboBox::from_id_salt("bench_skin").selected_text(if s.skin.is_empty() { "Its own paint" } else { s.skin.as_str() }).height(420.0).show_ui(ui, |ui| {
                        ui.selectable_value(&mut s.skin, String::new(), "Its own paint");
                        for k in &skins {
                            ui.selectable_value(&mut s.skin, k.clone(), k);
                        }
                    });
                }
            });
        });
    }

    /// The car's skins that are pictures.
    fn bench_skins(&self) -> Vec<String> {
        let Some((_, e, _)) = self.bench_entry() else { return vec![] };
        let Some(dir) = e["skins"].as_str().and_then(|s| self.content.proj.as_ref().map(|p| p.dir.join(s))) else { return vec![] };
        let mut l: Vec<String> = std::fs::read_dir(dir).into_iter().flatten().flatten().filter(|d| d.path().join("0.png").is_file()).map(|d| d.file_name().to_string_lossy().into_owned()).collect();
        l.sort_by_key(|n| n.to_lowercase());
        l
    }

    fn bench_remove(&mut self) {
        let Some((spot, i)) = self.bench.sel.take().filter(|s| !s.0.single()) else { return };
        let both = !self.bench.one_side;
        self.bench_change(spot, |l| {
            let twin = if both { ws::twin(l, i) } else { None };
            l.iter().enumerate().filter(|(k, _)| *k != i && Some(*k) != twin).map(|(_, p)| *p).collect()
        });
    }

    // ---- beside it -------------------------------------------------------------------------------

    /// The panel's part of it: where things are, the wheels, the materials.
    pub(crate) fn bench_inspector(&mut self, ui: &mut egui::Ui) {
        let Some((_, entry, model)) = self.bench_entry() else { return };
        let entry = entry.clone();
        let Some(model) = model else {
            ui.label(RichText::new("This car has the game's own model. Lights, flames, wheels and materials can be changed here on a car with a model of its own: drop a .glb on the window to make one.").small().weak());
            ui.separator();
            return;
        };
        if let Some(e) = self.bench.error.clone() {
            ui.colored_label(shell::BAD, format!("The model can't be shown: {e}"));
        }
        let Some(car) = self.bench.car.clone() else {
            if self.bench.error.is_none() {
                ui.label(RichText::new(if self.viewer.is_some() { "Putting it in the 3D view…" } else { "Its lights, wheels and materials can be changed once the 3D view is on." }).weak());
            }
            self.bench_model(ui, &model, 0);
            ui.separator();
            return;
        };
        egui::CollapsingHeader::new(RichText::new("Placement").strong()).default_open(true).show(ui, |ui| self.bench_places(ui, &entry, &car));
        egui::CollapsingHeader::new(RichText::new("Wheels").strong()).default_open(true).show(ui, |ui| self.bench_wheels(ui, &entry, &car));
        egui::CollapsingHeader::new(RichText::new("Materials").strong()).default_open(true).show(ui, |ui| self.bench_materials(ui, &entry, &car));
        self.bench_model(ui, &model, car.triangles);
        ui.separator();
    }

    fn bench_places(&mut self, ui: &mut egui::Ui, entry: &Value, car: &Car) {
        ui.label(RichText::new("Drag a dot on the car, or its arrows. Nothing changes in the model itself.").small().weak());
        for spot in Spot::ALL {
            let l = ws::now(entry, car, spot);
            let said = ws::says(entry, spot);
            let mut pick = None;
            ui.horizontal(|ui| {
                let (r, _) = ui.allocate_exact_size(egui::vec2(12.0, 20.0), egui::Sense::hover());
                ui.painter().circle_filled(r.center(), 5.0, color(spot));
                word(ui, 96.0, spot.label());
                if l.is_empty() {
                    ui.label(RichText::new("none").weak());
                }
                for (i, p) in l.iter().enumerate() {
                    let name = if spot.single() {
                        "on it".to_string()
                    } else if spot.mirrored() {
                        if l.len() == 1 { "both sides".into() } else { format!("pair {}", i + 1) }
                    } else {
                        let side = if p.at[0] > 0.02 { "L" } else if p.at[0] < -0.02 { "R" } else { "mid" };
                        if l.len() > 2 { format!("{side}{}", i / 2 + 1) } else { side.to_string() }
                    };
                    if ui.selectable_label(self.bench.sel == Some((spot, i)), name).clicked() {
                        pick = Some(i);
                    }
                }
                ui.with_layout(egui::Layout::right_to_left(egui::Align::Center), |ui| {
                    if ui.add_enabled(said, egui::Button::new("↺").small()).on_hover_text("as the model has it").clicked() {
                        self.bench.sel = None;
                        self.bench_edit(|e, _| ws::set_places(e, spot, None));
                    }
                    if !spot.single() && ui.add_enabled(l.len() < spot.most(), egui::Button::new("+").small()).on_hover_text(format!("another (up to {}{})", spot.most(), if spot.mirrored() { " a side" } else { "" })).clicked() {
                        let (to, i) = ws::added(&l, spot, car);
                        self.bench_change(spot, |_| to);
                        self.bench.sel = Some((spot, i));
                    }
                });
            });
            if let Some(i) = pick {
                self.bench.sel = if self.bench.sel == Some((spot, i)) { None } else { Some((spot, i)) };
            }
            let Some(i) = self.bench.sel.filter(|s| s.0 == spot).map(|s| s.1) else { continue };
            let Some(Put { at: mut p, mut size }) = l.get(i).copied() else {
                self.bench.sel = None;
                continue;
            };
            let sized = size;
            let was = p;
            let twin = ws::twin(&l, i);
            ui.horizontal(|ui| {
                ui.add_space(20.0);
                for (k, (c, word)) in AXES.iter().enumerate() {
                    ui.add(egui::DragValue::new(&mut p[k]).speed(0.02).max_decimals(2).range(-60.0..=60.0)).on_hover_text(*word);
                    ui.label(RichText::new(*word).small().color(*c));
                }
            });
            ui.horizontal(|ui| {
                ui.add_space(20.0);
                if twin.is_some() || (self.bench.one_side && !spot.mirrored() && !spot.single()) {
                    let mut both = !self.bench.one_side;
                    ui.checkbox(&mut both, "both sides together");
                    self.bench.one_side = !both;
                }
                if spot.single() {
                    if ui.small_button("In the middle").clicked() {
                        p[0] = 0.0;
                    }
                } else if ui.small_button("🗑 Remove").clicked() {
                    self.bench_remove();
                    p = was;
                }
            });
            if spot.sized() {
                ui.horizontal(|ui| {
                    ui.add_space(20.0);
                    ui.label(if spot == Spot::Trail { "width" } else { "size" });
                    let mut pc = (size * 100.0).round();
                    let range = ws::SIZES[0] * 100.0..=ws::SIZES[1] * 100.0;
                    if ui.add(egui::Slider::new(&mut pc, range).logarithmic(true).suffix("%").max_decimals(0)).changed() {
                        size = pc / 100.0;
                    }
                    if ui.add_enabled(size != 1.0, egui::Button::new("↺").small()).on_hover_text("as it comes").clicked() {
                        size = 1.0;
                    }
                });
                if let Some(wide) = ws::tire_wide(car).filter(|_| spot == Spot::Trail) {
                    ui.horizontal(|ui| {
                        ui.add_space(20.0);
                        if ui.small_button("As wide as the rear tire").clicked() {
                            size = wide;
                        }
                        if let Some(w) = car.wheels[1]
                            && ui.small_button("Put it behind the tire").clicked()
                        {
                            p = [if p[0] < 0.0 { -w.at[0] } else { w.at[0] }, w.at[1], w.at[2]];
                        }
                    });
                }
            }
            let twin = twin.filter(|_| !self.bench.one_side);
            if p != was {
                self.bench_change(spot, |l| ws::moved(l, i, twin, p));
            }
            if size != sized {
                self.bench_change(spot, |l| ws::resized(l, i, twin, size));
                // (to be seen as it is changed)
                *(if spot == Spot::Trail { &mut self.bench.trails } else { &mut self.bench.nitro }) = true;
            }
        }
    }

    fn bench_wheels(&mut self, ui: &mut egui::Ui, entry: &Value, car: &Car) {
        let mut set = None;
        for (k, (end, label)) in [("front", "Front"), ("rear", "Rear")].into_iter().enumerate() {
            let Some(now) = &car.wheels[k] else { continue };
            let was = ws::wheel_set(entry, end);
            let mut w = was;
            ui.horizontal(|ui| {
                ui.strong(label);
                ui.label(RichText::new(format!("{:.2} across, {:.2} wide", now.radius * 2.0, now.width)).small().weak());
                ui.with_layout(egui::Layout::right_to_left(egui::Align::Center), |ui| {
                    if ui.add_enabled(w != ws::AS_IT_IS, egui::Button::new("↺").small()).on_hover_text("as the model has them").clicked() {
                        w = ws::AS_IT_IS;
                    }
                });
            });
            egui::Grid::new(("bench_wheel", end)).num_columns(2).show(ui, |ui| {
                for (word, v) in [("size", &mut w.size), ("width", &mut w.wide)] {
                    ui.label(word);
                    let mut pc = *v * 100.0;
                    if ui.add(egui::Slider::new(&mut pc, 50.0..=200.0).suffix("%").max_decimals(0).clamping(egui::SliderClamping::Edits)).changed() {
                        *v = pc / 100.0;
                    }
                    ui.end_row();
                }
                ui.label("moved");
                ui.horizontal(|ui| {
                    for (k, word) in ["out", "up", "forward"].into_iter().enumerate() {
                        ui.add(egui::DragValue::new(&mut w.by[k]).speed(0.02).max_decimals(2).range(-10.0..=10.0));
                        ui.label(RichText::new(word).small().weak());
                    }
                });
                ui.end_row();
            });
            if w != was {
                set = Some((end, w));
            }
        }
        if let Some((end, w)) = set {
            self.bench_edit(|e, _| ws::set_wheel(e, end, &w));
        }
        ui.label(RichText::new("They stay on the ground: larger ones, or moved down, lift the car. How it drives is in the sliders below.").small().weak());
    }

    fn bench_materials(&mut self, ui: &mut egui::Ui, entry: &Value, car: &Car) {
        let mut act: Option<Box<dyn FnOnce(&mut Map<String, Value>, &Car)>> = None;
        for m in &car.materials {
            // (a broken corner's go with the whole one's)
            if m.name.strip_suffix(" damaged").is_some_and(|n| car.materials.iter().any(|x| x.name == n)) {
                continue;
            }
            let said = !entry["setup"]["materials"][&m.name].is_null();
            let name = m.name.clone();
            ui.horizontal(|ui| {
                word(ui, 104.0, &m.name);
                let mut look = m.look.clone();
                egui::ComboBox::from_id_salt(("bench_look", &m.name)).width(80.0).selected_text(LOOKS.iter().find(|l| l.0 == m.look).map_or("?", |l| l.1)).show_ui(ui, |ui| {
                    for (key, label, tip) in LOOKS {
                        ui.selectable_value(&mut look, key.to_string(), label).on_hover_text(tip);
                    }
                });
                if look != m.look {
                    let n = name.clone();
                    act = Some(Box::new(move |e, c| ws::set_material(e, c, &n, "look", Some(&look))));
                }
                ui.with_layout(egui::Layout::right_to_left(egui::Align::Center), |ui| {
                    if ui.add_enabled(said, egui::Button::new("↺").small()).on_hover_text("as the model has it").clicked() {
                        let n = name.clone();
                        act = Some(Box::new(move |e, c| ws::reset_material(e, c, &n)));
                    }
                });
            });
            let chrome = m.look == "chrome";
            let shines = matches!(m.look.as_str(), "paint" | "glass" | "metal");
            if !chrome && !shines && m.picture {
                continue;
            }
            ui.horizontal(|ui| {
                ui.add_space(20.0);
                if chrome || !m.picture {
                    let mut c = m.color;
                    ui.label(RichText::new("color").small().weak());
                    if ui.color_edit_button_srgb(&mut c).changed() {
                        let n = name.clone();
                        act = Some(Box::new(move |e, car| ws::set_material(e, car, &n, "color", Some(&ws::hex(&c)))));
                    }
                }
                if shines {
                    let mut c = [m.shine[0], m.shine[1], m.shine[2]];
                    let mut a = m.shine[3] as f32 / 255.0 * 100.0;
                    ui.label(RichText::new("shine").small().weak());
                    let (word, tip) = if m.look == "metal" { ("brightness", "how light it is where nothing bright is mirrored") } else { ("strength", "how much of a mirror it is") };
                    let changed = ui.color_edit_button_srgb(&mut c).on_hover_text("the color of what it mirrors").changed()
                        | ui.add(egui::Slider::new(&mut a, 0.0..=100.0).show_value(false)).on_hover_text(tip).changed();
                    ui.label(RichText::new(word).small().weak());
                    if changed {
                        let n = name.clone();
                        let v = ws::hex(&[c[0], c[1], c[2], (a / 100.0 * 255.0).round() as u8]);
                        act = Some(Box::new(move |e, car| ws::set_material(e, car, &n, "shine", Some(&v))));
                    }
                }
            });
        }
        if let Some(f) = act {
            self.bench_edit(f);
        }
    }

    /// The model's file, and another in its place.
    fn bench_model(&mut self, ui: &mut egui::Ui, model: &std::path::Path, triangles: u64) {
        ui.horizontal(|ui| {
            ui.label("model");
            let name = model.file_name().map(|n| n.to_string_lossy().into_owned()).unwrap_or_default();
            ui.add(egui::Label::new(RichText::new(if triangles > 0 { format!("{name}, {triangles} triangles") } else { name }).weak()).truncate()).on_hover_text("saved again from Blender, it is shown anew by itself");
            if ui.small_button("Replace…").on_hover_text("another export of it; what you set here stays").clicked() {
                let to = model.to_path_buf();
                let old = self.mine.new_trash(&self.pref_dir());
                self.ask_then(
                    move || -> Result<Option<String>, String> {
                        let Some(from) = hwvx_browser::data_dir::choose_files_for("A model (.glb)")?.into_iter().next() else { return Ok(None) };
                        let data = std::fs::read(&from).map_err(|e| format!("{}: {e}", from.display()))?;
                        if !data.starts_with(b"glTF") {
                            return Err("that is no .glb file (Blender: File, Export, glTF 2.0, the format glTF Binary)".into());
                        }
                        // (the one before is kept with what else was replaced, for a while)
                        if to.is_file() && from != to {
                            std::fs::create_dir_all(&old).and_then(|_| std::fs::copy(&to, old.join(to.file_name().unwrap_or_default()))).map_err(|e| e.to_string())?;
                        }
                        if from != to {
                            std::fs::write(&to, &data).map_err(|e| format!("{}: {e}", to.display()))?;
                        }
                        Ok(Some(from.file_name().map(|n| n.to_string_lossy().into_owned()).unwrap_or_default()))
                    },
                    |b, r| match r {
                        Ok(Some(n)) => {
                            b.bench.file = None;
                            b.toast(format!("The car has the model of {n} now"), false);
                        }
                        Ok(None) => {}
                        Err(e) => b.toast(e, true),
                    },
                );
            }
        });
    }
}
