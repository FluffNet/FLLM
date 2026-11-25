// SPDX-License-Identifier: GPL-2.0-or-later
use std::{env, fs, io, path::PathBuf};

pub const COMPONENTS: [&str; 2] = ["greeter", "wallpaper"];

pub fn file(component: &str, field: &str) -> io::Result<PathBuf> {
    let runtime = env::var_os("XDG_RUNTIME_DIR").ok_or(io::ErrorKind::NotFound)?;
    Ok(PathBuf::from(runtime).join(format!("fllm-memory-{component}-{field}")))
}

pub fn read(component: &str, field: &str) -> Option<String> {
    fs::read_to_string(file(component, field).ok()?).ok()
}

pub fn write(component: &str, field: &str, value: &str) -> io::Result<()> {
    let path = file(component, field)?;
    let temp = path.with_extension(format!("tmp-{}", std::process::id()));
    fs::write(&temp, value)?;
    fs::rename(temp, path)
}

pub fn valid_id(id: &str) -> bool {
    id.len() == 32 && id.bytes().all(|b| b.is_ascii_hexdigit())
}

pub fn pending(component: &str) -> Option<String> {
    let current = read(component, "active").unwrap_or_default();
    let current_id = current.lines().next();
    for field in ["oom", "warning"] {
        let Some(id) = read(component, field) else {
            continue;
        };
        let ack = read(component, &format!("{field}-ack"));
        if !valid_id(&id) || ack.as_deref() == Some(&id) {
            continue;
        }
        if field == "warning" && read(component, "oom").as_deref() == Some(&id) {
            continue;
        }
        let mut state = field;
        if field == "oom" && current_id.is_some_and(|v| v != id && valid_id(v)) {
            state = "restarted";
        }
        return Some(format!("{component}/{state}/{id}"));
    }
    None
}

#[cfg(test)]
mod incident_tests {
    use super::*;

    #[test]
    fn outage_recovery_and_dismissal_survive_missing_views() {
        // Only this test uses incident storage in this test executable.
        let dir = env::temp_dir().join(format!("fllm-incident-test-{}", std::process::id()));
        fs::create_dir(&dir).unwrap();
        env::set_var("XDG_RUNTIME_DIR", &dir);
        let first = "1".repeat(32);
        let next = "2".repeat(32);
        for name in COMPONENTS {
            assert_eq!(pending(name), None);
            write(name, "warning", &first).unwrap();
            assert_eq!(pending(name), Some(format!("{name}/warning/{first}")));
            write(name, "warning-ack", &first).unwrap();
            assert_eq!(pending(name), None);
            write(name, "oom", &first).unwrap();
            assert_eq!(pending(name), Some(format!("{name}/oom/{first}")));
            write(name, "active", &format!("{next}\ngroup")).unwrap();
            assert_eq!(pending(name), Some(format!("{name}/restarted/{first}")));
            write(name, "oom-ack", &first).unwrap();
            assert_eq!(pending(name), None);
        }
        fs::remove_dir_all(dir).unwrap();
    }
}
