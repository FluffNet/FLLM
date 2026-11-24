// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
//! Read-only interpretation of the installed PAM faillock policy. This never
//! authenticates or clears a tally. Unknown policy/data returns unavailable.
use std::{
    collections::{HashMap, HashSet},
    ffi::{c_char, c_int, CString},
    fs::OpenOptions,
    io::Read,
    os::unix::fs::{MetadataExt, OpenOptionsExt},
    path::Path,
    time::{SystemTime, UNIX_EPOCH},
};
const LIMIT: usize = 1_048_576;
#[repr(C)]
struct Passwd {
    name: *mut c_char,
    password: *mut c_char,
    uid: u32,
    gid: u32,
    gecos: *mut c_char,
    home: *mut c_char,
    shell: *mut c_char,
}
#[repr(C)]
struct Group {
    name: *mut c_char,
    password: *mut c_char,
    gid: u32,
    members: *mut *mut c_char,
}
unsafe extern "C" {
    fn getpwnam_r(
        name: *const c_char,
        pwd: *mut Passwd,
        buffer: *mut c_char,
        len: usize,
        result: *mut *mut Passwd,
    ) -> c_int;
    fn getgrnam_r(
        name: *const c_char,
        group: *mut Group,
        buffer: *mut c_char,
        len: usize,
        result: *mut *mut Group,
    ) -> c_int;
    fn getgrouplist(user: *const c_char, group: u32, groups: *mut u32, count: *mut c_int) -> c_int;
    fn flock(fd: c_int, operation: c_int) -> c_int;
}
fn account(name: &CString) -> Option<(u32, u32)> {
    unsafe {
        let mut size = 4096;
        while size <= 65536 {
            let mut buf = vec![0; size];
            let mut p = std::mem::zeroed::<Passwd>();
            let mut out = std::ptr::null_mut();
            let r = getpwnam_r(name.as_ptr(), &mut p, buf.as_mut_ptr(), size, &mut out);
            if r == 34 {
                size *= 2;
                continue;
            }
            return if r == 0 && !out.is_null() {
                Some((p.uid, p.gid))
            } else {
                None
            };
        }
        None
    }
}
fn admin_group(name: &str, user: &CString, primary: u32) -> Option<bool> {
    unsafe {
        let name = CString::new(name).ok()?;
        let mut size = 4096;
        while size <= 65536 {
            let mut buf = vec![0; size];
            let mut g = std::mem::zeroed::<Group>();
            let mut out = std::ptr::null_mut();
            let r = getgrnam_r(name.as_ptr(), &mut g, buf.as_mut_ptr(), size, &mut out);
            if r == 34 {
                size *= 2;
                continue;
            }
            if r != 0 || out.is_null() {
                return None;
            }
            let mut n = 0;
            getgrouplist(user.as_ptr(), primary, std::ptr::null_mut(), &mut n);
            if !(1..=65536).contains(&n) {
                return None;
            }
            let mut groups = vec![0; n as usize];
            if getgrouplist(user.as_ptr(), primary, groups.as_mut_ptr(), &mut n) < 0 {
                return None;
            }
            groups.truncate(n as usize);
            return Some(groups.contains(&g.gid));
        }
        None
    }
}
fn read_file(path: &Path, owner: u32, missing: bool) -> Option<Vec<u8>> {
    // Linux open flags; this application is a Linux display manager.
    let f = match OpenOptions::new()
        .read(true)
        .custom_flags(0x20000 | 0x800 | 0x80000)
        .open(path)
    {
        Ok(f) => f,
        Err(e) if missing && e.kind() == std::io::ErrorKind::NotFound => return Some(Vec::new()),
        Err(_) => return None,
    };
    let m = f.metadata().ok()?;
    if !m.is_file()
        || (m.uid() != 0 && m.uid() != owner)
        || m.mode() & 2 != 0
        || (m.mode() & 0o20 != 0 && m.gid() != 0)
        || m.len() > LIMIT as u64
    {
        return None;
    }
    use std::os::fd::AsRawFd;
    if unsafe { flock(f.as_raw_fd(), 1 | 4) } != 0 {
        return None;
    }
    let mut data = Vec::new();
    f.take((LIMIT + 1) as u64).read_to_end(&mut data).ok()?;
    if data.len() > LIMIT {
        None
    } else {
        Some(data)
    }
}
fn options(
    service: &str,
    etc: &Path,
    vendor: &Path,
    seen: &mut HashSet<String>,
    out: &mut Vec<String>,
) -> Option<()> {
    if service.is_empty()
        || !service
            .bytes()
            .all(|b| b.is_ascii_alphanumeric() || b"_.-".contains(&b))
        || seen.len() >= 16
        || !seen.insert(service.into())
    {
        return None;
    }
    let configured = etc.join(service);
    let path = if configured.exists() {
        configured
    } else {
        vendor.join(service)
    };
    let bytes = read_file(&path, 0, false)?;
    let text = std::str::from_utf8(&bytes).ok()?;
    for line in text.lines() {
        let fields: Vec<_> = line.split('#').next()?.split_whitespace().collect();
        if fields.len() < 3 || !matches!(fields[0], "auth" | "-auth") {
            continue;
        }
        if matches!(fields[1], "include" | "substack") {
            options(fields[2], etc, vendor, seen, out)?;
        }
        for i in 2..fields.len() {
            if fields[i].rsplit('/').next() == Some("pam_faillock.so")
                && fields[i + 1..].contains(&"preauth")
            {
                if !out.is_empty() {
                    return None;
                }
                *out = fields[i + 1..].iter().map(|s| s.to_string()).collect();
            }
        }
    }
    Some(())
}
fn read_user(name: &str, etc: &Path, vendor: &Path) -> Option<i64> {
    if name.is_empty()
        || name.encode_utf16().count() > 256
        || name.contains('/')
        || matches!(name, "." | "..")
    {
        return None;
    }
    let user = CString::new(name).ok()?;
    let (uid, gid) = account(&user)?;
    let mut opts = Vec::new();
    options("plasmalogin", etc, vendor, &mut HashSet::new(), &mut opts)?;
    if opts.is_empty() {
        return None;
    }
    let config = opts
        .iter()
        .filter_map(|s| s.strip_prefix("conf="))
        .last()
        .unwrap_or("/etc/security/faillock.conf");
    if !config.starts_with('/') {
        return None;
    }
    let bytes = read_file(
        Path::new(config),
        0,
        config == "/etc/security/faillock.conf",
    )?;
    let mut values = HashMap::new();
    for line in std::str::from_utf8(&bytes).ok()?.lines() {
        let line = line.split('#').next()?.trim();
        if line.is_empty() {
            continue;
        }
        let (key, value) = line.split_once('=').unwrap_or((line, ""));
        values.insert(key.trim().to_string(), value.trim().to_string());
    }
    for opt in opts {
        let (k, v) = opt.split_once('=').unwrap_or((&opt, ""));
        values.insert(k.to_string(), v.to_string());
    }
    if values.contains_key("local_users_only") {
        let passwd = read_file(Path::new("/etc/passwd"), 0, false)?;
        let prefix = format!("{name}:");
        if !passwd
            .split(|&b| b == b'\n')
            .any(|line| line.starts_with(prefix.as_bytes()))
        {
            return Some(0);
        }
    }
    let mut admin = uid == 0;
    if let Some(g) = values.get("admin_group") {
        admin |= admin_group(g, &user, gid)?;
    }
    if admin && !values.contains_key("even_deny_root") && !values.contains_key("root_unlock_time") {
        return Some(0);
    }
    let number = |key: &str, default: u32| -> Option<u32> {
        match values.get(key) {
            None => Some(default),
            Some(v) if v == "never" && key.ends_with("unlock_time") => Some(0),
            Some(v) => v.parse::<u32>().ok().filter(|&n| n <= 604800),
        }
    };
    let deny = number("deny", 3)?;
    let interval = number("fail_interval", 900)?;
    let mut unlock = number("unlock_time", 600)?;
    if admin {
        unlock = number("root_unlock_time", unlock)?;
    }
    let dir = values
        .get("dir")
        .map_or("/var/run/faillock", String::as_str);
    if !dir.starts_with('/') {
        return None;
    }
    let data = read_file(&Path::new(dir).join(name), uid, true)?;
    let now = SystemTime::now().duration_since(UNIX_EPOCH).ok()?.as_secs();
    Some(unsafe {
        crate::policy::fllm_faillock_remaining(
            data.as_ptr(),
            data.len(),
            now,
            deny,
            interval,
            unlock,
        )
    })
}
#[no_mangle]
pub unsafe extern "C" fn fllm_lockout_read(
    name: crate::Text,
    etc: crate::Text,
    vendor: crate::Text,
) -> i64 {
    let (Ok(name), Ok(etc), Ok(vendor)) = (
        String::from_utf16(&name.copy()),
        String::from_utf16(&etc.copy()),
        String::from_utf16(&vendor.copy()),
    ) else {
        return -2;
    };
    read_user(&name, Path::new(&etc), Path::new(&vendor)).unwrap_or(-2)
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn invalid_user_never_reads_policy() {
        for n in ["", "..", "a/b", "a\0b"] {
            assert_eq!(
                read_user(n, Path::new("/missing"), Path::new("/missing")),
                None
            );
        }
    }
    #[test]
    fn missing_optional_file_is_empty() {
        assert_eq!(
            read_file(Path::new("/nonexistent-fllm-test-file"), 0, true),
            Some(vec![])
        );
    }
    #[test]
    fn directory_is_not_a_tally() {
        assert!(read_file(Path::new("/tmp"), 0, false).is_none());
    }
}
