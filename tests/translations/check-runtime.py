#!/usr/bin/env python3
# Modified by FluffNet LLC, 2026-10-29.
"""Check staged catalogs through KDE's runtime loader.
Usage: check-runtime.py FAKEROOT TRANSLATION_RUNTIME_EXECUTABLE
"""
import gettext
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[2]
stage = Path(sys.argv[1]).resolve()
executable = Path(sys.argv[2]).resolve()
keys = {
    'plasma_login': 'Show On-Screen Keyboard',
    'kcm_plasmalogin': "Follow user's time locale",
    'plasma-keyboard': 'Hide Keyboard',
    'kcm_plasmakeyboard': 'Show popup when holding a key',
}
aliases = {'zh_HK': 'zh_TW', 'zh_MO': 'zh_TW', 'zh_SG': 'zh_CN',
           'zh_Hant_HK': 'zh_TW', 'zh_Hans_SG': 'zh_CN',
           'sr_Latn_ME': 'sr@latin', 'sr_ME@latin': 'sr@latin', 'pa_Arab_PK': 'pa_PK'}
for line in (root / 'translations/languages.tsv').read_text().splitlines():
    if not line or line.startswith('#'):
        continue
    code, catalog, locale, direction = line.split('\t')
    for name in (code, catalog, locale.replace('.UTF-8', '')):
        aliases[name] = catalog
for line in (root / 'translations/regions.tsv').read_text().splitlines():
    if line and not line.startswith('#'):
        alias, catalog = line.split('\t')
        aliases[alias] = catalog
prompts = [
    "Password", "Unlock", "Incorrect password", "Authentication or account validation failed.",
    "Account locked. Try again in %1", "Account locked. Contact your administrator to unlock it.",
    "Signed in", "Connected remotely",
    "Place your finger on the fingerprint reader", "Fingerprint does not match",
    "Authentication method unavailable", "Switch User", "Slow Keys are enabled",
    "Caps Lock is on", "Keyboard layout", "Power options", "Show Password", "Hide Password",
]
failures = []
with tempfile.TemporaryDirectory(prefix='fllm-runtime-translations-') as directory:
    request = Path(directory) / 'request.json'
    env = dict(os.environ, XDG_DATA_DIRS=str(stage / 'usr/share') + ':/usr/share', LANGUAGE='en', LANG='en_US.UTF-8', LC_ALL='en_US.UTF-8')
    catalogs = {}
    for batch in [keys] + [{"plasma_login": prompt} for prompt in prompts]:
        request.write_text(json.dumps(dict.fromkeys(aliases, batch), ensure_ascii=False))
        output = subprocess.check_output([str(executable), str(request), str(stage / "usr/share/locale")], env=env, text=True)
        actual = json.loads(output)
        for alias, catalog in aliases.items():
            for domain, key in batch.items():
                if (catalog, domain) not in catalogs:
                    with (stage / 'usr/share/locale' / catalog / 'LC_MESSAGES' / (domain + '.mo')).open('rb') as source:
                        catalogs[catalog, domain] = gettext.GNUTranslations(source)
                expected = catalogs[catalog, domain].gettext(key)
                value = actual.get(alias, {}).get(domain)
                if value != expected:
                    failures.append(f'{alias}/{domain}/{key}: expected {expected!r}, got {value!r}')
if failures:
    raise SystemExit('\n'.join(failures))
print(f'PASS: KDE loaded {len(aliases)} language, regional and script choices across {len(keys)} domains '
      f'including {len(prompts)} login and lock prompts.')
