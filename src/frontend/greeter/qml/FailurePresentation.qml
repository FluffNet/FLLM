// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick

QtObject {
    required property string rawDetails

    // Presentation only. The original report remains the acknowledgement key;
    // neither translations nor diagnostic text participate in authentication.
    // Interpret only FLLM's named code namespaces, never arbitrary exit numbers.
    readonly property string summary: {
        // Explicit dependency also refreshes this computed explanation while open.
        const language = Qt.uiLanguage;
        if (/^Desktop process exit code: -1$/m.test(rawDetails))
            return i18nd("plasma_login", "The desktop session could not start or ended unexpectedly.");
        if (/^Desktop process exit code: -?\d+$/m.test(rawDetails))
            return i18nd("plasma_login", "The desktop startup program reported an error.");
        const helper = /^FLLM helper exit code: (-?\d+)$/m.exec(rawDetails);
        if (helper) {
            switch (Number(helper[1])) {
            case 1: return i18nd("plasma_login", "Authentication or account validation failed.");
            case 2: return i18nd("plasma_login", "The desktop session could not start or ended unexpectedly.");
            case 3: return i18nd("plasma_login", "The login helper encountered an internal or system error.");
            case 4: return i18nd("plasma_login", "The login helper could not take control of the virtual terminal.");
            default: return i18nd("plasma_login", "The login helper returned an unknown exit code.");
            }
        }
        return i18nd("plasma_login", "The login manager reported an error.");
    }

    // Plain text, with a separate first-strong isolate per diagnostic paragraph.
    // Untrusted formatting controls cannot reverse codes or escape an isolate.
    // Hebrew and Latin text within each paragraph still use Unicode bidi rules.
    readonly property string displayDetails: rawDetails.length === 0
        ? i18nd("plasma_login", "No additional error details are available.")
        : rawDetails.replace(/[\u061c\u200e\u200f\u202a-\u202e\u2066-\u2069]/g, "")
            // Isolate ASCII diagnostic runs as well: a path such as /dev/tty8
            // must retain its leading slash inside a Hebrew paragraph.
            .replace(/[\x21-\x7e][\x20-\x7e]*/g, run => /[A-Za-z0-9]/.test(run)
                ? "\u2066" + run.replace(/ +$/, "") + "\u2069" + run.slice(run.replace(/ +$/, "").length) : run)
            .split("\n").map(line => line.length ? "\u2068" + line + "\u2069" : "").join("\n")
}
