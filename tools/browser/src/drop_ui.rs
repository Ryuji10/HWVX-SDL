//! Files dropped on the window: looked at on a thread ([`install::recognise`]), put in the game at
//! once when there is nothing to ask, else shown in a list where what each is, whose and what it
//! is called can be changed first. Anything put in the game can be undone (the message it leaves,
//! or My game).

use crate::shell::{self, Page, main_button, weak};
use crate::Browser;
use eframe::egui::{self, Color32, RichText};
use hwvx_browser::art;
use hwvx_browser::content_music;
use hwvx_browser::install::{self, Context, Dropped, Rev, Use};
use std::path::{Path, PathBuf};
use std::sync::mpsc::{Receiver, TryRecvError, channel};
use std::time::{Duration, Instant};

#[derive(Default)]
pub(crate) struct DropState {
    /// dropped, not looked at yet (a drop of many files can take a few frames to arrive)
    waiting: Vec<PathBuf>,
    since: Option<Instant>,
    looking: Option<Receiver<Vec<Dropped>>>,
    pub list: Vec<Dropped>,
    thumbs: Vec<Option<egui::TextureHandle>>,
    /// the ones of `list` that had something to ask
    asked: std::collections::HashSet<usize>,
    error: Option<String>,
    /// a gadget's file, opened once it is there
    next: Option<PathBuf>,
    working: Option<Receiver<Result<(install::Undo, Vec<String>), String>>>,
}

/// The file a gadget dropped becomes.
fn writes_to(d: &Dropped, root: Option<&Path>) -> Option<PathBuf> {
    install::plan(d, root?).ok()?.into_iter().find_map(|w| if let install::Write::Gadget { to, .. } = w { Some(to) } else { None })
}

/// What a drop did, in a word or two: "Flames for the Sho-Stopper".
fn said(d: &Dropped) -> String {
    let file = || d.path.file_name().map(|n| n.to_string_lossy().into_owned()).unwrap_or_default();
    match &d.usage {
        Use::Paint { car, skin, .. } | Use::Colours { car, skin } => format!("the skin {skin} for the {}", art::car_name(*car)),
        Use::SkinPicture { car, skin } => format!("a menu picture for the {}'s {skin}", art::car_name(*car)),
        Use::MenuPicture { car, .. } => format!("a menu picture for the {}", art::car_name(*car)),
        Use::Texture { place, pack } => format!("{place} in the texture pack {pack}"),
        Use::TexturePack { name } => format!("the texture pack {name}"),
        Use::Level => format!("the level {}", d.note.rsplit(": ").next().unwrap_or("")),
        Use::Engine { car, rev, rpm } => format!("an engine sound for the {} ({} {rpm})", art::car_name(*car), rev.word()),
        Use::Music { song } => format!("{} as {}", file(), content_music::song_for(song).map_or(song.clone(), |s| s.label)),
        Use::Collectibles => "the hidden pickups list".into(),
        Use::Shop => "the shop's list".into(),
        Use::Rim { name } => format!("the rim {name}"),
        Use::Topper { name } => format!("the topper {name}"),
        Use::Scenery { name } => format!("{name} for your levels"),
        Use::Gadget { name, .. } => format!("the gadget {name}"),
        Use::GadgetFile => format!("the {}", d.note),
        Use::Nitro { name } => format!("the nitro look {name}"),
        Use::Car { name, .. } => format!("the car {name}"),
        Use::Mod => format!("the mod {}", if d.path.is_file() && !d.note.is_empty() { d.note.clone() } else { file() }),
        _ => file(),
    }
}

impl Browser {
    /// Files dropped (or --drop's): looked at once no more arrive.
    pub(crate) fn drop_files(&mut self, paths: Vec<PathBuf>) {
        if !paths.is_empty() {
            self.drop.waiting.extend(paths);
            self.drop.since = Some(Instant::now());
        }
    }

    pub(crate) fn drop_tick(&mut self, ctx: &egui::Context) {
        let dropped: Vec<PathBuf> = ctx.input(|i| i.raw.dropped_files.iter().map(|f| f.path().to_path_buf()).filter(|p| p.is_absolute()).collect());
        self.drop_files(dropped);
        // (the cars' paints being read still: a picture is told by them, so it waits for them)
        let early = self.mine.reading_art() && self.drop.since.is_some_and(|t| t.elapsed() < Duration::from_secs(20));
        if !early && self.drop.since.is_some_and(|t| t.elapsed() >= Duration::from_millis(120)) && self.drop.looking.is_none() && self.drop.working.is_none() {
            self.drop.since = None;
            let paths = std::mem::take(&mut self.drop.waiting);
            if self.data_pick.is_some() {
                // the screen that asks for the game: a drop answers it
                if let Some(p) = paths.first() {
                    self.pick_data(p);
                }
                return;
            }
            let (tx, rx) = channel();
            let (art, pack) = (self.mine.art.clone(), self.mine.pack().to_string());
            let car = (self.shell.page == Page::Cars).then_some(self.mine.car);
            let c = ctx.clone();
            std::thread::spawn(move || {
                let _ = tx.send(install::recognise(&paths, &Context { art: art.as_deref(), car, pack }));
                c.request_repaint();
            });
            self.drop.looking = Some(rx);
        } else if self.drop.since.is_some() {
            ctx.request_repaint_after(Duration::from_millis(40));
        }
        if let Some(rx) = self.drop.looking.take() {
            match rx.try_recv() {
                Err(TryRecvError::Empty) => {
                    self.drop.looking = Some(rx);
                    ctx.request_repaint_after(Duration::from_millis(50));
                }
                Err(TryRecvError::Disconnected) => self.toast("Those files could not be looked at.", true),
                Ok(l) => self.dropped(ctx, l),
            }
        }
        if let Some(rx) = self.drop.working.take() {
            match rx.try_recv() {
                Err(TryRecvError::Empty) => {
                    self.drop.working = Some(rx);
                    ctx.request_repaint_after(Duration::from_millis(50));
                }
                Err(TryRecvError::Disconnected) => self.drop.error = Some("it stopped half way: look at My game".into()),
                Ok(Err(e)) if self.drop.list.is_empty() => self.toast(e, true),
                Ok(Err(e)) => self.drop.error = Some(e),
                Ok(Ok((u, what))) => self.drop_done(u, what),
            }
        }
    }

    /// They are known: opened, put in place, or shown to be asked about.
    fn dropped(&mut self, ctx: &egui::Context, l: Vec<Dropped>) {
        let (open, rest): (Vec<Dropped>, Vec<Dropped>) = l.into_iter().partition(|d| d.usage.opens() && d.sure);
        if let Some(d) = open.first() {
            self.open_dropped(d);
        }
        if rest.is_empty() {
            return;
        }
        if rest.iter().all(|d| d.usage == Use::Nothing) && rest.len() == 1 {
            let d = &rest[0];
            self.toast(format!("{}: {}", d.path.file_name().unwrap_or_default().to_string_lossy(), d.note), true);
            return;
        }
        let root = self.shell.root();
        let clear = rest.iter().all(|d| d.sure && d.usage != Use::Nothing && root.as_ref().is_some_and(|r| self.plan_of(d, r).is_ok()));
        self.drop.error = None;
        if clear {
            self.put(rest, root.unwrap_or_default());
            return;
        }
        self.show_drop(ctx, rest);
    }

    fn show_drop(&mut self, ctx: &egui::Context, l: Vec<Dropped>) {
        self.drop.thumbs = l
            .iter()
            .map(|d| d.thumb.as_ref().map(|t| ctx.load_texture("dropped", egui::ColorImage::from_rgba_unmultiplied([t.w, t.h], &t.rgba), egui::TextureOptions::LINEAR)))
            .collect();
        self.drop.asked.clear();
        self.drop.list = l;
    }

    fn open_dropped(&mut self, d: &Dropped) {
        match d.usage {
            Use::OpenLevel => self.open_project(false, &d.path),
            Use::OpenMod => self.open_project(true, &d.path),
            Use::OpenDisc => self.open_extract(Some(&d.path)),
            Use::OpenMovie => {
                self.go(Page::Media);
                self.movies.audio_tab = false;
                self.open_video(&d.path);
            }
            _ => {}
        }
    }

    /// Where `d` goes in `root`; a shipped folder takes only what the game reads there.
    fn plan_of(&self, d: &Dropped, root: &Path) -> Result<Vec<install::Write>, String> {
        if self.shell.ship && matches!(d.usage, Use::MenuPicture { .. } | Use::Texture { .. } | Use::TexturePack { .. } | Use::Music { .. } | Use::Mod | Use::Car { .. }) {
            return Err("a build to share takes skins, rims, levels, engine sounds, hidden pickups and the shop: put this in My game".into());
        }
        install::plan(d, root)
    }

    /// A finished mod (an .xmod just made, or a mod's folder) into the game, as if dropped.
    pub(crate) fn put_mod(&mut self, p: &Path, name: &str) {
        let Some(root) = self.shell.own_dir.clone() else { return };
        self.shell.ship = false; // (mods go in the player's own game)
        self.put(vec![Dropped { path: p.to_path_buf(), usage: Use::Mod, choices: vec![], note: name.to_string(), sure: true, told: false, thumb: None }], root);
    }

    /// Puts them in the game's folder, on a thread.
    fn put(&mut self, l: Vec<Dropped>, root: PathBuf) {
        let mut writes = vec![];
        for d in &l {
            match self.plan_of(d, &root) {
                Ok(w) => writes.extend(w),
                Err(e) => return self.drop.error = Some(e),
            }
        }
        let what: Vec<String> = {
            let mut v: Vec<String> = vec![];
            for s in l.iter().filter(|d| d.usage != Use::Nothing && !d.usage.opens()).map(said) {
                if !v.contains(&s) {
                    v.push(s);
                }
            }
            v
        };
        let trash = self.mine.new_trash(&self.pref_dir());
        let game = self.args.game.clone().unwrap_or_else(crate::default_game);
        let game = hwvx_browser::resources::canonical(&game);
        let (tx, rx) = channel();
        let ctx = self.ctx.clone();
        let line = shell::done_line(&what, self.shell.root_name());
        std::thread::spawn(move || {
            let _ = tx.send(install::apply(&writes, &root, &trash, &game, &line).map(|u| (u, what)));
            ctx.request_repaint();
        });
        // (what it put on: shown on the car once it is there)
        if let Some((car, skin)) = l.iter().rev().find_map(|d| match &d.usage {
            Use::Paint { car, skin, .. } | Use::Colours { car, skin } if *car < art::num_cars() => Some((*car, skin.clone())), // (an own car isn't shown here)
            _ => None,
        }) {
            self.mine.wear_next = Some((car, skin));
        }
        self.drop.working = Some(rx);
        // (a gadget alone: its numbers next)
        self.drop.next = match &l[..] {
            [Dropped { usage: Use::Gadget { name, .. }, .. }] => writes_to(&l[0], self.shell.own_dir.as_deref()).filter(|_| !name.is_empty()),
            _ => None,
        };
    }

    fn drop_done(&mut self, u: install::Undo, what: Vec<String>) {
        self.drop.list.clear();
        self.drop.thumbs.clear();
        self.drop.error = None;
        if u.is_empty() {
            self.toast(if what.is_empty() { "Nothing to add." } else { "That is in the game already." }, false);
        } else {
            self.toast_done(u);
        }
        self.mine.refresh();
        self.version_note();
        if let Some(f) = self.drop.next.take() {
            self.go(Page::Game);
            self.gadget_open(&f);
        }
        if let Some((car, skin)) = self.mine.wear_next.take() {
            // the car, wearing it
            self.mine.car = car;
            self.mine.skin = Some(skin);
            self.go(Page::Cars);
        }
    }

    /// While files hang over the window: what letting go does.
    fn drop_over(&mut self, ctx: &egui::Context) {
        let n = ctx.input(|i| i.raw.hovered_files.len());
        if n == 0 {
            return;
        }
        let names: Vec<String> = ctx.input(|i| i.raw.hovered_files.iter().filter_map(|f| f.path.as_ref()?.file_name().map(|n| n.to_string_lossy().into_owned())).take(4).collect());
        let rect = ctx.content_rect();
        let p = ctx.layer_painter(egui::LayerId::new(egui::Order::Foreground, egui::Id::unique("dropping")));
        p.rect_filled(rect, 0.0, Color32::from_black_alpha(190));
        p.rect_stroke(rect.shrink(16.0), 14.0, egui::Stroke::new(3.0, shell::ACCENT), egui::StrokeKind::Inside);
        let title = if self.data_pick.is_some() { "Let go to use this copy of the game".to_string() } else { format!("Let go to add {} to {}", install::plural(n, "file"), self.shell.root_name()) };
        p.text(rect.center() - egui::vec2(0.0, 16.0), egui::Align2::CENTER_CENTER, title, egui::FontId::proportional(26.0), Color32::WHITE);
        p.text(rect.center() + egui::vec2(0.0, 18.0), egui::Align2::CENTER_CENTER, names.join(",  "), egui::FontId::proportional(14.0), Color32::from_gray(190));
    }

    /// The list of what was dropped, where something is to be asked.
    pub(crate) fn drop_window(&mut self, ctx: &egui::Context) {
        self.drop_over(ctx);
        if self.drop.list.is_empty() {
            if self.drop.looking.is_some() || self.drop.working.is_some() || self.drop.since.is_some_and(|t| t.elapsed() > Duration::from_millis(300)) {
                egui::Area::new(egui::Id::unique("drop-busy")).anchor(egui::Align2::CENTER_CENTER, [0.0, 0.0]).order(egui::Order::Foreground).show(ctx, |ui| {
                    shell::card(ui, |ui| {
                        ui.horizontal(|ui| {
                            ui.spinner();
                            ui.label(if self.drop.working.is_some() { "Putting it in place…" } else { "Looking at the files…" });
                        });
                    });
                });
            }
            return;
        }
        let mut list = std::mem::take(&mut self.drop.list);
        let root = self.shell.root();
        let mut problems: Vec<Option<String>> = vec![];
        let mut plans = vec![];
        for d in &list {
            let p = if d.usage == Use::Nothing || d.usage.opens() { Ok(vec![]) } else { root.as_ref().map_or(Err("no folder to put it in".into()), |r| self.plan_of(d, r)) };
            problems.push(p.as_ref().err().cloned());
            plans.push(p.unwrap_or_default());
        }
        for (i, twice) in install::doubles(&plans).into_iter().enumerate() {
            if twice {
                problems[i].get_or_insert("another of these files goes to the same place: give it another name or texture".into());
            }
        }
        let used = list.iter().filter(|d| d.usage != Use::Nothing).count();
        let ready = used > 0 && problems.iter().all(Option::is_none) && self.drop.working.is_none();
        let (mut add, mut cancel) = (false, false);
        let art = self.mine.art.clone();
        let r = egui::Modal::new(egui::Id::unique("dropped")).frame(egui::Frame::popup(&ctx.global_style()).inner_margin(18)).show(ctx, |ui| {
            ui.set_width(860.0_f32.min(ctx.content_rect().width() - 60.0));
            ui.heading(if list.len() == 1 { "What is this file for?".to_string() } else { format!("What are these {} files for?", list.len()) });
            weak(ui, "This is the editor's best guess. Change what isn't right.");
            ui.add_space(4.0);
            egui::ScrollArea::vertical().max_height((ctx.content_rect().height() - 260.0).max(160.0)).show(ui, |ui| {
                let clear = |i: usize, d: &Dropped| d.sure && d.usage != Use::Nothing && problems[i].is_none();
                for (i, d) in list.iter_mut().enumerate() {
                    if !(self.drop.asked.contains(&i) || !clear(i, d)) {
                        continue;
                    }
                    self.drop.asked.insert(i); // (it stays up once its question is answered)
                    one_dropped(ui, i, d, self.drop.thumbs.get(i).and_then(Option::as_ref), problems[i].as_deref(), art.as_deref());
                }
                let rest = list.len() - self.drop.asked.len();
                if rest > 0 {
                    ui.add_space(4.0);
                    egui::CollapsingHeader::new(format!("{} clear", if rest == 1 { "1 more is".to_string() } else { format!("{rest} more are") })).default_open(false).show(ui, |ui| {
                        for (i, d) in list.iter_mut().enumerate().filter(|(i, _)| !self.drop.asked.contains(i)) {
                            one_dropped(ui, i, d, self.drop.thumbs.get(i).and_then(Option::as_ref), problems[i].as_deref(), art.as_deref());
                        }
                    });
                }
            });
            ui.add_space(6.0);
            self.target_line(ui);
            if let Some(e) = &self.drop.error {
                ui.colored_label(shell::BAD, e);
            }
            ui.add_space(6.0);
            ui.horizontal(|ui| {
                let label = if used > 0 && list.iter().all(|d| d.usage == Use::Nothing || d.usage.opens()) { "Open".to_string() } else { format!("Add {}", if used == 1 { "it".into() } else { format!("{used} files") }) };
                add = ui.add_enabled(ready, main_button(label)).clicked() || (ready && ui.input(|i| i.key_pressed(egui::Key::Enter)) && !ctx.egui_wants_keyboard_input());
                cancel = ui.button("Cancel").clicked();
                if self.drop.working.is_some() {
                    ui.spinner();
                }
            });
        });
        // (a click beside it is not a cancel: the choices made would be gone)
        cancel |= ctx.input(|i| i.key_pressed(egui::Key::Escape)) && r.is_top_modal && self.drop.working.is_none();
        self.drop.list = list;
        if cancel {
            self.drop.list.clear();
            self.drop.thumbs.clear();
            self.drop.error = None;
        } else if add {
            self.drop.error = None;
            let l = self.drop.list.clone();
            let open: Vec<Dropped> = l.iter().filter(|d| d.usage.opens()).cloned().collect();
            let rest: Vec<Dropped> = l.into_iter().filter(|d| !d.usage.opens() && d.usage != Use::Nothing).collect();
            if rest.is_empty() {
                self.drop.list.clear();
            } else {
                self.put(rest, root.unwrap_or_default());
            }
            if let Some(d) = open.first() {
                self.open_dropped(d);
            }
        }
    }

    /// Asks about files chosen in a dialog as if they were dropped.
    pub(crate) fn add_files(&mut self) {
        self.ask_then(hwvx_browser::data_dir::choose_files, |b, r| match r {
            Ok(v) => b.drop_files(v),
            Err(e) => b.toast(e, true),
        });
    }

}

/// One file of the list: its picture, what it is taken for, what is wrong with that.
fn one_dropped(ui: &mut egui::Ui, i: usize, d: &mut Dropped, thumb: Option<&egui::TextureHandle>, problem: Option<&str>, art: Option<&art::CarArt>) {
    shell::card(ui, |ui| {
        ui.set_width(ui.available_width());
        ui.horizontal_top(|ui| {
            let (rect, _) = ui.allocate_exact_size(egui::vec2(84.0, 64.0), egui::Sense::hover());
            ui.painter().rect_filled(rect, 4.0, shell::back_color());
            match thumb {
                Some(t) => {
                    let s = t.size_vec2();
                    let k = (rect.width() / s.x).min(rect.height() / s.y);
                    ui.painter().image(t.id(), egui::Rect::from_center_size(rect.center(), s * k), egui::Rect::from_min_max(egui::pos2(0.0, 0.0), egui::pos2(1.0, 1.0)), Color32::WHITE);
                }
                None => {
                    let icon = match d.usage {
                        Use::Engine { .. } | Use::Music { .. } => "🎵",
                        Use::Mod | Use::OpenMod | Use::Car { .. } | Use::Rim { .. } | Use::Topper { .. } | Use::Scenery { .. } | Use::Gadget { .. } | Use::GadgetFile | Use::Nitro { .. } => "📦",
                        _ => "📄",
                    };
                    ui.painter().text(rect.center(), egui::Align2::CENTER_CENTER, icon, egui::FontId::proportional(26.0), Color32::GRAY);
                }
            }
            ui.vertical(|ui| {
                ui.add(egui::Label::new(RichText::new(d.path.file_name().unwrap_or_default().to_string_lossy()).strong()).truncate());
                if !d.note.is_empty() {
                    ui.add(egui::Label::new(RichText::new(&d.note).small().weak()).truncate());
                }
                ui.push_id(i, |ui| usage_fields(ui, d, art));
                if let Some(e) = problem {
                    ui.colored_label(shell::WARN, e);
                }
            });
        });
    });
}

pub(crate) fn car_picker(ui: &mut egui::Ui, id: &str, car: &mut usize) {
    car_picker_of(ui, id, car, (0..art::num_cars()).collect());
}

/// The same, of these cars.
fn car_picker_of(ui: &mut egui::Ui, id: &str, car: &mut usize, mut all: Vec<usize>) {
    egui::ComboBox::from_id_salt(id).selected_text(if art::is_car(*car) { art::car_name(*car) } else { "pick a car" }).height(360.0).width(150.0).show_ui(ui, |ui| {
        all.sort_by_key(|c| art::car_name(*c));
        for c in all {
            ui.selectable_value(car, c, art::car_name(c));
        }
    });
}

/// What one file is used as, and what that use needs to know.
fn usage_fields(ui: &mut egui::Ui, d: &mut Dropped, art: Option<&art::CarArt>) {
    ui.horizontal_wrapped(|ui| {
        let mut pick = None;
        egui::ComboBox::from_id_salt("use").selected_text(d.usage.label()).width(170.0).height(320.0).show_ui(ui, |ui| {
            for u in &d.choices {
                if ui.selectable_label(d.usage.label() == u.label(), u.label()).clicked() && d.usage.label() != u.label() {
                    pick = Some(u.clone());
                }
            }
        });
        if let Some(mut u) = pick {
            // the car and the name already chosen go along
            let (car, skin) = match &d.usage {
                Use::Paint { car, skin, .. } | Use::Colours { car, skin } | Use::SkinPicture { car, skin } => (Some(*car), Some(skin.clone())),
                Use::MenuPicture { car, .. } | Use::Engine { car, .. } => (Some(*car), None),
                _ => (None, None),
            };
            match &mut u {
                Use::Paint { car: c, skin: s, .. } | Use::Colours { car: c, skin: s } | Use::SkinPicture { car: c, skin: s } => {
                    *c = car.unwrap_or(*c);
                    if let Some(k) = skin {
                        *s = k;
                    }
                }
                Use::MenuPicture { car: c, .. } | Use::Engine { car: c, .. } => *c = car.unwrap_or(*c),
                _ => {}
            }
            d.usage = u;
        }
        let name_box = |ui: &mut egui::Ui, s: &mut String, hint: &str| ui.add(egui::TextEdit::singleline(s).desired_width(150.0).hint_text(hint));
        match &mut d.usage {
            Use::Paint { car, skin, texture } => {
                ui.label("for the");
                let was = *car;
                car_picker_of(ui, "car", car, art::all_cars());
                if *car != was
                    && let Some(t) = art::own_car(*car).map(|c| c.body).or_else(|| art.and_then(|a| a.body(*car)).map(|t| t.number))
                {
                    *texture = t;
                }
                ui.label("named");
                name_box(ui, skin, "the skin's name");
                let numbers: Vec<u32> = art::own_car(*car).map_or_else(|| art.map(|a| a.of(*car).map(|t| t.number).collect()).unwrap_or_default(), |c| (0..c.pictures).collect());
                if numbers.len() > 1 {
                    ui.label("on");
                    let body = art::own_car(*car).map(|c| c.body).or_else(|| art.and_then(|a| a.body(*car)).map(|t| t.number));
                    let what = |n: u32| if Some(n) == body { format!("its body ({n})") } else { format!("texture {n}") };
                    egui::ComboBox::from_id_salt("texture").selected_text(what(*texture)).show_ui(ui, |ui| {
                        for n in numbers {
                            ui.selectable_value(texture, n, what(n));
                        }
                    });
                }
            }
            Use::Colours { car, skin } | Use::SkinPicture { car, skin } => {
                ui.label("for the");
                car_picker_of(ui, "car", car, art::all_cars());
                ui.label("named");
                name_box(ui, skin, "the skin's name");
            }
            Use::MenuPicture { car, pack } => {
                ui.label("for the");
                car_picker(ui, "car", car);
                ui.label("in the pack");
                name_box(ui, pack, "a texture pack's name");
            }
            Use::Texture { pack, place } => {
                ui.label("in the pack");
                name_box(ui, pack, "a texture pack's name");
                ui.label("as");
                ui.add(egui::TextEdit::singleline(place).desired_width(200.0).hint_text("HW_Cars/car_9/1.png"));
            }
            Use::TexturePack { name } => {
                ui.label("named");
                name_box(ui, name, "a name");
            }
            Use::Engine { car, rev, rpm } => {
                ui.label("for the");
                car_picker(ui, "car", car);
                egui::ComboBox::from_id_salt("rev").selected_text(rev.label()).show_ui(ui, |ui| {
                    for r in Rev::ALL {
                        ui.selectable_value(rev, r, r.label());
                    }
                });
                ui.label("at");
                ui.add(egui::DragValue::new(rpm).range(100..=60000).speed(50.0).suffix(" rpm"));
            }
            Use::Music { song } => {
                ui.label("instead of");
                song_picker(ui, song);
            }
            Use::Rim { name } | Use::Topper { name } | Use::Scenery { name } | Use::Nitro { name } => {
                ui.label("named");
                name_box(ui, name, "its name");
            }
            Use::Gadget { name, kind } => {
                ui.label("named");
                name_box(ui, name, "the gadget's name");
                ui.label("that is a");
                crate::gadget_ui::kind_picker(ui, kind);
            }
            Use::Car { name, base } => {
                ui.label("named");
                name_box(ui, name, "the car's name");
                ui.label("that drives like the");
                car_picker_of(ui, "car", base, (0..hwvx_browser::cars::RETAIL.len()).collect()); // (a mod's car can be made from these, not from the prototype's)
            }
            _ => {}
        }
    });
}

pub(crate) fn song_picker(ui: &mut egui::Ui, song: &mut String) {
    let all = content_music::base_songs();
    let now = all.iter().find(|s| s.key() == *song).map_or("pick a song".to_string(), |s| s.label.clone());
    egui::ComboBox::from_id_salt("song").selected_text(now).width(260.0).height(360.0).show_ui(ui, |ui| {
        let mut group = "";
        for s in &all {
            if s.group != group {
                group = s.group;
                ui.label(RichText::new(group).small().weak());
            }
            ui.selectable_value(song, s.key(), &s.label);
        }
    });
}
