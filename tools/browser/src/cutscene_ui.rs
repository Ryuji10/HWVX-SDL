//! The cutscene camera tool: a scene's shots, each taken from where the 3D view's camera is ("take
//! what I see now"), or going round a car, or riding on one; when it plays and what goes on after;
//! and the scene played in the 3D view as the game will play it (the viewer's `cutscene` command,
//! which has the level as the editor's last check compiled it). The sums: cuts.rs. What it means
//! to the game: xdlrs/src/level_play.rs, src/game/Port_Cutscene.c.

use crate::level_edit::{Sel, round, set_own, vec3};
use crate::{Browser, Pending};
use eframe::egui;
use hwvx_browser::cuts::{self, Cam, Car, Kind, Middle, RIDES};
use serde_json::{Value, json};

#[derive(Default)]
pub struct CutState {
    /// the view picked of the shot picked (the shot is EditState::point)
    pub view: usize,
    /// to be played once the 3D view has the level as it is now: scene, shot, only that one
    ask: Option<(String, usize, bool)>,
    /// the 3D view's zoom is a shot's, not its own
    zoomed: bool,
}

const HOWS: [(&str, &str, &str); 3] = [("cut", "cuts", "at once"), ("glide", "glides", "the camera moves over in about a second"), ("fade", "fades", "through black")];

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

fn how(ui: &mut egui::Ui, v: &mut Value, key: &str) -> bool {
    let now = v[key].as_str().unwrap_or("cut").to_string();
    let mut changed = false;
    for (k, l, t) in HOWS {
        if ui.selectable_label(now == k, l).on_hover_text(t).clicked() && now != k {
            put(v, key, (k != "cut").then(|| json!(k)));
            changed = true;
        }
    }
    changed
}

/// A counter of the level's and a number: `{"variable", KEY}`.
fn counter(ui: &mut egui::Ui, v: &mut Value, key: &str, word: &str, counters: &[String]) -> bool {
    let mut changed = false;
    let now = v["variable"].as_str().and_then(|s| s.strip_prefix("level://variables/")).unwrap_or("?").to_string();
    egui::ComboBox::from_id_salt(("cut_counter", key)).selected_text(&now).show_ui(ui, |ui| {
        for n in counters {
            if ui.selectable_label(*n == now, n).clicked() {
                v["variable"] = json!(format!("level://variables/{n}"));
                changed = true;
            }
        }
    });
    ui.label(word);
    let mut at = v[key].as_i64().unwrap_or(1);
    if ui.add(egui::DragValue::new(&mut at).range(-9999..=9999)).changed() {
        v[key] = json!(at);
        changed = true;
    }
    changed
}

impl Browser {
    pub(crate) fn cut_selected(&self) -> Option<String> {
        match self.level.edit.sel.as_ref()? {
            Sel::Own(k, n) if k == "cutscenes" && self.level.tab => Some(n.clone()),
            _ => None,
        }
    }

    /// The scene the 3D view is playing: its name, the shot, the seconds into it.
    pub(crate) fn cut_playing(&self) -> Option<(String, usize, f32)> {
        let c = &self.camera["cutscene"];
        Some((c["name"].as_str()?.to_string(), c["shot"].as_u64()? as usize, c["at"].as_f64()? as f32))
    }

    /// Where a car starts, by its link.
    pub(crate) fn cut_car(&self, link: &str) -> Option<Car> {
        let p = self.level.edit.proj.as_ref()?;
        if let Some(n) = link.strip_prefix("level://starts/") {
            let v = p.level["starts"].get(n)?;
            return Some(Car { pos: vec3(&v["pos"])?, rot: v["rotY"].as_f64().unwrap_or(0.0) as f32 });
        }
        let (pos, rot) = self.base_place("tileCars", link.strip_prefix(&p.base_prefix())?)?;
        Some(Car { pos, rot: rot.unwrap_or(0.0) as f32 })
    }

    /// The level's cars, the player's first: link, and a name for it.
    pub(crate) fn cut_cars(&self) -> Vec<(String, String)> {
        let Some(p) = self.level.edit.proj.as_ref() else { return vec![] };
        let mut out: Vec<(i64, String, String)> = vec![];
        for e in self.level.edit.base.get("tileCars").into_iter().flatten() {
            let Some(path) = e["path"].as_str() else { continue };
            let port = p.patch(path, "port").and_then(Value::as_i64).or_else(|| e["port"].as_i64()).unwrap_or(0);
            let n = path.rsplit('/').next().unwrap_or("?");
            let name = match port {
                1 => "your car".to_string(),
                2..=4 => format!("player {port}'s car"),
                _ => format!("the world's car {n}"),
            };
            out.push((if port > 0 { port } else { 90 }, format!("{}{path}", p.base_prefix()), name));
        }
        out.extend(p.own("starts").into_iter().map(|(n, v)| (if v["port"] == 1 { 0 } else { 50 }, format!("level://starts/{n}"), n.clone())));
        out.sort_by_key(|c| c.0);
        out.into_iter().map(|(_, l, n)| (l, n)).collect()
    }

    fn cam_now(&self) -> Option<Cam> {
        Cam::of_viewer(&self.camera)
    }

    /// "+ Add > Cutscene": what is seen now is its first shot.
    pub(crate) fn cut_new(&mut self) {
        let cam = self.cam_now();
        let car = self.cut_cars().first().cloned();
        let Some(p) = self.level.edit.proj.as_mut() else { return };
        let before = p.snapshot();
        let first = match (cam, car) {
            (Some(c), _) => json!({"seconds": 4, "views": [Cam { fov: cuts::FOV, ..c }.view()]}),
            (None, Some((link, _))) => json!({"seconds": 4, "orbit": {"around": link, "radius": 28, "height": 8, "from": 140, "turn": 80}}),
            (None, None) => {
                self.toast("Show the level's world first (Preview): a cutscene is made of what its camera sees.", true);
                return;
            }
        };
        let starts = p.own("cutscenes").iter().any(|(_, c)| c["plays"] == "start");
        let mut v = json!({"back": "glide", "shots": [first]});
        if !starts {
            v["plays"] = json!("start");
        }
        let name = p.free_name("cutscenes", if starts { "scene" } else { "intro" });
        set_own(p, "cutscenes", &name, v);
        self.edited(before);
        self.edit_select(Sel::Own("cutscenes".into(), name));
        self.toast(if starts { "What you see is its first shot. Say what plays it, then press + Shot for more." } else { "What you see is its first shot, and it plays as the level starts. Fly to the next place and press + Shot." }, false);
    }

    /// To be played in the 3D view: at once if it has the level as it is, else once it has.
    pub(crate) fn cut_play(&mut self, name: &str, shot: usize, one: bool) {
        if !self.shows_level_world() {
            self.toast("Show the level's world first (Preview): the scene plays in it.", true);
            return;
        }
        if !self.level.edit.preview {
            self.level.edit.preview = true;
            self.level.edit.recheck();
        }
        self.level.edit.cut.ask = Some((name.to_string(), shot, one));
        self.cut_send();
    }

    /// The scene asked for, if the 3D view has the level as it is now (level_edit.rs calls it as that comes true).
    pub(crate) fn cut_send(&mut self) {
        if self.level.edit.cut.ask.is_none() || !self.level.edit.settled() {
            return;
        }
        if let Some((name, shot, one)) = self.level.edit.cut.ask.take() {
            if let Some(e) = self.level.edit.errors.first() {
                let e = e.message.clone();
                self.toast(format!("The level has a problem to put right first: {e}"), true);
                return;
            }
            self.request("cutscene", json!({"name": name, "shot": shot, "one": one}), Pending::Camera);
        }
    }

    pub(crate) fn cut_stop(&mut self) {
        self.level.edit.cut.ask = None;
        if self.cut_playing().is_some() {
            self.camera["cutscene"] = Value::Null;
            self.request("cutscene", json!({}), Pending::Camera);
        }
    }

    /// The 3D view's camera to one of a scene's, its zoom too.
    fn cut_show(&mut self, c: Cam) {
        self.cut_stop();
        self.level.edit.cut.zoomed = true;
        self.request("camera", c.command(), Pending::Camera);
    }

    /// The zoom back as it was, once no cutscene is picked.
    pub(crate) fn cut_left(&mut self) {
        if self.level.edit.cut.zoomed && self.cut_selected().is_none() {
            self.level.edit.cut.zoomed = false;
            self.cut_stop();
            self.request("camera", json!({"fov": 60}), Pending::Camera);
        }
    }

    /// What a shot sees as it begins (`u` 1: as it ends); of its views the one given.
    fn cut_cam(&self, shot: &Value, view: usize, u: f32) -> Option<Cam> {
        match cuts::kind(shot) {
            Kind::Views => {
                let l = shot["views"].as_array()?;
                let mut c = Cam::of_view(l.get(view.min(l.len().checked_sub(1)?))?)?;
                if let Some(at) = shot["watches"].as_str().and_then(|l| self.cut_car(l)) {
                    c.look = at.from_car([0.0, 2.0, 0.0]);
                }
                Some(c)
            }
            Kind::Orbit => Some(cuts::orbit(&shot["orbit"], self.cut_middle(&shot["orbit"]["around"])?, u)),
            Kind::Rides => {
                let car = self.cut_car(shot["rides"].as_str()?)?;
                let c = Cam::of_view(shot["views"].as_array()?.first()?)?;
                Some(Cam { eye: car.from_car(c.eye), look: car.from_car(c.look), fov: c.fov })
            }
        }
    }

    fn cut_middle(&self, around: &Value) -> Option<Middle> {
        match around.as_str() {
            Some(l) => self.cut_car(l).map(Middle::Car),
            None => vec3(around).map(Middle::Point),
        }
    }

    /// The camera to the shot picked ("Look at it", F).
    pub(crate) fn cut_look(&mut self) {
        let Some(name) = self.cut_selected() else { return };
        let (shot, view) = (self.level.edit.point, self.level.edit.cut.view);
        let c = self.level.edit.proj.as_ref().and_then(|p| cuts::shots(&p.level["cutscenes"][&name]).get(shot).cloned()).and_then(|s| self.cut_cam(&s, view, 0.0));
        if let Some(c) = c {
            self.cut_show(c);
        }
    }

    /// The 3D view's camera is where the shot picked has its own.
    pub(crate) fn cut_through(&self) -> bool {
        let (Some(name), Some(p), Some(at)) = (self.cut_selected(), self.level.edit.proj.as_ref(), vec3(&self.camera["pos"])) else { return false };
        let shot = cuts::shots(&p.level["cutscenes"][&name]).get(self.level.edit.point);
        shot.and_then(|s| self.cut_cam(s, self.level.edit.cut.view, 0.0)).is_some_and(|c| (0..3).all(|k| (c.eye[k] - at[k]).abs() < 4.0))
    }

    pub(crate) fn cut_marks(&self, out: &mut Vec<Value>) {
        let (Some(name), Some(p)) = (self.cut_selected(), self.level.edit.proj.as_ref()) else { return };
        cuts::marks(&p.level["cutscenes"][&name], self.level.edit.point, self.level.edit.cut.view, self.cut_through(), &|l| self.cut_car(l), out);
    }

    /// The 3D view's picture in its area: all of it, or as wide to high as the game's screen while a cutscene is picked
    /// or plays, so that what is seen is what the game shows.
    pub(crate) fn cut_frame(&self, area: egui::Rect) -> egui::Rect {
        if self.cut_selected().is_none() && self.cut_playing().is_none() {
            return area;
        }
        let w = area.width().min(area.height() * 16.0 / 9.0);
        egui::Rect::from_center_size(area.center(), egui::vec2(w, w * 9.0 / 16.0).round())
    }

    /// Over that picture: the game's bars, and the line of text.
    pub(crate) fn cut_overlay(&self, painter: &egui::Painter, rect: egui::Rect) {
        let playing = self.cut_playing();
        let Some(name) = playing.as_ref().map(|p| p.0.clone()).or_else(|| self.cut_selected()) else { return };
        let Some(scene) = self.level.edit.proj.as_ref().and_then(|p| p.level["cutscenes"].get(&name)) else { return };
        if scene["bars"] != false {
            let shade = if playing.is_some() { egui::Color32::BLACK } else { egui::Color32::from_black_alpha(140) };
            let bar = rect.height() * cuts::BAR;
            painter.rect_filled(egui::Rect::from_min_size(rect.min, egui::vec2(rect.width(), bar)), 0.0, shade);
            painter.rect_filled(egui::Rect::from_min_max(egui::pos2(rect.min.x, rect.max.y - bar), rect.max), 0.0, shade);
        }
        let shot = playing.as_ref().map_or(self.level.edit.point, |p| p.1);
        if let Some(t) = cuts::shots(scene).get(shot).and_then(|s| s["text"].as_str()).filter(|t| !t.is_empty()) {
            // (the game's own letters are in the game: about as large as these)
            let g = painter.layout(t.to_string(), egui::FontId::proportional(rect.height() * 20.0 / 480.0), egui::Color32::WHITE, rect.width() * 0.9);
            let at = egui::pos2(rect.center().x - g.size().x / 2.0, rect.max.y - rect.height() * 39.0 / 480.0 - g.size().y / 2.0);
            painter.galley(at + egui::vec2(1.0, 1.0), g.clone(), egui::Color32::BLACK);
            painter.galley(at, g, egui::Color32::WHITE);
        }
    }

    pub(crate) fn inspect_cutscene(&mut self, ui: &mut egui::Ui, name: &str) {
        let errs = self.errors_for("level.jsonc", &format!("cutscenes/{name}"));
        Self::show_errors(ui, &errs);
        for w in self.level.edit.warnings.iter().filter(|w| w.path.starts_with(&format!("cutscenes/{name}"))) {
            ui.add(egui::Label::new(egui::RichText::new(format!("⚠ {}", w.message)).color(egui::Color32::from_rgb(255, 180, 60))).wrap());
        }
        let Some(mut v) = self.level.edit.proj.as_ref().map(|p| p.level["cutscenes"][name].clone()) else { return };
        let cars = self.cut_cars();
        let car_name = |l: &str| cars.iter().find(|c| c.0 == l).map_or_else(|| "a car that is gone".to_string(), |c| c.1.clone());
        let now = self.cam_now();
        let playing = self.cut_playing().filter(|p| p.0 == name);
        let n = cuts::shots(&v).len();
        let mut i = self.level.edit.point.min(n.saturating_sub(1));
        let mut view = self.level.edit.cut.view;
        let mut changed = false;
        let mut show: Option<Cam> = None; // the camera goes there
        let mut look_after = false; // ... to the shot picked, once this is written

        // ---- playing
        weak(ui, "The player can press A (Enter) twice to leave it. Each shot is taken from where your camera is in the 3D view: fly there (right mouse button and W A S D), then press the button.");
        ui.add_space(4.0);
        let (mut play, mut stop) = (None, false);
        ui.horizontal(|ui| {
            if playing.is_some() {
                stop = ui.button("■ Stop").clicked();
            } else if self.level.edit.cut.ask.is_some() {
                ui.spinner();
                stop = ui.button("■ Stop").clicked();
            } else {
                if ui.button("▶ Play it").on_hover_text("all of it, here in the 3D view, as the game plays it (the cars stand at their starts)").clicked() {
                    play = Some((0, false));
                }
                if ui.button("▶ This shot").clicked() {
                    play = Some((i, true));
                }
                if ui.button("▶ From here").on_hover_text("this shot and those after it").clicked() {
                    play = Some((i, false));
                }
            }
            ui.weak(format!("{:.1} s", cuts::total(&v)));
        });

        // ---- the shots, as wide as they are long
        let all = cuts::total(&v).max(0.1) as f32;
        let (bar, resp) = ui.allocate_exact_size(egui::vec2(ui.available_width(), 26.0), egui::Sense::click());
        let mut x = bar.min.x;
        for (k, s) in cuts::shots(&v).iter().enumerate() {
            let w = (cuts::seconds(s) as f32 / all * bar.width()).max(4.0);
            let r = egui::Rect::from_min_size(egui::pos2(x, bar.min.y), egui::vec2((w - 2.0).max(2.0), bar.height()));
            let c = match cuts::kind(s) {
                Kind::Views => egui::Color32::from_rgb(70, 95, 150),
                Kind::Orbit => egui::Color32::from_rgb(120, 80, 150),
                Kind::Rides => egui::Color32::from_rgb(60, 125, 95),
            };
            ui.painter().rect_filled(r, 3.0, if k == i { c.gamma_multiply(1.5) } else { c });
            if k == i {
                ui.painter().rect_stroke(r, 3.0, egui::Stroke::new(2.0, egui::Color32::from_rgb(255, 240, 40)), egui::StrokeKind::Inside);
            }
            ui.painter().text(r.center(), egui::Align2::CENTER_CENTER, k + 1, egui::FontId::proportional(12.0), egui::Color32::WHITE);
            if let Some((_, shot, at)) = &playing
                && *shot == k
            {
                let px = r.min.x + r.width() * (at / cuts::seconds(s).max(0.1) as f32).clamp(0.0, 1.0);
                ui.painter().line_segment([egui::pos2(px, r.min.y - 2.0), egui::pos2(px, r.max.y + 2.0)], egui::Stroke::new(2.0, egui::Color32::WHITE));
            }
            if resp.clicked() && resp.interact_pointer_pos().is_some_and(|p| p.x >= x && p.x < x + w) {
                (i, view) = (k, 0);
                look_after = true;
            }
            x += w;
        }
        ui.horizontal(|ui| {
            if ui.add_enabled(now.is_some(), egui::Button::new("+ Shot")).on_hover_text("after this one: what you see now").clicked()
                && let (Some(c), Some(l)) = (now, v["shots"].as_array_mut())
            {
                l.insert((i + 1).min(n), json!({"seconds": 4, "views": [c.view()]}));
                (i, view) = ((i + 1).min(n), 0);
                changed = true;
            }
            if ui.add_enabled(n > 0, egui::Button::new("Twice")).on_hover_text("another like this one after it").clicked()
                && let Some(l) = v["shots"].as_array_mut()
            {
                l.insert(i + 1, l[i].clone());
                i += 1;
                changed = true;
            }
            if ui.add_enabled(i > 0, egui::Button::new("◀")).on_hover_text("earlier").clicked()
                && let Some(l) = v["shots"].as_array_mut()
            {
                l.swap(i, i - 1);
                i -= 1;
                changed = true;
            }
            if ui.add_enabled(i + 1 < n, egui::Button::new("▶")).on_hover_text("later").clicked()
                && let Some(l) = v["shots"].as_array_mut()
            {
                l.swap(i, i + 1);
                i += 1;
                changed = true;
            }
            if ui.add_enabled(n > 1, egui::Button::new("Take out")).on_hover_text("this shot goes").clicked()
                && let Some(l) = v["shots"].as_array_mut()
            {
                l.remove(i);
                i = i.min(l.len() - 1);
                view = 0;
                changed = true;
                look_after = true;
            }
        });

        // ---- the shot picked
        ui.add_space(4.0);
        ui.separator();
        if let Some(mut s) = cuts::shots(&v).get(i).cloned() {
            let is = cuts::kind(&s);
            ui.label(egui::RichText::new(format!("Shot {} of {}: {}", i + 1, cuts::shots(&v).len(), cuts::words(&s, &car_name))).strong());
            let old = s.clone();
            ui.horizontal(|ui| {
                let first = cars.first().map(|c| c.0.clone());
                if ui.selectable_label(is == Kind::Views, "The camera I place").on_hover_text("it stands where you put it; with a second view it moves from one to the other").clicked()
                    && is != Kind::Views
                    && let Some(c) = self.cut_cam(&s, 0, 0.0).or(now)
                {
                    put(&mut s, "orbit", None);
                    put(&mut s, "rides", None);
                    s["views"] = json!([c.view()]);
                }
                if ui.add_enabled(first.is_some() || now.is_some(), egui::Button::selectable(is == Kind::Orbit, "Goes round")).on_hover_text("round a car or a place").clicked() && is != Kind::Orbit {
                    let around = s["rides"].as_str().or(s["watches"].as_str()).map(str::to_string).or(first.clone()).map(|l| json!(l)).or(now.map(|c| json!(c.look.map(round))));
                    for k in ["views", "rides", "watches"] {
                        put(&mut s, k, None);
                    }
                    s["orbit"] = json!({"around": around, "radius": 28, "height": 8, "from": 140, "turn": 80});
                }
                if ui.add_enabled(first.is_some(), egui::Button::selectable(is == Kind::Rides, "Rides on a car")).on_hover_text("it goes where the car goes").clicked()
                    && is != Kind::Rides
                    && let Some(f) = s["orbit"]["around"].as_str().or(s["watches"].as_str()).map(str::to_string).or(first)
                {
                    for k in ["orbit", "watches"] {
                        put(&mut s, k, None);
                    }
                    s["rides"] = json!(f);
                    s["views"] = json!([{"eye": RIDES[0].1, "look": RIDES[0].2}]);
                }
            });
            let is = cuts::kind(&s);
            if s != old {
                view = 0;
                show = self.cut_cam(&s, 0, 0.0);
            }
            let car_box = |ui: &mut egui::Ui, salt: &str, now: Option<&str>, none: Option<&str>| -> Option<Option<String>> {
                let mut picked = None;
                egui::ComboBox::from_id_salt(("cut_car", salt)).selected_text(now.map_or(none.unwrap_or("?").to_string(), car_name)).show_ui(ui, |ui| {
                    if let Some(none) = none
                        && ui.selectable_label(now.is_none(), none).clicked()
                    {
                        picked = Some(None);
                    }
                    for (l, n) in &cars {
                        if ui.selectable_label(now == Some(l), n).clicked() {
                            picked = Some(Some(l.clone()));
                        }
                    }
                });
                picked
            };
            let zoom = |ui: &mut egui::Ui, fov: &mut Value| -> Option<f32> {
                let mut f = fov.as_f64().unwrap_or(60.0) as f32;
                let r = ui.add(egui::Slider::new(&mut f, 15.0..=100.0).show_value(false)).on_hover_text("to the left: closer, as with a long lens. To the right: wider");
                ui.weak(if f < 35.0 { "close" } else if f < 52.0 { "a little closer" } else if f <= 68.0 { "as you drive" } else { "wide" });
                let back = (f - 60.0).abs() > 0.5 && ui.small_button("as you drive").clicked();
                if back {
                    f = 60.0;
                }
                (r.changed() || back).then(|| {
                    *fov = json!((f as f64).round());
                    f.round()
                })
            };
            match is {
                Kind::Views => {
                    let count = s["views"].as_array().map_or(0, Vec::len);
                    view = view.min(count.saturating_sub(1));
                    ui.horizontal_wrapped(|ui| {
                        for k in 0..count {
                            let t = if count == 1 { "Its view".to_string() } else if k == 0 { "From".into() } else if k + 1 == count { "To".into() } else { format!("by {k}") };
                            if ui.selectable_label(k == view, t).on_hover_text("the 3D view shows it").clicked() {
                                view = k;
                                show = self.cut_cam(&s, k, 0.0);
                            }
                        }
                        if count > 1 && ui.small_button("take out").on_hover_text("this view goes: the camera no longer comes by it").clicked()
                            && let Some(l) = s["views"].as_array_mut()
                        {
                            l.remove(view);
                            view = view.min(l.len() - 1);
                        }
                    });
                    ui.horizontal_wrapped(|ui| {
                        if ui.add_enabled(now.is_some(), egui::Button::new("📷 Take what I see now")).on_hover_text("this view becomes your camera's").clicked()
                            && let Some(c) = now
                        {
                            s["views"][view] = c.view();
                        }
                        if ui.add_enabled(now.is_some(), egui::Button::new("📷 Then move to what I see now")).on_hover_text("another view after this one: the camera moves there").clicked()
                            && let (Some(c), Some(l)) = (now, s["views"].as_array_mut())
                        {
                            view = (view + 1).min(l.len());
                            l.insert(view, c.view());
                        }
                    });
                    if count > 1 {
                        weak(ui, "It moves from the first view through each to the last in the shot's time, slowly at both ends.");
                    }
                    ui.horizontal(|ui| {
                        ui.label("keeps its eye on");
                        if let Some(p) = car_box(ui, "watches", s["watches"].as_str(), Some("nothing")) {
                            put(&mut s, "watches", p.map(|l| json!(l)));
                            show = self.cut_cam(&s, view, 0.0);
                        }
                    });
                    ui.horizontal(|ui| {
                        ui.label("zoom");
                        if zoom(ui, &mut s["views"][view]["fov"]).is_some() {
                            show = self.cut_cam(&s, view, 0.0);
                        }
                    });
                }
                Kind::Orbit => {
                    let mut end = 0.0;
                    egui::Grid::new(("cut_orbit", name)).num_columns(2).show(ui, |ui| {
                        ui.label("round");
                        ui.horizontal(|ui| {
                            let place = s["orbit"]["around"].is_array();
                            if let Some(Some(l)) = car_box(ui, "around", s["orbit"]["around"].as_str(), None) {
                                s["orbit"]["around"] = json!(l);
                            }
                            if ui.selectable_label(place, "the place I look at").on_hover_text("the point your camera turns about now").clicked()
                                && let Some(c) = now
                            {
                                s["orbit"]["around"] = json!(c.look.map(round));
                            }
                        });
                        ui.end_row();
                        let o = &mut s["orbit"];
                        for (k, l, usual, lo, hi, unit, tip) in [
                            ("radius", "how far from it", 30.0, 3.0, 5000.0, " ft", ""),
                            ("height", "how high over it", 10.0, -500.0, 3000.0, " ft", ""),
                            ("from", "begins at", 0.0, 0.0, 360.0, "°", "about a car: 0 behind it, 90 on its right, 180 in front of it"),
                            ("turn", "and turns", 90.0, -1440.0, 1440.0, "°", "360: all the way round. Less than 0: the other way"),
                        ] {
                            ui.label(l);
                            let mut x = o[k].as_f64().unwrap_or(usual);
                            let r = ui.add(egui::DragValue::new(&mut x).range(lo..=hi).speed(if unit == "°" { 1.0 } else { 0.5 }).suffix(unit));
                            let r = if tip.is_empty() { r } else { r.on_hover_text(tip) };
                            if r.changed() {
                                o[k] = json!(x.round());
                                end = if k == "turn" { 1.0 } else { 0.0 };
                            }
                            ui.end_row();
                        }
                        ui.label("zoom");
                        ui.horizontal(|ui| zoom(ui, &mut o["fov"]));
                        ui.end_row();
                    });
                    if s["orbit"]["fov"].is_null() || s["orbit"]["fov"] == 60.0 {
                        put(&mut s["orbit"], "fov", None);
                    }
                    if ui.add_enabled(now.is_some(), egui::Button::new("📷 Begin from where I am now")).on_hover_text("how far, how high and from which side: your camera's").clicked()
                        && let (Some(c), Some(m)) = (now, self.cut_middle(&s["orbit"]["around"]))
                    {
                        let (r, h, f) = cuts::orbit_from(&c, m);
                        (s["orbit"]["radius"], s["orbit"]["height"], s["orbit"]["from"]) = (json!(r), json!(h), json!(f));
                    }
                    if s != old {
                        show = self.cut_cam(&s, 0, end);
                    }
                }
                Kind::Rides => {
                    ui.horizontal(|ui| {
                        ui.label("on");
                        if let Some(Some(l)) = car_box(ui, "rides", s["rides"].as_str(), None) {
                            s["rides"] = json!(l);
                        }
                    });
                    ui.horizontal_wrapped(|ui| {
                        for (l, eye, look) in RIDES {
                            let v = json!({"eye": eye, "look": look});
                            let here = Cam::of_view(&s["views"][0]).zip(Cam::of_view(&v)).is_some_and(|(a, b)| a.eye == b.eye && a.look == b.look);
                            if ui.selectable_label(here, l).clicked() && !here {
                                let fov = s["views"][0]["fov"].clone();
                                s["views"] = json!([v]);
                                if !fov.is_null() {
                                    s["views"][0]["fov"] = fov;
                                }
                            }
                        }
                    });
                    if ui.add_enabled(now.is_some(), egui::Button::new("📷 Take what I see now")).on_hover_text("from where your camera is to the car at its start").clicked()
                        && let (Some(c), Some(car)) = (now, s["rides"].as_str().and_then(|l| self.cut_car(l)))
                    {
                        s["views"] = json!([Cam { eye: car.as_seen(c.eye), look: car.as_seen(c.look), fov: c.fov }.view()]);
                    }
                    ui.horizontal(|ui| {
                        ui.label("zoom");
                        zoom(ui, &mut s["views"][0]["fov"]);
                    });
                    if s["views"][0]["fov"].is_null() {
                        put(&mut s["views"][0], "fov", None);
                    }
                    if s != old {
                        show = self.cut_cam(&s, 0, 0.0);
                    }
                }
            }
            for f in s.get_mut("views").and_then(Value::as_array_mut).into_iter().flatten().filter(|f| f["fov"].is_null() || f["fov"] == 60.0) {
                put(f, "fov", None);
            }
            ui.add_space(2.0);
            ui.horizontal(|ui| {
                ui.label("lasts");
                let mut x = cuts::seconds(&s);
                if ui.add(egui::DragValue::new(&mut x).range(0.2..=120.0).speed(0.05).max_decimals(1).suffix(" s")).changed() {
                    s["seconds"] = json!((x * 10.0).round() / 10.0);
                }
                ui.separator();
                ui.label("comes in:");
                how(ui, &mut s, "in");
            });
            ui.horizontal(|ui| {
                ui.label("says");
                let mut t = s["text"].as_str().unwrap_or("").to_string();
                if ui.add(egui::TextEdit::singleline(&mut t).hint_text("a line at the foot of the screen").char_limit(120).desired_width(ui.available_width())).changed() {
                    put(&mut s, "text", (!t.is_empty()).then(|| json!(t)));
                }
            });
            if s != old
                && let Some(l) = v["shots"].as_array_mut()
            {
                l[i] = s;
                changed = true;
            }
        }

        // ---- when, and what after
        ui.add_space(4.0);
        ui.separator();
        let counters: Vec<String> = self.level.edit.proj.as_ref().map(|p| p.own("variables").into_iter().map(|(n, _)| n.clone()).collect()).unwrap_or_default();
        let mut zone = false;
        let start = v["plays"] == "start";
        ui.label(egui::RichText::new("When it plays").strong());
        ui.horizontal(|ui| {
            if ui.radio(start, "as the level starts").on_hover_text("before its first box of text. Once: not on every retry").clicked() && !start {
                v["plays"] = json!("start");
                put(&mut v, "waits", None);
                put(&mut v, "freeze", None);
                changed = true;
            }
            if start {
                let mut on = v["again"] == true;
                if ui.checkbox(&mut on, "on a retry too").changed() {
                    put(&mut v, "again", on.then(|| json!(true)));
                    changed = true;
                }
            }
        });
        ui.horizontal(|ui| {
            let on = v["plays"].is_object();
            if ui.add_enabled(on || !counters.is_empty(), egui::RadioButton::new(on, "when the counter")).on_hover_text("a trigger or a rule counts: a checkpoint passed, a key taken").on_disabled_hover_text("the level has no counter yet: the button below makes a zone, and all it needs").clicked() && !on {
                v["plays"] = json!({"variable": format!("level://variables/{}", counters[0]), "at": 1});
                put(&mut v, "again", None);
                changed = true;
            }
            if on {
                changed |= counter(ui, &mut v["plays"], "at", "is", &counters);
            }
        });
        if ui.button("Make a zone that plays it...").on_hover_text("the ready-made rule: the zone, the trigger and the counter, for this scene").clicked() {
            zone = true;
        }
        ui.add_space(4.0);
        ui.label(egui::RichText::new("While and after").strong());
        let mut on = v["bars"] != false;
        if ui.checkbox(&mut on, "black bars above and below").changed() {
            put(&mut v, "bars", (!on).then(|| json!(false)));
            changed = true;
        }
        if !v["plays"].is_null() && !start {
            let mut on = v["freeze"] != false;
            if ui.checkbox(&mut on, "time stands still").on_hover_text("cars, smoke, all of it; after it everything goes on as fast as it was. Without: the cars brake and stop, and go on from there").changed() {
                put(&mut v, "freeze", (!on).then(|| json!(false)));
                put(&mut v, "waits", None);
                changed = true;
            }
        }
        if v["plays"].is_object() && v["freeze"] == false {
            let mut on = v["waits"] == true;
            if ui.checkbox(&mut on, "the level's triggers wait until it is over").on_hover_text("its clocks always do").changed() {
                put(&mut v, "waits", on.then(|| json!(true)));
                changed = true;
            }
        }
        ui.horizontal(|ui| {
            ui.label("back to the driver it");
            changed |= how(ui, &mut v, "back");
        });
        ui.horizontal(|ui| {
            let mut on = v["then"].is_object();
            if ui.add_enabled(on || !counters.is_empty(), egui::Checkbox::new(&mut on, "then set the counter")).on_hover_text("for a trigger to go on from: a gate that opens, a text, the win").changed() {
                put(&mut v, "then", on.then(|| json!({"variable": format!("level://variables/{}", counters[0]), "set": 1})));
                changed = true;
            }
            if v["then"].is_object() {
                changed |= counter(ui, &mut v["then"], "set", "to", &counters);
            }
        });

        // ---- done
        let picked = (i, view) != (self.level.edit.point, self.level.edit.cut.view);
        if changed {
            let before = self.level.edit.before();
            let Some(p) = self.level.edit.proj.as_mut() else { return };
            if v["plays"] == "start" && p.level["cutscenes"][name]["plays"] != "start" {
                // one of them does
                for (k, o) in p.level["cutscenes"].as_object_mut().into_iter().flatten() {
                    if k != name && o["plays"] == "start" {
                        put(o, "plays", None);
                    }
                }
            }
            p.level["cutscenes"][name] = v;
            self.edited(before);
        }
        if picked || changed {
            (self.level.edit.point, self.level.edit.cut.view) = (i, view);
        }
        if look_after {
            self.cut_look();
        } else if let Some(c) = show {
            self.cut_show(c);
        }
        if stop {
            self.cut_stop();
        }
        if let Some((shot, one)) = play {
            self.cut_play(name, shot, one);
        }
        if zone {
            self.level.edit.rules.sel = Some("cutscene");
            self.level.edit.rules.values = hwvx_browser::rules::defaults(hwvx_browser::rules::rule("cutscene").unwrap(), self.level.edit.proj.as_ref().unwrap());
            self.level.edit.rules.values.insert("scene".into(), json!(name));
            self.level.edit.rules.said.clear();
            self.level.edit.rules.open = true;
        }
    }
}
