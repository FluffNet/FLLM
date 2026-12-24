#!/usr/bin/env python3
# Modified by FluffNet LLC, 2026-10-29.
"""Validate all supported catalogs against freshly extracted FLLM strings.
Requires Python's standard library and gettext (xgettext/msgfmt), no pip modules.
"""
import argparse
import ast
import collections
import configparser
import json
import gettext
from pathlib import Path
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
DOMAINS = {
    'plasma_login': ('po', ['src/frontend/greeter', 'src/frontend/lockscreen', 'src/frontend/settings']),
    'kcm_plasmalogin': ('po', ['src/frontend/kcm']),
    'plasma-keyboard': ('vendor/flufflinux-plasma-keyboard/po', ['vendor/flufflinux-plasma-keyboard/src']),
    'kcm_plasmakeyboard': ('vendor/flufflinux-plasma-keyboard/po', ['vendor/flufflinux-plasma-keyboard/kcm']),
}
KEYWORDS = ['kli18n:1', 'kli18nc:1c,2', 'i18n:1', 'i18nc:1c,2', 'i18np:1,2', 'i18ncp:1c,2,3', 'i18nd:2',
            'i18ndc:2c,3', 'i18ndp:2,3', 'xi18n:1', 'xi18nc:1c,2', 'xi18nd:2',
            'xi18ndc:2c,3', 'I18N_NOOP:1', 'I18N_NOOP2:1c,2']


def source_entries(path):
    entry, field = {}, None
    for line in path.read_text().splitlines() + ['']:
        if not line:
            if entry.get('msgid'):
                yield entry.get('msgctxt', ''), entry['msgid']
            entry, field = {}, None
        elif line.startswith(('msgctxt ', 'msgid ', 'msgstr ')):
            field, value = line.split(' ', 1)
            entry[field] = ast.literal_eval(value)
        elif line.startswith('"') and field:
            entry[field] += ast.literal_eval(line)


def placeholders(value):
    return collections.Counter(re.findall(r'%(?:L?\d+|n)', value))


def markup(value):
    return collections.Counter(re.findall(r'</?([A-Za-z][A-Za-z0-9]*)\b', value))


def check_inventory(path, languages, failures):
    # The shared inventory is maintained outside the repository.
    document = path.read_text().split("## Languages\n", 1)[1]
    rows, regional = document.split("## Regional choices\n", 1)
    reference = {}
    for line in rows.splitlines():
        if line.startswith("| `"):
            code, _, _, locale, direction = [x.strip(" `") for x in line.strip("|").split("|")]
            reference[code] = (locale, direction)
    choices = {code: (locale, direction) for code, _, locale, direction in languages
               if code not in ("de_CH", "pt_BR")}
    if not reference or reference != choices:
        failures.append(f"Language, default locale or direction mismatch: {set(reference.items()) ^ set(choices.items())}")

    locales = {locale for locale, _ in reference.values()}
    locales.update(re.findall(r"`(\w+_\w+\.UTF-8(?:@\w+)?)`", regional))
    expected = {name.replace(".UTF-8", "") for name in locales}
    regions = dict(line.split("\t") for line in (ROOT / "translations/regions.tsv").read_text().splitlines()
                   if line and not line.startswith("#"))
    if expected != set(regions):
        failures.append(f"Regional choices differ: {expected ^ set(regions)}")
    defaults = {locale.replace(".UTF-8", ""): catalog for _, catalog, locale, _ in languages}
    defaults.update(zh_HK="zh_TW", zh_SG="zh_CN")
    for name, catalog in regions.items():
        if catalog != defaults.get(name, name.split("_")[0]):
            failures.append(f"{name}: unexpected regional catalog {catalog}")
    if not failures:
        print(f"PASS: {len(reference)} language/script choices and {len(expected)} locales match {path.name}.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--inventory", type=Path, help="path to the shared languages.md")
    options = parser.parse_args()
    languages = [line.split('\t') for line in (ROOT / 'translations/languages.tsv').read_text().splitlines()
                 if line and not line.startswith('#')]
    failures, checked, messages = [], 0, 0
    if options.inventory:
        check_inventory(options.inventory, languages, failures)
    for path in ('src/frontend/kcm/kcm_plasmalogin.json',
                 'vendor/flufflinux-plasma-keyboard/kcm/kcm_plasmakeyboard.json'):
        metadata = json.loads((ROOT / path).read_text())['KPlugin']
        for code, catalog, _locale, _direction in languages:
            for field in ('Name', 'Description'):
                if not metadata.get(field + '[' + catalog + ']') and catalog != 'en':
                    failures.append(f'{path}: missing {catalog} {field}')
    actions = configparser.ConfigParser(interpolation=None)
    actions.optionxform = str
    actions.read(ROOT / 'src/frontend/kcm/auth/kcm_plasmalogin.actions')
    for section in actions.sections():
        if section == 'Domain':
            continue
        for code, catalog, _locale, _direction in languages:
            for field in ('Name', 'Description'):
                if not actions[section].get(field + '[' + catalog + ']') and catalog != 'en':
                    failures.append(f'{section}: missing {catalog} {field}')
    with tempfile.TemporaryDirectory(prefix='fllm-translations-') as directory:
        temporary = Path(directory)
        for domain, (catalog_dir, sources) in DOMAINS.items():
            template = temporary / (domain + '.pot')
            files = [p for source in sources for p in (ROOT / source).rglob('*')]
            for language, extensions in [('C++', ('.cpp', '.h')), ('JavaScript', ('.qml', '.js'))]:
                group = sorted(str(p.relative_to(ROOT)) for p in files if p.suffix in extensions)
                if not group:
                    continue
                command = ['xgettext', '--from-code=UTF-8', '--no-wrap', '--language=' + language,
                           '-o', str(template)] + ['--keyword=' + k for k in KEYWORDS]
                if template.exists():
                    command.append('--join-existing')
                subprocess.run(command + group, cwd=ROOT, check=True)
            entries = list(source_entries(template))
            for code, catalog, _locale, _direction in languages:
                source = ROOT / catalog_dir / catalog / (domain + '.po')
                if not source.exists():
                    failures.append(f'{code}/{domain}: missing catalog')
                    continue
                output = temporary / 'check.mo'
                result = subprocess.run(['msgfmt', '--check', '-o', str(output), str(source)],
                                        capture_output=True, text=True)
                if result.returncode:
                    failures.append(result.stderr.strip())
                    continue
                with output.open('rb') as stream:
                    compiled = gettext.GNUTranslations(stream)
                if domain == "plasma_login" and compiled.gettext("Username") == compiled.gettext("Password"):
                    failures.append(f"{code}: username and password prompts must differ")
                for context, original in entries:
                    key = context + '\x04' + original if context else original
                    translated = compiled._catalog.get(key)
                    if not translated:
                        failures.append(f'{code}/{domain}: missing or fuzzy {original!r}')
                    elif placeholders(original) != placeholders(translated):
                        failures.append(f'{code}/{domain}: placeholder mismatch in {original!r}')
                    elif markup(original) != markup(translated):
                        failures.append(f'{code}/{domain}: markup mismatch in {original!r}')
                    messages += 1
                checked += 1
    if failures:
        print('\n'.join(failures))
        raise SystemExit(f'FAIL: {len(failures)} translation problems')
    print(f'PASS: {len(languages)} language/region catalogs x {len(DOMAINS)} domains = {checked} catalogs; '
          f'{messages} current messages; contexts, placeholders and markup checked.')

if __name__ == '__main__':
    main()
