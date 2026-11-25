// SPDX-FileCopyrightText: 2019 Aleix Pol Gonzalez <aleixpol@kde.org>
// SPDX-FileCopyrightText: 2014-2015 Martin Klapetek <mklapetek@kde.org>
// SPDX-FileCopyrightText: 2018 Kai Uwe Broulik <kde@privat.broulik.de>
// SPDX-FileCopyrightText: 2023 Ismael Asensio <isma.af@gmail.com>
// SPDX-FileCopyrightText: 2024 Harald Sitter <sitter@kde.org>
// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: LGPL-2.0-or-later
//! Greeter startup environment policy. KDE configuration/package APIs and bus
//! serialization stay in the Qt adapter. This changes no desktop startup target.
use crate::{session_environment::Environment, Text};
use std::path::Path;
const LOCALE: [&str; 15] = [
    "LANG",
    "LC_ADDRESS",
    "LC_COLLATE",
    "LC_CTYPE",
    "LC_IDENTIFICATION",
    "LC_MONETARY",
    "LC_MESSAGES",
    "LC_MEASUREMENT",
    "LC_NAME",
    "LC_NUMERIC",
    "LC_PAPER",
    "LC_TELEPHONE",
    "LC_TIME",
    "LC_ALL",
    "LANGUAGE",
];
fn text(s: &str) -> Vec<u16> {
    s.encode_utf16().collect()
}
fn session(name: &[u16]) -> bool {
    ["DISPLAY", "XAUTHORITY", "WAYLAND_DISPLAY", "WAYLAND_SOCKET"]
        .iter()
        .any(|s| name == text(s))
        || name.starts_with(&text("XDG_"))
}
fn shell(name: &[u16]) -> bool {
    name == text("_") || name == text("SHELL") || name.starts_with(&text("SHLVL"))
}
fn confinement(name: &[u16]) -> bool {
    name == text("SNAP") || name.starts_with(&text("SNAP_"))
}
#[no_mangle]
pub unsafe extern "C" fn fllm_startup_directory(path: Text) -> bool {
    let Ok(path) = String::from_utf16(&path.copy()) else {
        return false;
    };
    !path.is_empty() && std::fs::create_dir_all(Path::new(&path)).is_ok()
}
#[no_mangle]
pub extern "C" fn fllm_startup_defaults(p: &mut Environment) {
    for (k, v) in [
        ("QT_WAYLAND_RECONNECT", "1"),
        ("QT_AUTO_SCREEN_SCALE_FACTOR", "0"),
        ("QT_QPA_PLATFORMTHEME", "kde"),
        ("KDE_APPLICATIONS_AS_SCOPE", "1"),
    ] {
        p.set(k, &text(v));
    }
}
#[no_mangle]
pub unsafe extern "C" fn fllm_startup_config_dirs(p: &mut Environment, extra: Text) {
    let mut combined = extra.copy();
    combined.push(b':' as u16);
    let current = p.get("XDG_CONFIG_DIRS");
    combined.extend(if current.is_empty() {
        text("/etc/xdg")
    } else {
        current.to_vec()
    });
    p.set("XDG_CONFIG_DIRS", &combined);
}
#[no_mangle]
pub extern "C" fn fllm_startup_locale_name(p: &mut Environment, index: usize) -> Text {
    p.scratch = LOCALE.get(index).map_or_else(Vec::new, |s| text(s));
    Text::view(&p.scratch)
}
#[no_mangle]
pub unsafe extern "C" fn fllm_startup_locale_value(p: &mut Environment, index: usize, value: Text) {
    let v = value.copy();
    if !v.is_empty() {
        if let Some(name) = LOCALE.get(index) {
            p.set(name, &v);
        }
    }
}
#[no_mangle]
pub extern "C" fn fllm_startup_save_lang(p: &Environment, already_configured: bool) -> Text {
    Text::view(if already_configured {
        &[]
    } else {
        p.get("LANG")
    })
}
#[no_mangle]
pub unsafe extern "C" fn fllm_startup_keyboard(
    p: &mut Environment,
    model: Text,
    layout: Text,
    variant: Text,
    options: Text,
) {
    for (k, v) in [
        ("XKB_DEFAULT_MODEL", model),
        ("XKB_DEFAULT_LAYOUT", layout),
        ("XKB_DEFAULT_VARIANT", variant),
        ("XKB_DEFAULT_OPTIONS", options),
    ] {
        let v = v.copy();
        if !v.is_empty() {
            p.set(k, &v);
        }
    }
}
#[no_mangle]
pub unsafe extern "C" fn fllm_startup_drop(p: &Environment, key: Text) -> bool {
    let key = key.copy();
    session(&key) && !p.values.contains_key(&key)
}
#[no_mangle]
pub extern "C" fn fllm_startup_filter(p: &mut Environment) {
    p.values.retain(|key, _| !shell(key) && !confinement(key));
}
#[no_mangle]
pub unsafe extern "C" fn fllm_startup_assignments(
    p: &mut Environment,
    values: *const Text,
    count: usize,
) {
    if count == 0 {
        return;
    }
    for value in std::slice::from_raw_parts(values, count) {
        let value = value.copy();
        if let Some(split) = value.iter().position(|v| *v == b'=' as u16) {
            if split > 0 {
                p.values
                    .insert(value[..split].to_vec(), value[split + 1..].to_vec());
            }
        }
    }
}
#[no_mangle]
pub unsafe extern "C" fn fllm_startup_theme_changed(line: Text, selected: Text) -> bool {
    line.copy() != selected.copy()
}
#[cfg(test)]
mod tests {
    use super::*;
    use crate::session_environment::{fllm_session_env_free, fllm_session_env_new};
    fn environment() -> Box<Environment> {
        unsafe { Box::from_raw(fllm_session_env_new()) }
    }
    #[test]
    fn defaults_and_locale_preserve_existing_values_and_keyboard_empty_policy() {
        let mut p = environment();
        p.set("LANG", &text("he_IL.UTF-8"));
        p.set("XKB_DEFAULT_VARIANT", &text("old"));
        fllm_startup_defaults(&mut p);
        unsafe {
            fllm_startup_keyboard(
                &mut p,
                Text::view(&text("pc105")),
                Text::view(&text("us,il")),
                Text::view(&[]),
                Text::view(&text("grp:alt_shift_toggle")),
            );
        }
        assert_eq!(p.get("XKB_DEFAULT_VARIANT"), text("old"));
        assert_eq!(p.get("XKB_DEFAULT_LAYOUT"), text("us,il"));
        unsafe {
            fllm_startup_locale_value(&mut p, 0, Text::view(&[]));
        }
        assert_eq!(p.get("LANG"), text("he_IL.UTF-8"));
        assert_eq!(
            unsafe { fllm_startup_save_lang(&p, false).copy() },
            text("he_IL.UTF-8")
        );
        assert_eq!(fllm_startup_save_lang(&p, true).len, 0);
        for (i, key) in LOCALE.iter().enumerate() {
            assert_eq!(
                unsafe { fllm_startup_locale_name(&mut p, i).copy() },
                text(key)
            );
        }
        assert_eq!(fllm_startup_locale_name(&mut p, 15).len, 0);
        unsafe {
            fllm_session_env_free(Box::into_raw(p));
        }
    }
    #[test]
    fn activation_filter_preserves_session_and_wallet_environment() {
        let mut p = environment();
        for key in [
            "_",
            "SHELL",
            "SHLVL",
            "SHLVL2",
            "SNAP",
            "SNAP_NAME",
            "WAYLAND_DISPLAY",
            "XDG_RUNTIME_DIR",
            "PAM_KWALLET5_LOGIN",
            "LANG",
            "SNAPPY",
            "SHLV",
        ] {
            p.set(key, &text("original"));
        }
        fllm_startup_filter(&mut p);
        for key in ["_", "SHELL", "SHLVL", "SHLVL2", "SNAP", "SNAP_NAME"] {
            assert!(p.get(key).is_empty());
        }
        for key in [
            "WAYLAND_DISPLAY",
            "XDG_RUNTIME_DIR",
            "PAM_KWALLET5_LOGIN",
            "LANG",
            "SNAPPY",
            "SHLV",
        ] {
            assert_eq!(p.get(key), text("original"));
        }
        unsafe {
            assert!(fllm_startup_drop(&p, Text::view(&text("DISPLAY"))));
            assert!(!fllm_startup_drop(&p, Text::view(&text("WAYLAND_DISPLAY"))));
            assert!(!fllm_startup_drop(
                &p,
                Text::view(&text("PAM_KWALLET5_LOGIN"))
            ));
        }
    }
    #[test]
    fn native_assignment_split_and_config_prefix_are_lossless() {
        let mut p = environment();
        let values = [
            text("A=a=b"),
            text("=missing"),
            text("invalid"),
            text("EMPTY="),
            text("עברית=日本語"),
            text("A=replaced"),
        ];
        let views = values.iter().map(|v| Text::view(v)).collect::<Vec<_>>();
        unsafe {
            fllm_startup_assignments(&mut p, views.as_ptr(), views.len());
            fllm_startup_config_dirs(&mut p, Text::view(&text("/tmp/עברית/kdedefaults")));
        }
        assert_eq!(p.get("A"), text("replaced"));
        assert_eq!(p.get("עברית"), text("日本語"));
        assert!(p.values.contains_key(&text("EMPTY")));
        assert!(!p.values.contains_key(&text("")));
        assert_eq!(
            p.get("XDG_CONFIG_DIRS"),
            text("/tmp/עברית/kdedefaults:/etc/xdg")
        );
        p.set("XDG_CONFIG_DIRS", &text("/custom:/another"));
        unsafe {
            fllm_startup_config_dirs(&mut p, Text::view(&text("/cfg/kdedefaults")));
        }
        assert_eq!(
            p.get("XDG_CONFIG_DIRS"),
            text("/cfg/kdedefaults:/custom:/another")
        );
        unsafe {
            assert!(!fllm_startup_theme_changed(
                Text::view(&text("theme")),
                Text::view(&text("theme"))
            ));
            assert!(fllm_startup_theme_changed(
                Text::view(&text("theme\n")),
                Text::view(&text("theme"))
            ));
        }
    }
}

#[repr(C)]
pub struct GreeterLaunch {
    path: Text,
    seat: Text,
    seat_path: Text,
    session_path: Text,
    kind: Text,
    socket: Text,
    vt: i32,
}
#[no_mangle]
pub unsafe extern "C" fn fllm_greeter_launch_environment(p: &mut Environment, c: &GreeterLaunch) {
    // Preserve the original manager-to-greeter allowlist. Never forward the
    // manager's complete environment or a prior desktop's DISPLAY/PAM values.
    const ALLOWED: [&str; 18] = [
        "LANG",
        "LANGUAGE",
        "LC_CTYPE",
        "LC_NUMERIC",
        "LC_TIME",
        "LC_COLLATE",
        "LC_MONETARY",
        "LC_MESSAGES",
        "LC_PAPER",
        "LC_NAME",
        "LC_ADDRESS",
        "LC_TELEPHONE",
        "LC_MEASUREMENT",
        "LC_IDENTIFICATION",
        "LD_LIBRARY_PATH",
        "QML2_IMPORT_PATH",
        "QT_PLUGIN_PATH",
        "XDG_DATA_DIRS",
    ];
    p.values
        .retain(|key, _| ALLOWED.iter().any(|name| key == &text(name)));
    for (key, value) in [
        ("PATH", c.path),
        ("XDG_SEAT", c.seat),
        ("XDG_SEAT_PATH", c.seat_path),
        ("XDG_SESSION_PATH", c.session_path),
        ("XDG_SESSION_TYPE", c.kind),
        ("SDDM_SOCKET", c.socket),
    ] {
        p.set(key, &value.copy());
    }
    p.set("XDG_SESSION_CLASS", &text("greeter"));
    if c.seat.copy() == text("seat0") && c.vt > 0 {
        p.set("XDG_VTNR", &text(&c.vt.to_string()));
    }
}
#[cfg(test)]
mod launch_tests {
    use super::*;
    #[test]
    fn original_greeter_allowlist_excludes_desktop_and_authentication_environment() {
        let mut p = unsafe { Box::from_raw(crate::session_environment::fllm_session_env_new()) };
        for name in [
            "LANG",
            "LC_ALL",
            "DISPLAY",
            "XAUTHORITY",
            "PAM_AUTHTOK",
            "RANDOM_VALUE",
            "QT_PLUGIN_PATH",
        ] {
            p.set(name, &text("original"));
        }
        let (path, seat, seat_path, session_path, kind, socket) = (
            text("/usr/bin"),
            text("seat0"),
            text("/seat/0"),
            text("/session/7"),
            text("wayland"),
            text("private"),
        );
        let c = GreeterLaunch {
            path: Text::view(&path),
            seat: Text::view(&seat),
            seat_path: Text::view(&seat_path),
            session_path: Text::view(&session_path),
            kind: Text::view(&kind),
            socket: Text::view(&socket),
            vt: 7,
        };
        unsafe { fllm_greeter_launch_environment(&mut p, &c) };
        assert_eq!(p.get("LANG"), text("original"));
        assert_eq!(p.get("QT_PLUGIN_PATH"), text("original"));
        for name in [
            "LC_ALL",
            "DISPLAY",
            "XAUTHORITY",
            "PAM_AUTHTOK",
            "RANDOM_VALUE",
        ] {
            assert!(p.get(name).is_empty());
        }
        assert_eq!(p.get("XDG_VTNR"), text("7"));
        assert_eq!(p.get("XDG_SESSION_CLASS"), text("greeter"));
        let other = text("seat1");
        let c = GreeterLaunch {
            seat: Text::view(&other),
            ..c
        };
        unsafe { fllm_greeter_launch_environment(&mut p, &c) };
        assert!(p.get("XDG_VTNR").is_empty());
    }
}
