// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
//! Preference validation and display ordering. System KDE parsers remain the
//! format bridge; saved preferences never establish session authority.
use crate::{auth_prompt::Bytes, Text};
#[no_mangle]
pub unsafe extern "C" fn fllm_keyboard_ini_valid(input: Bytes) -> bool {
    if input.len > 65536 || (input.len != 0 && input.data.is_null()) {
        return false;
    }
    let bytes = if input.len == 0 {
        &[]
    } else {
        std::slice::from_raw_parts(input.data, input.len)
    };
    if bytes.contains(&0) {
        return false;
    }
    bytes.split(|c| *c == b'\n').all(|line| {
        let whitespace = |c: &u8| matches!(*c, b' ' | b'\t'..=b'\r');
        let start = line
            .iter()
            .position(|c| !whitespace(c))
            .unwrap_or(line.len());
        let line = &line[start..];
        let end = line
            .iter()
            .rposition(|c| !whitespace(c))
            .map_or(0, |i| i + 1);
        let line = &line[..end];
        line.is_empty()
            || matches!(line[0], b'#' | b';')
            || if line[0] == b'[' {
                line.last() == Some(&b']')
            } else {
                line.contains(&b'=')
            }
    })
}
#[no_mangle]
pub unsafe extern "C" fn fllm_keyboard_fields_valid(
    layout: Text,
    variant: Text,
    model: Text,
    options: Text,
) -> bool {
    let [Some(layout), Some(variant), Some(model), Some(options)] =
        [layout, variant, model, options].map(|text| String::from_utf16(&text.copy()).ok())
    else {
        return false;
    };
    crate::layout_profile::valid_fields(&layout, &variant, &model, &options)
}
#[repr(C)]
pub struct Output {
    index: i32,
    priority: i32,
    enabled: i32,
}
pub struct Setup {
    names: Vec<Vec<u16>>,
    primary: Vec<u16>,
}
#[no_mangle]
pub unsafe extern "C" fn fllm_saved_setup_new(
    names: *const Text,
    name_count: usize,
    outputs: *const Output,
    count: usize,
) -> *mut Setup {
    if name_count > 64
        || (name_count != 0 && names.is_null())
        || (count != 0 && outputs.is_null())
        || count > 262144
    {
        return std::ptr::null_mut();
    }
    let names = if name_count == 0 {
        &[]
    } else {
        std::slice::from_raw_parts(names, name_count)
    };
    let outputs = if count == 0 {
        &[]
    } else {
        std::slice::from_raw_parts(outputs, count)
    };
    let mut result = Setup {
        names: Vec::new(),
        primary: Vec::new(),
    };
    let mut priority = None;
    for output in outputs {
        if !(0..=1).contains(&output.enabled) {
            return std::ptr::null_mut();
        }
        if output.enabled == 0 {
            continue;
        }
        if output.index < 0 || output.priority < 0 {
            return std::ptr::null_mut();
        }
        let Some(name) = names.get(output.index as usize) else {
            return std::ptr::null_mut();
        };
        if name.len == 0 || name.len > 128 {
            return std::ptr::null_mut();
        }
        let name = name.copy();
        if name.contains(&0) || result.names.contains(&name) {
            return std::ptr::null_mut();
        }
        if priority.is_none_or(|p| output.priority < p) {
            priority = Some(output.priority);
            result.primary = name.clone();
        }
        result.names.push(name);
    }
    if result.primary.is_empty() {
        std::ptr::null_mut()
    } else {
        Box::into_raw(Box::new(result))
    }
}
#[no_mangle]
pub unsafe extern "C" fn fllm_saved_setup_free(p: *mut Setup) {
    if !p.is_null() {
        drop(Box::from_raw(p));
    }
}
#[no_mangle]
pub extern "C" fn fllm_saved_setup_count(p: &Setup) -> usize {
    p.names.len()
}
#[no_mangle]
pub extern "C" fn fllm_saved_setup_name(p: &Setup, index: usize, primary: bool) -> Text {
    Text::view(if primary {
        &p.primary
    } else {
        p.names.get(index).map_or(&[], Vec::as_slice)
    })
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn malformed_ini_is_rejected_before_kde_parser() {
        unsafe {
            for bytes in [
                b"[Layout\nUse=true".as_slice(),
                b"[Layout]\nbroken",
                b"[Layout]\nUse=true\0",
            ] {
                assert!(!fllm_keyboard_ini_valid(Bytes::view(bytes)));
            }
            assert!(fllm_keyboard_ini_valid(Bytes::view(
                b"\x0b[Layout]\x0b\n; comment\nUse=true\nLayoutList=us"
            )));
        }
    }
    #[test]
    fn setup_keeps_exact_enabled_output_names_and_stable_priority() {
        unsafe {
            let a: Vec<_> = "DP-1".encode_utf16().collect();
            let b: Vec<_> = "HDMI-A-1".encode_utf16().collect();
            let names = [Text::view(&a), Text::view(&b)];
            let mut outputs = [
                Output {
                    index: 0,
                    priority: 1,
                    enabled: 1,
                },
                Output {
                    index: 1,
                    priority: 0,
                    enabled: 1,
                },
            ];
            let p = fllm_saved_setup_new(names.as_ptr(), 2, outputs.as_ptr(), 2);
            assert!(!p.is_null());
            assert_eq!((*p).primary, b);
            assert_eq!((*p).names.len(), 2);
            fllm_saved_setup_free(p);
            outputs[1].index = 0;
            assert!(fllm_saved_setup_new(names.as_ptr(), 2, outputs.as_ptr(), 2).is_null());
            outputs[1].enabled = 0;
            outputs[0].priority = i32::MAX;
            let p = fllm_saved_setup_new(names.as_ptr(), 2, outputs.as_ptr(), 2);
            assert!(!p.is_null());
            assert_eq!((*p).primary, a);
            fllm_saved_setup_free(p);
            outputs[0].enabled = -1;
            assert!(fllm_saved_setup_new(names.as_ptr(), 2, outputs.as_ptr(), 2).is_null());
        }
    }
}

fn locale_token(name: &str) -> bool {
    (1..=80).contains(&name.len())
        && name.as_bytes()[0].is_ascii_alphabetic()
        && name
            .bytes()
            .all(|b| b.is_ascii_alphanumeric() || b"_@.-".contains(&b))
}
pub struct Languages {
    names: Vec<Vec<u16>>,
}
#[no_mangle]
pub unsafe extern "C" fn fllm_languages_new(preference: Text) -> *mut Languages {
    let parsed = String::from_utf16(&preference.copy())
        .ok()
        .and_then(|value| {
            let requested: Vec<_> = value.split(':').filter(|v| !v.is_empty()).collect();
            if requested.len() > 16 || !requested.iter().all(|s| locale_token(s)) {
                return None;
            }
            let names = requested
                .into_iter()
                .map(|value| {
                    let mut name = String::new();
                    let mut encoding = false;
                    for c in value.chars() {
                        if c == '@' {
                            encoding = false;
                        }
                        if c == '.' {
                            encoding = true;
                        }
                        if !encoding {
                            name.push(c);
                        }
                    }
                    if name == "C" || name == "POSIX" {
                        name = "en_US".into();
                    }
                    name.encode_utf16().collect()
                })
                .collect();
            Some(names)
        })
        .unwrap_or_default();
    Box::into_raw(Box::new(Languages { names: parsed }))
}
#[no_mangle]
pub unsafe extern "C" fn fllm_languages_free(p: *mut Languages) {
    if !p.is_null() {
        drop(Box::from_raw(p));
    }
}
#[no_mangle]
pub extern "C" fn fllm_languages_count(p: &Languages) -> usize {
    p.names.len()
}
#[no_mangle]
pub extern "C" fn fllm_languages_name(p: &Languages, index: usize) -> Text {
    Text::view(p.names.get(index).map_or(&[], Vec::as_slice))
}
#[no_mangle]
pub unsafe extern "C" fn fllm_locale_token_valid(name: Text) -> bool {
    String::from_utf16(&name.copy()).is_ok_and(|name| locale_token(&name))
}
#[no_mangle]
pub unsafe extern "C" fn fllm_date_locale_supported(name: Text, known_locale: bool) -> bool {
    String::from_utf16(&name.copy()).is_ok_and(|name| {
        locale_token(&name) && (known_locale || matches!(name.as_str(), "C" | "C.UTF-8" | "POSIX"))
    })
}
#[no_mangle]
pub unsafe extern "C" fn fllm_shortcut_entry_allowed(
    name: Text,
    value: Text,
    existing: usize,
) -> bool {
    if name.len > 256 || value.len > 256 || existing >= 34 {
        return false;
    }
    String::from_utf16(&name.copy()).is_ok_and(|name| {
        matches!(
            name.as_str(),
            "Switch to Next Keyboard Layout" | "Switch to Last-Used Keyboard Layout"
        ) || name.starts_with("Switch keyboard layout to ")
    })
}
#[cfg(test)]
mod locale_tests {
    use super::*;
    fn names(s: &str) -> Vec<String> {
        let input: Vec<_> = s.encode_utf16().collect();
        unsafe {
            let p = fllm_languages_new(Text::view(&input));
            let result = (*p)
                .names
                .iter()
                .map(|v| String::from_utf16(v).unwrap())
                .collect();
            fllm_languages_free(p);
            result
        }
    }
    #[test]
    fn local_language_order_codesets_and_rtl_names_survive() {
        assert_eq!(
            names("he_IL.UTF-8:en_US.UTF-8::sr_RS.UTF-8@latin:C:POSIX"),
            ["he_IL", "en_US", "sr_RS@latin", "en_US", "en_US"]
        );
        assert!(names("he_IL:../../other").is_empty());
        assert!(names("he_IL:\0en_US").is_empty());
        assert!(names(&["he_IL"; 17].join(":")).is_empty());
        assert_eq!(names(&["he_IL"; 16].join(":")).len(), 16);
    }
}
