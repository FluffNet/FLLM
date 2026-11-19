// SPDX-License-Identifier: GPL-2.0-or-later
// Read-only Linux accounting. Private output; no process memory contents,
// command lines, environment, credentials, signals or service mutations.
use std::{
    collections::BTreeSet,
    env,
    fs::{self, File, OpenOptions},
    io::{self, Read, Write},
    os::unix::fs::{DirBuilderExt, MetadataExt, OpenOptionsExt},
    path::{Path, PathBuf},
    thread,
    time::{Duration, SystemTime, UNIX_EPOCH},
};
const CAP: u64 = 4 * 1024 * 1024;
fn read(path: impl AsRef<Path>, cap: u64) -> io::Result<String> {
    let mut bytes = Vec::new();
    File::open(path)?.take(cap + 1).read_to_end(&mut bytes)?;
    if bytes.len() as u64 > cap {
        return Err(io::Error::other("bounded read exceeded"));
    }
    Ok(String::from_utf8_lossy(&bytes).into_owned())
}
fn output(path: impl AsRef<Path>) -> io::Result<File> {
    OpenOptions::new()
        .write(true)
        .create_new(true)
        .mode(0o600)
        .open(path)
}
fn clean(s: &str) -> String {
    s.chars()
        .map(|c| if c.is_control() { ' ' } else { c })
        .collect()
}
fn start(stat: &str) -> Option<&str> {
    stat.rsplit_once(") ")?.1.split_whitespace().nth(19)
}
fn value<'a>(s: &'a str, key: &str) -> &'a str {
    s.lines()
        .find_map(|l| l.strip_prefix(key)?.strip_prefix(':').map(str::trim))
        .unwrap_or("unavailable")
}
fn dir(path: &Path) -> io::Result<()> {
    fs::DirBuilder::new().mode(0o700).create(path)
}
fn save(from: impl AsRef<Path>, to: impl AsRef<Path>, errors: &mut File) -> io::Result<()> {
    match read(from.as_ref(), CAP) {
        Ok(s) => output(to)?.write_all(s.as_bytes()),
        Err(e) => writeln!(errors, "{}: {}", from.as_ref().display(), e),
    }
}
fn cgroup_path(line: &str) -> Option<PathBuf> {
    let p = line.strip_prefix("0::/")?;
    if p.starts_with('/') || p.split('/').any(|part| part == "..") {
        return None;
    }
    Some(Path::new("/sys/fs/cgroup").join(p))
}
fn sample(dest: &Path) -> io::Result<()> {
    dir(dest)?;
    let mut errors = output(dest.join("errors.txt"))?;
    for (from, name) in [
        ("/proc/meminfo", "meminfo"),
        ("/proc/vmstat", "vmstat"),
        ("/proc/pressure/memory", "pressure"),
        ("/proc/sys/kernel/random/boot_id", "boot-id"),
        ("/proc/uptime", "uptime"),
        ("/proc/sysvipc/shm", "sysvipc-shm"),
        ("/sys/kernel/debug/dma_buf/bufinfo", "dma-buf-debug"),
    ] {
        save(from, dest.join(name), &mut errors)?;
    }
    let mut processes = output(dest.join("processes.tsv"))?;
    writeln!(processes,"pid\tstart_ticks\tname\tuid\tVmRSS\tRssAnon\tRssFile\tRssShmem\tVmSwap\tPss\tPss_Anon\tPss_File\tPss_Shmem\tSwapPss\tcgroup")?;
    let mut fds = output(dest.join("shared-fds.tsv"))?;
    writeln!(
        fds,
        "pid\tstart_ticks\tfd\tkind\tdevice\tinode\tlogical_bytes\tallocated_bytes"
    )?;
    let mut drm = output(dest.join("drm-fdinfo.txt"))?;
    let mut maps = output(dest.join("shared-mappings.txt"))?;
    let mut groups = BTreeSet::new();
    groups.insert(PathBuf::from("/sys/fs/cgroup"));
    let mut fd_budget = 100_000usize;
    let mut entries: Vec<_> = fs::read_dir("/proc")?
        .filter_map(Result::ok)
        .filter(|e| e.file_name().to_string_lossy().parse::<u32>().is_ok())
        .collect();
    entries.sort_by_key(|e| e.file_name());
    for entry in entries.iter().take(16384) {
        let p = entry.path();
        let pid = entry.file_name();
        let pid = pid.to_string_lossy();
        let Ok(stat) = read(p.join("stat"), 8192) else {
            continue;
        };
        let Some(generation) = start(&stat) else {
            continue;
        };
        let Ok(status) = read(p.join("status"), 65536) else {
            continue;
        };
        let cg = read(p.join("cgroup"), 65536).unwrap_or_default();
        for line in cg.lines() {
            if let Some(g) = cgroup_path(line) {
                groups.insert(g);
            }
        }
        let roll = match read(p.join("smaps_rollup"), 65536) {
            Ok(s) => s,
            Err(e) => {
                writeln!(errors, "pid {pid} smaps_rollup: {e}")?;
                String::new()
            }
        };
        if read(p.join("stat"), 8192)
            .ok()
            .and_then(|s| start(&s).map(str::to_owned))
            .as_deref()
            != Some(generation)
        {
            writeln!(errors, "pid {pid}: vanished/replaced during rollup")?;
            continue;
        }
        write!(processes, "{pid}\t{generation}")?;
        for key in [
            "Name", "Uid", "VmRSS", "RssAnon", "RssFile", "RssShmem", "VmSwap",
        ] {
            write!(processes, "\t{}", clean(value(&status, key)))?;
        }
        for key in ["Pss", "Pss_Anon", "Pss_File", "Pss_Shmem", "SwapPss"] {
            write!(processes, "\t{}", clean(value(&roll, key)))?;
        }
        writeln!(processes, "\t{}", clean(&cg))?;
        let mut graphics = false;
        match fs::read_dir(p.join("fdinfo")) {
            Ok(list) => {
                for (index, fd) in list.filter_map(Result::ok).enumerate() {
                    if index == 8192 {
                        writeln!(errors, "pid {pid}: fd limit reached")?;
                        break;
                    }
                    if fd_budget == 0 {
                        writeln!(errors, "global fd budget exhausted")?;
                        break;
                    }
                    fd_budget -= 1;
                    let number = fd.file_name();
                    let number = number.to_string_lossy();
                    let info = match read(fd.path(), 65536) {
                        Ok(s) => s,
                        Err(e) => {
                            writeln!(errors, "pid {pid} fd {number}: {e}")?;
                            continue;
                        }
                    };
                    let link = p.join("fd").join(number.as_ref());
                    let target = fs::read_link(&link).unwrap_or_default();
                    let target = target.to_string_lossy();
                    let kind = if info.contains("drm-driver:") {
                        graphics = true;
                        "drm"
                    } else if target.contains("memfd:") {
                        "memfd"
                    } else if target.starts_with("/dev/shm/") {
                        "dev-shm"
                    } else if target.contains("dmabuf") {
                        graphics = true;
                        "dma-buf"
                    } else {
                        continue;
                    };
                    if let Ok(m) = fs::metadata(&link) {
                        writeln!(
                            fds,
                            "{pid}\t{generation}\t{number}\t{kind}\t{}\t{}\t{}\t{}",
                            m.dev(),
                            m.ino(),
                            m.len(),
                            m.blocks().saturating_mul(512)
                        )?;
                    }
                    writeln!(
                        drm,
                        "pid={pid} start={generation} fd={number} kind={kind}\n{info}"
                    )?;
                }
            }
            Err(e) => writeln!(errors, "pid {pid} fdinfo: {e}")?,
        }
        let name = value(&status, "Name");
        if graphics
            || [
                "plasma-login-wa",
                "plasma-login-gr",
                "kwin_wayland",
                "fnrdp-host",
                "pipewire",
                "plasmashell",
            ]
            .contains(&name)
        {
            match read(p.join("smaps"), CAP) {
                Ok(s) => {
                    let mut selected = false;
                    for l in s.lines() {
                        let fields: Vec<_> = l.split_whitespace().collect();
                        if fields.first().is_some_and(|f| f.contains('-'))
                            && fields.get(1).is_some_and(|f| f.len() == 4)
                        {
                            selected = fields[1].ends_with('s')
                                || l.contains("memfd:")
                                || l.contains("/dev/dri/")
                                || l.contains("/dev/shm/");
                            if selected {
                                writeln!(maps,"pid={pid} start={generation} mapping={} {} offset={} dev={} inode={}",fields[0],fields[1],fields.get(2).unwrap_or(&"?"),fields.get(3).unwrap_or(&"?"),fields.get(4).unwrap_or(&"?"))?;
                            }
                        } else if selected {
                            writeln!(maps, "{l}")?;
                        }
                    }
                }
                Err(e) => writeln!(errors, "pid {pid} smaps: {e}")?,
            }
        }
        if read(p.join("stat"), 8192)
            .ok()
            .and_then(|s| start(&s).map(str::to_owned))
            .as_deref()
            != Some(generation)
        {
            writeln!(
                errors,
                "pid {pid}: changed/lost during fd/maps collection; discard those rows"
            )?;
        }
    }
    if entries.len() > 16384 {
        writeln!(errors, "process limit reached")?;
    }
    // Include empty surviving cgroups as well as current process memberships.
    let mut pending = vec![PathBuf::from("/sys/fs/cgroup")];
    let mut traversed = 0;
    while let Some(g) = pending.pop() {
        traversed += 1;
        if traversed > 4096 {
            writeln!(errors, "cgroup traversal limit")?;
            break;
        }
        groups.insert(g.clone());
        if let Ok(list) = fs::read_dir(g) {
            for e in list.filter_map(Result::ok) {
                if e.file_type().is_ok_and(|t| t.is_dir()) {
                    pending.push(e.path());
                }
            }
        }
    }
    let mut cgroups = output(dest.join("cgroups.txt"))?;
    for g in groups {
        writeln!(cgroups, "GROUP {}", g.display())?;
        for key in [
            "memory.current",
            "memory.peak",
            "memory.swap.current",
            "memory.stat",
            "memory.events",
            "memory.events.local",
            "memory.pressure",
        ] {
            match read(g.join(key), 65536) {
                Ok(s) => writeln!(cgroups, "{key}\n{s}")?,
                Err(e) => writeln!(errors, "{}: {e}", g.join(key).display())?,
            }
        }
    }
    for base in ["/sys/class/drm", "/sys/kernel/dmabuf/buffers"] {
        let mut report = output(dest.join(if base.contains("dmabuf") {
            "dma-buf-sysfs.txt"
        } else {
            "drm-sysfs.txt"
        }))?;
        match fs::read_dir(base) {
            Ok(list) => {
                for (index, e) in list.filter_map(Result::ok).enumerate() {
                    if index == 4096 {
                        writeln!(errors, "{base}: entry limit reached")?;
                        break;
                    }
                    for key in if base.contains("dmabuf") {
                        &["size", "exporter_name"][..]
                    } else {
                        &[
                            "device/vendor",
                            "device/device",
                            "device/mem_info_vram_used",
                            "device/mem_info_gtt_used",
                        ][..]
                    } {
                        if let Ok(s) = read(e.path().join(key), 65536) {
                            writeln!(
                                report,
                                "{}/{key}: {}",
                                e.file_name().to_string_lossy(),
                                s.trim()
                            )?;
                        }
                    }
                }
            }
            Err(e) => writeln!(errors, "{base}: {e}")?,
        }
    }
    for index in 0..8 {
        let p = format!("/sys/kernel/debug/dri/{index}/i915_gem_objects");
        if Path::new(&p).exists() {
            save(p, dest.join(format!("i915-{index}-objects")), &mut errors)?;
        }
    }
    Ok(())
}
fn main() -> io::Result<()> {
    let args: Vec<_> = env::args_os().collect();
    if args.len() != 2 && args.len() != 4 {
        eprintln!("Usage: memory-snapshot NEW_PRIVATE_DIRECTORY [INTERVAL_SECONDS COUNT]\nRead-only accounting; run as root for cross-UID GPU/PSS visibility. No automatic uploads.");
        std::process::exit(2);
    }
    let interval = if args.len() == 4 {
        args[2]
            .to_str()
            .and_then(|s| s.parse::<u64>().ok())
            .filter(|n| (5..=3600).contains(n))
            .ok_or_else(|| io::Error::other("interval 5..3600 required"))?
    } else {
        5
    };
    let count = if args.len() == 4 {
        args[3]
            .to_str()
            .and_then(|s| s.parse::<u32>().ok())
            .filter(|n| (1..=2880).contains(n))
            .ok_or_else(|| io::Error::other("count 1..2880 required"))?
    } else {
        1
    };
    let out = PathBuf::from(&args[1]);
    dir(&out)?;
    for n in 0..count {
        let epoch = SystemTime::now()
            .duration_since(UNIX_EPOCH)
            .map_err(io::Error::other)?
            .as_secs();
        sample(&out.join(format!("{n:04}-{epoch}")))?;
        println!("sample {n} complete");
        if n + 1 < count {
            thread::sleep(Duration::from_secs(interval));
        }
    }
    Ok(())
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn process_generation_with_spaces_and_parentheses() {
        let s = "42 (name ) space) S 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 987 20";
        assert_eq!(start(s), Some("987"));
        assert_eq!(start("broken"), None);
    }
    #[test]
    fn exact_metric_names() {
        assert_eq!(
            value("SwapPss: 3 kB\nPss_Shmem: 7 kB\nPss: 9 kB", "Pss"),
            "9 kB"
        );
        assert_eq!(value("Rss: 0 kB", "Pss"), "unavailable");
    }
    #[test]
    fn no_cgroup_parent_escape() {
        assert!(cgroup_path("0::/../../etc").is_none());
        assert!(cgroup_path("0:://etc").is_none());
        assert_eq!(
            cgroup_path("0::/user.slice/a"),
            Some(PathBuf::from("/sys/fs/cgroup/user.slice/a"))
        );
    }
}
