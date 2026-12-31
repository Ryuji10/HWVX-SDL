//! Gadgets made from a model (gadgets/ of the game's folder; src/game/Port_Gadgets.c reads them): a <name>.jsonc that says
//! what it does, the .glb beside it, its picture for the gadget select and its shape for the HUD. The kinds a new one can
//! be are assets/gadget_kinds.jsonc's: from there on it is numbers to change.

use crate::art::Image;
use crate::carpic;
use serde_json::{Value, json};
use std::path::{Path, PathBuf};
use std::sync::OnceLock;

pub const GADGETS: &str = "gadgets";
/// The game's units in a metre (src/game/include/Port_Pieces.h): a car is 2 m wide.
pub const METRE: f64 = 4.25;
/// What it can fire of the game's own (assets/gadgets/fx/shots.glb), and what that is called.
pub const SHOTS: [(&str, &str); 7] = [("pellet", "Pellet"), ("bolt", "Bolt of light"), ("ball", "Ball of light"), ("rocket", "Rocket"), ("grenade", "Grenade"), ("mine", "Mine"), ("saw", "Saw blade")];
/// The sounds it can make of the game's own, and what they are called.
pub const SOUNDS: [(&str, &str); 7] = [
    ("fx/rapid.wav", "Rapid"),
    ("fx/blaster.wav", "Blaster"),
    ("scattergun-fire.wav", "Shotgun"),
    ("fx/launch.wav", "Launch"),
    ("fx/thump.wav", "Thump"),
    ("fx/drop.wav", "Drop"),
    ("fx/boom.wav", "Boom"),
];

#[derive(Clone)]
pub struct Kind {
    pub key: String,
    pub label: String,
    pub about: String,
    pub doc: Value,
}

pub fn kinds() -> &'static [Kind] {
    static K: OnceLock<Vec<Kind>> = OnceLock::new();
    K.get_or_init(|| {
        let v = xdlrs::jsonc::loads(include_str!("../assets/gadget_kinds.jsonc")).unwrap_or_default();
        let s = |x: &Value| x.as_str().unwrap_or("").to_string();
        v.as_object().into_iter().flatten().map(|(k, x)| Kind { key: k.clone(), label: s(&x["label"]), about: s(&x["about"]), doc: x["doc"].clone() }).collect()
    })
}

pub fn kind(key: &str) -> Option<&'static Kind> {
    kinds().iter().find(|k| k.key == key)
}

fn round(x: f64, to: f64) -> f64 {
    (x * to).round() / to
}

/// The sounds of a gadget that fires with `file`: each shot of a burst, out of the roof and back.
pub fn sounds(file: &str, burst: (i64, f64)) -> Value {
    let quick = burst.0 > 1;
    let mut l: Vec<Value> = (0..burst.0.clamp(1, 10)).map(|i| json!({"clip": "fire", "at": round(i as f64 * burst.1, 1000.0), "file": file, "volume": if quick { 0.65 } else { 0.9 }, "far": 700})).collect();
    l.push(json!({"clip": "equip", "at": 0, "file": "fx/out.wav", "volume": 0.55, "far": 300}));
    l.push(json!({"clip": "stow", "at": 0, "file": "fx/in.wav", "volume": 0.5, "far": 300}));
    Value::Array(l)
}

/// How many times it fires each time, and how long between.
pub fn burst(doc: &Value) -> (i64, f64) {
    let b = &doc["fire"]["burst"];
    (b[0].as_f64().unwrap_or(1.0).round().clamp(1.0, 10.0) as i64, b[1].as_f64().unwrap_or(0.1).clamp(0.03, 2.0))
}

/// What `doc` does becomes what the kind does; its name, model, size and place stay.
pub fn become_kind(doc: &mut Value, key: &str) {
    let Some(k) = kind(key) else { return };
    let Some(o) = doc.as_object_mut() else { return };
    for f in ["shots", "max_shots", "reload", "kick", "fire", "hit_sound", "rivals", "shell", "aim"] {
        o.remove(f);
        if let Some(v) = k.doc.get(f) {
            o.insert(f.into(), v.clone());
        }
    }
    o.insert("kind".into(), json!(key));
    let b = burst(doc);
    doc["sounds"] = sounds(k.doc["sound"].as_str().unwrap_or("fx/blaster.wav"), b);
}

/// The size it is drawn at and where, so that it sits on the roof: its middle over the middle, its foot on it. A model
/// of a gadget's size (Blender's metres) keeps it; any other is made one.
pub fn seat(glb: &[u8]) -> Option<(f64, [f64; 3])> {
    let (lo, hi) = carpic::bounds(glb)?;
    let most = (0..3).map(|i| (hi[i] - lo[i]) as f64).fold(0.0, f64::max);
    if most <= 1e-6 {
        return None;
    }
    let scale = if (0.35..2.6).contains(&most) { METRE } else { 1.3 * METRE / most };
    let mid = |i: usize| (lo[i] + hi[i]) as f64 / 2.0;
    Some((round(scale, 1000.0), [round(-mid(0) * scale, 100.0), round(-(lo[1] as f64) * scale, 100.0), round(-mid(2) * scale, 100.0)]))
}

/// A new one's file: `key` is what its files are called.
pub fn new_doc(name: &str, key: &str, what: &str, glb: &[u8]) -> Option<Value> {
    let (scale, place) = seat(glb)?;
    let mut d = json!({"format_version": 1, "name": name, "kind": what, "model": format!("{key}.glb"), "icon": format!("{key}-icon.png"), "picture": format!("{key}.png"), "scale": scale, "turn": 0, "place": place});
    become_kind(&mut d, what);
    Some(d)
}

/// What a name is as a file: small letters, digits and dashes.
pub fn key_of(name: &str) -> String {
    let mut s = String::new();
    for c in name.chars() {
        if c.is_ascii_alphanumeric() {
            s.push(c.to_ascii_lowercase());
        } else if !s.ends_with('-') && !s.is_empty() {
            s.push('-');
        }
    }
    let s = s.trim_end_matches('-');
    if s.is_empty() { "gadget".into() } else { s.chars().take(36).collect() }
}

/// Its picture on the roof of a car, as the file has it put there.
pub fn on_a_roof(glb: &[u8], doc: &Value, w: usize, h: usize) -> Option<Image> {
    let n = |v: &Value, o: f64| v.as_f64().unwrap_or(o) as f32;
    let k = METRE as f32;
    let p = &doc["place"];
    carpic::draw_on_roof(glb, n(&doc["scale"], 1.0) / k, n(&doc["turn"], 0.0), [n(&p[0], 0.0) / k, n(&p[1], 0.0) / k, n(&p[2], 0.0) / k], w, h)
}

/// What the HUD shows of it: its shape in the HUD's yellow, darker where it is, on nothing.
pub fn icon(glb: &[u8], turn: f32) -> Option<Image> {
    let mut i = carpic::draw_turned(glb, 60, 60, 62.0 - turn, 16.0)?;
    let light = |p: &[u8]| (p[0] as f32 * 0.3 + p[1] as f32 * 0.55 + p[2] as f32 * 0.15) / 255.0;
    let mut l: Vec<f32> = i.rgba.chunks_exact(4).filter(|p| p[3] > 128).map(light).collect();
    l.sort_by(f32::total_cmp);
    let (dark, bright) = (l.get(l.len() / 12).copied().unwrap_or(0.0), l.get(l.len() * 11 / 12).copied().unwrap_or(1.0));
    let mut rgba = vec![0u8; 64 * 64 * 4];
    for y in 0..60 {
        for x in 0..60 {
            let p = &mut i.rgba[(y * 60 + x) * 4..][..4];
            let v = ((light(p) - dark) / (bright - dark).max(0.05)).clamp(0.0, 1.0);
            let o = ((y + 2) * 64 + x + 2) * 4;
            rgba[o..o + 3].copy_from_slice(&[255, 170, 38]); // (as the game's are)
            rgba[o + 3] = (p[3] as f32 * (0.30 + 0.70 * v)) as u8;
        }
    }
    Some(Image { w: 64, h: 64, rgba })
}

/// The names of a model's own objects that could be fired, and the point shots leave from, if one is called that.
pub fn objects(glb: &[u8]) -> Vec<String> {
    let n = glb.get(12..16).map_or(0, |x| u32::from_le_bytes(x.try_into().unwrap()) as usize);
    let v: Value = glb.get(20..20usize.saturating_add(n)).and_then(|j| serde_json::from_slice(j).ok()).unwrap_or_default();
    v["nodes"].as_array().into_iter().flatten().filter_map(|n| n["name"].as_str()).map(str::to_string).collect()
}

/// Has the model a clip of its own for firing? (Then that says how long a shot takes.)
pub fn own_clip(glb: &[u8]) -> bool {
    let n = glb.get(12..16).map_or(0, |x| u32::from_le_bytes(x.try_into().unwrap()) as usize);
    let v: Value = glb.get(20..20usize.saturating_add(n)).and_then(|j| serde_json::from_slice(j).ok()).unwrap_or_default();
    v["animations"].as_array().into_iter().flatten().any(|a| a["name"].as_str().is_some_and(|n| n.eq_ignore_ascii_case("fire")))
}

/// Its file, and its pictures beside it, drawn again.
pub fn save(file: &Path, doc: &Value) -> Result<(), String> {
    let dir = file.parent().unwrap_or(Path::new("."));
    std::fs::create_dir_all(dir).map_err(|e| format!("{}: {e}", dir.display()))?;
    let model = dir.join(doc["model"].as_str().unwrap_or(""));
    let glb = std::fs::read(&model).map_err(|e| format!("{}: {e}", model.display()))?;
    let turn = doc["turn"].as_f64().unwrap_or(0.0) as f32;
    for (k, img) in [("icon", icon(&glb, turn)), ("picture", carpic::draw_turned(&glb, 256, 256, 32.0 - turn, 18.0))] {
        // (only the ones the editor made: a picture of the player's own stays)
        let own = file.file_stem().map(|s| s.to_string_lossy().into_owned()).unwrap_or_default();
        if let (Some(i), Some(f)) = (img, doc[k].as_str())
            && (f == format!("{own}-icon.png") || f == format!("{own}.png"))
        {
            crate::media::write_png(&dir.join(f), i.w as u32, i.h as u32, &i.rgba)?;
        }
    }
    let text = xdlrs::jsonc_edit::new_text(doc, "A gadget made with HWVX Editor. What each line does: src/game/Port_Gadgets.c in the port's source.");
    std::fs::write(file, text).map_err(|e| format!("{}: {e}", file.display()))
}

/// The gadgets in a folder: their file's name, their own name, the file.
pub fn list(dir: &Path) -> Vec<(String, String, PathBuf)> {
    let mut l: Vec<(String, String, PathBuf)> = std::fs::read_dir(dir)
        .into_iter()
        .flatten()
        .flatten()
        .map(|e| e.path())
        .filter(|p| p.extension().is_some_and(|e| e.eq_ignore_ascii_case("jsonc")))
        .map(|p| {
            let key = p.file_stem().unwrap_or_default().to_string_lossy().into_owned();
            let v = std::fs::read_to_string(&p).ok().and_then(|t| xdlrs::jsonc::loads(&t).ok()).unwrap_or_default();
            (key.clone(), v["name"].as_str().map_or(key, str::to_string), p)
        })
        .collect();
    l.sort_by_key(|x| x.1.to_lowercase());
    l
}

/// Those that come with the game (assets/gadgets, src/game/Port_Gadgets.c).
pub const SHIPPED: [(&str, &str); 6] = [
    ("scattergun", "Scattergun"),
    ("minigun", "Buzzsaw Minigun"),
    ("rockets", "Comet Launcher"),
    ("mortar", "Hopper Mortar"),
    ("mine-layer", "Mine Layer"),
    ("pulse", "Pulse Blaster"),
];

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn kinds_are_whole() {
        assert_eq!(kinds().len(), 6);
        for k in kinds() {
            assert!(!k.label.is_empty() && !k.about.is_empty(), "{}", k.key);
            assert!(SHOTS.iter().any(|s| k.doc["fire"]["model"] == s.0), "{}", k.key);
            assert!(SOUNDS.iter().any(|s| k.doc["sound"] == s.0), "{}", k.key);
            for f in ["shots", "max_shots", "reload", "kick", "hit_sound", "rivals"] {
                assert!(!k.doc[f].is_null(), "{}: {f}", k.key);
            }
        }
    }

    #[test]
    fn a_kind_into_another() {
        let mut d = json!({"name": "X", "scale": 3, "model": "x.glb"});
        become_kind(&mut d, "minigun");
        assert_eq!(d["sounds"].as_array().unwrap().len(), 8);
        become_kind(&mut d, "mines");
        assert_eq!((d["fire"]["back"].clone(), d["scale"].clone(), d["sounds"].as_array().unwrap().len()), (json!(true), json!(3), 3));
        assert_eq!(key_of("Big  Red: Gun!"), "big-red-gun");
        assert_eq!(key_of("!!!"), "gadget");
    }

    #[test]
    fn those_that_ship() {
        let dir = Path::new(env!("CARGO_MANIFEST_DIR")).join("../../assets/gadgets");
        let l: Vec<(String, String)> = list(&dir).into_iter().map(|x| (x.0, x.1)).collect();
        assert_eq!(l.len(), SHIPPED.len());
        for (k, n) in SHIPPED {
            assert!(l.contains(&(k.into(), n.into())), "{k}: {l:?}");
        }
    }
}
