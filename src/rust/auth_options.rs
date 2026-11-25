// SPDX-FileCopyrightText: 2013 Martin Bříza <mbriza@redhat.com>
// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: LGPL-2.1-or-later
//! Original helper configuration and launch argument ownership. This never
//! authenticates or changes installed PAM policy. Qt supplies string codecs.
use crate::{session_environment::Environment, Text};
#[derive(Default)]
pub struct Options {
    fields: [Vec<u16>; 2], // session command, account
    flags: [bool; 3],      // autologin, greeter, verbose
    args: Vec<Vec<u16>>,
}
#[no_mangle]
pub extern "C" fn fllm_auth_options_new() -> *mut Options {
    Box::into_raw(Box::default())
}
#[no_mangle]
pub unsafe extern "C" fn fllm_auth_options_free(p: *mut Options) {
    if !p.is_null() {
        drop(Box::from_raw(p));
    }
}
#[no_mangle]
pub extern "C" fn fllm_auth_options_text(p: &Options, field: usize) -> Text {
    Text::view(p.fields.get(field).map_or(&[], |s| s.as_slice()))
}
#[no_mangle]
pub unsafe extern "C" fn fllm_auth_options_set_text(
    p: &mut Options,
    field: usize,
    value: Text,
) -> bool {
    let Some(current) = p.fields.get_mut(field) else {
        return false;
    };
    let next = value.copy();
    if *current == next {
        return false;
    }
    *current = next;
    true
}
#[no_mangle]
pub extern "C" fn fllm_auth_options_flag(p: &Options, field: usize) -> bool {
    p.flags.get(field).copied().unwrap_or(false)
}
#[no_mangle]
pub extern "C" fn fllm_auth_options_set_flag(p: &mut Options, field: usize, value: bool) -> bool {
    let Some(current) = p.flags.get_mut(field) else {
        return false;
    };
    if *current == value {
        return false;
    }
    *current = value;
    true
}
#[no_mangle]
pub unsafe extern "C" fn fllm_auth_options_prepare(p: &mut Options, socket: Text, id: i64) {
    p.args.clear();
    if id <= 0 {
        return;
    }
    p.args.push("--socket".encode_utf16().collect());
    p.args.push(socket.copy());
    p.args.push("--id".encode_utf16().collect());
    p.args.push(id.to_string().encode_utf16().collect());
    for (name, value) in [("--start", &p.fields[0]), ("--user", &p.fields[1])] {
        if !value.is_empty() {
            p.args.push(name.encode_utf16().collect());
            p.args.push(value.clone());
        }
    }
    for (name, on) in [("--autologin", p.flags[0]), ("--greeter", p.flags[1])] {
        if on {
            p.args.push(name.encode_utf16().collect());
        }
    }
}
#[no_mangle]
pub extern "C" fn fllm_auth_options_arg_count(p: &Options) -> usize {
    p.args.len()
}
#[no_mangle]
pub extern "C" fn fllm_auth_options_arg(p: &Options, index: usize) -> Text {
    Text::view(p.args.get(index).map_or(&[], |v| v.as_slice()))
}
#[no_mangle]
pub unsafe extern "C" fn fllm_auth_locale(p: &mut Environment, content: Text) {
    let text = content.copy();
    let mut lang = false;
    for line in text.split(|c| *c == 10) {
        let mut parts = line.split(|c| *c == 61);
        if let (Some(key), Some(value)) = (parts.next(), parts.next()) {
            if key == [76, 65, 78, 71] {
                lang = true;
            }
            p.values.insert(key.to_vec(), value.to_vec());
        }
    }
    if !lang {
        p.set("LANG", &[67]);
    }
}
#[cfg(test)]
mod tests {
    use super::*;
    fn text(s: &str) -> Vec<u16> {
        s.encode_utf16().collect()
    }
    #[test]
    fn exact_original_arguments_are_frozen_and_options_are_idempotent() {
        let mut p = Options::default();
        let account = text("אב");
        let session = text("startplasma-wayland");
        unsafe {
            assert!(fllm_auth_options_set_text(&mut p, 1, Text::view(&account)));
            assert!(!fllm_auth_options_set_text(&mut p, 1, Text::view(&account)));
            fllm_auth_options_set_text(&mut p, 0, Text::view(&session));
            fllm_auth_options_set_flag(&mut p, 0, true);
            fllm_auth_options_set_flag(&mut p, 1, true);
            fllm_auth_options_prepare(&mut p, Text::view(&text("original-socket")), 123);
            fllm_auth_options_set_text(&mut p, 1, Text::view(&text("changed")));
        }
        assert_eq!(
            p.args,
            [
                "--socket",
                "original-socket",
                "--id",
                "123",
                "--start",
                "startplasma-wayland",
                "--user",
                "אב",
                "--autologin",
                "--greeter"
            ]
            .map(text)
        );
        unsafe {
            fllm_auth_options_prepare(&mut p, Text::view(&[]), 0);
        }
        assert!(p.args.is_empty());
    }
    #[test]
    fn helper_locale_keeps_original_split_and_default_behavior() {
        for (source, lang) in [
            ("", "C"),
            ("LC_TIME=he_IL.UTF-8\n", "C"),
            ("LANG=he_IL.UTF-8\nA=x=y\nLANG=en_US.UTF-8\n", "en_US.UTF-8"),
            ("LANG=\n", ""),
        ] {
            let mut p = Environment {
                values: Default::default(),
                scratch: vec![],
            };
            unsafe {
                fllm_auth_locale(&mut p, Text::view(&text(source)));
            }
            assert_eq!(p.get("LANG"), text(lang));
            if source.contains("A=x=y") {
                assert_eq!(p.get("A"), text("x"));
            }
        }
    }
}
