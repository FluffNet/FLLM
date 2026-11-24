// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
//! Linux NSS lookup with owned fields. No pointer into NSS's reusable buffers
//! survives the call; an account is not authorization or desktop provenance.
use crate::{auth_prompt::Bytes, Text};
use std::{
    ffi::{c_char, c_int, CStr, CString},
    ptr,
};
#[repr(C)]
struct Passwd {
    name: *mut c_char,
    password: *mut c_char,
    uid: u32,
    gid: u32,
    gecos: *mut c_char,
    home: *mut c_char,
    shell: *mut c_char,
}
unsafe extern "C" {
    fn getpwnam_r(
        name: *const c_char,
        pwd: *mut Passwd,
        buffer: *mut c_char,
        len: usize,
        result: *mut *mut Passwd,
    ) -> c_int;
    fn getpwuid_r(
        uid: u32,
        pwd: *mut Passwd,
        buffer: *mut c_char,
        len: usize,
        result: *mut *mut Passwd,
    ) -> c_int;
}
pub struct Identity {
    pub(crate) uid: u32,
    pub(crate) gid: u32,
    pub(crate) name: Vec<u8>,
    pub(crate) home: Vec<u8>,
    pub(crate) shell: Vec<u8>,
    pub(crate) needs_password: bool,
}
fn resolve(name: Option<&CStr>, uid: u32) -> Option<Identity> {
    let mut size = 4096;
    while size <= 65536 {
        unsafe {
            let mut bytes = vec![0u8; size];
            let mut record = std::mem::zeroed::<Passwd>();
            let mut found = ptr::null_mut();
            let result = if let Some(name) = name {
                getpwnam_r(
                    name.as_ptr(),
                    &mut record,
                    bytes.as_mut_ptr().cast(),
                    size,
                    &mut found,
                )
            } else {
                getpwuid_r(
                    uid,
                    &mut record,
                    bytes.as_mut_ptr().cast(),
                    size,
                    &mut found,
                )
            };
            if result == 34 {
                size *= 2;
                continue;
            }
            if result != 0
                || found.is_null()
                || record.name.is_null()
                || record.home.is_null()
                || record.shell.is_null()
                || record.password.is_null()
            {
                return None;
            }
            return Some(Identity {
                uid: record.uid,
                gid: record.gid,
                name: CStr::from_ptr(record.name).to_bytes().to_vec(),
                home: CStr::from_ptr(record.home).to_bytes().to_vec(),
                shell: CStr::from_ptr(record.shell).to_bytes().to_vec(),
                // Preserve the user-list indication only. This is not an
                // authentication decision and never bypasses the PAM policy.
                needs_password: *record.password != 0,
            });
        }
    }
    None
}
pub(crate) fn lookup(name: &CStr) -> Option<Identity> {
    resolve(Some(name), 0)
}
#[no_mangle]
pub unsafe extern "C" fn fllm_identity_lookup(name: Text) -> *mut Identity {
    if name.len == 0 || name.len > 256 {
        return ptr::null_mut();
    }
    let Ok(name) = String::from_utf16(&name.copy()) else {
        return ptr::null_mut();
    };
    let Ok(name) = CString::new(name) else {
        return ptr::null_mut();
    };
    lookup(&name).map_or(ptr::null_mut(), |identity| {
        Box::into_raw(Box::new(identity))
    })
}
#[no_mangle]
pub extern "C" fn fllm_identity_by_uid(uid: u32) -> *mut Identity {
    resolve(None, uid).map_or(ptr::null_mut(), |identity| {
        Box::into_raw(Box::new(identity))
    })
}
#[no_mangle]
pub unsafe extern "C" fn fllm_identity_free(p: *mut Identity) {
    if !p.is_null() {
        drop(Box::from_raw(p));
    }
}
#[no_mangle]
pub extern "C" fn fllm_identity_id(p: &Identity, group: bool) -> u32 {
    if group {
        p.gid
    } else {
        p.uid
    }
}
#[no_mangle]
pub extern "C" fn fllm_identity_field(p: &Identity, field: u32) -> Bytes {
    Bytes::view(match field {
        0 => &p.name,
        1 => &p.home,
        2 => &p.shell,
        _ => &[],
    })
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn records_remain_owned_across_other_nss_calls() {
        let root = lookup(c"root").unwrap();
        assert_eq!(root.uid, 0);
        let saved = root.name.clone();
        for _ in 0..100 {
            let other = resolve(None, 0).unwrap();
            assert_eq!(other.name, saved);
        }
        assert_eq!(root.name, saved);
    }
    #[test]
    fn invalid_names_do_not_turn_into_another_identity() {
        unsafe {
            for name in [vec![], vec![0], vec![0xd800], vec![97; 257]] {
                assert!(fllm_identity_lookup(Text::view(&name)).is_null());
            }
            assert!(lookup(c"fllm-nonexistent-rust-fixture-account").is_none());
        }
    }
}
