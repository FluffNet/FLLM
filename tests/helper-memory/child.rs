// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
// Test-only process lifetime. No PAM, credentials, protocol or desktop code.
fn main() { std::thread::sleep(std::time::Duration::from_secs(60)); }
