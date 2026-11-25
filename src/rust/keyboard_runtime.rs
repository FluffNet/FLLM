// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
//! Exact greeter-local KWin configuration payload. Qt retains QSaveFile atomic
//! replacement and KDE's notification transport. User settings are never changed.
use crate::{auth_prompt::Bytes, Text};
pub struct Runtime {
    options: Vec<u16>,
    bytes: Vec<u8>,
}
fn prepare(layout: &str, variant: &str, model: &str, options: &str) -> Option<Runtime> {
    if !crate::layout_profile::valid_fields(layout, variant, model, options) {
        return None;
    }
    let mut options: Vec<_> = options.split(',').filter(|s| !s.is_empty()).collect();
    for option in ["grp:alt_shift_toggle", "grp:win_space_toggle"] {
        if !options.contains(&option) {
            options.push(option);
        }
    }
    let options = options.join(",");
    let mut bytes = b"[Layout]\nUse=true\nResetOldOptions=true\nSwitchMode=Global\n".to_vec();
    for (key, value) in [
        ("LayoutList", layout),
        ("VariantList", variant),
        ("Model", model),
        ("Options", &options),
    ] {
        bytes.extend_from_slice(key.as_bytes());
        bytes.push(b'=');
        bytes.extend_from_slice(value.as_bytes());
        bytes.push(b'\n');
    }
    Some(Runtime {
        options: options.encode_utf16().collect(),
        bytes,
    })
}
#[no_mangle]
pub unsafe extern "C" fn fllm_keyboard_runtime_new(
    layout: Text,
    variant: Text,
    model: Text,
    options: Text,
) -> *mut Runtime {
    let [Ok(layout), Ok(variant), Ok(model), Ok(options)] =
        [layout, variant, model, options].map(|v| String::from_utf16(&v.copy()))
    else {
        return std::ptr::null_mut();
    };
    prepare(&layout, &variant, &model, &options)
        .map_or(std::ptr::null_mut(), |p| Box::into_raw(Box::new(p)))
}
#[no_mangle]
pub unsafe extern "C" fn fllm_keyboard_runtime_free(p: *mut Runtime) {
    if !p.is_null() {
        drop(Box::from_raw(p));
    }
}
#[no_mangle]
pub extern "C" fn fllm_keyboard_runtime_bytes(p: &Runtime) -> Bytes {
    Bytes::view(&p.bytes)
}
#[no_mangle]
pub extern "C" fn fllm_keyboard_runtime_options(p: &Runtime) -> Text {
    Text::view(&p.options)
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn original_field_order_and_option_precedence_with_no_duplicate_defaults() {
        let p = prepare(
            "il,us",
            "basic,intl",
            "pc105",
            "compose:ralt,grp:win_space_toggle",
        )
        .unwrap();
        assert_eq!(p.bytes,b"[Layout]\nUse=true\nResetOldOptions=true\nSwitchMode=Global\nLayoutList=il,us\nVariantList=basic,intl\nModel=pc105\nOptions=compose:ralt,grp:win_space_toggle,grp:alt_shift_toggle\n");
        let p = prepare("us", "", "pc104", "").unwrap();
        assert_eq!(
            String::from_utf16(&p.options).unwrap(),
            "grp:alt_shift_toggle,grp:win_space_toggle"
        );
        for bad in [
            "grp:win_space_toggle\nUse=false",
            "../../other",
            "bad\0option",
        ] {
            assert!(prepare("us", "", "pc104", bad).is_none());
        }
    }
}

// KDE supplies standard-location precedence; Rust performs the existing first
// directory selection. No fallback overwrites a caller's layout path.
pub struct LayoutPath(Vec<u16>);
#[no_mangle]
pub unsafe extern "C" fn fllm_keyboard_layout_path(
    paths: *const Text,
    count: usize,
    use_qt: bool,
    greeter: bool,
) -> *mut LayoutPath {
    let mut result = Vec::new();
    if !use_qt && count != 0 {
        for path in std::slice::from_raw_parts(paths, count) {
            let Ok(base) = String::from_utf16(&path.copy()) else {
                continue;
            };
            let name = format!(
                "{base}/plasma/keyboard/{}",
                if greeter {
                    "greeter-layouts"
                } else {
                    "layouts"
                }
            );
            if std::path::Path::new(&name).is_dir() {
                result = name.encode_utf16().collect();
                break;
            }
        }
    }
    Box::into_raw(Box::new(LayoutPath(result)))
}
#[no_mangle]
pub extern "C" fn fllm_keyboard_layout_text(p: &LayoutPath) -> Text {
    Text::view(&p.0)
}
#[no_mangle]
pub unsafe extern "C" fn fllm_keyboard_layout_free(p: *mut LayoutPath) {
    if !p.is_null() {
        drop(Box::from_raw(p));
    }
}
#[cfg(test)]
mod layout_tests {
    use super::*;
    #[test]
    fn original_location_precedence_role_and_override() {
        let root = std::env::temp_dir().join(format!("fllm-layout-path-{}", std::process::id()));
        let first = root.join("first");
        let second = root.join("second");
        std::fs::create_dir_all(first.join("plasma/keyboard/layouts")).unwrap();
        std::fs::create_dir_all(second.join("plasma/keyboard/greeter-layouts")).unwrap();
        let a: Vec<_> = first.to_str().unwrap().encode_utf16().collect();
        let b: Vec<_> = second.to_str().unwrap().encode_utf16().collect();
        let paths = [Text::view(&a), Text::view(&b)];
        unsafe {
            let normal = Box::from_raw(fllm_keyboard_layout_path(paths.as_ptr(), 2, false, false));
            let greeter = Box::from_raw(fllm_keyboard_layout_path(paths.as_ptr(), 2, false, true));
            assert_eq!(
                String::from_utf16(&normal.0).unwrap(),
                first.join("plasma/keyboard/layouts").to_str().unwrap()
            );
            assert_eq!(
                String::from_utf16(&greeter.0).unwrap(),
                second
                    .join("plasma/keyboard/greeter-layouts")
                    .to_str()
                    .unwrap()
            );
            assert!(
                Box::from_raw(fllm_keyboard_layout_path(paths.as_ptr(), 2, true, false))
                    .0
                    .is_empty()
            );
            assert!(
                Box::from_raw(fllm_keyboard_layout_path(std::ptr::null(), 0, false, false))
                    .0
                    .is_empty()
            );
        }
        std::fs::remove_dir_all(root).unwrap();
    }
}
