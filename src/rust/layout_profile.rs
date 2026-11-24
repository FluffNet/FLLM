// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
//! Validate greeter XKB profiles without using a user's include paths or
//! environment defaults. The Qt side only translates system catalog names.
use crate::Text;
use std::ffi::{c_char, c_void, CStr, CString};

#[repr(C)]
struct Rules {
    rules: *const c_char,
    model: *const c_char,
    layout: *const c_char,
    variant: *const c_char,
    options: *const c_char,
}
#[link(name = "xkbcommon")]
unsafe extern "C" {
    fn xkb_context_new(flags: u32) -> *mut c_void;
    fn xkb_context_unref(context: *mut c_void);
    fn xkb_context_include_path_append(context: *mut c_void, path: *const c_char) -> i32;
    fn xkb_keymap_new_from_names(
        context: *mut c_void,
        rules: *const Rules,
        flags: u32,
    ) -> *mut c_void;
    fn xkb_keymap_unref(keymap: *mut c_void);
    fn xkb_keymap_num_layouts(keymap: *mut c_void) -> u32;
    fn xkb_keymap_layout_get_name(keymap: *mut c_void, index: u32) -> *const c_char;
}
pub(crate) struct Context(pub(crate) *mut c_void);
impl Drop for Context {
    fn drop(&mut self) {
        unsafe {
            xkb_context_unref(self.0);
        }
    }
}
pub(crate) struct Keymap(pub(crate) *mut c_void);
impl Drop for Keymap {
    fn drop(&mut self) {
        unsafe {
            xkb_keymap_unref(self.0);
        }
    }
}

pub struct LayoutProfile {
    pub(crate) keymap: Keymap,
    model: Vec<u16>,
    variants: Vec<u16>,
    names: Vec<Vec<u16>>,
    codes: Vec<Vec<u16>>,
    qwerty: Vec<bool>,
}
fn identifier(s: &str) -> bool {
    s.len() <= 1024
        && !s.contains("..")
        && s.bytes()
            .all(|c| c.is_ascii_alphanumeric() || b"_:+,.-".contains(&c))
}
pub(crate) fn valid_fields(layout: &str, variants: &str, model: &str, options: &str) -> bool {
    if ![layout, variants, model, options]
        .into_iter()
        .all(identifier)
    {
        return false;
    }
    let ids: Vec<_> = layout.split(',').collect();
    !ids.is_empty()
        && ids.len() <= 32
        && !ids.contains(&"")
        && variants.split(',').count() <= ids.len()
}
pub(crate) fn compile(
    layout: &str,
    variants: &str,
    model: &str,
    options: &str,
) -> Option<LayoutProfile> {
    if !valid_fields(layout, variants, model, options) {
        return None;
    }
    let ids: Vec<_> = layout.split(',').collect();
    let mut vars: Vec<_> = variants.split(',').collect();
    vars.resize(ids.len(), "");
    let model = if model.is_empty() { "pc104" } else { model };
    let variants = vars.join(",");
    let model_c = CString::new(model).ok()?;
    let layout_c = CString::new(layout).ok()?;
    let variants_c = CString::new(variants.as_str()).ok()?;
    let options_c = CString::new(options).ok()?;
    let rules = Rules {
        rules: c"evdev".as_ptr(),
        model: model_c.as_ptr(),
        layout: layout_c.as_ptr(),
        variant: variants_c.as_ptr(),
        options: options_c.as_ptr(),
    };
    unsafe {
        let raw = xkb_context_new(1 | 2); // NO_DEFAULT_INCLUDES | NO_ENVIRONMENT_NAMES
        if raw.is_null() {
            return None;
        }
        let context = Context(raw);
        if xkb_context_include_path_append(context.0, c"/usr/share/X11/xkb".as_ptr()) != 1 {
            return None;
        }
        let raw = xkb_keymap_new_from_names(context.0, &rules, 0);
        if raw.is_null() {
            return None;
        }
        let keymap = Keymap(raw);
        if xkb_keymap_num_layouts(keymap.0) as usize != ids.len() {
            return None;
        }
        let mut names = Vec::with_capacity(ids.len());
        for i in 0..ids.len() {
            let ptr = xkb_keymap_layout_get_name(keymap.0, i as u32);
            if ptr.is_null() {
                return None;
            }
            names.push(
                CStr::from_ptr(ptr)
                    .to_string_lossy()
                    .encode_utf16()
                    .collect(),
            );
        }
        Some(LayoutProfile {
            keymap,
            model: model.encode_utf16().collect(),
            variants: variants.encode_utf16().collect(),
            names,
            codes: ids
                .iter()
                .map(|id| match *id {
                    "us" | "gb" => "EN".into(),
                    "il" => "HE".into(),
                    "ara" => "AR".into(),
                    _ => id.to_ascii_uppercase(),
                })
                .map(|s: String| s.encode_utf16().collect())
                .collect(),
            qwerty: ids
                .iter()
                .zip(vars)
                .map(|(id, v)| *id == "us" && v.is_empty())
                .collect(),
        })
    }
}
#[no_mangle]
pub unsafe extern "C" fn fllm_layout_profile_new(
    layout: Text,
    variants: Text,
    model: Text,
    options: Text,
) -> *mut LayoutProfile {
    let [Some(layout), Some(variants), Some(model), Some(options)] =
        [layout, variants, model, options].map(|s| String::from_utf16(&s.copy()).ok())
    else {
        return std::ptr::null_mut();
    };
    compile(&layout, &variants, &model, &options)
        .map(|p| Box::into_raw(Box::new(p)))
        .unwrap_or(std::ptr::null_mut())
}
#[no_mangle]
pub unsafe extern "C" fn fllm_layout_profile_free(p: *mut LayoutProfile) {
    if !p.is_null() {
        drop(Box::from_raw(p));
    }
}
#[no_mangle]
pub extern "C" fn fllm_layout_profile_count(p: &LayoutProfile) -> usize {
    p.names.len()
}
#[no_mangle]
pub extern "C" fn fllm_layout_profile_text(p: &LayoutProfile, field: u32, index: usize) -> Text {
    Text::view(match field {
        0 => &p.model,
        1 => &p.variants,
        2 => p.names.get(index).map(Vec::as_slice).unwrap_or_default(),
        3 => p.codes.get(index).map(Vec::as_slice).unwrap_or_default(),
        _ => &[],
    })
}
#[no_mangle]
pub extern "C" fn fllm_layout_profile_qwerty(p: &LayoutProfile, index: usize) -> bool {
    p.qwerty.get(index).copied().unwrap_or(false)
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn rejects_injection_and_malformed_profiles_before_loading() {
        for layout in ["", ",us", "us,", "../us", "us\n", "us\0", "us/", "עברית"] {
            assert!(compile(layout, "", "", "").is_none(), "{layout:?}");
        }
        assert!(compile("us", "intl,", "", "").is_none());
        assert!(compile(&vec!["us"; 33].join(","), "", "", "").is_none());
        assert!(compile("us", "", "", &"a".repeat(1025)).is_none());
    }
    #[test]
    fn system_layouts_keep_codes_order_and_catalog_names() {
        let p = compile("us,il,ara", "", "", "").unwrap();
        assert_eq!(String::from_utf16(&p.model).unwrap(), "pc104");
        assert_eq!(String::from_utf16(&p.variants).unwrap(), ",,");
        assert_eq!(
            p.codes
                .iter()
                .map(|v| String::from_utf16(v).unwrap())
                .collect::<Vec<_>>(),
            ["EN", "HE", "AR"]
        );
        assert_eq!(p.qwerty, [true, false, false]);
        assert!(p.names.iter().all(|n| !n.is_empty()));
    }
    #[test]
    fn explicit_variant_and_missing_layout() {
        let p = compile("us", "intl", "pc105", "compose:menu").unwrap();
        assert!(!p.qwerty[0]);
        assert_eq!(p.model, "pc105".encode_utf16().collect::<Vec<_>>());
        assert!(compile("fllm_nonexistent_layout", "", "", "").is_none());
    }
}
