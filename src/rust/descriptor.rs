// SPDX-FileCopyrightText: 2022 Xaver Hugl <xaver.hugl@gmail.com>
// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
//! Original descriptor ownership. Duplication retains the same open description;
//! taking transfers ownership once. No pathname reopening or session adoption.
use std::os::fd::{AsRawFd, FromRawFd, IntoRawFd, OwnedFd};
pub struct Descriptor(Option<OwnedFd>);
#[repr(C)]
struct PollFd {
    fd: i32,
    events: i16,
    returned: i16,
}
unsafe extern "C" {
    fn poll(fds: *mut PollFd, count: usize, timeout: i32) -> i32;
}
#[no_mangle]
pub unsafe extern "C" fn fllm_fd_new(fd: i32) -> *mut Descriptor {
    if fd < 0 {
        return std::ptr::null_mut();
    }
    Box::into_raw(Box::new(Descriptor(Some(OwnedFd::from_raw_fd(fd)))))
}
#[no_mangle]
pub unsafe extern "C" fn fllm_fd_free(p: *mut Descriptor) {
    if !p.is_null() {
        drop(Box::from_raw(p));
    }
}
#[no_mangle]
pub unsafe extern "C" fn fllm_fd_get(p: *const Descriptor) -> i32 {
    p.as_ref()
        .and_then(|p| p.0.as_ref())
        .map_or(-1, AsRawFd::as_raw_fd)
}
#[no_mangle]
pub unsafe extern "C" fn fllm_fd_take(p: *mut Descriptor) -> i32 {
    p.as_mut()
        .and_then(|p| p.0.take())
        .map_or(-1, IntoRawFd::into_raw_fd)
}
#[no_mangle]
pub unsafe extern "C" fn fllm_fd_duplicate(p: *const Descriptor) -> i32 {
    p.as_ref()
        .and_then(|p| p.0.as_ref())
        .and_then(|fd| fd.try_clone().ok())
        .map_or(-1, IntoRawFd::into_raw_fd)
}
#[no_mangle]
pub extern "C" fn fllm_fd_poll(fd: i32, closed: bool) -> bool {
    let mut item = PollFd {
        fd,
        events: 1,
        returned: 0,
    };
    let result = unsafe { poll(&mut item, 1, 0) };
    if closed {
        result < 0 || item.returned & (8 | 16) != 0
    } else {
        result != 0 && item.returned & (1 | 32) != 0
    }
}
#[cfg(test)]
mod tests {
    use super::*;
    use std::{
        io::{Read, Write},
        os::unix::net::UnixStream,
    };
    #[test]
    fn retained_alias_and_single_take_preserve_original_open_description() {
        let (source, mut receiver) = UnixStream::pair().unwrap();
        receiver.set_nonblocking(true).unwrap();
        unsafe {
            let original = fllm_fd_new(source.into_raw_fd());
            let duplicate = fllm_fd_new(fllm_fd_duplicate(original));
            assert!(fllm_fd_get(duplicate) >= 0);
            fllm_fd_free(original);
            let mut byte = [0];
            assert_eq!(
                receiver.read(&mut byte).unwrap_err().kind(),
                std::io::ErrorKind::WouldBlock
            );
            let transferred = fllm_fd_take(duplicate);
            assert!(transferred >= 0);
            assert_eq!(fllm_fd_take(duplicate), -1);
            fllm_fd_free(duplicate);
            let mut source = UnixStream::from_raw_fd(transferred);
            source.write_all(b"x").unwrap();
            assert_eq!(receiver.read(&mut byte).unwrap(), 1);
            assert_eq!(byte, [b'x']);
            drop(source);
            assert_eq!(receiver.read(&mut byte).unwrap(), 0);
        }
    }
    #[test]
    fn readiness_and_hangup_follow_the_original_peer() {
        let (mut source, mut receiver) = UnixStream::pair().unwrap();
        assert!(!fllm_fd_poll(receiver.as_raw_fd(), false));
        assert!(!fllm_fd_poll(receiver.as_raw_fd(), true));
        source.write_all(b"x").unwrap();
        assert!(fllm_fd_poll(receiver.as_raw_fd(), false));
        let mut byte = [0];
        receiver.read_exact(&mut byte).unwrap();
        drop(source);
        assert!(fllm_fd_poll(receiver.as_raw_fd(), true));
        unsafe {
            assert_eq!(fllm_fd_get(std::ptr::null()), -1);
            assert!(fllm_fd_new(-1).is_null());
        }
    }
}
