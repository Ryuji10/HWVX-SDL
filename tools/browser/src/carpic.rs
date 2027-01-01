//! A menu picture of a car model (.glb), drawn without a graphics card: from the front left as the
//! game's own are, on nothing. A car dropped on the editor gets one, so that the vehicle select shows
//! it and not the car it is made from. What its materials are comes from their names, as in the game
//! (src/game/Port_CarModel.c).
use crate::art::Image;
use serde_json::Value;

/// As the game's icons are taken: how far round and up the camera is, how wide it sees, in degrees.
const ROUND: f32 = 45.0;
const UP: f32 = 23.0;
const WIDE: f32 = 30.0;
/// Drawn this many times larger, and made smaller for smooth edges.
const FINE: usize = 2;

type V3 = [f32; 3];
type M4 = [f32; 16]; // columns

fn dot(a: V3, b: V3) -> f32 {
    a[0] * b[0] + a[1] * b[1] + a[2] * b[2]
}
fn sub(a: V3, b: V3) -> V3 {
    [a[0] - b[0], a[1] - b[1], a[2] - b[2]]
}
fn cross(a: V3, b: V3) -> V3 {
    [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]]
}
fn unit(a: V3) -> V3 {
    let l = dot(a, a).sqrt();
    if l > 1e-12 { a.map(|x| x / l) } else { [0.0, 1.0, 0.0] }
}
fn mul(a: &M4, b: &M4) -> M4 {
    std::array::from_fn(|i| (0..4).map(|k| a[k * 4 + i % 4] * b[i / 4 * 4 + k]).sum())
}
fn turn(m: &M4, v: V3, w: f32) -> V3 {
    std::array::from_fn(|i| m[i] * v[0] + m[4 + i] * v[1] + m[8 + i] * v[2] + m[12 + i] * w)
}

#[derive(Clone, Copy, PartialEq)]
enum Look {
    Plain,
    Paint,
    Glass,
    Chrome,
}

struct Material {
    look: Look,
    colour: [f32; 4],
    picture: Option<usize>,
    holes: bool,
}

#[derive(Clone, Copy)]
struct Corner {
    at: V3,
    n: V3,
    uv: [f32; 2],
}

struct Glb<'a> {
    v: Value,
    bin: &'a [u8],
}

impl<'a> Glb<'a> {
    fn open(b: &'a [u8]) -> Option<Self> {
        let n = u32::from_le_bytes(b.get(12..16)?.try_into().ok()?) as usize;
        if !b.starts_with(b"glTF") || b.get(16..20)? != b"JSON" {
            return None;
        }
        Some(Glb { v: serde_json::from_slice(b.get(20..20usize.checked_add(n)?)?).ok()?, bin: b.get(28 + n..).unwrap_or(&[]) })
    }

    /// The bytes of a buffer view.
    fn view(&self, i: &Value) -> Option<(&'a [u8], usize)> {
        let w = &self.v["bufferViews"][i.as_u64()? as usize];
        let at = w["byteOffset"].as_u64().unwrap_or(0) as usize;
        Some((self.bin.get(at..at.checked_add(w["byteLength"].as_u64()? as usize)?)?, w["byteStride"].as_u64().unwrap_or(0) as usize))
    }

    /// An accessor's floats, `n` to a corner.
    fn floats(&self, i: &Value, n: usize) -> Option<Vec<f32>> {
        let a = &self.v["accessors"][i.as_u64()? as usize];
        let (b, stride) = self.view(&a["bufferView"])?;
        if a["componentType"].as_u64()? != 5126 {
            return None;
        }
        let (at, stride) = (a["byteOffset"].as_u64().unwrap_or(0) as usize, stride.max(n * 4));
        let count = a["count"].as_u64()? as usize;
        if count == 0 || at.checked_add((count - 1).checked_mul(stride)?)?.checked_add(n * 4)? > b.len() {
            return None;
        }
        Some((0..count).flat_map(|c| (0..n).map(move |k| at + c * stride + k * 4)).map(|o| f32::from_le_bytes(b[o..o + 4].try_into().unwrap())).collect())
    }

    fn indices(&self, i: &Value) -> Option<Vec<usize>> {
        let a = &self.v["accessors"][i.as_u64()? as usize];
        let (b, _) = self.view(&a["bufferView"])?;
        let size = match a["componentType"].as_u64()? {
            5121 => 1,
            5123 => 2,
            5125 => 4,
            _ => return None,
        };
        let at = a["byteOffset"].as_u64().unwrap_or(0) as usize;
        let b = b.get(at..at.checked_add((a["count"].as_u64()? as usize).checked_mul(size)?)?)?;
        Some(b.chunks_exact(size).map(|c| c.iter().rev().fold(0, |n, x| n << 8 | *x as usize)).collect())
    }

    fn pose(n: &Value) -> M4 {
        let list = |k: &str, d: &[f32]| -> Vec<f32> {
            let l: Vec<f32> = n[k].as_array().into_iter().flatten().filter_map(|x| x.as_f64()).map(|x| x as f32).collect();
            if l.len() == d.len() { l } else { d.to_vec() }
        };
        if n["matrix"].is_array() {
            return list("matrix", &[1., 0., 0., 0., 0., 1., 0., 0., 0., 0., 1., 0., 0., 0., 0., 1.]).try_into().unwrap();
        }
        let (t, r, s) = (list("translation", &[0.; 3]), list("rotation", &[0., 0., 0., 1.]), list("scale", &[1.; 3]));
        let (x, y, z, w) = (r[0], r[1], r[2], r[3]);
        [
            (1. - 2. * (y * y + z * z)) * s[0], 2. * (x * y + z * w) * s[0], 2. * (x * z - y * w) * s[0], 0.,
            2. * (x * y - z * w) * s[1], (1. - 2. * (x * x + z * z)) * s[1], 2. * (y * z + x * w) * s[1], 0.,
            2. * (x * z + y * w) * s[2], 2. * (y * z - x * w) * s[2], (1. - 2. * (x * x + y * y)) * s[2], 0.,
            t[0], t[1], t[2], 1.,
        ]
    }

    fn materials(&self) -> Vec<Material> {
        self.v["materials"].as_array().into_iter().flatten().map(|m| {
            let name = m["name"].as_str().unwrap_or("").to_ascii_lowercase();
            let pbr = &m["pbrMetallicRoughness"];
            let c: Vec<f32> = pbr["baseColorFactor"].as_array().into_iter().flatten().filter_map(|x| x.as_f64()).map(|x| x as f32).collect();
            Material {
                look: if name.contains("glass") || name.contains("window") || name.contains("metal") {
                    Look::Glass
                } else if name.contains("chrome") {
                    Look::Chrome
                } else if name.contains("paint") {
                    Look::Paint
                } else {
                    Look::Plain
                },
                // (kept linear in the file)
                colour: std::array::from_fn(|i| c.get(i).map_or(1.0, |x| if i < 3 { x.clamp(0.0, 1.0).powf(1.0 / 2.2) } else { *x })),
                picture: pbr["baseColorTexture"]["index"].as_u64().and_then(|t| self.v["textures"][t as usize]["source"].as_u64()).map(|i| i as usize),
                holes: m["alphaMode"].as_str().is_some_and(|a| a != "OPAQUE"),
            }
        }).collect()
    }

    fn pictures(&self) -> Vec<Option<Image>> {
        self.v["images"].as_array().into_iter().flatten().map(|i| {
            let img = crate::install::picture_of(self.view(&i["bufferView"])?.0)?;
            Some(crate::install::thumbnail(&img, 1024))
        }).collect()
    }

    /// Each triangle and its material, in the model's own space, without the damaged parts.
    fn triangles(&self) -> Vec<([Corner; 3], usize)> {
        let empty = vec![];
        let nodes = self.v["nodes"].as_array().unwrap_or(&empty);
        let mut from = vec![None; nodes.len()];
        for (i, n) in nodes.iter().enumerate() {
            for c in n["children"].as_array().into_iter().flatten().filter_map(|c| c.as_u64()) {
                if let Some(f) = from.get_mut(c as usize) {
                    *f = Some(i);
                }
            }
        }
        let mut out = vec![];
        for (i, n) in nodes.iter().enumerate() {
            let Some(mesh) = n["mesh"].as_u64() else { continue };
            if n["name"].as_str().unwrap_or("").to_ascii_lowercase().contains("damage") {
                continue;
            }
            let (mut m, mut up) = (Self::pose(n), from[i]);
            for _ in 0..nodes.len() {
                let Some(p) = up else { break };
                m = mul(&Self::pose(&nodes[p]), &m);
                up = from[p];
            }
            for p in self.v["meshes"][mesh as usize]["primitives"].as_array().into_iter().flatten() {
                if p["mode"].as_u64().unwrap_or(4) != 4 {
                    continue;
                }
                let Some(at) = self.floats(&p["attributes"]["POSITION"], 3) else { continue };
                let (nrm, uv) = (self.floats(&p["attributes"]["NORMAL"], 3), self.floats(&p["attributes"]["TEXCOORD_0"], 2));
                let list = if p["indices"].is_null() { Some((0..at.len() / 3).collect()) } else { self.indices(&p["indices"]) };
                let Some(list) = list else { continue };
                let flip = dot(cross(turn(&m, [1., 0., 0.], 0.), turn(&m, [0., 1., 0.], 0.)), turn(&m, [0., 0., 1.], 0.)) < 0.0; // (mirrored)
                for t in list.chunks_exact(3) {
                    if t.iter().any(|&c| c * 3 + 2 >= at.len()) {
                        continue;
                    }
                    let mut c: [Corner; 3] = std::array::from_fn(|k| {
                        let c = t[k];
                        Corner {
                            at: turn(&m, [at[c * 3], at[c * 3 + 1], at[c * 3 + 2]], 1.0),
                            n: nrm.as_ref().and_then(|n| n.get(c * 3..c * 3 + 3)).map_or([0.0; 3], |n| unit(turn(&m, [n[0], n[1], n[2]], 0.0))),
                            uv: uv.as_ref().and_then(|u| u.get(c * 2..c * 2 + 2)).map_or([0.0; 2], |u| [u[0], u[1]]),
                        }
                    });
                    if flip {
                        c.swap(1, 2);
                    }
                    if c.iter().any(|c| !c.at.iter().chain(&c.n).chain(&c.uv).all(|x| x.is_finite())) {
                        continue;
                    }
                    if nrm.is_none() {
                        let n = unit(cross(sub(c[1].at, c[0].at), sub(c[2].at, c[0].at)));
                        c.iter_mut().for_each(|c| c.n = n);
                    }
                    out.push((c, p["material"].as_u64().map_or(usize::MAX, |m| m as usize)));
                }
            }
        }
        out
    }
}

/// The picture at `uv`, between its points.
fn point(img: &Image, uv: [f32; 2]) -> [f32; 4] {
    let (x, y) = (uv[0].rem_euclid(1.0) * img.w as f32 - 0.5, uv[1].rem_euclid(1.0) * img.h as f32 - 0.5);
    let (fx, fy) = (x - x.floor(), y - y.floor());
    let at = |dx: i32, dy: i32| {
        let (x, y) = ((x.floor() as i32 + dx).rem_euclid(img.w as i32) as usize, (y.floor() as i32 + dy).rem_euclid(img.h as i32) as usize);
        &img.rgba[(y * img.w + x) * 4..][..4]
    };
    let (a, b, c, d) = (at(0, 0), at(1, 0), at(0, 1), at(1, 1));
    std::array::from_fn(|i| {
        let f = |p: &[u8]| p[i] as f32 / 255.0;
        (f(a) * (1.0 - fx) + f(b) * fx) * (1.0 - fy) + (f(c) * (1.0 - fx) + f(d) * fx) * fy
    })
}

/// What a mirror facing the way of `r` shows: a bright sky over a dark ground, with a soft line between.
fn sky(r: V3) -> V3 {
    let t = ((r[1] + 0.08) / 0.2).clamp(0.0, 1.0);
    let t = t * t * (3.0 - 2.0 * t);
    let high = (r[1].max(0.0)).sqrt();
    std::array::from_fn(|i| [0.13, 0.14, 0.17][i] * (1.0 - t) + ([0.62, 0.70, 0.86][i] + [0.38, 0.30, 0.14][i] * high) * t)
}

fn shade(look: Look, c: V3, n: V3, eye: V3) -> V3 {
    let up = 0.5 + 0.5 * n[1];
    let key = dot(n, unit([0.35, 1.0, 0.55])).max(0.0);
    let side = dot(n, unit([1.0, 0.1, -0.6])).max(0.0);
    let light: V3 = std::array::from_fn(|i| 0.34 + 0.22 * up + 0.55 * key + side * [0.10, 0.14, 0.24][i]);
    let d = dot(n, eye);
    let r = sub(n.map(|x| 2.0 * d * x), eye);
    let edge = (1.0 - d.clamp(0.0, 1.0)).powi(4);
    let mirror = sky(r);
    let k = match look {
        Look::Plain => 0.0,
        Look::Paint => 0.10 + 0.45 * edge,
        Look::Glass => 0.28 + 0.5 * edge,
        Look::Chrome => 0.88,
    };
    std::array::from_fn(|i| c[i] * light[i] * (1.0 - k * if look == Look::Paint { 0.4 } else { 1.0 }) + mirror[i] * k * if look == Look::Chrome { 0.35 + 0.65 * c[i] } else { 1.0 })
}

/// The model in `glb`, `w` x `h`, on nothing. None when it can't be read.
pub fn draw(glb: &[u8], w: usize, h: usize) -> Option<Image> {
    draw_from(glb, w, h, ROUND, UP)
}

/// A wheel (its outside at +x), as the rim select shows the ones that come with the port.
pub fn draw_wheel(glb: &[u8], w: usize, h: usize) -> Option<Image> {
    draw_from(glb, w, h, 60.0, 8.0)
}

/// How large it all is, from corner to corner.
pub fn bounds(glb: &[u8]) -> Option<(V3, V3)> {
    let mut b: Option<(V3, V3)> = None;
    for c in Glb::open(glb)?.triangles().iter().flat_map(|t| &t.0) {
        let (lo, hi) = b.get_or_insert((c.at, c.at));
        for i in 0..3 {
            lo[i] = lo[i].min(c.at[i]);
            hi[i] = hi[i].max(c.at[i]);
        }
    }
    b
}

/// What its scene says of itself (a custom property of Blender's scene): `key`'s text.
pub fn says(glb: &[u8], key: &str) -> Option<String> {
    let g = Glb::open(glb)?;
    let i = g.v["scene"].as_u64().unwrap_or(0) as usize;
    g.v["scenes"][i]["extras"][key].as_str().map(str::to_string)
}

/// The pictures in it, as wide and high as they are.
pub fn picture_sizes(glb: &[u8]) -> Vec<(usize, usize)> {
    Glb::open(glb).map(|g| g.pictures().iter().map(|p| p.as_ref().map_or((0, 0), |p| (p.w, p.h))).collect()).unwrap_or_default()
}

/// The model seen from so far round its front, and so far above.
pub fn draw_turned(glb: &[u8], w: usize, h: usize, round: f32, up: f32) -> Option<Image> {
    draw_from(glb, w, h, round, up)
}

/// The model on the roof of a plain grey car, in metres: so large, turned so many degrees, its origin there.
pub fn draw_on_roof(glb: &[u8], scale: f32, turned: f32, place: V3, w: usize, h: usize) -> Option<Image> {
    let g = Glb::open(glb)?;
    let mut list = g.triangles();
    let (s, c) = turned.to_radians().sin_cos();
    for t in &mut list {
        for c2 in &mut t.0 {
            let r = |v: V3| [v[0] * c + v[2] * s, v[1], v[2] * c - v[0] * s];
            c2.n = r(c2.n);
            let a = r(c2.at);
            c2.at = std::array::from_fn(|i| a[i] * scale + place[i]);
        }
    }
    // the car: its body, its cabin (narrower on top), its wheels
    let mut slab = |lo: V3, hi: V3, top: f32| {
        let p = |i: usize| {
            let k = if i & 2 != 0 { top } else { 1.0 };
            let m = [(lo[0] + hi[0]) / 2.0, 0.0, (lo[2] + hi[2]) / 2.0];
            let v = [if i & 1 != 0 { hi[0] } else { lo[0] }, if i & 2 != 0 { hi[1] } else { lo[1] }, if i & 4 != 0 { hi[2] } else { lo[2] }];
            [m[0] + (v[0] - m[0]) * k, v[1], m[2] + (v[2] - m[2]) * k]
        };
        for q in [[0, 4, 6, 2], [1, 3, 7, 5], [0, 1, 5, 4], [2, 6, 7, 3], [0, 2, 3, 1], [4, 5, 7, 6]] {
            let v = q.map(p);
            let n = unit(cross(sub(v[1], v[0]), sub(v[2], v[0])));
            for t in [[0, 1, 2], [0, 2, 3]] {
                list.push((t.map(|k| Corner { at: v[k], n, uv: [0.0; 2] }), usize::MAX));
            }
        }
    };
    slab([-0.95, -0.98, -2.05], [0.95, -0.46, 2.15], 0.93);
    slab([-0.82, -0.46, -1.25], [0.82, 0.0, 1.05], 0.72);
    for (x, z) in [(-1.0, -1.35), (0.78, -1.35), (-1.0, 1.4), (0.78, 1.4)] {
        slab([x, -1.25, z - 0.33], [x + 0.22, -0.62, z + 0.33], 0.8);
    }
    render(&g, list, w, h, 38.0, 20.0)
}

fn draw_from(glb: &[u8], w: usize, h: usize, round: f32, up: f32) -> Option<Image> {
    let g = Glb::open(glb)?;
    let list = g.triangles();
    render(&g, list, w, h, round, up)
}

fn render(g: &Glb, mut list: Vec<([Corner; 3], usize)>, w: usize, h: usize, round: f32, up: f32) -> Option<Image> {
    if list.is_empty() {
        return None;
    }
    let (looks, pictures) = (g.materials(), g.pictures());
    let (a, u) = (round.to_radians(), up.to_radians());
    let back = [a.sin() * u.cos(), u.sin(), a.cos() * u.cos()];
    let right = unit(cross([0.0, 1.0, 0.0], back));
    let over = cross(back, right);
    let (mut lo, mut hi) = ([f32::MAX; 3], [f32::MIN; 3]);
    for c in list.iter().flat_map(|t| &t.0) {
        for i in 0..3 {
            lo[i] = lo[i].min(c.at[i]);
            hi[i] = hi[i].max(c.at[i]);
        }
    }
    let size = dot(sub(hi, lo), sub(hi, lo)).sqrt();
    if !(size > 1e-6 && size.is_finite()) {
        return None;
    }
    // moved, not turned, until the car fills the picture; everything goes by the car's size
    let lens = 0.5 / (WIDE.to_radians() * 0.5).tan(); // (of the picture's width)
    let mut mid: V3 = std::array::from_fn(|i| (lo[i] + hi[i]) * 0.5);
    let mut away = 2.4 * size;
    let see = |p: V3, mid: V3, away: f32| {
        let d = sub(p, mid);
        let z = away - dot(d, back);
        [dot(d, right) / z * lens, dot(d, over) / z * lens, z]
    };
    let tall = h as f32 / w as f32;
    for _ in 0..12 {
        let (mut x, mut y) = ([f32::MAX, f32::MIN], [f32::MAX, f32::MIN]);
        for c in list.iter().flat_map(|t| &t.0) {
            let s = see(c.at, mid, away);
            x = [x[0].min(s[0]), x[1].max(s[0])];
            y = [y[0].min(s[1]), y[1].max(s[1])];
        }
        let (sx, sy) = ((x[0] + x[1]) * 0.5 * away / lens, (y[0] + y[1]) * 0.5 * away / lens);
        mid = std::array::from_fn(|i| mid[i] + right[i] * sx + over[i] * sy);
        away = (away * ((x[1] - x[0]) / 0.94).max((y[1] - y[0]) / (0.94 * tall))).max(size * 0.6);
    }
    // glass and what has holes after the rest
    list.sort_by_key(|t| looks.get(t.1).is_some_and(|m| m.holes));
    let (fw, fh) = (w * FINE, h * FINE);
    let mut near = vec![0.0f32; fw * fh]; // (1 / how far)
    let mut out = vec![0u8; fw * fh * 4];
    for (t, m) in &list {
        let m = looks.get(*m);
        let (look, colour) = m.map_or((Look::Plain, [0.42, 0.44, 0.48, 1.0]), |m| (m.look, m.colour));
        let picture = m.and_then(|m| m.picture).and_then(|i| pictures.get(i)).and_then(Option::as_ref);
        let p: [V3; 3] = std::array::from_fn(|i| {
            let s = see(t[i].at, mid, away);
            [(s[0] + 0.5) * fw as f32, (0.5 * tall - s[1]) * fw as f32, 1.0 / s[2]]
        });
        let area = (p[1][0] - p[0][0]) * (p[2][1] - p[0][1]) - (p[2][0] - p[0][0]) * (p[1][1] - p[0][1]);
        if !(area < -1e-9) {
            continue; // (its back, or nothing)
        }
        let span = |k: usize, most: usize| {
            let (a, b) = (p[0][k].min(p[1][k]).min(p[2][k]), p[0][k].max(p[1][k]).max(p[2][k]));
            (a.max(0.0) as usize, ((b + 1.0).max(0.0) as usize).min(most))
        };
        let ((x0, x1), (y0, y1)) = (span(0, fw), span(1, fh));
        for y in y0..y1 {
            for x in x0..x1 {
                let (px, py) = (x as f32 + 0.5, y as f32 + 0.5);
                let e = |a: V3, b: V3| ((b[0] - a[0]) * (py - a[1]) - (px - a[0]) * (b[1] - a[1])) / area;
                let k = [e(p[1], p[2]), e(p[2], p[0]), e(p[0], p[1])];
                if k.iter().any(|k| *k < 0.0) {
                    continue;
                }
                let z = k[0] * p[0][2] + k[1] * p[1][2] + k[2] * p[2][2];
                let o = y * fw + x;
                if z <= near[o] {
                    continue;
                }
                let k: V3 = std::array::from_fn(|i| k[i] * p[i][2] / z);
                let mix = |f: &dyn Fn(&Corner) -> f32| k[0] * f(&t[0]) + k[1] * f(&t[1]) + k[2] * f(&t[2]);
                let mut c = colour;
                if let Some(img) = picture {
                    let q = point(img, [mix(&|c| c.uv[0]), mix(&|c| c.uv[1])]);
                    c = std::array::from_fn(|i| c[i] * q[i]);
                }
                if m.is_some_and(|m| m.holes) && look != Look::Glass && c[3] < 0.5 {
                    continue;
                }
                let n = unit(std::array::from_fn(|i| mix(&|c| c.n[i])));
                let at: V3 = std::array::from_fn(|i| mix(&|c| c.at[i]));
                let eye = unit(sub(std::array::from_fn(|i| mid[i] + back[i] * away), at));
                let s = shade(look, [c[0], c[1], c[2]], n, eye);
                near[o] = z;
                for i in 0..3 {
                    out[o * 4 + i] = (s[i].clamp(0.0, 1.0) * 255.0 + 0.5) as u8;
                }
                out[o * 4 + 3] = 255;
            }
        }
    }
    // made smaller: the colour of what is there alone, so that the edges don't go dark
    let mut rgba = Vec::with_capacity(w * h * 4);
    for y in 0..h {
        for x in 0..w {
            let mut s = [0u32; 4];
            for (dx, dy) in (0..FINE * FINE).map(|i| (i % FINE, i / FINE)) {
                let q = &out[((y * FINE + dy) * fw + x * FINE + dx) * 4..][..4];
                if q[3] > 0 {
                    (0..3).for_each(|i| s[i] += q[i] as u32);
                    s[3] += 1;
                }
            }
            rgba.extend([0, 1, 2].map(|i| (s[i] / s[3].max(1)) as u8));
            rgba.push((s[3] * 255 / (FINE * FINE) as u32) as u8);
        }
    }
    Some(Image { w, h, rgba })
}

#[cfg(test)]
mod tests {
    use super::*;

    /// A box in red paint, longer than wide, in a node of its own size.
    fn glb() -> Vec<u8> {
        let mut bin: Vec<u8> = vec![];
        for p in [[-1.0f32, 0.0, -2.0], [1.0, 0.0, -2.0], [1.0, 1.0, -2.0], [-1.0, 1.0, -2.0], [-1.0, 0.0, 2.0], [1.0, 0.0, 2.0], [1.0, 1.0, 2.0], [-1.0, 1.0, 2.0]] {
            p.iter().for_each(|x| bin.extend(x.to_le_bytes()));
        }
        for i in [0u16, 2, 1, 0, 3, 2, 4, 5, 6, 4, 6, 7, 0, 1, 5, 0, 5, 4, 3, 7, 6, 3, 6, 2, 1, 2, 6, 1, 6, 5, 0, 4, 7, 0, 7, 3] {
            bin.extend(i.to_le_bytes());
        }
        let mut json = serde_json::json!({
            "nodes": [{"name": "Body", "mesh": 0, "scale": [2.0, 2.0, 2.0]}],
            "meshes": [{"primitives": [{"attributes": {"POSITION": 0}, "indices": 1, "material": 0}]}],
            "materials": [{"name": "Paint", "pbrMetallicRoughness": {"baseColorFactor": [1.0, 0.0, 0.0, 1.0]}}],
            "accessors": [{"bufferView": 0, "componentType": 5126, "count": 8, "type": "VEC3"}, {"bufferView": 1, "componentType": 5123, "count": 36, "type": "SCALAR"}],
            "bufferViews": [{"buffer": 0, "byteOffset": 0, "byteLength": 96}, {"buffer": 0, "byteOffset": 96, "byteLength": 72}],
        }).to_string().into_bytes();
        json.resize(json.len().next_multiple_of(4), b' ');
        let mut b = b"glTF\x02\0\0\0".to_vec();
        b.extend(((28 + json.len() + bin.len()) as u32).to_le_bytes());
        b.extend((json.len() as u32).to_le_bytes());
        b.extend(b"JSON");
        b.extend(&json);
        b.extend((bin.len() as u32).to_le_bytes());
        b.extend(b"BIN\0");
        b.extend(bin);
        b
    }

    #[test]
    fn a_box_fills_the_picture() {
        let img = draw(&glb(), 96, 64).unwrap();
        let on = |x: usize, y: usize| img.rgba[(y * 96 + x) * 4 + 3] > 0;
        let columns: Vec<usize> = (0..96).filter(|&x| (0..64).any(|y| on(x, y))).collect();
        let rows: Vec<usize> = (0..64).filter(|&y| (0..96).any(|x| on(x, y))).collect();
        assert!(columns[0] <= 4 && *columns.last().unwrap() >= 91 || rows[0] <= 3 && *rows.last().unwrap() >= 60, "{columns:?} {rows:?}");
        assert!(!on(0, 0) && on(48, 32));
        let p = &img.rgba[(32 * 96 + 48) * 4..][..4];
        assert!(p[0] > 100 && p[0] > 2 * p[1] && p[0] > 2 * p[2], "{p:?}");
    }

    #[test]
    fn a_damaged_file_draws_nothing_or_something() {
        let b = glb();
        for n in 0..b.len() {
            let _ = draw(&b[..n], 12, 8);
            let mut c = b.clone();
            c[n] ^= 0x55;
            let _ = draw(&c, 12, 8);
        }
    }
}
