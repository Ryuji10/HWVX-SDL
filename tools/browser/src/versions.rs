//! Do the editor and the game belong together? Both count what the game understands of what the editor writes, its
//! edition (src/port/versions.h, where the notes the two leave each other are told, too). The game the editor runs says
//! its own as it starts; the one the player plays leaves a note in its folder.

use serde_json::{Value, json};
use std::path::Path;

/// What this editor writes is for this edition of the game, or a newer one.
pub const EDITION: u64 = 34;
/// The game's version that has it, in words.
pub const GAME: &str = "0.5-tix34";
pub const EDITOR: &str = env!("CARGO_PKG_VERSION");

#[derive(Clone, PartialEq, Debug)]
pub enum Side {
    /// the game is the older one
    Game,
    /// the editor is
    Editor,
}

#[derive(Clone, PartialEq, Debug)]
pub struct Mismatch {
    pub side: Side,
    /// in a line, and more about it
    pub title: String,
    pub more: String,
}

fn of(edition: Option<u64>, version: Option<&str>, which: &str, place: &str) -> Option<Mismatch> {
    let name = version.map_or("an older one, before 0.5-tix31".to_string(), |v| format!("version {v}"));
    let at = if place.is_empty() { String::new() } else { format!(" ({place})") };
    match edition {
        Some(e) if e == EDITION => None,
        Some(e) if e > EDITION => Some(Mismatch {
            side: Side::Editor,
            title: "This editor is older than your game".into(),
            more: format!("{which}{at} is {name}; this editor is {EDITOR}. It can't show or change what the newer game can do, and could leave some of it out when it saves. Get the newest download, and unzip all of it."),
        }),
        _ => Some(Mismatch {
            side: Side::Game,
            title: "Your game is older than this editor".into(),
            more: format!("{which}{at} is {name}; this editor ({EDITOR}) makes things for {GAME} or newer. Some of what you make won't be there when you play. Get the newest download, and unzip all of it, not only the editor."),
        }),
    }
}

/// The game beside the editor, by what it said as it started.
pub fn beside(hello: &Value) -> Option<Mismatch> {
    if hello.is_null() {
        return None; // (not started yet)
    }
    of(hello["edition"].as_u64(), hello["version"].as_str(), "The game beside the editor", "")
}

/// The game last played, by the note it left in its folder. None as well when there is no note: a game from before
/// there were any, or one not played yet.
pub fn played(folder: &Path) -> Option<Mismatch> {
    let v: Value = serde_json::from_str(&std::fs::read_to_string(folder.join("played-with.json")).ok()?).ok()?;
    of(Some(v["edition"].as_u64()?), v["game"].as_str(), "The game you last played", v["program"].as_str().unwrap_or(""))
}

/// The editor's own note for the game: only when something of the player's is made with it.
pub fn note(folder: &Path) {
    let f = folder.join("edited-with.json");
    let v = json!({"editor": EDITOR, "edition": EDITION});
    if folder.is_dir() && std::fs::read_to_string(&f).ok().and_then(|t| serde_json::from_str::<Value>(&t).ok()).as_ref() != Some(&v) {
        let _ = std::fs::write(f, format!("{v}\n"));
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn the_same_number_on_both_sides() {
        let h = include_str!("../../../src/port/versions.h");
        let n: u64 = h.split("#define PORT_EDITION ").nth(1).unwrap().split_whitespace().next().unwrap().parse().unwrap();
        assert_eq!(n, EDITION);
        assert!(GAME.ends_with(&format!("tix{EDITION}")));
    }

    #[test]
    fn older_newer_and_right() {
        assert_eq!(beside(&Value::Null), None);
        assert_eq!(beside(&json!({"edition": EDITION, "version": GAME})), None);
        assert_eq!(beside(&json!({"app": "HWVX-SDL viewer"})).unwrap().side, Side::Game);
        assert_eq!(beside(&json!({"edition": EDITION - 1, "version": "0.5-tix27"})).unwrap().side, Side::Game);
        let m = beside(&json!({"edition": EDITION + 2, "version": "0.6"})).unwrap();
        assert!(m.side == Side::Editor && m.more.contains("version 0.6"));
        let d = std::env::temp_dir().join(format!("hwvx-versions-{}", std::process::id()));
        std::fs::create_dir_all(&d).unwrap();
        assert_eq!(played(&d), None);
        std::fs::write(d.join("played-with.json"), r#"{"game": "0.5-tix9", "edition": 9, "program": "C:\\Old\\"}"#).unwrap();
        assert!(played(&d).unwrap().more.contains(r"C:\Old\"));
        note(&d);
        assert!(std::fs::read_to_string(d.join("edited-with.json")).unwrap().contains(EDITOR));
        let _ = std::fs::remove_dir_all(d);
    }
}
