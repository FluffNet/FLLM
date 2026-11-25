// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
// Test-only process lifetime. No PAM, credentials or desktop code.
use std::io::Write;
fn main() {
    let args:Vec<_>=std::env::args().collect();
    let value=|key:&str|args.iter().position(|s|s==key).and_then(|i|args.get(i+1));
    if value("--user").is_some_and(|s|s=="__fllm_output_flood__") {
        let chunk=[b'x';65536];
        for _ in 0..512 {
            std::io::stdout().write_all(&chunk).unwrap();
            std::io::stderr().write_all(&chunk).unwrap();
        }
        let marker=value("--start").expect("private test completion path");
        std::fs::OpenOptions::new().write(true).create_new(true).open(marker).unwrap().write_all(b"DONE").unwrap();
    }
    std::thread::sleep(std::time::Duration::from_secs(60));
}
