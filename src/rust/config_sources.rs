// SPDX-FileCopyrightText: 2026 David Edmundson <davidedmundson@kde.org>
// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
//! Configuration-source discovery. KDE retains parsing and locale collation;
//! this does not change source precedence or treat discovery as identity proof.
use crate::Text;
use std::{fs, path::Path};
pub struct Sources(Vec<(Vec<u16>, Vec<u16>)>);
impl Sources {
    fn directory(path: &Path) -> Self {
        let mut rows = Vec::new();
        if let Ok(entries) = fs::read_dir(path) {
            for entry in entries.flatten() {
                let name = entry.file_name();
                let name = name.to_string_lossy();
                if !name.starts_with('.') && entry.path().is_file() {
                    rows.push((
                        name.encode_utf16().collect(),
                        entry.path().to_string_lossy().encode_utf16().collect(),
                    ));
                }
            }
        }
        Self(rows)
    }
}
#[no_mangle]
pub unsafe extern "C" fn fllm_config_sources_new(
    directory: Text,
    compare: extern "C" fn(Text, Text) -> i32,
) -> *mut Sources {
    let mut sources = String::from_utf16(&directory.copy())
        .ok()
        .map_or(Sources(Vec::new()), |path| {
            Sources::directory(Path::new(&path))
        });
    sources
        .0
        .sort_by(|a, b| compare(Text::view(&a.0), Text::view(&b.0)).cmp(&0));
    Box::into_raw(Box::new(sources))
}
#[no_mangle]
pub unsafe extern "C" fn fllm_config_sources_free(p: *mut Sources) {
    if !p.is_null() {
        drop(Box::from_raw(p));
    }
}
#[no_mangle]
pub extern "C" fn fllm_config_sources_count(p: &Sources) -> usize {
    p.0.len()
}
#[no_mangle]
pub extern "C" fn fllm_config_sources_at(p: &Sources, index: usize) -> Text {
    Text::view(p.0.get(index).map_or(&[], |row| row.1.as_slice()))
}
