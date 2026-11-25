// SPDX-FileCopyrightText: 2020 David Redondo <kde@david-redondo.de>
// SPDX-FileCopyrightText: 2025 Oliver Beard <olib141@outlook.com>
// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
//! User-side original wallpaper descriptors. KAuth continues transporting the
//! descriptors; the existing privileged Rust writer independently validates them.
use crate::{auth_prompt::Bytes, Text};
use std::{
    fs::{self, File, OpenOptions},
    io::{self, Read},
    os::{fd::AsRawFd, unix::fs::OpenOptionsExt},
    path::{Path, PathBuf},
};
pub struct Sources {
    files: Vec<(Vec<u16>, File)>,
    error: Vec<u16>,
}
fn invalid(message: &str) -> io::Error {
    io::Error::new(io::ErrorKind::InvalidInput, message)
}
fn open_regular(path: &Path) -> io::Result<File> {
    let file = OpenOptions::new()
        .read(true)
        .custom_flags(0x80000 | 0x800)
        .open(path)?;
    if !file.metadata()?.is_file() {
        return Err(invalid("Wallpaper input is not a regular file"));
    }
    Ok(file)
}
impl Sources {
    fn add(&mut self, name: &Path, path: &Path) -> io::Result<()> {
        if self.files.len() >= 1024 {
            return Err(invalid("Wallpaper package exceeds 1024 files"));
        }
        let Some(name) = name.to_str() else {
            return Err(invalid("Wallpaper filename is not valid UTF-8"));
        };
        if name.contains("..") || name.is_empty() || Path::new(name).is_absolute() {
            return Err(invalid("Badly formed wallpaper path"));
        }
        self.files
            .push((name.encode_utf16().collect(), open_regular(path)?));
        Ok(())
    }
    fn collect(&mut self, path: &Path) -> io::Result<()> {
        let base = Path::new(
            path.file_name()
                .ok_or_else(|| invalid("Missing wallpaper filename"))?,
        );
        if path.is_dir() {
            self.add(&base.join("metadata.json"), &path.join("metadata.json"))?;
            for part in ["contents/images", "contents/images_dark"] {
                let directory = path.join(part);
                let entries = match fs::read_dir(&directory) {
                    Ok(v) => v,
                    Err(e) if e.kind() == io::ErrorKind::NotFound => continue,
                    Err(e) => return Err(e),
                };
                let mut files = Vec::new();
                for item in entries {
                    let item = item?;
                    if !item.file_name().to_string_lossy().starts_with('.') && item.path().is_file()
                    {
                        files.push(item.file_name());
                        if files.len() > 1024 {
                            return Err(invalid("Wallpaper package exceeds 1024 files"));
                        }
                    }
                }
                files.sort();
                for name in files {
                    self.add(&base.join(part).join(&name), &directory.join(name))?;
                }
            }
        } else {
            self.add(base, path)?;
        }
        Ok(())
    }
}
#[no_mangle]
pub unsafe extern "C" fn fllm_settings_sources_new(path: Text) -> *mut Sources {
    let mut result = Sources {
        files: Vec::new(),
        error: Vec::new(),
    };
    let status = String::from_utf16(&path.copy())
        .map_err(|_| invalid("Invalid wallpaper path"))
        .and_then(|path| result.collect(&PathBuf::from(path)));
    if let Err(error) = status {
        result.files.clear();
        result.error = error.to_string().encode_utf16().collect();
    }
    Box::into_raw(Box::new(result))
}
#[no_mangle]
pub unsafe extern "C" fn fllm_settings_sources_free(p: *mut Sources) {
    if !p.is_null() {
        drop(Box::from_raw(p));
    }
}
#[no_mangle]
pub extern "C" fn fllm_settings_sources_error(p: &Sources) -> Text {
    Text::view(&p.error)
}
#[no_mangle]
pub extern "C" fn fllm_settings_sources_count(p: &Sources) -> usize {
    p.files.len()
}
#[no_mangle]
pub extern "C" fn fllm_settings_sources_name(p: &Sources, index: usize) -> Text {
    Text::view(p.files.get(index).map(|v| v.0.as_slice()).unwrap_or(&[]))
}
#[no_mangle]
pub extern "C" fn fllm_settings_sources_descriptor(p: &Sources, index: usize) -> i32 {
    p.files.get(index).map_or(-1, |v| v.1.as_raw_fd())
}
pub struct Content {
    value: Vec<u8>,
    error: Vec<u16>,
}
#[no_mangle]
pub unsafe extern "C" fn fllm_settings_content_new(path: Text) -> *mut Content {
    let mut result = Content {
        value: Vec::new(),
        error: Vec::new(),
    };
    let status = (|| {
        let path =
            String::from_utf16(&path.copy()).map_err(|_| invalid("Invalid configuration path"))?;
        let file = open_regular(Path::new(&path))?;
        let mut bytes = Vec::new();
        file.take(1024 * 1024 + 1).read_to_end(&mut bytes)?;
        if bytes.len() > 1024 * 1024 {
            return Err(invalid("Configuration file exceeds 1 MiB"));
        }
        // Preserve original bytes. Qt's existing QTextStream remains the format
        // bridge for UTF-8/UTF-16/UTF-32 BOMs and text newline handling.
        result.value = bytes;
        Ok(())
    })();
    if let Err(error) = status {
        result.error = error.to_string().encode_utf16().collect();
    }
    Box::into_raw(Box::new(result))
}
#[no_mangle]
pub extern "C" fn fllm_settings_content_error(p: &Content) -> Text {
    Text::view(&p.error)
}
#[no_mangle]
pub extern "C" fn fllm_settings_content_bytes(p: &Content) -> Bytes {
    Bytes::view(&p.value)
}
#[no_mangle]
pub unsafe extern "C" fn fllm_settings_content_free(p: *mut Content) {
    if !p.is_null() {
        drop(Box::from_raw(p));
    }
}
#[cfg(test)]
mod tests {
    use super::*;
    use std::{
        io::Seek,
        sync::atomic::{AtomicU64, Ordering},
    };
    static SERIAL: AtomicU64 = AtomicU64::new(0);
    struct Temp(PathBuf);
    impl Temp {
        fn new() -> Self {
            let path = std::env::temp_dir().join(format!(
                "fllm-sources-{}-{}",
                std::process::id(),
                SERIAL.fetch_add(1, Ordering::Relaxed)
            ));
            fs::create_dir(&path).unwrap();
            Self(path)
        }
    }
    impl Drop for Temp {
        fn drop(&mut self) {
            let _ = fs::remove_dir_all(&self.0);
        }
    }
    #[test]
    fn package_and_single_image_keep_original_readable_descriptors() {
        let dir = Temp::new();
        let package = dir.0.join("package");
        fs::create_dir_all(package.join("contents/images")).unwrap();
        fs::create_dir_all(package.join("contents/images_dark")).unwrap();
        for name in [
            "metadata.json",
            "contents/images/תמונה.png",
            "contents/images_dark/dark.png",
            "contents/images/.hidden",
        ] {
            fs::write(package.join(name), name).unwrap();
        }
        let mut source = Sources {
            files: Vec::new(),
            error: Vec::new(),
        };
        source.collect(&package).unwrap();
        assert_eq!(source.files.len(), 3);
        let original = package.join("metadata.json");
        fs::rename(&original, package.join("old")).unwrap();
        fs::write(&original, "replacement").unwrap();
        let mut bytes = String::new();
        source.files[0].1.read_to_string(&mut bytes).unwrap();
        assert_eq!(bytes, "metadata.json");
        for (_, file) in &mut source.files {
            file.rewind().unwrap();
            assert!(file.metadata().unwrap().is_file());
        }
    }
    #[test]
    fn partial_failure_drops_all_original_files_and_text_is_bounded() {
        let dir = Temp::new();
        let package = dir.0.join("package");
        fs::create_dir(&package).unwrap();
        let path: Vec<_> = package.to_str().unwrap().encode_utf16().collect();
        let source = unsafe { Box::from_raw(fllm_settings_sources_new(Text::view(&path))) };
        assert!(source.files.is_empty());
        assert!(!source.error.is_empty());
        let path = dir.0.join("config");
        fs::write(&path, b"\xef\xbb\xbfA=1\r\n").unwrap();
        let name: Vec<_> = path.to_str().unwrap().encode_utf16().collect();
        let content = unsafe { Box::from_raw(fllm_settings_content_new(Text::view(&name))) };
        assert!(content.error.is_empty());
        assert_eq!(content.value, b"\xef\xbb\xbfA=1\r\n");
        File::create(path)
            .unwrap()
            .set_len(1024 * 1024 + 1)
            .unwrap();
        let content = unsafe { Box::from_raw(fllm_settings_content_new(Text::view(&name))) };
        assert!(!content.error.is_empty());
        assert!(content.value.is_empty());
    }
}
