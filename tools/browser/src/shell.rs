//! The window around everything: the sections down the left ([`Page`]), the start page, the
//! status bar, short messages with Undo ([`Browser::toast`]), the shortcuts sheet (F1), the look,
//! and what keeps work safe: the hidden game brought back by itself when it stops
//! ([`Browser::viewer_lost`]), copies of an unsaved level ([`Browser::keep_copy`]) and a log
//! of a crash ([`crash_log`]).

use crate::{Browser, Pending, View};
use eframe::egui::{self, Color32, RichText};
use hwvx_browser::install::{self, Undo};
use serde_json::{Value, json};
use std::path::{Path, PathBuf};
use std::time::{Duration, Instant};

#[derive(Clone, Copy, PartialEq, Eq, Debug, Default)]
pub(crate) enum Page {
    #[default]
    Home,
    Game,
    Cars,
    Worlds,
    Level,
    Mods,
    Media,
    Files,
}

impl Page {
    pub const ALL: [Page; 8] = [Page::Home, Page::Game, Page::Cars, Page::Worlds, Page::Level, Page::Mods, Page::Media, Page::Files];
    pub fn label(self) -> &'static str {
        match self {
            Page::Home => "Home",
            Page::Game => "My game",
            Page::Cars => "Cars",
            Page::Worlds => "Worlds",
            Page::Level => "Level editor",
            Page::Mods => "Mods",
            Page::Media => "Music & movies",
            Page::Files => "Game files",
        }
    }
    fn icon(self) -> &'static str {
        match self {
            Page::Home => "🏠",
            Page::Game => "🎮",
            Page::Cars => "🚗",
            Page::Worlds => "🌐",
            Page::Level => "✏",
            Page::Mods => "📦",
            Page::Media => "🎵",
            Page::Files => "🗄",
        }
    }
    fn tip(self) -> &'static str {
        match self {
            Page::Home => "start here: open, make, or drop something",
            Page::Game => "everything you have added to the game: skins, levels, sounds, mods",
            Page::Cars => "look at a car, repaint it, give it skins and engine sounds",
            Page::Worlds => "fly around any level of the game",
            Page::Level => "place pickups, triggers and rivals, and test drive it",
            Page::Mods => "new cars, weapons, tracks, sounds and music in one package",
            Page::Media => "every song, sound and movie of the game",
            Page::Files => "the game's data as it is, for looking under the hood",
        }
    }
    /// Has the 3D view in its middle?
    pub fn has_view(self) -> bool {
        !matches!(self, Page::Home | Page::Game)
    }
}

// ---- the look ----------------------------------------------------------------------------------

pub(crate) const ACCENT: Color32 = Color32::from_rgb(0xFF, 0x7A, 0x1F);
pub(crate) const GOOD: Color32 = Color32::from_rgb(0x5F, 0xCB, 0x8B);
pub(crate) const BAD: Color32 = Color32::from_rgb(0xFF, 0x7C, 0x70);
pub(crate) const WARN: Color32 = Color32::from_rgb(0xF2, 0xC1, 0x4E);
const BACK: Color32 = Color32::from_rgb(0x14, 0x16, 0x1B);
const PANEL: Color32 = Color32::from_rgb(0x1B, 0x1E, 0x25);
const CARD: Color32 = Color32::from_rgb(0x24, 0x28, 0x31);
const LINE: Color32 = Color32::from_rgb(0x33, 0x38, 0x44);

pub(crate) fn look(ctx: &egui::Context) {
    ctx.set_theme(egui::Theme::Dark);
    // The arrows and dots on some buttons are only in egui's code font: without it last in line they depend on the
    // computer's own fonts, and came out as empty boxes where those lack them.
    let mut fonts = egui::FontDefinitions::default();
    if fonts.font_data.contains_key("Hack") {
        fonts.families.entry(egui::FontFamily::Proportional).or_default().push("Hack".into());
        ctx.set_fonts(fonts);
    }
    ctx.all_styles_mut(|s| {
        use egui::{FontFamily, FontId, TextStyle};
        s.text_styles = [
            (TextStyle::Small, FontId::new(11.5, FontFamily::Proportional)),
            (TextStyle::Body, FontId::new(14.0, FontFamily::Proportional)),
            (TextStyle::Button, FontId::new(14.0, FontFamily::Proportional)),
            (TextStyle::Heading, FontId::new(21.0, FontFamily::Proportional)),
            (TextStyle::Monospace, FontId::new(12.5, FontFamily::Monospace)),
        ]
        .into();
        s.spacing.item_spacing = egui::vec2(8.0, 6.0);
        s.spacing.button_padding = egui::vec2(9.0, 4.0);
        s.spacing.interact_size.y = 24.0;
        s.spacing.scroll = egui::style::ScrollStyle::thin();
        let v = &mut s.visuals;
        v.panel_fill = PANEL;
        v.window_fill = CARD;
        v.extreme_bg_color = Color32::from_rgb(0x10, 0x12, 0x16);
        v.faint_bg_color = Color32::from_rgb(0x20, 0x24, 0x2C);
        v.window_stroke = egui::Stroke::new(1.0, LINE);
        v.selection.bg_fill = Color32::from_rgb(0x8A, 0x3F, 0x0C);
        v.selection.stroke = egui::Stroke::new(1.0, Color32::from_rgb(0xFF, 0xE3, 0xCF));
        v.hyperlink_color = Color32::from_rgb(0xFF, 0xA2, 0x5E);
        v.widgets.noninteractive.bg_stroke = egui::Stroke::new(1.0, LINE);
        v.widgets.noninteractive.fg_stroke.color = Color32::from_rgb(0xCF, 0xD4, 0xDD);
        v.widgets.inactive.weak_bg_fill = Color32::from_rgb(0x2D, 0x32, 0x3D);
        v.widgets.inactive.bg_fill = Color32::from_rgb(0x2D, 0x32, 0x3D);
        v.widgets.inactive.fg_stroke.color = Color32::from_rgb(0xDD, 0xE1, 0xE8);
        v.widgets.hovered.weak_bg_fill = Color32::from_rgb(0x3A, 0x40, 0x4E);
        v.widgets.hovered.bg_fill = Color32::from_rgb(0x3A, 0x40, 0x4E);
        for w in [&mut v.widgets.noninteractive, &mut v.widgets.inactive, &mut v.widgets.hovered, &mut v.widgets.active, &mut v.widgets.open] {
            w.corner_radius = 6.into();
        }
    });
}

/// A box with something in it, on a page.
pub(crate) fn card(ui: &mut egui::Ui, add: impl FnOnce(&mut egui::Ui)) {
    egui::Frame::new().fill(CARD).stroke(egui::Stroke::new(1.0, LINE)).corner_radius(8).inner_margin(12).show(ui, add);
}

/// The button of a page's one main thing.
pub(crate) fn main_button(text: impl Into<String>) -> egui::Button<'static> {
    egui::Button::new(RichText::new(text.into()).strong().color(Color32::from_rgb(0x20, 0x0E, 0x02))).fill(ACCENT)
}

pub(crate) fn weak(ui: &mut egui::Ui, s: impl Into<String>) -> egui::Response {
    ui.label(RichText::new(s.into()).weak())
}

// ---- state -------------------------------------------------------------------------------------

pub(crate) struct Toast {
    text: String,
    error: bool,
    undo: Option<u64>,
    at: Instant,
    /// the pointer is over it: it stays
    over: bool,
}

/// What was open when the game behind the 3D view stopped, to open again.
#[derive(Clone, Default)]
struct Resume {
    world: Option<String>,
    pack: Option<(String, String, u64)>,
}

pub(crate) struct Shell {
    /// what the game last played says of its version, and when that was read
    pub version_read: Option<Instant>,
    pub version_played: Option<hwvx_browser::versions::Mismatch>,
    pub page: Page,
    /// the tree of the pack's objects and their fields, on every page with a 3D view
    pub technical: bool,
    keys: bool,
    toasts: Vec<Toast>,
    /// (level or mod, its folder, its name), the last opened first
    pub recent: Vec<(bool, PathBuf, String)>,
    settings: PathBuf,
    /// where dropped files go: the player's game, or a folder that ships with a build
    pub own_dir: Option<PathBuf>,
    pub ship_dir: PathBuf,
    pub ship: bool,
    /// the paint program (None: the system's)
    pub paint: Option<PathBuf>,
    // the game brought back
    lost: Vec<Instant>,
    resume: Option<Resume>,
    /// the 3D view told to draw nothing (`hold`): a test drive is running, or the window is minimized
    held: bool,
    // an unsaved level's copy
    copied: (u64, Instant),
    copying: Option<std::thread::JoinHandle<()>>,
    /// a copy left by a session that didn't end well: (its folder, the project's folder, when)
    pub left: Option<(PathBuf, PathBuf, String)>,
    pub closing: bool,
    /// close at the next frame: said yes to
    pub close_now: bool,
}

const COPY_EVERY: Duration = Duration::from_secs(15);

impl Shell {
    pub fn new(pref: &Path, game: &Path, into: Option<PathBuf>) -> Shell {
        let settings = pref.join("editor.json");
        let v: Value = std::fs::read(&settings).ok().and_then(|b| serde_json::from_slice(&b).ok()).unwrap_or(Value::Null);
        let recent = v["recent"]
            .as_array()
            .into_iter()
            .flatten()
            .filter_map(|r| Some((r["mod"].as_bool()?, PathBuf::from(r["path"].as_str()?), r["name"].as_str()?.to_string())))
            .filter(|r| r.1.is_dir())
            .collect();
        let copy = pref.join("unsaved");
        let left = std::fs::read_to_string(copy.join("from.txt")).ok().filter(|_| copy.join("level.jsonc").is_file()).and_then(|t| {
            let mut l = t.lines();
            Some((copy.clone(), PathBuf::from(l.next()?), l.next().unwrap_or("").to_string()))
        });
        let ship_dir = v["ship_dir"].as_str().map(PathBuf::from).unwrap_or_else(|| game.parent().unwrap_or(Path::new(".")).join("extras"));
        Shell {
            page: Page::Home,
            technical: v["technical"] == true,
            version_read: None,
            version_played: None,
            keys: false,
            toasts: vec![],
            recent,
            settings,
            paint: v["paint"].as_str().map(PathBuf::from).filter(|p| p.exists()),
            ship: v["ship"] == true && into.is_none(),
            own_dir: into.or_else(hwvx_browser::data_dir::game_pref),
            ship_dir,
            lost: vec![],
            resume: None,
            held: false,
            copied: (0, Instant::now()),
            copying: None,
            left,
            closing: false,
            close_now: false,
        }
    }

    pub fn save(&self) {
        let recent: Vec<Value> = self.recent.iter().take(12).map(|(m, p, n)| json!({"mod": m, "path": p, "name": n})).collect();
        let v = json!({"technical": self.technical, "ship": self.ship, "ship_dir": self.ship_dir, "paint": self.paint, "recent": recent});
        if let Some(d) = self.settings.parent() {
            let _ = std::fs::create_dir_all(d);
        }
        let _ = std::fs::write(&self.settings, serde_json::to_vec_pretty(&v).unwrap_or_default());
    }

    /// The folder dropped files go into.
    pub fn root(&self) -> Option<PathBuf> {
        if self.ship { Some(self.ship_dir.clone()) } else { self.own_dir.clone() }
    }

    pub fn toggle_keys(&mut self) {
        self.keys = !self.keys;
    }

    pub fn root_name(&self) -> &'static str {
        if self.ship { "the build" } else { "My game" }
    }
}

/// What draws the window: "opengl", or none for what the system has newest (window.txt; set by itself
/// when the newest failed, or in View).
pub(crate) fn window_drawing(pref: &Path) -> Option<String> {
    std::fs::read_to_string(pref.join("window.txt")).ok().map(|s| s.trim().to_string())
}

pub(crate) fn set_window_drawing(pref: &Path, with: &str) {
    let _ = std::fs::create_dir_all(pref);
    let _ = std::fs::write(pref.join("window.txt"), with);
}

pub(crate) fn write_log(pref: &Path, what: &str) {
    use std::io::Write;
    let _ = std::fs::create_dir_all(pref);
    if let Ok(mut f) = std::fs::OpenOptions::new().create(true).append(true).open(pref.join("editor-crash.log")) {
        let _ = writeln!(f, "{} HWVX Editor {}: {what}\n", now(), env!("CARGO_PKG_VERSION"));
    }
}

/// `editor-crash.log` in the editor's folder: what went wrong, for a report. The message still
/// goes to the console.
pub(crate) fn crash_log(pref: PathBuf) {
    let before = std::panic::take_hook();
    std::panic::set_hook(Box::new(move |info| {
        write_log(&pref, &format!("{info}\n{}", std::backtrace::Backtrace::force_capture()));
        before(info);
    }));
}

fn now() -> String {
    let s = std::time::SystemTime::now().duration_since(std::time::UNIX_EPOCH).map(|d| d.as_secs()).unwrap_or(0);
    let (d, t) = ((s / 86400) as i64, s % 86400);
    // the civil date of a day number (Howard Hinnant's days_from_civil, the other way)
    let z = d + 719468;
    let era = z.div_euclid(146097);
    let doe = z.rem_euclid(146097);
    let yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    let doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    let mp = (5 * doy + 2) / 153;
    let (day, month) = (doy - (153 * mp + 2) / 5 + 1, if mp < 10 { mp + 3 } else { mp - 9 });
    let year = yoe + era * 400 + (month <= 2) as i64;
    format!("{year}-{month:02}-{day:02} {:02}:{:02} UTC", t / 3600, t / 60 % 60)
}

impl Browser {
    /// The editor's own folder (its settings, logs and copies).
    pub(crate) fn pref_dir(&self) -> PathBuf {
        self.args.pref.clone().unwrap_or_else(hwvx_browser::resources::default_pref)
    }

    /// Goes to a page. Every way there is through here: the panels go by the tabs' own flags.
    pub(crate) fn go(&mut self, p: Page) {
        self.shell.page = p;
        self.level.tab = p == Page::Level;
        self.content.tab = p == Page::Mods;
        self.movies.tab = p == Page::Media;
        self.world.tab_worlds = p == Page::Worlds;
        if matches!(p, Page::Cars | Page::Worlds | Page::Level | Page::Files) {
            self.media.view = View::Scene;
        }
        match p {
            Page::Cars => self.cars_shown(),
            Page::Level => self.level_world(),
            // (the movies' own list is a click away)
            Page::Media if self.movies.open.is_none() => {
                self.movies.audio_tab = true;
                self.media.view = View::Audio;
            }
            _ => {}
        }
    }

    // ---- messages ----------------------------------------------------------------------------

    pub(crate) fn toast(&mut self, text: impl Into<String>, error: bool) {
        self.shell.toasts.push(Toast { text: text.into(), error, undo: None, at: Instant::now(), over: false });
        if self.shell.toasts.len() > 5 {
            self.shell.toasts.remove(0);
        }
    }

    /// Something was done to the game's folder: said, with a way back.
    pub(crate) fn toast_done(&mut self, u: Undo) {
        let text = u.what.clone();
        let id = self.mine.keep_undo(u);
        self.toast(text, false);
        if let Some(t) = self.shell.toasts.last_mut() {
            t.undo = id;
        }
    }

    pub(crate) fn toasts(&mut self, ctx: &egui::Context) {
        let mut undo = None;
        let mut shut = None;
        self.shell.toasts.retain(|t| t.over || t.at.elapsed() < Duration::from_secs(if t.error || t.undo.is_some() { 14 } else { 6 }));
        if self.shell.toasts.is_empty() {
            return;
        }
        ctx.request_repaint_after(Duration::from_millis(500));
        egui::Area::new(egui::Id::unique("toasts")).order(egui::Order::Foreground).anchor(egui::Align2::RIGHT_BOTTOM, [-14.0, -40.0]).show(ctx, |ui| {
            for (i, t) in self.shell.toasts.iter_mut().enumerate() {
                let r = egui::Frame::new()
                    .fill(CARD)
                    .stroke(egui::Stroke::new(1.0, if t.error { BAD } else { GOOD }))
                    .corner_radius(8)
                    .inner_margin(egui::Margin::symmetric(12, 9))
                    .show(ui, |ui| {
                        ui.set_max_width(420.0);
                        ui.horizontal(|ui| {
                            ui.add(egui::Label::new(RichText::new(&t.text).color(if t.error { BAD } else { Color32::WHITE })).wrap());
                            if t.undo.is_some() && ui.button("Undo").clicked() {
                                undo = Some((i, t.undo));
                            }
                            if ui.add(egui::Button::new("✖").frame(false)).clicked() {
                                shut = Some(i);
                            }
                        });
                    })
                    .response;
                t.over = r.contains_pointer();
            }
        });
        if let Some((i, Some(id))) = undo {
            self.shell.toasts.remove(i);
            self.undo_change(id);
        } else if let Some(i) = shut {
            self.shell.toasts.remove(i);
        }
    }

    // ---- the game behind the 3D view -----------------------------------------------------------

    /// The 3D view draws nothing while a test drive has the graphics card, or while the editor is
    /// minimized: told once each way (the viewer's `hold`). A viewer that was restarted starts
    /// unheld (viewer_back).
    pub(crate) fn hold_view(&mut self, ctx: &egui::Context) {
        let driving = self.level.drive.as_mut().is_some_and(|d| d.running());
        let minimized = ctx.input(|i| i.viewport().minimized.unwrap_or(false));
        let want = driving || minimized;
        if want != self.shell.held && self.viewer.is_some() && !self.hello.is_null() && self.request("hold", json!({"on": want}), Pending::Quiet) {
            self.shell.held = want;
        }
    }

    /// It stopped by itself: started again with what was open, unless it keeps stopping.
    pub(crate) fn viewer_lost(&mut self, why: String, end: hwvx_browser::ended::End) {
        use hwvx_browser::ended::End;
        // a line per stop in the editor's folder: when, how, what the connection said
        {
            use std::io::Write;
            let pref = self.pref_dir();
            let _ = std::fs::create_dir_all(&pref);
            if let Ok(mut f) = std::fs::OpenOptions::new().create(true).append(true).open(pref.join("viewer-stops.log")) {
                let _ = writeln!(f, "{} HWVX Editor {}: the 3D view {} ({why})", now(), env!("CARGO_PKG_VERSION"), end.phrase());
            }
        }
        self.shell.held = false;
        let info = |o: &crate::Outline| {
            let i = &o.info;
            Some((i["archive"].as_str()?.to_string(), i["type"].as_str()?.to_string(), i["id"].as_u64()?))
        };
        let world = self.world.status["world"].as_str().map(str::to_string);
        let pack = if world.is_none() { self.outline.as_ref().and_then(info) } else { None };
        self.shell.resume = Some(Resume { world, pack });
        self.shell.lost.retain(|t| t.elapsed() < Duration::from_secs(120));
        self.shell.lost.push(Instant::now());
        self.world.status = Value::Null;
        if self.args.port.is_none() && self.args.app_shot.is_none() && self.shell.lost.len() <= 3 {
            let log = self.pref_dir().join("viewer.log");
            let _ = std::fs::copy(&log, self.pref_dir().join("viewer-stopped.log")); // (the next one writes over it)
            if self.shell.lost.len() == 3 {
                self.shell.resume = None; // (perhaps what is open does it)
            }
            self.toast(
                match &end {
                    End::DeviceLost => "Windows reset the graphics driver, which stopped the 3D view. Starting it again; your work is still here.".to_string(),
                    End::Crash(what) => format!("The game behind the 3D view crashed ({what}). Starting it again; your work is still here."),
                    _ => "The game behind the 3D view stopped. Starting it again; your work is still here.".to_string(),
                },
                true,
            );
            self.connect();
        } else {
            self.toast(
                match &end {
                    End::DeviceLost => "Windows keeps resetting the graphics driver, so the 3D view is off for now. Your work is still here; Start it (bottom left) tries again.".to_string(),
                    End::Crash(what) => format!("The game behind the 3D view keeps crashing ({what}), so it is off for now. Your work is still here; Start it (bottom left) tries again."),
                    _ => "The game behind the 3D view keeps stopping, so it is off for now. Your work is still here; Start it (bottom left) tries again.".to_string(),
                },
                true,
            );
            self.connect_error = Some(match &end {
                End::DeviceLost => format!("Windows keeps resetting the graphics driver, so the 3D view was not started again. Closing other programs that use the graphics card, or updating its driver, usually ends this. ({why})"),
                End::Crash(what) => format!("The game behind the 3D view keeps crashing ({what}), so it was not started again. The record is hwvx-crashes.log in the editor's folder. ({why})"),
                _ => why,
            });
        }
    }

    /// The game is back (or just started): what was open, open again.
    pub(crate) fn viewer_back(&mut self) {
        self.shell.held = false;
        if let Some(r) = self.shell.resume.take() {
            if let Some(w) = r.world {
                self.request("world", json!({"name": w}), Pending::World);
            } else if let Some((a, t, id)) = r.pack {
                self.load(&a, &t, id);
            }
        } else if self.shell.page == Page::Cars && self.args.load.is_none() && self.args.world.is_none() {
            self.cars_shown();
        }
        self.level_world();
        self.wear();
    }

    // ---- an unsaved level ---------------------------------------------------------------------

    /// A copy of the open level while it has unsaved edits, every so often, on a thread; gone once
    /// it is saved. What is left of one when the editor starts is offered back (the start page).
    pub(crate) fn keep_copy(&mut self) {
        let generation = self.level.edit.generation;
        let dir = self.pref_dir().join("unsaved");
        let Some(p) = self.level.edit.proj.as_ref() else { return };
        if self.shell.left.is_some() || self.shell.copying.as_ref().is_some_and(|h| !h.is_finished()) {
            return;
        }
        if !p.dirty_at(generation) {
            if self.shell.copied.0 != 0 {
                let _ = std::fs::remove_dir_all(&dir);
                self.shell.copied.0 = 0;
            }
            return;
        }
        if self.shell.copied.0 == generation || self.shell.copied.1.elapsed() < COPY_EVERY {
            return;
        }
        self.shell.copied = (generation, Instant::now());
        let (src, from) = (p.copy_source(), format!("{}\n{}\n", p.dir.display(), now()));
        self.shell.copying = Some(std::thread::spawn(move || {
            if src.write(&dir).is_ok() {
                let _ = std::fs::write(dir.join("from.txt"), from);
            }
        }));
    }

    fn take_copy_back(&mut self) {
        let Some((copy, project, _)) = self.shell.left.clone() else { return };
        self.open_level(&project.display().to_string());
        let back = hwvx_browser::level_model::Project::load(&copy);
        match (self.level.edit.proj.as_mut().filter(|p| p.dir == project), back) {
            (Some(p), Ok(b)) => {
                p.take_over(&b);
                self.level.edit.generation += 1;
                self.level.edit.recheck();
                self.go(Page::Level);
                self.toast("Your unsaved edits are back. Look them over, then save with Ctrl+S.", false);
                self.shell.left = None;
                self.shell.copied = (0, Instant::now() - COPY_EVERY);
            }
            (_, Err(e)) => self.toast(format!("the copy can't be read: {e}"), true),
            (None, _) => self.toast(format!("{} can't be opened; the copy is in {}", project.display(), copy.display()), true),
        }
    }

    pub(crate) fn unsaved(&self) -> Vec<&'static str> {
        let mut v = vec![];
        if self.level.edit.proj.as_ref().is_some_and(|p| p.dirty_at(self.level.edit.generation)) {
            v.push("the level");
        }
        if self.content.proj.as_ref().is_some_and(|p| p.dirty()) {
            v.push("the mod");
        }
        v
    }

    /// Closing with unsaved edits asks first.
    pub(crate) fn close_check(&mut self, ctx: &egui::Context) {
        if self.shell.close_now {
            self.shell.close_now = false;
            self.shell.closing = false;
            self.args.app_shot.get_or_insert_default(); // (nothing asks again)
            ctx.send_viewport_cmd(egui::ViewportCommand::Close);
            return;
        }
        if ctx.input(|i| i.viewport().close_requested()) && self.args.app_shot.is_none() && !self.unsaved().is_empty() {
            ctx.send_viewport_cmd(egui::ViewportCommand::CancelClose);
            self.shell.closing = true;
        } else if ctx.input(|i| i.viewport().close_requested()) {
            // out of sight at once: ending the game and the graphics took seconds with the window
            // still there, as if the click had missed
            ctx.send_viewport_cmd(egui::ViewportCommand::Visible(false));
        }
        if !self.shell.closing {
            return;
        }
        let what = self.unsaved().join(" and ");
        let r = egui::Modal::new(egui::Id::unique("closing")).frame(egui::Frame::popup(&ctx.global_style()).inner_margin(18)).show(ctx, |ui| {
            ui.set_width(380.0);
            ui.heading("Save before closing?");
            ui.label(format!("There are edits in {what} that aren't saved."));
            ui.add_space(8.0);
            let mut done = 0;
            ui.horizontal(|ui| {
                if ui.add(main_button("Save and close")).clicked() {
                    done = 1;
                }
                if ui.button("Close without saving").clicked() {
                    done = 2;
                }
                if ui.button("Cancel").clicked() {
                    done = 3;
                }
            });
            done
        });
        match r.inner {
            1 => {
                self.edit_save();
                if self.content.proj.as_ref().is_some_and(|p| p.dirty()) {
                    self.content_save();
                }
                self.shell.closing = false;
                if self.unsaved().is_empty() {
                    self.shell.close_now = true;
                } else {
                    self.toast("It could not all be saved, so the editor stays open.", true);
                }
            }
            2 => {
                let _ = std::fs::remove_dir_all(self.pref_dir().join("unsaved"));
                self.shell.close_now = true;
            }
            3 => self.shell.closing = false,
            _ if r.should_close() => self.shell.closing = false,
            _ => {}
        }
        ctx.request_repaint();
    }

    // ---- the frame of the window ----------------------------------------------------------------

    /// The sections, down the left.
    pub(crate) fn rail(&mut self, ui: &mut egui::Ui) {
        ui.add_space(8.0);
        let mut to = None;
        for p in Page::ALL {
            if p == Page::Files {
                ui.add_space(4.0);
                ui.separator();
            }
            let on = self.shell.page == p;
            let size = egui::vec2(ui.available_width(), 34.0);
            let (rect, r) = ui.allocate_exact_size(size, egui::Sense::click());
            let paint = ui.painter();
            if on || r.hovered() {
                paint.rect_filled(rect, 6.0, if on { Color32::from_rgb(0x3A, 0x24, 0x14) } else { CARD });
            }
            if on {
                paint.rect_filled(egui::Rect::from_min_size(rect.min + egui::vec2(0.0, 7.0), egui::vec2(3.0, 20.0)), 2.0, ACCENT);
            }
            let c = if on { Color32::WHITE } else { ui.visuals().widgets.inactive.fg_stroke.color };
            paint.text(rect.left_center() + egui::vec2(20.0, 0.0), egui::Align2::CENTER_CENTER, p.icon(), egui::FontId::proportional(16.0), if on { ACCENT } else { c });
            paint.text(rect.left_center() + egui::vec2(38.0, 0.0), egui::Align2::LEFT_CENTER, p.label(), egui::FontId::proportional(14.0), c);
            r.widget_info(|| egui::WidgetInfo::selected(egui::Role::Button, true, on, p.label()));
            if r.on_hover_text(p.tip()).clicked() {
                to = Some(p);
            }
        }
        if let Some(p) = to {
            self.go(p);
        }
    }

    /// Along the bottom: the game's state, the last message, what isn't saved.
    pub(crate) fn status_bar(&mut self, ui: &mut egui::Ui) {
        ui.horizontal(|ui| {
            let (c, s) = if self.viewer.is_some() {
                (GOOD, "3D view ready".to_string())
            } else if self.connecting.is_some() {
                (WARN, "3D view starting…".into())
            } else {
                (BAD, "3D view off".into())
            };
            let (r, _) = ui.allocate_exact_size(egui::vec2(10.0, 10.0), egui::Sense::hover());
            ui.painter().circle_filled(r.center(), 4.0, c);
            let r = ui.label(RichText::new(s).small());
            if let Some(d) = self.hello["data"].as_str() {
                r.on_hover_text(d);
            }
            if self.viewer.is_none() && self.connecting.is_none() && self.args.data.is_some() && ui.small_button("Start it").clicked() {
                self.connect();
            }
            ui.separator();
            if let Some(m) = self.mismatch() {
                let r = ui.add(egui::Label::new(RichText::new(format!("⚠ {}", m.title)).small().strong().color(WARN)).sense(egui::Sense::click())).on_hover_text(&m.more);
                if r.clicked() {
                    self.go(Page::Home);
                }
                ui.separator();
            }
            if !self.status.is_empty() {
                let c = if self.status_error { BAD } else { ui.visuals().weak_text_color() };
                ui.add(egui::Label::new(RichText::new(&self.status).small().color(c)).truncate());
            }
            ui.with_layout(egui::Layout::right_to_left(egui::Align::Center), |ui| {
                if ui.small_button("F1  Shortcuts").clicked() {
                    self.shell.keys = !self.shell.keys;
                }
                let u = self.unsaved();
                if !u.is_empty() {
                    ui.label(RichText::new(format!("● unsaved edits in {}", u.join(" and "))).small().color(WARN)).on_hover_text("Ctrl+S saves; a copy is kept in case the editor stops");
                }
                // (a still view is drawn a few times a second: no news)
                if self.shell.page.has_view() && self.preview.shown > 0 && self.preview.fps > 8.0 {
                    weak_small(ui, format!("{:.0} fps", self.preview.fps));
                }
            });
        });
    }

    pub(crate) fn shortcuts_sheet(&mut self, ctx: &egui::Context) {
        if ctx.input(|i| i.key_pressed(egui::Key::F1)) {
            self.shell.keys = !self.shell.keys;
        }
        if self.shell.keys && ctx.input(|i| i.key_pressed(egui::Key::Escape)) {
            self.shell.keys = false;
        }
        const KEYS: [(&str, &[(&str, &str)]); 5] = [
            (
                "3D view",
                &[
                    ("Drag", "turn around it (Fly: look around)"),
                    ("Right or middle drag", "slide sideways"),
                    ("Wheel", "zoom (Fly: how fast you fly)"),
                    ("W A S D, Q E", "fly; Shift is faster"),
                    ("Click", "pick what is under the pointer"),
                    ("F", "bring the picked thing into view"),
                    ("Home", "back to the whole of it"),
                    ("G", "to the level's start"),
                    ("Space", "spin"),
                ],
            ),
            (
                "Level editor",
                &[
                    ("Drag an arrow", "move the picked thing along it"),
                    ("Ctrl + drag", "move it over the ground"),
                    ("Ctrl + wheel", "turn it"),
                    ("Ctrl+Z, Ctrl+Shift+Z", "undo, redo"),
                    ("Ctrl+S", "save"),
                    ("F5", "test drive"),
                ],
            ),
            ("Mods, a car", &[("Drag a dot", "move it over the car"), ("Drag an arrow", "move it that way alone"), ("Delete", "take it off"), ("Ctrl+Z, Ctrl+Shift+Z", "undo, redo")]),
            ("Anywhere", &[("Drop files", "add them to your game"), ("Ctrl + plus or minus", "bigger or smaller text"), ("F1", "this list")]),
            ("Names of dropped files", &[("Sho-Stopper Flames.png", "a skin named Flames"), ("icon.png, in a skin's folder", "its menu picture"), ("on 3000.wav, in a car's folder", "its engine at 3000")]),
        ];
        let mut open = self.shell.keys;
        egui::Window::new("Shortcuts").open(&mut open).collapsible(false).resizable(false).anchor(egui::Align2::CENTER_CENTER, [0.0, 0.0]).show(ctx, |ui| {
            let part = |ui: &mut egui::Ui, (title, rows): (&str, &[(&str, &str)])| {
                ui.strong(title);
                egui::Grid::new(title).num_columns(2).min_col_width(130.0).spacing([16.0, 4.0]).show(ui, |ui| {
                    for (k, v) in rows {
                        ui.label(RichText::new(*k).color(ACCENT));
                        ui.label(*v);
                        ui.end_row();
                    }
                });
                ui.add_space(12.0);
            };
            ui.horizontal_top(|ui| {
                ui.vertical(|ui| {
                    part(ui, KEYS[0]);
                    part(ui, KEYS[2]);
                });
                ui.add_space(20.0);
                ui.vertical(|ui| {
                    part(ui, KEYS[1]);
                    part(ui, KEYS[3]);
                });
            });
        });
        self.shell.keys = open;
    }

    // ---- the start page -------------------------------------------------------------------------

    pub(crate) fn remember(&mut self, is_mod: bool, dir: &Path, name: &str) {
        let dir = hwvx_browser::resources::canonical(dir);
        if self.shell.recent.first().is_some_and(|r| r.1 == dir && r.2 == name) {
            return;
        }
        self.shell.recent.retain(|r| r.1 != dir);
        self.shell.recent.insert(0, (is_mod, dir, name.to_string()));
        self.shell.recent.truncate(12);
        self.shell.save();
    }

    /// The player's game has something this editor made: it finds which edition that was.
    pub(crate) fn version_note(&self) {
        if let Some(d) = self.shell.own_dir.as_deref().filter(|_| !self.shell.ship) {
            hwvx_browser::versions::note(d);
        }
    }

    /// The game and the editor aren't of one set: which, and what to do about it. (The note is read every few seconds.)
    pub(crate) fn mismatch(&mut self) -> Option<hwvx_browser::versions::Mismatch> {
        if self.shell.version_read.is_none_or(|t| t.elapsed() > Duration::from_secs(4)) {
            self.shell.version_read = Some(Instant::now());
            self.shell.version_played = self.shell.own_dir.as_deref().and_then(hwvx_browser::versions::played);
        }
        hwvx_browser::versions::beside(&self.hello).or_else(|| self.shell.version_played.clone())
    }

    pub(crate) fn home_page(&mut self, ui: &mut egui::Ui) {
        egui::ScrollArea::vertical().auto_shrink([false, false]).show(ui, |ui| {
            let wide = ui.available_width().min(1060.0);
            ui.set_width(wide);
            ui.add_space(10.0);
            if let Some(m) = self.mismatch() {
                card(ui, |ui| {
                    ui.set_width(ui.available_width());
                    ui.label(RichText::new(format!("⚠  {}", m.title)).strong().size(16.0).color(WARN));
                    ui.add(egui::Label::new(&m.more).wrap());
                });
                ui.add_space(10.0);
            }
            ui.label(RichText::new("What do you want to work on?").size(26.0).strong());
            ui.add_space(6.0);
            if let Some((_, project, when)) = self.shell.left.clone() {
                card(ui, |ui| {
                    ui.set_width(ui.available_width());
                    ui.label(RichText::new("The editor stopped last time before a level was saved").strong().color(WARN));
                    weak(ui, format!("{} ({when})", project.display()));
                    ui.horizontal(|ui| {
                        if ui.add(main_button("Bring the edits back")).clicked() {
                            self.take_copy_back();
                        }
                        if ui.button("Leave them").on_hover_text("the copy is deleted").clicked() {
                            let _ = std::fs::remove_dir_all(self.pref_dir().join("unsaved"));
                            self.shell.left = None;
                        }
                    });
                });
                ui.add_space(8.0);
            }
            self.drop_zone(ui);
            ui.add_space(14.0);
            ui.columns(2, |c| {
                let ui = &mut c[0];
                ui.strong("Make something");
                ui.add_space(2.0);
                let rows: [(&str, &str, u8); 5] = [
                    ("🚗  Repaint a car", "new colors in a minute, or its picture in your paint program", 0),
                    ("✏  New level", "a mission, challenge, battle or race of your own", 1),
                    ("📦  New mod", "new cars, weapons, tracks, sounds and music in one package", 2),
                    ("🌐  Look around a world", "fly through any level of the game", 3),
                    ("📂  Open a level or a mod", "its folder on this computer", 4),
                ];
                for (title, text, k) in rows {
                    if big_row(ui, title, text) {
                        match k {
                            0 => self.go(Page::Cars),
                            1 => {
                                self.go(Page::Level);
                                self.level.edit.new_requested = true;
                            }
                            2 => self.go(Page::Mods),
                            3 => self.go(Page::Worlds),
                            _ => self.open_any(),
                        }
                    }
                }
                let ui = &mut c[1];
                ui.strong("Open again");
                ui.add_space(2.0);
                if self.shell.recent.is_empty() {
                    card(ui, |ui| {
                        ui.set_width(ui.available_width());
                        weak(ui, "Levels and mods you open are listed here.");
                    });
                }
                let mut open = None;
                for (is_mod, dir, name) in self.shell.recent.iter().take(7) {
                    if big_row(ui, &format!("{}  {name}", if *is_mod { "📦" } else { "✏" }), &dir.display().to_string()) {
                        open = Some((*is_mod, dir.clone()));
                    }
                }
                if let Some((m, d)) = open {
                    self.open_project(m, &d);
                }
            });
            ui.add_space(12.0);
        });
    }

    fn open_any(&mut self) {
        self.ask_then(
            || hwvx_browser::data_dir::choose_folder("A level project (with level.jsonc) or a mod (with mod.jsonc)"),
            |b, r| match r {
                Ok(Some(d)) => {
                    let d = PathBuf::from(d);
                    if d.join("level.jsonc").is_file() || d.join("mod.jsonc").is_file() {
                        b.open_project(!d.join("level.jsonc").is_file(), &d);
                    } else {
                        b.toast("There is no level.jsonc or mod.jsonc in that folder.", true);
                    }
                }
                Ok(None) => {}
                Err(e) => b.toast(e, true),
            },
        );
    }

    pub(crate) fn open_project(&mut self, is_mod: bool, dir: &Path) {
        if is_mod {
            self.go(Page::Mods);
            self.content_open(&dir.display().to_string());
        } else {
            self.go(Page::Level);
            self.open_level(&dir.display().to_string());
        }
    }

    /// Where dropped files go, and what they can be.
    fn drop_zone(&mut self, ui: &mut egui::Ui) {
        egui::Frame::new().fill(Color32::from_rgb(0x22, 0x1C, 0x18)).stroke(egui::Stroke::new(1.5, ACCENT.gamma_multiply(0.6))).corner_radius(10).inner_margin(18).show(ui, |ui| {
            ui.set_width(ui.available_width());
            ui.label(RichText::new("⬇  Drop files anywhere in this window").size(18.0).strong());
            ui.add_space(2.0);
            ui.label("Pictures become car skins, models (.glb) become cars, rims, toppers, gadgets or scenery, recordings become engine sounds, songs replace the game's music, and level and mod files are put in place. The editor works out which car and where; every drop has an Undo.");
            ui.add_space(6.0);
            self.target_line(ui);
        });
    }

    /// "Files go into: My game / The build".
    pub(crate) fn target_line(&mut self, ui: &mut egui::Ui) {
        ui.horizontal_wrapped(|ui| {
            ui.label("Files go into");
            let mut ship = self.shell.ship;
            ui.selectable_value(&mut ship, false, "My game").on_hover_text("the game on this computer: only you see it");
            ui.selectable_value(&mut ship, true, "A build to share").on_hover_text("an extras folder beside the program: everyone who gets that build has it");
            if ship != self.shell.ship {
                self.shell.ship = ship;
                self.shell.save();
                self.mine.refresh();
            }
            let root = self.shell.root();
            let shown = root.as_ref().map_or("no folder".into(), |r| r.display().to_string());
            weak(ui, shown);
            if self.shell.ship && ui.small_button("Change…").clicked() {
                self.ask_then(
                    || hwvx_browser::data_dir::choose_folder("The build's extras folder"),
                    |b, r| {
                        if let Ok(Some(d)) = r {
                            b.shell.ship_dir = PathBuf::from(d);
                            b.shell.save();
                            b.mine.refresh();
                        }
                    },
                );
            }
            if let Some(r) = root
                && ui.small_button("Show").on_hover_text("open the folder").clicked()
            {
                let _ = std::fs::create_dir_all(&r);
                self.show_file(&r);
            }
        });
    }

    /// Opens a picture in the paint program.
    pub(crate) fn paint_file(&mut self, p: &Path) {
        if let Err(e) = hwvx_browser::media::edit_picture(p, self.shell.paint.as_deref()) {
            self.toast(e, true);
        }
    }

    pub(crate) fn choose_paint(&mut self) {
        self.ask_then(
            || hwvx_browser::data_dir::choose_program("Your paint program"),
            |b, r| match r {
                Ok(Some(p)) => {
                    b.shell.paint = Some(PathBuf::from(p));
                    b.shell.save();
                }
                Ok(None) => {}
                Err(e) => b.toast(e, true),
            },
        );
    }

    /// Opens a folder, or a file in the program its kind opens in.
    pub(crate) fn show_file(&mut self, p: &Path) {
        if let Err(e) = hwvx_browser::media::open_external(p) {
            self.toast(e, true);
        }
    }
}

pub(crate) fn weak_small(ui: &mut egui::Ui, s: String) -> egui::Response {
    ui.label(RichText::new(s).weak().small())
}

/// A wide row of the start page: a title and a line under it.
fn big_row(ui: &mut egui::Ui, title: &str, text: &str) -> bool {
    let (rect, r) = ui.allocate_exact_size(egui::vec2(ui.available_width(), 50.0), egui::Sense::click());
    let hot = r.hovered() || r.has_focus();
    let p = ui.painter().with_clip_rect(rect.intersect(ui.clip_rect()));
    p.rect(rect, 8.0, if hot { Color32::from_rgb(0x2F, 0x34, 0x40) } else { CARD }, egui::Stroke::new(1.0, if hot { ACCENT } else { LINE }), egui::StrokeKind::Inside);
    p.text(rect.min + egui::vec2(12.0, 8.0), egui::Align2::LEFT_TOP, title, egui::FontId::proportional(15.0), Color32::WHITE);
    p.text(rect.min + egui::vec2(12.0, 29.0), egui::Align2::LEFT_TOP, text, egui::FontId::proportional(12.0), ui.visuals().weak_text_color());
    r.widget_info(|| egui::WidgetInfo::labeled(egui::Role::Button, true, title));
    r.clicked()
}

/// What is said of a drop that is done.
pub(crate) fn done_line(what: &[String], root: &str) -> String {
    match what {
        [] => String::new(),
        [one] => format!("Added {one} to {root}"),
        [a, b] => format!("Added {a} and {b} to {root}"),
        _ => format!("Added {} to {root}", install::plural(what.len(), "thing")),
    }
}

pub(crate) fn back_color() -> Color32 {
    BACK
}

pub(crate) fn panel_color() -> Color32 {
    PANEL
}

#[cfg(test)]
mod tests {
    #[test]
    fn the_date_of_now() {
        let n = super::now();
        assert!(n.starts_with("20") && n.ends_with("UTC") && n.len() == 20, "{n}");
    }
}
