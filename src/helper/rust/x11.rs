// SPDX-FileCopyrightText: 2023 Fabian Vogt <fvogt@suse.de>
// SPDX-FileCopyrightText: 2021 Pier Luigi Fiorini <pierluigi.fiorini@gmail.com>
// SPDX-FileCopyrightText: 2013 Abdurrahman AVCI <abdurrahmanavci@gmail.com>
// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
//! Original rootless-X11 authority file, using system Xau and kernel entropy.
//! The original descriptor is retained; replacement paths cannot become writers.
mod x11_runtime;
use std::{
    ffi::{c_char, c_int, c_void, CString, OsStr, OsString},
    fs::{self, File, OpenOptions},
    io::{self, Seek, SeekFrom},
    os::{
        fd::{FromRawFd, IntoRawFd},
        unix::{
            ffi::{OsStrExt, OsStringExt},
            fs::{MetadataExt, OpenOptionsExt, PermissionsExt},
        },
    },
    path::PathBuf,
    ptr,
    sync::atomic::{compiler_fence, Ordering},
};
#[repr(C)]
#[derive(Clone, Copy)]
pub struct Bytes {
    data: *const u8,
    len: usize,
}
impl Bytes {
    unsafe fn copy(self) -> Vec<u8> {
        if self.len == 0 {
            Vec::new()
        } else {
            std::slice::from_raw_parts(self.data, self.len).to_vec()
        }
    }
    fn view(v: &[u8]) -> Self {
        Self {
            data: v.as_ptr(),
            len: v.len(),
        }
    }
}
#[repr(C)]
struct NativeAuth {
    family: u16,
    address_length: u16,
    address: *mut c_char,
    number_length: u16,
    number: *mut c_char,
    name_length: u16,
    name: *mut c_char,
    data_length: u16,
    data: *mut c_char,
}
#[link(name = "Xau")]
unsafe extern "C" {
    fn XauWriteAuth(file: *mut c_void, record: *mut NativeAuth) -> c_int;
}
unsafe extern "C" {
    fn mkostemp(template: *mut c_char, flags: c_int) -> c_int;
    fn getrandom(data: *mut c_void, len: usize, flags: u32) -> isize;
    fn gethostname(data: *mut c_char, len: usize) -> c_int;
    fn fdopen(fd: c_int, mode: *const c_char) -> *mut c_void;
    fn fflush(file: *mut c_void) -> c_int;
    fn fclose(file: *mut c_void) -> c_int;
}
fn invalid(message: &str) -> io::Error {
    io::Error::new(io::ErrorKind::InvalidInput, message)
}
fn entropy(cookie: &mut [u8; 16]) -> io::Result<()> {
    let mut offset = 0;
    while offset < cookie.len() {
        let n = unsafe {
            getrandom(
                cookie[offset..].as_mut_ptr().cast(),
                cookie.len() - offset,
                0,
            )
        };
        if n < 0 {
            let e = io::Error::last_os_error();
            if e.kind() == io::ErrorKind::Interrupted {
                continue;
            }
            return Err(e);
        }
        if n == 0 {
            return Err(io::Error::new(
                io::ErrorKind::UnexpectedEof,
                "kernel entropy unavailable",
            ));
        }
        offset += n as usize;
    }
    Ok(())
}
fn same_file(file: &File, path: &std::path::Path) -> bool {
    match (file.metadata(), fs::symlink_metadata(path)) {
        (Ok(a), Ok(b)) => b.is_file() && a.dev() == b.dev() && a.ino() == b.ino(),
        _ => false,
    }
}
fn valid_display(display: &[u8]) -> bool {
    display.len() > 1
        && display[0] == b':'
        && display.len() - 1 <= u16::MAX as usize
        && display[1..]
            .iter()
            .all(|b| b.is_ascii_digit() || *b == b'.')
        && display[1].is_ascii_digit()
}
struct Stream(*mut c_void);
impl Drop for Stream {
    fn drop(&mut self) {
        if !self.0.is_null() {
            unsafe {
                fclose(self.0);
            }
        }
    }
}
fn write_cookie(file: &mut File, display: &[u8], cookie: &[u8]) -> io::Result<()> {
    if !valid_display(display) || cookie.len() != 16 {
        return Err(invalid("invalid X11 display or cookie length"));
    }
    file.set_len(0)?;
    file.seek(SeekFrom::Start(0))?;
    let fd = file.try_clone()?.into_raw_fd();
    let stream = unsafe { fdopen(fd, c"wb".as_ptr()) };
    if stream.is_null() {
        let error = io::Error::last_os_error();
        unsafe {
            drop(File::from_raw_fd(fd));
        }
        return Err(error);
    }
    let mut stream = Stream(stream);
    let mut host = [0u8; 256];
    if unsafe { gethostname(host.as_mut_ptr().cast(), host.len()) } < 0 {
        host[..10].copy_from_slice(b"localhost\0");
    }
    host[255] = 0;
    let host_len = host.iter().position(|b| *b == 0).unwrap_or(255);
    let mut number = display[1..].to_vec();
    let mut name = b"MIT-MAGIC-COOKIE-1".to_vec();
    let mut record = NativeAuth {
        family: 256,
        address_length: host_len as u16,
        address: host.as_mut_ptr().cast(),
        number_length: number.len() as u16,
        number: number.as_mut_ptr().cast(),
        name_length: name.len() as u16,
        name: name.as_mut_ptr().cast(),
        data_length: 16,
        data: cookie.as_ptr().cast_mut().cast(),
    };
    for family in [256, 65535] {
        record.family = family;
        if family == 65535 {
            record.address_length = 0;
        }
        if unsafe { XauWriteAuth(stream.0, &mut record) } == 0 {
            return Err(io::Error::other("system Xau write failed"));
        }
    }
    if unsafe { fflush(stream.0) } != 0 {
        return Err(io::Error::last_os_error());
    }
    let native = std::mem::replace(&mut stream.0, ptr::null_mut());
    if unsafe { fclose(native) } != 0 {
        return Err(io::Error::last_os_error());
    }
    Ok(())
}
pub struct Authority {
    attempted: bool,
    ready: bool,
    directory: Vec<u8>,
    path: PathBuf,
    path_bytes: Vec<u8>,
    file: Option<File>,
    cookie: [u8; 16],
    error: Vec<u8>,
}
impl Authority {
    fn new(directory: Vec<u8>) -> Self {
        Self {
            attempted: false,
            ready: false,
            directory,
            path: PathBuf::new(),
            path_bytes: Vec::new(),
            file: None,
            cookie: [0; 16],
            error: Vec::new(),
        }
    }
    fn setup(&mut self) -> io::Result<()> {
        if self.attempted {
            return if self.ready {
                Ok(())
            } else {
                Err(invalid("original X11 authority setup failed"))
            };
        }
        self.attempted = true;
        let directory = PathBuf::from(OsString::from_vec(self.directory.clone()));
        if directory.as_os_str().is_empty() {
            return Err(invalid("missing X11 authority directory"));
        }
        fs::create_dir_all(&directory)?;
        let template = directory.join("xauth_XXXXXX");
        let mut path = CString::new(template.as_os_str().as_bytes())
            .map_err(|_| invalid("NUL in authority directory"))?
            .into_bytes_with_nul();
        let fd = unsafe { mkostemp(path.as_mut_ptr().cast(), 0x80000) };
        if fd < 0 {
            return Err(io::Error::last_os_error());
        }
        self.path_bytes = path[..path.len() - 1].to_vec();
        self.path = PathBuf::from(OsString::from_vec(self.path_bytes.clone()));
        self.file = Some(unsafe { File::from_raw_fd(fd) });
        entropy(&mut self.cookie)?;
        self.ready = true;
        Ok(())
    }
    fn add(&mut self, display: &[u8]) -> io::Result<()> {
        if !self.ready {
            return Err(invalid("original X11 authority is not ready"));
        }
        let file = self
            .file
            .as_mut()
            .ok_or_else(|| invalid("X11 authority has not been set up"))?;
        if !same_file(file, &self.path) {
            return Err(invalid("original X11 authority path changed"));
        }
        write_cookie(file, display, &self.cookie)
    }
    fn result(&mut self, result: io::Result<()>) -> bool {
        match result {
            Ok(()) => {
                self.error.clear();
                true
            }
            Err(error) => {
                self.error = error.to_string().into_bytes();
                false
            }
        }
    }
}
impl Drop for Authority {
    fn drop(&mut self) {
        if self
            .file
            .as_ref()
            .is_some_and(|file| same_file(file, &self.path))
        {
            let _ = fs::remove_file(&self.path);
        }
        for b in &mut self.cookie {
            unsafe {
                ptr::write_volatile(b, 0);
            }
        }
        compiler_fence(Ordering::SeqCst);
    }
}
#[no_mangle]
pub unsafe extern "C" fn fllm_xauth_new(directory: Bytes) -> *mut Authority {
    Box::into_raw(Box::new(Authority::new(directory.copy())))
}
#[no_mangle]
pub unsafe extern "C" fn fllm_xauth_free(p: *mut Authority) {
    if !p.is_null() {
        drop(Box::from_raw(p));
    }
}
#[no_mangle]
pub unsafe extern "C" fn fllm_xauth_directory(p: &mut Authority, directory: Bytes) -> bool {
    if p.attempted {
        return false;
    }
    p.directory = directory.copy();
    true
}
#[no_mangle]
pub extern "C" fn fllm_xauth_field(p: &Authority, field: u32) -> Bytes {
    Bytes::view(match field {
        0 => &p.directory,
        1 => &p.path_bytes,
        2 if p.ready => &p.cookie,
        3 => &p.error,
        _ => &[],
    })
}
#[no_mangle]
pub extern "C" fn fllm_xauth_setup(p: &mut Authority) -> bool {
    let result = p.setup();
    p.result(result)
}
#[no_mangle]
pub unsafe extern "C" fn fllm_xauth_add(p: &mut Authority, display: Bytes) -> bool {
    let result = p.add(&display.copy());
    p.result(result)
}
#[no_mangle]
pub unsafe extern "C" fn fllm_xauth_write(display: Bytes, path: Bytes, cookie: Bytes) -> bool {
    let display = display.copy();
    let cookie = cookie.copy();
    if !valid_display(&display) || cookie.len() != 16 {
        return false;
    }
    let path = path.copy();
    let path = OsStr::from_bytes(&path);
    let result = (|| {
        let mut file = OpenOptions::new()
            .write(true)
            .create(true)
            .truncate(false)
            .mode(0o600)
            .custom_flags(0x20000 | 0x80000 | 0x800)
            .open(path)?;
        if !file.metadata()?.is_file() {
            return Err(invalid("X11 authority is not a regular file"));
        }
        file.set_permissions(fs::Permissions::from_mode(0o600))?;
        write_cookie(&mut file, &display, &cookie)
    })();
    result.is_ok()
}
#[cfg(test)]
mod tests {
    use super::*;
    use std::{os::fd::AsRawFd, sync::atomic::AtomicU64};
    static SERIAL: AtomicU64 = AtomicU64::new(0);
    pub(super) struct Temp(pub(super) PathBuf);
    impl Temp {
        pub(super) fn new() -> Self {
            let p = std::env::temp_dir().join(format!(
                "fllm-xauth-{}-{}",
                std::process::id(),
                SERIAL.fetch_add(1, Ordering::Relaxed)
            ));
            fs::create_dir(&p).unwrap();
            Self(p)
        }
    }
    impl Drop for Temp {
        fn drop(&mut self) {
            let _ = fs::remove_dir_all(&self.0);
        }
    }
    #[link(name = "Xau")]
    unsafe extern "C" {
        fn XauReadAuth(file: *mut c_void) -> *mut NativeAuth;
        fn XauDisposeAuth(record: *mut NativeAuth);
    }
    #[test]
    fn native_authority_has_exact_cookie_records_permissions_and_cloexec() {
        let dir = Temp::new();
        let mut a = Authority::new(dir.0.as_os_str().as_bytes().to_vec());
        a.setup().unwrap();
        let path = a.path.clone();
        let cookie = a.cookie;
        a.setup().unwrap();
        assert_eq!(a.path, path);
        assert_eq!(a.cookie, cookie);
        assert_ne!(cookie, [0; 16]);
        a.add(b":12.0").unwrap();
        let file = a.file.as_ref().unwrap();
        assert_eq!(file.metadata().unwrap().mode() & 0o777, 0o600);
        unsafe extern "C" {
            fn fcntl(fd: c_int, command: c_int, ...) -> c_int;
        }
        assert_ne!(unsafe { fcntl(file.as_raw_fd(), 1) } & 1, 0);
        let fd = File::open(&path).unwrap().into_raw_fd();
        let input = Stream(unsafe { fdopen(fd, c"rb".as_ptr()) });
        assert!(!input.0.is_null());
        for family in [256, 65535] {
            let row = unsafe { XauReadAuth(input.0) };
            assert!(!row.is_null());
            unsafe {
                assert_eq!((*row).family, family);
                assert_eq!(
                    std::slice::from_raw_parts(
                        (*row).number.cast::<u8>(),
                        (*row).number_length as usize
                    ),
                    b"12.0"
                );
                assert_eq!(
                    std::slice::from_raw_parts(
                        (*row).name.cast::<u8>(),
                        (*row).name_length as usize
                    ),
                    b"MIT-MAGIC-COOKIE-1"
                );
                assert_eq!(
                    std::slice::from_raw_parts((*row).data.cast::<u8>(), 16),
                    cookie
                );
                XauDisposeAuth(row);
            }
        }
        assert!(unsafe { XauReadAuth(input.0) }.is_null());
        drop(input);
        drop(a);
        assert!(!path.exists());
    }
    #[test]
    fn replacement_is_never_written_or_removed_and_invalid_input_preserves_file() {
        let dir = Temp::new();
        let mut a = Authority::new(dir.0.as_os_str().as_bytes().to_vec());
        a.setup().unwrap();
        a.add(b":0").unwrap();
        let before = fs::read(&a.path).unwrap();
        for display in [b"".as_slice(), b"0", b":bad", b":0\n"] {
            assert!(a.add(display).is_err());
            assert_eq!(fs::read(&a.path).unwrap(), before);
        }
        let path = a.path.clone();
        let old = dir.0.join("retained");
        fs::rename(&path, &old).unwrap();
        fs::write(&path, b"sentinel").unwrap();
        assert!(a.add(b":1").is_err());
        drop(a);
        assert_eq!(fs::read(&path).unwrap(), b"sentinel");
        assert_eq!(fs::read(&old).unwrap(), before);
    }
    #[test]
    fn static_writer_refuses_symlinks_and_invalid_cookie_before_modifying() {
        let dir = Temp::new();
        let path = dir.0.join("auth");
        let link = dir.0.join("link");
        fs::write(&path, b"sentinel").unwrap();
        std::os::unix::fs::symlink(&path, &link).unwrap();
        unsafe {
            assert!(!fllm_xauth_write(
                Bytes::view(b":0"),
                Bytes::view(link.as_os_str().as_bytes()),
                Bytes::view(&[1; 16])
            ));
            assert!(!fllm_xauth_write(
                Bytes::view(b":0"),
                Bytes::view(path.as_os_str().as_bytes()),
                Bytes::view(&[1; 15])
            ));
        }
        assert_eq!(fs::read(path).unwrap(), b"sentinel");
    }
}
