// SPDX-FileCopyrightText: 2025 Devin Lin <devin@kde.org>
// SPDX-FileCopyrightText: 2026 Kristen McWilliam <kristen@kde.org>
// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
//! Keyboard KCM values and original save snapshots. KDE remains the config file
//! format/notification adapter; a completed old save cannot erase a newer edit.
use crate::Text;
#[derive(Clone, PartialEq, Eq)]
struct Values {
    numbers: [i32; 6],
    locales: Vec<Vec<u16>>,
}
impl Default for Values {
    fn default() -> Self {
        Self {
            numbers: [0, 1, 0, 1, 1, 600],
            locales: Vec::new(),
        }
    }
}
#[derive(Default)]
pub struct Settings {
    values: Values,
    revision: u64,
    dirty: bool,
}
pub struct Snapshot {
    values: Values,
    revision: u64,
}
impl Settings {
    fn advance(&mut self) {
        self.revision = self
            .revision
            .checked_add(1)
            .expect("settings revision exhausted");
    }
    fn changed(&mut self) {
        self.advance();
        self.dirty = true;
    }
}
#[no_mangle]
pub extern "C" fn fllm_keyboard_settings_new() -> *mut Settings {
    Box::into_raw(Box::default())
}
#[no_mangle]
pub unsafe extern "C" fn fllm_keyboard_settings_free(p: *mut Settings) {
    if !p.is_null() {
        drop(Box::from_raw(p));
    }
}
#[no_mangle]
pub extern "C" fn fllm_keyboard_settings_value(p: &Settings, field: u32) -> i32 {
    p.values.numbers.get(field as usize).copied().unwrap_or(0)
}
#[no_mangle]
pub extern "C" fn fllm_keyboard_settings_set(p: &mut Settings, field: u32, value: i32) -> bool {
    let Some(current) = p.values.numbers.get_mut(field as usize) else {
        return false;
    };
    let value = if field < 5 {
        i32::from(value != 0)
    } else {
        value
    };
    if *current == value {
        return false;
    }
    *current = value;
    p.changed();
    true
}
#[no_mangle]
pub unsafe extern "C" fn fllm_keyboard_settings_locale(
    p: &mut Settings,
    name: Text,
    enabled: bool,
) -> bool {
    let name = name.copy();
    let found = p.values.locales.contains(&name);
    if found == enabled {
        return false;
    }
    if enabled {
        p.values.locales.push(name);
    } else {
        p.values.locales.retain(|v| *v != name);
    }
    p.changed();
    true
}
#[no_mangle]
pub unsafe extern "C" fn fllm_keyboard_settings_load(
    p: &mut Settings,
    numbers: *const i32,
    names: *const Text,
    count: usize,
) -> u32 {
    let numbers: &[i32; 6] = &*numbers.cast();
    let mut next = Values {
        numbers: *numbers,
        locales: Vec::new(),
    };
    for value in &mut next.numbers[..5] {
        *value = i32::from(*value != 0);
    }
    if count != 0 {
        next.locales = std::slice::from_raw_parts(names, count)
            .iter()
            .map(|v| v.copy())
            .collect();
    }
    let mut mask = 1 << 6; // Preserve the original unconditional locale notification.
    for i in 0..6 {
        if next.numbers[i] != p.values.numbers[i] {
            mask |= 1 << i;
        }
    }
    p.values = next;
    p.advance();
    p.dirty = false;
    mask
}
#[no_mangle]
pub extern "C" fn fllm_keyboard_settings_dirty(p: &Settings) -> bool {
    p.dirty
}
#[no_mangle]
pub extern "C" fn fllm_keyboard_settings_snapshot(p: &Settings) -> *mut Snapshot {
    Box::into_raw(Box::new(Snapshot {
        values: p.values.clone(),
        revision: p.revision,
    }))
}
#[no_mangle]
pub unsafe extern "C" fn fllm_keyboard_settings_snapshot_free(p: *mut Snapshot) {
    if !p.is_null() {
        drop(Box::from_raw(p));
    }
}
#[no_mangle]
pub extern "C" fn fllm_keyboard_settings_snapshot_value(p: &Snapshot, field: u32) -> i32 {
    p.values.numbers.get(field as usize).copied().unwrap_or(0)
}
#[no_mangle]
pub extern "C" fn fllm_keyboard_settings_locale_count(p: &Settings) -> usize {
    p.values.locales.len()
}
#[no_mangle]
pub extern "C" fn fllm_keyboard_settings_locale_at(p: &Settings, index: usize) -> Text {
    Text::view(p.values.locales.get(index).map_or(&[], Vec::as_slice))
}
#[no_mangle]
pub extern "C" fn fllm_keyboard_settings_snapshot_count(p: &Snapshot) -> usize {
    p.values.locales.len()
}
#[no_mangle]
pub extern "C" fn fllm_keyboard_settings_snapshot_locale(p: &Snapshot, index: usize) -> Text {
    Text::view(p.values.locales.get(index).map_or(&[], Vec::as_slice))
}
#[no_mangle]
pub extern "C" fn fllm_keyboard_settings_saved(
    p: &mut Settings,
    original: &Snapshot,
    success: bool,
) -> bool {
    if success && p.revision == original.revision {
        p.dirty = false;
    }
    p.dirty
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn defaults_locale_order_duplicate_load_and_edit_round_trip() {
        let mut p = Settings::default();
        assert_eq!(p.values.numbers, [0, 1, 0, 1, 1, 600]);
        assert!(!fllm_keyboard_settings_set(&mut p, 0, 0));
        assert!(!fllm_keyboard_settings_set(&mut p, 6, 1));
        let il: Vec<_> = "he_IL".encode_utf16().collect();
        let jp: Vec<_> = "ja_JP".encode_utf16().collect();
        unsafe {
            let locales = [Text::view(&il), Text::view(&jp), Text::view(&il)];
            let numbers = [1, 0, 1, 0, 0, 900];
            assert_eq!(
                fllm_keyboard_settings_load(&mut p, numbers.as_ptr(), locales.as_ptr(), 3),
                127
            );
            assert!(!p.dirty);
            assert_eq!(p.values.locales, [il.clone(), jp.clone(), il.clone()]);
            assert!(!fllm_keyboard_settings_locale(
                &mut p,
                Text::view(&il),
                true
            ));
            assert!(fllm_keyboard_settings_locale(
                &mut p,
                Text::view(&il),
                false
            ));
            assert_eq!(p.values.locales, [jp.clone()]);
            assert!(fllm_keyboard_settings_locale(&mut p, Text::view(&il), true));
            assert_eq!(p.values.locales, [jp, il]);
        }
    }
    #[test]
    fn immutable_save_failure_and_newer_edit_cannot_clear_dirty_state() {
        let mut p = Settings::default();
        assert!(fllm_keyboard_settings_set(&mut p, 5, 750));
        let first = unsafe { Box::from_raw(fllm_keyboard_settings_snapshot(&p)) };
        assert!(fllm_keyboard_settings_saved(&mut p, &first, false));
        assert!(fllm_keyboard_settings_set(&mut p, 0, 1));
        assert_eq!(first.values.numbers[0], 0);
        assert!(fllm_keyboard_settings_saved(&mut p, &first, true));
        let current = unsafe { Box::from_raw(fllm_keyboard_settings_snapshot(&p)) };
        assert!(!fllm_keyboard_settings_saved(&mut p, &current, true));
        assert!(fllm_keyboard_settings_set(&mut p, 0, 0));
        assert!(fllm_keyboard_settings_saved(&mut p, &current, true));
    }
    #[test]
    fn repeated_locale_edits_retain_no_history() {
        let mut p = Settings::default();
        for _ in 0..10000 {
            unsafe {
                assert!(fllm_keyboard_settings_locale(
                    &mut p,
                    Text::view(&[97]),
                    true
                ));
                assert!(!fllm_keyboard_settings_locale(
                    &mut p,
                    Text::view(&[97]),
                    true
                ));
                assert!(fllm_keyboard_settings_locale(
                    &mut p,
                    Text::view(&[97]),
                    false
                ));
                assert!(p.values.locales.is_empty());
            }
        }
    }
}
