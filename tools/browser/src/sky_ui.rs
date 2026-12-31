//! The level's light: its time of day (of a world under the ground, which has no hours, its mood),
//! its weather, and lights of its own. The page is the level's "Time of day and weather"
//! ([`Sel::Sky`]): pictures to click, with a few sliders for the one chosen, seen in the 3D view at
//! once (the game relights the world: src/game/Port_Daylight.c). A light is a thing in the level
//! like a pickup or a start: placed, moved with the gizmo, with a colour and a reach.
//!
//! The pictures are drawn for this (tools/skies/make_cards.py): nothing of the game's.

use crate::Browser;
use crate::level_edit::{AddKind, Sel, round, set_own, vec3};
use eframe::egui;
use serde_json::{Map, Value, json};
use std::collections::HashMap;
use std::path::Path;
use xdlrs::level::{MOODS, TIMES, WEATHERS};

macro_rules! cards {
    ($($n:literal),*) => { [$(($n, include_bytes!(concat!("../assets/sky/", $n, ".jpg")).as_slice())),*] };
}
const CARDS: [(&str, &[u8]); 18] = cards!(
    "own", "dawn", "day", "sunset", "dusk", "night", "powered", "blackout", "alert", "toxic", "meltdown", "neon", "none", "rain", "snow", "blizzard", "sandstorm", "smog"
);

/// Colours to start a light from.
const COLOURS: [(&str, &str); 9] = [
    ("Warm lamp", "#ffb866"),
    ("White lamp", "#fff1d6"),
    ("Cold tube", "#bfe0ff"),
    ("Red alarm", "#ff2818"),
    ("Fire", "#ff7a1e"),
    ("Toxic green", "#7dff3c"),
    ("Blue neon", "#1e8cff"),
    ("Pink neon", "#ff2ec4"),
    ("Violet neon", "#8a3cff"),
];

/// How high over the ground a new light is.
pub(crate) const LIGHT_UP: f32 = 25.0;

#[derive(Default)]
pub struct SkyState {
    pictures: HashMap<&'static str, egui::TextureHandle>,
    said: String,
}

fn picture(jpeg: &[u8]) -> Option<egui::ColorImage> {
    use zune_jpeg::zune_core::{bytestream::ZCursor, colorspace::ColorSpace, options::DecoderOptions};
    let mut d = zune_jpeg::JpegDecoder::new_with_options(ZCursor::new(jpeg), DecoderOptions::default().jpeg_set_out_colorspace(ColorSpace::RGB));
    let px = d.decode().ok()?;
    let (w, h) = d.dimensions()?;
    (px.len() == w * h * 3).then(|| egui::ColorImage::from_rgb([w, h], &px))
}

/// Which of the game's five places a world is of, 1 to 5 (the Underworld), by its archive's name.
pub(crate) fn place(world: &str) -> usize {
    let stem = world.rsplit(['\\', '/']).next().unwrap_or("").to_lowercase();
    let n = stem.chars().find(char::is_ascii_digit).and_then(|c| c.to_digit(10)).unwrap_or(0) as usize;
    if stem.starts_with("bat") {
        // the arenas: Downtown, Turbine City, the Warehouse District, Combustion Caldera, the Sewer Pipe Arena, the docks, Treadwell Plaza, the Underworld's
        return [0, 1, 2, 3, 5, 5, 3, 4, 5].get(n).copied().unwrap_or(0);
    }
    if n <= 5 { n } else { 0 }
}

const PLACES: [&str; 6] = ["this world", "Monument City", "Turbine Sands", "Crankshaft Bay", "Burnout Glacier", "the Underworld"];

/// The weather a place is known for.
fn known_for(place: usize) -> &'static [&'static str] {
    match place {
        1 => &["rain", "snow"],
        2 => &["sandstorm"],
        3 => &["rain", "smog"],
        4 => &["snow", "blizzard"],
        _ => &[],
    }
}

/// A setting that is a name, or an object with that name and more: (the name, the rest).
fn parts(v: &Value, key: &str) -> (String, Map<String, Value>) {
    match v {
        Value::String(s) => (s.clone(), Map::new()),
        Value::Object(o) => {
            let mut o = o.clone();
            let n = o.remove(key).and_then(|v| v.as_str().map(str::to_string)).unwrap_or_default();
            (n, o)
        }
        _ => (String::new(), Map::new()),
    }
}

/// The same, put together again: only a name when there is nothing more to say. None: `none`.
fn joined(name: &str, none: &str, key: &str, rest: Map<String, Value>) -> Option<Value> {
    if name.is_empty() || name == none {
        return None;
    }
    if rest.is_empty() {
        return Some(json!(name));
    }
    let mut o = Map::new();
    o.insert(key.into(), json!(name));
    o.extend(rest);
    Some(Value::Object(o))
}

fn called<'a>(list: &[(&'a str, &'a str)], id: &str) -> Option<&'a str> {
    list.iter().find(|(k, _)| *k == id).map(|(_, n)| *n)
}

/// "Night, rain": what the level's light is, in the outline.
pub(crate) fn words(level: &Value) -> String {
    let (t, _) = parts(&level["daylight"], "time");
    let (w, _) = parts(&level["weather"], "kind");
    let t = called(&TIMES, &t).or(called(&MOODS, &t));
    let w = called(&WEATHERS, &w);
    match (t, w) {
        (Some(t), Some(w)) => format!("{t}, {}", w.to_lowercase()),
        (Some(t), None) => t.to_string(),
        (None, Some(w)) => w.to_string(),
        (None, None) => "original".into(),
    }
}

pub(crate) fn colour_of(v: &Value) -> [u8; 3] {
    let s = v["color"].as_str().unwrap_or("#ffd9a0");
    let n = u32::from_str_radix(s.trim_start_matches('#'), 16).unwrap_or(0xffd9a0);
    [(n >> 16) as u8, (n >> 8) as u8, n as u8]
}

/// A light's mark in the view: its colour, never too dark to be seen.
/// A record's `color`: a picker, and a row of usual ones. `usual`: what it is without the member.
pub(crate) fn swatches(ui: &mut egui::Ui, v: &mut Value, usual: &str) -> bool {
    let mut changed = false;
    let mut rgb = colour_of(&json!({"color": v["color"].as_str().unwrap_or(usual)}));
    ui.horizontal(|ui| {
        if ui.color_edit_button_srgb(&mut rgb).changed() {
            v["color"] = json!(format!("#{:02x}{:02x}{:02x}", rgb[0], rgb[1], rgb[2]));
            changed = true;
        }
        for (n, hex) in COLOURS {
            let [r, g, b] = colour_of(&json!({"color": hex}));
            let (rect, resp) = ui.allocate_exact_size(egui::vec2(15.0, 15.0), egui::Sense::click());
            ui.painter().rect_filled(rect, 3.0, egui::Color32::from_rgb(r, g, b));
            if resp.hovered() {
                ui.painter().rect_stroke(rect, 3.0, egui::Stroke::new(1.5, egui::Color32::WHITE), egui::StrokeKind::Outside);
            }
            if resp.on_hover_text(n).clicked() {
                v["color"] = json!(hex);
                changed = true;
            }
        }
    });
    changed
}

pub(crate) fn mark_colour(v: &Value) -> [u8; 3] {
    colour_of(v).map(|c| c.max(60))
}

/// A slider of a setting that isn't written while it has its usual value. True: changed.
fn slider(ui: &mut egui::Ui, rest: &mut Map<String, Value>, key: &str, label: &str, tip: &str, range: std::ops::RangeInclusive<f64>, usual: f64, percent: bool) -> bool {
    let mut x = rest.get(key).and_then(Value::as_f64).unwrap_or(usual);
    let k = if percent { 100.0 } else { 1.0 };
    let mut shown = x * k;
    ui.label(label).on_hover_text(tip);
    let r = ui.horizontal(|ui| {
        ui.spacing_mut().slider_width = 130.0;
        let mut c = ui.add(egui::Slider::new(&mut shown, range.start() * k..=range.end() * k).step_by(1.0).suffix(if percent { "%" } else { "°" })).on_hover_text(tip).changed();
        if (x - usual).abs() > 0.004 && ui.small_button("↶").on_hover_text("as usual").clicked() {
            shown = usual * k;
            c = true;
        }
        c
    });
    ui.end_row();
    if r.inner {
        x = (shown / k * 100.0).round() / 100.0;
        if (x - usual).abs() < 0.004 {
            rest.remove(key);
        } else {
            rest.insert(key.into(), json!(x));
        }
    }
    r.inner
}

impl SkyState {
    fn picture(&mut self, ctx: &egui::Context, id: &str) -> Option<egui::TextureHandle> {
        let (k, jpeg) = CARDS.iter().find(|(k, _)| *k == id)?;
        if !self.pictures.contains_key(k) {
            self.pictures.insert(k, ctx.load_texture(format!("sky_{k}"), picture(jpeg)?, egui::TextureOptions::LINEAR));
        }
        self.pictures.get(k).cloned()
    }

    /// Pictures to choose one of. The one clicked.
    fn choose(&mut self, ui: &mut egui::Ui, list: &[(&str, &str)], now: &str) -> Option<String> {
        const SIZE: egui::Vec2 = egui::vec2(100.0, 56.0);
        let mut got = None;
        ui.horizontal_wrapped(|ui| {
            ui.spacing_mut().item_spacing = egui::vec2(6.0, 6.0);
            for (id, name) in list {
                let on = *id == now;
                let (rect, r) = ui.allocate_exact_size(SIZE + egui::vec2(0.0, 18.0), egui::Sense::click());
                r.widget_info(|| egui::WidgetInfo::selected(egui::Role::RadioButton, true, on, *name));
                let pic = egui::Rect::from_min_size(rect.min, SIZE);
                if let Some(t) = self.picture(ui.ctx(), id) {
                    egui::Image::new(&t).corner_radius(5.0).paint_at(ui, pic);
                }
                let line = if on { ui.visuals().selection.bg_fill } else if r.hovered() { ui.visuals().weak_text_color() } else { egui::Color32::TRANSPARENT };
                let p = ui.painter();
                p.rect_stroke(pic, 5.0, egui::Stroke::new(if on { 3.0 } else { 2.0 }, line), egui::StrokeKind::Inside);
                let c = if on { ui.visuals().strong_text_color() } else { ui.visuals().text_color() };
                p.text(egui::pos2(rect.center().x, pic.max.y + 9.0), egui::Align2::CENTER_CENTER, *name, egui::FontId::proportional(12.0), c);
                if r.clicked() && !on {
                    got = Some(id.to_string());
                }
            }
        });
        got
    }
}

impl Browser {
    /// Whether the level's world has a sky: as the game says when it is on show, else by its name.
    fn level_has_sky(&self) -> bool {
        if let (true, Some(b)) = (self.shows_level_world(), self.world.status["sky"].as_bool()) {
            return b;
        }
        place(self.level.edit.proj.as_ref().and_then(|p| p.level["world"].as_str()).unwrap_or("")) != 5
    }

    pub(crate) fn inspect_sky(&mut self, ui: &mut egui::Ui) {
        ui.heading("Time of day and weather");
        let errs: Vec<_> = self.level.edit.errors.iter().filter(|e| e.file == "level.jsonc" && (e.path.starts_with("daylight") || e.path.starts_with("weather"))).cloned().collect();
        Self::show_errors(ui, &errs);
        let sky = self.level_has_sky();
        let shown = self.shows_level_world();
        let Some(level) = self.level.edit.proj.as_ref().map(|p| p.level.clone()) else { return };
        let at = if sky { place(level["world"].as_str().unwrap_or("")) } else { 5 };
        let (mut time, mut day) = parts(&level["daylight"], "time");
        let (mut kind, mut weather) = parts(&level["weather"], "kind");
        if time.is_empty() {
            time = "own".into();
        }
        if kind.is_empty() {
            kind = "none".into();
        }
        let mut changed = false;
        if !shown {
            ui.label(egui::RichText::new("Open the level's world in the 3D view to see it there.").small().weak());
        } else if !self.level.edit.preview {
            ui.label(egui::RichText::new("Live preview is off: the 3D view doesn't follow.").small().weak());
        }

        // ---- the hour, or the mood
        ui.add_space(4.0);
        let list = if sky { &TIMES[..] } else { &MOODS[..] };
        ui.strong(if sky { "Time of day" } else { "Mood" });
        if !sky {
            ui.add(egui::Label::new(egui::RichText::new("There are no hours under the ground. This is what is lit down there instead, and by what.").small().weak()).wrap());
        }
        let mut cards = vec![("own", "Original")];
        cards.extend_from_slice(list);
        if let Some(t) = self.level.edit.sky.choose(ui, &cards, &time) {
            if t == "own" {
                day.clear();
            }
            time = t;
            changed = true;
        }
        let fits = list.iter().any(|(k, _)| *k == time);
        if time != "own" && !fits {
            let n = called(&TIMES, &time).or(called(&MOODS, &time)).unwrap_or(&time);
            let why = if sky { "is for worlds under the ground" } else { "needs a sky" };
            ui.colored_label(egui::Color32::from_rgb(255, 180, 60), format!("{n} {why}: it changes nothing here."));
        }
        if fits {
            egui::Grid::new("daylight").num_columns(2).show(ui, |ui| {
                changed |= slider(ui, &mut day, "brightness", "Brightness", "of its light, not of the lamps", 0.3..=2.0, 1.0, true);
                changed |= slider(ui, &mut day, "haze", "Haze", "how near the fog comes; 0: none", 0.0..=4.0, 1.0, true);
                if sky {
                    changed |= slider(ui, &mut day, "turn", "Turn the sky", "the sun and the clouds, turned about the world", -180.0..=180.0, 0.0, false);
                }
            });
            if sky {
                changed |= self.own_sky(ui, &mut day);
            }
        }

        // ---- the weather
        ui.add_space(8.0);
        ui.strong("Weather");
        if sky {
            let known = known_for(at);
            let of = |yes: bool| WEATHERS.iter().filter(move |(k, _)| known.contains(k) == yes).copied();
            let mut cards = vec![("none", "None")];
            cards.extend(of(true));
            if known.is_empty() {
                cards.extend(of(false));
            }
            let mut got = self.level.edit.sky.choose(ui, &cards, &kind);
            if !known.is_empty() {
                ui.label(egui::RichText::new(format!("Less usual in {}:", PLACES[at])).small().weak());
                let more: Vec<_> = of(false).collect();
                got = got.or(self.level.edit.sky.choose(ui, &more, &kind));
            }
            if let Some(k) = got {
                if k == "none" {
                    weather.clear();
                }
                kind = k;
                changed = true;
            }
            if kind != "none" {
                egui::Grid::new("weather").num_columns(2).show(ui, |ui| {
                    changed |= slider(ui, &mut weather, "strength", "How much", "of it falls or blows", 0.2..=2.0, 1.0, true);
                    if kind != "smog" {
                        changed |= slider(ui, &mut weather, "from", "Wind from", "where it comes from, in the world", 0.0..=360.0, 250.0, false);
                    }
                });
                ui.add(egui::Label::new(egui::RichText::new("It is seen and heard. The cars hold the road as ever. It stays out of tunnels and off anything with a roof.").small().weak()).wrap());
            }
        } else {
            ui.label(egui::RichText::new("None reaches down here.").weak());
        }

        // ---- lights
        ui.add_space(8.0);
        ui.strong("Lights");
        let n = level["lights"].as_object().map_or(0, Map::len);
        let mut add = false;
        ui.horizontal(|ui| {
            add = ui.add_enabled(shown, egui::Button::new("+ Light, here")).on_hover_text("a light of the level's own over the ground the camera looks at: it lights the road, the walls and the cars").clicked();
            if n > 0 {
                ui.label(egui::RichText::new(format!("{n} in the level (the list's Lights)")).small().weak());
            }
        });
        ui.add(egui::Label::new(egui::RichText::new("Where it is dark, the cars turn their own lamps on by themselves and the world's lamps glow (the game's Advanced graphics: Car Lights).").small().weak()).wrap());

        if changed {
            let before = self.level.edit.before();
            let Some(p) = self.level.edit.proj.as_mut() else { return };
            for (k, v) in [("daylight", joined(&time, "own", "time", day)), ("weather", joined(&kind, "none", "kind", weather))] {
                match v {
                    Some(v) => p.level[k] = v,
                    None => {
                        if let Some(o) = p.level.as_object_mut() {
                            o.remove(k);
                        }
                    }
                }
            }
            self.edited(before);
        }
        if add {
            self.add_placed(AddKind::Light);
        }
    }

    /// A sky of the level's own: a picture in its folder. True: taken out.
    fn own_sky(&mut self, ui: &mut egui::Ui, day: &mut Map<String, Value>) -> bool {
        let mut changed = false;
        ui.horizontal(|ui| {
            ui.label("Own sky");
            let now = day.get("sky").and_then(Value::as_str).map(str::to_string);
            if let Some(f) = &now {
                ui.monospace(f.rsplit('/').next().unwrap_or(f));
                if ui.small_button("Take out").on_hover_text("this time's own sky again").clicked() {
                    day.remove("sky");
                    changed = true;
                }
            }
            if ui.small_button(if now.is_some() { "Another..." } else { "Choose a picture..." }).on_hover_text("a PNG or JPEG all the way round, twice as wide as high (or only from the horizon up), the sun in the middle").clicked() {
                self.level.edit.sky.said.clear();
                self.ask_then(|| hwvx_browser::data_dir::choose_files_for("A picture for the sky"), |b, r| match r {
                    Ok(v) => {
                        if let Some(p) = v.first() {
                            b.bring_own_sky(p);
                        }
                    }
                    Err(e) => b.toast(e, true),
                });
            }
        });
        if !self.level.edit.sky.said.is_empty() {
            ui.colored_label(egui::Color32::LIGHT_RED, &self.level.edit.sky.said);
        }
        changed
    }

    /// The picture chosen, copied into the level's folder and put on as its sky.
    fn bring_own_sky(&mut self, from: &Path) {
        let before = self.level.edit.before();
        let Some(p) = self.level.edit.proj.as_mut() else { return };
        match copy_sky(from, &p.dir) {
            Err(e) => self.level.edit.sky.said = e,
            Ok(f) => {
                let (time, mut day) = parts(&p.level["daylight"], "time");
                day.insert("sky".into(), json!(f));
                if let Some(v) = joined(if time.is_empty() { "day" } else { &time }, "own", "time", day) {
                    p.level["daylight"] = v;
                    self.edited(before);
                }
            }
        }
    }

    // ---- a light -------------------------------------------------------------------------------

    pub(crate) fn inspect_light(&mut self, ui: &mut egui::Ui, name: &str) {
        let errs = self.errors_for("level.jsonc", &format!("lights/{name}"));
        Self::show_errors(ui, &errs);
        let Some(mut v) = self.level.edit.proj.as_ref().map(|p| p.level["lights"][name].clone()) else { return };
        let mut copy = false;
        ui.horizontal(|ui| {
            if ui.button("Over the ground").on_hover_text(format!("{LIGHT_UP:.0} units above what is under it")).clicked() {
                self.snap_down();
            }
            copy = ui.button("Copy beside it").on_hover_text("another one like it, to its side").clicked();
        });
        ui.add(egui::Label::new(egui::RichText::new("drag an axis of the gizmo, or Ctrl/Cmd + drag over the ground, to move it").small().weak()).wrap());
        let mut changed = false;
        egui::Grid::new(("own_light", name)).num_columns(2).show(ui, |ui| {
            let mut c = vec3(&v["pos"]).unwrap_or([0.0; 3]);
            ui.label("pos");
            let mut moved = false;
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
            ui.label("colour");
            changed |= swatches(ui, &mut v, "#ffb866");
            ui.end_row();
            ui.label("reach");
            let mut x = v["reach"].as_f64().unwrap_or(160.0);
            if ui.add(egui::Slider::new(&mut x, 20.0..=1000.0).logarithmic(true).step_by(1.0)).on_hover_text("how far it shines (a car is about 20 long)").changed() {
                v["reach"] = json!(x.round() as i64);
                changed = true;
            }
            ui.end_row();
            ui.label("strength");
            let mut x = v["strength"].as_f64().unwrap_or(1.0) * 100.0;
            if ui.add(egui::Slider::new(&mut x, 0.0..=400.0).step_by(1.0).suffix("%")).changed() {
                v["strength"] = json!((x.round()) / 100.0);
                changed = true;
            }
            ui.end_row();
            ui.label("glow");
            let mut g = v["glow"].as_bool().unwrap_or(true);
            if ui.checkbox(&mut g, "seen where it is").on_hover_text("a glow in the air, as a lamp has; without it only what it lights is seen").changed() {
                v["glow"] = json!(g);
                changed = true;
            }
            ui.end_row();
        });
        ui.add(egui::Label::new(egui::RichText::new("It shines on the corners of the world's own shapes, so on a wide flat place without any it shows less than by a wall or on a track.").small().weak()).wrap());
        if changed {
            let before = self.level.edit.before();
            let Some(p) = self.level.edit.proj.as_mut() else { return };
            p.level["lights"][name] = v.clone();
            self.edited(before);
        }
        if copy {
            let yaw = self.camera["yaw"].as_f64().unwrap_or(0.0).to_radians() as f32;
            let c = vec3(&v["pos"]).unwrap_or([0.0; 3]);
            let by = (v["reach"].as_f64().unwrap_or(160.0) * 0.6) as f32;
            v["pos"] = json!([round(c[0] + yaw.cos() * by), round(c[1]), round(c[2] - yaw.sin() * by)]);
            let Some(p) = self.level.edit.proj.as_mut() else { return };
            let before = p.snapshot();
            let n = p.free_name("lights", "light");
            set_own(p, "lights", &n, v);
            self.edited(before);
            self.edit_select(Sel::Own("lights".into(), n));
        }
    }
}

/// `from`, a PNG or JPEG, into a level's folder as sky/NAME: its path there.
fn copy_sky(from: &Path, dir: &Path) -> Result<String, String> {
    let ext = from.extension().and_then(|e| e.to_str()).unwrap_or("").to_lowercase();
    if !matches!(ext.as_str(), "png" | "jpg" | "jpeg") {
        return Err("a sky is a PNG or JPEG picture".into());
    }
    let stem: String = from.file_stem().unwrap_or_default().to_string_lossy().chars().map(|c| if c.is_ascii_alphanumeric() || c == '-' { c } else { '_' }).take(40).collect();
    let stem = if stem.starts_with(|c: char| c.is_ascii_alphanumeric()) { stem } else { format!("sky{stem}") };
    let f = format!("sky/{stem}.{ext}");
    let to = dir.join(&f);
    if hwvx_browser::resources::canonical(from) != hwvx_browser::resources::canonical(&to) {
        std::fs::create_dir_all(dir.join("sky")).map_err(|e| format!("{}: {e}", dir.join("sky").display()))?;
        std::fs::copy(from, &to).map_err(|e| format!("{}: {e}", from.display()))?;
    }
    Ok(f)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn every_card_has_its_picture() {
        for (k, jpeg) in CARDS {
            let i = picture(jpeg).unwrap_or_else(|| panic!("{k}"));
            assert_eq!(i.size, [240, 135], "{k}");
        }
        for (k, _) in TIMES.iter().chain(&MOODS).chain(&WEATHERS) {
            assert!(CARDS.iter().any(|(c, _)| c == k), "{k}");
        }
    }

    #[test]
    fn settings_apart_and_together() {
        let v = json!({"time": "night", "haze": 2.0});
        let (n, rest) = parts(&v, "time");
        assert_eq!((n.as_str(), rest.len()), ("night", 1));
        assert_eq!(joined(&n, "own", "time", rest), Some(v));
        assert_eq!(joined("night", "own", "time", Map::new()), Some(json!("night")));
        assert_eq!(joined("own", "own", "time", Map::new()), None);
        assert_eq!(words(&json!({"daylight": "night", "weather": {"kind": "rain", "strength": 2}})), "Night, rain");
        assert_eq!(words(&json!({})), "original");
    }

    #[test]
    fn worlds_and_their_places() {
        for (w, n) in [("worlds_\\sp_\\joyride_\\world1", 1), ("worlds_\\sp_\\chal1_\\ch5_l2", 5), ("bat6_l6", 3), ("bat4_l1", 5), ("race1l2", 1), ("world5l1", 5), ("odd", 0)] {
            assert_eq!(place(w), n, "{w}");
        }
    }

    #[test]
    fn a_sky_into_the_level() {
        let d = std::env::temp_dir().join(format!("hwvx-sky-{}", std::process::id()));
        std::fs::create_dir_all(d.join("level")).unwrap();
        std::fs::write(d.join("My Sky (2).JPG"), b"x").unwrap();
        assert_eq!(copy_sky(&d.join("My Sky (2).JPG"), &d.join("level")).unwrap(), "sky/My_Sky__2_.jpg");
        assert!(d.join("level/sky/My_Sky__2_.jpg").is_file());
        assert!(copy_sky(&d.join("x.txt"), &d.join("level")).is_err());
        let _ = std::fs::remove_dir_all(d);
    }
}
