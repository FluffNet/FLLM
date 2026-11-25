// SPDX-FileCopyrightText: 2013 Abdurrahman AVCI <abdurrahmanavci@gmail.com>
// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
//! Public display-manager bookkeeping, not logind/reuse/authentication proof.
//! Removed rows remain immutable for their original Qt adapter; a new row gets
//! a distinct token even when its public name/path is reused.
use crate::Text;
use std::{ptr, sync::Arc};
pub struct Row {
    kind: u32,
    token: u64,
    fields: [Vec<u16>; 5], // name, path, seat, user, seat path
}
#[derive(Default)]
pub struct Inventory {
    next: u64,
    rows: Vec<Arc<Row>>,
}
fn path(name: &[u16], seat: bool) -> Vec<u16> {
    let (prefix, skip) = if seat {
        ("/org/freedesktop/DisplayManager/Seat", 4)
    } else {
        ("/org/freedesktop/DisplayManager/Session", 7)
    };
    prefix
        .encode_utf16()
        .chain(name.get(skip..).unwrap_or(&[]).iter().copied())
        .collect()
}
impl Inventory {
    fn add(
        &mut self,
        kind: u32,
        name: Vec<u16>,
        seat: Vec<u16>,
        user: Vec<u16>,
    ) -> Option<Arc<Row>> {
        if kind > 1
            || self
                .rows
                .iter()
                .any(|r| r.kind == kind && r.fields[0] == name)
        {
            return None;
        }
        let token = self.next.checked_add(1)?;
        self.next = token;
        let row = Arc::new(Row {
            kind,
            token,
            fields: [
                name.clone(),
                path(&name, kind == 0),
                seat.clone(),
                user,
                path(&seat, true),
            ],
        });
        self.rows.push(row.clone());
        Some(row)
    }
    fn remove(&mut self, kind: u32, name: &[u16]) -> Option<Arc<Row>> {
        let index = self
            .rows
            .iter()
            .position(|r| r.kind == kind && r.fields[0] == name)?;
        Some(self.rows.remove(index))
    }
}
#[no_mangle]
pub extern "C" fn fllm_display_inventory_new() -> *mut Inventory {
    Box::into_raw(Box::default())
}
#[no_mangle]
pub unsafe extern "C" fn fllm_display_inventory_free(p: *mut Inventory) {
    if !p.is_null() {
        drop(Box::from_raw(p));
    }
}
#[no_mangle]
pub unsafe extern "C" fn fllm_display_inventory_add(
    p: &mut Inventory,
    kind: u32,
    name: Text,
    seat: Text,
    user: Text,
) -> *const Row {
    p.add(kind, name.copy(), seat.copy(), user.copy())
        .map_or(ptr::null(), Arc::into_raw)
}
#[no_mangle]
pub unsafe extern "C" fn fllm_display_inventory_remove(
    p: &mut Inventory,
    kind: u32,
    name: Text,
) -> *const Row {
    p.remove(kind, &name.copy())
        .map_or(ptr::null(), Arc::into_raw)
}
#[no_mangle]
pub unsafe extern "C" fn fllm_display_row_free(p: *const Row) {
    if !p.is_null() {
        drop(Arc::from_raw(p));
    }
}
#[no_mangle]
pub extern "C" fn fllm_display_row_token(p: &Row) -> u64 {
    p.token
}
#[no_mangle]
pub extern "C" fn fllm_display_row_text(p: &Row, field: usize) -> Text {
    Text::view(p.fields.get(field).map_or(&[], |v| v.as_slice()))
}
#[no_mangle]
pub extern "C" fn fllm_display_inventory_count(p: &Inventory) -> usize {
    p.rows.len()
}
#[no_mangle]
pub unsafe extern "C" fn fllm_display_inventory_path(
    p: &Inventory,
    index: usize,
    kind: u32,
    seat: Text,
) -> Text {
    let filter = seat.copy();
    Text::view(
        p.rows
            .get(index)
            .filter(|r| r.kind == kind && (filter.is_empty() || r.fields[2] == filter))
            .map_or(&[], |r| r.fields[1].as_slice()),
    )
}
#[no_mangle]
pub unsafe extern "C" fn fllm_display_path_new(name: Text, seat: bool) -> *const Row {
    Arc::into_raw(Arc::new(Row {
        kind: 0,
        token: 0,
        fields: [
            Vec::new(),
            path(&name.copy(), seat),
            Vec::new(),
            Vec::new(),
            Vec::new(),
        ],
    }))
}
#[cfg(test)]
mod tests {
    use super::*;
    fn text(s: &str) -> Vec<u16> {
        s.encode_utf16().collect()
    }
    #[test]
    fn duplicates_and_remove_readd_keep_original_rows_distinct() {
        let mut p = Inventory::default();
        let first = p.add(0, text("seat0"), vec![], vec![]).unwrap();
        assert!(p.add(0, text("seat0"), vec![], vec![]).is_none());
        let other = p.add(0, text("seat1"), vec![], vec![]).unwrap();
        assert_eq!(p.remove(0, &text("seat0")).unwrap().token, first.token);
        let new = p.add(0, text("seat0"), vec![], vec![]).unwrap();
        assert_ne!(new.token, first.token);
        assert_eq!(new.fields[1], first.fields[1]);
        assert_eq!(p.rows[0].token, other.token);
        assert!(p.remove(0, &text("missing")).is_none());
        p.next = u64::MAX;
        assert!(p.add(0, text("seat2"), vec![], vec![]).is_none());
        assert_eq!(p.rows.len(), 2);
    }
    #[test]
    fn public_paths_and_seat_filter_preserve_existing_format() {
        assert_eq!(
            path(&text("Session12"), false),
            text("/org/freedesktop/DisplayManager/Session12")
        );
        let mut p = Inventory::default();
        p.add(1, text("Session1"), text("seat0"), text("אב"));
        p.add(1, text("Session2"), text("seat1"), text("other"));
        let seat = text("seat0");
        unsafe {
            assert!(!fllm_display_inventory_path(&p, 0, 1, Text::view(&seat))
                .copy()
                .is_empty());
            assert!(fllm_display_inventory_path(&p, 1, 1, Text::view(&seat))
                .copy()
                .is_empty());
            assert!(fllm_display_inventory_path(&p, 0, 0, Text::view(&[]))
                .copy()
                .is_empty());
        }
        let old = p.remove(1, &text("Session1")).unwrap();
        p.add(1, text("Session1"), text("seat1"), text("replacement"));
        assert_eq!(old.fields[3], text("אב"));
    }
}
