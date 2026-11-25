// SPDX-FileCopyrightText: 2013 Abdurrahman AVCI <abdurrahmanavci@gmail.com>
// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
//! Fixed greeter socket ownership and original daemon retry policy. Qt owns the
//! listening server; a retained inode is used for the ownership operation.
use crate::{identity, Text};
use std::{
    ffi::{c_char, c_int},
    fs::{File, OpenOptions},
    io,
    os::{
        fd::AsRawFd,
        unix::fs::{FileTypeExt, OpenOptionsExt},
    },
    path::Path,
    sync::atomic::{AtomicU32, Ordering},
};
const PATH_ONLY: i32 = 0x200000;
const NOFOLLOW: i32 = 0x20000;
const CLOEXEC: i32 = 0x80000;
const AT_EMPTY_PATH: i32 = 0x1000;
unsafe extern "C" {
    fn fchownat(fd: c_int, path: *const c_char, uid: u32, gid: u32, flags: c_int) -> c_int;
}
fn socket(path: &Path) -> io::Result<File> {
    let file = OpenOptions::new()
        .read(true)
        .custom_flags(PATH_ONLY | NOFOLLOW | CLOEXEC)
        .open(path)?;
    if !file.metadata()?.file_type().is_socket() {
        return Err(io::Error::new(
            io::ErrorKind::InvalidInput,
            "login-manager endpoint is not an original socket",
        ));
    }
    Ok(file)
}
fn ownership(file: &File, uid: u32, gid: u32) -> io::Result<()> {
    if unsafe { fchownat(file.as_raw_fd(), c"".as_ptr(), uid, gid, AT_EMPTY_PATH) } != 0 {
        return Err(io::Error::last_os_error());
    }
    Ok(())
}
pub struct SocketResult(Vec<u16>);
#[no_mangle]
pub unsafe extern "C" fn fllm_daemon_socket_owner(path: Text) -> *mut SocketResult {
    let result = (|| {
        let path = String::from_utf16(&path.copy())
            .map_err(|_| io::Error::new(io::ErrorKind::InvalidInput, "invalid socket path"))?;
        let file = socket(Path::new(&path))?;
        let account = identity::lookup(c"flufflinuxlogin").ok_or_else(|| {
            io::Error::new(
                io::ErrorKind::NotFound,
                "greeter service account is unavailable",
            )
        })?;
        ownership(&file, account.uid, account.gid)
    })();
    Box::into_raw(Box::new(SocketResult(
        result.err().map_or(Vec::new(), |error| {
            error.to_string().encode_utf16().collect()
        }),
    )))
}
#[no_mangle]
pub extern "C" fn fllm_daemon_socket_error(p: &SocketResult) -> Text {
    Text::view(&p.0)
}
#[no_mangle]
pub unsafe extern "C" fn fllm_daemon_socket_free(p: *mut SocketResult) {
    if !p.is_null() {
        drop(Box::from_raw(p));
    }
}
static TTY_FAILURES: AtomicU32 = AtomicU32::new(0);
fn tty_failed(counter: &AtomicU32) -> bool {
    let mut previous = counter.load(Ordering::Relaxed);
    loop {
        match counter.compare_exchange_weak(
            previous,
            previous.saturating_add(1),
            Ordering::Relaxed,
            Ordering::Relaxed,
        ) {
            Ok(_) => return previous >= 5,
            Err(current) => previous = current,
        }
    }
}
#[no_mangle]
pub extern "C" fn fllm_daemon_tty_failed() -> bool {
    tty_failed(&TTY_FAILURES)
}
#[cfg(test)]
mod tests {
    use super::*;
    use std::os::unix::{
        fs::{symlink, MetadataExt},
        net::UnixListener,
    };
    #[test]
    fn original_socket_is_pinned_and_substitutions_are_not_followed() {
        let dir = std::env::temp_dir().join(format!("fllm-socket-owner-{}", std::process::id()));
        std::fs::create_dir(&dir).unwrap();
        let path = dir.join("endpoint");
        let listener = UnixListener::bind(&path).unwrap();
        let file = socket(&path).unwrap();
        let original = file.metadata().unwrap();
        ownership(&file, original.uid(), original.gid()).unwrap();
        let retained = dir.join("retained");
        std::fs::rename(&path, &retained).unwrap();
        std::fs::write(&path, b"unrelated").unwrap();
        let other = std::fs::metadata(&path).unwrap();
        assert!(socket(&path).is_err());
        ownership(&file, original.uid(), original.gid()).unwrap();
        assert_eq!(file.metadata().unwrap().ino(), original.ino());
        assert_eq!(std::fs::metadata(&path).unwrap().ino(), other.ino());
        let link = dir.join("link");
        symlink(&retained, &link).unwrap();
        assert!(socket(&link).is_err());
        assert!(socket(&dir.join("missing")).is_err());
        drop(file);
        drop(listener);
        std::fs::remove_dir_all(dir).unwrap();
    }
    #[test]
    fn original_sixth_failure_stops_and_overflow_does_not_restart_retries() {
        let counter = AtomicU32::new(0);
        for _ in 0..5 {
            assert!(!tty_failed(&counter));
        }
        assert!(tty_failed(&counter));
        counter.store(u32::MAX, Ordering::Relaxed);
        assert!(tty_failed(&counter));
        assert!(tty_failed(&counter));
    }
}
