// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
//! Read-only user preferences, rooted in one NSS-derived home/config directory.
//! This data is presentation policy and never grants session or login authority.
use crate::{auth_prompt::Bytes, identity, Text};
use std::{
    ffi::{c_char, c_int, CString},
    fs::File,
    io::Read,
    os::{
        fd::{AsRawFd, FromRawFd},
        unix::fs::MetadataExt,
    },
};
unsafe extern "C" {
    fn openat(directory: c_int, path: *const c_char, flags: c_int, ...) -> c_int;
}
#[repr(C)]
#[derive(Clone, Copy)]
pub struct OpenFlags {
    directory: i32,
    nofollow: i32,
    cloexec: i32,
    nonblock: i32,
}
pub struct ConfigFiles {
    directory: File,
    uid: u32,
    flags: OpenFlags,
    bytes: Vec<u8>,
}
fn open(directory: i32, path: &std::ffi::CStr, flags: i32) -> Option<File> {
    let fd = unsafe { openat(directory, path.as_ptr(), flags) };
    if fd < 0 {
        None
    } else {
        Some(unsafe { File::from_raw_fd(fd) })
    }
}
impl ConfigFiles {
    fn owned(&self, name: &std::ffi::CStr, limit: usize) -> Vec<u8> {
        let Some(file) = open(
            self.directory.as_raw_fd(),
            name,
            self.flags.nofollow | self.flags.cloexec | self.flags.nonblock,
        ) else {
            return Vec::new();
        };
        let Ok(meta) = file.metadata() else {
            return Vec::new();
        };
        if !meta.is_file() || meta.uid() != self.uid || meta.len() > limit as u64 {
            return Vec::new();
        }
        let mut bytes = Vec::new();
        if file.take(limit as u64 + 1).read_to_end(&mut bytes).is_err() || bytes.len() > limit {
            return Vec::new();
        }
        bytes
    }
}
#[no_mangle]
pub unsafe extern "C" fn fllm_config_files_new(user: Text, flags: OpenFlags) -> *mut ConfigFiles {
    if user.len == 0
        || user.len > 256
        || flags.directory == 0
        || flags.nofollow == 0
        || flags.cloexec == 0
        || flags.nonblock == 0
    {
        return std::ptr::null_mut();
    }
    let Ok(user) = String::from_utf16(&user.copy()) else {
        return std::ptr::null_mut();
    };
    let Ok(user) = CString::new(user) else {
        return std::ptr::null_mut();
    };
    let Some(identity) = identity::lookup(&user) else {
        return std::ptr::null_mut();
    };
    if identity.uid == 0 {
        return std::ptr::null_mut();
    }
    let Ok(home) = CString::new(identity.home) else {
        return std::ptr::null_mut();
    };
    // A home path comes only from the exact NSS result, never the requester.
    // It must be absolute, so no dependency on the daemon's working directory.
    if !home.as_bytes().starts_with(b"/") {
        return std::ptr::null_mut();
    }
    let dir_flags = flags.directory | flags.nofollow | flags.cloexec;
    let Some(home) = open(-100, &home, dir_flags) else {
        return std::ptr::null_mut();
    };
    let Some(directory) = open(home.as_raw_fd(), c".config", dir_flags) else {
        return std::ptr::null_mut();
    };
    Box::into_raw(Box::new(ConfigFiles {
        directory,
        uid: identity.uid,
        flags,
        bytes: Vec::new(),
    }))
}
#[no_mangle]
pub unsafe extern "C" fn fllm_config_files_free(p: *mut ConfigFiles) {
    if !p.is_null() {
        drop(Box::from_raw(p));
    }
}
#[no_mangle]
pub extern "C" fn fllm_config_files_read(p: &mut ConfigFiles, field: u32) -> Bytes {
    let (name, limit) = match field {
        0 => (c"kxkbrc", 65536),
        1 => (c"kglobalshortcutsrc", 262144),
        2 => (c"plasma-localerc", 65536),
        3 => (c"kwinoutputconfig.json", 262144),
        _ => {
            p.bytes.clear();
            return Bytes::view(&[]);
        }
    };
    p.bytes = p.owned(name, limit);
    Bytes::view(&p.bytes)
}
#[cfg(test)]
mod tests {
    use super::*;
    use std::{
        fs,
        os::unix::fs::{symlink, PermissionsExt},
    };
    #[test]
    fn original_directory_and_regular_owned_bounded_files_only() {
        let path = std::env::temp_dir().join(format!("fllm-preferences-{}", std::process::id()));
        fs::create_dir(&path).unwrap();
        fs::set_permissions(&path, fs::Permissions::from_mode(0o700)).unwrap();
        let flags = OpenFlags {
            directory: 0o200000,
            nofollow: 0o400000,
            cloexec: 0o2000000,
            nonblock: 0o4000,
        };
        let directory = File::open(&path).unwrap();
        let uid = directory.metadata().unwrap().uid();
        let mut p = ConfigFiles {
            directory,
            uid,
            flags,
            bytes: Vec::new(),
        };
        fs::write(path.join("kxkbrc"), b"[Layout]\nUse=true\nLayoutList=us").unwrap();
        fllm_config_files_read(&mut p, 0);
        assert!(!p.bytes.is_empty());
        fs::rename(path.join("kxkbrc"), path.join("original")).unwrap();
        symlink("original", path.join("kxkbrc")).unwrap();
        fllm_config_files_read(&mut p, 0);
        assert!(p.bytes.is_empty());
        fs::remove_file(path.join("kxkbrc")).unwrap();
        fs::create_dir(path.join("kxkbrc")).unwrap();
        fllm_config_files_read(&mut p, 0);
        assert!(p.bytes.is_empty());
        fs::remove_dir(path.join("kxkbrc")).unwrap();
        fs::write(path.join("kxkbrc"), vec![b'a'; 65537]).unwrap();
        fllm_config_files_read(&mut p, 0);
        assert!(p.bytes.is_empty());
        fs::write(path.join("kxkbrc"), b"fixture").unwrap();
        p.uid = uid.wrapping_add(1);
        fllm_config_files_read(&mut p, 0);
        assert!(p.bytes.is_empty());
        p.uid = uid;
        let moved = path.with_extension("moved");
        fs::rename(&path, &moved).unwrap();
        fs::create_dir(&path).unwrap();
        fs::write(path.join("kxkbrc"), b"substitute").unwrap();
        fllm_config_files_read(&mut p, 0);
        assert_eq!(p.bytes, b"fixture");
        drop(p);
        fs::remove_dir_all(&path).unwrap();
        fs::remove_dir_all(&moved).unwrap();
    }
}
