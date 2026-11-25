// SPDX-FileCopyrightText: 2015 Pier Luigi Fiorini <pierluigi.fiorini@gmail.com>
// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
//! Existing Linux VT operations, with original descriptor ownership. This is not
//! desktop provenance, authentication, or an independent physical-protection claim.
use std::{
    ffi::{c_char, c_int, c_ulong, c_void, CString},
    io,
    os::fd::{AsRawFd, FromRawFd, IntoRawFd, OwnedFd},
};
const VT_OPENQRY: c_ulong = 0x5600;
const VT_GETMODE: c_ulong = 0x5601;
const VT_SETMODE: c_ulong = 0x5602;
const VT_GETSTATE: c_ulong = 0x5603;
const VT_RELDISP: c_ulong = 0x5605;
const VT_ACTIVATE: c_ulong = 0x5606;
const VT_WAITACTIVE: c_ulong = 0x5607;
const KDSETMODE: c_ulong = 0x4b3a;
const KDGETMODE: c_ulong = 0x4b3b;
#[repr(C)]
#[derive(Default)]
struct Mode {
    mode: u8,
    wait: u8,
    release: i16,
    acquire: i16,
    forced: i16,
}
#[repr(C)]
#[derive(Default)]
struct State {
    active: u16,
    signal: u16,
    state: u16,
}
unsafe extern "C" {
    fn open(path: *const c_char, flags: c_int, ...) -> c_int;
    fn close(fd: c_int) -> c_int;
    fn ioctl(fd: c_int, request: c_ulong, ...) -> c_int;
    fn write(fd: c_int, bytes: *const c_void, len: usize) -> isize;
    fn signal(number: c_int, handler: extern "C" fn(c_int)) -> usize;
    fn __libc_current_sigrtmax() -> c_int;
    fn __errno_location() -> *mut c_int;
}
fn checked(result: c_int) -> io::Result<()> {
    if result < 0 {
        Err(io::Error::last_os_error())
    } else {
        Ok(())
    }
}
fn open_native(number: i32) -> io::Result<OwnedFd> {
    let name = CString::new(format!("/dev/tty{number}")).unwrap();
    let fd = unsafe { open(name.as_ptr(), 2 | 0x100 | 0x80000) }; // RDWR | NOCTTY | CLOEXEC
    if fd < 0 {
        return Err(io::Error::last_os_error());
    }
    Ok(unsafe { OwnedFd::from_raw_fd(fd) })
}
// Signal context: async-signal-safe system calls only, no allocation, logging,
// locks or Rust-owned state; preserve the interrupted operation's errno.
extern "C" fn release(_: c_int) {
    acknowledge(1);
}
extern "C" fn acquire(_: c_int) {
    acknowledge(2);
}
fn acknowledge(value: c_int) {
    unsafe {
        let saved = *__errno_location();
        let fd = open(c"/dev/tty0".as_ptr(), 2 | 0x100 | 0x80000);
        if fd >= 0 {
            ioctl(fd, VT_RELDISP, value);
            close(fd);
        }
        *__errno_location() = saved;
    }
}
trait Operations {
    type Fd;
    fn open(&mut self, number: i32) -> io::Result<Self::Fd>;
    fn clear(&mut self, fd: &Self::Fd) -> io::Result<()>;
    fn mode(&mut self, fd: &Self::Fd) -> io::Result<u8>;
    fn display(&mut self, fd: &Self::Fd) -> io::Result<i32>;
    fn set_display(&mut self, fd: &Self::Fd, mode: i32) -> io::Result<()>;
    fn manual(&mut self, fd: &Self::Fd) -> io::Result<()>;
    fn activate(&mut self, fd: &Self::Fd, number: i32) -> io::Result<()>;
    fn wait(&mut self, fd: &Self::Fd, number: i32) -> io::Result<()>;
}
struct Native;
impl Operations for Native {
    type Fd = OwnedFd;
    fn open(&mut self, number: i32) -> io::Result<OwnedFd> {
        open_native(number)
    }
    fn clear(&mut self, fd: &OwnedFd) -> io::Result<()> {
        let mut bytes = &b"\x1b[H\x1b[2J"[..];
        while !bytes.is_empty() {
            let n = unsafe { write(fd.as_raw_fd(), bytes.as_ptr().cast(), bytes.len()) };
            if n < 0 {
                let e = io::Error::last_os_error();
                if e.kind() == io::ErrorKind::Interrupted {
                    continue;
                }
                return Err(e);
            }
            if n == 0 {
                return Err(io::ErrorKind::WriteZero.into());
            }
            bytes = &bytes[n as usize..];
        }
        Ok(())
    }
    fn mode(&mut self, fd: &OwnedFd) -> io::Result<u8> {
        let mut mode = Mode::default();
        checked(unsafe { ioctl(fd.as_raw_fd(), VT_GETMODE, &mut mode) })?;
        Ok(mode.mode)
    }
    fn display(&mut self, fd: &OwnedFd) -> io::Result<i32> {
        let mut mode = 0;
        checked(unsafe { ioctl(fd.as_raw_fd(), KDGETMODE, &mut mode) })?;
        Ok(mode)
    }
    fn set_display(&mut self, fd: &OwnedFd, mode: i32) -> io::Result<()> {
        checked(unsafe { ioctl(fd.as_raw_fd(), KDSETMODE, mode) })
    }
    fn manual(&mut self, fd: &OwnedFd) -> io::Result<()> {
        let maximum = unsafe { __libc_current_sigrtmax() };
        // Same existing release/acquire signals. Install the handlers before
        // enabling VT_PROCESS, avoiding a default-disposition window.
        if unsafe { signal(maximum, release) } == usize::MAX
            || unsafe { signal(maximum - 1, acquire) } == usize::MAX
        {
            return Err(io::Error::last_os_error());
        }
        let mode = Mode {
            mode: 1,
            release: maximum as i16,
            acquire: (maximum - 1) as i16,
            ..Mode::default()
        };
        checked(unsafe { ioctl(fd.as_raw_fd(), VT_SETMODE, &mode) })
    }
    fn activate(&mut self, fd: &OwnedFd, number: i32) -> io::Result<()> {
        checked(unsafe { ioctl(fd.as_raw_fd(), VT_ACTIVATE, number) })
    }
    fn wait(&mut self, fd: &OwnedFd, number: i32) -> io::Result<()> {
        checked(unsafe { ioctl(fd.as_raw_fd(), VT_WAITACTIVE, number) })
    }
}
fn fix_mode<O: Operations>(ops: &mut O, fd: &O::Fd, automatic: bool) -> io::Result<()> {
    if ops.mode(fd)? != 0 {
        return Ok(());
    }
    if ops.display(fd)? == 0 {
        return Ok(());
    }
    if automatic {
        ops.set_display(fd, 0)
    } else {
        ops.manual(fd)
    }
}
fn jump<O: Operations>(ops: &mut O, number: i32, automatic: bool) -> io::Result<()> {
    if number <= 0 {
        return Err(io::Error::new(io::ErrorKind::InvalidInput, "Invalid VT"));
    }
    let active = ops.open(0)?;
    let target = ops.open(number).ok();
    let fd = if let Some(ref target) = target {
        // Keep the original best-effort screen clearing behavior. Activation
        // errors are distinct from an incomplete cosmetic clear operation.
        let _ = ops.clear(target);
        ops.set_display(target, 1)?;
        fix_mode(ops, &active, automatic)?;
        target
    } else {
        &active
    };
    if !automatic {
        ops.manual(fd)?;
    }
    loop {
        match ops.activate(fd, number) {
            Err(e) if e.kind() == io::ErrorKind::Interrupted => continue,
            result => result?,
        }
        match ops.wait(fd, number) {
            Err(e) if e.kind() == io::ErrorKind::Interrupted => continue,
            result => return result,
        }
    }
}
#[no_mangle]
pub extern "C" fn fllm_vt_current() -> i32 {
    let result = (|| {
        let fd = open_native(0)?;
        let mut state = State::default();
        checked(unsafe { ioctl(fd.as_raw_fd(), VT_GETSTATE, &mut state) })?;
        Ok::<_, io::Error>(i32::from(state.active))
    })();
    result.unwrap_or_else(|e| {
        eprintln!("Failed to get current VT: {e}");
        -1
    })
}
#[no_mangle]
pub extern "C" fn fllm_vt_open(number: i32) -> i32 {
    open_native(number)
        .map(IntoRawFd::into_raw_fd)
        .unwrap_or_else(|e| {
            eprintln!("Failed to open VT {number}: {e}");
            -1
        })
}
#[no_mangle]
pub unsafe extern "C" fn fllm_vt_allocate(descriptor: *mut i32) -> i32 {
    if descriptor.is_null() {
        return -1;
    }
    *descriptor = -1;
    let result = (|| {
        let master = open_native(0)?;
        let mut number = 0;
        checked(ioctl(master.as_raw_fd(), VT_OPENQRY, &mut number))?;
        if number <= 0 {
            return Err(io::Error::other("No available VT"));
        }
        let fd = open_native(number)?;
        *descriptor = fd.into_raw_fd();
        Ok::<_, io::Error>(number)
    })();
    result.unwrap_or_else(|e| {
        eprintln!("Failed to allocate VT: {e}");
        -1
    })
}
#[no_mangle]
pub extern "C" fn fllm_vt_jump(number: i32, automatic: bool) -> bool {
    match jump(&mut Native, number, automatic) {
        Ok(()) => true,
        Err(e) => {
            eprintln!("Could not switch to VT {number}: {e}");
            false
        }
    }
}
#[cfg(test)]
mod tests {
    use super::*;
    #[derive(Default)]
    struct Fake {
        calls: Vec<String>,
        mode: u8,
        display: i32,
        fail: Option<String>,
        target_absent: bool,
        interrupts: usize,
    }
    impl Fake {
        fn call(&mut self, s: String) -> io::Result<()> {
            self.calls.push(s.clone());
            if self.fail.as_ref() == Some(&s) {
                Err(io::ErrorKind::PermissionDenied.into())
            } else {
                Ok(())
            }
        }
    }
    impl Operations for Fake {
        type Fd = i32;
        fn open(&mut self, n: i32) -> io::Result<i32> {
            self.call(format!("open:{n}"))?;
            if n > 0 && self.target_absent {
                Err(io::ErrorKind::NotFound.into())
            } else {
                Ok(n)
            }
        }
        fn clear(&mut self, f: &i32) -> io::Result<()> {
            self.call(format!("clear:{f}"))
        }
        fn mode(&mut self, f: &i32) -> io::Result<u8> {
            self.call(format!("mode:{f}"))?;
            Ok(self.mode)
        }
        fn display(&mut self, f: &i32) -> io::Result<i32> {
            self.call(format!("display:{f}"))?;
            Ok(self.display)
        }
        fn set_display(&mut self, f: &i32, m: i32) -> io::Result<()> {
            self.call(format!("set:{f}:{m}"))
        }
        fn manual(&mut self, f: &i32) -> io::Result<()> {
            self.call(format!("manual:{f}"))
        }
        fn activate(&mut self, f: &i32, n: i32) -> io::Result<()> {
            self.call(format!("activate:{f}:{n}"))?;
            if self.interrupts > 0 {
                self.interrupts -= 1;
                Err(io::ErrorKind::Interrupted.into())
            } else {
                Ok(())
            }
        }
        fn wait(&mut self, f: &i32, n: i32) -> io::Result<()> {
            self.call(format!("wait:{f}:{n}"))
        }
    }
    #[test]
    fn automatic_cleanup_never_installs_a_new_manual_controller() {
        let mut ops = Fake {
            display: 1,
            ..Fake::default()
        };
        jump(&mut ops, 3, true).unwrap();
        assert_eq!(
            ops.calls,
            [
                "open:0",
                "open:3",
                "clear:3",
                "set:3:1",
                "mode:0",
                "display:0",
                "set:0:0",
                "activate:3:3",
                "wait:3:3"
            ]
        );
    }
    #[test]
    fn retained_controller_path_preserves_manual_release_and_acquire() {
        let mut ops = Fake {
            display: 1,
            ..Fake::default()
        };
        jump(&mut ops, 4, false).unwrap();
        assert_eq!(
            ops.calls,
            [
                "open:0",
                "open:4",
                "clear:4",
                "set:4:1",
                "mode:0",
                "display:0",
                "manual:0",
                "manual:4",
                "activate:4:4",
                "wait:4:4"
            ]
        );
    }
    #[test]
    fn existing_process_mode_is_not_repaired_or_changed_to_text() {
        let mut ops = Fake {
            mode: 1,
            display: 1,
            ..Fake::default()
        };
        jump(&mut ops, 2, true).unwrap();
        assert!(!ops
            .calls
            .iter()
            .any(|s| s.starts_with("display:") || s.starts_with("manual:") || s == "set:0:0"));
    }
    #[test]
    fn failure_does_not_guess_mode_and_interruption_retries_original_target() {
        for failure in ["open:0", "set:3:1", "mode:0", "display:0", "manual:3"] {
            let mut ops = Fake {
                fail: Some(failure.into()),
                ..Fake::default()
            };
            assert!(jump(&mut ops, 3, false).is_err());
            assert!(!ops.calls.iter().any(|s| s.starts_with("activate:")));
        }
        let mut ops = Fake {
            interrupts: 2,
            target_absent: true,
            ..Fake::default()
        };
        jump(&mut ops, 3, true).unwrap();
        assert_eq!(
            ops.calls
                .iter()
                .filter(|s| s.as_str() == "activate:0:3")
                .count(),
            3
        );
        assert_eq!(ops.calls.last().unwrap(), "wait:0:3");
        assert!(jump(&mut ops, 0, true).is_err());
    }
}
