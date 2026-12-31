//! What the shop in the game sells, and for how many gold gears (shop.jsonc; src/game/Port_Shop.c): a price beside each
//! rim, topper, nitro look and skin there is. A price of 0: it isn't sold, everyone has it.

use crate::Browser;
use crate::shell::{self, main_button, weak_small};
use eframe::egui::{self, Color32, RichText};
use hwvx_browser::art;
use hwvx_browser::install::{self, Group};
use serde_json::{Map, Value, json};
use std::collections::BTreeMap;
use std::path::{Path, PathBuf};
use std::sync::mpsc::{Receiver, channel};

/// The kinds of ware, as the file and the game have them, and the folder of each.
const KINDS: [(&str, &str, &str, &str); 4] = [("rim/", "Rims", install::RIMS, "glb"), ("topper/", "Toppers", install::TOPPERS, "glb"), ("nitro/", "Nitro", install::NITRO, "jsonc"), ("skin/", "Skins", install::SKINS, "")];
/// The game reads so many (Port_Shop.c MAX_WARES), and none dearer.
const MOST: usize = 512;

pub(crate) struct Shop {
    tab: usize,
    /// every ware there could be, and its picture's file
    wares: [Vec<(String, Option<PathBuf>)>; 4],
    prices: BTreeMap<String, i64>,
    was: (BTreeMap<String, i64>, i64),
    gears: i64,
    doc: Value,
    pictures: BTreeMap<PathBuf, egui::TextureHandle>,
    drawn: Receiver<(PathBuf, art::Image)>,
    said: Option<String>,
}

fn names(dir: Option<PathBuf>, ext: &str) -> Vec<PathBuf> {
    let mut l: Vec<PathBuf> = dir.into_iter().flat_map(|d| std::fs::read_dir(d).into_iter().flatten().flatten()).map(|e| e.path()).filter(|p| p.extension().is_some_and(|e| e.eq_ignore_ascii_case(ext))).collect();
    l.sort();
    l
}

fn stem(p: &Path) -> String {
    p.file_stem().unwrap_or_default().to_string_lossy().into_owned()
}

/// The wares of a list, whatever case they are written in, by the names here.
fn priced(doc: &Value, wares: &[Vec<(String, Option<PathBuf>)>; 4]) -> BTreeMap<String, i64> {
    let mut out = BTreeMap::new();
    for (k, v) in doc["wares"].as_object().into_iter().flatten() {
        let Some(n) = v.as_i64().filter(|n| *n > 0) else { continue };
        let name = KINDS.iter().zip(wares).filter(|(kind, _)| k.to_lowercase().starts_with(kind.0)).flat_map(|(kind, l)| l.iter().map(move |w| format!("{}{}", kind.0, w.0))).find(|w| w.eq_ignore_ascii_case(k));
        out.insert(name.unwrap_or_else(|| k.clone()), n);
    }
    out
}

impl Browser {
    pub(crate) fn shop_open(&mut self) {
        let Some(own) = self.shell.root() else { return };
        let read = |f: PathBuf| std::fs::read_to_string(f).ok().and_then(|t| xdlrs::jsonc::loads(&t).ok());
        // (in a checkout the list lies in a folder of its own)
        let shipped = self.shipped_extras("").map(|d| d.join(install::SHOP)).filter(|f| f.is_file()).or_else(|| self.shipped_extras("shop").map(|d| d.join(install::SHOP)));
        let doc = read(own.join(install::SHOP)).or_else(|| shipped.and_then(read)).unwrap_or(json!({"format_version": 1, "gears_per_car": 3, "wares": {}}));
        let mut wares: [Vec<(String, Option<PathBuf>)>; 4] = Default::default();
        for (i, (_, _, folder, ext)) in KINDS.iter().enumerate().take(3) {
            let mut l: BTreeMap<String, (String, Option<PathBuf>)> = BTreeMap::new();
            for p in names(self.shipped_extras(folder), ext).into_iter().chain(names(Some(own.join(folder)), ext)) {
                let png = if i == 2 {
                    read(p.clone()).and_then(|v| ["flame", "trail"].iter().find_map(|k| v[*k]["picture"].as_str().map(|f| p.with_file_name(f))))
                } else {
                    Some(p.with_extension("png"))
                };
                l.insert(stem(&p).to_lowercase(), (stem(&p), png.filter(|f| f.is_file())));
            }
            wares[i] = l.into_values().collect();
        }
        wares[3] = self.mine.list.iter().filter(|i| i.group == Group::Skins && i.error.is_none()).filter_map(|i| Some((format!("{}/{}", art::car_name(i.car?), i.title), i.picture.clone()))).collect();
        let prices = priced(&doc, &wares);
        let gears = doc["gears_per_car"].as_i64().unwrap_or(3).clamp(0, 12);
        let (tx, drawn) = channel();
        let files: Vec<PathBuf> = wares.iter().flatten().filter_map(|w| w.1.clone()).collect();
        let ctx = self.ctx.clone();
        std::thread::spawn(move || {
            for f in files {
                if let Ok(i) = install::read_picture(&f)
                    && tx.send((f, install::thumbnail(&i, 96))).is_err()
                {
                    break;
                }
                ctx.request_repaint();
            }
        });
        self.shop = Some(Shop { tab: 0, wares, was: (prices.clone(), gears), prices, gears, doc, pictures: BTreeMap::new(), drawn, said: None });
    }

    pub(crate) fn shop_window(&mut self, ctx: &egui::Context) {
        let Some(mut s) = self.shop.take() else { return };
        while let Ok((f, i)) = s.drawn.try_recv() {
            s.pictures.insert(f.clone(), ctx.load_texture(format!("ware {}", f.display()), egui::ColorImage::from_rgba_unmultiplied([i.w, i.h], &i.rgba), egui::TextureOptions::LINEAR));
        }
        let (mut open, mut save, mut close) = (true, false, false);
        let changed = (s.prices.clone(), s.gears) != s.was;
        egui::Window::new("The shop").open(&mut open).collapsible(false).resizable(true).default_size([720.0, 560.0]).default_pos([220.0, 70.0]).show(ctx, |ui| {
            ui.horizontal(|ui| {
                ui.label("A car you disable in a mission leaves");
                ui.add(egui::DragValue::new(&mut s.gears).range(0..=12).speed(0.05).suffix(" gold gears"));
            });
            ui.horizontal(|ui| {
                for (i, k) in KINDS.iter().enumerate() {
                    let n = s.wares[i].iter().filter(|w| s.prices.contains_key(&format!("{}{}", k.0, w.0))).count();
                    ui.selectable_value(&mut s.tab, i, RichText::new(format!("{} ({n} sold)", k.1)).size(15.0));
                }
            });
            let k = KINDS[s.tab];
            ui.horizontal(|ui| {
                weak_small(ui, "0: not sold, it is there for everyone. All of them:".into());
                if ui.small_button("free").clicked() {
                    s.prices.retain(|n, _| !n.starts_with(k.0));
                }
                for n in [5, 10, 20] {
                    if ui.small_button(format!("{n}")).clicked() {
                        for w in &s.wares[s.tab] {
                            s.prices.insert(format!("{}{}", k.0, w.0), n);
                        }
                    }
                }
            });
            ui.separator();
            egui::ScrollArea::vertical().auto_shrink([false, false]).max_height(400.0).show(ui, |ui| {
                if s.wares[s.tab].is_empty() {
                    weak_small(ui, if s.tab == 3 { "No skins of yours yet: the Cars page makes them." } else { "None here." }.into());
                }
                ui.horizontal_wrapped(|ui| {
                    ui.spacing_mut().item_spacing = egui::vec2(8.0, 8.0);
                    for (name, picture) in &s.wares[s.tab] {
                        let key = format!("{}{name}", k.0);
                        ui.allocate_ui(egui::vec2(112.0, 118.0), |ui| {
                            ui.vertical_centered(|ui| {
                                let mut price = s.prices.get(&key).copied().unwrap_or(0);
                                let (rect, r) = ui.allocate_exact_size(egui::vec2(104.0, 62.0), egui::Sense::hover());
                                ui.painter().rect_filled(rect, 5.0, Color32::from_rgb(24, 26, 33));
                                if let Some(t) = picture.as_ref().and_then(|p| s.pictures.get(p)) {
                                    let z = t.size_vec2() * ((rect.width() - 6.0) / t.size_vec2().x).min((rect.height() - 6.0) / t.size_vec2().y);
                                    ui.painter().image(t.id(), egui::Rect::from_center_size(rect.center(), z), egui::Rect::from_min_max(egui::pos2(0.0, 0.0), egui::pos2(1.0, 1.0)), Color32::WHITE);
                                }
                                r.on_hover_text(name);
                                ui.add(egui::Label::new(RichText::new(name.rsplit('/').next().unwrap_or(name)).small()).truncate());
                                let c = if price > 0 { shell::ACCENT } else { ui.visuals().weak_text_color() };
                                ui.visuals_mut().override_text_color = Some(c);
                                let words = if price > 0 { " gears" } else { "  free" };
                                if ui.add(egui::DragValue::new(&mut price).range(0..=9999).speed(0.2).suffix(words)).changed() {
                                    if price > 0 {
                                        s.prices.insert(key.clone(), price);
                                    } else {
                                        s.prices.remove(&key);
                                    }
                                }
                            });
                        });
                    }
                });
            });
            if let Some(e) = &s.said {
                ui.colored_label(shell::BAD, e);
            }
            ui.separator();
            ui.horizontal(|ui| {
                save = ui.add_enabled(changed, main_button("Save")).clicked();
                close = ui.button(if changed { "Cancel" } else { "Close" }).clicked();
                weak_small(ui, format!("{} things for sale", s.prices.len()));
            });
        });
        if save {
            match self.shop_save(&s) {
                Ok(()) => {
                    s.was = (s.prices.clone(), s.gears);
                    s.said = None;
                    self.mine.refresh();
                    self.version_note();
                    self.toast("The shop has its new prices the next time the game starts. What was bought stays bought.", false);
                }
                Err(e) => s.said = Some(e),
            }
        }
        if open && !close {
            self.shop = Some(s);
        }
    }

    fn shop_save(&self, s: &Shop) -> Result<(), String> {
        if s.prices.len() > MOST {
            return Err(format!("the shop holds {MOST} things: {} too many", s.prices.len() - MOST));
        }
        let dir = self.shell.root().ok_or("no folder to put it in")?;
        let mut doc = s.doc.clone();
        doc["format_version"] = json!(1);
        doc["gears_per_car"] = json!(s.gears);
        let mut l: Vec<(&String, &i64)> = s.prices.iter().collect();
        l.sort_by_key(|(k, v)| (KINDS.iter().position(|x| k.starts_with(x.0)), **v, k.to_lowercase()));
        doc["wares"] = Value::Object(l.into_iter().map(|(k, v)| (k.clone(), json!(v))).collect::<Map<_, _>>());
        std::fs::create_dir_all(&dir).map_err(|e| e.to_string())?;
        let f = dir.join(install::SHOP);
        std::fs::write(&f, xdlrs::jsonc_edit::new_text(&doc, "What the shop sells, and for how many gold gears. Made with HWVX Editor; what isn't listed is free.")).map_err(|e| format!("{}: {e}", f.display()))
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn prices_by_the_names_there_are() {
        let mut w: [Vec<(String, Option<PathBuf>)>; 4] = Default::default();
        w[0] = vec![("Aero Disc".into(), None)];
        w[1] = vec![("Aero Disc".into(), None)];
        let p = priced(&json!({"wares": {"rim/aero disc": 8, "topper/Gone": 3, "rim/Bad": 0}}), &w);
        assert_eq!(p.into_iter().collect::<Vec<_>>(), [("rim/Aero Disc".to_string(), 8), ("topper/Gone".to_string(), 3)]);
    }

    #[test]
    fn what_ships_is_there() {
        let a = Path::new(env!("CARGO_MANIFEST_DIR")).join("../../assets");
        let v = xdlrs::jsonc::loads(&std::fs::read_to_string(a.join("shop/shop.jsonc")).unwrap()).unwrap();
        for (k, _) in v["wares"].as_object().unwrap() {
            if let Some(n) = k.strip_prefix("topper/") {
                assert!(a.join("toppers").join(format!("{n}.glb")).is_file(), "{k}");
            } else if let Some(n) = k.strip_prefix("nitro/") {
                assert!(a.join("nitro").join(format!("{n}.jsonc")).is_file(), "{k}");
            } else {
                assert!(k.starts_with("rim/"), "{k}");
            }
        }
        assert!(v["wares"].as_object().unwrap().len() < MOST);
    }
}
