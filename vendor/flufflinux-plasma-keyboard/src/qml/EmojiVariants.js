// Modified by FluffNet LLC, 2026-10-27 through 2026-10-29; see MODIFICATIONS.txt in the FLLM source root.
// SPDX-License-Identifier: GPL-2.0-or-later
.pragma library

// Match existing catalog sequences, including ZWJ professions and multi-person
// variants. Never manufacture modifier sequences for unsupported emoji.
function baseKey(emoji) {
    // U+1F3FB..U+1F3FF as UTF-16 pairs, plus optional emoji presentation.
    // Avoid Array.from(string): Qt's JS engine can iterate surrogate halves.
    return emoji.replace(/\uD83C[\uDFFB-\uDFFF]|\uFE0F/g, "");
}

function hasTone(emoji) {
    return /\uD83C[\uDFFB-\uDFFF]/.test(emoji);
}

function buildIndex(sections) {
    let index = {};
    sections.forEach(section => section.split(" ").filter(Boolean).forEach(emoji => {
        const key = baseKey(emoji);
        if (!index[key]) index[key] = [];
        if (!index[key].includes(emoji)) index[key].push(emoji);
    }));
    Object.keys(index).forEach(key => {
        index[key].sort((a, b) => {
            const left = (a.match(/\uD83C[\uDFFB-\uDFFF]/g) || []).join("");
            const right = (b.match(/\uD83C[\uDFFB-\uDFFF]/g) || []).join("");
            return left < right ? -1 : left > right ? 1 : 0;
        });
    });
    return index;
}

function variants(index, emoji) {
    const entries = index[baseKey(emoji)] || [];
    return entries.some(hasTone) && entries.length > 1 ? entries : [];
}

function compactSections(sections, index) {
    return sections.map(section => {
        let seen = {};
        return section.split(" ").filter(Boolean).filter(emoji => {
            const key = baseKey(emoji);
            if (seen[key]) return false;
            seen[key] = true;
            return true;
        }).map(emoji => index[baseKey(emoji)][0]).join(" ");
    });
}
