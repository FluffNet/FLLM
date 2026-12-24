// SPDX-License-Identifier: GPL-2.0-or-later
use std::collections::HashMap;
use std::ffi::{c_char, CStr};
use std::sync::{LazyLock, Mutex};

#[derive(Default)]
struct Scales {
    // KWin's greeter session is independent of the user's desktop. Keep its
    // original scale even when the first account already has a saved scale.
    defaults: HashMap<Vec<u8>, f64>,
}

impl Scales {
    fn target(
        &mut self,
        name: &[u8],
        current: f64,
        requested: f64,
        width: i32,
        height: i32,
    ) -> f64 {
        if name.is_empty() || !current.is_finite() || current <= 0.0 {
            return current;
        }
        let baseline = *self.defaults.entry(name.to_vec()).or_insert(current);
        // Wayland fractional scales are in 120ths. A desktop may have used a
        // larger mode than the greeter. Keep the login form reachable.
        let scale = (requested * 120.0).round() / 120.0;
        let target = if (0.5..=4.0).contains(&requested)
            && f64::from(width) / scale >= 400.0
            && f64::from(height) / scale >= 360.0
        {
            scale
        } else {
            baseline
        };
        if (current - target).abs() < 0.5 / 120.0 {
            current
        } else {
            target
        }
    }
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct Display {
    name: *const c_char,
    current: f64,
    scale: f64,
    position: [i32; 2],
    pixels: [i32; 2],
}

impl Display {
    fn extent(&self, axis: usize, scale: f64) -> i32 {
        (f64::from(self.pixels[axis]) / scale).ceil() as i32
    }
}

// A 1280px output at 150% ends at logical x=854, not x=1280. Keep
// touching edges together, including chains, without importing desktop
// coordinates or changing which displays are enabled.
fn keep_edges(displays: &mut [Display]) {
    let old = displays.to_vec();
    for axis in 0..2 {
        let cross = 1 - axis;
        let mut order: Vec<_> = (0..old.len()).collect();
        order.sort_by_key(|&i| old[i].position[axis]);
        for i in order {
            let origin = old[i].position;
            let adjacent = old.iter().enumerate().filter(|(_, d)| {
                let end = d.position[axis].saturating_add(d.extent(axis, d.current));
                d.position[axis] < origin[axis]
                    && end.abs_diff(origin[axis]) <= 1
                    && d.position[cross]
                        < origin[cross].saturating_add(old[i].extent(cross, old[i].current))
                    && origin[cross] < d.position[cross].saturating_add(d.extent(cross, d.current))
            });
            if let Some(edge) = adjacent
                .map(|(j, _)| {
                    let d = displays[j];
                    d.position[axis].saturating_add(d.extent(axis, d.scale))
                })
                .max()
            {
                displays[i].position[axis] = edge;
            }
        }
    }
}

/// # Safety
/// The bridge supplies an exclusive array of count displays and keeps each
/// NUL-terminated connector name alive for this synchronous call.
#[no_mangle]
pub unsafe extern "C" fn fllm_scale_displays(data: *mut Display, count: usize) -> bool {
    static SCALES: LazyLock<Mutex<Scales>> = LazyLock::new(Default::default);
    if data.is_null() || count == 0 || count > 64 {
        return false;
    }
    let displays = std::slice::from_raw_parts_mut(data, count);
    let mut scales = SCALES.lock().unwrap();
    let mut changed = false;
    for d in displays.iter_mut() {
        if d.name.is_null() {
            return false;
        }
        d.scale = scales.target(
            CStr::from_ptr(d.name).to_bytes(),
            d.current,
            d.scale,
            d.pixels[0],
            d.pixels[1],
        );
        changed |= d.current != d.scale;
    }
    if changed && count > 1 {
        keep_edges(displays);
    }
    changed
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn adjacent_outputs_stay_connected() {
        let first = Display {
            name: std::ptr::null(),
            current: 1.0,
            scale: 1.5,
            position: [0, 0],
            pixels: [1280, 800],
        };
        let mut screens = [
            Display {
                position: [2560, 0],
                ..first
            },
            first,
            Display {
                position: [1280, 0],
                scale: 1.25,
                ..first
            },
            Display {
                position: [0, 800],
                ..first
            },
        ];
        keep_edges(&mut screens);
        assert_eq!(
            screens.map(|s| s.position),
            [[1878, 0], [0, 0], [854, 0], [0, 534]]
        );
        for screen in &mut screens {
            screen.current = screen.scale;
            screen.scale = 1.0;
        }
        keep_edges(&mut screens);
        assert_eq!(
            screens.map(|s| s.position),
            [[2560, 0], [0, 0], [1280, 0], [0, 800]]
        );
    }

    #[test]
    fn selection_and_fallback_are_per_connector() {
        let mut s = Scales::default();
        assert_eq!(s.target(b"eDP-1", 1.0, 1.5, 1280, 800), 1.5);
        assert_eq!(s.target(b"DP-2", 1.25, 2.0, 3840, 2160), 2.0);
        assert_eq!(s.target(b"eDP-1", 1.5, 1.25, 1280, 800), 1.25);
        assert_eq!(s.target(b"eDP-1", 1.25, 0.0, 1280, 800), 1.0);
        assert_eq!(s.target(b"DP-2", 2.0, 0.0, 3840, 2160), 1.25);
    }

    #[test]
    fn malformed_or_unusable_scales_fall_back() {
        let mut s = Scales::default();
        for bad in [f64::NAN, f64::INFINITY, -1.0, 0.0, 0.01, 3.0, 200.0] {
            assert_eq!(s.target(b"Virtual-1", 1.0, bad, 1280, 800), 1.0);
        }
        assert_eq!(
            s.target(b"Virtual-1", 1.0, 1.333333, 1280, 800),
            160.0 / 120.0
        );
        assert_eq!(
            s.target(b"Virtual-1", 1.333333, 160.0 / 120.0, 1280, 800),
            1.333333
        );
    }
}
