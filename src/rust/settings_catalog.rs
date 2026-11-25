// SPDX-FileCopyrightText: 2019 Kevin Ottens <kevin.ottens@enioka.com>
// SPDX-FileCopyrightText: 2020 David Redondo <kde@david-redondo.de>
// SPDX-FileCopyrightText: 2025 Oliver Beard <olib141@outlook.com>
// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
//! Existing settings UID/filter policy; KDE still discovers and loads packages.
use crate::Text;
use std::{fs::File, io::Read};
pub struct Catalog {
    minimum: u32,
    maximum: u32,
    plugins: Vec<(Vec<u16>, Vec<u16>)>,
}
impl Default for Catalog {
    fn default() -> Self {
        Self {
            minimum: 0,
            maximum: u32::MAX,
            plugins: Vec::new(),
        }
    }
}
fn parse_ids(c: &mut Catalog, content: &str) {
    for line in content.lines() {
        let parts: Vec<_> = line
            .split('#')
            .next()
            .unwrap_or("")
            .split_whitespace()
            .collect();
        if parts.len() != 2 {
            continue;
        }
        let Ok(value) = parts[1].parse::<u32>() else {
            continue;
        };
        match parts[0] {
            "UID_MIN" => c.minimum = value,
            "UID_MAX" => c.maximum = value,
            _ => {}
        }
    }
}
fn allowed(id: &[u16]) -> bool {
    [
        "org.kde.color",
        "org.kde.image",
        "org.kde.tiled",
        "org.kde.haenau",
        "org.kde.potd",
        "org.kde.hunyango",
        "online.knowmad.shaderwallpaper",
    ]
    .iter()
    .any(|name| id.iter().copied().eq(name.encode_utf16()))
}
#[no_mangle]
pub extern "C" fn fllm_settings_catalog_new() -> *mut Catalog {
    Box::into_raw(Box::default())
}
#[no_mangle]
pub unsafe extern "C" fn fllm_settings_catalog_free(p: *mut Catalog) {
    if !p.is_null() {
        drop(Box::from_raw(p));
    }
}
#[no_mangle]
pub unsafe extern "C" fn fllm_settings_catalog_ids(p: &mut Catalog, path: Text) -> bool {
    p.minimum = 0;
    p.maximum = u32::MAX;
    let Ok(path) = String::from_utf16(&path.copy()) else {
        return false;
    };
    let Ok(file) = File::open(path) else {
        return false;
    };
    let mut content = Vec::new();
    if file
        .take(1024 * 1024 + 1)
        .read_to_end(&mut content)
        .is_err()
        || content.len() > 1024 * 1024
    {
        return false;
    }
    parse_ids(p, &String::from_utf8_lossy(&content));
    true
}
#[no_mangle]
pub extern "C" fn fllm_settings_catalog_uid(p: &Catalog, maximum: bool) -> u32 {
    if maximum {
        p.maximum
    } else {
        p.minimum
    }
}
#[no_mangle]
pub extern "C" fn fllm_settings_catalog_clear(p: &mut Catalog) {
    p.plugins.clear();
}
#[no_mangle]
pub unsafe extern "C" fn fllm_settings_catalog_add(p: &mut Catalog, name: Text, id: Text) {
    let id = id.copy();
    if !allowed(&id) {
        return;
    }
    p.plugins.push((name.copy(), id));
}
#[no_mangle]
pub extern "C" fn fllm_settings_catalog_sort(p: &mut Catalog) {
    p.plugins.sort_by(|a, b| a.0.cmp(&b.0));
}
#[no_mangle]
pub extern "C" fn fllm_settings_catalog_count(p: &Catalog) -> usize {
    p.plugins.len()
}
#[no_mangle]
pub extern "C" fn fllm_settings_catalog_text(p: &Catalog, index: usize, id: bool) -> Text {
    Text::view(
        p.plugins
            .get(index)
            .map(|row| {
                if id {
                    row.1.as_slice()
                } else {
                    row.0.as_slice()
                }
            })
            .unwrap_or(&[]),
    )
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn uid_policy_preserves_comments_bounds_duplicates_and_invalid_lines() {
        let mut c = Catalog::default();
        parse_ids(&mut c,"# ignored\nUID_MIN 1000 # users\nUID_MAX 60000\nUID_MIN bad\nUID_MAX 4294967296\nUID_MIN 1001\nUID_MIN 4 extra\nSYS_UID_MIN 1\n");
        assert_eq!((c.minimum, c.maximum), (1001, 60000));
        let mut c = Catalog::default();
        parse_ids(&mut c, "missing");
        assert_eq!((c.minimum, c.maximum), (0, u32::MAX));
    }
    #[test]
    fn wallpaper_allowlist_and_utf16_order_are_unchanged_and_refresh_does_not_append() {
        let mut c = Catalog::default();
        for _ in 0..1000 {
            fllm_settings_catalog_clear(&mut c);
            for (name, id) in [
                ("ז", "org.kde.color"),
                ("A", "org.kde.image"),
                ("No", "org.kde.slideshow"),
                ("No", "unknown"),
            ] {
                let name: Vec<_> = name.encode_utf16().collect();
                let id: Vec<_> = id.encode_utf16().collect();
                unsafe {
                    fllm_settings_catalog_add(&mut c, Text::view(&name), Text::view(&id));
                }
            }
            fllm_settings_catalog_sort(&mut c);
            assert_eq!(c.plugins.len(), 2);
            assert_eq!(String::from_utf16(&c.plugins[0].0).unwrap(), "A");
        }
    }
}
