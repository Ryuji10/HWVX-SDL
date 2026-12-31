//! The level editor's "+ Add > Rule...": the ready-made rules (hwvx_browser::rules) in a window.
//! A rule is chosen on the left (grouped by where it comes from: the game's own levels, parts of
//! the engine no level used, new ones); on the right what it does, where the game does it, its
//! few questions, and "Add to the level". What it makes new (a zone, a pickup) goes on the ground
//! under the camera, as "+ Add"'s other placed things do; the whole rule is one undo step.

use crate::level_edit::{AddKind, Sel, pickup_menu, vec3};
use crate::{Browser, shell};
use eframe::egui;
use hwvx_browser::rules::{self, Input, Origin};
use hwvx_browser::items;
use serde_json::{Value, json};

#[derive(Default)]
pub struct RulesState {
    pub open: bool,
    pub sel: Option<&'static str>,
    pub values: rules::Values,
    /// what the last rule added had to say, or why it wasn't added
    pub said: Vec<String>,
    pub refused: bool,
}

impl Browser {
    /// What the rules need to know of the level's world: its player's car (the start with port
    /// 1) and where it starts (as the level moved it), the world's clock.
    fn rule_ctx(&self, here: Option<[f32; 3]>, quad: i64) -> Option<rules::Ctx> {
        let e = &self.level.edit;
        let p = e.proj.as_ref()?;
        let prefix = p.base_prefix();
        let cars = e.base.get("tileCars")?;
        let car = cars.iter().find(|c| c["port"] == 1).or(cars.first())?;
        let path = car["path"].as_str()?;
        let start = vec3(&car["pos"]).map(|at| {
            let mut s = [at[0] as f64, at[1] as f64, at[2] as f64];
            for (i, a) in ["x", "y", "z"].iter().enumerate() {
                if let Some(v) = p.patch(path, &format!("pos/{a}")).and_then(Value::as_f64) {
                    s[i] = v;
                }
            }
            s
        });
        // (the game's levels all have their countdown as number 12)
        let base_clock = e.base.get("timers").and_then(|l| l.iter().find(|t| t["type"] == 12)).and_then(|t| t["path"].as_str()).map(|t| format!("{prefix}{t}"));
        // (and its one counter the first variable with id 12)
        let base_counter = e.base.get("variables").and_then(|l| l.iter().find(|v| v["id"] == 12)).and_then(|v| v["path"].as_str()).map(|v| format!("{prefix}{v}"));
        Some(rules::Ctx {
            mode: p.level["mode"].as_str().unwrap_or("").to_string(),
            car: format!("{prefix}{path}"),
            base_clock,
            base_counter,
            start,
            here: here.map(|g| [g[0] as f64, g[1] as f64, g[2] as f64]).unwrap_or_default(),
            quad,
            pickups_ok: quad >= 0,
            yaw: self.camera["yaw"].as_f64().unwrap_or(0.0).to_radians(),
        })
    }

    /// The rule chosen, added as answered (`here`: the ground under the camera and its quadrant,
    /// for a rule that makes something new). All of it or none, and one undo step.
    pub(crate) fn rule_apply(&mut self, here: Option<[f32; 3]>, quad: i64) {
        let Some(id) = self.level.edit.rules.sel else { return };
        let Some(cx) = self.rule_ctx(here, quad) else {
            self.level.edit.rules.said = vec!["the level's world isn't loaded yet: the rules need its car and its clock".into()];
            self.level.edit.rules.refused = true;
            return;
        };
        let values = self.level.edit.rules.values.clone();
        let Some(p) = self.level.edit.proj.as_mut() else { return };
        let before = p.snapshot();
        let mut next = p.clone();
        match rules::apply(id, &mut next, &cx, &values) {
            Ok(made) => {
                *p = next;
                self.edited(before);
                match made.select {
                    Some((k, n)) if k == "triggers" => self.edit_select(Sel::Trigger(n)),
                    Some((k, n)) => self.edit_select(Sel::Own(k, n)),
                    None => {}
                }
                let name = rules::rule(id).map_or(id, |r| r.name);
                self.note(format!("Added the rule: {name} (Ctrl+Z takes it out again)"));
                let r = &mut self.level.edit.rules;
                r.said = made.notes;
                r.refused = false;
                // a zone or pickup named for this one isn't the next one's
                if let (Some(rule), Some(p)) = (rules::rule(id), self.level.edit.proj.as_ref()) {
                    let fresh = rules::defaults(rule, p);
                    for i in rule.inputs {
                        if matches!(i, Input::Pickups { .. }) {
                            self.level.edit.rules.values.insert(i.key().into(), fresh[i.key()].clone());
                        }
                    }
                }
            }
            Err(e) => {
                let r = &mut self.level.edit.rules;
                r.said = vec![e];
                r.refused = true;
            }
        }
    }

    pub(crate) fn rules_window(&mut self, ui: &mut egui::Ui) {
        if !self.level.edit.rules.open || self.level.edit.proj.is_none() {
            return;
        }
        let world_shown = self.shows_level_world();
        let mut open = true;
        let mut add = false;
        egui::Window::new("Add a rule").open(&mut open).collapsible(false).default_pos([452.0, 70.0]).default_size([700.0, 560.0]).min_width(620.0).show(ui.ctx(), |ui| {
            let e = &mut self.level.edit;
            let Some(p) = e.proj.as_ref() else { return };
            let st = &mut e.rules;
            ui.horizontal_top(|ui| {
                // the rules, by where they come from
                ui.vertical(|ui| {
                    ui.set_width(215.0);
                    egui::ScrollArea::vertical().id_salt("rules_list").max_height(ui.available_height().max(540.0)).show(ui, |ui| {
                        for o in Origin::ALL {
                            ui.add_space(4.0);
                            ui.label(egui::RichText::new(o.title()).small().strong());
                            for r in rules::RULES.iter().filter(|r| r.origin == o) {
                                if ui.selectable_label(st.sel == Some(r.id), r.name).clicked() && st.sel != Some(r.id) {
                                    st.sel = Some(r.id);
                                    st.values = rules::defaults(r, p);
                                    st.said.clear();
                                }
                            }
                        }
                    });
                });
                ui.separator();
                ui.vertical(|ui| {
                    ui.set_max_width(450.0);
                    let Some(r) = st.sel.and_then(rules::rule) else {
                        ui.add_space(8.0);
                        ui.label("A rule is a piece of gameplay ready to use: its zone, its pickup, its counters and the triggers that tie them together, made in one step.");
                        ui.add_space(6.0);
                        ui.label(egui::RichText::new("Pick one on the left. The first group is how the game's own levels work; the second uses parts of the game no level ever used; the third is new.").weak());
                        return;
                    };
                    ui.heading(r.name);
                    ui.label(r.what);
                    ui.add_space(2.0);
                    ui.label(egui::RichText::new(r.seen).small().weak());
                    ui.add_space(6.0);
                    let zones: Vec<String> = p.own("volumes").iter().map(|(n, _)| n.to_string()).collect();
                    let walls: Vec<String> = p.own("walls").iter().map(|(n, _)| n.to_string()).collect();
                    let scenes: Vec<String> = p.own("cutscenes").iter().map(|(n, _)| n.to_string()).collect();
                    let pickups: Vec<(String, i64)> = p.own("items").iter().map(|(n, v)| (n.to_string(), v["id"].as_i64().unwrap_or(-1))).collect();
                    egui::Grid::new("rule_form").num_columns(2).spacing([10.0, 6.0]).show(ui, |ui| {
                        for i in r.inputs {
                            match i {
                                Input::Seconds { key, label, max, .. } => {
                                    ui.label(*label);
                                    let mut s = st.values.get(*key).and_then(Value::as_f64).unwrap_or(0.0);
                                    if ui.add(egui::DragValue::new(&mut s).range(0.0..=*max).speed(0.5).max_decimals(1).suffix(" s")).changed() {
                                        st.values.insert((*key).into(), json!(s));
                                    }
                                }
                                Input::Count { key, label, min, max, .. } => {
                                    ui.label(*label);
                                    let mut n = st.values.get(*key).and_then(Value::as_i64).unwrap_or(*min);
                                    if ui.add(egui::DragValue::new(&mut n).range(*min..=*max)).changed() {
                                        st.values.insert((*key).into(), json!(n));
                                    }
                                }
                                Input::Text { key, label, .. } => {
                                    ui.label(*label);
                                    let mut s = st.values.get(*key).and_then(Value::as_str).unwrap_or("").to_string();
                                    if ui.add(egui::TextEdit::singleline(&mut s).desired_width(300.0).char_limit(255)).changed() {
                                        st.values.insert((*key).into(), json!(s));
                                    }
                                }
                                Input::Zone { key, label } | Input::Wall { key, label } | Input::Scene { key, label } => {
                                    ui.label(*label);
                                    let (new, zones) = match i {
                                        Input::Wall { .. } => ("a new one, across the road here", &walls),
                                        Input::Scene { .. } => ("a new one", &scenes),
                                        _ => ("a new zone, here", &zones),
                                    };
                                    let now = st.values.get(*key).and_then(Value::as_str).unwrap_or("").to_string();
                                    let mut pick = now.clone();
                                    egui::ComboBox::from_id_salt(("rule_zone", *key)).selected_text(if now.is_empty() { new } else { now.as_str() }).show_ui(ui, |ui| {
                                        ui.selectable_value(&mut pick, String::new(), new);
                                        for z in zones {
                                            ui.selectable_value(&mut pick, z.clone(), z);
                                        }
                                    });
                                    if pick != now {
                                        st.values.insert((*key).into(), json!(pick));
                                    }
                                }
                                Input::Pickup { key, label, .. } => {
                                    ui.label(*label);
                                    let now = st.values.get(*key).and_then(Value::as_str).unwrap_or("").to_string();
                                    let id_key = format!("{key}_id");
                                    let id = st.values.get(&id_key).and_then(Value::as_i64).unwrap_or(0);
                                    let mut pick = now.clone();
                                    ui.horizontal(|ui| {
                                        let shown = match pickups.iter().find(|(n, _)| *n == now) {
                                            Some((n, i)) => format!("{n}  ·  {}", items::label(*i)),
                                            None => "a new one, here".to_string(),
                                        };
                                        egui::ComboBox::from_id_salt(("rule_pickup", *key)).selected_text(shown).show_ui(ui, |ui| {
                                            ui.selectable_value(&mut pick, String::new(), "a new one, here");
                                            for (n, i) in &pickups {
                                                ui.selectable_value(&mut pick, n.clone(), format!("{n}  ·  {}", items::label(*i)));
                                            }
                                        });
                                        if now.is_empty() {
                                            if let Some(new) = pickup_menu(ui, &items::label(id), "which pickup the new one is") {
                                                st.values.insert(id_key, json!(new));
                                            }
                                        }
                                    });
                                    if pick != now {
                                        st.values.insert((*key).into(), json!(pick));
                                    }
                                }
                                Input::Pickups { key, label } => {
                                    ui.label(*label);
                                    let mut ticked: Vec<String> = st.values.get(*key).and_then(Value::as_array).map(|a| a.iter().filter_map(|x| x.as_str().map(str::to_string)).collect()).unwrap_or_default();
                                    let was = ticked.clone();
                                    ui.vertical(|ui| {
                                        if pickups.is_empty() {
                                            ui.label(egui::RichText::new("the level has no pickups of its own yet: place them first (+ Add > Pickup, here)").weak());
                                        }
                                        egui::ScrollArea::vertical().id_salt(("rule_pickups", *key)).max_height(130.0).show(ui, |ui| {
                                            for (n, i) in &pickups {
                                                let mut on = ticked.contains(n);
                                                if ui.checkbox(&mut on, format!("{n}  ·  {}", items::label(*i))).changed() {
                                                    if on {
                                                        ticked.push(n.clone());
                                                    } else {
                                                        ticked.retain(|x| x != n);
                                                    }
                                                }
                                            }
                                        });
                                    });
                                    if ticked != was {
                                        st.values.insert((*key).into(), json!(ticked));
                                    }
                                }
                                Input::Flag { key, label, .. } => {
                                    ui.label("");
                                    let mut on = st.values.get(*key).and_then(Value::as_bool).unwrap_or(false);
                                    if ui.checkbox(&mut on, *label).changed() {
                                        st.values.insert((*key).into(), json!(on));
                                    }
                                }
                                Input::Choice { key, label, options, .. } => {
                                    ui.label(*label);
                                    let now = st.values.get(*key).and_then(Value::as_i64).unwrap_or(0);
                                    let mut pick = now;
                                    let shown = options.iter().find(|o| o.1 == now).map_or("", |o| o.0);
                                    egui::ComboBox::from_id_salt(("rule_choice", *key)).selected_text(shown).show_ui(ui, |ui| {
                                        for (text, n) in options.iter() {
                                            ui.selectable_value(&mut pick, *n, *text);
                                        }
                                    });
                                    if pick != now {
                                        st.values.insert((*key).into(), json!(pick));
                                    }
                                }
                            }
                            ui.end_row();
                        }
                    });
                    ui.add_space(8.0);
                    let places = rules::places(r, &st.values);
                    if places {
                        ui.label(egui::RichText::new("What is new goes on the ground under the camera: look at the place first.").small().weak());
                    }
                    ui.horizontal(|ui| {
                        if ui.add_enabled(world_shown, egui::Button::new(if places { "Add to the level, here" } else { "Add to the level" })).clicked() {
                            add = true;
                        }
                        if !world_shown {
                            ui.label(egui::RichText::new("load the level's world first (Show world)").small().weak());
                        }
                    });
                    for s in &st.said {
                        ui.add_space(2.0);
                        if st.refused {
                            ui.colored_label(shell::BAD, s);
                        } else {
                            ui.label(egui::RichText::new(s).small());
                        }
                    }
                });
            });
        });
        if !open {
            self.level.edit.rules.open = false;
        }
        if add {
            let places = self.level.edit.rules.sel.and_then(rules::rule).is_some_and(|r| rules::places(r, &self.level.edit.rules.values));
            if places {
                self.add_placed(AddKind::Rule);
            } else {
                self.rule_apply(None, -1);
            }
        }
    }
}
