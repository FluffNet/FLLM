// SPDX-FileCopyrightText: 2013 Martin Bříza <mbriza@redhat.com>
// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
//! Original local session environment. Qt supplies its string codec only;
//! account resolution remains system NSS in the helper's current namespace.
use crate::{identity, Text};
use std::{collections::BTreeMap, ffi::CString};
#[repr(C)]
pub struct Entry {
    key: Text,
    value: Text,
}
pub struct Environment {
    pub(crate) values: BTreeMap<Vec<u16>, Vec<u16>>,
    pub(crate) scratch: Vec<u16>,
}
#[repr(C)]
pub struct UserLaunch {
    path: Text,
    seat_path: Text,
    session_path: Text,
    desktop_session: Text,
    desktop_names: Text,
    kind: Text,
    seat: Text,
    vt: i32,
}
#[no_mangle]
pub unsafe extern "C" fn fllm_user_launch_environment(p: &mut Environment, c: &UserLaunch) {
    p.values.clear();
    for (key, value) in [
        ("PATH", c.path),
        ("XDG_SEAT_PATH", c.seat_path),
        ("XDG_SESSION_PATH", c.session_path),
        ("DESKTOP_SESSION", c.desktop_session),
        ("XDG_SESSION_TYPE", c.kind),
        ("XDG_SEAT", c.seat),
        ("XDG_SESSION_DESKTOP", c.desktop_names),
    ] {
        p.set(key, &value.copy());
    }
    p.set(
        "XDG_SESSION_CLASS",
        &"user".encode_utf16().collect::<Vec<_>>(),
    );
    let desktops = c.desktop_names.copy();
    if !desktops.is_empty() {
        p.set("XDG_CURRENT_DESKTOP", &desktops);
    }
    if c.vt > 0 {
        p.set(
            "XDG_VTNR",
            &c.vt.to_string().encode_utf16().collect::<Vec<_>>(),
        );
    }
}
impl Environment {
    pub(crate) fn get(&self, key: &str) -> &[u16] {
        self.values
            .get(&key.encode_utf16().collect::<Vec<_>>())
            .map_or(&[], Vec::as_slice)
    }
    pub(crate) fn set(&mut self, key: &str, value: &[u16]) {
        self.values
            .insert(key.encode_utf16().collect(), value.to_vec());
    }
    fn matches(&self, key: &str, value: &str) -> bool {
        self.get(key).iter().copied().eq(value.encode_utf16())
    }
    fn item(&mut self, field: u32) -> Text {
        if field == 0
            && self
                .values
                .contains_key(&"XDG_VTNR".encode_utf16().collect::<Vec<_>>())
        {
            let vt = String::from_utf16_lossy(self.get("XDG_VTNR"))
                .trim()
                .parse::<i32>()
                .unwrap_or(0);
            self.scratch = format!("/dev/tty{vt}").encode_utf16().collect();
            Text::view(&self.scratch)
        } else if field == 1
            && self.matches("XDG_SESSION_TYPE", "x11")
            && self.matches("XDG_SESSION_CLASS", "user")
        {
            Text::view(self.get("DISPLAY"))
        } else {
            Text::view(&[])
        }
    }
    fn apply_identity(&mut self, name: &[u16], home: &[u16], shell: &[u16]) {
        for (key, value) in [
            ("HOME", home),
            ("PWD", home),
            ("SHELL", shell),
            ("USER", name),
            ("LOGNAME", name),
        ] {
            self.set(key, value);
        }
    }
}
#[no_mangle]
pub extern "C" fn fllm_session_env_new() -> *mut Environment {
    Box::into_raw(Box::new(Environment {
        values: BTreeMap::new(),
        scratch: Vec::new(),
    }))
}
#[no_mangle]
pub unsafe extern "C" fn fllm_session_env_free(p: *mut Environment) {
    if !p.is_null() {
        drop(Box::from_raw(p));
    }
}
#[no_mangle]
pub unsafe extern "C" fn fllm_session_env_merge(
    p: &mut Environment,
    rows: *const Entry,
    count: usize,
) {
    if count == 0 {
        return;
    }
    for row in std::slice::from_raw_parts(rows, count) {
        p.values.insert(row.key.copy(), row.value.copy());
    }
}
#[no_mangle]
pub extern "C" fn fllm_session_env_count(p: &Environment) -> usize {
    p.values.len()
}
#[no_mangle]
pub extern "C" fn fllm_session_env_at(p: &Environment, index: usize, value: bool) -> Text {
    p.values
        .iter()
        .nth(index)
        .map_or(Text::view(&[]), |(k, v)| {
            Text::view(if value { v } else { k })
        })
}
#[no_mangle]
pub extern "C" fn fllm_session_env_item(p: &mut Environment, field: u32) -> Text {
    p.item(field)
}
#[no_mangle]
pub unsafe extern "C" fn fllm_session_env_finish(p: &mut Environment, user: Text) {
    if let Ok(user) = CString::new(String::from_utf16_lossy(&user.copy())) {
        if let Some(account) = identity::lookup(&user) {
            let decode = |bytes: &[u8]| {
                String::from_utf8_lossy(bytes)
                    .encode_utf16()
                    .collect::<Vec<_>>()
            };
            p.apply_identity(
                &decode(&account.name),
                &decode(&account.home),
                &decode(&account.shell),
            );
        }
    }
    if p.matches("XDG_SESSION_CLASS", "greeter") {
        p.set("QT_NO_XDG_DESKTOP_PORTAL", &[b'1' as u16]);
    }
}
#[cfg(test)]
mod tests {
    use super::*;
    fn text(s: &str) -> Vec<u16> {
        s.encode_utf16().collect()
    }
    #[test]
    fn tty_and_display_preserve_original_local_profiles() {
        let mut p = Environment {
            values: BTreeMap::new(),
            scratch: Vec::new(),
        };
        assert_eq!(p.item(0).len, 0);
        for value in ["7", " -1 ", "invalid", "2147483648", "0"] {
            p.set("XDG_VTNR", &text(value));
            let expected = format!("/dev/tty{}", value.trim().parse::<i32>().unwrap_or(0));
            assert_eq!(unsafe { p.item(0).copy() }, text(&expected));
        }
        p.set("DISPLAY", &text(":1"));
        for kind in ["wayland", "x11", ""] {
            for class in ["user", "greeter", ""] {
                p.set("XDG_SESSION_TYPE", &text(kind));
                p.set("XDG_SESSION_CLASS", &text(class));
                assert_eq!(
                    unsafe { p.item(1).copy() },
                    text(if kind == "x11" && class == "user" {
                        ":1"
                    } else {
                        ""
                    })
                );
            }
        }
    }
    #[test]
    fn original_identity_overrides_pam_environment_and_other_entries_survive() {
        let mut p = Environment {
            values: BTreeMap::new(),
            scratch: Vec::new(),
        };
        p.set("HOME", &text("old"));
        p.set("WALLET_MODULE_VALUE", &text("preserved"));
        p.apply_identity(&text("user"), &text("/home/שלום"), &text("/bin/sh"));
        for key in ["HOME", "PWD"] {
            assert_eq!(p.get(key), text("/home/שלום"));
        }
        for key in ["USER", "LOGNAME"] {
            assert_eq!(p.get(key), text("user"));
        }
        assert_eq!(p.get("SHELL"), text("/bin/sh"));
        assert_eq!(p.get("WALLET_MODULE_VALUE"), text("preserved"));
    }
}
