//! The Level tab and the test drive (src/testdrive.rs; docs-pending/mission-editor.md): a level
//! project open (its folder), its summary, the car, the quick start and "from here" choices, and
//! Test drive (F5, or the top bar's button): the project compiled (only when its files changed)
//! into the editor's scratch folder, the game started straight into the level in a window of its
//! own, in front. Compile errors list here by file and place. Leaving the race (or closing the
//! game's window) ends the test drive and brings the editor back; the project is never written.

use crate::{Browser, Pending};
use eframe::egui;
use hwvx_browser::testdrive::{self, LevelError, Options, Prepared, TestDrive};
use crate::level_edit::{EditState, Sel};
use crate::shell;
use serde_json::{Value, json};
use std::path::PathBuf;
use std::sync::mpsc::{Receiver, TryRecvError, channel};
use std::time::{Duration, Instant};

/// What a file dialog's answer is for.
pub(crate) enum Dialog {
    NewDir,
    OpenLevel,
    SaveMod,
}

#[derive(Default)]
pub struct LevelState {
    pub tab: bool,
    pub project: String,
    pub summary: Value,
    pub summary_error: Option<String>,
    pub car: u32,
    pub skip_intro: bool,
    pub from_here: bool,
    /// a Battle's test drive with random items (Gadgets: Random), as players get it by default
    pub random_items: bool,
    /// the test drive through a world pack of the level's own (xdlrs::level_pack), the
    /// old way; off (the default): as a shared mod plays it, the level file applied as the world
    /// loads (Port_Level.c)
    pub build_pack: bool,
    /// how the last test drive ran the level (shown with its result)
    route: &'static str,
    pub errors: Vec<LevelError>,
    pub last: Option<Prepared>,
    pub drive: Option<TestDrive>,
    pub message: String,
    preparing: Option<(Receiver<Result<Prepared, Vec<LevelError>>>, Options, Instant)>,
    clicked: Option<Instant>,
    waiting_ground: bool,
    ended_shown: bool,
    auto_started: bool,
    sharing: Option<Receiver<Result<String, String>>>,
    /// the .xmod being made goes into the player's game once it is there
    to_game: Option<PathBuf>,
    /// a project to open in place of one with unsaved edits, once the person says so
    confirm_open: Option<String>,
    pub edit: EditState,
}

impl Browser {
    /// The scratch folder the test drives use: the editor's own, beside its viewer's preferences.
    pub(crate) fn testdrive_scratch_dir(&self) -> PathBuf {
        self.testdrive_scratch()
    }

    fn testdrive_scratch(&self) -> PathBuf {
        let base = self.args
            .pref
            .clone()
            .unwrap_or_else(|| {
                hwvx_browser::resources::default_pref()
            })
            .join("testdrive");
        // this editor's own, beside another editor's (the base cache shared)
        testdrive::own_scratch(&base)
    }

    /// Opens a level project; with unsaved edits in the open one, asks first (the Level tab).
    pub(crate) fn open_level(&mut self, dir: &str) {
        let dirty = self.level.edit.proj.as_ref().map(|p| p.dirty()).unwrap_or(false);
        if dirty {
            self.level.confirm_open = Some(dir.to_string());
            self.go(crate::Page::Level);
            return;
        }
        self.open_level_now(dir);
    }

    fn open_level_now(&mut self, dir: &str) {
        self.level.confirm_open = None;
        self.level.project = dir.to_string();
        match testdrive::read_level(std::path::Path::new(dir)) {
            Ok(v) => {
                self.level.summary = v;
                self.level.summary_error = None;
            }
            Err(e) => {
                self.level.summary = Value::Null;
                self.level.summary_error = Some(e);
            }
        }
        self.level.errors.clear();
        self.edit_open(dir);
        if self.level.edit.proj.is_some() {
            let name = self.level.summary["name"].as_str().unwrap_or("a level").to_string();
            self.remember(false, std::path::Path::new(dir), &name);
        }
        self.level_world();
    }

    /// The open level's world into the 3D view, if it isn't there (or on its way).
    pub(crate) fn level_world(&mut self) {
        let coming = self.pending.values().any(|(p, _)| matches!(p, Pending::World | Pending::Load));
        if self.shell.page != crate::Page::Level || self.level.edit.proj.is_none() || self.viewer.is_none() || self.args.world.is_some() || coming || self.shows_level_world() {
            return;
        }
        if let Some(w) = self.level.summary["world"].as_str().map(str::to_string) {
            self.request("world", json!({"name": w}), Pending::World);
        }
    }

    /// What a test drive compiles: the project as edited (a copy in the scratch folder when it
    /// has unsaved edits), else its folder.
    fn drive_project(&self) -> PathBuf {
        if let Some(p) = self.level.edit.proj.as_ref() {
            if p.dirty() {
                let copy = self.testdrive_scratch().join("drive-copy");
                if p.write_copy(&copy).is_ok() {
                    return copy;
                }
            }
        }
        PathBuf::from(&self.level.project)
    }

    pub(crate) fn testdrive_options(&self) -> Options {
        let game = self.args.game.clone().unwrap_or_else(hwvx_browser::client::default_game);
        let data = self.args.data.clone().or_else(|| self.hello["data"].as_str().map(PathBuf::from));
        Options {
            tools: self.args.tools.clone().or_else(|| testdrive::default_tools(&game)).unwrap_or_else(|| "tools".into()),
            game,
            data,
            build_pack: false,
            project: self.drive_project(),
            scratch: self.testdrive_scratch(),
            car: Some(self.level.car),
            skip_intro: self.level.skip_intro,
            start_at: None,
            gadgets: (self.level.summary["mode"] == "battle").then_some(if self.level.random_items { 2 } else { 1 }),
            renderer: self.args.testdrive_renderer.clone(),
            // (its pickups can give the player's own gadgets)
            env: self.shell.own_dir.iter().map(|d| ("HWVX_GADGETS_DIR".to_string(), d.join(hwvx_browser::gadget::GADGETS).display().to_string())).collect(),
        }
    }

    /// Test drive (F5): from the top: compile, start.
    pub(crate) fn test_drive(&mut self) {
        if self.level.project.is_empty() {
            self.go(crate::Page::Level);
            self.level.message = "open a level project first (its folder, with level.jsonc)".into();
            return;
        }
        if self.level.preparing.is_some() || self.level.waiting_ground {
            return;
        }
        if let Some(d) = self.level.drive.as_mut() {
            d.stop(); // a new test drive replaces the running one (ours: its PID)
        }
        self.level.drive = None;
        self.level.clicked = Some(Instant::now());
        self.level.errors.clear();
        // the summary again (the project itself stays as edited: drive_project copies its edits);
        // a project named but not opened yet opens now
        let open_dir = self.level.edit.proj.as_ref().map(|p| p.dir.to_string_lossy().to_string());
        if open_dir.as_deref().map(|d| std::path::Path::new(d) != std::path::Path::new(&self.level.project)).unwrap_or(true) {
            let d = self.level.project.clone();
            self.open_level(&d);
            if self.level.confirm_open.is_some() {
                return; // the open project has unsaved edits: asked first
            }
        } else if let Ok(v) = testdrive::read_level(std::path::Path::new(&self.level.project)) {
            self.level.summary = v;
        }
        if self.level.from_here && self.world.status["world"].is_string() {
            // the ground under the camera (fly: where it is; orbit: what it looks at)
            let c = &self.camera;
            let p = if c["mode"].as_str() == Some("fly") { &c["pos"] } else { &c["target"] };
            let at: Vec<f64> = p.as_array().map(|a| a.iter().filter_map(Value::as_f64).collect()).unwrap_or_default();
            if at.len() == 3 {
                if self.request(
                    "raycast",
                    json!({"from": [at[0], at[1] + 50.0, at[2]], "to": [at[0], at[1] - 5000.0, at[2]]}),
                    Pending::Ground,
                ) {
                    self.level.waiting_ground = true;
                    self.level.message = "finding the ground under the camera…".into();
                    return;
                }
            }
        }
        self.start_prepare(None);
    }

    pub(crate) fn ground_reply(&mut self, r: Option<Value>) {
        self.level.waiting_ground = false;
        let hit = r.as_ref().and_then(|r| {
            let p: Vec<f32> = r["point"].as_array()?.iter().filter_map(Value::as_f64).map(|x| x as f32).collect();
            (r["hit"].as_bool() == Some(true) && p.len() == 3).then(|| [p[0], p[1], p[2]])
        });
        match hit {
            Some(g) => {
                let yaw = self.camera["yaw"].as_f64().unwrap_or(0.0) as f32;
                self.start_prepare(Some(testdrive::start_from(g, yaw)));
            }
            None => {
                self.level.message = "no ground under the camera: starting at the level's start".into();
                self.start_prepare(None);
            }
        }
    }

    fn start_prepare(&mut self, start_at: Option<[f32; 4]>) {
        let mut o = self.testdrive_options();
        o.start_at = start_at;
        o.build_pack = self.level.build_pack;
        self.level.route = if self.level.build_pack { "its own world pack, built" } else { "as shared: the level file applied at load" };
        let (tx, rx) = channel();
        let oc = o.clone();
        std::thread::spawn(move || {
            let _ = tx.send(testdrive::prepare(&oc));
        });
        self.level.preparing = Some((rx, o, self.level.clicked.unwrap_or_else(Instant::now)));
        self.level.message = "compiling…".into();
    }

    /// Each frame: the compile's result, the game's progress, its end.
    pub(crate) fn level_tick(&mut self, ctx: &egui::Context) {
        self.poll_new_level(ctx);
        // F5 (and --test-drive): the level's test drive, or on the Content tab the selected car or weapon's
        // (a retail car or weapon: content_test takes its number as the id)
        let content = self.content.tab.then(|| self.content.sel.clone().or_else(|| self.content.retail.sel.map(|(k, n)| (k, n.to_string())))).flatten();
        if ctx.input(|i| i.key_pressed(egui::Key::F5)) {
            match &content {
                Some((k, u)) => self.content_test(*k, u),
                // the Content tab with a track, sound or song selected: its own button, not the level's drive
                None if self.content.tab => self.content.message = "F5 drives a selected car or weapon; a track, sound or song has its own button".into(),
                None => self.test_drive(),
            }
        }
        if self.args.test_drive && !self.level.auto_started {
            if self.viewer.is_some() && !self.hello.is_null() {
                self.level.auto_started = true;
                match &content {
                    Some((k, u)) => self.content_test(*k, u),
                    None => self.test_drive(),
                }
            } else {
                // --test-drive: start as soon as the viewer has said hello, painted or not
                ctx.request_repaint_after(Duration::from_millis(50));
            }
        }
        if let Some(rx) = self.level.sharing.take() {
            match rx.try_recv() {
                Err(TryRecvError::Empty) => {
                    self.level.sharing = Some(rx);
                    ctx.request_repaint_after(Duration::from_millis(100));
                }
                Err(TryRecvError::Disconnected) => self.level.message = "saving the mod stopped".into(),
                Ok(Ok(line)) => match self.level.to_game.take() {
                    Some(p) => {
                        self.level.message.clear();
                        let name = self.level.summary["name"].as_str().unwrap_or("level").to_string();
                        self.put_mod(&p, &name);
                    }
                    None => {
                        self.level.message = format!("saved as a mod: {line}");
                        self.toast("Saved. Other players drop the .xmod on their editor or install it on the launcher's Mods page.", false);
                    }
                },
                Ok(Err(why)) => {
                    self.level.to_game = None;
                    self.level.message = "not made into a mod: see the problems".into();
                    self.level.errors = why
                        .lines()
                        .filter(|l| !l.trim().is_empty())
                        .map(|l| LevelError { message: l.trim().to_string(), ..Default::default() })
                        .collect();
                    self.go(crate::Page::Level);
                }
            }
        }
        if let Some((rx, o, clicked)) = self.level.preparing.take() {
            match rx.try_recv() {
                Err(TryRecvError::Empty) => {
                    self.level.preparing = Some((rx, o, clicked));
                    ctx.request_repaint_after(Duration::from_millis(20));
                }
                Err(TryRecvError::Disconnected) => self.level.message = "the compile step stopped".into(),
                Ok(Err(errs)) => {
                    self.level.message = format!("{} error{}: not started", errs.len(), if errs.len() == 1 { "" } else { "s" });
                    self.level.errors = errs;
                    self.go(crate::Page::Level);
                }
                Ok(Ok(p)) => match TestDrive::launch(&o, &p, clicked) {
                    Ok(d) => {
                        self.level.message = format!(
                            "compiled in {:.0} ms{} · {} · game started (pid {})",
                            p.ms,
                            if p.cached { " (unchanged)" } else { "" },
                            self.level.route,
                            d.pid
                        );
                        self.level.last = Some(p);
                        self.level.drive = Some(d);
                        self.level.ended_shown = false;
                    }
                    Err(e) => self.level.message = format!("the game could not start: {e}"),
                },
            }
        }
        if let Some(d) = self.level.drive.as_mut() {
            ctx.request_repaint_after(Duration::from_millis(100));
            if let Some(how) = d.poll() {
                if !self.level.ended_shown {
                    self.level.ended_shown = true;
                    let pr = d.progress.lock().unwrap().clone();
                    self.level.message = format!("test drive ({}) {how}: back in the editor{}", self.level.route, timings(&pr));
                    if let Some(why) = pr.not_applied {
                        self.level.message = format!("the level was not applied: {why}");
                    }
                    // an end that wasn't the level's doing is said as that
                    match d.end.clone() {
                        Some(hwvx_browser::ended::End::DeviceLost) => {
                            self.toast("Windows reset the graphics driver during the test drive, which ended it. That is the driver or another program, not your level: try the drive again.", true);
                        }
                        Some(hwvx_browser::ended::End::Crash(what)) => {
                            self.toast(format!("The game crashed during the test drive ({what}). A record was kept: hwvx-crashes.log, in the editor's folder under testdrive."), true);
                        }
                        _ => {}
                    }
                    ctx.send_viewport_cmd(egui::ViewportCommand::Focus);
                }
            }
        }
    }

    /// --test-drive with --app-shot: the test drive is driving, or ended, or didn't start.
    pub(crate) fn test_drive_settled(&mut self) -> bool {
        if !self.level.auto_started || self.level.preparing.is_some() || self.level.waiting_ground {
            return false;
        }
        match self.level.drive.as_mut() {
            Some(d) => {
                let p = d.progress.lock().unwrap().clone();
                (p.driving.is_some() || (p.in_race.is_some() && !self.level.skip_intro)) && d.clicked.elapsed().as_secs() >= 2
                    || d.poll().is_some()
            }
            None => true,
        }
    }

    /// Save as mod: the level (saved) packed into a .xmod a player installs on the launcher's
    /// Mods page; the game applies it to their own world as it loads (no game data in it).
    pub(crate) fn save_as_mod(&mut self) {
        if self.level.project.is_empty() {
            self.level.message = "open a level project first".into();
            return;
        }
        if self.level.edit.proj.as_ref().map(|p| p.dirty()).unwrap_or(false) {
            self.level.message = "save the level first (Ctrl+S): the mod is made from its files".into();
            return;
        }
        let id = self.level.summary["id"].as_str().unwrap_or("uid://level").trim_start_matches("uid://").to_string();
        let name = format!("{id}.xmod");
        self.ask(Dialog::SaveMod, move || Self::pick_save_file(&name));
    }

    /// A file dialog off the UI thread (ask_then), for the Level tab's three. Err: no dialog
    /// here (no zenity), said rather than nothing happening.
    pub(crate) fn ask(&mut self, what: Dialog, f: impl FnOnce() -> Result<Option<String>, String> + Send + 'static) {
        self.ask_then(f, move |b, d| {
            let d = match d {
                Ok(Some(d)) => d,
                Ok(None) => return,
                Err(e) => return b.note(e),
            };
            match what {
                Dialog::NewDir => b.level.edit.new_dir = d,
                Dialog::OpenLevel => b.open_level(&d),
                Dialog::SaveMod => b.save_as_mod_to(PathBuf::from(d)),
            }
        });
    }

    fn save_as_mod_to(&mut self, out: PathBuf) {
        let mut o = self.testdrive_options();
        o.project = PathBuf::from(&self.level.project);
        let (tx, rx) = channel();
        std::thread::spawn(move || {
            let _ = tx.send(testdrive::share(&o, &out));
        });
        self.level.sharing = Some(rx);
        self.level.errors.clear();
        self.level.message = "making the mod: compiling it and checking it (about 30 s the first time)…".into();
    }

    /// The system's save dialog. The suggested name comes from the project (a shared one may be
    /// anyone's): only [A-Za-z0-9_.-] of it is kept, and it reaches the dialog as an argument or
    /// an environment variable, never inside the script's text.
    pub(crate) fn choose_save_file(name: &str) -> Option<String> {
        Self::pick_save_file(name).ok().flatten()
    }

    /// choose_save_file; Err: no dialog program here (Linux without zenity), to be said.
    pub(crate) fn pick_save_file(name: &str) -> Result<Option<String>, String> {
        let name: String = name.chars().filter(|c| c.is_ascii_alphanumeric() || matches!(c, '_' | '-' | '.')).collect();
        let name = if name.trim_matches('.').is_empty() { "level.xmod".to_string() } else { name };
        let out = if cfg!(target_os = "macos") {
            std::process::Command::new("osascript")
                .args([
                    "-e", "on run argv",
                    "-e", "POSIX path of (choose file name with prompt \"Save the level as a mod\" default name (item 1 of argv))",
                    "-e", "end run",
                    &name,
                ])
                .output()
        } else if cfg!(windows) {
            // UTF-8 out, or a path with é in it comes back garbled (the console's code page)
            xdlrs::command("powershell")
                .env("HWVX_SAVE_NAME", &name)
                .args(["-NoProfile", "-Command", "[Console]::OutputEncoding = [Text.Encoding]::UTF8; Add-Type -AssemblyName System.Windows.Forms; $d = New-Object System.Windows.Forms.SaveFileDialog; $d.Filter = 'Mod package (*.xmod)|*.xmod'; $d.FileName = $env:HWVX_SAVE_NAME; if ($d.ShowDialog() -eq 'OK') { $d.FileName }"])
                .output()
        } else {
            std::process::Command::new("zenity").args(["--file-selection", "--save", "--confirm-overwrite", &format!("--filename={name}")]).output()
        };
        let out = match out {
            Ok(o) => o,
            Err(e) if e.kind() == std::io::ErrorKind::NotFound && !cfg!(any(target_os = "macos", windows)) => {
                return Err("no save dialog here (install zenity): the mod isn't saved".into());
            }
            Err(e) => return Err(format!("the save dialog didn't open: {e}")),
        };
        let mut s = String::from_utf8_lossy(&out.stdout).trim().to_string();
        if !(out.status.success() && !s.is_empty()) {
            return Ok(None);
        }
        if !s.ends_with(".xmod") {
            s.push_str(".xmod");
        }
        Ok(Some(s))
    }

    /// A test drive is being compiled or placed (not startable again yet).
    pub(crate) fn test_drive_busy(&self) -> bool {
        self.level.preparing.is_some() || self.level.waiting_ground
    }

    pub(crate) fn test_drive_button(&mut self, ui: &mut egui::Ui) {
        let running = self.level.drive.as_mut().map(|d| d.running()).unwrap_or(false);
        let busy = self.test_drive_busy();
        let label = if busy { "⏳ Test drive" } else if running { "↻ Test drive again (F5)" } else { "▶ Test drive (F5)" };
        let b = egui::Button::new(egui::RichText::new(label).strong().color(egui::Color32::WHITE)).fill(egui::Color32::from_rgb(30, 120, 60));
        if ui.add_enabled(!busy, b).on_hover_text("compile the level and drive it in the game (F5)").clicked() {
            self.test_drive();
        }
        if running && ui.button("■ Stop").on_hover_text("end the test drive (the game it started)").clicked() {
            if let Some(d) = self.level.drive.as_mut() {
                d.stop();
            }
        }
    }

    pub(crate) fn level_panel(&mut self, ui: &mut egui::Ui) {
        let open = self.level.edit.proj.is_some();
        if let Some(d) = self.level.confirm_open.clone() {
            shell::card(ui, |ui| {
                ui.colored_label(shell::WARN, format!("The open level has unsaved edits. Open {d} all the same?"));
                ui.horizontal_wrapped(|ui| {
                    if ui.add(shell::main_button("Save, then open")).clicked() {
                        self.edit_save();
                        if !self.level.edit.proj.as_ref().map(|p| p.dirty()).unwrap_or(false) {
                            self.open_level_now(&d);
                        } else {
                            self.level.confirm_open = None;
                        }
                    }
                    if ui.button("Drop the edits").clicked() {
                        self.open_level_now(&d);
                    }
                    if ui.button("Cancel").clicked() {
                        self.level.confirm_open = None;
                        if let Some(p) = self.level.edit.proj.as_ref() {
                            self.level.project = p.dir.to_string_lossy().to_string();
                        }
                    }
                });
            });
        }
        if open {
            let s = &self.level.summary;
            let (name, mode, world) = (s["name"].as_str().unwrap_or("A level").to_string(), s["mode"].as_str().unwrap_or("").to_string(), s["world"].as_str().unwrap_or("").to_string());
            ui.add(egui::Label::new(egui::RichText::new(&name).size(18.0).strong()).truncate()).on_hover_text(&self.level.project);
            ui.add(egui::Label::new(egui::RichText::new(format!("{mode} in {}", self.world_name(&world))).small().weak()).truncate());
        } else {
            ui.label("Make a level of your own, or open one.");
        }
        ui.horizontal(|ui| {
            if ui.button("New…").on_hover_text("a new level").clicked() {
                self.level.edit.new_requested = true;
            }
            if ui.button("Open…").on_hover_text("a level's folder (with level.jsonc); you can also drop it on the window").clicked() {
                self.ask(Dialog::OpenLevel, Self::pick_folder);
            }
            if open {
                let folder = self.level.edit.proj.as_ref().map(|p| p.dir.clone());
                if let (true, Some(f)) = (ui.button("Folder").clicked(), folder) {
                    self.show_file(&f);
                }
            }
        });
        self.new_level_dialog(ui);
        self.rules_window(ui);
        self.scenery_window(ui);
        if let Some(e) = &self.level.summary_error {
            ui.colored_label(shell::BAD, e);
        }
        if !open {
            if let Some(e) = &self.level.edit.load_error {
                ui.colored_label(shell::BAD, e);
            }
            let mut again = None;
            for (is_mod, dir, name) in self.shell.recent.iter().filter(|r| !r.0) {
                if ui.link(name).on_hover_text(dir.display().to_string()).clicked() {
                    again = Some((*is_mod, dir.clone()));
                }
            }
            if let Some((m, d)) = again {
                self.open_project(m, &d);
            }
            return;
        }
        ui.separator();
        let sharing = self.level.sharing.is_some();
        ui.horizontal_wrapped(|ui| {
            self.test_drive_button(ui);
            if ui.add_enabled(!sharing, egui::Button::new("Put in my game")).on_hover_text("installs it as a mod, as another player would have it").clicked() {
                self.level_to_game();
            }
            if ui.add_enabled(!sharing, egui::Button::new("Share…")).on_hover_text("an .xmod file for other players (checked first: nothing of the game's own goes in it)").clicked() {
                self.save_as_mod();
            }
            if sharing {
                ui.spinner();
            }
        });
        egui::CollapsingHeader::new("Test drive settings").show(ui, |ui| {
            ui.horizontal(|ui| {
                ui.label("Car");
                egui::ComboBox::from_id_salt("testdrive_car").selected_text(hwvx_browser::cars::label(self.level.car)).height(400.0).show_ui(ui, |ui| {
                    for n in 0..=40u32 {
                        ui.selectable_value(&mut self.level.car, n, hwvx_browser::cars::label(n));
                    }
                });
            });
            ui.checkbox(&mut self.level.skip_intro, "Skip the intro and countdown");
            if self.level.summary["mode"] == "battle" {
                ui.checkbox(&mut self.level.random_items, "Random items")
                    .on_hover_text("as Battle Options' Gadgets: Random, the players' default: every item point rolls a weapon, whatever item you set on it; off: your items as placed");
            }
            ui.add_enabled(self.world.status["world"].is_string(), egui::Checkbox::new(&mut self.level.from_here, "Start where the camera is"));
            if self.shell.technical {
                ui.checkbox(&mut self.level.build_pack, "Build world pack")
                    .on_hover_text("off (the default): as a player who installed it as a mod gets it; on: through a world pack of its own built from your data (the older way)");
            }
        });
        if !self.level.message.is_empty() {
            ui.label(egui::RichText::new(&self.level.message).small());
        }
        if self.shell.technical
            && let Some(d) = self.level.drive.as_ref()
        {
            let pr = d.progress.lock().unwrap().clone();
            ui.label(egui::RichText::new(timings(&pr)).small());
        }
        self.problem_list(ui);
        ui.separator();
        ui.horizontal(|ui| {
            ui.checkbox(&mut self.level.edit.preview, "Show edits in the 3D view");
            if self.shell.technical {
                ui.label(egui::RichText::new(&self.level.edit.preview_note).small().weak());
            }
        });
        if !self.shows_level_world() && self.viewer.is_some() && !self.pending.values().any(|(p, _)| matches!(p, Pending::World)) && ui.button("Show its world").clicked() {
            if let Some(w) = self.level.summary["world"].as_str().map(str::to_string) {
                self.request("world", json!({"name": w}), Pending::World);
            }
        }
        self.edit_lists(ui);
    }

    /// What is wrong with the level, as found while it is edited and by the last test drive: a
    /// click goes to the thing.
    fn problem_list(&mut self, ui: &mut egui::Ui) {
        let mut all = self.level.edit.errors.clone();
        for e in &self.level.errors {
            if !all.iter().any(|a| a.message == e.message && a.path == e.path) {
                all.push(e.clone());
            }
        }
        if all.is_empty() && self.level.edit.unchecked() {
            ui.label(egui::RichText::new("Checking the level...").small().weak());
            return;
        }
        if all.is_empty() {
            ui.label(egui::RichText::new("✔ No problems found").small().color(shell::GOOD));
            return;
        }
        let mut go = None;
        egui::CollapsingHeader::new(egui::RichText::new(format!("⚠ {} to fix", hwvx_browser::install::plural(all.len(), "problem"))).color(shell::BAD)).id_salt("problems").default_open(true).show(ui, |ui| {
            egui::ScrollArea::vertical().id_salt("problems-list").max_height(170.0).auto_shrink([false, true]).show(ui, |ui| {
                for e in all.iter().take(60) {
                    let (place, sel) = place_of(e);
                    let r = ui.add(egui::Label::new(egui::RichText::new(if place.is_empty() { e.message.clone() } else { format!("{place}: {}", e.message) }).small()).wrap().sense(egui::Sense::click()));
                    let r = r.on_hover_cursor(egui::CursorIcon::PointingHand).on_hover_text(format!("{} {}", e.file, e.path));
                    if r.clicked() {
                        go = sel;
                    }
                }
            });
        });
        if let Some(s) = go {
            self.edit_select(s);
        }
    }

    /// The level into the player's own game: made into a mod, then installed.
    fn level_to_game(&mut self) {
        if self.level.edit.proj.as_ref().is_some_and(|p| p.dirty()) {
            self.edit_save();
            if self.level.edit.proj.as_ref().is_some_and(|p| p.dirty()) {
                return self.toast("The level could not be saved, so it was not put in the game.", true);
            }
        }
        let id = self.level.summary["id"].as_str().unwrap_or("uid://level").trim_start_matches("uid://").to_string();
        let out = self.testdrive_scratch().join("to-game").join(format!("{id}.xmod"));
        let _ = std::fs::create_dir_all(out.parent().unwrap());
        self.level.to_game = Some(out.clone());
        self.save_as_mod_to(out);
    }
}

/// A problem's place in words, and what to select for it.
fn place_of(e: &LevelError) -> (String, Option<Sel>) {
    if let Some(t) = e.file.strip_prefix("triggers/").and_then(|f| f.strip_suffix(".jsonc")) {
        return (format!("Trigger {t}"), Some(Sel::Trigger(t.to_string())));
    }
    let mut p = e.path.split('/');
    match (e.file.as_str(), p.next(), p.next()) {
        ("level.jsonc", Some(k), Some(n)) if ["volumes", "starts", "items", "fxPoints", "props", "pieces", "lights", "walls", "routes", "cutscenes", "timers", "variables", "strings", "objectives"].contains(&k) => (n.to_string(), Some(Sel::Own(k.to_string(), n.to_string()))),
        ("level.jsonc", Some("daylight" | "weather"), _) => ("time of day and weather".into(), Some(Sel::Sky)),
        ("level.jsonc", Some(k), _) if !k.is_empty() => (k.to_string(), Some(Sel::Settings)),
        ("", ..) => (String::new(), None),
        _ => (e.file.clone(), Some(Sel::Settings)),
    }
}

fn timings(p: &testdrive::Progress) -> String {
    let ms = |d: Option<Duration>| d.map(|d| format!("{} ms", d.as_millis())).unwrap_or_else(|| "-".into());
    if p.applied.is_none() && p.in_race.is_none() {
        return String::new();
    }
    format!(" · level applied {} · in the race {} · driving {}", ms(p.applied), ms(p.in_race), ms(p.driving))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn a_problem_leads_to_its_thing() {
        let e = |f: &str, p: &str| LevelError { file: f.into(), path: p.into(), message: String::new() };
        assert!(matches!(place_of(&e("triggers/go.jsonc", "param/x")), (s, Some(Sel::Trigger(t))) if s == "Trigger go" && t == "go"));
        assert!(matches!(place_of(&e("level.jsonc", "volumes/cp1/radius")), (s, Some(Sel::Own(k, n))) if s == "cp1" && k == "volumes" && n == "cp1"));
        assert!(matches!(place_of(&e("level.jsonc", "world")), (_, Some(Sel::Settings))));
        assert!(matches!(place_of(&e("level.jsonc", "medals/silver")), (_, Some(Sel::Settings))));
        assert!(matches!(place_of(&e("level.jsonc", "routes/course/points")), (_, Some(Sel::Own(k, n))) if k == "routes" && n == "course"));
        assert!(matches!(place_of(&e("level.jsonc", "weather/strength")), (_, Some(Sel::Sky))));
        assert!(matches!(place_of(&e("", "")), (s, None) if s.is_empty()));
    }
}
