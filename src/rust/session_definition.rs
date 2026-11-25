// SPDX-FileCopyrightText: 2025 David Edmundson <davidedmundson@kde.org>
// SPDX-FileCopyrightText: 2015 Pier Luigi Fiorini <pierluigi.fiorini@gmail.com>
// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
//! One selected desktop definition. KDE remains the .desktop parser; copied
//! definitions retain their original values independently of its shared cache.
use crate::Text;
pub struct Definition {
    kind: u32,
    loaded: bool,
    fields: [Vec<u16>; 6],
}
impl Definition {
    fn new(kind: u32, name: Vec<u16>) -> Self {
        let (prefix, session_type) = match kind {
            0 => ("/xsessions/", "x11"),
            1 => ("/wayland-sessions/", "wayland"),
            _ => ("", ""),
        };
        let mut lookup = Vec::new();
        if !prefix.is_empty() {
            lookup.extend(prefix.encode_utf16());
            lookup.extend(&name);
            let suffix = ".desktop".encode_utf16().collect::<Vec<_>>();
            if !name.ends_with(&suffix) {
                lookup.extend(suffix);
            }
        }
        Self {
            kind,
            loaded: false,
            fields: [
                lookup,
                Vec::new(),
                Vec::new(),
                Vec::new(),
                Vec::new(),
                session_type.encode_utf16().collect(),
            ],
        }
    }
}
#[no_mangle]
pub unsafe extern "C" fn fllm_session_definition_new(kind: u32, name: Text) -> *mut Definition {
    Box::into_raw(Box::new(Definition::new(kind, name.copy())))
}
#[no_mangle]
pub unsafe extern "C" fn fllm_session_definition_free(p: *mut Definition) {
    if !p.is_null() {
        drop(Box::from_raw(p));
    }
}
#[no_mangle]
pub extern "C" fn fllm_session_definition_value(p: &Definition, field: u32) -> u32 {
    match field {
        0 => u32::from(p.loaded),
        1 => p.kind,
        _ => 0,
    }
}
#[no_mangle]
pub extern "C" fn fllm_session_definition_text(p: &Definition, field: usize) -> Text {
    Text::view(p.fields.get(field).map_or(&[], Vec::as_slice))
}
#[no_mangle]
pub unsafe extern "C" fn fllm_session_definition_load(
    p: &mut Definition,
    file: Text,
    name: Text,
    command: Text,
    desktops: Text,
) -> bool {
    if p.loaded || p.fields[0].is_empty() {
        return false;
    }
    for (i, value) in [(1, name), (2, file), (3, command), (4, desktops)] {
        p.fields[i] = value.copy();
    }
    p.loaded = true;
    true
}
#[cfg(test)]
mod tests {
    use super::*;
    fn text(s: &str) -> Vec<u16> {
        s.encode_utf16().collect()
    }
    #[test]
    fn original_suffix_paths_and_types_are_preserved() {
        for (kind, prefix, typ) in [
            (0, "/xsessions/", "x11"),
            (1, "/wayland-sessions/", "wayland"),
        ] {
            for name in ["plasma", "plasma.desktop", "עברית", "a.DESKTOP", ""] {
                let p = Definition::new(kind, text(name));
                let suffix = if name.ends_with(".desktop") {
                    ""
                } else {
                    ".desktop"
                };
                assert_eq!(p.fields[0], text(&format!("{prefix}{name}{suffix}")));
                assert_eq!(p.fields[5], text(typ));
                assert!(!p.loaded);
            }
        }
        assert!(Definition::new(2, text("plasma")).fields[0].is_empty());
    }
    #[test]
    fn selected_definition_cannot_be_rebound_after_loading() {
        let mut p = Definition::new(1, text("original"));
        let original = text("original");
        let changed = text("replacement");
        unsafe {
            assert!(fllm_session_definition_load(
                &mut p,
                Text::view(&original),
                Text::view(&original),
                Text::view(&original),
                Text::view(&original)
            ));
            assert!(!fllm_session_definition_load(
                &mut p,
                Text::view(&changed),
                Text::view(&changed),
                Text::view(&changed),
                Text::view(&changed)
            ));
        }
        assert!(p.loaded);
        for field in 1..5 {
            assert_eq!(p.fields[field], original);
        }
        let mut unknown = Definition::new(99, text("unknown"));
        unsafe {
            assert!(!fllm_session_definition_load(
                &mut unknown,
                Text::view(&original),
                Text::view(&original),
                Text::view(&original),
                Text::view(&original)
            ));
        }
    }
}
