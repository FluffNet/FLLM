#!/usr/bin/env python3
# Modified by FluffNet LLC, 2026-10-27 through 2026-10-29; see MODIFICATIONS.txt in the FLLM source root.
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
expected = {}
for alias, catalog in aliases.items():
    expected[alias] = {}
    for domain, key in keys.items():
        with (stage / 'usr/share/locale' / catalog / 'LC_MESSAGES' / (domain + '.mo')).open('rb') as source:
            expected[alias][domain] = gettext.GNUTranslations(source).gettext(key)
with tempfile.TemporaryDirectory(prefix='fllm-runtime-translations-') as directory:
    request = Path(directory) / 'request.json'
    request.write_text(json.dumps({alias: keys for alias in aliases}, ensure_ascii=False))
    env = dict(os.environ, XDG_DATA_DIRS=str(stage / 'usr/share') + ':/usr/share', LANGUAGE='en', LANG='en_US.UTF-8', LC_ALL='en_US.UTF-8')
    output = subprocess.check_output([str(executable), str(request), str(stage / "usr/share/locale")], env=env, text=True)
    actual = json.loads(output)
failures = [f'{alias}/{domain}: expected {text!r}, got {actual.get(alias, {}).get(domain)!r}'
            for alias, domains in expected.items() for domain, text in domains.items()
            if actual.get(alias, {}).get(domain) != text]
if failures:
    raise SystemExit('\n'.join(failures))
print(f'PASS: KDE loaded {len(aliases)} language, regional and script choices across {len(keys)} domains.')
