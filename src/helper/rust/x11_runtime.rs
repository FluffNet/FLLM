// SPDX-FileCopyrightText: 2021 Pier Luigi Fiorini <pierluigi.fiorini@gmail.com>
// SPDX-FileCopyrightText: 2021 Aleix Pol Gonzalez <aleixpol@kde.org>
// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
//! The existing rootless-X11 helper's original children and readiness pipe.
//! Qt supplies configuration/command decoding and a timer; no child state is
//! retained in Qt. Console stdin remains inherited for stock rootless Xorg.
use super::{invalid, Authority, Bytes};
use std::{
    ffi::{c_int, OsString},
    fs::File,
    io::{self, Read},
    os::{
        fd::{AsRawFd, FromRawFd},
        unix::{ffi::OsStringExt, process::CommandExt},
    },
    process::{Child, Command},
    time::{Duration, Instant},
};
unsafe extern "C" {
    fn pipe2(fds: *mut c_int, flags: c_int) -> c_int;
    fn fcntl(fd: c_int, operation: c_int, ...) -> c_int;
    fn kill(pid: c_int, signal: c_int) -> c_int;
    fn getuid() -> u32;
    fn close_range(first: u32, last: u32, flags: c_int) -> c_int;
}
#[repr(C)]
pub struct Configuration {
    directory: Bytes,
    seat: Bytes,
    vt: Bytes,
    server: *const Bytes,
    server_len: usize,
    client: *const Bytes,
    client_len: usize,
    setup: Bytes,
    stop: Bytes,
}
unsafe fn arguments(values: *const Bytes, len: usize) -> Vec<OsString> {
    if len == 0 {
        return Vec::new();
    }
    std::slice::from_raw_parts(values, len)
        .iter()
        .map(|v| OsString::from_vec(v.copy()))
        .collect()
}
#[derive(Clone, Copy, PartialEq, Eq, Debug)]
enum Phase {
    Idle,
    Starting,
    Setup,
    Running,
    Stopping,
    StopScript,
    Finished,
}
pub struct Runtime {
    authority: Authority,
    seat: OsString,
    vt: Vec<u8>,
    server_args: Vec<OsString>,
    client_args: Vec<OsString>,
    setup: OsString,
    stop: OsString,
    phase: Phase,
    server: Option<Child>,
    client: Option<Child>,
    script: Option<Child>,
    reader: Option<File>,
    display_input: Vec<u8>,
    display: Vec<u8>,
    deadline: Instant,
    force_at: Instant,
    forced: bool,
    server_started: bool,
    error: Vec<u8>,
}
impl Runtime {
    fn fail(&mut self, error: impl ToString) {
        if self.error.is_empty() {
            self.error = error.to_string().into_bytes();
        }
    }
    fn begin(&mut self) -> io::Result<()> {
        if self.phase != Phase::Idle {
            return Err(invalid("X11 startup already attempted"));
        }
        self.phase = Phase::Starting;
        self.deadline = Instant::now() + Duration::from_secs(10);
        if self.seat.is_empty()
            || self.vt.is_empty()
            || !self.vt.iter().all(u8::is_ascii_digit)
            || self.vt.iter().all(|b| *b == b'0')
            || self.server_args.is_empty()
            || self.client_args.is_empty()
        {
            return Err(invalid("missing X11 seat, VT, server or session command"));
        }
        self.authority.setup()?;
        // Xorg loads this file before reporting -displayfd. It must not start
        // with an empty authority file. The server ignores the display number.
        self.authority.add(b":0")?;
        let mut fds = [-1; 2];
        if unsafe { pipe2(fds.as_mut_ptr(), 0x80000) } != 0 {
            return Err(io::Error::last_os_error());
        }
        let reader = unsafe { File::from_raw_fd(fds[0]) };
        let writer = unsafe { File::from_raw_fd(fds[1]) };
        if unsafe { fcntl(reader.as_raw_fd(), 4, 0x800) } < 0 {
            return Err(io::Error::last_os_error());
        }
        let mut command = Command::new(&self.server_args[0]);
        command
            .args(&self.server_args[1..])
            .args(["-background", "none", "-seat"])
            .arg(&self.seat)
            .args([
                "-noreset",
                "-keeptty",
                "-novtswitch",
                "-verbose",
                "3",
                "-auth",
            ])
            .arg(&self.authority.path)
            .arg("-displayfd")
            .arg(writer.as_raw_fd().to_string())
            .arg(format!("vt{}", String::from_utf8_lossy(&self.vt)))
            .env("XORG_RUN_AS_USER_OK", "1");
        let write_fd = writer.as_raw_fd();
        unsafe {
            command.pre_exec(move || {
                // Mark inherited extras close-on-exec, including a caller's
                // non-CLOEXEC descriptors. Preserve Rust's exec-error pipe
                // until exec, and allow only the original display writer.
                if close_range(3, u32::MAX, 4) < 0 {
                    return Err(io::Error::last_os_error());
                }
                // Only the original server receives this one descriptor.
                if fcntl(write_fd, 2, 0) < 0 {
                    return Err(io::Error::last_os_error());
                }
                Ok(())
            });
        }
        self.server = Some(command.spawn()?);
        self.server_started = true;
        drop(writer);
        self.reader = Some(reader);
        Ok(())
    }
    fn environment(&self, command: &mut Command, client: bool) {
        unsafe {
            command.pre_exec(|| {
                if close_range(3, u32::MAX, 4) < 0 {
                    return Err(io::Error::last_os_error());
                }
                Ok(())
            });
        }
        command
            .env("DISPLAY", OsString::from_vec(self.display.clone()))
            .env("XAUTHORITY", &self.authority.path);
        if client {
            command.env("QT_QPA_PLATFORM", "xcb");
        }
    }
    fn spawn_script(&self, name: &OsString) -> io::Result<Child> {
        let mut command = Command::new(name);
        self.environment(&mut command, false);
        command.spawn()
    }
    fn start_client(&mut self) -> io::Result<()> {
        let mut command = Command::new(&self.client_args[0]);
        command.args(&self.client_args[1..]);
        self.environment(&mut command, true);
        self.client = Some(command.spawn()?);
        self.phase = Phase::Running;
        Ok(())
    }
    fn signal(child: &mut Option<Child>, force: bool) {
        if let Some(child) = child.as_mut() {
            // Child has not been reaped; its PID cannot have been reused.
            if force {
                let _ = child.kill();
            } else {
                unsafe {
                    kill(child.id() as c_int, 15);
                }
            }
        }
    }
    fn ended(child: &mut Option<Child>) -> io::Result<Option<bool>> {
        match child.as_mut() {
            None => Ok(Some(true)),
            Some(original) => match original.try_wait()? {
                None => Ok(None),
                Some(status) => {
                    *child = None;
                    Ok(Some(status.success()))
                }
            },
        }
    }
    fn stop(&mut self) {
        if matches!(
            self.phase,
            Phase::Stopping | Phase::StopScript | Phase::Finished
        ) {
            return;
        }
        self.reader = None;
        self.phase = Phase::Stopping;
        self.force_at = Instant::now() + Duration::from_secs(5);
        self.deadline = self.force_at + Duration::from_secs(25);
        self.forced = false;
        for child in [&mut self.client, &mut self.script, &mut self.server] {
            Self::signal(child, false);
        }
    }
    fn tick_inner(&mut self) -> io::Result<()> {
        match self.phase {
            Phase::Idle | Phase::Finished => {}
            Phase::Starting => {
                if Self::ended(&mut self.server)?.is_some() {
                    return Err(io::Error::other(
                        "original X11 server exited before readiness",
                    ));
                }
                if Instant::now() >= self.deadline {
                    return Err(io::Error::new(
                        io::ErrorKind::TimedOut,
                        "X11 display readiness expired",
                    ));
                }
                let mut bytes = [0u8; 32];
                let read = self
                    .reader
                    .as_mut()
                    .ok_or_else(|| invalid("original display pipe missing"))?
                    .read(&mut bytes);
                match read {
                    Err(error)
                        if matches!(
                            error.kind(),
                            io::ErrorKind::WouldBlock | io::ErrorKind::Interrupted
                        ) =>
                    {
                        return Ok(())
                    }
                    Err(error) => return Err(error),
                    Ok(0) => {
                        return Err(io::Error::new(
                            io::ErrorKind::UnexpectedEof,
                            "X11 display pipe closed before readiness",
                        ))
                    }
                    Ok(n) => self.display_input.extend_from_slice(&bytes[..n]),
                }
                if self.display_input.len() > 16 {
                    return Err(invalid("oversized X11 display number"));
                }
                if let Some(end) = self.display_input.iter().position(|b| *b == b'\n') {
                    if end == 0
                        || end + 1 != self.display_input.len()
                        || !self.display_input[..end].iter().all(u8::is_ascii_digit)
                    {
                        return Err(invalid("malformed X11 display number"));
                    }
                    self.display = b":".to_vec();
                    self.display.extend_from_slice(&self.display_input[..end]);
                    self.reader = None;
                    self.authority.add(&self.display)?;
                    self.script = Some(self.spawn_script(&self.setup)?);
                    self.phase = Phase::Setup;
                    self.deadline = Instant::now() + Duration::from_secs(30);
                }
            }
            Phase::Setup => {
                if Self::ended(&mut self.server)?.is_some() {
                    return Err(io::Error::other("original X11 server exited during setup"));
                }
                if Instant::now() >= self.deadline {
                    return Err(io::Error::new(
                        io::ErrorKind::TimedOut,
                        "X11 setup script expired",
                    ));
                }
                if let Some(success) = Self::ended(&mut self.script)? {
                    if !success {
                        return Err(io::Error::other("X11 setup script failed"));
                    }
                    self.start_client()?;
                }
            }
            Phase::Running => {
                if Self::ended(&mut self.server)?.is_some() {
                    return Err(io::Error::other("original X11 server ended"));
                }
                if let Some(success) = Self::ended(&mut self.client)? {
                    if !success {
                        self.fail("X11 session process failed");
                    }
                    self.stop();
                }
            }
            Phase::Stopping => {
                let mut drained = true;
                for child in [&mut self.client, &mut self.script, &mut self.server] {
                    if Self::ended(child)?.is_none() {
                        drained = false;
                    }
                    if !self.forced && Instant::now() >= self.force_at {
                        Self::signal(child, true);
                    }
                }
                if Instant::now() >= self.force_at {
                    self.forced = true;
                }
                if drained {
                    if self.server_started {
                        self.script = Some(self.spawn_script(&self.stop)?);
                        self.phase = Phase::StopScript;
                        self.force_at = Instant::now() + Duration::from_secs(5);
                        self.deadline = self.force_at + Duration::from_secs(5);
                        self.forced = false;
                    } else {
                        self.phase = Phase::Finished;
                    }
                } else if Instant::now() >= self.deadline {
                    self.fail("original X11 child termination remains unconfirmed");
                    self.phase = Phase::Finished;
                }
            }
            Phase::StopScript => {
                if let Some(success) = Self::ended(&mut self.script)? {
                    if !success {
                        self.fail("X11 stop script failed");
                    }
                    self.phase = Phase::Finished;
                } else if Instant::now() >= self.deadline {
                    self.fail("X11 stop script termination remains unconfirmed");
                    self.phase = Phase::Finished;
                } else if !self.forced && Instant::now() >= self.force_at {
                    Self::signal(&mut self.script, true);
                    self.forced = true;
                    self.fail("X11 stop script expired");
                }
            }
        }
        Ok(())
    }
    fn tick(&mut self) {
        if let Err(error) = self.tick_inner() {
            self.fail(error);
            if matches!(self.phase, Phase::Stopping | Phase::StopScript) {
                // Failure while collecting cannot be reported as clean logout.
                for child in [&mut self.client, &mut self.script, &mut self.server] {
                    Self::signal(child, true);
                }
                self.phase = Phase::Finished;
            } else {
                self.stop();
            }
        }
    }
}
impl Drop for Runtime {
    fn drop(&mut self) {
        // Normal shutdown drains through tick(). An unexpected wrapper teardown
        // kills only retained originals. This is not proof of uninterruptible
        // child termination and never manufactures successful session cleanup.
        for child in [&mut self.client, &mut self.script, &mut self.server] {
            Self::signal(child, true);
            let _ = Self::ended(child);
        }
    }
}
#[no_mangle]
pub unsafe extern "C" fn fllm_x11_new(c: &Configuration) -> *mut Runtime {
    if getuid() == 0 {
        return std::ptr::null_mut();
    }
    Box::into_raw(Box::new(Runtime {
        authority: Authority::new(c.directory.copy()),
        seat: OsString::from_vec(c.seat.copy()),
        vt: c.vt.copy(),
        server_args: arguments(c.server, c.server_len),
        client_args: arguments(c.client, c.client_len),
        setup: OsString::from_vec(c.setup.copy()),
        stop: OsString::from_vec(c.stop.copy()),
        phase: Phase::Idle,
        server: None,
        client: None,
        script: None,
        reader: None,
        display_input: Vec::new(),
        display: Vec::new(),
        deadline: Instant::now(),
        force_at: Instant::now(),
        forced: false,
        server_started: false,
        error: Vec::new(),
    }))
}
#[no_mangle]
pub extern "C" fn fllm_x11_start(p: &mut Runtime) -> bool {
    if p.phase != Phase::Idle {
        return false;
    }
    if let Err(error) = p.begin() {
        p.fail(error);
        p.stop();
        return false;
    }
    true
}
#[no_mangle]
pub extern "C" fn fllm_x11_tick(p: &mut Runtime) -> c_int {
    p.tick();
    if p.phase == Phase::Finished {
        if p.error.is_empty() {
            1
        } else {
            -1
        }
    } else {
        0
    }
}
#[no_mangle]
pub extern "C" fn fllm_x11_stop(p: &mut Runtime) {
    p.stop();
}
#[no_mangle]
pub extern "C" fn fllm_x11_error(p: &Runtime) -> Bytes {
    Bytes::view(&p.error)
}
#[no_mangle]
pub unsafe extern "C" fn fllm_x11_free(p: *mut Runtime) {
    if !p.is_null() {
        drop(Box::from_raw(p));
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::{
        fs,
        io::Write,
        os::unix::{ffi::OsStrExt, fs::PermissionsExt},
        thread,
    };
    fn state(dir: &std::path::Path, mode: &str) -> Runtime {
        let server = dir.join("server");
        // One exec'd original fixture process, no compositor or child tree.
        // A Python test fixture is used only to emulate the Xorg displayfd API.
        fs::write(&server,format!(r##"#!/usr/bin/python3
import os,signal,sys,time
fd=int(sys.argv[sys.argv.index('-displayfd')+1])
assert len(open(sys.argv[sys.argv.index('-auth')+1],'rb').read())>0
fds={{p:os.readlink('/proc/self/fd/'+p) for p in os.listdir('/proc/self/fd') if p.isdigit() and int(p)>2 and os.path.exists('/proc/self/fd/'+p)}}
assert len(fds)==1,repr(fds)
mode={mode:?}
if mode=='bad': os.write(fd,b'not-a-display\n')
elif mode=='partial': os.write(fd,b'2')
elif mode=='eof': os.close(fd)
elif mode=='valid': os.write(fd,b'23\n');os.close(fd)
while True: signal.pause()
"##)).unwrap();
        fs::set_permissions(&server, fs::Permissions::from_mode(0o700)).unwrap();
        Runtime {
            authority: Authority::new(dir.as_os_str().as_bytes().to_vec()),
            seat: "seat0".into(),
            vt: b"7".to_vec(),
            server_args: vec![server.into_os_string()],
            client_args: vec!["/bin/true".into()],
            setup: "/bin/true".into(),
            stop: "/bin/true".into(),
            phase: Phase::Idle,
            server: None,
            client: None,
            script: None,
            reader: None,
            display_input: Vec::new(),
            display: Vec::new(),
            deadline: Instant::now(),
            force_at: Instant::now(),
            forced: false,
            server_started: false,
            error: Vec::new(),
        }
    }
    fn drain(r: &mut Runtime) {
        let end = Instant::now() + Duration::from_secs(3);
        while r.phase != Phase::Finished && Instant::now() < end {
            r.tick();
            thread::sleep(Duration::from_millis(5));
        }
        assert_eq!(
            r.phase,
            Phase::Finished,
            "{}",
            String::from_utf8_lossy(&r.error)
        );
        assert!(r.server.is_none() && r.client.is_none() && r.script.is_none());
    }
    #[test]
    fn original_server_readiness_setup_client_logout_and_authority_are_ordered() {
        let dir = super::super::tests::Temp::new();
        let mut r = state(&dir.0, "valid");
        r.begin().unwrap();
        let original = r.server.as_ref().unwrap().id();
        drain(&mut r);
        assert_eq!(r.display, b":23");
        assert!(r.error.is_empty(), "{}", String::from_utf8_lossy(&r.error));
        assert!(!std::path::Path::new(&format!("/proc/{original}")).exists());
        assert!(r.begin().is_err());
    }
    #[test]
    fn failed_start_malformed_eof_partial_expiry_and_cancel_drain_only_originals() {
        for mode in ["bad", "eof", "partial", "cancel", "missing"] {
            let dir = super::super::tests::Temp::new();
            let mut r = state(&dir.0, mode);
            if mode == "missing" {
                r.server_args[0] = dir.0.join("absent").into_os_string();
            }
            if let Err(error) = r.begin() {
                r.fail(error);
                r.stop();
            }
            if mode == "partial" {
                r.deadline = Instant::now();
            }
            if mode == "cancel" {
                r.stop();
            }
            drain(&mut r);
            assert!(r.client.is_none());
            assert!(r.display.is_empty());
            assert_eq!(r.error.is_empty(), mode == "cancel");
        }
    }
    #[test]
    fn setup_failure_and_server_loss_never_launch_client() {
        for failed_setup in [true, false] {
            let dir = super::super::tests::Temp::new();
            let marker = dir.0.join("client-ran");
            let mut r = state(&dir.0, "valid");
            r.client_args = vec!["/usr/bin/touch".into(), marker.clone().into_os_string()];
            if failed_setup {
                r.setup = "/bin/false".into();
            }
            r.begin().unwrap();
            if !failed_setup {
                r.server.as_mut().unwrap().kill().unwrap();
            }
            drain(&mut r);
            assert!(!marker.exists());
            assert!(!r.error.is_empty());
        }
    }
    #[test]
    fn cancel_never_consumes_queued_readiness_or_runs_setup() {
        let dir = super::super::tests::Temp::new();
        let mut r = state(&dir.0, "valid");
        r.begin().unwrap();
        // Replace the fixture stream with queued bytes on a real anonymous pipe.
        let mut pair = [-1; 2];
        assert_eq!(unsafe { pipe2(pair.as_mut_ptr(), 0x80000) }, 0);
        let reader = unsafe { File::from_raw_fd(pair[0]) };
        let mut writer = unsafe { File::from_raw_fd(pair[1]) };
        writer.write_all(b"23\n").unwrap();
        r.reader = Some(reader);
        r.stop();
        drain(&mut r);
        assert!(r.display.is_empty());
        assert!(r.script.is_none());
    }
}
