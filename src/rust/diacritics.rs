// SPDX-FileCopyrightText: 2026 Kristen McWilliam <kristen@kde.org>
// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
//! Locale-priority accent tables. KDE discovers files; Qt parses JSON and
//! supplies its Unicode-printability result. Rust owns all retained candidates.
use crate::Text;
use std::collections::BTreeMap;
#[derive(Default)]
pub struct Map {
    rows: BTreeMap<u16, Vec<Vec<u16>>>,
}
#[no_mangle]
pub extern "C" fn fllm_diacritics_new() -> *mut Map {
    Box::into_raw(Box::default())
}
#[no_mangle]
pub unsafe extern "C" fn fllm_diacritics_free(p: *mut Map) {
    if !p.is_null() {
        drop(Box::from_raw(p));
    }
}
#[no_mangle]
pub extern "C" fn fllm_diacritics_file_allowed(size: usize, version: i32) -> bool {
    size <= 1048576 && version == 1
}
#[no_mangle]
pub unsafe extern "C" fn fllm_diacritics_add(
    p: &mut Map,
    key: Text,
    value: Text,
    printable: bool,
) -> bool {
    if key.len != 1 || value.len == 0 || !printable {
        return false;
    }
    let key = key.copy()[0];
    p.rows.entry(key).or_default().push(value.copy());
    true
}
#[no_mangle]
pub extern "C" fn fllm_diacritics_merge(p: &mut Map, other: &Map) {
    for (key, candidates) in &other.rows {
        let rows = p.rows.entry(*key).or_default();
        for value in candidates {
            if !rows.contains(value) {
                rows.push(value.clone());
            }
        }
    }
}
#[no_mangle]
pub extern "C" fn fllm_diacritics_size(p: &Map) -> usize {
    p.rows.len()
}
#[no_mangle]
pub extern "C" fn fllm_diacritics_count(p: &Map, key: u16) -> usize {
    p.rows.get(&key).map_or(0, Vec::len)
}
#[no_mangle]
pub extern "C" fn fllm_diacritics_at(p: &Map, key: u16, index: usize) -> Text {
    Text::view(
        p.rows
            .get(&key)
            .and_then(|v| v.get(index))
            .map_or(&[], Vec::as_slice),
    )
}
#[cfg(test)]
mod tests {
    use super::*;
    fn add(p: &mut Map, key: &str, s: &str) {
        unsafe {
            assert!(fllm_diacritics_add(
                p,
                Text::view(&key.encode_utf16().collect::<Vec<_>>()),
                Text::view(&s.encode_utf16().collect::<Vec<_>>()),
                true
            ));
        }
    }
    #[test]
    fn locale_order_and_union_are_retained_without_duplicate_candidates() {
        let mut base = Map::default();
        add(&mut base, "a", "à");
        add(&mut base, "a", "á");
        add(&mut base, "a", "ä");
        add(&mut base, "e", "è");
        let mut primary = Map::default();
        add(&mut primary, "a", "ä");
        add(&mut primary, "a", "á");
        let mut secondary = Map::default();
        add(&mut secondary, "a", "å");
        add(&mut secondary, "a", "ä");
        let mut out = Map::default();
        fllm_diacritics_merge(&mut out, &primary);
        fllm_diacritics_merge(&mut out, &secondary);
        fllm_diacritics_merge(&mut out, &base);
        assert_eq!(
            out.rows[&97]
                .iter()
                .map(|v| String::from_utf16(v).unwrap())
                .collect::<Vec<_>>(),
            ["ä", "á", "å", "à"]
        );
        drop(base);
        drop(primary);
        drop(secondary);
        assert_eq!(fllm_diacritics_count(&out, 101), 1);
    }
    #[test]
    fn malformed_data_does_not_create_empty_rows() {
        unsafe {
            let mut p = Map::default();
            assert!(!fllm_diacritics_add(
                &mut p,
                Text::view(&[97, 98]),
                Text::view(&[225]),
                true
            ));
            assert!(!fllm_diacritics_add(
                &mut p,
                Text::view(&[97]),
                Text::view(&[]),
                true
            ));
            assert!(!fllm_diacritics_add(
                &mut p,
                Text::view(&[97]),
                Text::view(&[10]),
                false
            ));
            assert_eq!(fllm_diacritics_size(&p), 0);
            assert!(!fllm_diacritics_file_allowed(1048577, 1));
            assert!(!fllm_diacritics_file_allowed(100, 2));
        }
    }
}
