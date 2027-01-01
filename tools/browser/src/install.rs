//! Files into the game: what a file or folder dropped on the editor is ([`recognise`]), where it
//! goes ([`plan`]), putting it there with a way back ([`apply`], [`undo`]), and what the game
//! has of the player's own already ([`list`]).
//!
//! "The game" is a folder laid out as the port reads it: the player's save folder
//! ([`crate::data_dir::game_pref`]), or an `extras/` folder that ships with a build:
//!
//!   skins/<Car>/<Skin>.json, <Skin>/1.png, <Skin>/icon.png     Port_Skins.c
//!   texturepacks/<Pack>/HW_Cars/car_9/1.png                    Port_TexPack.c
//!   engines/<Car>/on 3000.wav                                  enginesnd.c
//!   levels/<name>.jsonc                                        Port_OwnLevels.c
//!   mods/<id>/mod.jsonc                                        Port_Mods.c
//!   rims/<Rim>.glb, <Rim>.png                                  Port_Rims.c
//!   toppers/<Topper>.glb, <Topper>.png                         Port_Toppers.c
//!   nitro/<Look>.jsonc, and its pictures                       Port_Nitro.c
//!   gadgets/<key>.jsonc, <key>.glb, its pictures               Port_Gadgets.c
//!   scenery/<Model>.glb                                        (the editor's: pieces_ui.rs)
//!   collectibles.jsonc                                         Port_Collect.c
//!   shop.jsonc                                                 Port_Shop.c

use crate::art::{self, CarArt, Image};
use crate::content::{Kind, ModProject};
use crate::content_music;
use crate::gadget::{self, GADGETS};
use serde_json::Value;
use std::path::{Path, PathBuf};

pub const SKINS: &str = "skins";
pub const PACKS: &str = "texturepacks";
pub const ENGINES: &str = "engines";
pub const LEVELS: &str = "levels";
pub const MODS: &str = "mods";
pub const RIMS: &str = "rims";
pub const TOPPERS: &str = "toppers";
pub const NITRO: &str = "nitro";
pub const SCENERY: &str = "scenery";
pub const COLLECTIBLES: &str = "collectibles.jsonc";
pub const SHOP: &str = "shop.jsonc";
/// The folder of the mod the editor keeps for songs dropped on it.
pub const MY_MUSIC: &str = "my-music";

/// The car of a file when nothing says which: it is asked for.
pub const NO_CAR: usize = usize::MAX;

const MAX_FILES: usize = 4000;
const MAX_SIDE: u32 = 4096;

/// Which part of an engine's sound a recording is.
#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub enum Rev {
    Idle,
    On,
    Off,
    Jet,
}

impl Rev {
    pub const ALL: [Rev; 4] = [Rev::Idle, Rev::On, Rev::Off, Rev::Jet];
    pub fn word(self) -> &'static str {
        match self {
            Rev::Idle => "idle",
            Rev::On => "on",
            Rev::Off => "off",
            Rev::Jet => "jet",
        }
    }
    pub fn label(self) -> &'static str {
        match self {
            Rev::Idle => "idling",
            Rev::On => "pedal down",
            Rev::Off => "pedal up",
            Rev::Jet => "turbine",
        }
    }
}

/// What a file is used as.
#[derive(Clone, PartialEq, Debug)]
pub enum Use {
    /// a picture drawn instead of the car's texture `texture`, in a skin
    Paint { car: usize, skin: String, texture: u32 },
    /// a colour skin's file
    Colours { car: usize, skin: String },
    /// the vehicle select's picture while the car wears a skin
    SkinPicture { car: usize, skin: String },
    /// the vehicle select's picture of the car as it comes, in a texture pack
    MenuPicture { car: usize, pack: String },
    /// one texture of the game, by its place in the export (HW_Cars/car_9/1.png)
    Texture { pack: String, place: String },
    /// a folder laid out as the export
    TexturePack { name: String },
    /// a challenge or an arena
    Level,
    Engine { car: usize, rev: Rev, rpm: u32 },
    /// recorded music for one of the game's songs (its key)
    Music { song: String },
    Collectibles,
    /// what the shop sells
    Shop,
    /// a wheel's model (.glb): a rim to pick after the car
    Rim { name: String },
    /// a model for the car's roof, to pick after the car
    Topper { name: String },
    /// a model for levels: in the level editor's scenery window
    Scenery { name: String },
    /// a model as a gadget of a kind (gadget.rs)
    Gadget { name: String, kind: String },
    /// a gadget's own file, with what it names
    GadgetFile,
    /// how the nitro looks (a .jsonc), with its pictures
    Nitro { name: String },
    /// an .xmod
    Mod,
    /// a model (.glb) as a car of its own, made from the game's car `base`
    Car { name: String, base: usize },
    /// opened in the editor, not put in the game
    OpenLevel,
    OpenMod,
    OpenDisc,
    OpenMovie,
    /// nothing to be done with it (the note says why)
    Nothing,
}

impl Use {
    /// The words of the list a dropped file's use is picked from.
    pub fn label(&self) -> &'static str {
        match self {
            Use::Paint { .. } => "Car skin",
            Use::Colours { .. } => "Color skin",
            Use::SkinPicture { .. } => "Menu picture for a skin",
            Use::MenuPicture { .. } => "Menu picture for a car",
            Use::Texture { .. } => "Texture in a texture pack",
            Use::TexturePack { .. } => "Texture pack",
            Use::Level => "Challenge or arena",
            Use::Engine { .. } => "Engine sound",
            Use::Music { .. } => "Music",
            Use::Collectibles => "Hidden pickups list",
            Use::Shop => "The shop's list",
            Use::Rim { .. } => "New rim",
            Use::Topper { .. } => "New topper",
            Use::Scenery { .. } => "Scenery for levels",
            Use::Gadget { .. } => "New gadget",
            Use::GadgetFile => "Gadget",
            Use::Nitro { .. } => "Nitro look",
            Use::Mod => "Mod",
            Use::Car { .. } => "New car",
            Use::OpenLevel => "Open in the level editor",
            Use::OpenMod => "Open as a mod project",
            Use::OpenDisc => "Extract this disc",
            Use::OpenMovie => "Play this movie",
            Use::Nothing => "Leave out",
        }
    }

    /// Opened here instead of put in the game?
    pub fn opens(&self) -> bool {
        matches!(self, Use::OpenLevel | Use::OpenMod | Use::OpenDisc | Use::OpenMovie)
    }
}

/// One file (or folder) dropped.
#[derive(Clone)]
pub struct Dropped {
    pub path: PathBuf,
    pub usage: Use,
    /// the other things it could be
    pub choices: Vec<Use>,
    /// why, or what is wrong with it
    pub note: String,
    /// recognised without a doubt (nothing to ask)
    pub sure: bool,
    /// its name or its folder says which car
    pub told: bool,
    /// a small copy to show
    pub thumb: Option<Image>,
}

/// What the editor knows as files are dropped.
#[derive(Default)]
pub struct Context<'a> {
    pub art: Option<&'a CarArt>,
    /// the car on show
    pub car: Option<usize>,
    /// the texture pack in use
    pub pack: String,
}

fn ext(p: &Path) -> String {
    p.extension().map(|e| e.to_string_lossy().to_ascii_lowercase()).unwrap_or_default()
}

fn stem(p: &Path) -> String {
    p.file_stem().map(|s| s.to_string_lossy().into_owned()).unwrap_or_default()
}

fn name(p: &Path) -> String {
    p.file_name().map(|s| s.to_string_lossy().into_owned()).unwrap_or_default()
}

/// A name that is a file's on every system (Windows' rules), or `otherwise`.
pub fn safe_name(s: &str, otherwise: &str) -> String {
    let s: String = s.chars().map(|c| if c < ' ' || "<>:\"/\\|?*".contains(c) { ' ' } else { c }).collect();
    let s = s.split_whitespace().collect::<Vec<_>>().join(" ");
    let s: String = s.trim_matches(['.', ' ']).chars().take(60).collect();
    let s = s.trim_end_matches(['.', ' ']).to_string();
    let first = s.split('.').next().unwrap_or("").to_ascii_uppercase();
    let reserved = matches!(first.as_str(), "CON" | "PRN" | "AUX" | "NUL")
        || (first.len() == 4 && (first.starts_with("COM") || first.starts_with("LPT")) && first.ends_with(|c: char| c.is_ascii_digit()));
    if s.is_empty() || reserved { otherwise.to_string() } else { s }
}

const PICTURES: [&str; 5] = ["png", "jpg", "jpeg", "bmp", "tga"];
const SOUNDS: [&str; 4] = ["wav", "ogg", "mp3", "flac"];
const DISCS: [&str; 6] = ["iso", "gcm", "gcz", "cue", "bin", "cab"];
const MOVIES: [&str; 6] = ["thp", "pss", "bik", "mp4", "avi", "mkv"];

/// "on 3000.wav": which recording of an engine, and the speed it is of.
pub fn engine_file(stem: &str) -> Option<(Rev, u32)> {
    let s = stem.to_ascii_lowercase().replace(['_', '-'], " ");
    let mut w = s.split_whitespace();
    let rev = match w.next()? {
        "idle" => Rev::Idle,
        "on" => Rev::On,
        "off" => Rev::Off,
        "jet" => Rev::Jet,
        _ => return None,
    };
    let n = w.next()?;
    let rpm: u32 = n.trim_end_matches("rpm").parse().ok()?;
    ((100..=60000).contains(&rpm) && w.next().is_none_or(|x| x == "rpm")).then_some((rev, rpm))
}

/// The place in the export a path ends in: ".../HW_Cars/car_9/1.png", ".../worlds_/x/world1/world_0/12.png".
pub fn export_place(p: &Path) -> Option<String> {
    let parts: Vec<String> = p.iter().map(|x| x.to_string_lossy().into_owned()).collect();
    let n = parts.len();
    if n < 3 || ext(p) != "png" {
        return None;
    }
    let (file, pack, archive) = (&parts[n - 1], &parts[n - 2], &parts[n - 3]);
    let numbered = |s: &str| s.rsplit_once('_').is_some_and(|(t, k)| !t.is_empty() && !k.is_empty() && k.bytes().all(|b| b.is_ascii_digit()));
    const TYPES: [&str; 11] = ["car", "interface", "item", "link", "world", "collision", "world_texture", "geometry", "share", "audio", "music"];
    let typ = pack.rsplit_once('_').map(|(t, _)| t.to_ascii_lowercase()).unwrap_or_default();
    let known = archive.to_ascii_lowercase();
    let is_archive = known.starts_with("hw_") || known.starts_with("world") || known.starts_with("race") || known.starts_with("ch") || known.starts_with("bat") || known.starts_with('w');
    (numbered(pack) && TYPES.contains(&typ.as_str()) && is_archive && stem(p).parse::<u32>().is_ok()).then(|| format!("{archive}/{pack}/{file}"))
}

/// Reads a picture of any kind the editor takes: RGBA, top row first.
pub fn read_picture(p: &Path) -> Result<Image, String> {
    let why = |e: String| format!("{}: {e}", name(p));
    let img = match ext(p).as_str() {
        "png" => {
            let (w, h, rgba) = crate::media::read_png(p).map_err(why)?;
            Image { w: w as usize, h: h as usize, rgba }
        }
        "jpg" | "jpeg" => {
            read_jpeg(&std::fs::read(p).map_err(|e| why(e.to_string()))?).map_err(why)?
        }
        "bmp" => read_bmp(&std::fs::read(p).map_err(|e| why(e.to_string()))?).ok_or_else(|| why("a kind of .bmp the editor can't read: save it as a .png".into()))?,
        "tga" => read_tga(&std::fs::read(p).map_err(|e| why(e.to_string()))?).ok_or_else(|| why("a kind of .tga the editor can't read: save it as a .png".into()))?,
        _ => return Err(why("not a picture the editor reads: save it as a .png".into())),
    };
    if img.w == 0 || img.h == 0 || img.rgba.len() < img.w * img.h * 4 {
        return Err(why("the picture is empty or cut short".into()));
    }
    if img.w as u32 > MAX_SIDE || img.h as u32 > MAX_SIDE {
        return Err(why(format!("{} x {}: the game takes pictures up to {MAX_SIDE} x {MAX_SIDE}", img.w, img.h)));
    }
    Ok(img)
}

fn read_jpeg(data: &[u8]) -> Result<Image, String> {
    let mut d = zune_jpeg::JpegDecoder::new(zune_jpeg::zune_core::bytestream::ZCursor::new(data));
    d.set_options(zune_jpeg::zune_core::options::DecoderOptions::default().jpeg_set_out_colorspace(zune_jpeg::zune_core::colorspace::ColorSpace::RGBA));
    let rgba = d.decode().map_err(|e| e.to_string())?;
    let i = d.info().ok_or("not a picture")?;
    Ok(Image { w: i.width as usize, h: i.height as usize, rgba })
}

/// The .png or .jpg these bytes are (a model's pictures are inside it).
pub(crate) fn picture_of(b: &[u8]) -> Option<Image> {
    let img = if b.starts_with(b"\x89PNG") {
        let (w, h, rgba) = crate::media::png_from(std::io::Cursor::new(b)).ok()?;
        Image { w: w as usize, h: h as usize, rgba }
    } else {
        read_jpeg(b).ok()?
    };
    (img.w > 0 && img.h > 0 && img.rgba.len() >= img.w * img.h * 4).then_some(img)
}

fn read_bmp(b: &[u8]) -> Option<Image> {
    let u32_at = |o: usize| Some(u32::from_le_bytes(b.get(o..o + 4)?.try_into().ok()?));
    if b.get(..2)? != b"BM" {
        return None;
    }
    let (at, w, h) = (u32_at(10)? as usize, u32_at(18)? as i32, u32_at(22)? as i32);
    let bits = u16::from_le_bytes(b.get(28..30)?.try_into().ok()?) as usize;
    let packed = u32_at(30)?;
    if !(bits == 24 && packed == 0 || bits == 32 && (packed == 0 || packed == 3)) || !(1..=8192).contains(&w) || h == 0 || h.unsigned_abs() > 8192 {
        return None;
    }
    let (w, rows) = (w as usize, h.unsigned_abs() as usize);
    let stride = (w * bits / 8).div_ceil(4) * 4;
    let mut rgba = Vec::with_capacity(w * rows * 4);
    for y in 0..rows {
        let r = if h > 0 { rows - 1 - y } else { y };
        let line = b.get(at + r * stride..at + r * stride + w * bits / 8)?;
        for p in line.chunks_exact(bits / 8) {
            rgba.extend([p[2], p[1], p[0], 255]);
        }
    }
    Some(Image { w, h: rows, rgba })
}

fn read_tga(b: &[u8]) -> Option<Image> {
    let head = b.get(..18)?;
    let (kind, w, h) = (head[2], u16::from_le_bytes([head[12], head[13]]) as usize, u16::from_le_bytes([head[14], head[15]]) as usize);
    let bytes = head[16] as usize / 8;
    if !(kind == 2 || kind == 10) || !(bytes == 3 || bytes == 4) || w == 0 || h == 0 || w > 8192 || h > 8192 || head[1] != 0 {
        return None;
    }
    let mut at = 18 + head[0] as usize;
    let mut px: Vec<[u8; 4]> = Vec::with_capacity(w * h);
    let one = |p: &[u8]| [p[2], p[1], p[0], if bytes == 4 { p[3] } else { 255 }];
    while px.len() < w * h {
        if kind == 2 {
            px.push(one(b.get(at..at + bytes)?));
            at += bytes;
            continue;
        }
        let (n, run) = ((b.get(at)? & 127) as usize + 1, b[at] & 128 != 0);
        at += 1;
        for k in 0..n {
            px.push(one(b.get(at..at + bytes)?));
            if !run || k + 1 == n {
                at += bytes;
            }
        }
    }
    px.truncate(w * h);
    let up = head[17] & 0x20 != 0;
    let rgba = (0..h).flat_map(|y| { let r = if up { y } else { h - 1 - y }; px[r * w..(r + 1) * w].iter().flatten().copied().collect::<Vec<u8>>() }).collect();
    Some(Image { w, h, rgba })
}

/// A copy at most `side` a side.
pub fn thumbnail(img: &Image, side: usize) -> Image {
    let k = (side as f32 / img.w.max(img.h) as f32).min(1.0);
    let (w, h) = (((img.w as f32 * k) as usize).max(1), ((img.h as f32 * k) as usize).max(1));
    let mut rgba = Vec::with_capacity(w * h * 4);
    for y in 0..h {
        for x in 0..w {
            // the mean of what the point covers, at most 4 x 4 of it
            let (x0, x1) = (x * img.w / w, ((x + 1) * img.w / w).max(x * img.w / w + 1));
            let (y0, y1) = (y * img.h / h, ((y + 1) * img.h / h).max(y * img.h / h + 1));
            let (mut s, mut n) = ([0u32; 4], 0);
            for yy in (y0..y1).step_by(((y1 - y0) / 4).max(1)) {
                for xx in (x0..x1).step_by(((x1 - x0) / 4).max(1)) {
                    let p = &img.rgba[(yy * img.w + xx) * 4..][..4];
                    for c in 0..4 {
                        s[c] += p[c] as u32;
                    }
                    n += 1;
                }
            }
            rgba.extend(s.map(|v| (v / n) as u8));
        }
    }
    Image { w, h, rgba }
}

/// What the files and folders dropped are. Reads them: called off the UI thread.
pub fn recognise(paths: &[PathBuf], cx: &Context) -> Vec<Dropped> {
    let mut out = vec![];
    for p in paths {
        if p.is_dir() {
            folder(p, cx, &mut out, 0);
        } else {
            out.push(file(p, cx, None));
        }
        if out.len() >= MAX_FILES {
            break;
        }
    }
    // pictures dropped together go in one skin: the first name found for them
    let mut named: Vec<(usize, String)> = out
        .iter()
        .filter_map(|d| match &d.usage {
            Use::Paint { car, skin, .. } if d.sure => Some((*car, skin.clone())),
            _ => None,
        })
        .collect();
    named.dedup();
    if let [(car, skin)] = &named[..] {
        for d in out.iter_mut().filter(|d| !d.told) {
            for u in std::iter::once(&mut d.usage).chain(&mut d.choices) {
                if let Use::Paint { car: c, skin: s, .. } | Use::SkinPicture { car: c, skin: s } = u
                    && !d.sure
                {
                    (*c, *s) = (*car, skin.clone());
                }
            }
        }
    }
    out
}

fn entries(dir: &Path) -> Vec<PathBuf> {
    let mut v: Vec<PathBuf> = std::fs::read_dir(dir)
        .into_iter()
        .flatten()
        .flatten()
        .map(|e| e.path())
        .filter(|p| !name(p).starts_with('.') && !name(p).eq_ignore_ascii_case("desktop.ini") && !name(p).eq_ignore_ascii_case("thumbs.db"))
        .collect();
    v.sort_by_key(|p| name(p).to_lowercase());
    v
}

/// Every file under `dir` whose place is the export's, at most MAX_FILES.
fn export_files(dir: &Path) -> Vec<(PathBuf, String)> {
    let mut out = vec![];
    let mut todo = vec![(dir.to_path_buf(), 0)];
    while let Some((d, depth)) = todo.pop() {
        for p in entries(&d) {
            if p.is_dir() {
                if depth < 5 {
                    todo.push((p, depth + 1));
                }
            } else if ext(&p) == "png"
                && let Some(at) = export_place(&p)
            {
                out.push((p, at));
                if out.len() >= MAX_FILES {
                    return out;
                }
            }
        }
    }
    out
}

fn folder(dir: &Path, cx: &Context, out: &mut Vec<Dropped>, depth: usize) {
    let one = |usage: Use, note: String| Dropped { path: dir.to_path_buf(), usage, choices: vec![], note, sure: true, told: false, thumb: None };
    if dir.join("level.jsonc").is_file() {
        return out.push(one(Use::OpenLevel, "a level project".into()));
    }
    if dir.join("mod.jsonc").is_file() {
        let mut d = one(Use::Mod, "a mod's folder".into());
        d.choices = vec![Use::Mod, Use::OpenMod];
        d.sure = false; // (its maker's, to go on with, or someone's, to play)
        return out.push(d);
    }
    let inside = entries(dir);
    let car = art::car_by_name(&name(dir));
    if car.is_none() || name(dir).to_ascii_lowercase().starts_with("car_") {
        let files = export_files(dir);
        if !files.is_empty() {
            let title = if name(dir).starts_with('_') || export_place(&dir.join("x_0/0.png")).is_some() || art::car_by_name(&name(dir)).is_some() { cx.pack.clone() } else { name(dir) };
            let mut d = one(Use::TexturePack { name: safe_name(&title, "My Pack") }, format!("{} texture{}", files.len(), if files.len() == 1 { "" } else { "s" }));
            d.thumb = read_picture(&files[0].0).ok().map(|i| thumbnail(&i, 96));
            return out.push(d);
        }
    }
    let pictures: Vec<&PathBuf> = inside.iter().filter(|p| p.is_file() && PICTURES.contains(&ext(p).as_str())).collect();
    let is_skin = car.is_none() && !pictures.is_empty() && pictures.len() <= 24;
    if is_skin {
        // a folder of pictures: one skin of that name, on the car its own folder is, or it is named for
        let parent = dir.parent().and_then(|p| art::car_by_name(&name(p)));
        let (named, rest) = art::car_in_text(&name(dir)).map_or((None, String::new()), |(c, r)| (Some(c), r));
        let title = if rest.is_empty() { name(dir) } else { rest };
        let hint = Hint { car: parent.or(named), skin: Some(safe_name(&title, "New Skin")) };
        for p in pictures {
            out.push(file(p, cx, Some(&hint)));
        }
        for p in inside.iter().filter(|p| ext(p) == "json") {
            out.push(file(p, cx, Some(&hint)));
        }
        return;
    }
    let hint = Hint { car, skin: None };
    for p in &inside {
        if out.len() >= MAX_FILES {
            return;
        }
        if p.is_dir() {
            if depth < 4 {
                folder(p, cx, out, depth + 1);
            }
        } else {
            let e = ext(p);
            let wanted = PICTURES.contains(&e.as_str()) || SOUNDS.contains(&e.as_str()) || matches!(e.as_str(), "json" | "jsonc" | "xmod");
            if wanted {
                out.push(file(p, cx, Some(&hint)));
            }
        }
    }
    if inside.is_empty() {
        out.push(Dropped { path: dir.to_path_buf(), usage: Use::Nothing, choices: vec![], note: "an empty folder".into(), sure: true, told: false, thumb: None });
    }
}

/// What the folder a file came in says of it.
struct Hint {
    car: Option<usize>,
    skin: Option<String>,
}

fn file(p: &Path, cx: &Context, hint: Option<&Hint>) -> Dropped {
    let mut d = Dropped { path: p.to_path_buf(), usage: Use::Nothing, choices: vec![], note: String::new(), sure: true, told: false, thumb: None };
    let e = ext(p);
    let e = e.as_str();
    if PICTURES.contains(&e) {
        picture(&mut d, cx, hint);
    } else if SOUNDS.contains(&e) {
        sound(&mut d, cx, hint);
    } else if e == "json" || e == "jsonc" {
        text(&mut d, cx, hint);
    } else if e == "xmod" {
        match xmod(p) {
            Some(m) => {
                d.usage = Use::Mod;
                d.choices = vec![Use::Mod];
                d.note = m["name"].as_str().unwrap_or("a mod").to_string();
            }
            None => d.note = "damaged, or not made by the editor's Save as mod".into(),
        }
    } else if e == "glb" {
        match car_model(p) {
            Ok(m) => {
                let data = std::fs::read(p).unwrap_or_default();
                let car = Use::Car { name: safe_name(&art::tidy(&stem(p)), "New Car"), base: NO_CAR };
                let rim = Use::Rim { name: safe_name(&art::tidy(&stem(p)), "New Rim").chars().take(47).collect() };
                let wheel = is_wheel(&data);
                let called = safe_name(&art::tidy(&stem(p)), "New Model");
                let topper = Use::Topper { name: called.chars().take(47).collect() };
                let scenery = Use::Scenery { name: called.clone() };
                let gadget = Use::Gadget { name: called.chars().take(39).collect(), kind: "blaster".into() };
                // (by its size, in Blender's metres: a car is about 2 wide and 4 long)
                let most = crate::carpic::bounds(&data).map_or(0.0, |(lo, hi)| (0..3).map(|i| hi[i] - lo[i]).fold(0.0, f32::max));
                let parts = gadget::objects(&data).iter().any(|n| n.to_lowercase().contains("wheel"));
                let aims = gadget::objects(&data).iter().any(|n| n.to_lowercase().starts_with("muzzle"));
                d.choices = if aims {
                    vec![gadget, topper, scenery, car, rim]
                } else if wheel {
                    vec![rim, car, topper, scenery, gadget]
                } else if parts || (3.0..6.5).contains(&most) {
                    vec![car, scenery, topper, gadget, rim]
                } else if most > 0.0 && most < 1.6 {
                    vec![topper, gadget, scenery, rim, car]
                } else {
                    vec![scenery, car, topper, gadget, rim]
                };
                d.usage = d.choices[0].clone();
                d.sure = wheel && !aims; // (which car it drives like is asked)
                let short = how_many(&m);
                d.note = if aims { format!("{short}, with a muzzle") } else if wheel { format!("{short}, a wheel alone") } else if parts { m } else { short };
                d.thumb = if wheel { crate::carpic::draw_wheel(&data, 192, 128) } else { crate::carpic::draw(&data, 192, 128) }.map(|i| thumbnail(&i, 96));
            }
            Err(e) => d.note = e,
        }
    } else if DISCS.contains(&e) {
        d.usage = Use::OpenDisc;
        d.note = "a disc image: its files are taken out into a folder first".into();
    } else if MOVIES.contains(&e) {
        d.usage = Use::OpenMovie;
        d.note = "played here; the game's movies can't be replaced yet".into();
    } else {
        d.note = match e {
            "psd" | "xcf" | "kra" | "webp" | "dds" | "gif" => "save it as a .png in your paint program, then drop that",
            "gltf" | "fbx" | "obj" | "blend" => "export it as a .glb, then drop that (Blender: File, Export, glTF 2.0)",
            "zip" | "rar" | "7z" => "unpack it first, then drop the folder",
            "exe" | "dll" => "a program, not something for the game",
            _ => "not a kind of file the game or the editor uses",
        }
        .into();
    }
    if d.choices.is_empty() {
        d.choices = vec![d.usage.clone()];
    }
    if !d.choices.contains(&Use::Nothing) {
        d.choices.push(Use::Nothing);
    }
    d
}

fn picture(d: &mut Dropped, cx: &Context, hint: Option<&Hint>) {
    let img = match read_picture(&d.path) {
        Ok(i) => i,
        Err(e) => {
            d.note = e;
            return;
        }
    };
    d.thumb = Some(thumbnail(&img, 96));
    let st = stem(&d.path);
    let size = format!("{} x {}", img.w, img.h);
    let place = export_place(&d.path);
    let named = art::car_in_text(&st);
    let parent = d.path.parent().and_then(|q| art::car_by_name(&name(q)));
    let grand = d.path.parent().and_then(Path::parent).and_then(|q| art::car_by_name(&name(q)));
    let known = hint.and_then(|h| h.car).or(grand).or(parent).or(named.as_ref().map(|n| n.0));
    d.told = known.is_some();
    let number = st.trim().parse::<u32>().ok().filter(|n| *n < 32);
    let icon = ["icon", "menu", "select", "thumbnail", "thumb"].iter().any(|w| art::plain(&st).contains(w));
    // the car whose paint it is a copy of
    let found = cx.art.and_then(|a| a.closest(&img, known).filter(|c| c.2 > art::SURE).or_else(|| if known.is_none() { a.closest(&img, cx.car).filter(|c| c.2 > art::SURE) } else { None }));
    let car = known.or(found.map(|f| f.0)).or(cx.car).unwrap_or(NO_CAR);
    let texture = number
        .filter(|n| known.is_some() && art::own_car(car).map_or_else(|| cx.art.is_none_or(|a| a.of(car).any(|t| t.number == *n)), |c| *n < c.pictures))
        .or(found.filter(|f| f.0 == car).map(|f| f.1))
        .or_else(|| art::own_car(car).map(|c| c.body))
        .or_else(|| cx.art.and_then(|a| a.body(car)).map(|t| t.number))
        .unwrap_or(1);
    let skin = hint
        .and_then(|h| h.skin.clone())
        .or_else(|| (grand.is_some() || number.is_some()).then(|| d.path.parent().map(name)).flatten().filter(|n| art::car_by_name(n).is_none()))
        .or_else(|| named.as_ref().map(|n| n.1.clone()).filter(|s| !s.is_empty()))
        .unwrap_or_else(|| if number.is_some() || named.is_some() || icon { "New Skin".into() } else { art::tidy(&st) });
    let skin = safe_name(&skin, "New Skin");
    let pack = if cx.pack.is_empty() { "My Pack".to_string() } else { cx.pack.clone() };
    let paint = Use::Paint { car, skin: skin.clone(), texture };
    let skin_pic = Use::SkinPicture { car, skin };
    let menu_pic = Use::MenuPicture { car, pack: pack.clone() };
    let tex = Use::Texture { pack, place: place.clone().unwrap_or_else(|| if car < 33 { format!("HW_Cars/car_{car}/{texture}.png") } else { String::new() }) };
    d.choices = vec![paint.clone(), skin_pic.clone(), menu_pic, tex.clone()];
    let in_skin = hint.is_some_and(|h| h.skin.is_some()) || grand.is_some();
    // the vehicle select shows them 3 wide by 2 high
    let menu_shape = (img.w * 2).abs_diff(img.h * 3) * 20 < img.w * 2;
    if let Some(at) = place.filter(|_| !in_skin) {
        d.usage = tex;
        d.note = format!("{size}, the game's {at}");
    } else if icon || (menu_shape && found.is_none()) {
        d.usage = skin_pic;
        d.sure = known.is_some() && (icon || in_skin);
        d.note = format!("{size}, the shape of a menu picture");
    } else if let Some(f) = found {
        d.usage = paint;
        d.sure = true;
        d.note = format!("{size}, looks like the {}'s own paint", art::car_name(f.0));
    } else {
        d.usage = paint;
        d.sure = known.is_some() && number.is_some();
        d.note = if known.is_some() { size } else { format!("{size}: check the car, it could not be told from the picture") };
    }
}

fn sound(d: &mut Dropped, cx: &Context, hint: Option<&Hint>) {
    let st = stem(&d.path);
    let parent = d.path.parent().and_then(|q| art::car_by_name(&name(q)));
    let known = hint.and_then(|h| h.car).or(parent).or(art::car_in_text(&st).map(|n| n.0));
    let car = known.or(cx.car).unwrap_or(NO_CAR);
    let music = Use::Music { song: String::new() };
    let e = ext(&d.path);
    if let Some((rev, rpm)) = engine_file(&st) {
        d.usage = Use::Engine { car, rev, rpm };
        d.sure = known.is_some();
        d.choices = vec![d.usage.clone(), music];
        if !matches!(e.as_str(), "wav" | "ogg") {
            d.usage = Use::Nothing;
            d.note = "engine sounds are .wav or .ogg: save it as one of those".into();
        }
        return;
    }
    d.usage = music.clone();
    d.sure = false;
    d.note = "a recording".into();
    d.choices = vec![music];
    if matches!(e.as_str(), "wav" | "ogg") {
        d.choices.push(Use::Engine { car, rev: Rev::On, rpm: 3000 });
    }
}

fn text(d: &mut Dropped, cx: &Context, hint: Option<&Hint>) {
    let v = match std::fs::read_to_string(&d.path).map_err(|e| e.to_string()).and_then(|t| xdlrs::jsonc::loads(&t).map_err(|e| e.to_string())) {
        Ok(v) => v,
        Err(e) => {
            d.note = format!("can't be read: {e}");
            return;
        }
    };
    let st = stem(&d.path);
    let kind = v["kind"].as_str().unwrap_or("");
    if kind == "challenge" || kind == "arena" {
        d.usage = Use::Level;
        d.note = format!("{} in {}: {}", if kind == "arena" { "an arena" } else { "a challenge" }, v["world"].as_str().unwrap_or("?"), v["name"].as_str().unwrap_or(&st));
    } else if v["wares"].is_object() {
        d.usage = Use::Shop;
        d.note = plural(v["wares"].as_object().map_or(0, |m| m.len()), "thing") + " for sale";
    } else if v["pickups"].is_object() || v["skins"].is_object() {
        d.usage = Use::Collectibles;
        d.note = format!("{} hidden pickups, {} locked skins", v["pickups"].as_object().map_or(0, |m| m.len()), v["skins"].as_object().map_or(0, |m| m.len()));
    } else if v["model"].is_string() && (v["fire"].is_object() || !v["shots"].is_null()) {
        d.usage = Use::GadgetFile;
        d.sure = true;
        d.note = format!("the gadget {}", v["name"].as_str().unwrap_or(&st));
        if let Some(f) = named_files(&v).into_iter().find(|f| !beside(&d.path, f)) {
            d.usage = Use::Nothing;
            d.sure = false;
            d.note = format!("a gadget's file, but {f} isn't beside it");
        }
    } else if v["flame"].is_object() || v["trail"].is_object() {
        d.usage = Use::Nitro { name: safe_name(&st, "New Look").chars().take(47).collect() };
        d.sure = true;
        d.note = "how a car's nitro looks".into();
        if let Some(f) = ["flame", "trail"].iter().filter_map(|k| v[*k]["picture"].as_str()).find(|f| !beside(&d.path, f)) {
            d.note = format!("a nitro look, but its picture {f} isn't beside it");
        }
    } else if v["colors"].is_array() || !v["recipe"].is_null() || v["icon"].is_array() {
        let parent = d.path.parent().and_then(|q| art::car_by_name(&name(q)));
        let named = art::car_in_text(&st);
        let known = hint.and_then(|h| h.car).or(parent).or(named.as_ref().map(|n| n.0));
        let in_folder = hint.is_some_and(|h| h.skin.is_some());
        let skin = hint.and_then(|h| h.skin.clone()).or(named.map(|n| n.1).filter(|s| !s.is_empty())).unwrap_or_else(|| art::tidy(&st));
        d.usage = Use::Colours { car: known.or(cx.car).unwrap_or(NO_CAR), skin: safe_name(&skin, "New Skin") };
        d.sure = known.is_some() || in_folder;
        d.note = "new colors for a car's own paint".into();
    } else {
        d.note = "not a level, a color skin, a gadget, a nitro look or a list the game reads".into();
    }
}

/// The files a gadget's own file names, which are to lie beside it (not those the game has: a folder's).
fn named_files(v: &Value) -> Vec<String> {
    let mut l: Vec<String> = ["model", "icon", "picture"].iter().filter_map(|k| v[*k].as_str()).map(str::to_string).collect();
    l.extend(v["sounds"].as_array().into_iter().flatten().chain([&v["hit_sound"]]).filter_map(|x| x["file"].as_str()).filter(|f| !f.starts_with("fx/") && !gadget::SOUNDS.iter().any(|s| s.0 == *f)).map(str::to_string));
    l.sort();
    l.dedup();
    l.retain(|f| !f.is_empty() && !f.contains("..") && !f.contains([':', '\\']) && !f.starts_with('/'));
    l
}

fn beside(file: &Path, name: &str) -> bool {
    file.parent().is_some_and(|d| d.join(name).is_file())
}

/// `file` and what it names, into a folder.
fn with_its_files(file: &Path, to: PathBuf, names: Vec<String>) -> Vec<Write> {
    let (from, into) = (file.parent().unwrap_or(Path::new(".")), to.parent().unwrap_or(Path::new(".")).to_path_buf());
    let mut v = vec![Write::Copy { from: file.to_path_buf(), to }];
    v.extend(names.into_iter().filter(|n| from.join(n).is_file()).map(|n| Write::Copy { from: from.join(&n), to: into.join(&n) }));
    v
}

// ---- putting it in the game ----------------------------------------------------------------

/// One change to the game's folder.
#[derive(Clone)]
pub enum Write {
    Copy { from: PathBuf, to: PathBuf },
    Png { from: PathBuf, to: PathBuf },
    /// a song of the editor's own mod
    Song { from: PathBuf, song: String },
    /// an .xmod, unpacked by the game itself
    Mod { from: PathBuf },
    /// a car with a model of its own: a mod in the folder `dir`, or its new model where that is one already
    Car { from: PathBuf, dir: PathBuf, name: String, base: usize },
    /// a rim, a topper, a piece of scenery; and a picture of it drawn beside it (unless one of the same name lies beside
    /// the model)
    Model { from: PathBuf, to: PathBuf, wheel: bool },
    /// a gadget of a kind: its file, its model, its pictures; `to`: the file
    Gadget { from: PathBuf, to: PathBuf, name: String, kind: String },
}

/// What putting `d` in `root` changes. Err: what is missing.
pub fn plan(d: &Dropped, root: &Path) -> Result<Vec<Write>, String> {
    let car_ok = |c: usize| if art::is_car(c) { Ok(art::car_name(c)) } else { Err("pick a car".to_string()) };
    let named = |s: &str| {
        let t = safe_name(s, "");
        if t.is_empty() { Err("give it a name".to_string()) } else { Ok(t) }
    };
    let from = d.path.clone();
    let png = |to: PathBuf| {
        if ext(&from) == "png" { Write::Copy { from: from.clone(), to } } else { Write::Png { from: from.clone(), to } }
    };
    Ok(match &d.usage {
        Use::Paint { car, skin, texture } => {
            let dir = root.join(SKINS).join(car_ok(*car)?).join(named(skin)?);
            vec![png(dir.join(format!("{texture}.png")))]
        }
        Use::Colours { car, skin } => {
            let (car, skin) = (car_ok(*car)?, named(skin)?);
            let dir = root.join(SKINS).join(car);
            // beside a skin's pictures it is that folder's skin.json
            let to = if dir.join(&skin).is_dir() || stem(&from).eq_ignore_ascii_case("skin") { dir.join(&skin).join("skin.json") } else { dir.join(format!("{skin}.json")) };
            vec![Write::Copy { from, to }]
        }
        Use::SkinPicture { car, skin } => {
            let (car, skin) = (car_ok(*car)?, named(skin)?);
            let dir = root.join(SKINS).join(car);
            let to = if dir.join(format!("{skin}.json")).is_file() && !dir.join(&skin).is_dir() { dir.join(format!("{skin}.png")) } else { dir.join(&skin).join("icon.png") };
            vec![png(to)]
        }
        Use::MenuPicture { car, pack } => {
            if art::own_car(*car).is_some() {
                return Err("a car of your own has its menu picture in its mod: images/menu.png".into());
            }
            let at = art::picture_file(*car).ok_or("pick a car")?;
            vec![png(root.join(PACKS).join(named(pack)?).join(at))]
        }
        Use::Texture { pack, place } => {
            let fine = export_place(Path::new(&format!("x/{place}"))).is_some_and(|p| p == *place);
            if !fine {
                return Err("the texture's place is a path from the export, such as HW_Cars/car_9/1.png".into());
            }
            vec![png(root.join(PACKS).join(named(pack)?).join(place))]
        }
        Use::TexturePack { name } => {
            let dir = root.join(PACKS).join(named(name)?);
            export_files(&from).into_iter().map(|(p, at)| Write::Copy { from: p, to: dir.join(at) }).collect()
        }
        Use::Level => vec![Write::Copy { to: root.join(LEVELS).join(format!("{}.jsonc", safe_name(&stem(&from), "level"))), from }],
        Use::Engine { car, rev, rpm } => {
            if !(100..=60000).contains(rpm) {
                return Err("the engine speed is 100 to 60000".into());
            }
            let e = ext(&from);
            vec![Write::Copy { to: root.join(ENGINES).join(car_ok(*car)?).join(format!("{} {rpm}.{e}", rev.word())), from }]
        }
        Use::Music { song } => {
            if song.is_empty() {
                return Err("pick the song it plays instead of".into());
            }
            vec![Write::Song { from, song: song.clone() }]
        }
        Use::Collectibles => vec![Write::Copy { from, to: root.join(COLLECTIBLES) }],
        Use::Shop => vec![Write::Copy { from, to: root.join(SHOP) }],
        Use::Rim { name } => {
            let title: String = named(name)?.chars().take(47).collect();
            vec![Write::Model { from, to: root.join(RIMS).join(format!("{title}.glb")), wheel: true }]
        }
        Use::Topper { name } => {
            let title: String = named(name)?.chars().take(47).collect();
            vec![Write::Model { from, to: root.join(TOPPERS).join(format!("{title}.glb")), wheel: false }]
        }
        Use::Scenery { name } => vec![Write::Model { from, to: root.join(SCENERY).join(format!("{}.glb", named(name)?)), wheel: false }],
        Use::Gadget { name, kind } => {
            let title: String = named(name)?.chars().take(39).collect();
            if gadget::kind(kind).is_none() {
                return Err("pick what it does".into());
            }
            vec![Write::Gadget { from, to: root.join(GADGETS).join(format!("{}.jsonc", gadget::key_of(&title))), name: title, kind: kind.clone() }]
        }
        Use::GadgetFile => {
            let files = doc(&from).map(|v| named_files(&v))?;
            let to = root.join(GADGETS).join(name(&from));
            with_its_files(&from, to, files)
        }
        Use::Nitro { name } => {
            let v = doc(&from)?;
            let files = ["flame", "trail"].iter().filter_map(|k| v[*k]["picture"].as_str()).filter(|f| !f.contains("..") && !f.contains([':', '/', '\\'])).map(str::to_string).collect();
            let title: String = named(name)?.chars().take(47).collect();
            let to = root.join(NITRO).join(format!("{title}.jsonc"));
            with_its_files(&from, to, files)
        }
        Use::Mod if from.is_dir() => {
            let dir = root.join(MODS).join(safe_name(&name(&from), "mod"));
            let mut v = vec![];
            let mut todo = vec![from.clone()];
            while let Some(x) = todo.pop() {
                for p in entries(&x) {
                    if p.is_dir() {
                        todo.push(p);
                    } else if let Ok(rel) = p.strip_prefix(&from) {
                        v.push(Write::Copy { to: dir.join(rel), from: p.clone() });
                    }
                    if v.len() > MAX_FILES {
                        return Err("too many files for a mod".into());
                    }
                }
            }
            v
        }
        Use::Mod => vec![Write::Mod { from }],
        Use::Car { name: title, base } => {
            let title = named(title)?;
            if *base >= crate::cars::RETAIL.len() {
                return Err("pick the car it drives like".into());
            }
            let dir = root.join(MODS).join(&title);
            if dir.join(crate::content::FILE).is_file() && doc(&dir.join(crate::content::FILE)).is_ok_and(|m| !m["cars"].as_object().is_some_and(|c| c.values().any(|c| c["model"].is_string()))) {
                return Err(format!("there is another mod named {title}: give the car another name"));
            }
            vec![Write::Car { from, dir, name: title, base: *base }]
        }
        Use::OpenLevel | Use::OpenMod | Use::OpenDisc | Use::OpenMovie | Use::Nothing => vec![],
    })
}

/// Which of these would be written to the same place as one before it.
pub fn doubles(plans: &[Vec<Write>]) -> Vec<bool> {
    let mut seen = std::collections::HashSet::new();
    plans
        .iter()
        .map(|p| {
            let keys: Vec<String> = p
                .iter()
                .map(|w| match w {
                    Write::Copy { to, .. } | Write::Png { to, .. } | Write::Model { to, .. } | Write::Gadget { to, .. } => to.to_string_lossy().to_lowercase(),
                    Write::Song { song, .. } => format!("song {song}"),
                    Write::Mod { from } => from.to_string_lossy().into_owned(),
                    Write::Car { dir, .. } => dir.to_string_lossy().to_lowercase(),
                })
                .collect();
            let twice = keys.iter().any(|k| seen.contains(k));
            seen.extend(keys);
            twice
        })
        .collect()
}

/// The way back from one drop: what was made, and what was there before.
#[derive(Default, Clone)]
pub struct Undo {
    pub what: String,
    made: Vec<PathBuf>,
    /// (the copy kept, where it was)
    kept: Vec<(PathBuf, PathBuf)>,
}

impl Undo {
    pub fn is_empty(&self) -> bool {
        self.made.is_empty() && self.kept.is_empty()
    }
}

/// The menu picture the editor draws of a car's model, in its mod.
const CAR_PICTURE: &str = "images/menu.png";

fn io(p: &Path, e: std::io::Error) -> String {
    format!("{}: {e}", p.display())
}

/// Whole, or not at all: to a file beside it, then renamed over it.
fn write_whole(to: &Path, data: &[u8]) -> Result<(), String> {
    if let Some(d) = to.parent() {
        std::fs::create_dir_all(d).map_err(|e| io(d, e))?;
    }
    let tmp = to.with_file_name(format!("{}.part", name(to)));
    std::fs::write(&tmp, data).map_err(|e| io(&tmp, e))?;
    std::fs::rename(&tmp, to).map_err(|e| {
        let _ = std::fs::remove_file(&tmp);
        io(to, e)
    })
}

/// Before `to` changes: a copy of it into `trash`, or a note that it is new.
fn keep(to: &Path, trash: &Path, u: &mut Undo) -> Result<(), String> {
    if u.made.iter().any(|m| m == to) || u.kept.iter().any(|k| k.1 == to) {
        return Ok(());
    }
    if to.is_file() {
        std::fs::create_dir_all(trash).map_err(|e| io(trash, e))?;
        let copy = trash.join(format!("{}-{}", u.kept.len(), name(to)));
        std::fs::copy(to, &copy).map_err(|e| io(to, e))?;
        u.kept.push((copy, to.to_path_buf()));
    } else {
        u.made.push(to.to_path_buf());
    }
    Ok(())
}

/// Does the writes. `trash`: a folder of this change's own for what is replaced. `game`: the
/// program, for .xmod files. On an error what was done is undone.
pub fn apply(writes: &[Write], root: &Path, trash: &Path, game: &Path, what: &str) -> Result<Undo, String> {
    let mut u = Undo { what: what.to_string(), ..Default::default() };
    for w in writes {
        if let Err(e) = one(w, root, trash, game, &mut u) {
            let _ = undo(&u);
            return Err(e);
        }
    }
    Ok(u)
}

fn one(w: &Write, root: &Path, trash: &Path, game: &Path, u: &mut Undo) -> Result<(), String> {
    match w {
        Write::Copy { from, to } => {
            if same_file(from, to) {
                return Ok(()); // (dropped from where it already is)
            }
            let data = std::fs::read(from).map_err(|e| io(from, e))?;
            keep(to, trash, u)?;
            write_whole(to, &data)
        }
        Write::Png { from, to } => {
            let img = read_picture(from)?;
            keep(to, trash, u)?;
            if let Some(d) = to.parent() {
                std::fs::create_dir_all(d).map_err(|e| io(d, e))?;
            }
            crate::media::write_png(to, img.w as u32, img.h as u32, &img.rgba)
        }
        Write::Song { from, song } => {
            let dir = root.join(MODS).join(MY_MUSIC);
            let doc = dir.join(crate::content::FILE);
            keep(&doc, trash, u)?;
            let mut m = if doc.is_file() { ModProject::open(&dir)? } else { ModProject::create(&dir, "My Music", "")? };
            let had = m.music_unused();
            let f = content_music::import_music(&dir, from)?;
            if !had.contains(&f) && !m.music().iter().any(|(_, t)| t.iter().any(|t| t.file == f)) {
                u.made.push(dir.join(&f));
            }
            m.set_music(song, &[content_music::Track::new(&f)]);
            m.save()
        }
        Write::Car { from, dir, name: title, base } => {
            let file = format!("{title}.glb");
            let to = dir.join(&file);
            let list = dir.join(crate::content::FILE);
            let data = std::fs::read(from).map_err(|e| io(from, e))?;
            keep(&list, trash, u)?;
            let mut m = if list.is_file() { ModProject::open(dir)? } else { ModProject::create(dir, title, "")? };
            let had = m.entries(Kind::Car).into_iter().find(|(_, c)| c["model"].is_string());
            let (uid, to) = match had {
                Some((uid, c)) => (uid, dir.join(safe_name(c["model"].as_str().unwrap_or(&file), &file))), // (its new model)
                None => (m.add(Kind::Car, *base as u32, title), to),
            };
            if let Some(c) = m.entry_mut(Kind::Car, &uid) {
                c.insert("extends".into(), Value::String(Kind::Car.base(*base as u32)));
                c.insert("model".into(), Value::String(name(&to)));
                // its menu picture, unless it has one of its own
                if c.get("thumbnail").is_none_or(|t| t == CAR_PICTURE)
                    && let Some(i) = crate::carpic::draw(&data, 384, 256)
                {
                    c.insert("thumbnail".into(), Value::String(CAR_PICTURE.into()));
                    let png = dir.join(CAR_PICTURE);
                    keep(&png, trash, u)?;
                    std::fs::create_dir_all(dir.join("images")).map_err(|e| io(dir, e))?;
                    crate::media::write_png(&png, i.w as u32, i.h as u32, &i.rgba)?;
                }
            }
            keep(&to, trash, u)?;
            write_whole(&to, &data)?;
            m.save()
        }
        Write::Model { from, to, wheel } => {
            if same_file(from, to) {
                return Ok(());
            }
            let data = std::fs::read(from).map_err(|e| io(from, e))?;
            let (beside, png) = (from.with_extension("png"), to.with_extension("png"));
            let picture = if beside.is_file() { read_picture(&beside).ok() } else if *wheel { crate::carpic::draw_wheel(&data, 384, 256) } else { crate::carpic::draw(&data, 384, 256) };
            keep(to, trash, u)?;
            write_whole(to, &data)?;
            if let Some(i) = picture {
                keep(&png, trash, u)?;
                crate::media::write_png(&png, i.w as u32, i.h as u32, &i.rgba)?;
            }
            Ok(())
        }
        Write::Gadget { from, to, name: title, kind } => {
            let data = std::fs::read(from).map_err(|e| io(from, e))?;
            let key = stem(to);
            let v = gadget::new_doc(title, &key, kind, &data).ok_or_else(|| format!("{}: a model without a shape", name(from)))?;
            for f in [to.clone(), to.with_extension("glb"), to.with_extension("png"), to.with_file_name(format!("{key}-icon.png"))] {
                keep(&f, trash, u)?;
            }
            write_whole(&to.with_extension("glb"), &data)?;
            gadget::save(to, &v)
        }
        Write::Mod { from } => {
            let mods = root.join(MODS);
            std::fs::create_dir_all(&mods).map_err(|e| io(&mods, e))?;
            let before = entries(&mods);
            // the same mod there already: kept whole, for the way back
            let id = xmod(from).and_then(|m| m["id"].as_str().map(str::to_string));
            let old = before.iter().find(|p| id.is_some() && doc(&p.join(crate::content::FILE)).ok().and_then(|m| m["id"].as_str().map(str::to_string)) == id);
            if let Some(old) = old {
                let copy = trash.join(name(old));
                copy_tree(old, &copy).map_err(|e| io(old, e))?;
                u.kept.push((copy, old.clone()));
            }
            let out = std::process::Command::new(game)
                .arg("--install-mod")
                .arg(from)
                .env("HWVX_MODS_DIR", &mods)
                .env("HWVX_NO_DIALOG", "1")
                .stdin(std::process::Stdio::null())
                .output()
                .map_err(|e| io(game, e))?;
            if !out.status.success() {
                let all = format!("{}{}", String::from_utf8_lossy(&out.stdout), String::from_utf8_lossy(&out.stderr));
                let last = all.lines().rev().find(|l| !l.trim().is_empty()).unwrap_or("the game refused it").trim().to_string();
                return Err(format!("{}: {last}", name(from)));
            }
            u.made.extend(entries(&mods).into_iter().filter(|p| p.is_dir() && !before.contains(p)));
            Ok(())
        }
    }
}

fn same_file(a: &Path, b: &Path) -> bool {
    matches!((std::fs::canonicalize(a), std::fs::canonicalize(b)), (Ok(x), Ok(y)) if x == y)
}

/// Puts everything back as it was before [`apply`] or [`remove`].
pub fn undo(u: &Undo) -> Result<(), String> {
    let mut err = Ok(());
    for p in &u.made {
        let r = if p.is_dir() { std::fs::remove_dir_all(p) } else { std::fs::remove_file(p) };
        if let Err(e) = r
            && e.kind() != std::io::ErrorKind::NotFound
        {
            err = Err(io(p, e));
        }
        // a skin's or a pack's folder it was alone in goes with it (never a folder with anything in it)
        for d in p.ancestors().skip(1).take(3) {
            if d.file_name().is_some_and(|n| [SKINS, PACKS, ENGINES, LEVELS, MODS].iter().any(|k| n == *k)) || std::fs::remove_dir(d).is_err() {
                break;
            }
        }
    }
    for (copy, to) in &u.kept {
        if let Some(d) = to.parent() {
            let _ = std::fs::create_dir_all(d);
        }
        if copy.is_dir() {
            let _ = std::fs::remove_dir_all(to); // (what replaced it)
            if let Err(e) = move_tree(copy, to) {
                err = Err(e);
            }
        } else if let Err(e) = std::fs::copy(copy, to) {
            err = Err(io(to, e));
        }
    }
    err
}

fn copy_tree(a: &Path, b: &Path) -> std::io::Result<()> {
    if a.is_dir() {
        std::fs::create_dir_all(b)?;
        for e in std::fs::read_dir(a)? {
            let e = e?;
            copy_tree(&e.path(), &b.join(e.file_name()))?;
        }
        Ok(())
    } else {
        std::fs::copy(a, b).map(|_| ())
    }
}

/// A wheel alone, not a car: as high as it is long, narrower than that, and nothing in it named otherwise.
fn is_wheel(glb: &[u8]) -> bool {
    let Some((lo, hi)) = crate::carpic::bounds(glb) else { return false };
    let [x, y, z] = [0, 1, 2].map(|i| hi[i] - lo[i]);
    let round = y.max(z);
    round > 0.0 && (y - z).abs() < 0.08 * round && x < 0.95 * round && [1, 2].iter().all(|i| (lo[*i] + hi[*i]).abs() < 0.2 * round)
}

/// The cars of their own the mods in `root` have, for [`art::set_own_cars`].
fn own_cars(root: &Path) -> Vec<(String, u32, u32)> {
    let mut out = vec![];
    for p in entries(&root.join(MODS)) {
        let Ok(v) = doc(&p.join(crate::content::FILE)) else { continue };
        for c in v["cars"].as_object().into_iter().flat_map(|c| c.values()) {
            let (Some(model), Some(title)) = (c["model"].as_str(), c["name"].as_str()) else { continue };
            let sizes = std::fs::read(p.join(model)).map(|b| crate::carpic::picture_sizes(&b)).unwrap_or_default();
            // (the largest is the body's)
            let body = (0..sizes.len()).max_by_key(|i| (sizes[*i].0 * sizes[*i].1, std::cmp::Reverse(*i))).unwrap_or(0);
            out.push((title.to_string(), sizes.len() as u32, body as u32));
        }
    }
    out
}

/// What a .glb holds, for a car (src/game/Port_CarModel.c reads it): "2,452 triangles, its own wheels, corners that break".
pub fn car_model(p: &Path) -> Result<String, String> {
    let b = std::fs::read(p).map_err(|e| format!("can't be read: {e}"))?;
    let n = b.get(12..16).map_or(0, |x| u32::from_le_bytes(x.try_into().unwrap()) as usize);
    let json = (b.starts_with(b"glTF") && b.get(16..20) == Some(b"JSON")).then(|| b.get(20..20 + n)).flatten().ok_or("damaged, or not a .glb")?;
    let v: Value = serde_json::from_slice(json).map_err(|_| "damaged, or not a .glb")?;
    if v["extensionsRequired"].as_array().is_some_and(|x| !x.is_empty()) {
        return Err("it is compressed: export it without \"Compression\"".into());
    }
    if v["images"].as_array().is_some_and(|l| l.iter().any(|i| i["bufferView"].is_null())) {
        return Err("a picture isn't inside it: export it with its images".into());
    }
    let (mut triangles, mut wheels, mut standins, mut corners, mut most) = (0, 0, 0, 0, 0);
    for node in v["nodes"].as_array().into_iter().flatten() {
        let Some(mesh) = node["mesh"].as_u64() else { continue };
        let name = node["name"].as_str().unwrap_or("").to_ascii_lowercase();
        let count = |i: &Value| i.as_u64().and_then(|i| v["accessors"][i as usize]["count"].as_u64()).unwrap_or(0);
        let mut corner = 0;
        for x in v["meshes"][mesh as usize]["primitives"].as_array().into_iter().flatten() {
            corner += count(&x["attributes"]["POSITION"]);
            if !name.contains("damage") {
                triangles += if x["indices"].is_null() { count(&x["attributes"]["POSITION"]) } else { count(&x["indices"]) } / 3;
            }
        }
        most = most.max(corner);
        wheels += name.contains("wheel") as usize;
        standins += (name.contains("wheel") && (name.contains("stand-in") || name.contains("stand in"))) as usize;
        corners += name.contains("damage") as usize;
    }
    if triangles == 0 {
        return Err("no object in it has a shape".into());
    }
    if most > 65000 {
        return Err("one object has over 65,000 points, more than the game draws at once: use Blender's Decimate, or split it".into());
    }
    let mut note = format!("{} triangles", thousands(triangles));
    note += if standins > 0 { ", the other car's wheels at a size of its own" } else if wheels > 0 { ", its own wheels" } else { ", no object named Wheel: it gets the other car's" };
    if corners > 0 {
        note += ", corners that break";
    }
    if triangles > 20000 {
        note += ": a lot next to the game's 2,400 to 4,800, and slow with many cars";
    }
    Ok(note)
}

/// Its first words: "1,044 triangles".
fn how_many(note: &str) -> String {
    note.find("triangles").map_or(note, |i| &note[..i + 9]).to_string()
}

pub fn thousands(n: u64) -> String {
    let s = n.to_string();
    let mut out = String::new();
    for (i, c) in s.chars().enumerate() {
        if i > 0 && (s.len() - i).is_multiple_of(3) {
            out.push(',');
        }
        out.push(c);
    }
    out
}

/// The mod.jsonc inside an .xmod (a zip whose files are stored as they are).
pub fn xmod(p: &Path) -> Option<Value> {
    let b = std::fs::read(p).ok()?;
    let n16 = |o: usize| Some(u16::from_le_bytes(b.get(o..o + 2)?.try_into().ok()?) as usize);
    let n32 = |o: usize| Some(u32::from_le_bytes(b.get(o..o + 4)?.try_into().ok()?) as usize);
    let end = (0..=b.len().checked_sub(22)?).rev().take(0x10016).find(|o| b[*o..].starts_with(b"PK\x05\x06"))?;
    let mut at = n32(end + 16)?;
    for _ in 0..n16(end + 10)? {
        if !b.get(at..)?.starts_with(b"PK\x01\x02") {
            return None;
        }
        let (size, len, local) = (n32(at + 24)?, n16(at + 28)?, n32(at + 42)?);
        if b.get(at + 46..at + 46 + len)? == b"mod.jsonc" {
            let data = local + 30 + n16(local + 26)? + n16(local + 28)?;
            return xdlrs::jsonc::loads(&String::from_utf8_lossy(b.get(data..data + size)?)).ok();
        }
        at += 46 + len + n16(at + 30)? + n16(at + 32)?;
    }
    None
}

fn move_tree(from: &Path, to: &Path) -> Result<(), String> {
    if let Some(d) = to.parent() {
        std::fs::create_dir_all(d).map_err(|e| io(d, e))?;
    }
    if std::fs::rename(from, to).is_ok() {
        return Ok(());
    }
    // another disk: copied, then the first taken away
    copy_tree(from, to).map_err(|e| io(from, e))?;
    let r = if from.is_dir() { std::fs::remove_dir_all(from) } else { std::fs::remove_file(from) };
    r.map_err(|e| io(from, e))
}

// ---- what is there -------------------------------------------------------------------------

#[derive(Clone, Copy, PartialEq, Eq, Debug, Hash)]
pub enum Group {
    Skins,
    Packs,
    Levels,
    Engines,
    Mods,
    Rims,
    Toppers,
    Nitro,
    Gadgets,
    Scenery,
    Pickups,
}

impl Group {
    pub const ALL: [Group; 11] = [Group::Skins, Group::Rims, Group::Toppers, Group::Nitro, Group::Gadgets, Group::Levels, Group::Scenery, Group::Packs, Group::Engines, Group::Mods, Group::Pickups];
    pub fn label(self) -> &'static str {
        match self {
            Group::Skins => "Car skins",
            Group::Packs => "Texture packs",
            Group::Levels => "Challenges and arenas",
            Group::Engines => "Engine sounds",
            Group::Mods => "Mods and music",
            Group::Rims => "Rims",
            Group::Toppers => "Toppers",
            Group::Nitro => "Nitro looks",
            Group::Gadgets => "Gadgets",
            Group::Scenery => "Scenery for levels",
            Group::Pickups => "Hidden pickups and the shop",
        }
    }
    pub fn folder(self) -> &'static str {
        match self {
            Group::Skins => SKINS,
            Group::Packs => PACKS,
            Group::Levels => LEVELS,
            Group::Engines => ENGINES,
            Group::Mods => MODS,
            Group::Rims => RIMS,
            Group::Toppers => TOPPERS,
            Group::Nitro => NITRO,
            Group::Gadgets => GADGETS,
            Group::Scenery => SCENERY,
            Group::Pickups => "",
        }
    }
    pub fn how(self) -> &'static str {
        match self {
            Group::Skins => "Drop an edited copy of a car's paint, or a folder of them.",
            Group::Packs => "Drop a folder laid out as the launcher's Export textures writes it, or single pictures from one.",
            Group::Levels => "Drop a level's .jsonc file. The game's Level maker writes them.",
            Group::Engines => "Drop recordings named by their engine speed: idle 900.wav, on 3000.wav, off 3000.wav.",
            Group::Mods => "Drop an .xmod, a car's model (.glb), or a song to play instead of one of the game's.",
            Group::Rims => "Drop a wheel's model (.glb): one whole wheel, tire and all.",
            Group::Toppers => "Drop a small model (.glb) to wear on the roof. In Blender a car is 2 m wide; the topper stands on the ground.",
            Group::Nitro => "Drop a look's .jsonc with its pictures, or make one: New nitro look.",
            Group::Gadgets => "Drop a model (.glb) that points forward, and pick what it fires.",
            Group::Scenery => "Drop a model (.glb), then place it from the level editor's Add, Scenery, My models.",
            Group::Pickups => "Drop a collectibles.jsonc, or a shop.jsonc.",
        }
    }
}

/// Something of the player's own in the game's folder.
#[derive(Clone)]
pub struct Installed {
    pub group: Group,
    pub title: String,
    /// the car's name, the world, how many files
    pub detail: String,
    pub car: Option<usize>,
    pub path: PathBuf,
    /// what goes with it when it is taken out (a colour skin's picture)
    pub also: Vec<PathBuf>,
    pub picture: Option<PathBuf>,
    /// a mod: is it on? a texture pack: is it the one in use?
    pub on: Option<bool>,
    pub error: Option<String>,
    /// what would put it right: its pictures of another kind, made .png
    pub convert: Vec<Write>,
}

/// A skin's pictures the game can't read by their kind ("0.jpg", "0.png.jpeg"), and the .png each
/// should be.
fn other_kinds(dir: &Path) -> Vec<(PathBuf, PathBuf)> {
    let mut out: Vec<(PathBuf, PathBuf)> = vec![];
    for f in entries(dir).into_iter().filter(|f| ext(f) != "png" && PICTURES.contains(&ext(f).as_str())) {
        let s = stem(&f);
        let number = s.strip_suffix(".png").unwrap_or(&s);
        let to = dir.join(format!("{number}.png"));
        if number.parse::<u32>().is_ok() && !to.exists() && !out.iter().any(|(_, t)| *t == to) {
            out.push((f, to));
        }
    }
    out
}

fn count(dir: &Path, exts: &[&str], depth: usize) -> usize {
    entries(dir).iter().map(|p| if p.is_dir() { if depth > 0 { count(p, exts, depth - 1) } else { 0 } } else { exts.contains(&ext(p).as_str()) as usize }).sum()
}

fn doc(p: &Path) -> Result<Value, String> {
    let t = std::fs::read_to_string(p).map_err(|e| e.to_string())?;
    xdlrs::jsonc::loads(&t).map_err(|e| e.to_string())
}

pub fn plural(n: usize, one: &str) -> String {
    format!("{n} {one}{}", if n == 1 { "" } else { "s" })
}

/// Everything of the player's own under `root`. Reads files: called off the UI thread.
pub fn list(root: &Path) -> Vec<Installed> {
    let mut out = vec![];
    art::set_own_cars(own_cars(root)); // (their skins are told by the folders' names)
    let new = |group, title: String, detail: String, path: PathBuf| Installed { group, title, detail, car: None, path, also: vec![], picture: None, on: None, error: None, convert: vec![] };
    for dir in entries(&root.join(SKINS)).into_iter().filter(|p| p.is_dir()) {
        let car = art::car_by_name(&name(&dir));
        let whose = car.map_or_else(|| name(&dir), |c| art::car_name(c).to_string());
        for p in entries(&dir) {
            let mut s = new(Group::Skins, stem(&p), whose.clone(), p.clone());
            s.car = car;
            if p.is_dir() {
                s.title = name(&p);
                let n = entries(&p).iter().filter(|f| ext(f) == "png" && stem(f).parse::<u32>().is_ok()).count();
                if n == 0 && !p.join("skin.json").is_file() {
                    let other = other_kinds(&p);
                    s.error = Some(match other.first() {
                        Some((from, _)) => format!("its picture is a .{}: the game reads only .png", ext(from)),
                        None if p.join("icon.png").is_file() => "only a menu picture so far: drop its paint too".into(),
                        None => "no pictures in it: the game skips it".into(),
                    });
                    s.convert = other.into_iter().map(|(from, to)| Write::Png { from, to }).collect();
                }
                s.picture = Some(p.join("icon.png")).filter(|i| i.is_file());
            } else if ext(&p) == "json" {
                if let Err(e) = doc(&p) {
                    s.error = Some(e);
                }
                s.picture = Some(p.with_extension("png")).filter(|i| i.is_file());
                s.also.extend(s.picture.clone());
            } else {
                continue; // (a colour skin's picture, or something else)
            }
            if car.is_none() {
                s.error = Some("the folder isn't a car's name".into());
            }
            out.push(s);
        }
    }
    let used = pack_in_use(root);
    for p in entries(&root.join(PACKS)).into_iter().filter(|p| p.is_dir() && !name(p).starts_with('_')) {
        let n = count(&p, &["png"], 6);
        let mut s = new(Group::Packs, name(&p), plural(n, "texture"), p.clone());
        s.on = Some(used.eq_ignore_ascii_case(&s.title));
        if n == 0 {
            s.error = Some("empty".into());
        }
        out.push(s);
    }
    for p in entries(&root.join(LEVELS)).into_iter().filter(|p| ext(p) == "jsonc") {
        let mut s = new(Group::Levels, stem(&p), String::new(), p.clone());
        match doc(&p) {
            Ok(v) => {
                s.title = v["name"].as_str().map_or(s.title, str::to_string);
                let kind = if v["kind"] == "arena" { "Arena" } else { "Challenge" };
                s.detail = format!("{kind} in {}", v["world"].as_str().unwrap_or("?"));
            }
            Err(e) => s.error = Some(e),
        }
        out.push(s);
    }
    for p in entries(&root.join(ENGINES)).into_iter().filter(|p| p.is_dir()) {
        let car = art::car_by_name(&name(&p));
        let n = entries(&p).iter().filter(|f| engine_file(&stem(f)).is_some()).count();
        let mut s = new(Group::Engines, name(&p), plural(n, "recording"), p.clone());
        s.car = car;
        if car.is_none() {
            s.error = Some("the folder isn't a car's name".into());
        } else if n == 0 {
            s.error = Some("no recordings named by their speed".into());
        }
        out.push(s);
    }
    let off = disabled_mods(root);
    for p in entries(&root.join(MODS)).into_iter().filter(|p| p.join(crate::content::FILE).is_file()) {
        let mut s = new(Group::Mods, name(&p), String::new(), p.clone());
        match doc(&p.join(crate::content::FILE)) {
            Ok(v) => {
                s.title = v["name"].as_str().map_or(s.title, str::to_string);
                let has: Vec<String> = [("cars", "car"), ("items", "weapon"), ("tracks", "track"), ("music", "song"), ("sounds", "sound")]
                    .iter()
                    .filter_map(|(k, one)| v[*k].as_object().map(|m| m.len()).filter(|n| *n > 0).map(|n| plural(n, one)))
                    .collect();
                let by = v["author"].as_str().filter(|a| !a.is_empty()).map(|a| format!("by {a}"));
                s.detail = by.into_iter().chain(has).collect::<Vec<_>>().join(" · ");
                s.car = v["cars"].as_object().and_then(|c| c.values().find(|c| c["model"].is_string())).and_then(|c| art::car_by_name(c["name"].as_str()?));
                s.on = Some(!v["id"].as_str().is_some_and(|id| off.iter().any(|o| o == id)));
                s.picture = v["cars"].as_object().and_then(|c| c.values().find_map(|c| c["thumbnail"].as_str())).filter(|t| !t.contains("://")).map(|t| p.join(t)).filter(|t| t.is_file());
            }
            Err(e) => s.error = Some(e),
        }
        out.push(s);
    }
    for (g, folder) in [(Group::Rims, RIMS), (Group::Toppers, TOPPERS), (Group::Scenery, SCENERY)] {
        for p in entries(&root.join(folder)).into_iter().filter(|p| ext(p) == "glb") {
            let mut s = new(g, stem(&p), String::new(), p.clone());
            match car_model(&p) {
                Ok(n) => s.detail = how_many(&n),
                Err(e) => s.error = Some(e),
            }
            s.picture = Some(p.with_extension("png")).filter(|i| i.is_file());
            s.also.extend(s.picture.clone());
            out.push(s);
        }
    }
    for p in entries(&root.join(NITRO)).into_iter().filter(|p| ext(p) == "jsonc") {
        let mut s = new(Group::Nitro, stem(&p), String::new(), p.clone());
        match doc(&p) {
            Ok(v) => {
                let has: Vec<&str> = [("flame", "flames"), ("trail", "trail")].iter().filter(|k| v[k.0].is_object()).map(|k| k.1).collect();
                s.detail = has.join(" and ");
                s.picture = ["flame", "trail"].iter().filter_map(|k| v[*k]["picture"].as_str()).map(|f| p.with_file_name(f)).find(|f| f.is_file());
            }
            Err(e) => s.error = Some(e),
        }
        out.push(s);
    }
    for p in entries(&root.join(GADGETS)).into_iter().filter(|p| ext(p) == "jsonc") {
        let mut s = new(Group::Gadgets, stem(&p), String::new(), p.clone());
        match doc(&p) {
            Ok(v) => {
                s.title = v["name"].as_str().map_or(s.title, str::to_string);
                s.detail = v["kind"].as_str().and_then(gadget::kind).map_or("a gadget".into(), |k| k.label.clone());
                let files = named_files(&v);
                s.error = files.iter().find(|f| !beside(&p, f)).map(|f| format!("{f} isn't there"));
                s.picture = v["picture"].as_str().or(v["icon"].as_str()).map(|f| p.with_file_name(f)).filter(|f| f.is_file());
                s.also = files.into_iter().map(|f| p.with_file_name(f)).filter(|f| f.is_file()).collect();
            }
            Err(e) => s.error = Some(e),
        }
        out.push(s);
    }
    let p = root.join(SHOP);
    if p.is_file() {
        let mut s = new(Group::Pickups, "The shop".into(), String::new(), p.clone());
        match doc(&p) {
            Ok(v) => s.detail = plural(v["wares"].as_object().map_or(0, |m| m.len()), "thing") + " for sale",
            Err(e) => s.error = Some(e),
        }
        out.push(s);
    }
    let p = root.join(COLLECTIBLES);
    if p.is_file() {
        let mut s = new(Group::Pickups, "Hidden pickups".into(), String::new(), p.clone());
        match doc(&p) {
            Ok(v) => s.detail = format!("{}, {} locked", plural(v["pickups"].as_object().map_or(0, |m| m.len()), "pickup"), plural(v["skins"].as_object().map_or(0, |m| m.len()), "skin")),
            Err(e) => s.error = Some(e),
        }
        out.push(s);
    }
    out
}

/// Takes one out: moved into `trash`, so [`undo`] brings it back.
pub fn remove(i: &Installed, trash: &Path) -> Result<Undo, String> {
    let mut u = Undo { what: format!("took out {}", i.title), ..Default::default() };
    std::fs::create_dir_all(trash).map_err(|e| io(trash, e))?;
    for (k, p) in std::iter::once(&i.path).chain(&i.also).enumerate() {
        let to = trash.join(format!("{k}-{}", name(p)));
        if let Err(e) = move_tree(p, &to) {
            let _ = undo(&u);
            return Err(e);
        }
        u.kept.push((to, p.clone()));
    }
    Ok(u)
}

/// A new name for a skin, a texture pack or a level's file.
pub fn rename(i: &Installed, to: &str) -> Result<PathBuf, String> {
    let n = safe_name(to, "");
    if n.is_empty() {
        return Err("give it a name".into());
    }
    let e = if i.path.is_dir() { String::new() } else { format!(".{}", ext(&i.path)) };
    let new = i.path.with_file_name(format!("{n}{e}"));
    if new == i.path {
        return Ok(new);
    }
    if new.exists() && !same_file(&new, &i.path) {
        return Err(format!("there is a {n} already"));
    }
    std::fs::rename(&i.path, &new).map_err(|x| io(&i.path, x))?;
    for p in &i.also {
        let _ = std::fs::rename(p, p.with_file_name(format!("{n}.{}", ext(p))));
    }
    Ok(new)
}

const CFG: &str = "graphics.cfg";

/// The texture pack graphics.cfg has the game use ("": none).
pub fn pack_in_use(root: &Path) -> String {
    std::fs::read_to_string(root.join(CFG)).unwrap_or_default().lines().find_map(|l| l.strip_prefix("texturepack=").map(|v| v.trim().to_string())).unwrap_or_default()
}

pub fn use_pack(root: &Path, pack: &str) -> Result<(), String> {
    let p = root.join(CFG);
    let text = std::fs::read_to_string(&p).unwrap_or_default();
    let mut lines: Vec<String> = text.lines().filter(|l| !l.starts_with("texturepack=")).map(str::to_string).collect();
    lines.push(format!("texturepack={pack}"));
    write_whole(&p, (lines.join("\n") + "\n").as_bytes())
}

fn mods_cfg(root: &Path) -> Value {
    doc(&root.join(MODS).join("mods.jsonc")).ok().filter(Value::is_object).unwrap_or_else(|| serde_json::json!({}))
}

fn disabled_mods(root: &Path) -> Vec<String> {
    mods_cfg(root)["disabled"].as_array().into_iter().flatten().filter_map(|v| v.as_str().map(str::to_string)).collect()
}

/// Turns a mod on or off, as the launcher's Mods page does (mods.jsonc's "disabled").
pub fn set_mod(root: &Path, i: &Installed, on: bool) -> Result<(), String> {
    let id = doc(&i.path.join(crate::content::FILE))?["id"].as_str().ok_or("the mod has no id")?.to_string();
    let mut cfg = mods_cfg(root);
    let mut off = disabled_mods(root);
    off.retain(|o| *o != id);
    if !on {
        off.push(id);
    }
    cfg["disabled"] = serde_json::json!(off);
    let text = xdlrs::jsonc_edit::new_text(&cfg, "HWVX-SDL mods: the load order (first loads first) and the mods turned off.");
    write_whole(&root.join(MODS).join("mods.jsonc"), text.as_bytes())
}

/// A skin's own pictures by the texture each is drawn instead of.
pub fn skin_pictures(i: &Installed) -> Vec<(u32, PathBuf)> {
    entries(&i.path).into_iter().filter(|p| ext(p) == "png").filter_map(|p| Some((stem(&p).parse().ok()?, p))).collect()
}

#[cfg(test)]
mod tests {
    use super::*;

    fn scratch(n: &str) -> PathBuf {
        let d = std::env::temp_dir().join(format!("hwvx-install-{n}-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&d);
        std::fs::create_dir_all(&d).unwrap();
        d
    }

    fn png(p: &Path, w: u32, h: u32) {
        std::fs::create_dir_all(p.parent().unwrap()).unwrap();
        let px: Vec<u8> = (0..w * h).flat_map(|i| [(i % 251) as u8, (i / 7 % 256) as u8, 9, 255]).collect();
        crate::media::write_png(p, w, h, &px).unwrap();
    }

    fn cx() -> Context<'static> {
        Context { art: None, car: Some(4), pack: "HD".into() }
    }

    #[test]
    fn names_are_files_everywhere() {
        assert_eq!(safe_name("Red: the \"best\"?", "x"), "Red the best");
        assert_eq!(safe_name("con", "x"), "x");
        assert_eq!(safe_name("  ..  ", "x"), "x");
        assert_eq!(engine_file("on 3000"), Some((Rev::On, 3000)));
        assert_eq!(engine_file("Idle_900rpm"), Some((Rev::Idle, 900)));
        assert_eq!(engine_file("only love"), None);
        assert_eq!(engine_file("on"), None);
    }

    #[test]
    fn a_skin_of_another_kind_of_picture_can_be_put_right() {
        let d = scratch("kinds");
        let skin = d.join(SKINS).join("Super Tuned/Flame");
        std::fs::create_dir_all(&skin).unwrap();
        // a 2 x 1 .bmp: red, then blue
        let mut b = vec![0u8; 54 + 8];
        b[..2].copy_from_slice(b"BM");
        (b[10], b[14], b[18], b[22], b[26], b[28]) = (54, 40, 2, 1, 1, 24);
        b[54..60].copy_from_slice(&[0, 0, 255, 255, 0, 0]);
        std::fs::write(skin.join("0.bmp"), &b).unwrap();
        std::fs::write(skin.join("notes.jpg"), b"not a texture's number").unwrap();
        let l = list(&d);
        assert_eq!(l.len(), 1);
        assert!(l[0].error.as_ref().unwrap().contains(".bmp"), "{:?}", l[0].error);
        assert_eq!(l[0].convert.len(), 1);
        let u = apply(&l[0].convert, &d, &d.join("trash"), &d, "x").unwrap();
        assert_eq!(crate::media::read_png(&skin.join("0.png")).unwrap(), (2, 1, vec![255, 0, 0, 255, 0, 0, 255, 255]));
        assert!(skin.join("0.bmp").is_file());
        let l = list(&d);
        assert!(l[0].error.is_none() && l[0].convert.is_empty());
        undo(&u).unwrap();
        assert!(!skin.join("0.png").exists());
        let _ = std::fs::remove_dir_all(&d);
    }

    #[test]
    fn a_texture_from_the_export_goes_back_to_its_place() {
        let d = scratch("export");
        png(&d.join("My HD/HW_Cars/car_9/1.png"), 64, 64);
        png(&d.join("My HD/HW_IPack/interface_3/25.png"), 32, 32);
        let r = recognise(&[d.join("My HD")], &cx());
        assert_eq!(r.len(), 1);
        assert_eq!(r[0].usage, Use::TexturePack { name: "My HD".into() });
        let r = recognise(&[d.join("My HD/HW_Cars/car_9/1.png")], &cx());
        assert_eq!(r[0].usage, Use::Texture { pack: "HD".into(), place: "HW_Cars/car_9/1.png".into() });
        let root = d.join("game");
        let u = apply(&plan(&r[0], &root).unwrap(), &root, &d.join("t0"), Path::new("x"), "").unwrap();
        assert!(root.join("texturepacks/HD/HW_Cars/car_9/1.png").is_file());
        assert!(list(&root).iter().any(|i| i.group == Group::Packs && i.detail == "1 texture" && i.on == Some(false)));
        use_pack(&root, "HD").unwrap();
        assert!(list(&root).iter().any(|i| i.on == Some(true)));
        undo(&u).unwrap();
        assert!(!root.join("texturepacks/HD").exists());
        std::fs::remove_dir_all(&d).unwrap();
    }

    #[test]
    fn a_folder_of_pictures_is_a_skin_and_undo_brings_back_what_it_replaced() {
        let d = scratch("skin");
        png(&d.join("shostopper flames/1.png"), 64, 64);
        png(&d.join("shostopper flames/icon.png"), 48, 32);
        let r = recognise(&[d.join("shostopper flames")], &cx());
        assert_eq!(r[0].usage, Use::Paint { car: 9, skin: "Flames".into(), texture: 1 });
        assert_eq!(r[1].usage, Use::SkinPicture { car: 9, skin: "Flames".into() });
        let root = d.join("game");
        let old = root.join("skins/Sho-Stopper/Flames/1.png");
        png(&old, 8, 8);
        let was = std::fs::read(&old).unwrap();
        let w: Vec<Write> = r.iter().flat_map(|x| plan(x, &root).unwrap()).collect();
        let u = apply(&w, &root, &d.join("t1"), Path::new("x"), "").unwrap();
        assert_ne!(std::fs::read(&old).unwrap(), was);
        let l = list(&root);
        assert_eq!((l.len(), l[0].title.as_str(), l[0].car, l[0].picture.is_some()), (1, "Flames", Some(9), true));
        undo(&u).unwrap();
        assert_eq!(std::fs::read(&old).unwrap(), was);
        assert!(!root.join("skins/Sho-Stopper/Flames/icon.png").exists());
        // taken out, and back
        let l = list(&root);
        let u = remove(&l[0], &d.join("t2")).unwrap();
        assert!(!old.exists());
        undo(&u).unwrap();
        assert!(old.is_file());
        std::fs::remove_dir_all(&d).unwrap();
    }

    #[test]
    fn two_for_one_place() {
        let d = scratch("twice");
        png(&d.join("Jaded a/1.png"), 8, 8);
        png(&d.join("Jaded b/1.png"), 8, 8);
        let mut r = recognise(&[d.join("Jaded a"), d.join("Jaded b")], &cx());
        let of = |r: &[Dropped]| doubles(&r.iter().map(|x| plan(x, &d).unwrap()).collect::<Vec<_>>());
        assert_eq!(of(&r), [false, false]);
        r[1].usage = r[0].usage.clone();
        assert_eq!(of(&r), [false, true]);
        std::fs::remove_dir_all(&d).unwrap();
    }

    #[test]
    fn text_files_by_what_is_in_them() {
        let d = scratch("text");
        std::fs::write(d.join("a.jsonc"), "// mine\n{\"kind\": \"arena\", \"name\": \"Pit\", \"world\": \"Underworld\"}").unwrap();
        std::fs::write(d.join("Lime.json"), "{\"colors\": [{\"from\": \"#FF6A00\", \"to\": \"#00FF00\"}]}").unwrap();
        std::fs::write(d.join("bad.json"), "{").unwrap();
        std::fs::write(d.join("collectibles.jsonc"), "{\"pickups\": {\"a\": {}}}").unwrap();
        let f = |n: &str| recognise(&[d.join(n)], &cx()).remove(0);
        assert_eq!(f("a.jsonc").usage, Use::Level);
        assert_eq!(f("Lime.json").usage, Use::Colours { car: 4, skin: "Lime".into() });
        assert_eq!(f("bad.json").usage, Use::Nothing);
        assert_eq!(f("collectibles.jsonc").usage, Use::Collectibles);
        let root = d.join("game");
        for n in ["a.jsonc", "Lime.json", "collectibles.jsonc"] {
            apply(&plan(&f(n), &root).unwrap(), &root, &d.join("t"), Path::new("x"), "").unwrap();
        }
        let l = list(&root);
        assert!(l.iter().any(|i| i.group == Group::Levels && i.title == "Pit" && i.detail == "Arena in Underworld"));
        assert!(l.iter().any(|i| i.group == Group::Skins && i.title == "Lime" && i.car == Some(4)));
        assert!(l.iter().any(|i| i.group == Group::Pickups));
        let skin = l.iter().find(|i| i.title == "Lime").unwrap();
        assert!(rename(skin, "Acid?").unwrap().ends_with("Acid.json"));
        std::fs::remove_dir_all(&d).unwrap();
    }

    #[test]
    fn engine_recordings_and_songs() {
        let d = scratch("sound");
        let wav = crate::media::wav_bytes(22050, &[0i16; 2205]);
        std::fs::create_dir_all(d.join("Jaded")).unwrap();
        std::fs::write(d.join("Jaded/on 3000.wav"), &wav).unwrap();
        std::fs::write(d.join("song.wav"), &wav).unwrap();
        let r = recognise(&[d.join("Jaded")], &cx());
        assert_eq!(r[0].usage, Use::Engine { car: 11, rev: Rev::On, rpm: 3000 });
        let root = d.join("game");
        apply(&plan(&r[0], &root).unwrap(), &root, &d.join("t"), Path::new("x"), "").unwrap();
        assert!(root.join("engines/Jaded/on 3000.wav").is_file());
        let mut s = recognise(&[d.join("song.wav")], &cx()).remove(0);
        assert!(plan(&s, &root).is_err()); // (which song?)
        let key = content_music::base_songs()[0].key();
        s.usage = Use::Music { song: key.clone() };
        let u = apply(&plan(&s, &root).unwrap(), &root, &d.join("t3"), Path::new("x"), "").unwrap();
        let m = ModProject::open(&root.join("mods/my-music")).unwrap();
        assert_eq!(m.music_tracks(&key).len(), 1);
        let l = list(&root);
        let i = l.iter().find(|i| i.group == Group::Mods).unwrap();
        assert_eq!((i.title.as_str(), i.on), ("My Music", Some(true)));
        set_mod(&root, i, false).unwrap();
        assert_eq!(list(&root).iter().find(|i| i.group == Group::Mods).unwrap().on, Some(false));
        undo(&u).unwrap();
        assert!(!root.join("mods/my-music/mod.jsonc").exists());
        std::fs::remove_dir_all(&d).unwrap();
    }

    #[test]
    fn what_it_cannot_use_says_why() {
        let d = scratch("no");
        for n in ["a.psd", "b.fbx", "c.xyz", "d.png"] {
            std::fs::write(d.join(n), b"nothing").unwrap();
        }
        for x in recognise(&[d.join("a.psd"), d.join("b.fbx"), d.join("c.xyz"), d.join("d.png")], &cx()) {
            assert_eq!(x.usage, Use::Nothing);
            assert!(!x.note.is_empty());
        }
        std::fs::remove_dir_all(&d).unwrap();
    }

    #[test]
    fn other_picture_kinds() {
        // a 2 x 1 .tga (bottom row first, BGR) and a 1 x 2 .bmp
        let mut t = vec![0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 1, 0, 24, 0];
        t.extend([1, 2, 3, 4, 5, 6]);
        assert_eq!(read_tga(&t).unwrap().rgba, [3, 2, 1, 255, 6, 5, 4, 255]);
        let mut b = vec![0u8; 54];
        b[..2].copy_from_slice(b"BM");
        b[10] = 54;
        b[18] = 1;
        b[22] = 2;
        b[28] = 24;
        b.extend([1, 2, 3, 0, 4, 5, 6, 0]);
        assert_eq!(read_bmp(&b).unwrap().rgba, [6, 5, 4, 255, 3, 2, 1, 255]);
        assert!(read_tga(&t[..20]).is_none() && read_bmp(&b[..56]).is_none());
    }

    fn glb(nodes: &[(&str, u64)]) -> Vec<u8> {
        let v = serde_json::json!({
            "asset": { "version": "2.0" },
            "nodes": nodes.iter().enumerate().map(|(i, n)| serde_json::json!({ "name": n.0, "mesh": i })).collect::<Vec<_>>(),
            "meshes": nodes.iter().enumerate().map(|(i, _)| serde_json::json!({ "primitives": [{ "attributes": { "POSITION": 2 * i }, "indices": 2 * i + 1 }] })).collect::<Vec<_>>(),
            "accessors": nodes.iter().flat_map(|n| [serde_json::json!({ "count": n.1 }), serde_json::json!({ "count": n.1 * 3 })]).collect::<Vec<_>>(),
        })
        .to_string();
        let mut b = b"glTF\x02\0\0\0\0\0\0\0".to_vec();
        b.extend((v.len() as u32).to_le_bytes());
        b.extend(b"JSON");
        b.extend(v.as_bytes());
        b
    }

    #[test]
    fn a_model_becomes_a_car() {
        let t = scratch("carmodel");
        let f = t.join("my_racer.glb");
        std::fs::write(&f, glb(&[("Body", 1200), ("Wheel front left", 300), ("Front left", 80), ("Front left damaged", 80)])).unwrap();
        let d = recognise(std::slice::from_ref(&f), &Context::default()).remove(0);
        assert_eq!(d.usage, Use::Car { name: "My Racer".into(), base: NO_CAR });
        assert_eq!(d.note, "1,580 triangles, its own wheels, corners that break");
        assert!(!d.sure && plan(&d, &t).is_err(), "which car it drives like is asked");
        let root = t.join("game");
        let put = |f: &Path, base: usize| {
            let d = Dropped { path: f.to_path_buf(), usage: Use::Car { name: "My Racer".into(), base }, choices: vec![], note: String::new(), sure: true, told: false, thumb: None };
            apply(&plan(&d, &root).unwrap(), &root, &t.join("trash"), Path::new("none"), "x").unwrap()
        };
        let one = put(&f, 24);
        let m = doc(&root.join("mods/My Racer/mod.jsonc")).unwrap();
        let car = m["cars"].as_object().unwrap().values().next().unwrap().clone();
        assert!(car["thumbnail"].is_null(), "(a model that can't be drawn has no picture)");
        assert_eq!((car["extends"].as_str(), car["name"].as_str(), car["model"].as_str(), car["unlocked"].as_bool()), (Some("base://HW_Cars/car_24"), Some("My Racer"), Some("My Racer.glb"), Some(true)));
        // the same car's next model: the same entry, so a save's numbers hold
        std::fs::write(&f, glb(&[("Body", 900)])).unwrap();
        let two = put(&f, 3);
        let n = doc(&root.join("mods/My Racer/mod.jsonc")).unwrap();
        assert_eq!(n["cars"].as_object().unwrap().keys().collect::<Vec<_>>(), m["cars"].as_object().unwrap().keys().collect::<Vec<_>>());
        assert_eq!(n["cars"].as_object().unwrap().values().next().unwrap()["extends"], "base://HW_Cars/car_3");
        assert_eq!(std::fs::read(root.join("mods/My Racer/My Racer.glb")).unwrap(), std::fs::read(&f).unwrap());
        undo(&two).unwrap();
        assert_eq!(doc(&root.join("mods/My Racer/mod.jsonc")).unwrap(), m);
        undo(&one).unwrap();
        assert!(!root.join("mods/My Racer").exists());
        std::fs::write(&f, b"not one").unwrap();
        assert_eq!(recognise(std::slice::from_ref(&f), &Context::default()).remove(0).usage, Use::Nothing);
        let _ = std::fs::remove_dir_all(&t);
    }

    /// A box as a .glb, as large as `size`, with its pictures.
    fn a_box(object: &str, size: [f32; 3], pictures: &[(u32, u32)]) -> Vec<u8> {
        let mut bin: Vec<u8> = vec![];
        let corner = |i: usize| [0, 1, 2].map(|k| if i >> k & 1 == 1 { size[k] / 2.0 } else { -size[k] / 2.0 });
        (0..8).for_each(|i| corner(i).iter().for_each(|x| bin.extend(x.to_le_bytes())));
        const FACES: [u16; 36] = [0, 2, 1, 1, 2, 3, 4, 5, 6, 5, 7, 6, 0, 1, 4, 1, 5, 4, 2, 6, 3, 3, 6, 7, 0, 4, 2, 2, 4, 6, 1, 3, 5, 3, 7, 5];
        FACES.iter().for_each(|i| bin.extend(i.to_le_bytes()));
        let mut views = vec![serde_json::json!({ "buffer": 0, "byteOffset": 0, "byteLength": 96 }), serde_json::json!({ "buffer": 0, "byteOffset": 96, "byteLength": 72 })];
        let mut images = vec![];
        for (w, h) in pictures {
            let p = std::env::temp_dir().join(format!("hwvx-box-{}-{w}x{h}.png", std::process::id()));
            png(&p, *w, *h);
            let b = std::fs::read(&p).unwrap();
            let _ = std::fs::remove_file(&p);
            views.push(serde_json::json!({ "buffer": 0, "byteOffset": bin.len(), "byteLength": b.len() }));
            images.push(serde_json::json!({ "mimeType": "image/png", "bufferView": views.len() - 1 }));
            bin.extend(b);
            bin.resize(bin.len().next_multiple_of(4), 0);
        }
        let mut v = serde_json::json!({
            "asset": { "version": "2.0" }, "scene": 0, "scenes": [{ "nodes": [0] }], "nodes": [{ "name": object, "mesh": 0 }],
            "meshes": [{ "primitives": [{ "attributes": { "POSITION": 0 }, "indices": 1 }] }],
            "accessors": [{ "bufferView": 0, "componentType": 5126, "count": 8, "type": "VEC3" }, { "bufferView": 1, "componentType": 5123, "count": 36, "type": "SCALAR" }],
            "bufferViews": views, "images": images, "buffers": [{ "byteLength": bin.len() }],
        })
        .to_string();
        v += &" ".repeat(v.len().next_multiple_of(4) - v.len());
        let mut b = b"glTF\x02\0\0\0".to_vec();
        b.extend((28 + v.len() as u32 + bin.len() as u32).to_le_bytes());
        b.extend((v.len() as u32).to_le_bytes());
        b.extend(b"JSON");
        b.extend(v.as_bytes());
        b.extend((bin.len() as u32).to_le_bytes());
        b.extend(b"BIN\0");
        b.extend(bin);
        b
    }

    #[test]
    fn a_wheel_alone_is_a_rim() {
        let t = scratch("rim");
        let (root, f, long) = (t.join("game"), t.join("my_rim.glb"), t.join("van.glb"));
        std::fs::write(&f, a_box("Wheel", [0.9, 2.0, 2.0], &[])).unwrap();
        std::fs::write(&long, a_box("Body", [2.0, 1.5, 5.0], &[])).unwrap();
        let l = recognise(&[f.clone(), long], &Context::default());
        assert_eq!((&l[0].usage, l[0].sure), (&Use::Rim { name: "My Rim".into() }, true));
        assert!(matches!(l[1].usage, Use::Car { .. }) && l[1].choices.iter().any(|c| matches!(c, Use::Rim { .. })));
        let u = apply(&plan(&l[0], &root).unwrap(), &root, &t.join("trash"), Path::new("none"), "x").unwrap();
        assert_eq!(std::fs::read(root.join("rims/My Rim.glb")).unwrap(), std::fs::read(&f).unwrap());
        let i = list(&root).into_iter().find(|i| i.group == Group::Rims).unwrap();
        assert_eq!((i.title.as_str(), i.detail.as_str(), &i.picture), ("My Rim", "12 triangles", &Some(root.join("rims/My Rim.png"))));
        assert_eq!(read_picture(&root.join("rims/My Rim.png")).map(|p| (p.w, p.h)), Ok((384, 256)));
        undo(&u).unwrap();
        assert!(!root.join("rims/My Rim.glb").exists() && !root.join("rims/My Rim.png").exists());
        let _ = std::fs::remove_dir_all(&t);
    }

    #[test]
    fn a_model_as_topper_gadget_or_scenery() {
        let t = scratch("models");
        let (root, small, big) = (t.join("game"), t.join("tiny_hat.glb"), t.join("big_arch.glb"));
        std::fs::write(&small, a_box("Hat", [0.5, 0.4, 0.6], &[])).unwrap();
        std::fs::write(&big, a_box("Arch", [12.0, 6.0, 2.0], &[])).unwrap();
        let l = recognise(&[small.clone(), big], &Context::default());
        assert_eq!((&l[0].usage, l[0].sure), (&Use::Topper { name: "Tiny Hat".into() }, false));
        assert_eq!(l[1].usage, Use::Scenery { name: "Big Arch".into() });
        assert!(l[0].choices.iter().any(|c| matches!(c, Use::Gadget { .. })));
        let mut g = l[0].clone();
        g.usage = Use::Gadget { name: "Hat Gun".into(), kind: "rockets".into() };
        let trash = t.join("trash");
        let mut undos = vec![];
        for d in [&l[0], &l[1], &g] {
            undos.push(apply(&plan(d, &root).unwrap(), &root, &trash, Path::new("none"), "x").unwrap());
        }
        for f in ["toppers/Tiny Hat.glb", "toppers/Tiny Hat.png", "scenery/Big Arch.glb", "gadgets/hat-gun.jsonc", "gadgets/hat-gun.glb", "gadgets/hat-gun.png", "gadgets/hat-gun-icon.png"] {
            assert!(root.join(f).is_file(), "{f}");
        }
        let i = list(&root).into_iter().find(|i| i.group == Group::Gadgets).unwrap();
        assert_eq!((i.title.as_str(), i.detail.as_str(), i.error, i.also.len()), ("Hat Gun", "Homing rocket", None, 3));
        // that gadget's own file, dropped on another's game
        let l = recognise(&[root.join("gadgets/hat-gun.jsonc")], &Context::default());
        assert_eq!((&l[0].usage, l[0].sure), (&Use::GadgetFile, true));
        let other = t.join("other");
        apply(&plan(&l[0], &other).unwrap(), &other, &trash, Path::new("none"), "x").unwrap();
        assert!(other.join("gadgets/hat-gun.glb").is_file() && other.join("gadgets/hat-gun-icon.png").is_file());
        for u in undos.iter().rev() {
            undo(u).unwrap();
        }
        assert!(!root.join("gadgets/hat-gun.jsonc").exists() && !root.join("toppers/Tiny Hat.glb").exists());
        // a nitro look, and one whose picture was left behind
        std::fs::write(t.join("Mine.jsonc"), r##"{"flame": {"colors": ["#ff0000", "#00ff00", "#ffffff"], "picture": "P.png"}}"##).unwrap();
        let l = recognise(&[t.join("Mine.jsonc")], &Context::default());
        assert_eq!(l[0].usage, Use::Nitro { name: "Mine".into() });
        assert!(l[0].note.contains("P.png"));
        let _ = std::fs::remove_dir_all(&t);
    }

    #[test]
    fn an_own_car_has_skins_too() {
        let t = scratch("ownskin");
        let (root, f, paint) = (t.join("game"), t.join("Night Van.glb"), t.join("Night Van Flames.png"));
        std::fs::write(&f, a_box("Body", [2.0, 1.5, 5.0], &[(8, 8), (32, 16)])).unwrap();
        png(&paint, 32, 16);
        let mut car = recognise(std::slice::from_ref(&f), &Context::default()).remove(0);
        car.usage = Use::Car { name: "Night Van".into(), base: 4 };
        apply(&plan(&car, &root).unwrap(), &root, &t.join("trash"), Path::new("none"), "x").unwrap();
        list(&root);
        let n = art::car_by_name("night van").unwrap();
        assert!(n >= art::num_cars() && art::all_cars().contains(&n) && art::car_name(n) == "Night Van");
        let d = recognise(std::slice::from_ref(&paint), &Context::default()).remove(0);
        assert_eq!(d.usage, Use::Paint { car: n, skin: "Flames".into(), texture: 1 }, "the larger of its two pictures");
        apply(&plan(&d, &root).unwrap(), &root, &t.join("trash"), Path::new("none"), "x").unwrap();
        assert!(root.join("skins/Night Van/Flames/1.png").is_file());
        assert!(list(&root).iter().any(|i| i.group == Group::Skins && i.title == "Flames" && i.car == Some(n) && i.error.is_none()));
        let _ = std::fs::remove_dir_all(&t);
    }
}
