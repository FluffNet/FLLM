// SPDX-License-Identifier: GPL-2.0-or-later
#[path = "../daemon/fingerprint.rs"]
mod fingerprint;

use std::{
    collections::BTreeMap,
    ffi::{c_char, c_int, c_void, CStr},
    fs,
    os::unix::fs::MetadataExt,
    path::Path,
    ptr,
};

#[link(name = "systemd")]
unsafe extern "C" {
    fn sd_get_sessions(sessions: *mut *mut *mut c_char) -> c_int;
    fn sd_session_get_uid(session: *const c_char, uid: *mut u32) -> c_int;
    fn sd_session_get_username(session: *const c_char, value: *mut *mut c_char) -> c_int;
    fn sd_session_get_class(session: *const c_char, value: *mut *mut c_char) -> c_int;
    fn sd_session_get_type(session: *const c_char, value: *mut *mut c_char) -> c_int;
    fn sd_session_get_state(session: *const c_char, value: *mut *mut c_char) -> c_int;
}

unsafe extern "C" {
    fn getuid() -> u32;
    fn free(value: *mut c_void);
}

type SessionProperty = unsafe extern "C" fn(*const c_char, *mut *mut c_char) -> c_int;

fn property(session: &CStr, getter: SessionProperty) -> Option<String> {
    let mut value = ptr::null_mut();
    if unsafe { getter(session.as_ptr(), &mut value) } < 0 || value.is_null() {
        return None;
    }
    let string = unsafe { CStr::from_ptr(value) }
        .to_str()
        .ok()
        .map(str::to_owned);
    unsafe { free(value.cast()) };
    string
}

fn graphical_session(class: &str, kind: &str, state: &str) -> bool {
    matches!(class, "user" | "user-early")
        && matches!(kind, "x11" | "wayland")
        && matches!(state, "active" | "online")
}

fn remote_connected(runtime: &Path, username: &str, uid: u32) -> bool {
    if username.is_empty() || username.contains('/') {
        return false;
    }
    let marker = runtime.join(format!("fnrdp-host-{username}/active"));
    fs::symlink_metadata(marker).is_ok_and(|meta| meta.is_file() && meta.uid() == uid)
}

// A locker already belongs to a graphical session. Only inspect the marker
// for its login name, using the locker process's own UID for the owner check.
#[no_mangle]
pub unsafe extern "C" fn fllm_locker_remote(login: *const c_char) -> bool {
    if login.is_null() {
        return false;
    }
    unsafe { CStr::from_ptr(login) }
        .to_str()
        .is_ok_and(|name| remote_connected(Path::new("/run"), name, unsafe { getuid() }))
}

fn is_desktop(session: &CStr) -> Option<bool> {
    Some(graphical_session(
        &property(session, sd_session_get_class)?,
        &property(session, sd_session_get_type)?,
        &property(session, sd_session_get_state)?,
    ))
}

fn desktop_user(session: &CStr) -> Option<(u32, bool)> {
    let mut uid = 0;
    if unsafe { sd_session_get_uid(session.as_ptr(), &mut uid) } < 0 {
        return None;
    }
    let remote = property(session, sd_session_get_username)
        .is_some_and(|username| remote_connected(Path::new("/run"), &username, uid));
    Some((uid, remote))
}

// NSS can resolve a typed domain account without enumerating its users.
// Inspect the passwd sources only. Never contact a directory from the UI.
fn directory_logins(nss: &str) -> bool {
    nss.lines().any(|line| {
        let line = line.split('#').next().unwrap_or_default();
        let Some((database, sources)) = line.split_once(':') else {
            return false;
        };
        database.trim() == "passwd"
            && sources
                .split_whitespace()
                .any(|source| matches!(source, "ldap" | "winbind" | "sss"))
    })
}

#[no_mangle]
pub extern "C" fn fllm_directory_logins() -> bool {
    fs::read_to_string("/etc/nsswitch.conf").is_ok_and(|text| directory_logins(&text))
}

fn visit_sessions(mut visit: impl FnMut(&CStr)) -> bool {
    let mut sessions = ptr::null_mut();
    let count = unsafe { sd_get_sessions(&mut sessions) };
    if count < 0 || sessions.is_null() {
        return count == 0;
    }
    for index in 0..count as usize {
        let session = unsafe { *sessions.add(index) };
        visit(unsafe { CStr::from_ptr(session) });
        unsafe { free(session.cast()) };
    }
    unsafe { free(sessions.cast()) };
    true
}

// Same states as the account indicators. A missing session record warrants
// a generic warning, but only a verified FNRDP marker warrants the remote one.
#[no_mangle]
pub extern "C" fn fllm_desktop_status() -> c_int {
    let mut status = 0;
    let read = visit_sessions(|session| {
        if status == 2 {
            return;
        }
        match is_desktop(session) {
            Some(true) if desktop_user(session).is_some_and(|(_, remote)| remote) => status = 2,
            Some(true) | None => status = 1,
            Some(false) => {}
        }
    });
    if read {
        status
    } else {
        1
    }
}

#[no_mangle]
pub extern "C" fn fllm_connection_statuses(
    context: *mut c_void,
    add: extern "C" fn(*mut c_void, u32, bool),
) {
    let mut users = BTreeMap::<u32, bool>::new();
    visit_sessions(|session| {
        if is_desktop(session) != Some(true) {
            return;
        }
        if let Some((uid, remote)) = desktop_user(session) {
            *users.entry(uid).or_default() |= remote;
        }
    });

    for (uid, remote) in users {
        add(context, uid, remote);
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn directory_accounts_need_a_passwd_provider() {
        for provider in ["sss", "winbind", "ldap"] {
            assert!(directory_logins(&format!(
                "passwd: files [NOTFOUND=continue] {provider}"
            )));
        }
        assert!(!directory_logins(
            "passwd: files systemd # ldap\ngroup: sss\n# passwd: winbind"
        ));
    }

    #[test]
    fn only_live_graphical_desktops_are_counted() {
        assert!(graphical_session("user", "wayland", "active"));
        assert!(graphical_session("user-early", "x11", "online"));
        assert!(!graphical_session("greeter", "wayland", "active"));
        assert!(!graphical_session("user", "tty", "active"));
        assert!(!graphical_session("user", "wayland", "closing"));
        assert!(!graphical_session("manager", "wayland", "online"));
    }

    #[test]
    fn live_remote_marker_requires_a_regular_file_owned_by_the_user() {
        let runtime = std::env::temp_dir().join(format!("fllm-connections-{}", std::process::id()));
        let worker = runtime.join("fnrdp-host-test");
        fs::create_dir_all(&worker).unwrap();
        let uid = fs::metadata(&worker).unwrap().uid();
        assert!(!remote_connected(&runtime, "test", uid));
        fs::write(worker.join("active"), "active\n").unwrap();
        assert!(remote_connected(&runtime, "test", uid));
        assert!(!remote_connected(&runtime, "test", uid.wrapping_add(1)));
        fs::rename(worker.join("active"), worker.join("inactive")).unwrap();
        std::os::unix::fs::symlink("inactive", worker.join("active")).unwrap();
        assert!(!remote_connected(&runtime, "test", uid));
        fs::remove_dir_all(runtime).unwrap();
    }
}
