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
