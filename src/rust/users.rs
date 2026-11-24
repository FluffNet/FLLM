// SPDX-FileCopyrightText: 2025 Oliver Beard <olib141@outlook.com>
// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
//! Owned presentation inventory. An offered account or password indication
//! cannot bypass normal authentication or establish desktop provenance.
use crate::{identity, Text};
use std::ffi::{c_char, CStr};
#[repr(C)]
pub struct UserRow {
    name: Text,
    real_name: Text,
    icon: Text,
    home: Text,
    shell: Text,
    uid: u32,
    gid: u32,
    valid: bool,
}
struct User {
    text: [Vec<u16>; 4],
    uid: u32,
    gid: u32,
    needs_password: bool,
}
pub struct Users {
    rows: Vec<User>,
    shells: Vec<Vec<u16>>,
    minimum: u32,
    maximum: u32,
}
unsafe extern "C" {
    fn setusershell();
    fn getusershell() -> *const c_char;
    fn endusershell();
}
static SHELLS_LOCK: std::sync::Mutex<()> = std::sync::Mutex::new(());
fn shells() -> Vec<Vec<u16>> {
    let _lock = SHELLS_LOCK.lock().unwrap_or_else(|p| p.into_inner());
    let mut out = Vec::new();
    unsafe {
        setusershell();
        loop {
            let shell = getusershell();
            if shell.is_null() {
                break;
            }
            out.push(
                String::from_utf8_lossy(CStr::from_ptr(shell).to_bytes())
                    .encode_utf16()
                    .collect(),
            );
        }
        endusershell();
    }
    out
}
impl Users {
    fn allows(&self, shell: &[u16], uid: u32) -> bool {
        let name = shell.rsplit(|c| *c == 47).next().unwrap_or(&[]);
        !shell.is_empty()
            && name != b"nologin".iter().map(|b| *b as u16).collect::<Vec<_>>()
            && name != [102, 97, 108, 115, 101]
            && self.shells.iter().any(|s| s == shell)
            && ((self.minimum..=self.maximum).contains(&uid) || (60001..=60513).contains(&uid))
    }
}
#[no_mangle]
pub extern "C" fn fllm_users_new(minimum: u32, maximum: u32) -> *mut Users {
    Box::into_raw(Box::new(Users {
        rows: Vec::new(),
        shells: shells(),
        minimum,
        maximum,
    }))
}
#[no_mangle]
pub unsafe extern "C" fn fllm_users_free(p: *mut Users) {
    if !p.is_null() {
        drop(Box::from_raw(p));
    }
}
#[no_mangle]
pub unsafe extern "C" fn fllm_users_offer(p: &mut Users, row: &UserRow) -> bool {
    if !row.valid || !p.allows(&row.shell.copy(), row.uid) {
        return false;
    }
    let identity = identity::fllm_identity_by_uid(row.uid);
    if identity.is_null() {
        return false;
    }
    let needs_password = (*identity).needs_password;
    identity::fllm_identity_free(identity);
    let mut icon = row.icon.copy();
    if icon.is_empty() {
        icon = "qrc:/qt/qml/org/kde/plasma/login/.face.icon"
            .encode_utf16()
            .collect();
    } else {
        let mut prefix: Vec<_> = "file://".encode_utf16().collect();
        prefix.append(&mut icon);
        icon = prefix;
    }
    p.rows.push(User {
        text: [row.name.copy(), row.real_name.copy(), icon, row.home.copy()],
        uid: row.uid,
        gid: row.gid,
        needs_password,
    });
    true
}
#[no_mangle]
pub extern "C" fn fllm_users_count(p: &Users) -> usize {
    p.rows.len()
}
#[no_mangle]
pub extern "C" fn fllm_users_text(p: &Users, index: usize, field: u32) -> Text {
    Text::view(
        p.rows
            .get(index)
            .and_then(|u| {
                if field == 4 {
                    Some(if u.text[1].is_empty() {
                        &u.text[0]
                    } else {
                        &u.text[1]
                    })
                } else {
                    u.text.get(field as usize)
                }
            })
            .map_or(&[], Vec::as_slice),
    )
}
#[no_mangle]
pub extern "C" fn fllm_users_value(p: &Users, index: usize, field: u32) -> u32 {
    p.rows.get(index).map_or(0, |u| match field {
        0 => u.uid,
        1 => u.gid,
        2 => u.needs_password.into(),
        _ => 0,
    })
}
#[cfg(test)]
mod tests {
    use super::*;
    fn text(s: &str) -> Vec<u16> {
        s.encode_utf16().collect()
    }
    #[test]
    fn login_shell_ranges_and_homed_exceptions_remain_exact() {
        let p = Users {
            rows: vec![],
            shells: vec![
                text("/bin/bash"),
                text("/usr/bin/nologin"),
                text("/bin/false"),
            ],
            minimum: 1000,
            maximum: 60000,
        };
        assert!(p.allows(&text("/bin/bash"), 1000));
        assert!(p.allows(&text("/bin/bash"), 60000));
        assert!(p.allows(&text("/bin/bash"), 60513));
        assert!(!p.allows(&text("/bin/bash"), 999));
        assert!(!p.allows(&text("/bin/bash"), 60514));
        assert!(!p.allows(&text("/bin/fish"), 1000));
        assert!(!p.allows(&text("/usr/bin/nologin"), 1000));
        assert!(!p.allows(&text("/bin/false"), 1000));
    }
    #[test]
    fn nss_presentation_owns_names_and_keeps_default_icon() {
        unsafe {
            let mut p = Users {
                rows: vec![],
                shells: vec![text("/bin/bash")],
                minimum: 0,
                maximum: u32::MAX,
            };
            let name = text("fixture presentation");
            let shell = text("/bin/bash");
            let row = UserRow {
                name: Text::view(&name),
                real_name: Text::view(&[]),
                icon: Text::view(&[]),
                home: Text::view(&[]),
                shell: Text::view(&shell),
                uid: 0,
                gid: 0,
                valid: true,
            };
            assert!(fllm_users_offer(&mut p, &row));
            drop(name);
            assert_eq!(p.rows[0].text[0], text("fixture presentation"));
            assert_eq!(
                p.rows[0].text[2],
                text("qrc:/qt/qml/org/kde/plasma/login/.face.icon")
            );
        }
    }
}
