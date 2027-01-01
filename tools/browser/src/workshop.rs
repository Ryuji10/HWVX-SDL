//! A mod's car worked on in the 3D view: the "setup" of its entry in mod.jsonc, which has the last word on where its
//! lights, flames, trails, gadget and topper are, on its wheels and on what its materials look like (the game reads it:
//! src/game/Port_CarModel.c; what it may say: xdlrs::modcheck::setup). What isn't in it is as the model has it, as the
//! viewer's `workshop` reply says. The window's side is src/workshop_ui.rs.
//!
//! Places are [left, up, forward] in the model's own space; `shift` is the way from there to the 3D view's.

use serde_json::{Map, Value, json};

pub type Place = [f64; 3];

/// Something put on the car: where, and how large (a flame) or wide (a trail) it is, 1: as it comes.
#[derive(Clone, Copy, Debug, PartialEq)]
pub struct Put {
    pub at: Place,
    pub size: f64,
}

impl From<Place> for Put {
    fn from(at: Place) -> Put {
        Put { at, size: 1.0 }
    }
}

/// What can be put somewhere on a car.
#[derive(Clone, Copy, PartialEq, Eq, Debug, Hash)]
pub enum Spot {
    Headlight,
    Taillight,
    Flame,
    Trail,
    Gadget,
    Topper,
}

impl Spot {
    pub const ALL: [Spot; 6] = [Spot::Headlight, Spot::Taillight, Spot::Flame, Spot::Trail, Spot::Gadget, Spot::Topper];

    /// Its member of the setup, and of the viewer's reply.
    pub fn key(self) -> &'static str {
        match self {
            Spot::Headlight => "headlights",
            Spot::Taillight => "taillights",
            Spot::Flame => "exhausts",
            Spot::Trail => "trails",
            Spot::Gadget => "gadget",
            Spot::Topper => "topper",
        }
    }
    pub fn label(self) -> &'static str {
        match self {
            Spot::Headlight => "Headlights",
            Spot::Taillight => "Taillights",
            Spot::Flame => "Nitro flames",
            Spot::Trail => "Boost trails",
            Spot::Gadget => "Gadget",
            Spot::Topper => "Topper",
        }
    }
    pub fn one(self) -> &'static str {
        match self {
            Spot::Headlight => "Headlight",
            Spot::Taillight => "Taillight",
            Spot::Flame => "Nitro flame",
            Spot::Trail => "Boost trail",
            Spot::Gadget => "Gadget",
            Spot::Topper => "Topper",
        }
    }
    /// How many there can be.
    pub fn most(self) -> usize {
        match self {
            Spot::Gadget | Spot::Topper => 1,
            _ => xdlrs::modcheck::setup::LISTS.iter().find(|l| l.0 == self.key()).map_or(1, |l| l.1),
        }
    }
    /// There is always one of it, not a list.
    pub fn single(self) -> bool {
        matches!(self, Spot::Gadget | Spot::Topper)
    }
    /// Each has a size of its own.
    pub fn sized(self) -> bool {
        xdlrs::modcheck::setup::SIZED.contains(&self.key())
    }
    /// The left side's alone are written down: the game mirrors them.
    pub fn mirrored(self) -> bool {
        matches!(self, Spot::Headlight | Spot::Taillight)
    }
}

#[derive(Clone, Debug, PartialEq)]
pub struct Material {
    pub name: String,
    pub look: String,
    /// the reflection's color, then how much of it
    pub shine: [u8; 4],
    pub color: [u8; 3],
    /// it has a picture of the model's
    pub picture: bool,
}

/// A wheel of an end of the car as it is now: the left one's middle, its radius and how wide it is.
#[derive(Clone, Copy, Debug, PartialEq)]
pub struct Wheel {
    pub at: Place,
    pub radius: f64,
    pub width: f64,
}

/// The car on show, as the viewer's `workshop` reply has it.
#[derive(Clone, Debug, Default, PartialEq)]
pub struct Car {
    pub shift: Place,
    pub lo: Place,
    pub hi: Place,
    pub triangles: u64,
    places: [Vec<Put>; 6],
    /// how wide a boost trail of size 1 looks at the car; 0: an older game's reply
    pub trail: f64,
    /// front, rear
    pub wheels: [Option<Wheel>; 2],
    pub materials: Vec<Material>,
}

fn place(v: &Value) -> Option<Place> {
    let a = v.as_array().filter(|a| a.len() == 3)?;
    Some([a[0].as_f64()?, a[1].as_f64()?, a[2].as_f64()?])
}

fn cents(x: f64) -> f64 {
    (x * 100.0).round() / 100.0
}

/// A setup's: a place, and maybe a fourth number.
fn put(v: &Value) -> Option<Put> {
    let a = v.as_array().filter(|a| a.len() == 3 || a.len() == 4)?;
    let at = [a[0].as_f64()?, a[1].as_f64()?, a[2].as_f64()?];
    Some(Put { at, size: a.get(3).map_or(Some(1.0), Value::as_f64)? })
}

fn puts(v: &Value) -> Option<Vec<Put>> {
    v.as_array().map(|a| a.iter().filter_map(put).collect())
}

/// Bytes written as hex digits.
pub fn unhex<const N: usize>(s: &str) -> Option<[u8; N]> {
    let mut out = [0; N];
    if s.len() != N * 2 || !s.is_ascii() {
        return None;
    }
    for (i, b) in out.iter_mut().enumerate() {
        *b = u8::from_str_radix(&s[i * 2..i * 2 + 2], 16).ok()?;
    }
    Some(out)
}

pub fn hex(b: &[u8]) -> String {
    b.iter().map(|b| format!("{b:02X}")).collect()
}

pub const ENDS: [&str; 2] = ["front", "rear"];

impl Car {
    /// None: the car has the game's model (or the reply is an older game's).
    pub fn read(r: &Value) -> Option<Car> {
        let mut c = Car { shift: place(&r["shift"])?, lo: place(&r["lo"])?, hi: place(&r["hi"])?, triangles: r["triangles"].as_u64().unwrap_or(0), ..Default::default() };
        for (i, s) in Spot::ALL.iter().enumerate() {
            c.places[i] = if s.single() { put(&r[s.key()]).into_iter().collect() } else { puts(&r[s.key()]).unwrap_or_default() };
            let sizes = &r[match s {
                Spot::Flame => "exhaust_sizes",
                Spot::Trail => "trail_sizes",
                _ => continue,
            }];
            for (k, p) in c.places[i].iter_mut().enumerate() {
                p.size = sizes[k].as_f64().map_or(1.0, cents);
            }
        }
        c.trail = r["trail_width"].as_f64().unwrap_or(0.0);
        for (i, end) in ENDS.iter().enumerate() {
            let w = &r["wheels"][end];
            c.wheels[i] = place(&w["at"]).map(|at| Wheel { at, radius: w["radius"].as_f64().unwrap_or(0.0), width: w["width"].as_f64().unwrap_or(0.0) });
        }
        for m in r["materials"].as_array().into_iter().flatten() {
            c.materials.push(Material {
                name: m["name"].as_str().unwrap_or("").into(),
                look: m["look"].as_str().unwrap_or("plain").into(),
                shine: m["shine"].as_str().and_then(unhex).unwrap_or_default(),
                color: m["color"].as_str().and_then(unhex).unwrap_or([255; 3]),
                picture: m["picture"].as_i64().is_some_and(|p| p >= 0),
            });
        }
        Some(c)
    }

    /// Where they are on the car on show.
    pub fn places(&self, s: Spot) -> &[Put] {
        &self.places[Spot::ALL.iter().position(|x| *x == s).unwrap()]
    }
}

/// Where a car's entry has them: as its setup says, else as the car on show does.
pub fn now(entry: &Value, car: &Car, s: Spot) -> Vec<Put> {
    let v = &entry["setup"][s.key()];
    let said = if s.single() { put(v).map(|p| vec![p]) } else { puts(v) };
    said.unwrap_or_else(|| car.places(s).to_vec())
}

/// Does the setup say where they are (else the model does)?
pub fn says(entry: &Value, s: Spot) -> bool {
    !entry["setup"][s.key()].is_null()
}

/// To a hundredth, and not farther than the game takes.
fn neat(x: f64) -> Value {
    let far = xdlrs::modcheck::setup::FAR;
    let n = (x.clamp(-far, far) * 100.0).round() / 100.0;
    if n.fract() == 0.0 { json!(n as i64) } else { json!(n) }
}

fn write(p: &Place) -> Value {
    Value::Array(p.iter().map(|x| neat(*x)).collect())
}

/// As small and as large as the game takes.
pub const SIZES: [f64; 2] = xdlrs::modcheck::setup::SIZES;

/// The setup, made where there is none.
fn setup(entry: &mut Map<String, Value>) -> &mut Map<String, Value> {
    let v = entry.entry("setup").or_insert_with(|| json!({}));
    if !v.is_object() {
        *v = json!({});
    }
    v.as_object_mut().unwrap()
}

/// What is empty goes, and a setup that says nothing with it.
fn tidy(entry: &mut Map<String, Value>) {
    let Some(s) = entry.get_mut("setup").and_then(Value::as_object_mut) else { return };
    for k in ["wheels", "materials"] {
        if let Some(m) = s.get_mut(k).and_then(Value::as_object_mut) {
            m.retain(|_, v| v.as_object().is_none_or(|o| !o.is_empty()));
            if m.is_empty() {
                s.remove(k);
            }
        }
    }
    if s.is_empty() {
        entry.remove("setup");
    }
}

/// Where they are from now on; None: as the model has them again.
pub fn set_places(entry: &mut Map<String, Value>, s: Spot, to: Option<&[Put]>) {
    match to {
        Some(l) if s.single() => {
            if let Some(p) = l.first() {
                setup(entry).insert(s.key().into(), write(&p.at));
            }
        }
        Some(l) => {
            let list = l.iter().take(s.most()).map(|p| {
                let mut v = if s.mirrored() { write(&[p.at[0].abs(), p.at[1], p.at[2]]) } else { write(&p.at) };
                let size = cents(p.size.clamp(SIZES[0], SIZES[1]));
                if s.sized() && size != 1.0 {
                    v.as_array_mut().unwrap().push(neat(size));
                }
                v
            });
            let list = list.collect();
            setup(entry).insert(s.key().into(), Value::Array(list));
        }
        None => {
            if entry.contains_key("setup") {
                setup(entry).remove(s.key());
            }
        }
    }
    tidy(entry);
}

/// The one on the other side of a list's i-th: as high and as far forward, as far out.
pub fn twin(list: &[Put], i: usize) -> Option<usize> {
    let p = list.get(i)?.at;
    if p[0].abs() < 0.02 {
        return None;
    }
    (0..list.len()).find(|&j| j != i && (list[j].at[0] + p[0]).abs() < 0.03 && (list[j].at[1] - p[1]).abs() < 0.03 && (list[j].at[2] - p[2]).abs() < 0.03)
}

/// Near the car's middle line is on it: what sits there is hard to put there by hand.
pub fn centered(p: Place, within: f64) -> Place {
    if p[0].abs() < within { [0.0, p[1], p[2]] } else { p }
}

/// The list with its i-th moved, and `twin` with it on the other side.
pub fn moved(list: &[Put], i: usize, twin: Option<usize>, to: Place) -> Vec<Put> {
    let mut l = list.to_vec();
    if let Some(p) = l.get_mut(i) {
        p.at = to;
    }
    if let Some(p) = twin.filter(|t| *t != i).and_then(|t| l.get_mut(t)) {
        p.at = [-to[0], to[1], to[2]];
    }
    l
}

/// The list with its i-th, and `twin`, as large as that.
pub fn resized(list: &[Put], i: usize, twin: Option<usize>, size: f64) -> Vec<Put> {
    let mut l = list.to_vec();
    for k in [Some(i), twin].into_iter().flatten() {
        if let Some(p) = l.get_mut(k) {
            p.size = size;
        }
    }
    l
}

/// How wide a trail has to be to look as wide as the rear tires.
pub fn tire_wide(car: &Car) -> Option<f64> {
    let w = car.wheels[1].filter(|w| w.width > 0.05 && car.trail > 0.05)?;
    Some(cents((w.width / car.trail).clamp(SIZES[0], SIZES[1])))
}

/// One more of them: beside the last, and its other side's, if there is room for both. The new list, and which is new.
pub fn added(list: &[Put], s: Spot, car: &Car) -> (Vec<Put>, usize) {
    let mut l = list.to_vec();
    let rear = s != Spot::Headlight;
    let start = match l.last() {
        Some(p) => [p.at[0].abs() * 0.6 + if s.mirrored() { 0.0 } else { 0.3 }, p.at[1], p.at[2]],
        None => [car.hi[0] * 0.5, (car.lo[1] + car.hi[1]) * 0.5, if rear { car.lo[2] } else { car.hi[2] }],
    };
    let at = l.len();
    let size = l.last().map_or(1.0, |p| p.size);
    if at < s.most() {
        l.push(Put { at: start, size });
        if !s.mirrored() && l.len() < s.most() && start[0].abs() > 0.02 {
            l.push(Put { at: [-start[0], start[1], start[2]], size });
        }
    }
    (l, at.min(s.most().saturating_sub(1)))
}

/// What the setup says of an end's wheels.
#[derive(Clone, Copy, Debug, PartialEq)]
pub struct WheelSet {
    /// out, up, forward
    pub by: Place,
    pub size: f64,
    pub wide: f64,
}

pub const AS_IT_IS: WheelSet = WheelSet { by: [0.0; 3], size: 1.0, wide: 1.0 };

pub fn wheel_set(entry: &Value, end: &str) -> WheelSet {
    let w = &entry["setup"]["wheels"][end];
    WheelSet { by: place(&w["move"]).unwrap_or([0.0; 3]), size: w["size"].as_f64().unwrap_or(1.0), wide: w["wide"].as_f64().unwrap_or(1.0) }
}

pub fn set_wheel(entry: &mut Map<String, Value>, end: &str, w: &WheelSet) {
    let mut m = Map::new();
    if w.by.iter().any(|x| x.abs() >= 0.005) {
        m.insert("move".into(), write(&w.by));
    }
    for (k, v) in [("size", w.size), ("wide", w.wide)] {
        let v = (v.clamp(0.2, 5.0) * 100.0).round() / 100.0;
        if v != 1.0 {
            m.insert(k.into(), json!(v));
        }
    }
    let all = setup(entry).entry("wheels").or_insert_with(|| json!({}));
    if !all.is_object() {
        *all = json!({});
    }
    all[end] = Value::Object(m);
    tidy(entry);
}

/// The materials that are one to a player: a broken corner's ("Paint damaged") goes with the whole one's.
pub fn with_damaged<'a>(car: &'a Car, name: &str) -> Vec<&'a str> {
    car.materials.iter().map(|m| m.name.as_str()).filter(|n| *n == name || n.strip_suffix(" damaged") == Some(name)).collect()
}

/// A member of a material ("look", "shine", "color"), or None for what the model has.
pub fn set_material(entry: &mut Map<String, Value>, car: &Car, name: &str, key: &str, to: Option<&str>) {
    let names: Vec<String> = with_damaged(car, name).into_iter().map(String::from).collect();
    for n in names {
        let all = setup(entry).entry("materials").or_insert_with(|| json!({}));
        if !all.is_object() {
            *all = json!({});
        }
        if !all[&n].is_object() {
            all[&n] = json!({});
        }
        let m = all[&n].as_object_mut().unwrap();
        match to {
            Some(v) => {
                m.insert(key.into(), json!(v));
                if key == "look" {
                    m.remove("shine"); // (another look's)
                }
            }
            None => {
                m.remove(key);
            }
        }
    }
    tidy(entry);
}

/// All the setup says of a material goes.
pub fn reset_material(entry: &mut Map<String, Value>, car: &Car, name: &str) {
    for k in ["look", "shine", "color"] {
        set_material(entry, car, name, k, None);
    }
}

// ---- undo --------------------------------------------------------------------------------------

/// The steps back of a document changed from many places: whoever changes it says nothing; `settle` sees that it is another
/// once the hand is off it.
#[derive(Default)]
pub struct History {
    past: Vec<Value>,
    next: Vec<Value>,
    seen: Value,
}

impl History {
    /// Another document: nothing to go back to.
    pub fn start(&mut self, doc: &Value) {
        *self = History { seen: doc.clone(), ..Default::default() };
    }

    /// Called often. busy: something is being dragged or typed: what changes until it ends is one step.
    pub fn settle(&mut self, doc: &Value, busy: bool) {
        if busy || *doc == self.seen {
            return;
        }
        self.past.push(std::mem::replace(&mut self.seen, doc.clone()));
        self.next.clear();
        if self.past.len() > 200 {
            self.past.remove(0);
        }
    }

    pub fn can(&self, redo: bool) -> bool {
        !(if redo { &self.next } else { &self.past }).is_empty()
    }

    /// The document a step back (or, redo, forward again).
    pub fn step(&mut self, doc: &Value, redo: bool) -> Option<Value> {
        self.settle(doc, false);
        let (from, to) = if redo { (&mut self.next, &mut self.past) } else { (&mut self.past, &mut self.next) };
        let d = from.pop()?;
        to.push(std::mem::replace(&mut self.seen, d.clone()));
        Some(d)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn car() -> Car {
        Car::read(&json!({
            "shift": [0, 1, 2], "lo": [-4, -3, -10], "hi": [4, 3, 10], "triangles": 12,
            "headlights": [[3.5, 0, 9]], "taillights": [[2.7, 1.9, -9.5]], "exhausts": [[1, 0, -9], [-1, 0, -9]], "trails": [[2, -1, -8], [-2, -1, -8]], "exhaust_sizes": [1, 1],
            "trail_sizes": [1, 1.49999999], "trail_width": 1.25,
            "gadget": [0, 2.5, 0.5], "topper": [0, 2.5, 0.4],
            "wheels": {"front": {"at": [3, -1, 6], "radius": 1.8, "width": 1.6}, "rear": {"at": [3, -1, -8], "radius": 2.1, "width": 2.2}},
            "materials": [{"name": "Paint", "look": "paint", "shine": "59595928", "color": "FFFFFF", "picture": 0}, {"name": "Paint damaged", "look": "paint", "shine": "59595928", "color": "FFFFFF", "picture": 1}]
        })).unwrap()
    }

    fn entry() -> Map<String, Value> {
        json!({"name": "A", "model": "A.glb"}).as_object().unwrap().clone()
    }

    #[test]
    fn places_come_and_go() {
        let (c, mut e) = (car(), entry());
        let was = e.clone();
        let v = |e: &Map<String, Value>| Value::Object(e.clone());
        assert_eq!(now(&v(&e), &c, Spot::Flame), [[1.0, 0.0, -9.0], [-1.0, 0.0, -9.0]].map(Put::from));
        // one side moved takes the other along, written to a hundredth
        let l = now(&v(&e), &c, Spot::Flame);
        set_places(&mut e, Spot::Flame, Some(&moved(&l, 1, twin(&l, 1), [-2.0, 0.50499, -9.0])));
        assert_eq!(e["setup"], json!({"exhausts": [[2, 0.5, -9], [-2, 0.5, -9]]}));
        assert!(says(&v(&e), Spot::Flame) && !says(&v(&e), Spot::Gadget));
        set_places(&mut e, Spot::Headlight, Some(&[[-3.0, 0.0, 8.0].into()]));
        assert_eq!(e["setup"]["headlights"], json!([[3, 0, 8]]), "the left side's");
        set_places(&mut e, Spot::Gadget, Some(&[[0.0, 99.0, 0.0].into()]));
        assert_eq!(e["setup"]["gadget"], json!([0, 60, 0]));
        set_places(&mut e, Spot::Taillight, Some(&[]));
        assert!(now(&v(&e), &c, Spot::Taillight).is_empty(), "none is something to say");
        assert!(xdlrs::modcheck::setup::problems(&e["setup"]).is_empty());
        for s in Spot::ALL {
            set_places(&mut e, s, None);
        }
        assert_eq!(e, was, "nothing left behind");
    }

    #[test]
    fn more_of_them() {
        let c = car();
        let (l, i) = added(&[], Spot::Trail, &c);
        assert_eq!((l.len(), i), (2, 0));
        assert_eq!(twin(&l, 0), Some(1));
        let (l, i) = added(&l, Spot::Trail, &c);
        assert_eq!((l.len(), i), (4, 2));
        assert_eq!(added(&l, Spot::Trail, &c).0.len(), 4, "no more than the game takes");
        assert_eq!(added(c.places(Spot::Headlight), Spot::Headlight, &c).0.len(), 2);
        assert_eq!(twin(&[[0.0, 1.0, 1.0].into(), [0.0, 1.0, 1.0].into()], 0), None);
    }

    #[test]
    fn sizes() {
        let (c, mut e) = (car(), entry());
        let v = |e: &Map<String, Value>| Value::Object(e.clone());
        assert_eq!(c.places(Spot::Trail).iter().map(|p| p.size).collect::<Vec<_>>(), [1.0, 1.5], "as the game has them");
        let l = now(&v(&e), &c, Spot::Flame);
        set_places(&mut e, Spot::Flame, Some(&resized(&l, 0, twin(&l, 0), 1.0)));
        assert_eq!(e["setup"]["exhausts"], json!([[1, 0, -9], [-1, 0, -9]]), "1 isn't written");
        set_places(&mut e, Spot::Flame, Some(&resized(&l, 0, twin(&l, 0), 2.004)));
        assert_eq!(e["setup"]["exhausts"], json!([[1, 0, -9, 2], [-1, 0, -9, 2]]));
        // kept where they go, and what is added is as large
        let l = now(&v(&e), &c, Spot::Flame);
        let l = added(&moved(&l, 0, twin(&l, 0), [3.0, 1.0, -8.0]), Spot::Flame, &c).0;
        assert!(l.len() == 4 && l.iter().all(|p| p.size == 2.0) && l[1].at == [-3.0, 1.0, -8.0]);
        set_places(&mut e, Spot::Flame, Some(&resized(&l, 3, None, 99.0)));
        assert_eq!(e["setup"]["exhausts"][3][3], json!(5));
        // a lamp has none
        set_places(&mut e, Spot::Headlight, Some(&[Put { at: [3.0, 0.0, 8.0], size: 2.0 }]));
        assert_eq!(e["setup"]["headlights"], json!([[3, 0, 8]]));
        assert!(xdlrs::modcheck::setup::problems(&e["setup"]).is_empty());
        // a tire 2.2 wide, a trail 1.25
        assert_eq!(tire_wide(&c), Some(1.76));
        assert_eq!(tire_wide(&Car { trail: 0.0, ..c }), None, "an older game doesn't say");
    }

    #[test]
    fn wheels_and_materials() {
        let (c, mut e) = (car(), entry());
        let was = e.clone();
        set_wheel(&mut e, "rear", &WheelSet { by: [0.5, 0.0, 0.0], size: 1.25, wide: 1.0 });
        assert_eq!(e["setup"]["wheels"], json!({"rear": {"move": [0.5, 0, 0], "size": 1.25}}));
        let w = wheel_set(&Value::Object(e.clone()), "rear");
        assert_eq!((w.by[0], w.size, w.wide), (0.5, 1.25, 1.0));
        set_material(&mut e, &c, "Paint", "look", Some("metal"));
        set_material(&mut e, &c, "Paint", "shine", Some("FF000080"));
        assert_eq!(e["setup"]["materials"]["Paint damaged"], json!({"look": "metal", "shine": "FF000080"}), "its broken corners too");
        set_material(&mut e, &c, "Paint", "look", Some("glass"));
        assert!(e["setup"]["materials"]["Paint"].get("shine").is_none(), "a shine is of the look it was made for");
        assert!(xdlrs::modcheck::setup::problems(&e["setup"]).is_empty());
        reset_material(&mut e, &c, "Paint");
        set_wheel(&mut e, "rear", &AS_IT_IS);
        assert_eq!(e, was);
        assert_eq!((unhex::<3>("FF8001"), unhex::<3>("FF80"), hex(&[255, 128, 1])), (Some([255, 128, 1]), None, "FF8001".to_string()));
    }

    #[test]
    fn steps_back() {
        let mut h = History::default();
        h.start(&json!(1));
        h.settle(&json!(2), true);
        h.settle(&json!(3), true);
        h.settle(&json!(3), false);
        h.settle(&json!(4), false);
        assert!(h.can(false) && !h.can(true));
        assert_eq!(h.step(&json!(4), false), Some(json!(3)));
        assert_eq!(h.step(&json!(3), false), Some(json!(1)), "a drag is one step");
        assert_eq!(h.step(&json!(1), false), None);
        assert_eq!(h.step(&json!(1), true), Some(json!(3)));
        h.settle(&json!(9), false);
        assert!(!h.can(true), "another way from here");
        assert_eq!(h.step(&json!(9), false), Some(json!(3)));
    }
}
