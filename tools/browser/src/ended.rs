//! Why a game this program started ended: from how its process ended and from what the game
//! itself left in its folder (src/port/runlog.c's hwvx-crashes.log), in plain words.

use std::path::Path;
use std::process::ExitStatus;
use std::time::SystemTime;

/// The game's exit code when the graphics device was taken away (port.h PORT_EXIT_DEVICE_LOST).
pub const EXIT_DEVICE_LOST: i32 = 113;

#[derive(Debug, Clone, PartialEq)]
pub enum End {
    /// it quit by itself, or was closed
    Normal,
    /// Windows reset the graphics driver, or it stopped answering: not the game's own doing
    DeviceLost,
    /// it crashed or stopped itself: what, shortly ("access violation at hwvx.exe+0x1a2b")
    Crash(String),
    /// it ended and left no word why (killed, or ended by something outside it)
    Unknown(String),
}

impl End {
    /// A short phrase for a status line.
    pub fn phrase(&self) -> String {
        match self {
            End::Normal => "ended".into(),
            End::DeviceLost => "ended: Windows reset the graphics driver".into(),
            End::Crash(what) => format!("crashed ({what})"),
            End::Unknown(how) => format!("ended ({how})"),
        }
    }
}

/// The newest entry of a hwvx-crashes.log: its first line after the header.
pub fn last_entry(text: &str) -> Option<String> {
    let at = text.rfind("====")?; // the header's closing mark
    text[at + 4..].lines().map(str::trim).find(|l| !l.is_empty()).map(str::to_string)
}

fn nt_name(code: u32) -> Option<&'static str> {
    Some(match code {
        0xC000_0005 => "access violation",
        0xC000_00FD => "stack overflow",
        0xC000_001D => "illegal instruction",
        0xC000_0094 => "division by zero",
        0xC000_0374 => "heap corruption",
        0xC000_0409 => "stack buffer overrun",
        0xC000_0006 => "a page of the program couldn't be read",
        0xC000_013A => return None, // Ctrl+C: closed
        _ if code >= 0xC000_0000 => "a fault",
        _ => return None,
    })
}

/// `status`: how the process ended, if known. `pref`: the folder the game kept its files in
/// (HWVX_PREF_DIR). `since`: when it was started (an older entry in the crash log isn't its).
pub fn classify(status: Option<ExitStatus>, pref: &Path, since: SystemTime) -> End {
    let code = status.and_then(|s| s.code());
    let log = pref.join("hwvx-crashes.log");
    let fresh = std::fs::metadata(&log).and_then(|m| m.modified()).map(|t| t >= since).unwrap_or(false);
    let entry = if fresh { std::fs::read(&log).ok().and_then(|b| last_entry(&String::from_utf8_lossy(&b))) } else { None };
    if code == Some(EXIT_DEVICE_LOST) || entry.as_deref().is_some_and(|e| e.starts_with("the graphics driver")) {
        return End::DeviceLost;
    }
    if let Some(e) = entry {
        let short = e.strip_prefix("crash: ").or_else(|| e.strip_prefix("fatal: ")).unwrap_or(&e);
        return End::Crash(short.chars().take(140).collect());
    }
    match status {
        Some(s) if s.success() => End::Normal,
        Some(s) => match code.and_then(|c| nt_name(c as u32)) {
            Some(name) => End::Crash(format!("{name}, code 0x{:08X}", code.unwrap_or(0) as u32)),
            None => End::Unknown(s.to_string()),
        },
        None => End::Unknown("no exit status".into()),
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn newest_entry_is_read() {
        let text = "\n==== 2026-12-30 02:13:18 UTC: Hot Wheels: Velocity X 0.5 (3D view), 4 s into the run, frame 240 ====\ncrash: access violation (0xC0000005) at hwvx.exe+0x1a2b3c, reading address 0x0\n  12 MB of memory\n  at hwvx.exe+0x1a2b3c\n\n==== 2026-12-30 02:18:57 UTC: Hot Wheels: Velocity X 0.5 (3D view), 300 s into the run, frame 9000 ====\nthe graphics driver was reset or stopped answering (SDL_AcquireGPUCommandBuffer: (0x887A0007)); 300 MB of memory\n";
        assert!(last_entry(text).unwrap().starts_with("the graphics driver was reset"));
        assert_eq!(last_entry("nothing here"), None);
    }

    #[test]
    fn a_fresh_entry_decides() {
        let dir = std::env::temp_dir().join(format!("hwvx-ended-{}", std::process::id()));
        std::fs::create_dir_all(&dir).unwrap();
        let before = SystemTime::now() - std::time::Duration::from_secs(5);
        assert_eq!(classify(None, &dir, before), End::Unknown("no exit status".into()));
        std::fs::write(dir.join("hwvx-crashes.log"), "\n==== when ====\ncrash: access violation (0xC0000005) at hwvx.exe+0x10\n  at hwvx.exe+0x10\n").unwrap();
        assert_eq!(classify(None, &dir, before), End::Crash("access violation (0xC0000005) at hwvx.exe+0x10".into()));
        // an entry from before this game started isn't about it
        let later = SystemTime::now() + std::time::Duration::from_secs(60);
        assert_eq!(classify(None, &dir, later), End::Unknown("no exit status".into()));
        std::fs::write(dir.join("hwvx-crashes.log"), "\n==== when ====\nthe graphics driver was reset or stopped answering (x)\n").unwrap();
        assert_eq!(classify(None, &dir, before), End::DeviceLost);
        let _ = std::fs::remove_dir_all(&dir);
    }
}
