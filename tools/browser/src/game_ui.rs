//! What the player has added to the game ([`Browser::game_page`], My game) and the Cars page: every
//! car with its picture, the skins it has, tried on in the 3D view as they are painted, new ones
//! made from its own paint or by picking colours, and its engine sounds.

use crate::shell::{self, Page, card, main_button, weak, weak_small};
use crate::{Browser, Pending};
use eframe::egui::{self, Color32, RichText};
use hwvx_browser::art::{self, CarArt, Image};
use hwvx_browser::install::{self, Group, Installed, Undo};
use serde_json::{Value, json};
use std::collections::HashMap;
use std::path::{Path, PathBuf};
use std::sync::Arc;
use std::sync::mpsc::{Receiver, TryRecvError, channel};
use std::time::{Duration, Instant, SystemTime};

/// How often the folder is looked at again while a page that shows it is up: a picture saved in a
/// paint program shows on the car by itself.
const LOOK_EVERY: Duration = Duration::from_millis(1200);

type Pictures = Vec<(PathBuf, SystemTime, Image)>;

/// A colour skin being made or changed.
#[derive(Clone, Default)]
pub(crate) struct Colors {
    car: usize,
    name: String,
    /// (the paint's colour, what it becomes, how far around it on the colour wheel)
    rows: Vec<([u8; 3], [u8; 3], f32)>,
    /// the rest of the file as it was read
    rest: Value,
    /// changed at, not written yet
    changed: Option<Instant>,
}

#[derive(Default)]
pub(crate) struct Mine {
    pub list: Vec<Installed>,
    /// the folder `list` is of
    of: Option<PathBuf>,
    looking: Option<(PathBuf, Receiver<(Vec<Installed>, Pictures, String)>)>,
    looked: Option<Instant>,
    pictures: HashMap<PathBuf, (SystemTime, egui::TextureHandle)>,
    pack: String,
    undos: Vec<(u64, Undo)>,
    next: u64,
    // the cars' own art, from the game's files
    pub art: Option<Arc<CarArt>>,
    art_for: Option<PathBuf>,
    art_rx: Option<Receiver<Result<CarArt, String>>>,
    pub art_error: Option<String>,
    menu: Vec<Option<egui::TextureHandle>>,
    // the Cars page
    pub car: usize,
    /// the skin tried on (None: as it comes)
    pub skin: Option<String>,
    pub wear_next: Option<(usize, String)>,
    worn: Option<(usize, Option<String>, PathBuf, String)>,
    find: String,
    new_skin: String,
    pub colors: Option<Colors>,
    rename: Option<(PathBuf, String)>,
    only: Option<Group>,
    /// a menu picture being taken: the folder it is made in, the file it goes to, the skin's name
    shot: Option<(PathBuf, PathBuf, String)>,
}

impl Mine {
    /// Looked at again as soon as can be.
    pub fn refresh(&mut self) {
        self.looked = None;
    }

    pub fn reading_art(&self) -> bool {
        self.art_rx.is_some()
    }

    pub fn pack(&self) -> &str {
        &self.pack
    }

    pub fn keep_undo(&mut self, u: Undo) -> Option<u64> {
        if u.is_empty() {
            return None;
        }
        self.next += 1;
        self.undos.push((self.next, u));
        Some(self.next)
    }

    /// A folder of its own for what a change replaces or takes out. Kept two weeks.
    pub fn new_trash(&mut self, pref: &Path) -> PathBuf {
        self.next += 1;
        let t = SystemTime::now().duration_since(SystemTime::UNIX_EPOCH).map(|d| d.as_millis()).unwrap_or(0);
        pref.join("replaced").join(format!("{t}-{}", self.next))
    }

    pub fn skins_of(&self, car: usize) -> impl Iterator<Item = &Installed> {
        self.list.iter().filter(move |i| i.group == Group::Skins && i.car == Some(car))
    }

    pub fn picture(&self, p: &Path) -> Option<&egui::TextureHandle> {
        self.pictures.get(p).map(|x| &x.1)
    }
}

/// Clears out what was replaced or taken out more than two weeks ago (at the start).
pub(crate) fn empty_trash(pref: PathBuf) {
    std::thread::spawn(move || {
        for e in std::fs::read_dir(pref.join("replaced")).into_iter().flatten().flatten() {
            let old = e.metadata().and_then(|m| m.modified()).ok().and_then(|t| t.elapsed().ok()).is_some_and(|d| d > Duration::from_secs(14 * 86400));
            if old {
                let _ = std::fs::remove_dir_all(e.path());
            }
        }
    });
}

fn skin_there(root: &Path, car: usize, name: &str) -> bool {
    let d = root.join(install::SKINS).join(art::car_name(car));
    d.join(name).is_dir() || d.join(format!("{name}.json")).is_file()
}

fn hex(c: [u8; 3]) -> String {
    format!("#{:02X}{:02X}{:02X}", c[0], c[1], c[2])
}

fn unhex(s: &str) -> Option<[u8; 3]> {
    let s = s.trim().trim_start_matches('#');
    let n = u32::from_str_radix(s, 16).ok().filter(|_| s.len() == 6)?;
    Some([(n >> 16) as u8, (n >> 8) as u8, n as u8])
}

fn texture(ctx: &egui::Context, name: &str, i: &Image) -> egui::TextureHandle {
    ctx.load_texture(name, egui::ColorImage::from_rgba_unmultiplied([i.w, i.h], &i.rgba[..i.w * i.h * 4]), egui::TextureOptions::LINEAR)
}

/// A picture in a box, whole, its shape kept.
fn picture_in(ui: &egui::Ui, rect: egui::Rect, t: Option<&egui::TextureHandle>, dim: bool) {
    ui.painter().rect_filled(rect, 4.0, shell::back_color());
    if let Some(t) = t {
        let s = t.size_vec2();
        let k = (rect.width() / s.x).min(rect.height() / s.y);
        let r = egui::Rect::from_center_size(rect.center(), s * k);
        ui.painter().image(t.id(), r, egui::Rect::from_min_max(egui::pos2(0.0, 0.0), egui::pos2(1.0, 1.0)), if dim { Color32::from_gray(110) } else { Color32::WHITE });
    }
}

impl Browser {
    // ---- every frame ---------------------------------------------------------------------------

    pub(crate) fn mine_tick(&mut self, ctx: &egui::Context) {
        self.art_tick(ctx);
        // the folder, on a thread
        if let Some((of, rx)) = self.mine.looking.take() {
            match rx.try_recv() {
                Err(TryRecvError::Empty) => self.mine.looking = Some((of, rx)),
                Err(TryRecvError::Disconnected) => {}
                Ok((list, pics, pack)) => {
                    for (p, at, img) in pics {
                        let t = texture(ctx, "own", &img);
                        self.mine.pictures.insert(p, (at, t));
                    }
                    self.mine.list = list;
                    self.mine.of = Some(of);
                    self.mine.pack = pack;
                    // (a skin that was taken out, or undone, isn't worn any more)
                    let car = self.mine.car;
                    if let Some(n) = self.mine.skin.clone()
                        && self.mine.colors.as_ref().is_none_or(|c| c.changed.is_none())
                        && !self.mine.skins_of(car).any(|s| s.title == n)
                        && !self.shell.root().is_some_and(|r| skin_there(&r, car, &n))
                    {
                        self.mine.skin = None;
                        self.mine.colors = None;
                    }
                    // (the 3D view reads its skins again if a file changed)
                    if self.shell.page == Page::Cars {
                        self.wear();
                    }
                    ctx.request_repaint();
                }
            }
        }
        let shown = matches!(self.shell.page, Page::Game | Page::Cars) && !ctx.input(|i| i.viewport().minimized.unwrap_or(false));
        let due = match self.mine.looked {
            None => true,
            Some(t) => shown && t.elapsed() >= LOOK_EVERY,
        };
        if due
            && self.mine.looking.is_none()
            && let Some(root) = self.shell.root()
        {
            self.mine.looked = Some(Instant::now());
            let (tx, rx) = channel();
            let have: HashMap<PathBuf, SystemTime> = self.mine.pictures.iter().map(|(p, x)| (p.clone(), x.0)).collect();
            let (r, own, ctx) = (root.clone(), self.shell.own_dir.clone(), ctx.clone());
            std::thread::spawn(move || {
                let list = install::list(&r);
                let mut pics = vec![];
                for p in list.iter().filter_map(|i| i.picture.as_ref()) {
                    let Ok(at) = std::fs::metadata(p).and_then(|m| m.modified()) else { continue };
                    if have.get(p) != Some(&at)
                        && let Ok(img) = install::read_picture(p)
                    {
                        pics.push((p.clone(), at, install::thumbnail(&img, 180)));
                    }
                }
                let pack = own.map(|o| install::pack_in_use(&o)).unwrap_or_default();
                let _ = tx.send((list, pics, pack));
                ctx.request_repaint();
            });
            self.mine.looking = Some((root, rx));
        }
        if shown {
            ctx.request_repaint_after(LOOK_EVERY);
        }
        self.colors_write(ctx, false);
    }

    /// The cars' pictures and paints, from the game's own files, once they are known.
    fn art_tick(&mut self, ctx: &egui::Context) {
        let data = self.args.data.clone().or_else(|| self.hello["data"].as_str().map(PathBuf::from));
        if let Some(d) = data
            && self.mine.art_for.as_ref() != Some(&d)
        {
            self.mine.art_for = Some(d.clone());
            self.mine.art = None;
            self.mine.menu.clear();
            let (tx, rx) = channel();
            let ctx = ctx.clone();
            std::thread::spawn(move || {
                // (a file of the game that is not as it should be is an error, not the end)
                let r = std::panic::catch_unwind(|| CarArt::read(&d)).unwrap_or_else(|_| Err("the cars' textures can't be read".into()));
                let _ = tx.send(r);
                ctx.request_repaint();
            });
            self.mine.art_rx = Some(rx);
        }
        if let Some(rx) = self.mine.art_rx.take() {
            match rx.try_recv() {
                Err(TryRecvError::Empty) => self.mine.art_rx = Some(rx),
                Err(TryRecvError::Disconnected) => {}
                Ok(Err(e)) => self.mine.art_error = Some(e),
                Ok(Ok(a)) => {
                    self.mine.menu = a.pictures.iter().map(|p| p.as_ref().map(|i| texture(ctx, "menu", i))).collect();
                    self.mine.art = Some(Arc::new(a));
                    self.mine.art_error = None;
                }
            }
        }
    }

    // ---- the car on show ------------------------------------------------------------------------

    /// The Cars page is up (or another car picked): the 3D view shows it.
    pub(crate) fn cars_shown(&mut self) {
        let car = self.mine.car;
        if car >= hwvx_browser::cars::RETAIL.len() {
            return;
        }
        let pack = format!("car_{car}");
        let on = self.outline.as_ref().is_some_and(|o| o.info["archive"].as_str() == Some("HW_Cars") && o.pack.ends_with(&pack)) && self.world.status.is_null();
        let coming = self.pending.values().any(|(p, _)| matches!(p, Pending::Load));
        if !on && !coming && self.viewer.is_some() {
            self.load("HW_Cars", "car", car as u64);
        }
        self.wear();
    }

    pub(crate) fn pick_car(&mut self, car: usize, skin: Option<String>) {
        self.colors_write(&self.ctx.clone(), true);
        if car != self.mine.car {
            self.mine.colors = None;
        }
        self.mine.car = car;
        self.mine.skin = skin;
        self.cars_shown();
    }

    /// The car on show puts on the skin picked, from the folder on show, with the pack in use. Asked
    /// again and again as well: the game looks whether a file changed.
    pub(crate) fn wear(&mut self) {
        if self.viewer.is_none() || self.shell.page != Page::Cars {
            return;
        }
        let Some(root) = self.shell.root() else { return };
        let car = self.mine.car;
        let mut a = json!({
            "car": car,
            "skin": self.mine.skin,
            "skins": root.join(install::SKINS).display().to_string(),
        });
        let pack = if self.shell.ship { String::new() } else { self.mine.pack.clone() };
        let now = (car, self.mine.skin.clone(), root.clone(), pack.clone());
        let packs_changed = self.mine.worn.as_ref().is_none_or(|w| w.2 != root || w.3 != pack);
        if packs_changed
            && let Some(own) = &self.shell.own_dir
            && own.join(install::PACKS).is_dir()
        {
            a["texturepacks"] = json!(own.join(install::PACKS).display().to_string());
            a["texturepack"] = json!(if own.join(install::PACKS).join(&pack).is_dir() { pack } else { String::new() });
        }
        if self.request("skin", a, Pending::Quiet) {
            self.mine.worn = Some(now);
        }
    }

    /// The game behind the 3D view is a new one: it wears nothing yet.
    pub(crate) fn worn_forgotten(&mut self) {
        self.mine.worn = None;
    }

    // ---- undo -----------------------------------------------------------------------------------

    pub(crate) fn undo_change(&mut self, id: u64) {
        let Some(i) = self.mine.undos.iter().position(|u| u.0 == id) else { return };
        let (_, u) = self.mine.undos.remove(i);
        match install::undo(&u) {
            Ok(()) => self.toast(format!("Undone: {}", lower(&u.what)), false),
            Err(e) => self.toast(e, true),
        }
        self.mine.colors = None;
        self.mine.refresh();
    }

    fn take_out(&mut self, i: &Installed) {
        let trash = self.mine.new_trash(&self.pref_dir());
        match install::remove(i, &trash) {
            Ok(mut u) => {
                if self.mine.skin.as_deref() == Some(i.title.as_str()) && i.car == Some(self.mine.car) {
                    self.mine.skin = None;
                    self.mine.colors = None;
                }
                u.what = format!("Took out {}", i.title);
                self.toast_done(u);
            }
            Err(e) => self.toast(e, true),
        }
        self.mine.refresh();
    }

    // ---- My game --------------------------------------------------------------------------------

    pub(crate) fn game_page(&mut self, ui: &mut egui::Ui) {
        ui.add_space(8.0);
        ui.horizontal(|ui| {
            ui.label(RichText::new(if self.shell.ship { "What the build comes with" } else { "What you have added to the game" }).size(24.0).strong());
            ui.with_layout(egui::Layout::right_to_left(egui::Align::Center), |ui| {
                if ui.add(main_button("+ Add files…")).on_hover_text("or drop them anywhere in this window").clicked() {
                    self.add_files();
                }
                if let Some((id, u)) = self.mine.undos.last().map(|u| (u.0, u.1.what.clone()))
                    && ui.button("↶ Undo").on_hover_text(u).clicked()
                {
                    self.undo_change(id);
                }
            });
        });
        self.target_line(ui);
        ui.add_space(4.0);
        ui.horizontal_wrapped(|ui| {
            let n = |g: Group| self.mine.list.iter().filter(|i| i.group == g).count();
            let all = self.mine.list.len();
            let mut only = self.mine.only;
            ui.selectable_value(&mut only, None, format!("Everything ({all})"));
            for g in Group::ALL {
                ui.selectable_value(&mut only, Some(g), format!("{} ({})", g.label(), n(g)));
            }
            self.mine.only = only;
        });
        ui.separator();
        let list = std::mem::take(&mut self.mine.list);
        let mut act = None;
        let known = self.mine.of.is_some();
        egui::ScrollArea::vertical().auto_shrink([false, false]).show(ui, |ui| {
            for g in Group::ALL {
                if self.mine.only.is_some_and(|o| o != g) {
                    continue;
                }
                let of: Vec<&Installed> = list.iter().filter(|i| i.group == g).collect();
                ui.add_space(4.0);
                ui.horizontal(|ui| {
                    ui.strong(g.label());
                    if of.is_empty() {
                        weak(ui, if known { "none yet" } else { "looking…" });
                    }
                    if g == Group::Nitro && !self.shell.ship && ui.small_button("New nitro look...").on_hover_text("pick its colors").clicked() {
                        self.nitro_open(None);
                    }
                    if g == Group::Pickups && ui.small_button("Shop prices...").on_hover_text("what the shop sells, and for how many gears").clicked() {
                        self.shop_open();
                    }
                });
                if of.is_empty() {
                    weak_small(ui, g.how().into());
                }
                let wide = ((ui.available_width() + 8.0) / 330.0).floor().max(1.0);
                let w = (ui.available_width() - (wide - 1.0) * 8.0) / wide - 1.0;
                for row in of.chunks(wide as usize) {
                    ui.horizontal_top(|ui| {
                        for i in row {
                            if let Some(a) = self.installed_card(ui, i, w) {
                                act = Some((a, (*i).clone()));
                            }
                        }
                    });
                }
                ui.add_space(6.0);
            }
        });
        self.mine.list = list;
        if let Some((a, i)) = act {
            self.installed_do(a, &i);
        }
    }

    fn installed_card(&mut self, ui: &mut egui::Ui, i: &Installed, w: f32) -> Option<Do> {
        let mut act = None;
        ui.allocate_ui(egui::vec2(w, 76.0), |ui| {
            card(ui, |ui| {
                ui.set_width(w - 26.0);
                ui.set_height(52.0);
                ui.horizontal_top(|ui| {
                    let (rect, _) = ui.allocate_exact_size(egui::vec2(78.0, 52.0), egui::Sense::hover());
                    let menu = i.car.and_then(|c| self.mine.menu.get(c)).and_then(Option::as_ref);
                    let own = i.picture.as_ref().and_then(|p| self.mine.picture(p));
                    picture_in(ui, rect, own.or(menu), own.is_none() && i.group == Group::Skins);
                    if own.or(menu).is_none() {
                        let icon = match i.group {
                            Group::Packs => "🖼",
                            Group::Levels => "🏁",
                            Group::Engines => "🔊",
                            Group::Mods => "📦",
                            _ => "🔑",
                        };
                        ui.painter().text(rect.center(), egui::Align2::CENTER_CENTER, icon, egui::FontId::proportional(22.0), Color32::GRAY);
                    }
                    ui.vertical(|ui| {
                        ui.spacing_mut().item_spacing.y = 2.0;
                        if self.mine.rename.as_ref().is_some_and(|r| r.0 == i.path) {
                            let r = self.mine.rename.as_mut().unwrap();
                            let e = ui.text_edit_singleline(&mut r.1);
                            e.request_focus();
                            if ui.input(|k| k.key_pressed(egui::Key::Enter)) {
                                act = Some(Do::Renamed(r.1.clone()));
                            } else if ui.input(|k| k.key_pressed(egui::Key::Escape)) || e.clicked_elsewhere() {
                                self.mine.rename = None;
                            }
                        } else {
                            ui.add(egui::Label::new(RichText::new(&i.title).strong()).truncate());
                        }
                        match &i.error {
                            Some(e) => ui.add(egui::Label::new(RichText::new(e).small().color(shell::BAD)).truncate()).on_hover_text(e),
                            None => ui.add(egui::Label::new(RichText::new(&i.detail).small().weak()).truncate()),
                        };
                        ui.horizontal(|ui| {
                            ui.spacing_mut().item_spacing.x = 5.0;
                            if !i.convert.is_empty() {
                                if ui.add(main_button("Fix it").small()).on_hover_text("makes a .png of it; your picture stays too").clicked() {
                                    act = Some(Do::Convert);
                                }
                            } else if i.car.is_some_and(|c| c < art::num_cars()) && i.group == Group::Skins && ui.small_button("Try on").clicked() {
                                act = Some(Do::Wear);
                            }
                            if matches!(i.group, Group::Gadgets | Group::Nitro) && i.error.is_none() && ui.small_button("Change...").clicked() {
                                act = Some(Do::Change);
                            }
                            if let Some(mut on) = i.on {
                                if i.group == Group::Mods && ui.checkbox(&mut on, "on").changed() {
                                    act = Some(Do::Turn(on));
                                } else if i.group == Group::Packs && ui.selectable_label(on, if on { "in use" } else { "Use" }).clicked() {
                                    act = Some(Do::Turn(!on));
                                }
                            }
                            ui.menu_button("⋯", |ui| {
                                if ui.button("Show in its folder").clicked() {
                                    act = Some(Do::Show);
                                    ui.close();
                                }
                                if matches!(i.group, Group::Skins | Group::Packs | Group::Rims | Group::Toppers | Group::Scenery | Group::Nitro) && ui.button("Rename…").clicked() {
                                    act = Some(Do::Rename);
                                    ui.close();
                                }
                                if ui.button("Take out").on_hover_text("it can be undone").clicked() {
                                    act = Some(Do::TakeOut);
                                    ui.close();
                                }
                            });
                        });
                    });
                });
            });
        });
        act
    }

    fn installed_do(&mut self, a: Do, i: &Installed) {
        let own = self.shell.own_dir.clone();
        match a {
            Do::Wear => {
                self.mine.car = i.car.unwrap_or(0);
                self.mine.skin = Some(i.title.clone());
                self.mine.colors = None;
                self.go(Page::Cars);
            }
            Do::Show => {
                let p = if i.path.is_dir() { i.path.clone() } else { i.path.parent().map(Path::to_path_buf).unwrap_or_default() };
                self.show_file(&p);
            }
            Do::Rename => self.mine.rename = Some((i.path.clone(), i.title.clone())),
            Do::Renamed(to) => {
                self.mine.rename = None;
                match install::rename(i, &to) {
                    Ok(_) => {
                        if self.mine.skin.as_deref() == Some(i.title.as_str()) && i.car == Some(self.mine.car) {
                            self.mine.skin = Some(install::safe_name(&to, &i.title));
                            self.mine.colors = None;
                        }
                        // (the pack in use goes by its name)
                        if i.group == Group::Packs && i.on == Some(true) && let Some(o) = &own {
                            let _ = install::use_pack(o, &install::safe_name(&to, ""));
                        }
                    }
                    Err(e) => self.toast(e, true),
                }
                self.mine.refresh();
            }
            Do::TakeOut => self.take_out(i),
            Do::Change if i.group == Group::Gadgets => self.gadget_open(&i.path),
            Do::Change => self.nitro_open(Some(&i.path)),
            Do::Convert => {
                let Some(root) = own else { return };
                let trash = self.mine.new_trash(&self.pref_dir());
                let what = format!("Made {}'s picture a .png", i.title);
                match install::apply(&i.convert, &root, &trash, Path::new(""), &what) {
                    Ok(u) => self.toast_done(u),
                    Err(e) => self.toast(e, true),
                }
                self.mine.refresh();
            }
            Do::Turn(on) => {
                let r = match (i.group, own) {
                    (_, None) => Err("no folder".to_string()),
                    (Group::Packs, Some(o)) => install::use_pack(&o, if on { &i.title } else { "" }),
                    (_, Some(o)) => install::set_mod(&o, i, on),
                };
                if let Err(e) = r {
                    self.toast(e, true);
                } else {
                    self.toast(format!("{} is {}. The game goes by it the next time it starts.", i.title, if on { "on" } else { "off" }), false);
                }
                self.mine.refresh();
            }
        }
    }

    // ---- the Cars page ---------------------------------------------------------------------------

    /// Down the left: every car.
    pub(crate) fn car_list(&mut self, ui: &mut egui::Ui) {
        ui.add_space(4.0);
        ui.add(egui::TextEdit::singleline(&mut self.mine.find).hint_text("🔍 Find a car").desired_width(f32::INFINITY));
        ui.add_space(2.0);
        let find = art::plain(&self.mine.find);
        let cars: Vec<usize> = (0..art::num_cars()).filter(|c| find.is_empty() || art::plain(art::car_name(*c)).contains(&find)).collect();
        let mut skins = vec![0usize; art::num_cars()];
        for i in self.mine.list.iter().filter(|i| i.group == Group::Skins) {
            if let Some(n) = i.car.and_then(|c| skins.get_mut(c)) {
                *n += 1;
            }
        }
        // those of the player's own (mods with a model) after the game's
        let own: Vec<Installed> = self.mine.list.iter().filter(|i| i.group == Group::Mods && i.car.is_some_and(|c| c >= art::num_cars()) && (find.is_empty() || art::plain(&i.title).contains(&find))).cloned().collect();
        let mut pick = None;
        let mut open = None;
        egui::ScrollArea::vertical().auto_shrink([false, false]).show_rows(ui, 50.0, cars.len() + own.len(), |ui, range| {
            for k in range {
                let Some(&c) = cars.get(k) else {
                    if self.own_car_row(ui, &own[k - cars.len()]) {
                        open = Some(own[k - cars.len()].path.clone());
                    }
                    continue;
                };
                let (rect, r) = ui.allocate_exact_size(egui::vec2(ui.available_width(), 50.0), egui::Sense::click());
                let on = c == self.mine.car;
                if on || r.hovered() {
                    ui.painter().rect_filled(rect, 6.0, if on { Color32::from_rgb(0x3A, 0x24, 0x14) } else { ui.visuals().widgets.inactive.weak_bg_fill });
                }
                let p = egui::Rect::from_min_size(rect.min + egui::vec2(4.0, 4.0), egui::vec2(63.0, 42.0));
                picture_in(ui, p, self.mine.menu.get(c).and_then(Option::as_ref), false);
                let x = p.max.x + 8.0;
                let clip = ui.painter().with_clip_rect(rect.intersect(ui.clip_rect()));
                clip.text(egui::pos2(x, rect.center().y - 8.0), egui::Align2::LEFT_CENTER, art::car_name(c), egui::FontId::proportional(14.0), Color32::WHITE);
                let line = match skins[c] {
                    0 if c >= hwvx_browser::cars::RETAIL.len() => "beta car".to_string(),
                    0 => "no skins yet".to_string(),
                    n => install::plural(n, "skin"),
                };
                clip.text(egui::pos2(x, rect.center().y + 10.0), egui::Align2::LEFT_CENTER, line, egui::FontId::proportional(11.5), if skins[c] > 0 { shell::ACCENT } else { ui.visuals().weak_text_color() });
                r.widget_info(|| egui::WidgetInfo::selected(egui::Role::Button, true, on, art::car_name(c)));
                if r.clicked() {
                    pick = Some(c);
                }
            }
        });
        if let Some(e) = &self.mine.art_error {
            weak_small(ui, e.clone());
        }
        if let Some(c) = pick {
            self.pick_car(c, None);
        }
        if let Some(p) = open {
            self.open_project(true, &p);
        }
    }

    /// A car of the player's own in the list. True: opened, as the mod it is.
    fn own_car_row(&self, ui: &mut egui::Ui, i: &Installed) -> bool {
        let (rect, r) = ui.allocate_exact_size(egui::vec2(ui.available_width(), 50.0), egui::Sense::click());
        if r.hovered() {
            ui.painter().rect_filled(rect, 6.0, ui.visuals().widgets.inactive.weak_bg_fill);
        }
        let p = egui::Rect::from_min_size(rect.min + egui::vec2(4.0, 4.0), egui::vec2(63.0, 42.0));
        picture_in(ui, p, i.picture.as_ref().and_then(|p| self.mine.picture(p)), false);
        let clip = ui.painter().with_clip_rect(rect.intersect(ui.clip_rect()));
        let x = p.max.x + 8.0;
        clip.text(egui::pos2(x, rect.center().y - 8.0), egui::Align2::LEFT_CENTER, &i.title, egui::FontId::proportional(14.0), Color32::WHITE);
        clip.text(egui::pos2(x, rect.center().y + 10.0), egui::Align2::LEFT_CENTER, "your own car", egui::FontId::proportional(11.5), shell::ACCENT);
        r.on_hover_text("open it: how it drives, its name, its picture").clicked()
    }

    /// Down the right: the car's skins and sounds.
    pub(crate) fn car_panel(&mut self, ui: &mut egui::Ui) {
        let car = self.mine.car;
        ui.add_space(6.0);
        ui.label(RichText::new(art::car_name(car)).size(21.0).strong());
        if car >= hwvx_browser::cars::RETAIL.len() {
            weak(ui, "A car from the prototype: it can't be shown here, but its skins and sounds can be added all the same and show in the game.");
        }
        self.shell_target_short(ui);
        ui.separator();
        egui::ScrollArea::vertical().auto_shrink([false, false]).show(ui, |ui| {
            ui.strong("Skins");
            let skins: Vec<Installed> = self.mine.skins_of(car).cloned().collect();
            let mut act = None;
            let mut pick = None;
            if skin_row(ui, self.mine.menu.get(car).and_then(Option::as_ref), "As it comes", "the game's own paint", self.mine.skin.is_none(), false).clicked() {
                pick = Some(None);
            }
            for s in &skins {
                let own = s.picture.as_ref().and_then(|p| self.mine.picture(p));
                let kind = if s.path.is_dir() { "painted" } else { "new colors" };
                let on = self.mine.skin.as_deref() == Some(s.title.as_str());
                let r = skin_row(ui, own.or(self.mine.menu.get(car).and_then(Option::as_ref)), &s.title, s.error.as_deref().unwrap_or(kind), on, s.error.is_some());
                if r.clicked() {
                    pick = Some(Some(s.title.clone()));
                }
                r.context_menu(|ui| {
                    if ui.button("Show in its folder").clicked() {
                        act = Some((Do::Show, s.clone()));
                    }
                    if ui.button("Take out").clicked() {
                        act = Some((Do::TakeOut, s.clone()));
                    }
                });
            }
            if let Some(p) = pick {
                self.pick_car(car, p);
                self.mine.colors = None;
            }
            // what is picked: its own controls
            if let Some(s) = skins.iter().find(|s| self.mine.skin.as_deref() == Some(s.title.as_str())) {
                self.skin_controls(ui, s, &mut act);
            }
            ui.add_space(8.0);
            self.new_skin(ui);
            ui.add_space(10.0);
            ui.separator();
            self.car_engine(ui, &mut act);
            ui.separator();
            egui::CollapsingHeader::new("Its textures").show(ui, |ui| self.car_textures(ui));
            if let Some((a, i)) = act {
                self.installed_do(a, &i);
            }
            ui.add_space(20.0);
        });
    }

    fn shell_target_short(&mut self, ui: &mut egui::Ui) {
        let ship = self.shell.ship;
        ui.horizontal(|ui| {
            weak_small(ui, "New things go into".into());
            let mut s = ship;
            ui.selectable_value(&mut s, false, RichText::new("My game").small());
            ui.selectable_value(&mut s, true, RichText::new("A build to share").small());
            if s != ship {
                self.shell.ship = s;
                self.shell.save();
                self.mine.skin = None;
                self.mine.colors = None;
                self.mine.refresh();
            }
        });
    }

    fn skin_controls(&mut self, ui: &mut egui::Ui, s: &Installed, act: &mut Option<(Do, Installed)>) {
        ui.add_space(4.0);
        card(ui, |ui| {
            ui.set_width(ui.available_width());
            ui.horizontal(|ui| {
                ui.strong(&s.title);
                ui.with_layout(egui::Layout::right_to_left(egui::Align::Center), |ui| {
                    if ui.small_button("Take out").on_hover_text("it can be undone").clicked() {
                        *act = Some((Do::TakeOut, s.clone()));
                    }
                    if ui.small_button("Folder").clicked() {
                        *act = Some((Do::Show, s.clone()));
                    }
                });
            });
            if let Some(e) = &s.error {
                ui.label(RichText::new(e).small().color(shell::BAD));
            }
            if !s.convert.is_empty() && ui.add(main_button("Fix it")).on_hover_text("makes a .png of it; your picture stays too").clicked() {
                *act = Some((Do::Convert, s.clone()));
            }
            if s.path.is_dir() {
                let pics = install::skin_pictures(s);
                for (n, p) in &pics {
                    ui.horizontal(|ui| {
                        if ui.button(format!("✏ Paint texture {n}")).on_hover_text("opens it in your paint program; save there and the car here changes").clicked() {
                            self.paint_file(p);
                        }
                    });
                }
                weak_small(ui, if pics.is_empty() { "Drop a painted copy of the car's texture here.".into() } else { "Save in your paint program and the car changes here by itself.".into() });
            } else {
                self.colors_edit(ui, s);
            }
            ui.horizontal(|ui| {
                let can = self.viewer.is_some() && self.mine.shot.is_none() && self.mine.car < hwvx_browser::cars::RETAIL.len();
                if ui.add_enabled(can, egui::Button::new("📷 Menu picture from this view").small()).on_hover_text("turn the car as you like it first; the game's car select shows it with this skin").clicked() {
                    self.shoot_menu_picture(s);
                }
            });
            if s.picture.is_none() {
                weak_small(ui, "The car select shows the game's own picture until this skin has one. You can also drop one, 3 wide by 2 high (480 x 320).".into());
            }
        });
    }

    /// The view on show as the skin's menu picture: taken on black and on white, so that what is
    /// around the car comes out see-through (menu_shot, as each is there).
    fn shoot_menu_picture(&mut self, s: &Installed) {
        let to = if s.path.is_dir() { s.path.join("icon.png") } else { s.path.with_extension("png") };
        let dir = self.pref_dir().join("menu-picture");
        let _ = std::fs::create_dir_all(&dir);
        self.mine.shot = Some((dir, to, s.title.clone()));
        if self.spin {
            self.spin = false;
            self.request("camera", json!({"spin": false}), Pending::Camera);
        }
        self.menu_shot_next(0);
    }

    fn menu_shot_next(&mut self, k: u8) {
        let Some((dir, ..)) = &self.mine.shot else { return };
        let p = dir.join(format!("{k}.png")).display().to_string();
        let c = if k == 0 { 0 } else { 255 };
        self.request("background", json!({"color": [c, c, c]}), Pending::Quiet);
        if !self.request("screenshot", json!({"path": p}), Pending::MenuShot(k)) {
            self.mine.shot = None;
        }
    }

    /// One of the two is taken (None: it could not be).
    pub(crate) fn menu_shot(&mut self, k: u8, ok: bool) {
        if ok && k == 0 {
            return self.menu_shot_next(1);
        }
        self.request("background", json!({"color": [0x30, 0x34, 0x3C]}), Pending::Quiet);
        let Some((dir, to, name)) = self.mine.shot.take() else { return };
        if !ok {
            return self.toast("The picture could not be taken.", true);
        }
        let trash = self.mine.new_trash(&self.pref_dir());
        self.ask_then(
            move || -> Result<Undo, String> {
                let (a, b) = (install::read_picture(&dir.join("0.png"))?, install::read_picture(&dir.join("1.png"))?);
                let icon = art::cut_out(&a, &b, 480, 320).ok_or("there is no car in the view")?;
                let made = dir.join("icon.png");
                hwvx_browser::media::write_png(&made, icon.w as u32, icon.h as u32, &icon.rgba)?;
                install::apply(&[install::Write::Copy { from: made, to }], &dir, &trash, Path::new(""), &format!("{name} has a new menu picture"))
            },
            |b, r| {
                match r {
                    Ok(u) => b.toast_done(u),
                    Err(e) => b.toast(e, true),
                }
                b.mine.refresh();
            },
        );
    }

    /// Making a skin: from the paint, or by its colours.
    fn new_skin(&mut self, ui: &mut egui::Ui) {
        let car = self.mine.car;
        ui.strong("Make a skin");
        ui.horizontal(|ui| {
            ui.label("Name");
            ui.add(egui::TextEdit::singleline(&mut self.mine.new_skin).hint_text("New Skin").desired_width(f32::INFINITY));
        });
        let body = self.mine.art.as_ref().and_then(|a| a.body(car).map(|t| (t.number, t.image.clone())));
        let root = self.shell.root();
        let ready = body.is_some() && root.is_some();
        let mut made = None;
        ui.horizontal(|ui| {
            if ui.add_enabled(ready, main_button("🎨 Pick colors")).on_hover_text("change the paint's colors here and see it at once").clicked() {
                made = Some(false);
            }
            if ui.add_enabled(ready, egui::Button::new("✏ Paint it")).on_hover_text("a copy of the car's paint opens in your paint program; each save shows on the car here").clicked() {
                made = Some(true);
            }
        });
        ui.horizontal_wrapped(|ui| {
            let with = self.shell.paint.as_ref().and_then(|p| p.file_stem()).map(|s| s.to_string_lossy().into_owned());
            weak_small(ui, format!("Paints in {}.", with.as_deref().unwrap_or("the system's paint program")));
            if ui.add(egui::Label::new(RichText::new("Change…").small().color(shell::ACCENT)).sense(egui::Sense::click())).on_hover_cursor(egui::CursorIcon::PointingHand).on_hover_text("pick Photoshop, GIMP, Paint.NET, Krita…").clicked() {
                self.choose_paint();
            }
        });
        weak_small(ui, "Or drop a picture: an edited copy of the car's paint is recognised.".into());
        let (Some(paint), Some((number, image)), Some(root)) = (made, body, root) else { return };
        let dir = root.join(install::SKINS).join(art::car_name(car));
        let base = install::safe_name(&self.mine.new_skin, "New Skin");
        let taken = |n: &str| dir.join(n).exists() || dir.join(format!("{n}.json")).exists();
        let name = if taken(&base) { (2..).map(|k| format!("{base} {k}")).find(|n| !taken(n)).unwrap() } else { base };
        self.mine.new_skin.clear();
        if paint {
            let to = dir.join(&name);
            let file = to.join(format!("{number}.png"));
            let r = std::fs::create_dir_all(&to).map_err(|e| format!("{}: {e}", to.display())).and_then(|_| hwvx_browser::media::write_png(&file, image.w as u32, image.h as u32, &image.rgba));
            match r {
                Ok(()) => {
                    self.toast(format!("{name} is a copy of the paint, open in your paint program. Save there and the car here changes."), false);
                    self.paint_file(&file);
                }
                Err(e) => return self.toast(e, true),
            }
        } else {
            let mut colors = art::main_colors(&image, 3);
            if colors.is_empty() {
                colors.push([200, 200, 200]);
            }
            // the first one changed to begin with, so there is something to see
            let rows: Vec<_> = colors.iter().enumerate().map(|(i, c)| (*c, if i == 0 { turned(*c) } else { *c }, 24.0)).collect();
            self.mine.colors = Some(Colors { car, name: name.clone(), rows, rest: json!({}), changed: Some(Instant::now()) });
            self.colors_write(&self.ctx.clone(), true);
        }
        self.mine.skin = Some(name);
        self.mine.refresh();
        self.cars_shown();
    }

    /// A colour skin's colours, each with what it becomes.
    fn colors_edit(&mut self, ui: &mut egui::Ui, s: &Installed) {
        let car = self.mine.car;
        if self.mine.colors.as_ref().is_none_or(|c| c.car != car || c.name != s.title) {
            let Ok(text) = std::fs::read(&s.path) else { return };
            let Ok(v) = xdlrs::jsonc::loads(&String::from_utf8_lossy(&text)) else { return };
            let rows = v["colors"]
                .as_array()
                .into_iter()
                .flatten()
                .filter_map(|r| Some((unhex(r["from"].as_str()?)?, unhex(r["to"].as_str()?)?, r["range"].as_f64().unwrap_or(24.0) as f32)))
                .collect();
            self.mine.colors = Some(Colors { car, name: s.title.clone(), rows, rest: v, changed: None });
        }
        let body = self.mine.art.clone();
        let Some(c) = self.mine.colors.as_mut() else { return };
        let before = c.rows.clone();
        let mut gone = None;
        egui::Grid::new("skin-colors").num_columns(4).spacing([8.0, 6.0]).show(ui, |ui| {
            for (i, (from, to, range)) in c.rows.iter_mut().enumerate() {
                ui.color_edit_button_srgb(from).on_hover_text("the paint's color");
                ui.label("becomes");
                ui.color_edit_button_srgb(to).on_hover_text("the new color");
                ui.horizontal(|ui| {
                    ui.spacing_mut().slider_width = 70.0;
                    ui.add(egui::Slider::new(range, 4.0..=180.0).show_value(false)).on_hover_text("how many shades near it change too");
                    if ui.small_button("✖").on_hover_text("leave this color as it is").clicked() {
                        gone = Some(i);
                    }
                });
                ui.end_row();
            }
        });
        if let Some(i) = gone {
            c.rows.remove(i);
        }
        if ui.small_button("+ Another color").clicked() {
            let next = body.as_ref().and_then(|a| a.body(car)).and_then(|t| art::main_colors(&t.image, 8).into_iter().find(|m| !c.rows.iter().any(|r| r.0 == *m)));
            let from = next.unwrap_or([128, 128, 128]);
            c.rows.push((from, turned(from), 24.0));
        }
        if c.rows != before {
            c.changed.get_or_insert_with(Instant::now);
        }
    }

    /// The colour skin's file, a moment after a change (`now`: at once).
    fn colors_write(&mut self, ctx: &egui::Context, now: bool) {
        let Some(c) = self.mine.colors.as_mut() else { return };
        let Some(at) = c.changed else { return };
        if !now && at.elapsed() < Duration::from_millis(150) {
            return ctx.request_repaint_after(Duration::from_millis(60));
        }
        c.changed = None;
        let Some(root) = self.shell.root() else { return };
        let mut v = c.rest.clone();
        v["colors"] = c.rows.iter().map(|(f, t, r)| json!({"from": hex(*f), "to": hex(*t), "range": r.round()})).collect();
        let dir = root.join(install::SKINS).join(art::car_name(c.car));
        let r = std::fs::create_dir_all(&dir).and_then(|_| std::fs::write(dir.join(format!("{}.json", c.name)), serde_json::to_vec_pretty(&v).unwrap_or_default()));
        if let Err(e) = r {
            return self.toast(format!("the skin could not be written: {e}"), true);
        }
        self.wear();
    }

    fn car_engine(&mut self, ui: &mut egui::Ui, act: &mut Option<(Do, Installed)>) {
        let car = self.mine.car;
        ui.strong("Engine sound");
        match self.mine.list.iter().find(|i| i.group == Group::Engines && i.car == Some(car)).cloned() {
            Some(e) => {
                ui.horizontal(|ui| {
                    ui.label(format!("Your own: {}", e.detail));
                    if ui.small_button("Folder").clicked() {
                        *act = Some((Do::Show, e.clone()));
                    }
                    if ui.small_button("Take out").clicked() {
                        *act = Some((Do::TakeOut, e.clone()));
                    }
                });
            }
            None => {
                weak(ui, "The one that comes with the port.");
            }
        }
        weak_small(ui, "Drop recordings (.wav or .ogg) named by their engine speed: idle 900, on 3000, off 3000. One is enough to start.".into());
    }

    fn car_textures(&mut self, ui: &mut egui::Ui) {
        let Some(a) = self.mine.art.clone() else {
            weak(ui, "reading…");
            return;
        };
        let car = self.mine.car;
        let mut save = None;
        for t in a.of(car) {
            ui.horizontal(|ui| {
                let key = PathBuf::from(format!("texture/{car}/{}", t.number));
                if !self.mine.pictures.contains_key(&key) {
                    let h = texture(ui.ctx(), "paint", &install::thumbnail(&t.image, 160));
                    self.mine.pictures.insert(key.clone(), (SystemTime::UNIX_EPOCH, h));
                }
                let (rect, _) = ui.allocate_exact_size(egui::vec2(64.0, 64.0), egui::Sense::hover());
                picture_in(ui, rect, self.mine.picture(&key), false);
                ui.vertical(|ui| {
                    ui.label(format!("Texture {}", t.number));
                    weak_small(ui, format!("{} x {}", t.image.w, t.image.h));
                    if ui.small_button("Save a copy…").clicked() {
                        save = Some((t.number, t.image.clone()));
                    }
                });
            });
        }
        if let Some((n, img)) = save {
            self.ask_then(
                || hwvx_browser::data_dir::choose_folder("Where the copy goes"),
                move |b, r| {
                    if let Ok(Some(d)) = r {
                        let p = Path::new(&d).join(format!("{} {n}.png", art::car_name(car)));
                        match hwvx_browser::media::write_png(&p, img.w as u32, img.h as u32, &img.rgba) {
                            Ok(()) => b.toast(format!("Saved {}. Paint it, then drop it here.", p.display()), false),
                            Err(e) => b.toast(e, true),
                        }
                    }
                },
            );
        }
    }
}

enum Do {
    Change,
    Wear,
    Show,
    Rename,
    Renamed(String),
    TakeOut,
    Turn(bool),
    Convert,
}

/// The color across the wheel, for a start.
fn turned(c: [u8; 3]) -> [u8; 3] {
    [c[2], c[0], c[1]]
}

fn lower(s: &str) -> String {
    let mut c = s.chars();
    c.next().map(|f| f.to_lowercase().chain(c).collect()).unwrap_or_default()
}

fn skin_row(ui: &mut egui::Ui, t: Option<&egui::TextureHandle>, name: &str, line: &str, on: bool, bad: bool) -> egui::Response {
    let (rect, r) = ui.allocate_exact_size(egui::vec2(ui.available_width(), 44.0), egui::Sense::click());
    if on || r.hovered() {
        ui.painter().rect(rect, 6.0, if on { Color32::from_rgb(0x3A, 0x24, 0x14) } else { ui.visuals().widgets.inactive.weak_bg_fill }, egui::Stroke::new(1.0, if on { shell::ACCENT } else { Color32::TRANSPARENT }), egui::StrokeKind::Inside);
    }
    let p = egui::Rect::from_min_size(rect.min + egui::vec2(4.0, 4.0), egui::vec2(54.0, 36.0));
    picture_in(ui, p, t, false);
    let clip = ui.painter().with_clip_rect(rect.intersect(ui.clip_rect()));
    clip.text(egui::pos2(p.max.x + 8.0, rect.center().y - 8.0), egui::Align2::LEFT_CENTER, name, egui::FontId::proportional(14.0), Color32::WHITE);
    clip.text(egui::pos2(p.max.x + 8.0, rect.center().y + 9.0), egui::Align2::LEFT_CENTER, line, egui::FontId::proportional(11.5), if bad { shell::BAD } else { ui.visuals().weak_text_color() });
    r.widget_info(|| egui::WidgetInfo::selected(egui::Role::Button, true, on, name));
    r
}

#[cfg(test)]
mod tests {
    #[test]
    fn colors_as_text() {
        assert_eq!(super::unhex(&super::hex([255, 106, 0])), Some([255, 106, 0]));
        assert_eq!(super::unhex("#12"), None);
        assert_eq!(super::unhex("zzzzzz"), None);
    }
}
