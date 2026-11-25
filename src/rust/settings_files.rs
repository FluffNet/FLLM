// SPDX-FileCopyrightText: 2019 Filip Fila <filipfila.kde@gmail.com>
// SPDX-FileCopyrightText: 2013 Reza Fatahilah Shah <rshah0385@kireihana.com>
// SPDX-FileCopyrightText: 2011, 2012 David Edmundson <kde@davidedmundson.co.uk>
// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
//! KAuth's existing fixed operations. Descriptor ownership, bounded copying,
//! privilege drop and filesystem errors stay in Rust; Qt only decodes QVariant.
use crate::{auth_prompt::Bytes, identity, Text};
use std::{
    collections::BTreeMap,
    ffi::{c_char, c_int, CString, OsStr},
    fs::{self, File, OpenOptions},
    io::{self, Read, Write},
    os::{
        fd::{AsRawFd, BorrowedFd, FromRawFd},
        unix::{
            ffi::OsStrExt,
            fs::{MetadataExt, OpenOptionsExt, PermissionsExt},
        },
    },
    path::{Path, PathBuf},
    ptr,
};
const DIRECTORY: i32 = 0x10000;
const NOFOLLOW: i32 = 0x20000;
const CLOEXEC: i32 = 0x80000;
const PATH_ONLY: i32 = 0x200000;
const AT_EMPTY_PATH: i32 = 0x1000;
const CONFIG_LIMIT: usize = 1024 * 1024;
const SYNC_NAMES: [&str; 7] = [
    "kxkbrc",
    "kdeglobals",
    "plasmarc",
    "plasma-localerc",
    "kcminputrc",
    "kwinoutputconfig.json",
    "fontconfig/fonts.conf",
];
#[repr(C)]
struct OpenHow {
    flags: u64,
    mode: u64,
    resolve: u64,
}
unsafe extern "C" {
    #[cfg(any(target_arch = "x86_64", target_arch = "aarch64"))]
    fn syscall(number: std::ffi::c_long, ...) -> std::ffi::c_long;
    fn fchownat(fd: c_int, path: *const c_char, uid: u32, gid: u32, flags: c_int) -> c_int;
    fn fcntl(fd: c_int, command: c_int, ...) -> c_int;
    fn getuid() -> u32;
    fn fork() -> c_int;
    fn setgroups(count: usize, groups: *const u32) -> c_int;
    fn setgid(gid: u32) -> c_int;
    fn setuid(uid: u32) -> c_int;
    fn waitpid(pid: c_int, status: *mut c_int, options: c_int) -> c_int;
    fn _exit(status: c_int) -> !;
}
#[repr(C)]
pub struct ConfigEntry {
    name: Text,
    content: Bytes,
}
#[repr(C)]
pub struct WallpaperEntry {
    name: Text,
    descriptor: i32,
}
fn invalid(message: &str) -> io::Error {
    io::Error::new(io::ErrorKind::InvalidInput, message)
}
fn open_beneath(parent: &File, name: &OsStr, flags: i32, mode: u64) -> io::Result<File> {
    let name = CString::new(name.as_bytes()).map_err(|_| invalid("NUL in relative path"))?;
    let how = OpenHow {
        flags: (flags | CLOEXEC) as u64,
        mode,
        resolve: 0x08 | 0x02,
    }; // BENEATH | NO_MAGICLINKS
       // Linux x86_64/aarch64 use the same openat2 syscall and structure ABI.
    #[cfg(any(target_arch = "x86_64", target_arch = "aarch64"))]
    let fd = unsafe {
        syscall(
            437,
            parent.as_raw_fd(),
            name.as_ptr(),
            &how,
            std::mem::size_of::<OpenHow>(),
        )
    };
    #[cfg(not(any(target_arch = "x86_64", target_arch = "aarch64")))]
    {
        let _ = (parent, name, how);
        return Err(io::Error::new(
            io::ErrorKind::Unsupported,
            "openat2 ABI unavailable on this architecture",
        ));
    }
    #[cfg(any(target_arch = "x86_64", target_arch = "aarch64"))]
    {
        if fd < 0 {
            return Err(io::Error::last_os_error());
        }
        Ok(unsafe { File::from_raw_fd(fd as i32) })
    }
}

fn open_directory(path: &Path) -> io::Result<File> {
    OpenOptions::new()
        .read(true)
        .custom_flags(DIRECTORY | NOFOLLOW | CLOEXEC)
        .open(path)
}
fn descriptor_path(file: &File) -> PathBuf {
    PathBuf::from(format!("/proc/self/fd/{}", file.as_raw_fd()))
}
fn adjust_directory(root: File, uid: u32, gid: u32, depth: usize) -> io::Result<()> {
    if depth > 128 {
        return Err(invalid("Greeter directory nesting exceeds 128 levels"));
    }
    for entry in fs::read_dir(descriptor_path(&root))? {
        let name = entry?.file_name();
        let pinned = open_beneath(&root, &name, PATH_ONLY | NOFOLLOW, 0)?;
        let metadata = pinned.metadata()?;
        if metadata.file_type().is_symlink() {
            continue;
        }
        if metadata.is_dir() {
            // Open the retained inode, not the mutable directory entry again.
            let directory = OpenOptions::new()
                .read(true)
                .custom_flags(DIRECTORY | CLOEXEC)
                .open(descriptor_path(&pinned))?;
            let current = directory.metadata()?;
            if current.dev() != metadata.dev() || current.ino() != metadata.ino() {
                return Err(invalid("Retained directory identity changed"));
            }
            adjust_directory(directory, uid, gid, depth + 1)?;
        }
        if unsafe { fchownat(pinned.as_raw_fd(), c"".as_ptr(), uid, gid, AT_EMPTY_PATH) } != 0 {
            return Err(io::Error::last_os_error());
        }
    }
    Ok(())
}
fn remove_directory(path: &Path) -> io::Result<()> {
    match fs::remove_dir_all(path) {
        Ok(()) => Ok(()),
        Err(e) if e.kind() == io::ErrorKind::NotFound => Ok(()),
        Err(e) => Err(e),
    }
}
fn mkdir(path: &Path) -> io::Result<()> {
    if path.is_dir() {
        return Ok(());
    }
    fs::create_dir(path)?;
    fs::set_permissions(path, fs::Permissions::from_mode(0o755))
}
fn write_config(path: &Path, bytes: &[u8]) -> io::Result<()> {
    let mut file = OpenOptions::new()
        .write(true)
        .create(true)
        .truncate(true)
        .mode(0o644)
        .open(path)?;
    file.write_all(bytes)?;
    file.set_permissions(fs::Permissions::from_mode(0o644))?;
    file.flush()
}
fn sync(home: &Path, entries: &BTreeMap<String, Vec<u8>>) -> io::Result<()> {
    remove_directory(&home.join(".cache"))?;
    let config = home.join(".config");
    mkdir(&config)?;
    mkdir(&config.join("fontconfig"))?;
    for name in SYNC_NAMES {
        let path = config.join(name);
        if let Some(content) = entries.get(name) {
            write_config(&path, content)?;
        } else {
            match fs::remove_file(path) {
                Ok(()) => (),
                Err(e) if e.kind() == io::ErrorKind::NotFound => (),
                Err(e) => return Err(e),
            }
        }
    }
    Ok(())
}
fn reset(home: &Path) -> io::Result<()> {
    remove_directory(&home.join(".cache"))?;
    remove_directory(&home.join(".config"))
}
fn wallpaper_name(name: &str) -> bool {
    !name.is_empty()
        && !name.contains("..")
        && !name.contains('\0')
        && !Path::new(name).is_absolute()
}
fn regular_descriptor(fd: i32) -> io::Result<File> {
    let flags = unsafe { fcntl(fd, 3) }; // F_GETFL
    if flags < 0 || flags & PATH_ONLY != 0 || flags & 3 == 1 {
        return Err(invalid("Wallpaper descriptor is not readable file data"));
    }
    let borrowed = unsafe { BorrowedFd::borrow_raw(fd) };
    let file = File::from(borrowed.try_clone_to_owned()?);
    if !file.metadata()?.is_file() {
        return Err(invalid("Wallpaper descriptor is not a regular file"));
    }
    Ok(file)
}
fn wallpapers(home: &Path, inputs: &mut [(String, File)]) -> io::Result<()> {
    let directory = home.join("wallpapers");
    remove_directory(&directory)?;
    mkdir(&directory)?;
    let root = open_directory(&directory)?;
    for (name, input) in inputs {
        if !wallpaper_name(name) {
            return Err(invalid("Badly formed wallpaper path"));
        }
        let path = Path::new(name);
        if let Some(parent) = path.parent() {
            fs::create_dir_all(directory.join(parent))?;
        }
        let mut output = open_beneath(&root, path.as_os_str(), 1 | 0x40 | 0x200, 0o644)?; // WRONLY | CREAT | TRUNC
        copy_payload(input, &mut output)?;
    }
    Ok(())
}
// Fixed-size storage regardless of wallpaper size; short writes and interrupted
// reads must never turn an incomplete copy into success.
fn copy_payload(input: &mut impl Read, output: &mut impl Write) -> io::Result<()> {
    let mut bytes = [0u8; 8192];
    loop {
        let count = match input.read(&mut bytes) {
            Err(error) if error.kind() == io::ErrorKind::Interrupted => continue,
            result => result?,
        };
        if count == 0 {
            break;
        }
        output.write_all(&bytes[..count])?;
    }
    output.flush()
}
unsafe fn worker(uid: u32, gid: u32, work: impl FnOnce() -> io::Result<()>) -> io::Result<()> {
    let pid = fork();
    if pid < 0 {
        return Err(io::Error::last_os_error());
    }
    if pid == 0 {
        if setgroups(0, ptr::null()) != 0 || setgid(gid) != 0 || setuid(uid) != 0 {
            _exit(1);
        }
        // No Qt/KDE code or logging runs in the forked credential-dropped child.
        _exit(if work().is_ok() { 0 } else { 1 });
    }
    let mut status = 0;
    loop {
        let result = waitpid(pid, &mut status, 0);
        if result == pid {
            break;
        }
        if result < 0 && io::Error::last_os_error().kind() == io::ErrorKind::Interrupted {
            continue;
        }
        return Err(io::Error::last_os_error());
    }
    if status == 0 {
        Ok(())
    } else {
        Err(io::Error::other("Original greeter settings worker failed"))
    }
}
#[no_mangle]
pub unsafe extern "C" fn fllm_settings_apply(
    operation: u32,
    config_path: Text,
    configuration: Bytes,
    entries: *const ConfigEntry,
    count: usize,
    images: *const WallpaperEntry,
    image_count: usize,
) -> bool {
    let apply = || -> io::Result<()> {
        if getuid() != 0 || operation > 2 {
            return Err(invalid("KAuth root helper required"));
        }
        let account = identity::lookup(c"flufflinuxlogin")
            .ok_or_else(|| invalid("Cannot resolve greeter account"))?;
        if account.home.is_empty() {
            return Err(invalid("Greeter home is empty"));
        }
        let home = Path::new(OsStr::from_bytes(&account.home));
        if configuration.len > CONFIG_LIMIT {
            return Err(invalid("Config size is greater than 1 MiB"));
        }
        if count > SYNC_NAMES.len()
            || (count > 0 && entries.is_null())
            || (image_count > 0 && images.is_null())
            || (configuration.len > 0 && configuration.data.is_null())
        {
            return Err(invalid("Invalid settings payload"));
        }
        let mut copied = BTreeMap::new();
        if count > 0 {
            for entry in std::slice::from_raw_parts(entries, count) {
                let name = String::from_utf16_lossy(&entry.name.copy());
                if !SYNC_NAMES.contains(&name.as_str())
                    || (entry.content.len > 0 && entry.content.data.is_null())
                {
                    return Err(invalid("Invalid greeter configuration entry"));
                }
                let bytes = if entry.content.len == 0 {
                    Vec::new()
                } else {
                    std::slice::from_raw_parts(entry.content.data, entry.content.len).to_vec()
                };
                copied.insert(name, bytes);
            }
        }
        let mut wallpapers_owned = Vec::new();
        if image_count > 0 {
            for image in std::slice::from_raw_parts(images, image_count) {
                let name = String::from_utf16_lossy(&image.name.copy());
                if !wallpaper_name(&name) {
                    return Err(invalid("Badly formed wallpaper path"));
                }
                wallpapers_owned.push((name, regular_descriptor(image.descriptor)?));
            }
        }
        if operation == 2 {
            let path = String::from_utf16_lossy(&config_path.copy());
            let data = if configuration.len == 0 {
                &[]
            } else {
                std::slice::from_raw_parts(configuration.data, configuration.len)
            };
            write_config(Path::new(&path), data)?;
        }
        adjust_directory(open_directory(home)?, account.uid, account.gid, 0)?;
        worker(account.uid, account.gid, || match operation {
            0 => sync(home, &copied),
            1 => reset(home),
            2 => wallpapers(home, &mut wallpapers_owned),
            _ => unreachable!(),
        })
    };
    match apply() {
        Ok(()) => true,
        Err(error) => {
            eprintln!("FLLM settings operation failed: {error}");
            false
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::os::unix::fs::symlink;
    use std::sync::atomic::{AtomicUsize, Ordering};
    struct Directory(PathBuf);
    impl Directory {
        fn new() -> Self {
            static NEXT: AtomicUsize = AtomicUsize::new(0);
            let path = std::env::temp_dir().join(format!(
                "fllm-settings-{}-{}",
                std::process::id(),
                NEXT.fetch_add(1, Ordering::Relaxed)
            ));
            fs::create_dir(&path).unwrap();
            Self(path)
        }
    }
    impl Drop for Directory {
        fn drop(&mut self) {
            fs::remove_dir_all(&self.0).unwrap();
        }
    }
    #[test]
    fn sync_uses_exact_files_removes_omissions_and_preserves_unrelated_files() {
        let home = Directory::new();
        fs::create_dir(home.0.join(".cache")).unwrap();
        fs::write(home.0.join(".cache/old"), "old").unwrap();
        let entries = BTreeMap::from([
            ("kdeglobals".into(), "עברית 日本語🙂".as_bytes().to_vec()),
            ("fontconfig/fonts.conf".into(), b"fonts".to_vec()),
        ]);
        sync(&home.0, &entries).unwrap();
        assert!(!home.0.join(".cache").exists());
        assert_eq!(
            fs::read(home.0.join(".config/kdeglobals")).unwrap(),
            entries["kdeglobals"]
        );
        assert_eq!(
            fs::metadata(home.0.join(".config/kdeglobals"))
                .unwrap()
                .mode()
                & 0o777,
            0o644
        );
        fs::write(home.0.join(".config/other"), "preserve").unwrap();
        sync(&home.0, &BTreeMap::new()).unwrap();
        for name in SYNC_NAMES {
            assert!(!home.0.join(".config").join(name).exists());
        }
        assert_eq!(fs::read(home.0.join(".config/other")).unwrap(), b"preserve");
        reset(&home.0).unwrap();
        reset(&home.0).unwrap();
        assert!(!home.0.join(".config").exists());
    }
    #[test]
    fn filesystem_failures_are_not_success() {
        let home = Directory::new();
        fs::write(home.0.join(".config"), "not a directory").unwrap();
        assert!(sync(&home.0, &BTreeMap::new()).is_err());
        assert!(reset(&home.0).is_err());
        assert!(write_config(&home.0, b"data").is_err());
        let mut full = OpenOptions::new().write(true).open("/dev/full").unwrap();
        assert!(copy_payload(&mut &b"payload"[..], &mut full).is_err());
    }
    #[test]
    fn wallpaper_copy_retains_original_file_and_offset() {
        use std::io::{Seek, SeekFrom};
        let home = Directory::new();
        let source = home.0.join("input");
        fs::write(&source, "skipעברית 日本語🙂").unwrap();
        let mut original = File::open(&source).unwrap();
        original.seek(SeekFrom::Start(4)).unwrap();
        let pinned = regular_descriptor(original.as_raw_fd()).unwrap();
        assert_ne!(unsafe { fcntl(pinned.as_raw_fd(), 1) } & 1, 0); // FD_CLOEXEC
        fs::rename(&source, home.0.join("original")).unwrap();
        fs::write(&source, "replacement").unwrap();
        wallpapers(
            &home.0,
            &mut [("package/contents/images/תמונה.png".into(), pinned)],
        )
        .unwrap();
        assert_eq!(
            fs::read_to_string(home.0.join("wallpapers/package/contents/images/תמונה.png"))
                .unwrap(),
            "עברית 日本語🙂"
        );
        assert_eq!(
            original.stream_position().unwrap(),
            fs::metadata(home.0.join("original")).unwrap().len()
        );
        assert_eq!(fs::read_to_string(&source).unwrap(), "replacement");
    }
    #[test]
    fn wallpaper_descriptor_roles_and_path_escape_are_refused() {
        use std::os::unix::net::UnixStream;
        let home = Directory::new();
        let outside = Directory::new();
        fs::write(home.0.join("input"), "data").unwrap();
        let path = OpenOptions::new()
            .read(true)
            .custom_flags(PATH_ONLY)
            .open(home.0.join("input"))
            .unwrap();
        let write = OpenOptions::new()
            .write(true)
            .open(home.0.join("input"))
            .unwrap();
        let (socket, _) = UnixStream::pair().unwrap();
        for fd in [-1, path.as_raw_fd(), write.as_raw_fd(), socket.as_raw_fd()] {
            assert!(regular_descriptor(fd).is_err());
        }
        for name in [
            "",
            "/absolute",
            "../escape",
            "a/../../escape",
            "a..b",
            "nul\0name",
        ] {
            assert!(!wallpaper_name(name));
        }
        symlink(&outside.0, home.0.join("link")).unwrap();
        let root = open_directory(&home.0).unwrap();
        assert!(open_beneath(&root, OsStr::new("link/file"), 1 | 0x40, 0o644).is_err());
        assert!(open_beneath(&root, OsStr::new("../escape"), 1 | 0x40, 0o644).is_err());
        assert!(!outside.0.join("file").exists());
    }
    #[test]
    fn partial_writes_and_interrupted_reads_complete_or_report_error() {
        struct Reader {
            interrupted: bool,
            data: std::io::Cursor<Vec<u8>>,
        }
        impl Read for Reader {
            fn read(&mut self, b: &mut [u8]) -> io::Result<usize> {
                if !self.interrupted {
                    self.interrupted = true;
                    return Err(io::ErrorKind::Interrupted.into());
                }
                self.data.read(b)
            }
        }
        struct Writer {
            data: Vec<u8>,
            limit: usize,
            fail_flush: bool,
        }
        impl Write for Writer {
            fn write(&mut self, b: &[u8]) -> io::Result<usize> {
                if self.data.len() >= self.limit {
                    return Err(io::ErrorKind::StorageFull.into());
                }
                let n = b.len().min(3).min(self.limit - self.data.len());
                self.data.extend_from_slice(&b[..n]);
                Ok(n)
            }
            fn flush(&mut self) -> io::Result<()> {
                if self.fail_flush {
                    Err(io::ErrorKind::Other.into())
                } else {
                    Ok(())
                }
            }
        }
        let data = vec![37; 20001];
        let mut reader = Reader {
            interrupted: false,
            data: std::io::Cursor::new(data.clone()),
        };
        let mut writer = Writer {
            data: vec![],
            limit: usize::MAX,
            fail_flush: false,
        };
        copy_payload(&mut reader, &mut writer).unwrap();
        assert_eq!(writer.data, data);
        writer.data.clear();
        writer.limit = 111;
        assert!(copy_payload(&mut &data[..], &mut writer).is_err());
        assert_eq!(writer.data.len(), 111);
        writer.data.clear();
        writer.limit = usize::MAX;
        writer.fail_flush = true;
        assert!(copy_payload(&mut &data[..], &mut writer).is_err());
    }
    #[test]
    fn directory_descriptors_keep_original_inode_after_rename() {
        let home = Directory::new();
        fs::create_dir(home.0.join("old")).unwrap();
        let retained = open_directory(&home.0.join("old")).unwrap();
        fs::rename(home.0.join("old"), home.0.join("retained")).unwrap();
        fs::create_dir(home.0.join("old")).unwrap();
        let mut file = open_beneath(&retained, OsStr::new("file"), 1 | 0x40, 0o644).unwrap();
        file.write_all(b"original").unwrap();
        assert_eq!(fs::read(home.0.join("retained/file")).unwrap(), b"original");
        assert!(!home.0.join("old/file").exists());
    }
    #[test]
    #[ignore = "isolated root-only privilege/ownership fixture; never uses an installed greeter home"]
    fn root_worker_drops_credentials_and_preserves_symlink_target() {
        assert_eq!(unsafe { getuid() }, 0);
        let user = identity::lookup(c"nobody").expect("fixture requires system nobody account");
        assert_ne!(user.uid, 0);
        let home = Directory::new();
        let outside = Directory::new();
        fs::set_permissions(&home.0, fs::Permissions::from_mode(0o755)).unwrap();
        fs::write(outside.0.join("sentinel"), b"untouched").unwrap();
        fs::create_dir(home.0.join("data")).unwrap();
        fs::write(home.0.join("data/owned"), b"old").unwrap();
        symlink(outside.0.join("sentinel"), home.0.join("data/link")).unwrap();
        adjust_directory(open_directory(&home.0).unwrap(), user.uid, user.gid, 0).unwrap();
        assert_eq!(
            fs::metadata(home.0.join("data/owned")).unwrap().uid(),
            user.uid
        );
        assert_eq!(fs::metadata(outside.0.join("sentinel")).unwrap().uid(), 0);
        unsafe {
            worker(user.uid, user.gid, || {
                if getuid() != user.uid {
                    return Err(invalid("wrong child identity"));
                }
                write_config(&home.0.join("data/owned"), b"updated")
            })
            .unwrap();
        }
        assert_eq!(unsafe { getuid() }, 0);
        assert_eq!(fs::read(home.0.join("data/owned")).unwrap(), b"updated");
        assert_eq!(fs::read(outside.0.join("sentinel")).unwrap(), b"untouched");
    }
}
