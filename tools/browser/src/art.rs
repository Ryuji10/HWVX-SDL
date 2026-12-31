//! The cars' names, menu pictures and textures, read from the player's own game files on a
//! thread: what the car list shows, and what a dropped picture is compared with
//! ([`CarArt::closest`]) to tell which car's paint it is an edited copy of.
//!
//! A texture is named by its number in the port's export and texture packs
//! (`HW_Cars/car_9/1.png`), which is the GameCube's on every release.

use crate::cars;
use crate::content_retail::texture_counterparts;
use std::path::Path;

/// The PS2 prototype's cars: folder names of the skins folder (Port_ProtoCarName).
pub const BETA: [&str; 3] = ["Fandango", "Sweet 16 II", "Jester"];

/// A mod's car with a model of its own: it has skins as the game's cars do, by its name.
#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub struct OwnCar {
    pub name: &'static str,
    /// the pictures in its model, and which is its body's paint
    pub pictures: u32,
    pub body: u32,
    pub there: bool,
}

/// Those the game's folder has, or had since the editor was opened: a car's number, past
/// [`num_cars`], is its place here and stays its own.
static OWN: std::sync::RwLock<Vec<OwnCar>> = std::sync::RwLock::new(Vec::new());

/// The own cars there are now: name, how many pictures, which is the body's.
pub fn set_own_cars(cars: Vec<(String, u32, u32)>) {
    let Ok(mut own) = OWN.write() else { return };
    own.iter_mut().for_each(|c| c.there = false);
    for (name, pictures, body) in cars {
        match own.iter_mut().find(|c| c.name.eq_ignore_ascii_case(&name)) {
            Some(c) => *c = OwnCar { pictures, body, there: true, ..*c },
            None => own.push(OwnCar { name: Box::leak(name.into_boxed_str()), pictures, body, there: true }),
        }
    }
}

pub fn own_car(n: usize) -> Option<OwnCar> {
    OWN.read().ok()?.get(n.checked_sub(num_cars())?).copied()
}

/// Every car there is: the game's, then the own ones.
pub fn all_cars() -> Vec<usize> {
    let own = OWN.read().map(|l| l.iter().enumerate().filter(|c| c.1.there).map(|c| num_cars() + c.0).collect::<Vec<_>>()).unwrap_or_default();
    (0..num_cars()).chain(own).collect()
}

pub fn is_car(n: usize) -> bool {
    n < num_cars() || own_car(n).is_some_and(|c| c.there)
}

/// A car by the name of its folder in skins/ and engines/.
pub fn car_by_name(name: &str) -> Option<usize> {
    let n = name.trim();
    if let Some(i) = all_cars().into_iter().skip(num_cars()).find(|c| car_name(*c).eq_ignore_ascii_case(n)) {
        return Some(i);
    }
    if let Some(i) = cars::RETAIL.iter().chain(&BETA).position(|c| c.eq_ignore_ascii_case(n)) {
        return Some(i);
    }
    let k = n.strip_prefix("car_").or_else(|| n.strip_prefix("Car_"))?.parse::<usize>().ok()?;
    (k < cars::RETAIL.len()).then_some(k)
}

/// The name of car n (past the 33: the beta cars, then the own ones).
pub fn car_name(n: usize) -> &'static str {
    cars::RETAIL.get(n).or_else(|| BETA.get(n.wrapping_sub(cars::RETAIL.len()))).copied().or_else(|| own_car(n).map(|c| c.name)).unwrap_or("?")
}

pub fn num_cars() -> usize {
    cars::RETAIL.len() + BETA.len()
}

/// Letters and digits only, lower case.
pub fn plain(s: &str) -> String {
    s.chars().filter(|c| c.is_alphanumeric()).flat_map(char::to_lowercase).collect()
}

/// The car whose name is in `text` ("shostopper_flames.png"), the longest name first, and what
/// is left of the text without it ("flames").
pub fn car_in_text(text: &str) -> Option<(usize, String)> {
    // (and by the part of a name people use for the whole)
    const SHORT: [(usize, &str); 16] = [
        (0, "Twin Mill"), (2, "Overbored"), (3, "MST"), (3, "Suzuka"), (9, "Showstopper"), (9, "Stopper"), (10, "Hammered"), (13, "Deora"), (18, "Rigor"),
        (20, "Splittin Image"), (21, "Greased"), (24, "Sol Aire"), (24, "CX4"), (25, "School Bus"), (28, "Crazy 8s"), (32, "Jet Threat"),
    ];
    let mut names: Vec<(usize, &str)> = all_cars().into_iter().map(|i| (i, car_name(i))).chain(SHORT).collect();
    names.sort_by_key(|(_, n)| std::cmp::Reverse(plain(n).len()));
    let chars: Vec<char> = text.chars().collect();
    for (i, n) in names {
        let want: Vec<char> = plain(n).chars().collect();
        for at in 0..chars.len() {
            // from the start of a word on
            if !chars[at].is_alphanumeric() || at > 0 && chars[at - 1].is_alphanumeric() && !(chars[at].is_uppercase() && chars[at - 1].is_lowercase()) {
                continue;
            }
            // the name from `at`, whatever is between its letters
            let (mut k, mut j) = (at, 0);
            while k < chars.len() && j < want.len() {
                if chars[k].is_alphanumeric() {
                    if !chars[k].to_lowercase().eq(std::iter::once(want[j])) {
                        break;
                    }
                    j += 1;
                }
                k += 1;
            }
            // (a short one, "MST", only as a word of its own)
            let ends = chars.get(k).is_none_or(|c| !c.is_alphanumeric());
            if j == want.len() && (ends || want.len() > 5) {
                let rest: String = chars[..at].iter().chain(&chars[k..]).collect();
                return Some((i, tidy(&rest)));
            }
        }
    }
    None
}

/// A file's stem as a name a person would give: `_` and `-` as spaces, the ends trimmed, the
/// first letter of each word up when it is all lower case.
pub fn tidy(stem: &str) -> String {
    let s: String = stem.chars().map(|c| if c == '_' { ' ' } else { c }).collect();
    let s = s.trim_matches(|c: char| c.is_whitespace() || "-.,()[]".contains(c)).to_string();
    let s = s.split_whitespace().collect::<Vec<_>>().join(" ");
    if s.chars().any(char::is_uppercase) {
        return s;
    }
    s.split(' ')
        .map(|w| {
            let mut c = w.chars();
            c.next().map(|f| f.to_uppercase().chain(c).collect::<String>()).unwrap_or_default()
        })
        .collect::<Vec<_>>()
        .join(" ")
}

#[derive(Clone)]
pub struct Image {
    pub w: usize,
    pub h: usize,
    /// RGBA, top row first
    pub rgba: Vec<u8>,
}

/// One texture of a car.
pub struct CarTexture {
    pub car: usize,
    /// its number in the export and in a skin (1.png)
    pub number: u32,
    pub image: Image,
    sketch: Sketch,
}

#[derive(Default)]
pub struct CarArt {
    pub release: &'static str,
    /// the vehicle select's picture of each car, by number
    pub pictures: Vec<Option<Image>>,
    pub textures: Vec<CarTexture>,
}

/// The first car's picture in the vehicle select's pack (HW_IPack interface_3), as the export
/// numbers it: `HW_IPack/interface_3/25.png` is the Twin Mill 2's.
pub const PICTURE_PACK: &str = "HW_IPack/interface_3";
pub const FIRST_PICTURE: u32 = 25;

/// Where a texture pack has the menu picture of car n (None: a beta car's, which the prototype
/// numbers its own way).
pub fn picture_file(car: usize) -> Option<String> {
    match car {
        0..=32 => Some(format!("{PICTURE_PACK}/{}.png", FIRST_PICTURE + car as u32)),
        33 => Some("HW_IPack_beta/interface_3/20.png".into()),
        34 => Some("HW_IPack_beta/interface_3/31.png".into()),
        35 => Some("HW_IPack_beta/interface_3/36.png".into()),
        _ => None,
    }
}

impl CarArt {
    /// Reads HW_Cars and the vehicle select's pack in `data`.
    pub fn read(data: &Path) -> Result<CarArt, String> {
        use xdlrs::modcheck::media::Archive;
        let open = |name: &str| -> Result<Archive, String> {
            let path = xdlrs::cars::find_archive(data, name).filter(|p| p.is_file()).ok_or_else(|| format!("{}: no {name} archive", data.display()))?;
            let bytes = std::fs::read(&path).map_err(|e| format!("{}: {e}", path.display()))?;
            Archive::from_bytes(bytes, &path)
        };
        let mut art = CarArt { pictures: (0..num_cars()).map(|_| None).collect(), ..Default::default() };
        let a = open("HW_Cars")?;
        art.release = a.release;
        for car in 0..cars::RETAIL.len() {
            let pack = format!("car_{car}");
            for (i, image) in textures_of(&a, 0, car as u32)?.into_iter().enumerate() {
                let Some(image) = image else { continue };
                let Some(number) = texture_counterparts("HW_Cars", &pack, a.release, i as u32)[0] else { continue };
                let sketch = Sketch::of(&image);
                art.textures.push(CarTexture { car, number, image, sketch });
            }
        }
        if let Ok(a) = open("HW_IPack")
            && let Ok(all) = textures_of(&a, 1, 3)
        {
            for (i, image) in all.into_iter().enumerate() {
                let Some(n) = texture_counterparts("HW_IPack", "interface_3", a.release, i as u32)[0] else { continue };
                if let Some(car) = n.checked_sub(FIRST_PICTURE).map(|c| c as usize).filter(|c| *c < cars::RETAIL.len()) {
                    art.pictures[car] = image;
                }
            }
        }
        Ok(art)
    }

    pub fn of(&self, car: usize) -> impl Iterator<Item = &CarTexture> {
        self.textures.iter().filter(move |t| t.car == car)
    }

    /// The car's paint: its biggest texture, the first of that size.
    pub fn body(&self, car: usize) -> Option<&CarTexture> {
        let mut best: Option<&CarTexture> = None;
        for t in self.of(car) {
            if best.is_none_or(|b| t.image.w * t.image.h > b.image.w * b.image.h) {
                best = Some(t);
            }
        }
        best
    }

    /// The texture `img` looks like an edited copy of, of one car or of any: car, number and how
    /// alike (0 to 1; what is under [`SURE`] is a guess).
    pub fn closest(&self, img: &Image, car: Option<usize>) -> Option<(usize, u32, f32)> {
        let s = Sketch::of(img);
        self.textures
            .iter()
            .filter(|t| car.is_none_or(|c| c == t.car))
            .map(|t| (t.car, t.number, s.like(&t.sketch)))
            .max_by(|a, b| a.2.total_cmp(&b.2))
    }
}

/// A menu picture from two pictures of the same view, one on black and one on white: what shows
/// through is see-through (worked out from the difference, so the edges are clean), cut to what
/// is there with a little room, `w` by `h`. None: nothing is there.
pub fn cut_out(black: &Image, white: &Image, w: usize, h: usize) -> Option<Image> {
    if (black.w, black.h) != (white.w, white.h) || black.w == 0 {
        return None;
    }
    // colour times cover, and cover (0 to 1)
    let px: Vec<[f32; 4]> = black
        .rgba
        .chunks_exact(4)
        .zip(white.rgba.chunks_exact(4))
        .map(|(b, w)| {
            let through = (0..3).map(|c| w[c].saturating_sub(b[c])).max().unwrap_or(0) as f32 / 255.0;
            [b[0] as f32, b[1] as f32, b[2] as f32, 1.0 - through]
        })
        .collect();
    let there = |x: usize, y: usize| px[y * black.w + x][3] > 0.05;
    let (mut x0, mut y0, mut x1, mut y1) = (black.w, black.h, 0, 0);
    for y in 0..black.h {
        for x in 0..black.w {
            if there(x, y) {
                (x0, y0, x1, y1) = (x0.min(x), y0.min(y), x1.max(x + 1), y1.max(y + 1));
            }
        }
    }
    if x1 <= x0 {
        return None;
    }
    let scale = ((x1 - x0) as f32 / (w as f32 * 0.94)).max((y1 - y0) as f32 / (h as f32 * 0.92));
    let (cx, cy) = ((x0 + x1) as f32 / 2.0, (y0 + y1) as f32 / 2.0);
    const N: usize = 4;
    let mut rgba = Vec::with_capacity(w * h * 4);
    for y in 0..h {
        for x in 0..w {
            let mut s = [0.0f32; 4];
            for k in 0..N * N {
                let fx = cx + (x as f32 + (k % N) as f32 / N as f32 + 0.5 / N as f32 - w as f32 / 2.0) * scale - 0.5;
                let fy = cy + (y as f32 + (k / N) as f32 / N as f32 + 0.5 / N as f32 - h as f32 / 2.0) * scale - 0.5;
                // between the four around it (a view smaller than the picture is made bigger)
                let (ix, iy) = (fx.floor(), fy.floor());
                for (ox, oy) in [(0, 0), (1, 0), (0, 1), (1, 1)] {
                    let (px_, py_) = (ix as i64 + ox, iy as i64 + oy);
                    if px_ >= 0 && py_ >= 0 && (px_ as usize) < black.w && (py_ as usize) < black.h {
                        let g = (1.0 - (fx - px_ as f32).abs()) * (1.0 - (fy - py_ as f32).abs());
                        let p = px[py_ as usize * black.w + px_ as usize];
                        for c in 0..4 {
                            s[c] += p[c] * g;
                        }
                    }
                }
            }
            let n = (N * N) as f32;
            let a = (s[3] / n).clamp(0.0, 1.0);
            let c = |i: usize| if a > 0.004 { (s[i] / n / a).round().clamp(0.0, 255.0) as u8 } else { 0 };
            rgba.extend([c(0), c(1), c(2), (a * 255.0).round() as u8]);
        }
    }
    Some(Image { w, h, rgba })
}

/// The strongest colours of a paint, at most `n`, the most seen first: what a colour skin
/// changes. Greys, black and white are left out (a colour skin leaves them as they are).
pub fn main_colors(img: &Image, n: usize) -> Vec<[u8; 3]> {
    const BINS: usize = 36;
    let mut weight = [0.0f32; BINS];
    let mut best = [([0u8; 3], 0.0f32); BINS];
    for p in img.rgba.chunks_exact(4).step_by((img.w * img.h / 40000).max(1)) {
        let (r, g, b) = (p[0] as f32, p[1] as f32, p[2] as f32);
        let (hi, lo) = (r.max(g).max(b), r.min(g).min(b));
        let c = hi - lo;
        if hi < 40.0 || c < 0.3 * hi {
            continue;
        }
        let h = if hi == r { (g - b) / c + 6.0 } else if hi == g { (b - r) / c + 2.0 } else { (r - g) / c + 4.0 } % 6.0;
        let k = ((h * BINS as f32 / 6.0) as usize).min(BINS - 1);
        let w = c / 255.0;
        weight[k] += w;
        if w * (hi / 255.0) > best[k].1 {
            best[k] = ([p[0], p[1], p[2]], w * (hi / 255.0));
        }
    }
    let total: f32 = weight.iter().sum();
    let mut out = vec![];
    while out.len() < n {
        // a hue with its neighbours, which it takes along
        let near = |k: usize| [(k + BINS - 2) % BINS, (k + BINS - 1) % BINS, k, (k + 1) % BINS, (k + 2) % BINS];
        let sum = |k: usize| near(k).iter().map(|i| weight[*i]).sum::<f32>();
        let Some(k) = (0..BINS).filter(|k| weight[*k] > 0.0).max_by(|a, b| (sum(*a) + weight[*a]).total_cmp(&(sum(*b) + weight[*b]))) else { break };
        if sum(k) < total * 0.04 {
            break;
        }
        out.push(best[k].0);
        for i in near(k) {
            weight[i] = 0.0;
        }
    }
    out
}

pub const SURE: f32 = 0.62;

/// A pack's textures by number, their first level (None: one that can't be read).
fn textures_of(a: &xdlrs::modcheck::media::Archive, typ: u32, id: u32) -> Result<Vec<Option<Image>>, String> {
    use xdlrs::modcheck::media::{RawPack, decode_level, scan_textures, slice};
    let Some(e) = a.entries.iter().find(|e| e.typ == typ && e.id == id) else { return Ok(vec![]) };
    let pk = RawPack::new(a.release, e.typ, a.pack_bytes(e), &e.name)?;
    Ok(scan_textures(&pk)?
        .iter()
        .map(|x| {
            let &(o, n, w, h) = x.levels.first().filter(|l| l.2 > 0 && l.3 > 0 && l.2 <= 2048 && l.3 <= 2048)?;
            let clut = x.clut.map(|o| slice(pk.b, o, (o + 0x400) as i64));
            let mut rgba = decode_level(a.release, x.fmt, slice(pk.b, o, (o + n) as i64), w, h, clut).ok()?;
            if rgba.len() < w * h * 4 {
                return None;
            }
            // the PC's and the PS2's are stored brighter, the square roots of the GameCube's, which
            // the port draws and exports (gx_tex.c, SquareColours)
            if a.release != "gc" {
                for p in rgba.chunks_exact_mut(4) {
                    for c in &mut p[..3] {
                        *c = ((*c as u32 * *c as u32 + 127) / 255) as u8;
                    }
                }
            }
            // (stored bottom row first; the port's export turns them the right way up too)
            rgba = rgba.chunks(w * 4).rev().flatten().copied().collect();
            Some(Image { w, h, rgba })
        })
        .collect())
}

/// What a picture looks like, small: its brightness and its edges in 24 x 24 squares, each
/// evened out, so new colours change it little and another car's paint a lot.
struct Sketch {
    light: Vec<f32>,
    edges: Vec<f32>,
}

const SIDE: usize = 24;

impl Sketch {
    fn of(img: &Image) -> Sketch {
        let mut sum = vec![0.0f32; SIDE * SIDE];
        let mut n = vec![0.0f32; SIDE * SIDE];
        let mut edges = vec![0.0f32; SIDE * SIDE];
        // at most 192 points a side are looked at (a 4096 picture has the same sketch)
        let (sw, sh) = (img.w.min(192), img.h.min(192));
        let at = |x: usize, y: usize| -> f32 {
            let (px, py) = (x * img.w / sw, y * img.h / sh);
            let p = &img.rgba[(py * img.w + px) * 4..][..4];
            0.3 * p[0] as f32 + 0.59 * p[1] as f32 + 0.11 * p[2] as f32
        };
        for y in 0..sh {
            for x in 0..sw {
                let v = at(x, y);
                let k = (y * SIDE / sh) * SIDE + x * SIDE / sw;
                sum[k] += v;
                n[k] += 1.0;
                let dx = if x + 1 < sw { (at(x + 1, y) - v).abs() } else { 0.0 };
                let dy = if y + 1 < sh { (at(x, y + 1) - v).abs() } else { 0.0 };
                edges[k] += (dx + dy).min(60.0);
            }
        }
        let mean = |v: Vec<f32>| -> Vec<f32> { v.iter().zip(&n).map(|(s, n)| if *n > 0.0 { s / n } else { 0.0 }).collect() };
        Sketch { light: even(mean(sum)), edges: even(mean(edges)) }
    }

    /// 1: the same; 0: nothing in common.
    fn like(&self, o: &Sketch) -> f32 {
        let dot = |a: &[f32], b: &[f32]| a.iter().zip(b).map(|(x, y)| x * y).sum::<f32>().abs();
        (0.35 * dot(&self.light, &o.light) + 0.65 * dot(&self.edges, &o.edges)).clamp(0.0, 1.0)
    }
}

/// Around its mean, its length 1.
fn even(v: Vec<f32>) -> Vec<f32> {
    let m = v.iter().sum::<f32>() / v.len() as f32;
    let len = v.iter().map(|x| (x - m) * (x - m)).sum::<f32>().sqrt().max(1e-3);
    v.iter().map(|x| (x - m) / len).collect()
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn a_cut_out_is_clear_around_and_keeps_its_color() {
        // a red square in the middle of a 60 x 60 view, half see-through at its left edge
        let view = |bg: u8| {
            let mut rgba = vec![];
            for y in 0..60 {
                for x in 0..60 {
                    let inside = (20..40).contains(&x) && (20..40).contains(&y);
                    rgba.extend(match (inside, x) {
                        (true, 20) => [(100 + bg as u16 / 2) as u8, bg / 2, bg / 2, 255],
                        (true, _) => [200, 0, 0, 255],
                        _ => [bg, bg, bg, 255],
                    });
                }
            }
            Image { w: 60, h: 60, rgba }
        };
        let i = cut_out(&view(0), &view(255), 48, 32).unwrap();
        let at = |x: usize, y: usize| &i.rgba[(y * 48 + x) * 4..][..4];
        assert_eq!(at(24, 16), [200, 0, 0, 255]);
        assert_eq!(at(0, 0)[3], 0);
        assert_eq!(at(47, 31)[3], 0);
        let blank = Image { w: 4, h: 4, rgba: vec![0; 64] };
        let bright = Image { w: 4, h: 4, rgba: vec![255; 64] };
        assert!(cut_out(&blank, &bright, 48, 32).is_none());
    }

    #[test]
    fn the_colors_of_a_paint() {
        let mut rgba = vec![];
        for i in 0..1000 {
            rgba.extend(match i % 10 {
                0..=5 => [250, 100, 0, 255],
                6 | 7 => [20, 40, 220, 255],
                8 => [12, 12, 12, 255],
                _ => [200, 200, 205, 255],
            });
        }
        let img = Image { w: 100, h: 10, rgba };
        assert_eq!(main_colors(&img, 3), [[250, 100, 0], [20, 40, 220]]);
    }

    #[test]
    fn cars_in_file_names() {
        assert_eq!(car_in_text("shostopper_flames"), Some((9, "Flames".into())));
        assert_eq!(car_in_text("Deora II - Midnight"), Some((13, "Midnight".into())));
        assert_eq!(car_in_text("MS-T Suzuka"), Some((3, "".into())));
        assert_eq!(car_in_text("sweet 16 II gold").map(|c| c.0), Some(34));
        assert_eq!(car_in_text("my flames"), None);
        assert_eq!(car_by_name("Jester"), Some(35));
        assert_eq!(car_by_name("car_9"), Some(9));
        assert_eq!(car_by_name("car_90"), None);
    }

    #[test]
    fn names_as_a_person_writes_them() {
        assert_eq!(tidy("electric_blue"), "Electric Blue");
        assert_eq!(tidy("- NFS style"), "NFS style");
    }

    /// HWVX_DATA: the game's files. HWVX_EXPORT: the port's own export of them, to agree with.
    #[test]
    fn reads_the_players_cars() {
        let Some(data) = std::env::var_os("HWVX_DATA") else { return };
        let art = CarArt::read(Path::new(&data)).unwrap();
        assert!(art.pictures[..33].iter().all(Option::is_some));
        assert!((0..33).all(|c| art.body(c).is_some()));
        let mut own = 0;
        for t in &art.textures {
            // new colours: red and blue swapped, darker
            let mut p = t.image.clone();
            p.rgba.chunks_exact_mut(4).for_each(|c| {
                c.swap(0, 2);
                c[1] = (c[1] as f32 * 0.7) as u8;
            });
            let (car, _, like) = art.closest(&p, None).unwrap();
            own += (car == t.car && like > SURE) as usize;
        }
        println!("{} textures, {own} recognised once recoloured ({})", art.textures.len(), art.release);
        let Some(export) = std::env::var_os("HWVX_EXPORT") else { return };
        let (mut same, mut all) = (0, 0);
        for t in &art.textures {
            let f = Path::new(&export).join(format!("HW_Cars/car_{}/{}.png", t.car, t.number));
            let Ok((w, h, px)) = crate::media::read_png(&f) else { continue };
            all += 1;
            let off: u64 = px.iter().zip(&t.image.rgba).map(|(a, b)| a.abs_diff(*b) as u64).sum();
            let off = off as f64 / px.len().max(1) as f64;
            if (w as usize, h as usize) == (t.image.w, t.image.h) && off < 1.0 {
                same += 1;
            } else {
                println!("car {} texture {}: {w}x{h} there, {}x{} here, {off:.2} apart", t.car, t.number, t.image.w, t.image.h);
            }
        }
        println!("{same} of {all} as the port exports them");
        assert!(all > 60 && same == all);
    }
}
