//! A car's "setup" in mod.jsonc: where its lights, flames, trails, gadget and topper are, its wheels and what its materials
//! look like, whatever the model says (src/game/Port_CarModel.c; schemas/Mod.schema.json). The twin of tools/xdl_mod.py's
//! _setup.

use serde_json::Value;

pub const LOOKS: [&str; 6] = ["plain", "paint", "glass", "chrome", "metal", "glow"];
/// The lists of places, and how many each can have.
pub const LISTS: [(&str, usize); 4] = [("headlights", 2), ("taillights", 2), ("exhausts", 8), ("trails", 4)];
/// The lists whose places can have a fourth number, how large what is there is, and what it can be (1: as it comes).
pub const SIZED: [&str; 2] = ["exhausts", "trails"];
pub const SIZES: [f64; 2] = [0.2, 5.0];
/// The places there is one of.
pub const SPOTS: [&str; 2] = ["gadget", "topper"];
/// As far as anything is from the model's middle.
pub const FAR: f64 = 60.0;

fn place(v: &Value) -> bool {
    v.as_array().is_some_and(|a| a.len() == 3 && a.iter().all(|x| x.as_f64().is_some_and(|x| x.abs() <= FAR)))
}

/// A place with a size, maybe.
fn sized(v: &Value) -> bool {
    match v.as_array() {
        Some(a) if a.len() == 4 => place(&Value::Array(a[..3].to_vec())) && a[3].as_f64().is_some_and(|n| (SIZES[0]..=SIZES[1]).contains(&n)),
        _ => place(v),
    }
}

/// Is there a size in it (edition 34 of the game)?
pub fn has_sizes(setup: &Value) -> bool {
    SIZED.iter().any(|k| setup[k].as_array().into_iter().flatten().any(|p| p.as_array().is_some_and(|a| a.len() > 3)))
}

fn hex(v: &Value, n: usize) -> bool {
    v.as_str().is_some_and(|s| s.len() == n && s.bytes().all(|b| b.is_ascii_hexdigit()))
}

/// What is wrong with it: (member, what).
pub fn problems(v: &Value) -> Vec<(String, String)> {
    let mut out: Vec<(String, String)> = vec![];
    let mut bad = |k: String, s: &str| out.push((k, s.to_string()));
    let Some(o) = v.as_object() else {
        bad(String::new(), "isn't an object");
        return out;
    };
    for (k, x) in o {
        if let Some((_, most)) = LISTS.iter().find(|l| l.0 == k) {
            let with = SIZED.contains(&k.as_str());
            if !x.as_array().is_some_and(|a| a.len() <= *most && a.iter().all(if with { sized } else { place })) {
                bad(k.clone(), &format!("a list of up to {most} places, [left, up, forward] each{}", if with { ", and maybe a size, 0.2 to 5" } else { "" }));
            }
        } else if SPOTS.contains(&k.as_str()) {
            if !place(x) {
                bad(k.clone(), "a place, [left, up, forward]");
            }
        } else if k == "wheels" {
            let Some(ends) = x.as_object() else {
                bad(k.clone(), "isn't an object");
                continue;
            };
            for (end, w) in ends {
                let at = format!("wheels.{end}");
                if !["front", "rear"].contains(&end.as_str()) || !w.is_object() {
                    bad(at, "front and rear, an object each");
                    continue;
                }
                for (f, n) in w.as_object().into_iter().flatten() {
                    let ok = match f.as_str() {
                        "move" => place(n),
                        "size" | "wide" => n.as_f64().is_some_and(|n| (0.2..=5.0).contains(&n)),
                        _ => false,
                    };
                    if !ok {
                        bad(format!("{at}.{f}"), "\"move\" [out, up, forward], \"size\" and \"wide\", 0.2 to 5");
                    }
                }
            }
        } else if k == "materials" {
            let Some(all) = x.as_object() else {
                bad(k.clone(), "isn't an object");
                continue;
            };
            for (name, m) in all {
                let at = format!("materials.{name}");
                let Some(m) = m.as_object() else {
                    bad(at, "isn't an object");
                    continue;
                };
                for (f, v) in m {
                    let ok = match f.as_str() {
                        "look" => v.as_str().is_some_and(|s| LOOKS.contains(&s)),
                        "shine" => hex(v, 8),
                        "color" => hex(v, 6),
                        _ => false,
                    };
                    if !ok {
                        bad(format!("{at}.{f}"), "\"look\" (plain, paint, glass, chrome, metal, glow), \"shine\" (RRGGBBAA), \"color\" (RRGGBB)");
                    }
                }
            }
        } else {
            bad(k.clone(), "isn't a member of a setup");
        }
    }
    out
}

#[cfg(test)]
mod tests {
    use super::*;
    use serde_json::json;

    #[test]
    fn what_a_setup_can_say() {
        let good = json!({
            "headlights": [[3.5, -0.6, 9.0]], "taillights": [], "exhausts": [[1, 2, -6, 1.5], [-1, 2, -6]], "trails": [[3, 1, -6, 2]],
            "gadget": [0, 2.5, 0.5], "topper": [0, 2.5, 0],
            "wheels": {"rear": {"move": [0.5, 0, 0], "size": 1.2, "wide": 0.8}, "front": {}},
            "materials": {"Metal windows": {"look": "chrome", "shine": "E4E4E41C", "color": "FF4040"}}
        });
        assert!(problems(&good).is_empty(), "{:?}", problems(&good));
        assert!(has_sizes(&good) && !has_sizes(&json!({"trails": [[1, 2, 3]], "gadget": [0, 2, 1]})));
        for bad in [
            json!([]),
            json!({"headlights": [[1, 2]]}),
            json!({"headlights": [[1, 2, 3], [1, 2, 3], [1, 2, 3]]}),
            json!({"trails": [[1, 2, 300]]}),
            json!({"trails": [[1, 2, 3, 9]]}),
            json!({"headlights": [[1, 2, 3, 1]]}),
            json!({"gadget": [1, 2, 3, 1]}),
            json!({"gadget": [[1, 2, 3]]}),
            json!({"wheels": {"left": {}}}),
            json!({"wheels": {"rear": {"size": 9}}}),
            json!({"materials": {"Paint": {"look": "shiny"}}}),
            json!({"materials": {"Paint": {"shine": "xyz"}}}),
            json!({"doors": 4}),
        ] {
            assert_eq!(problems(&bad).len(), 1, "{bad}");
        }
    }
}
