# Session inventory race regression

This fixture links the daemon's actual Qt D-Bus transport and Rust retry policy.
Its child owns a private bus service; it never authenticates, activates, unlocks,
or creates a desktop. Run on Linux with Qt 6, rustc and dbus-run-session:

```sh
cmake -S tests/reuse-inventory -B build-reuse-tests
cmake --build build-reuse-tests
QT_FORCE_STDERR_LOGGING=1 dbus-run-session -- build-reuse-tests/reuse-inventory
```

A baseline desktop is pinned before testing a disappearing unrelated session,
original desktop removal, changed leader, persistent inventory churn, denied
properties, malformed properties, ambiguous desktops and service-owner loss.
Only the disappearing unrelated session is accepted, with the identical pin.
The Rust tests additionally cover disappearance before the candidate is read,
initial empty inventories, and refusal to turn an observed desktop into a fresh
login after it disappears.

Optional read-only real logind check (no activation or authentication):

```sh
QT_FORCE_STDERR_LOGGING=1 build-reuse-tests/reuse-inventory --live ACCOUNT UID
```

On dev-vm on 2026-11-19, the baseline and all eight private-bus cases passed.
The live read found the existing desktop without error. The 22 Rust login,
reuse and greeter-lifecycle tests passed in debug and optimized builds; the
release daemon compiled. These are isolated race and real read-only transport
checks, not a new physical-login or RDP acceptance trial.
