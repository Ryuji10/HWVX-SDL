//! The way the player drove in the last test drive (the game writes it down: src/game/Port_Rivals.c
//! Port_RouteRecord, HWVX_RECORD_ROUTE), made into a route for the rivals of a level: few points,
//! where the way bends, and closed when it came round again.

use std::path::{Path, PathBuf};

/// The file the game writes to, in the test drive's folder.
pub fn file(scratch: &Path) -> PathBuf {
    scratch.join("driven.txt")
}

#[derive(Clone, Debug, Default, PartialEq)]
pub struct Driven {
    /// each piece driven without being put somewhere else: x, y, z, and the seconds since it began
    pub pieces: Vec<Vec<([f64; 3], f64)>>,
    /// the times the level was won in, in seconds
    pub won: Vec<f64>,
}

/// A route as made of it.
#[derive(Clone, Debug, PartialEq)]
pub struct Way {
    pub points: Vec<[f64; 3]>,
    pub closed: bool,
    /// feet, and the seconds it took
    pub length: f64,
    pub seconds: f64,
}

/// A piece shorter than this is no way (feet).
const LEAST: f64 = 200.0;
/// The shortest lap (feet): less is a turn on the spot.
const LAP: f64 = 900.0;
/// The most points a route is made of: few enough to edit by hand.
const MOST: usize = 160;

fn flat(a: [f64; 3], b: [f64; 3]) -> f64 {
    (a[0] - b[0]).hypot(a[2] - b[2])
}

fn length(p: &[[f64; 3]]) -> f64 {
    p.windows(2).map(|w| flat(w[0], w[1])).sum()
}

/// How far q is from the line a..b.
fn off(q: [f64; 3], a: [f64; 3], b: [f64; 3]) -> f64 {
    let d: [f64; 3] = std::array::from_fn(|k| b[k] - a[k]);
    let l = d.iter().map(|x| x * x).sum::<f64>();
    let t = if l > 0.0 { ((0..3).map(|k| (q[k] - a[k]) * d[k]).sum::<f64>() / l).clamp(0.0, 1.0) } else { 0.0 };
    (0..3).map(|k| (q[k] - a[k] - d[k] * t).powi(2)).sum::<f64>().sqrt()
}

/// The points that matter: nothing left out is further than `tol` from the line through them (Douglas and Peucker).
fn few(p: &[[f64; 3]], tol: f64) -> Vec<[f64; 3]> {
    let mut keep = vec![false; p.len()];
    let mut todo = vec![(0usize, p.len() - 1)];
    keep[0] = true;
    keep[p.len() - 1] = true;
    while let Some((a, b)) = todo.pop() {
        let far = (a + 1..b).map(|i| (i, off(p[i], p[a], p[b]))).max_by(|x, y| x.1.total_cmp(&y.1));
        if let Some((i, d)) = far
            && d > tol
        {
            keep[i] = true;
            todo.extend([(a, i), (i, b)]);
        }
    }
    p.iter().zip(&keep).filter(|(_, k)| **k).map(|(q, _)| *q).collect()
}

/// No stretch longer than `most`: a rival looks for the nearest point of road, so it wants one now and then.
fn split(p: &[[f64; 3]], most: f64) -> Vec<[f64; 3]> {
    let mut out = vec![p[0]];
    for w in p.windows(2) {
        let n = (flat(w[0], w[1]) / most).ceil().max(1.0) as usize;
        out.extend((1..=n).map(|i| std::array::from_fn(|k| w[0][k] + (w[1][k] - w[0][k]) * i as f64 / n as f64)));
    }
    out
}

impl Driven {
    pub fn parse(text: &str) -> Driven {
        let mut d = Driven::default();
        for l in text.lines() {
            let mut w = l.split_whitespace();
            match w.next() {
                Some("new") => d.pieces.push(vec![]),
                Some("won") => d.won.extend(w.next().and_then(|x| x.parse::<f64>().ok()).map(|ms| ms / 1000.0)),
                Some("p") => {
                    let n: Vec<f64> = w.filter_map(|x| x.parse().ok()).filter(|x: &f64| x.is_finite()).collect();
                    if n.len() == 5 {
                        if d.pieces.is_empty() {
                            d.pieces.push(vec![]);
                        }
                        d.pieces.last_mut().unwrap().push(([n[0], n[1], n[2]], n[4] / 1000.0));
                    }
                }
                _ => {}
            }
        }
        d.pieces.retain(|p| p.len() > 1);
        d
    }

    /// The last test drive's, None: there was none yet (or it was not driven).
    pub fn last(scratch: &Path) -> Option<Driven> {
        std::fs::read_to_string(file(scratch)).ok().map(|t| Driven::parse(&t)).filter(|d| !d.pieces.is_empty())
    }

    /// The longest way driven at a stretch, as a route. Closed when it came round again: the first
    /// lap of it, wherever that began. None: hardly anything was driven.
    pub fn way(&self) -> Option<Way> {
        let flat_len = |p: &Vec<([f64; 3], f64)>| length(&p.iter().map(|q| q.0).collect::<Vec<_>>());
        let piece = self.pieces.iter().max_by(|a, b| flat_len(a).total_cmp(&flat_len(b)))?;
        let mut p: Vec<[f64; 3]> = piece.iter().map(|q| q.0).collect();
        // (the first is the start, still in the air above the road)
        if p.len() > 2 {
            p[0][1] = p[1][1];
        }
        if length(&p) < LEAST {
            return None;
        }
        // back where it passed before, going the same way (not only across it): from there to there is a lap, and what
        // was driven to get to it, or after it, isn't of the course
        let gone: Vec<f64> = std::iter::once(0.0)
            .chain(p.windows(2).scan(0.0, |s, w| {
                *s += flat(w[0], w[1]);
                Some(*s)
            }))
            .collect();
        let heading = |i: usize| {
            let (a, b) = (p[i.saturating_sub(1)], p[(i + 1).min(p.len() - 1)]);
            let l = flat(a, b).max(0.01);
            [(b[0] - a[0]) / l, (b[2] - a[2]) / l]
        };
        let mut end: Option<(usize, usize, f64)> = None;
        for i in 1..p.len() {
            if end.is_some_and(|e| i > e.1 + 4) {
                break;
            }
            let h = heading(i);
            for j in (0..i).take_while(|&j| gone[i] - gone[j] >= LAP) {
                let d = off(p[i], p[j], p[j]);
                let k = heading(j);
                if d < 45.0 && h[0] * k[0] + h[1] * k[1] > 0.6 && end.is_none_or(|e| d < e.2) {
                    end = Some((j, i, d));
                }
            }
        }
        let closed = end.is_some();
        let (from, to) = end.map_or((0, p.len() - 1), |e| (e.0, e.1));
        let seconds = piece[to].1 - piece[from].1;
        let p = &p[from..=to];
        let long = length(p);
        let mut tol = 5.0;
        let mut q = split(&few(p, tol), 260.0);
        while q.len() > MOST {
            tol *= 1.5;
            q = split(&few(p, tol), 260.0f64.max(long / MOST as f64 * 1.5));
        }
        if closed {
            q.pop(); // (the same place as the first)
        }
        let points = q.iter().map(|v| v.map(|x| (x * 10.0).round() / 10.0)).collect();
        Some(Way { points, closed, length: long, seconds })
    }

    /// How long the last run took: the level won, else to where it was left.
    pub fn seconds(&self) -> Option<f64> {
        self.won.last().copied().or_else(|| self.pieces.last()?.last().map(|p| p.1)).filter(|s| *s >= 1.0)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn text(p: &[[f64; 3]]) -> String {
        let mut s = String::from("new\n");
        for (i, q) in p.iter().enumerate() {
            s += &format!("p {:.1} {:.1} {:.1} 90 {}\n", q[0], q[1], q[2], i * 200);
        }
        s
    }

    /// Straight from (0,0) to its corner, along a square of side n steps of 25 feet, round and a bit.
    fn square(n: usize, more: usize) -> Vec<[f64; 3]> {
        let s = |i: usize| i as f64 * 25.0;
        let ring: Vec<[f64; 3]> = (0..4 * n)
            .map(|i| match i / n {
                0 => [s(i), 5.0, 0.0],
                1 => [s(n), 5.0, s(i - n)],
                2 => [s(3 * n - i), 5.0, s(n)],
                _ => [0.0, 5.0, s(4 * n - i)],
            })
            .collect();
        (0..4 * n + more).map(|i| ring[i % (4 * n)]).collect()
    }

    #[test]
    fn a_lap_is_closed_where_it_comes_round() {
        let d = Driven::parse(&text(&square(40, 12)));
        let w = d.way().unwrap();
        assert!(w.closed);
        // a square of 1000 feet: four corners, and points between them no further than 260 apart
        assert!((w.length - 4000.0).abs() < 60.0, "{}", w.length);
        assert_eq!(w.points.len(), 16);
        assert!([[1000.0, 0.0], [1000.0, 1000.0], [0.0, 1000.0]].iter().all(|c| w.points.iter().any(|p| (p[0] - c[0]).hypot(p[2] - c[1]) < 1.0)));
        assert_ne!(w.points.first(), w.points.last());
        assert!((w.seconds - 32.0).abs() < 1.0, "{}", w.seconds);
    }

    #[test]
    fn a_lap_begins_where_it_is_come_to() {
        // from far off to the course, twice round it
        let mut p: Vec<[f64; 3]> = (0..60).map(|i| [500.0, 5.0, -1500.0 + i as f64 * 25.0]).collect();
        p.extend(square(40, 100).iter().skip(20));
        let w = Driven::parse(&text(&p)).way().unwrap();
        assert!(w.closed && (w.length - 4000.0).abs() < 60.0, "{} {}", w.closed, w.length);
        assert!(w.points.iter().all(|q| q[2] > -30.0), "{:?}", w.points);
        // across its own way, and there and back along it: no lap
        let mut cross: Vec<[f64; 3]> = (0..40).map(|i| [i as f64 * 25.0, 0.0, 0.0]).collect();
        cross.extend((0..40).map(|i| [1000.0, 0.0, i as f64 * 25.0]));
        cross.extend((0..60).map(|i| [1000.0 - i as f64 * 8.0, 0.0, 1000.0 - i as f64 * 25.0]));
        assert!(!Driven::parse(&text(&cross)).way().unwrap().closed);
        let mut back: Vec<[f64; 3]> = (0..60).map(|i| [i as f64 * 25.0, 0.0, 0.0]).collect();
        back.extend((0..60).rev().map(|i| [i as f64 * 25.0, 0.0, 6.0]));
        assert!(!Driven::parse(&text(&back)).way().unwrap().closed);
    }

    #[test]
    fn a_way_one_way_stays_open() {
        let p: Vec<[f64; 3]> = (0..60).map(|i| [i as f64 * 25.0, 0.0, if i > 30 { (i - 30) as f64 * 25.0 } else { 0.0 }]).collect();
        let w = Driven::parse(&text(&p)).way().unwrap();
        assert!(!w.closed);
        assert_eq!((w.points[0], *w.points.last().unwrap()), ([0.0, 0.0, 0.0], [1475.0, 0.0, 725.0]));
        assert!(w.points.iter().any(|q| *q == [750.0, 0.0, 0.0]), "{:?}", w.points);
    }

    #[test]
    fn the_longest_piece_and_nothing_of_nothing() {
        assert_eq!(Driven::parse("new\np 0 0 0 0 0\nnonsense\n").way(), None);
        let short = text(&[[0.0, 0.0, 0.0], [25.0, 0.0, 0.0]]);
        let long: Vec<[f64; 3]> = (0..30).map(|i| [i as f64 * 25.0, 0.0, 900.0]).collect();
        let d = Driven::parse(&format!("{short}{}{short}won 41250\n", text(&long)));
        assert_eq!(d.pieces.len(), 3);
        assert!(d.way().unwrap().points.iter().all(|p| p[2] == 900.0));
        assert_eq!(d.seconds(), Some(41.25));
        // broken numbers are left out
        assert!(Driven::parse("p a b c d e\np 1 2\np NaN 0 0 0 0\n").pieces.is_empty());
    }

    #[test]
    fn a_long_drive_has_few_points() {
        // a wild one: no simple shape
        let p: Vec<[f64; 3]> = (0..4000).map(|i| { let t = i as f64 * 0.02; [900.0 * t.sin() * (1.0 + 0.3 * (t * 0.37).cos()), 0.0, 700.0 * (t * 0.61).cos() + i as f64] }).collect();
        let w = Driven::parse(&text(&p)).way().unwrap();
        assert!(w.points.len() <= MOST && w.points.len() > 20, "{}", w.points.len());
    }
}
