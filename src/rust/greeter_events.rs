// SPDX-FileCopyrightText: 2026 Oliver Beard <olib141@outlook.com>
// SPDX-FileCopyrightText: David Edmundson
// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: LGPL-2.0-or-later
//! Original UI input routing and explicit mock login. Neither function grants
//! production authentication. Qt performs the native event and signal effects.
use crate::Text;
#[no_mangle]
pub extern "C" fn fllm_greeter_event(event: i32, key: i32) -> u32 {
    match event {
        2 | 3 | 5 | 31 | 194 | 196 => 1, // interaction
        6 if key == 0x01000000 => 4 | 8, // escape and consume
        6 => 2,                          // other key wakes controls
        _ => 0,
    }
}
#[no_mangle]
pub unsafe extern "C" fn fllm_mock_login(user_length: usize, password: Text) -> bool {
    const EXPECTED: [u16; 10] = [109, 121, 112, 97, 115, 115, 119, 111, 114, 100];
    user_length != 0
        && password.len == EXPECTED.len()
        && !password.data.is_null()
        && std::slice::from_raw_parts(password.data, password.len) == EXPECTED
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn original_interaction_keys_and_escape_are_distinct() {
        for kind in [2, 3, 5, 31, 194, 196] {
            assert_eq!(fllm_greeter_event(kind, 0), 1);
        }
        assert_eq!(fllm_greeter_event(6, 0x01000000), 12);
        for key in [65, 0x01000004, 0x01000003] {
            assert_eq!(fllm_greeter_event(6, key), 2);
        }
        for kind in [0, 7, 10, 195, -1] {
            assert_eq!(fllm_greeter_event(kind, 0), 0);
        }
    }
    #[test]
    fn test_mode_retains_only_original_literal_rule() {
        unsafe {
            let literal: Vec<_> = "mypassword".encode_utf16().collect();
            assert!(fllm_mock_login(1, Text::view(&literal)));
            assert!(!fllm_mock_login(0, Text::view(&literal)));
            for value in ["", "MYPASSWORD", "mypassword ", "not-the-literal"] {
                assert!(!fllm_mock_login(
                    1,
                    Text::view(&value.encode_utf16().collect::<Vec<_>>())
                ));
            }
        }
    }
}
