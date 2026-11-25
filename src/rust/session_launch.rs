// SPDX-FileCopyrightText: 2015 Pier Luigi Fiorini <pierluigi.fiorini@gmail.com>
// SPDX-FileCopyrightText: 2014 Martin Briza <mbriza@redhat.com>
// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
//! Original QProcess child setup. Freeze only launch inputs before fork; resolve
//! NSS inside the configured namespaces, and preserve PAM's supplementary groups.
use crate::{
    auth_prompt::Bytes,
    identity::{self, Identity},
    virtual_terminal, Text,
};
use std::{
    collections::BTreeSet,
    ffi::{c_char, c_int, c_ulong, CStr, CString},
    fs::OpenOptions,
    io,
    os::{
        fd::{AsRawFd, IntoRawFd},
        unix::fs::OpenOptionsExt,
    },
    ptr,
};
unsafe extern "C" {
    fn dup2(old: c_int, new: c_int) -> c_int;
    fn fcntl(fd: c_int, command: c_int, ...) -> c_int;
    fn setsid() -> c_int;
    fn ioctl(fd: c_int, request: c_ulong, ...) -> c_int;
    fn setns(fd: c_int, kind: c_int) -> c_int;
    fn setgid(gid: u32) -> c_int;
    fn setuid(uid: u32) -> c_int;
    fn getgroups(count: c_int, groups: *mut u32) -> c_int;
    fn getgrouplist(name: *const c_char, gid: u32, groups: *mut u32, count: *mut c_int) -> c_int;
    fn setgroups(count: usize, groups: *const u32) -> c_int;
    fn chdir(path: *const c_char) -> c_int;
}
const GROUP_LIMIT: usize = 65536;
#[derive(Default)]
pub struct Launch {
    path: Vec<u16>,
    program: Vec<u16>,
    argument: Vec<u16>,
    error: Vec<u16>,
    username: Option<CString>,
    namespaces: Vec<CString>,
    vt: i32,
    kind: u32,
    greeter: bool,
    configured: bool,
    ready: bool,
}
#[repr(C)]
pub struct Configuration {
    kind: Text,
    class: Text,
    username: Bytes,
    namespaces: *const Bytes,
    namespace_count: usize,
    session_command: Text,
    x11_helper: Text,
    wayland_command: Text,
    vt: i32,
}
fn checked(rc: i32) -> io::Result<()> {
    if rc < 0 {
        Err(io::Error::last_os_error())
    } else {
        Ok(())
    }
}
unsafe fn cstring(bytes: Bytes) -> io::Result<CString> {
    if bytes.len > 0 && bytes.data.is_null() {
        return Err(io::ErrorKind::InvalidInput.into());
    }
    let data = if bytes.len == 0 {
        &[]
    } else {
        std::slice::from_raw_parts(bytes.data, bytes.len)
    };
    CString::new(data).map_err(|_| io::ErrorKind::InvalidInput.into())
}
impl Launch {
    unsafe fn configure(&mut self, c: &Configuration) -> io::Result<()> {
        if self.configured {
            return Err(io::Error::other("Original session launch already consumed"));
        }
        self.configured = true;
        self.kind = match c.kind.copy().as_slice() {
            [120, 49, 49] => 1,
            [119, 97, 121, 108, 97, 110, 100] => 2,
            _ => 0,
        };
        if self.kind == 0 {
            return Err(io::Error::other(
                "Unable to run user session: unknown session type",
            ));
        }
        self.greeter = c.class.copy() == "greeter".encode_utf16().collect::<Vec<_>>();
        self.vt = c.vt;
        let username = cstring(c.username)?;
        if username.as_bytes().is_empty() {
            return Err(io::Error::other("Empty original login account"));
        }
        self.username = Some(username);
        if c.namespace_count > 0 {
            if c.namespaces.is_null() {
                return Err(io::ErrorKind::InvalidInput.into());
            }
            for ns in std::slice::from_raw_parts(c.namespaces, c.namespace_count) {
                self.namespaces.push(cstring(*ns)?);
            }
        }
        if self.kind == 1 {
            self.program = c.x11_helper.copy();
            self.argument = c.session_command.copy();
            self.argument.extend(" \"".encode_utf16());
            self.argument.extend_from_slice(&self.path);
            self.argument.push(34);
        } else {
            self.program = c.wayland_command.copy();
            self.argument = self.path.clone();
        }
        self.ready = true;
        Ok(())
    }
}
trait ChildOperations {
    fn input(&mut self, vt: i32) -> io::Result<bool>;
    fn leader(&mut self) -> io::Result<()>;
    fn controlling(&mut self) -> io::Result<()>;
    fn jump(&mut self, vt: i32, x11: bool);
    fn namespace(&mut self, name: &CStr) -> io::Result<()>;
    fn account(&mut self, name: &CStr) -> io::Result<Identity>;
    fn group(&mut self, gid: u32) -> io::Result<()>;
    fn pam_groups(&mut self) -> io::Result<Vec<u32>>;
    fn user_groups(&mut self, name: &CStr, gid: u32) -> io::Result<Vec<u32>>;
    fn groups(&mut self, groups: &[u32]) -> io::Result<()>;
    fn user(&mut self, uid: u32) -> io::Result<()>;
    fn home(&mut self, path: &[u8]) -> io::Result<()>;
}
struct Native;
impl ChildOperations for Native {
    fn input(&mut self, vt: i32) -> io::Result<bool> {
        let terminal = if vt > 0 {
            OpenOptions::new()
                .read(true)
                .write(true)
                .custom_flags(0x100 | 0x80000)
                .open(format!("/dev/tty{vt}"))
                .ok()
        } else {
            None
        };
        let controlling = terminal.is_some();
        let input = match terminal {
            Some(fd) => fd,
            None => OpenOptions::new()
                .read(true)
                .write(true)
                .custom_flags(0x80000)
                .open("/dev/null")?,
        };
        checked(unsafe { dup2(input.as_raw_fd(), 0) })?;
        if input.as_raw_fd() == 0 {
            checked(unsafe { fcntl(0, 2, 0) })?; // dup2(fd,fd) leaves FD_CLOEXEC unchanged
            let _ = input.into_raw_fd();
        }
        Ok(controlling)
    }
    fn leader(&mut self) -> io::Result<()> {
        checked(unsafe { setsid() })
    }
    fn controlling(&mut self) -> io::Result<()> {
        checked(unsafe { ioctl(0, 0x540e, 0) })
    }
    fn jump(&mut self, vt: i32, x11: bool) {
        virtual_terminal::fllm_vt_jump(vt, x11);
    }
    fn namespace(&mut self, name: &CStr) -> io::Result<()> {
        use std::{ffi::OsStr, os::unix::ffi::OsStrExt};
        let fd = OpenOptions::new()
            .read(true)
            .custom_flags(0x80000)
            .open(OsStr::from_bytes(name.to_bytes()))?;
        checked(unsafe { setns(fd.as_raw_fd(), 0) })
    }
    fn account(&mut self, name: &CStr) -> io::Result<Identity> {
        identity::lookup(name).ok_or_else(|| {
            io::Error::other("Could not resolve original login account in session namespace")
        })
    }
    fn group(&mut self, gid: u32) -> io::Result<()> {
        checked(unsafe { setgid(gid) })
    }
    fn pam_groups(&mut self) -> io::Result<Vec<u32>> {
        let count = unsafe { getgroups(0, ptr::null_mut()) };
        checked(count)?;
        if count as usize > GROUP_LIMIT {
            return Err(io::Error::other("PAM group count exceeds Linux limit"));
        }
        let mut groups = vec![0; count as usize];
        if count > 0 {
            let actual = unsafe { getgroups(count, groups.as_mut_ptr()) };
            checked(actual)?;
            groups.truncate(actual as usize);
        }
        Ok(groups)
    }
    fn user_groups(&mut self, name: &CStr, gid: u32) -> io::Result<Vec<u32>> {
        let mut count = 0;
        unsafe { getgrouplist(name.as_ptr(), gid, ptr::null_mut(), &mut count) };
        if count < 0 || count as usize > GROUP_LIMIT {
            return Err(io::Error::other("NSS group count exceeds Linux limit"));
        }
        let mut groups = vec![0; count as usize];
        if unsafe { getgrouplist(name.as_ptr(), gid, groups.as_mut_ptr(), &mut count) } < 0
            || count < 0
            || count as usize > groups.len()
        {
            return Err(io::Error::other(
                "Could not read original account's supplementary groups",
            ));
        }
        groups.truncate(count as usize);
        Ok(groups)
    }
    fn groups(&mut self, groups: &[u32]) -> io::Result<()> {
        checked(unsafe { setgroups(groups.len(), groups.as_ptr()) })
    }
    fn user(&mut self, uid: u32) -> io::Result<()> {
        checked(unsafe { setuid(uid) })
    }
    fn home(&mut self, path: &[u8]) -> io::Result<()> {
        let path = CString::new(path).map_err(|_| io::Error::from(io::ErrorKind::InvalidInput))?;
        checked(unsafe { chdir(path.as_ptr()) })
    }
}
struct Failure {
    stage: &'static str,
    error: io::Error,
}
fn stage<T>(name: &'static str, result: io::Result<T>) -> Result<T, Failure> {
    result.map_err(|error| Failure { stage: name, error })
}
fn setup<O: ChildOperations>(p: &Launch, ops: &mut O) -> Result<(), Failure> {
    if !p.ready {
        return Err(Failure {
            stage: "incomplete original launch",
            error: io::ErrorKind::InvalidInput.into(),
        });
    }
    let username = p.username.as_ref().ok_or_else(|| Failure {
        stage: "launch configuration",
        error: io::ErrorKind::InvalidInput.into(),
    })?;
    let control = stage("standard input", ops.input(p.vt))?;
    stage("session leader", ops.leader())?;
    if control {
        stage("controlling terminal", ops.controlling())?;
    }
    if p.vt > 0 {
        ops.jump(p.vt, p.kind == 1);
    }
    for ns in &p.namespaces {
        stage("configured namespace", ops.namespace(ns))?;
    }
    // Do not move this lookup into the parent: namespace-specific NSS policy must
    // determine the exact account used for the original child credential drop.
    let account = stage("original account", ops.account(username))?;
    stage("primary group", ops.group(account.gid))?;
    let mut groups = stage("PAM supplementary groups", ops.pam_groups())?;
    let name = CString::new(account.name).map_err(|_| Failure {
        stage: "canonical account",
        error: io::ErrorKind::InvalidInput.into(),
    })?;
    groups.extend(stage(
        "account supplementary groups",
        ops.user_groups(&name, account.gid),
    )?);
    let groups = groups
        .into_iter()
        .collect::<BTreeSet<_>>()
        .into_iter()
        .collect::<Vec<_>>();
    if groups.len() > GROUP_LIMIT {
        return Err(Failure {
            stage: "combined groups",
            error: io::ErrorKind::InvalidInput.into(),
        });
    }
    stage("supplementary groups", ops.groups(&groups))?;
    stage("account credentials", ops.user(account.uid))?;
    stage("account home", ops.home(&account.home))?;
    Ok(())
}
#[no_mangle]
pub extern "C" fn fllm_session_launch_new() -> *mut Launch {
    Box::into_raw(Box::new(Launch::default()))
}
#[no_mangle]
pub unsafe extern "C" fn fllm_session_launch_free(p: *mut Launch) {
    if !p.is_null() {
        drop(Box::from_raw(p));
    }
}
#[no_mangle]
pub unsafe extern "C" fn fllm_session_launch_path(p: &mut Launch, path: Text) {
    if !p.configured {
        p.path = path.copy();
    }
}
#[no_mangle]
pub unsafe extern "C" fn fllm_session_launch_configure(p: &mut Launch, c: &Configuration) -> bool {
    match p.configure(c) {
        Ok(()) => true,
        Err(e) => {
            p.error = e.to_string().encode_utf16().collect();
            false
        }
    }
}
#[no_mangle]
pub extern "C" fn fllm_session_launch_text(p: &Launch, field: u32) -> Text {
    Text::view(match field {
        0 => &p.path,
        1 => &p.program,
        2 => &p.argument,
        3 => &p.error,
        _ => &[],
    })
}
#[no_mangle]
pub extern "C" fn fllm_session_launch_value(p: &Launch, field: u32) -> i32 {
    match field {
        0 => p.kind as i32,
        1 => i32::from(p.kind == 2 && p.greeter),
        2 => {
            if p.greeter {
                5000
            } else {
                60000
            }
        }
        _ => 0,
    }
}
#[no_mangle]
pub extern "C" fn fllm_session_launch_child(p: &Launch) -> i32 {
    match setup(p, &mut Native) {
        Ok(()) => 0,
        Err(e) => {
            eprintln!("Session child setup failed at {}: {}", e.stage, e.error);
            if e.stage == "controlling terminal" {
                4
            } else {
                3
            }
        }
    }
}
#[cfg(test)]
mod tests {
    use super::*;
    #[derive(Default)]
    struct Fake {
        calls: Vec<&'static str>,
        fail: Option<&'static str>,
        actual_groups: Vec<u32>,
        empty: bool,
    }
    impl Fake {
        fn call(&mut self, s: &'static str) -> io::Result<()> {
            self.calls.push(s);
            if self.fail == Some(s) {
                Err(io::ErrorKind::PermissionDenied.into())
            } else {
                Ok(())
            }
        }
    }
    impl ChildOperations for Fake {
        fn input(&mut self, _: i32) -> io::Result<bool> {
            self.call("input")?;
            Ok(true)
        }
        fn leader(&mut self) -> io::Result<()> {
            self.call("leader")
        }
        fn controlling(&mut self) -> io::Result<()> {
            self.call("tty")
        }
        fn jump(&mut self, _: i32, _: bool) {
            self.calls.push("jump");
        }
        fn namespace(&mut self, _: &CStr) -> io::Result<()> {
            self.call("namespace")
        }
        fn account(&mut self, _: &CStr) -> io::Result<Identity> {
            self.call("account")?;
            Ok(Identity {
                uid: 123,
                gid: 456,
                name: b"canonical".to_vec(),
                home: b"/original".to_vec(),
                shell: b"/bin/sh".to_vec(),
                needs_password: true,
            })
        }
        fn group(&mut self, gid: u32) -> io::Result<()> {
            assert_eq!(gid, 456);
            self.call("gid")
        }
        fn pam_groups(&mut self) -> io::Result<Vec<u32>> {
            self.call("pam-groups")?;
            Ok(if self.empty { vec![] } else { vec![42, 56] })
        }
        fn user_groups(&mut self, name: &CStr, _: u32) -> io::Result<Vec<u32>> {
            assert_eq!(name, c"canonical");
            self.call("user-groups")?;
            Ok(if self.empty { vec![] } else { vec![56, 456] })
        }
        fn groups(&mut self, g: &[u32]) -> io::Result<()> {
            self.actual_groups = g.to_vec();
            self.call("set-groups")
        }
        fn user(&mut self, uid: u32) -> io::Result<()> {
            assert_eq!(uid, 123);
            self.call("uid")
        }
        fn home(&mut self, p: &[u8]) -> io::Result<()> {
            assert_eq!(p, b"/original");
            self.call("home")
        }
    }
    fn plan() -> Launch {
        Launch {
            username: Some(c"input".to_owned()),
            namespaces: vec![c"/namespace".to_owned()],
            vt: 3,
            kind: 2,
            configured: true,
            ready: true,
            ..Launch::default()
        }
    }
    #[test]
    fn namespace_lookup_and_original_pam_groups_keep_their_order() {
        let mut ops = Fake::default();
        assert!(setup(&plan(), &mut ops).is_ok());
        assert_eq!(
            ops.calls,
            [
                "input",
                "leader",
                "tty",
                "jump",
                "namespace",
                "account",
                "gid",
                "pam-groups",
                "user-groups",
                "set-groups",
                "uid",
                "home"
            ]
        );
        assert_eq!(ops.actual_groups, [42, 56, 456]);
    }
    #[test]
    fn every_credential_failure_stops_before_later_side_effects() {
        for (index, name) in [
            "input",
            "leader",
            "tty",
            "jump",
            "namespace",
            "account",
            "gid",
            "pam-groups",
            "user-groups",
            "set-groups",
            "uid",
            "home",
        ]
        .iter()
        .enumerate()
        {
            if *name == "jump" {
                continue;
            }
            let mut ops = Fake {
                fail: Some(name),
                ..Fake::default()
            };
            assert!(setup(&plan(), &mut ops).is_err());
            assert_eq!(ops.calls.len(), index + 1);
            assert_eq!(ops.calls.last(), Some(name));
        }
        let mut ops = Fake {
            empty: true,
            ..Fake::default()
        };
        assert!(setup(&plan(), &mut ops).is_ok());
        assert!(ops.calls.contains(&"set-groups"));
        assert!(ops.actual_groups.is_empty());
    }
    #[test]
    fn frozen_launch_rejects_reconfiguration_and_missing_identity() {
        let mut p = plan();
        let empty = Text::view(&[]);
        let c = Configuration {
            kind: empty,
            class: empty,
            username: Bytes::view(b"name"),
            namespaces: ptr::null(),
            namespace_count: 0,
            session_command: empty,
            x11_helper: empty,
            wayland_command: empty,
            vt: 9,
        };
        assert!(!unsafe { fllm_session_launch_configure(&mut p, &c) });
        assert_eq!(p.vt, 3);
        assert!(setup(&Launch::default(), &mut Fake::default()).is_err());
    }
    #[test]
    #[ignore = "explicit root-only original child credential fixture; no tty, PAM or desktop"]
    fn root_original_child_drops_to_system_nobody() {
        unsafe extern "C" {
            fn fork() -> i32;
            fn waitpid(pid: i32, status: *mut i32, flags: i32) -> i32;
            fn _exit(code: i32) -> !;
            fn getuid() -> u32;
            fn getgid() -> u32;
            fn close(fd: i32) -> i32;
        }
        assert_eq!(unsafe { getuid() }, 0);
        let account = identity::lookup(c"nobody").unwrap();
        assert_ne!(account.uid, 0);
        let p = Launch {
            username: Some(c"nobody".to_owned()),
            kind: 2,
            configured: true,
            ready: true,
            ..Launch::default()
        };
        let pid = unsafe { fork() };
        assert!(pid >= 0);
        if pid == 0 {
            unsafe { close(0) }; // Exercise stdin being the newly opened descriptor.
            let rc = fllm_session_launch_child(&p);
            let valid = rc == 0
                && unsafe { getuid() } == account.uid
                && unsafe { getgid() } == account.gid
                && unsafe { fcntl(0, 1) } == 0;
            unsafe { _exit(if valid { 0 } else { 1 }) };
        }
        let mut status = 0;
        assert_eq!(unsafe { waitpid(pid, &mut status, 0) }, pid);
        assert_eq!(status, 0);
        assert_eq!(unsafe { getuid() }, 0);
    }
}
