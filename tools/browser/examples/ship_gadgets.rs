//! The gadgets that come with the game (assets/gadgets) out of their models: `cargo run --release --example ship_gadgets
//! MODELS_DIR OUT_DIR` (tools/blender/gadgets.py makes the models).
use hwvx_browser::gadget;
use serde_json::json;
use std::path::Path;

fn main() {
    let a: Vec<String> = std::env::args().skip(1).collect();
    let (from, to) = (Path::new(&a[0]), Path::new(&a[1]));
    for (key, name, kind) in [("minigun", "Buzzsaw Minigun", "minigun"), ("rockets", "Comet Launcher", "rockets"), ("mortar", "Hopper Mortar", "mortar"), ("mine-layer", "Mine Layer", "mines"), ("pulse", "Pulse Blaster", "blaster")] {
        let glb = std::fs::read(from.join(format!("{key}.glb"))).unwrap();
        std::fs::write(to.join(format!("{key}.glb")), &glb).unwrap();
        let mut d = gadget::new_doc(name, key, kind, &glb).unwrap();
        d["scale"] = json!((gadget::METRE * 1.2 * 100.0).round() / 100.0);
        d["place"] = json!([0, 0, 0]); // (they are modelled about where they turn)
        gadget::save(&to.join(format!("{key}.jsonc")), &d).unwrap();
        println!("{key}");
    }
}
