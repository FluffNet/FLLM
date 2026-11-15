// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
#![no_std]

// Qt modifier bits are converted to these stable flags by the event bridge.
// Shift preserves uppercase choices. Control/Meta/AltGr and unknown modifiers
// must keep their normal meaning, including ordinary keyboard shortcuts.
#[no_mangle]
pub extern "C" fn fllm_accent_hold_allowed(alt: bool, other_modifiers: bool, repeat: bool) -> bool {
    alt && !other_modifiers && !repeat
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn ordinary_holds_and_repeats_pass_through() {
        assert!(!fllm_accent_hold_allowed(false, false, false));
        assert!(!fllm_accent_hold_allowed(false, false, true));
    }
    #[test]
    fn alt_arms_once() {
        assert!(fllm_accent_hold_allowed(true, false, false));
        assert!(!fllm_accent_hold_allowed(true, false, true));
    }
    #[test]
    fn other_modifiers_pass_through() {
        assert!(!fllm_accent_hold_allowed(true, true, false));
        assert!(!fllm_accent_hold_allowed(false, true, false));
    }
}
