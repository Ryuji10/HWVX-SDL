//! Cutscenes in the level editor: what their shots mean in the 3D view. A scene is shots one after
//! the other; a shot is a camera that stands or moves through its views, goes round a car or a
//! place, or rides on a car. The author's form of all this is in xdlrs/src/level_play.rs, what the
//! game does with it in src/game/Port_Cutscene.c: the sums here are its own.

use serde_json::{Value, json};

pub const FOV: f32 = 60.0;
/// The game's bars, of the picture's height each (62 of its 480 lines).
pub const BAR: f32 = 62.0 / 480.0;

fn vec3(v: &Value) -> Option<[f32; 3]> {
    let a = v.as_array().filter(|a| a.len() == 3)?;
    Some([a[0].as_f64()? as f32, a[1].as_f64()? as f32, a[2].as_f64()? as f32])
}

fn tenth(p: [f32; 3]) -> Value {
    json!(p.map(|c| (c as f64 * 10.0).round() / 10.0))
}

fn sub(a: [f32; 3], b: [f32; 3]) -> [f32; 3] {
    [a[0] - b[0], a[1] - b[1], a[2] - b[2]]
}

fn len(a: [f32; 3]) -> f32 {
    (a[0] * a[0] + a[1] * a[1] + a[2] * a[2]).sqrt()
}

/// A camera: where it is, what it looks at, how wide it sees (degrees, as the game counts them).
#[derive(Clone, Copy, Debug, PartialEq)]
pub struct Cam {
    pub eye: [f32; 3],
    pub look: [f32; 3],
    pub fov: f32,
}

impl Cam {
    /// The 3D view's, from what the viewer says of it.
    pub fn of_viewer(c: &Value) -> Option<Cam> {
        let (eye, dir) = (vec3(&c["pos"])?, vec3(&c["view"]["dir"])?);
        // (what it looks at: the point it turns about, else one some way ahead)
        let far = if c["mode"] == "fly" { 60.0 } else { (c["distance"].as_f64().unwrap_or(60.0) as f32).clamp(5.0, 400.0) };
        Some(Cam { eye, look: std::array::from_fn(|k| eye[k] + dir[k] * far), fov: c["fov"].as_f64().unwrap_or(60.0) as f32 })
    }

    pub fn of_view(v: &Value) -> Option<Cam> {
        Some(Cam { eye: vec3(&v["eye"])?, look: vec3(&v["look"])?, fov: v["fov"].as_f64().map_or(FOV, |f| f as f32) })
    }

    /// As a shot has it.
    pub fn view(&self) -> Value {
        let mut v = json!({"eye": tenth(self.eye), "look": tenth(self.look)});
        if (self.fov - FOV).abs() > 0.05 {
            v["fov"] = json!((self.fov as f64 * 10.0).round() / 10.0);
        }
        v
    }

    /// The viewer's `camera` command that puts it there.
    pub fn command(&self) -> Value {
        let d = sub(self.look, self.eye);
        let l = len(d).max(0.01);
        let yaw = (-d[0]).atan2(-d[2]).to_degrees();
        let pitch = (-d[1] / l).clamp(-1.0, 1.0).asin().to_degrees();
        json!({"mode": "fly", "pos": self.eye, "yaw": yaw, "pitch": pitch, "distance": l, "target": self.look, "fov": self.fov})
    }
}

/// A car at its start: where, and which way (rotY).
#[derive(Clone, Copy, Debug, PartialEq)]
pub struct Car {
    pub pos: [f32; 3],
    pub rot: f32,
}

impl Car {
    /// Its right, up and ahead, and its middle (a start is on the ground).
    fn axes(&self) -> ([[f32; 3]; 3], [f32; 3]) {
        let (s, c) = self.rot.sin_cos();
        ([[-c, 0.0, s], [0.0, 1.0, 0.0], [s, 0.0, c]], [self.pos[0], self.pos[1] + 3.0, self.pos[2]])
    }
    pub fn from_car(&self, p: [f32; 3]) -> [f32; 3] {
        let (a, o) = self.axes();
        std::array::from_fn(|k| o[k] + a[0][k] * p[0] + a[1][k] * p[1] + a[2][k] * p[2])
    }
    pub fn as_seen(&self, p: [f32; 3]) -> [f32; 3] {
        let (a, o) = self.axes();
        let d = sub(p, o);
        std::array::from_fn(|i| a[i][0] * d[0] + a[i][1] * d[1] + a[i][2] * d[2])
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Kind {
    Views,
    Orbit,
    Rides,
}

pub fn kind(shot: &Value) -> Kind {
    if shot["orbit"].is_object() {
        Kind::Orbit
    } else if shot["rides"].is_string() {
        Kind::Rides
    } else {
        Kind::Views
    }
}

/// Places on a car: name, eye, look (right, up, ahead of its middle, feet).
pub const RIDES: [(&str, [f32; 3], [f32; 3]); 7] = [
    ("behind it", [0.0, 6.0, -24.0], [0.0, 2.0, 12.0]),
    ("on the bonnet", [0.0, 5.0, -1.0], [0.0, 2.5, 40.0]),
    ("in front, looking back", [0.0, 3.5, 24.0], [0.0, 1.5, 0.0]),
    ("low, at its right rear wheel", [8.0, 0.2, -11.0], [2.0, 0.6, 10.0]),
    ("beside it, on its right", [22.0, 3.5, 3.0], [0.0, 1.0, 1.0]),
    ("beside it, on its left", [-22.0, 3.5, 3.0], [0.0, 1.0, 1.0]),
    ("from above", [0.0, 60.0, -18.0], [0.0, 0.0, 6.0]),
];

/// A turn about something: a car (a place on it a little over its middle, 0 being behind it) or a point.
#[derive(Clone, Copy, Debug)]
pub enum Middle {
    Car(Car),
    Point([f32; 3]),
}

impl Middle {
    fn at(&self) -> ([f32; 3], f32) {
        match self {
            Middle::Car(c) => (c.from_car([0.0, 2.0, 0.0]), c.rot + std::f32::consts::PI),
            Middle::Point(p) => (*p, 0.0),
        }
    }
}

/// Where a turning shot's camera is when `u` (0..1) of its time is over.
pub fn orbit(o: &Value, about: Middle, u: f32) -> Cam {
    let n = |k: &str, usual: f64| o[k].as_f64().unwrap_or(usual) as f32;
    let (mid, a0) = about.at();
    let a = a0 + (n("from", 0.0) + n("turn", 90.0) * u).to_radians();
    let r = n("radius", 30.0);
    Cam { eye: [mid[0] + a.sin() * r, mid[1] + n("height", 10.0), mid[2] + a.cos() * r], look: mid, fov: n("fov", FOV as f64) }
}

/// How far, how high and from where a camera sees the middle: radius, height, from.
pub fn orbit_from(c: &Cam, about: Middle) -> (f64, f64, f64) {
    let (mid, a0) = about.at();
    let d = sub(c.eye, mid);
    let r = d[0].hypot(d[2]);
    let from = (d[0].atan2(d[2]) - a0).to_degrees().rem_euclid(360.0);
    ((r as f64).round().max(1.0), (d[1] as f64).round(), (from as f64).round() % 360.0)
}

pub fn seconds(shot: &Value) -> f64 {
    shot["seconds"].as_f64().unwrap_or(4.0)
}

pub fn shots(scene: &Value) -> &[Value] {
    scene["shots"].as_array().map_or(&[], |a| a.as_slice())
}

pub fn total(scene: &Value) -> f64 {
    shots(scene).iter().map(seconds).sum()
}

/// A shot in a few words. `name`: a car's, by its link.
pub fn words(shot: &Value, name: &dyn Fn(&str) -> String) -> String {
    match kind(shot) {
        Kind::Orbit => match shot["orbit"]["around"].as_str() {
            Some(c) => format!("goes round {}", name(c)),
            None => "goes round a place".into(),
        },
        Kind::Rides => format!("rides on {}", name(shot["rides"].as_str().unwrap_or(""))),
        Kind::Views => {
            let n = shot["views"].as_array().map_or(0, Vec::len);
            let what = if n > 1 { "moves" } else { "stands" };
            match shot["watches"].as_str() {
                Some(c) => format!("{what}, its eye on {}", name(c)),
                None => what.into(),
            }
        }
    }
}

/// What the 3D view shows of the scene picked: each shot's way as a line with a small camera at each view, the shot and
/// view picked in yellow (its camera isn't drawn while one looks `through` it). `car`: a car's start, by its link.
pub fn marks(scene: &Value, shot: usize, view: usize, through: bool, car: &dyn Fn(&str) -> Option<Car>, out: &mut Vec<Value>) {
    const YELLOW: [u8; 3] = [255, 240, 40];
    const VIOLET: [u8; 3] = [200, 130, 255];
    let line = |a: [f32; 3], b: [f32; 3], c: [u8; 3]| json!({"kind": "line", "pos": a, "to": b, "color": c});
    let camera = |c: &Cam, col: [u8; 3], out: &mut Vec<Value>| {
        // a little pyramid that opens the way it looks
        let d = sub(c.look, c.eye);
        let l = len(d).max(0.01);
        let d = d.map(|x| x / l);
        let flat = d[0].hypot(d[2]).max(0.01);
        let right = [d[2] / flat, 0.0, -d[0] / flat];
        let up = [-d[1] * d[0] / flat, flat, -d[1] * d[2] / flat];
        let w = (c.fov.to_radians() * 0.5).tan() * 7.0;
        let h = w * 0.56;
        let corner = |s: f32, t: f32| -> [f32; 3] { std::array::from_fn(|k| c.eye[k] + d[k] * 7.0 + right[k] * w * s + up[k] * h * t) };
        let q = [corner(-1.0, -1.0), corner(1.0, -1.0), corner(1.0, 1.0), corner(-1.0, 1.0)];
        for i in 0..4 {
            out.push(line(c.eye, q[i], col));
            out.push(line(q[i], q[(i + 1) % 4], col));
        }
    };
    for (i, s) in shots(scene).iter().enumerate() {
        let col = if i == shot { YELLOW } else { VIOLET };
        match kind(s) {
            Kind::Views => {
                let l: Vec<Cam> = s["views"].as_array().into_iter().flatten().filter_map(Cam::of_view).collect();
                for w in l.windows(2) {
                    out.push(line(w[0].eye, w[1].eye, col));
                }
                for (k, c) in l.iter().enumerate().filter(|(k, _)| !(through && i == shot && *k == view)) {
                    camera(c, if i == shot && k == view { YELLOW } else { VIOLET }, out);
                }
            }
            Kind::Orbit => {
                let o = &s["orbit"];
                let about = match (o["around"].as_str(), vec3(&o["around"])) {
                    (Some(l), _) => car(l).map(Middle::Car),
                    (_, p) => p.map(Middle::Point),
                };
                let Some(about) = about else { continue };
                let n = ((o["turn"].as_f64().unwrap_or(90.0).abs() / 10.0) as usize).clamp(2, 72);
                let way: Vec<[f32; 3]> = (0..=n).map(|k| orbit(o, about, k as f32 / n as f32).eye).collect();
                out.extend(way.windows(2).map(|w| line(w[0], w[1], col)));
                if !(through && i == shot) {
                    camera(&orbit(o, about, 0.0), col, out);
                }
            }
            Kind::Rides => {
                let Some(c) = s["rides"].as_str().and_then(car) else { continue };
                if let Some(v) = s["views"].as_array().and_then(|a| a.first()).and_then(Cam::of_view).filter(|_| !(through && i == shot)) {
                    camera(&Cam { eye: c.from_car(v.eye), look: c.from_car(v.look), fov: v.fov }, col, out);
                }
            }
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn near(a: [f32; 3], b: [f32; 3]) {
        assert!(len(sub(a, b)) < 0.02, "{a:?} {b:?}");
    }

    #[test]
    fn a_view_is_what_the_camera_sees() {
        // yaw 90, level: looking along -x, as the viewer has it
        let v = json!({"pos": [10.0, 5.0, 0.0], "mode": "orbit", "distance": 50.0, "fov": 60.0, "view": {"dir": [-1.0, 0.0, 0.0]}});
        let c = Cam::of_viewer(&v).unwrap();
        assert_eq!(c.view(), json!({"eye": [10.0, 5.0, 0.0], "look": [-40.0, 5.0, 0.0]}));
        let m = c.command();
        assert!((m["yaw"].as_f64().unwrap() - 90.0).abs() < 0.01 && m["pitch"].as_f64().unwrap().abs() < 0.01 && m["mode"] == "fly");
        let down = Cam { eye: [0.0, 10.0, 0.0], look: [0.0, 0.0, -10.0], fov: 35.0 };
        assert!((down.command()["pitch"].as_f64().unwrap() - 45.0).abs() < 0.01 && down.command()["yaw"].as_f64().unwrap().abs() < 0.01);
        assert_eq!(Cam::of_view(&down.view()), Some(down));
    }

    #[test]
    fn a_car_has_its_own_right_and_ahead() {
        // facing +z: its right is -x (y up)
        let c = Car { pos: [100.0, 0.0, 50.0], rot: 0.0 };
        near(c.from_car([0.0, 0.0, 10.0]), [100.0, 3.0, 60.0]);
        near(c.from_car([5.0, 0.0, 0.0]), [95.0, 3.0, 50.0]);
        let c = Car { pos: [3.0, 1.0, -7.0], rot: 2.1 };
        near(c.as_seen(c.from_car([4.0, 5.0, -6.0])), [4.0, 5.0, -6.0]);
    }

    #[test]
    fn round_a_car_nought_is_behind_it() {
        let c = Middle::Car(Car { pos: [0.0, 0.0, 0.0], rot: 0.0 });
        let o = json!({"radius": 20, "height": 4, "from": 0, "turn": 180});
        near(orbit(&o, c, 0.0).eye, [0.0, 9.0, -20.0]);
        near(orbit(&o, c, 1.0).eye, [0.0, 9.0, 20.0]);
        assert_eq!(orbit_from(&orbit(&o, c, 1.0), c), (20.0, 4.0, 180.0));
        let p = Middle::Point([5.0, 0.0, 5.0]);
        near(orbit(&json!({"radius": 10, "height": 0, "from": 90}), p, 0.0).eye, [15.0, 0.0, 5.0]);
    }

    #[test]
    fn shots_in_words_and_lines() {
        let name = |_: &str| "you".to_string();
        let v = json!({"eye": [0, 5, 0], "look": [0, 5, 50]});
        let s = json!({"shots": [{"seconds": 2, "views": [v]}, {"views": [v, v], "watches": "x"}, {"orbit": {"around": "x"}}, {"orbit": {"around": [0, 0, 0]}}, {"rides": "x", "views": [v]}]});
        assert_eq!(shots(&s).iter().map(|x| words(x, &name)).collect::<Vec<_>>(), ["stands", "moves, its eye on you", "goes round you", "goes round a place", "rides on you"]);
        assert_eq!(total(&s), 18.0);
        let mut out = vec![];
        marks(&s, 0, 0, false, &|l| (l == "x").then_some(Car { pos: [0.0; 3], rot: 0.0 }), &mut out);
        assert!(out.len() > 40 && out.iter().all(|m| m["kind"] == "line"));
        let mut few = vec![];
        marks(&s, 0, 0, true, &|_| None, &mut few);
        assert!(few.len() < out.len() - 8);
    }
}
