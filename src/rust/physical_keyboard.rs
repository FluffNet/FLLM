// SPDX-FileCopyrightText: 2021 Aleix Pol Gonzalez <aleixpol@kde.org>
// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: LGPL-2.1-only OR LGPL-3.0-only OR LicenseRef-KDE-Accepted-LGPL
//! Own the compositor-supplied XKB map, state and original received descriptor.
//! Reading a bounded snapshot avoids mmap faults and out-of-range C strings.
use crate::{
    greeter_keys::State,
    layout_profile::{Context, Keymap},
};
use std::{
    ffi::{c_char, c_void},
    fs::File,
    os::{fd::FromRawFd, unix::fs::FileExt},
};
#[link(name = "xkbcommon")]
unsafe extern "C" {
    fn xkb_context_new(flags: u32) -> *mut c_void;
    fn xkb_keymap_new_from_string(
        context: *mut c_void,
        text: *const c_char,
        format: u32,
        flags: u32,
    ) -> *mut c_void;
    fn xkb_state_new(keymap: *mut c_void) -> *mut c_void;
    fn xkb_state_update_mask(
        state: *mut c_void,
        dep: u32,
        lat: u32,
        locked: u32,
        dg: u32,
        lg: u32,
        group: u32,
    ) -> u32;
    fn xkb_state_key_get_one_sym(state: *mut c_void, code: u32) -> u32;
}
pub struct PhysicalKeyboard {
    // Destruction and replacement order: state, map, context.
    state: Option<State>,
    keymap: Option<Keymap>,
    context: Option<Context>,
}
impl PhysicalKeyboard {
    fn new() -> Self {
        let raw = unsafe { xkb_context_new(0) };
        Self {
            state: None,
            keymap: None,
            context: if raw.is_null() {
                None
            } else {
                Some(Context(raw))
            },
        }
    }
    fn clear(&mut self) {
        self.state = None;
        self.keymap = None;
    }
    unsafe fn load(&mut self, format: u32, fd: i32, size: u32) -> bool {
        self.clear();
        if fd < 0 {
            return false;
        }
        let file = File::from_raw_fd(fd); // exactly one close on every path
        if format != 1 || !(1..=16 * 1024 * 1024).contains(&size) {
            return false;
        }
        let Some(context) = &self.context else {
            return false;
        };
        let Ok(meta) = file.metadata() else {
            return false;
        };
        if !meta.is_file() || meta.len() < u64::from(size) {
            return false;
        }
        let mut bytes = vec![0; size as usize];
        if file.read_exact_at(&mut bytes, 0).is_err() || !bytes.contains(&0) {
            return false;
        }
        let map = xkb_keymap_new_from_string(context.0, bytes.as_ptr().cast(), 1, 0);
        if map.is_null() {
            return false;
        }
        let map = Keymap(map);
        let state = xkb_state_new(map.0);
        if state.is_null() {
            return false;
        }
        self.state = Some(State(state));
        self.keymap = Some(map);
        true
    }
}
#[no_mangle]
pub extern "C" fn fllm_physical_new() -> *mut PhysicalKeyboard {
    Box::into_raw(Box::new(PhysicalKeyboard::new()))
}
#[no_mangle]
pub unsafe extern "C" fn fllm_physical_free(p: *mut PhysicalKeyboard) {
    if !p.is_null() {
        drop(Box::from_raw(p));
    }
}
#[no_mangle]
pub unsafe extern "C" fn fllm_physical_load(
    p: &mut PhysicalKeyboard,
    format: u32,
    fd: i32,
    size: u32,
) -> bool {
    p.load(format, fd, size)
}
// Borrowed pointers exist solely for Qt's system XKB-to-QKeyEvent conversion.
// The Qt adapter must not retain them across map replacement or destruction.
#[no_mangle]
pub extern "C" fn fllm_physical_state(p: &PhysicalKeyboard) -> *mut c_void {
    p.state.as_ref().map_or(std::ptr::null_mut(), |s| s.0)
}
#[no_mangle]
pub extern "C" fn fllm_physical_map(p: &PhysicalKeyboard) -> *mut c_void {
    p.keymap.as_ref().map_or(std::ptr::null_mut(), |s| s.0)
}
#[no_mangle]
pub unsafe extern "C" fn fllm_physical_key(p: &PhysicalKeyboard, key: u32, sym: &mut u32) -> bool {
    let Some(state) = &p.state else {
        return false;
    };
    let Some(code) = key.checked_add(8) else {
        return false;
    };
    *sym = xkb_state_key_get_one_sym(state.0, code);
    true
}
#[no_mangle]
pub unsafe extern "C" fn fllm_physical_modifiers(
    p: &mut PhysicalKeyboard,
    dep: u32,
    lat: u32,
    locked: u32,
    group: u32,
) {
    if let Some(state) = &p.state {
        xkb_state_update_mask(state.0, dep, lat, locked, 0, 0, group);
    }
}
#[cfg(test)]
mod tests {
    use super::*;
    use std::{
        ffi::CStr,
        io::Write,
        os::{fd::IntoRawFd, unix::fs::OpenOptionsExt},
        sync::atomic::{AtomicUsize, Ordering},
    };
    unsafe extern "C" {
        fn xkb_keymap_get_as_string(map: *mut c_void, format: u32) -> *mut c_char;
        fn free(p: *mut c_void);
    }
    static NEXT: AtomicUsize = AtomicUsize::new(0);
    fn fd(bytes: &[u8]) -> i32 {
        let path = std::env::temp_dir().join(format!(
            "fllm-map-{}-{}",
            std::process::id(),
            NEXT.fetch_add(1, Ordering::Relaxed)
        ));
        let mut f = std::fs::OpenOptions::new()
            .read(true)
            .write(true)
            .create_new(true)
            .mode(0o600)
            .open(&path)
            .unwrap();
        std::fs::remove_file(path).unwrap();
        f.write_all(bytes).unwrap();
        f.into_raw_fd()
    }
    fn map() -> Vec<u8> {
        let profile = crate::layout_profile::compile("us", "", "pc105", "").unwrap();
        unsafe {
            let s = xkb_keymap_get_as_string(profile.keymap.0, 1);
            assert!(!s.is_null());
            let bytes = CStr::from_ptr(s).to_bytes_with_nul().to_vec();
            free(s.cast());
            bytes
        }
    }
    #[test]
    fn map_replacement_and_failed_reads_retire_old_state() {
        unsafe {
            let mut p = PhysicalKeyboard::new();
            let bytes = map();
            let mut sym = 0;
            assert!(!fllm_physical_key(&p, 30, &mut sym));
            for _ in 0..40 {
                assert!(p.load(1, fd(&bytes), bytes.len() as u32));
                assert!(fllm_physical_key(&p, 30, &mut sym));
                assert_eq!(sym, 0x61);
            }
            let mut padded = bytes.clone();
            padded.extend_from_slice(&[0; 32]);
            assert!(p.load(1, fd(&padded), padded.len() as u32));
            assert!(!p.load(1, fd(&bytes), bytes.len() as u32 + 1));
            assert!(p.state.is_none());
            assert!(p.keymap.is_none());
            fllm_physical_modifiers(&mut p, 1, 0, 0, 0);
            assert!(!fllm_physical_key(&p, 30, &mut sym));
            assert!(p.load(1, fd(&bytes), bytes.len() as u32));
            assert!(!fllm_physical_key(&p, u32::MAX, &mut sym));
        }
    }
    #[test]
    fn malformed_keymaps_cannot_supply_an_unbounded_c_string() {
        unsafe {
            let mut p = PhysicalKeyboard::new();
            for bytes in [
                b"not-terminated".as_slice(),
                b"split\0data\0",
                b"\0",
                b"invalid\0",
            ] {
                assert!(!p.load(1, fd(bytes), bytes.len() as u32));
            }
            assert!(!p.load(1, fd(b""), 0));
            assert!(!p.load(1, fd(b""), u32::MAX));
            assert!(!p.load(0, fd(b"ignored"), 7));
        }
    }
}
