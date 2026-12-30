//! The game's pickups by number, under the names the game's own data gives them (each pack of
//! HW_Items holds an ItemRecord whose first name string is the one here; the same 48 packs on
//! GameCube, PC and PS2: docs/plans/pickups-and-briefings.md). A level's item is one of them by
//! its `id`; a number not here is a pickup a mod adds.
//!
//! What a pickup does is its record's type (CarA_ProcessItemPickup): 1, 2, 3, 6 a gadget into the
//! car's rack; 7 carried on the car; 10 nothing by itself (rules react to it); 11 stunt points.
//! `placed` is whether any of the game's own 51 levels has one (tallied from the PC release's
//! worlds: the ones that have none were left in the data unused).

#[derive(Clone, Copy, Debug, PartialEq, Eq, PartialOrd, Ord)]
pub enum Group {
    Gadget,
    Carried,
    Collectible,
    Clock,
    Points,
    Other,
}

impl Group {
    pub const ALL: [Group; 6] = [Group::Gadget, Group::Carried, Group::Collectible, Group::Clock, Group::Points, Group::Other];

    pub fn title(self) -> &'static str {
        match self {
            Group::Gadget => "Gadgets",
            Group::Carried => "Things to carry",
            Group::Collectible => "Gears and keys",
            Group::Clock => "Clocks",
            Group::Points => "Bonus points",
            Group::Other => "Others",
        }
    }

    /// What every pickup of the group does when a car drives through it.
    pub fn does(self) -> &'static str {
        match self {
            Group::Gadget => "goes into the car's gadget rack",
            Group::Carried => "rides on the car that takes it, for a rule to ask for somewhere",
            Group::Collectible | Group::Clock => "does nothing by itself: a rule decides what taking it means",
            Group::Points => "stunt points, turbo time, and full ammo for the gadgets held",
            Group::Other => "",
        }
    }
}

pub struct Item {
    pub id: u32,
    pub name: &'static str,
    pub group: Group,
    /// what tells it from its namesakes, or what it is: "red", "600 points"
    pub note: &'static str,
    pub placed: bool,
}

const fn item(id: u32, name: &'static str, group: Group, note: &'static str, placed: bool) -> Item {
    Item { id, name, group, note, placed }
}

use Group::*;

pub const ITEMS: [Item; 48] = [
    item(0, "Ripper Wheels", Gadget, "", true),
    item(1, "Armor Repair", Gadget, "mends the car", true),
    item(2, "Oil Drum", Gadget, "", true),
    item(3, "Laser Cannon", Gadget, "", true),
    item(4, "Sonic Boom", Gadget, "", true),
    item(5, "Atom Blaster", Gadget, "", true),
    item(6, "Freon Bomb", Gadget, "", true),
    item(7, "Energy Shield", Gadget, "", true),
    item(8, "Jet Boosters", Gadget, "", true),
    item(9, "Super Zapper", Gadget, "", true),
    item(10, "Magnet Mine", Gadget, "", true),
    item(11, "Doom Disks", Gadget, "", true),
    item(16, "Money Bag", Carried, "a briefcase", true),
    item(17, "Nuclear Power Cell", Carried, "a crate", true),
    item(19, "Gear", Collectible, "blue", false),
    item(20, "Gear", Collectible, "bronze", false),
    item(21, "Gear", Collectible, "red, Joyride's", true),
    item(22, "Gear", Collectible, "green, the challenges'", true),
    item(23, "Gear", Collectible, "gold", false),
    item(24, "Carried thing", Carried, "nothing to see", false),
    item(50, "Unnamed gadget", Other, "nothing to see", true),
    item(51, "Time Bomb", Carried, "", true),
    item(52, "Bonus Key", Collectible, "blue", true),
    item(53, "Bonus Key", Collectible, "gold, Joyride's", true),
    item(54, "Bonus Key", Collectible, "green", true),
    item(55, "Bonus Key", Collectible, "red", false),
    item(56, "Bonus Key", Collectible, "silver", false),
    item(57, "Bonus Points", Points, "600, gold", true),
    item(58, "Bonus Points", Points, "700, green", true),
    item(59, "Bonus Points", Points, "200, silver", true),
    item(60, "Bonus Points", Points, "400, blue", true),
    item(61, "Bonus Points", Points, "100", true),
    item(62, "Bonus Points", Points, "500, white", true),
    item(63, "Bonus Points", Points, "300, light blue", true),
    item(64, "Bonus Points", Points, "800, red", true),
    item(65, "Data Disk", Carried, "", true),
    item(68, "Temporal Transmission", Carried, "", true),
    item(69, "Volcanic Gas Collector", Carried, "", true),
    item(70, "Time Bonus", Clock, "a dark stopwatch", true),
    item(71, "Map Fragment", Collectible, "nothing to see", true),
    item(72, "Map Fragment", Collectible, "nothing to see", false),
    item(73, "Map Fragment", Collectible, "nothing to see", false),
    item(74, "Map Fragment", Collectible, "nothing to see", false),
    item(75, "Bombs Away", Gadget, "a crate", false),
    item(76, "Time Penalty", Clock, "a red stopwatch", true),
    item(77, "Quantum Annihilator", Gadget, "", true),
    item(78, "Bombs Away", Gadget, "nothing to see", false),
    item(79, "Velocity X-mas Tree", Points, "1000, a tree", false),
];

pub fn by_id(id: i64) -> Option<&'static Item> {
    ITEMS.iter().find(|i| i.id as i64 == id)
}

/// "Laser Cannon", "Gear (red, Joyride's)", or "Pickup 90" for one a mod adds.
pub fn label(id: i64) -> String {
    match by_id(id) {
        Some(i) if i.note.is_empty() || i.group == Group::Gadget && i.placed => i.name.to_string(),
        Some(i) => format!("{} ({})", i.name, i.note),
        None if id == 0xFFFF => "A random gadget".into(),
        None => format!("Pickup {id}"),
    }
}

/// A group's pickups by name (then by number: the namesakes in a steady order).
pub fn of(group: Group) -> Vec<&'static Item> {
    let mut v: Vec<&Item> = ITEMS.iter().filter(|i| i.group == group).collect();
    v.sort_by(|a, b| a.name.cmp(b.name).then(a.id.cmp(&b.id)));
    v
}

/// A name for a level's record of this pickup: "laser_cannon", "time_bonus" ("item" for one unknown).
pub fn stem(id: i64) -> String {
    match by_id(id) {
        Some(i) => {
            let s: String = i.name.to_lowercase().chars().map(|c| if c.is_ascii_alphanumeric() { c } else { '_' }).collect();
            s.split('_').filter(|w| !w.is_empty()).collect::<Vec<_>>().join("_")
        }
        None => "item".into(),
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn every_pickup_once_and_named() {
        let mut ids: Vec<u32> = ITEMS.iter().map(|i| i.id).collect();
        ids.dedup();
        assert_eq!(ids.len(), 48);
        assert!(ids.windows(2).all(|w| w[0] < w[1]));
        assert_eq!(label(3), "Laser Cannon");
        assert_eq!(label(21), "Gear (red, Joyride's)");
        assert_eq!(label(75), "Bombs Away (a crate)");
        assert_eq!(label(90), "Pickup 90");
        assert_eq!(stem(77), "quantum_annihilator");
        assert_eq!(stem(79), "velocity_x_mas_tree");
        assert_eq!(stem(1234), "item");
    }

    #[test]
    fn groups_are_by_name() {
        let g: Vec<&str> = of(Group::Gadget).iter().map(|i| i.name).collect();
        assert_eq!(&g[..3], ["Armor Repair", "Atom Blaster", "Bombs Away"]);
        assert_eq!(of(Group::Clock).len(), 2);
        // the namesakes side by side, by number
        let k: Vec<u32> = of(Group::Collectible).iter().filter(|i| i.name == "Bonus Key").map(|i| i.id).collect();
        assert_eq!(k, [52, 53, 54, 55, 56]);
    }
}
