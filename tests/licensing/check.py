#!/usr/bin/env python3
# Modified by FluffNet LLC, 2026-10-27 through 2026-10-29; see MODIFICATIONS.txt in the FLLM source root.
# SPDX-FileCopyrightText: 2026 FluffNet LLC
# SPDX-License-Identifier: GPL-2.0-or-later
# Modified by FluffNet LLC, 2026-10-29; see MODIFICATIONS.txt.
"""Check source completeness, license payload and stale-source rejection."""
import hashlib
from pathlib import Path
import subprocess
import sys
import tarfile
import tempfile

root = Path(__file__).resolve().parents[2]
version = next(line.split(' = ', 1)[1] for line in (root / '.PKGINFO').read_text().splitlines() if line.startswith('pkgver = '))
archive = root / 'release-sources' / f'fllm-{version}-source.tar.gz'
with tempfile.TemporaryDirectory(prefix='fllm-legal-') as temp:
    with tarfile.open(archive) as bundle:
        prefix = f'fllm-{version}-source/'
        manifest = bundle.extractfile(prefix + 'SOURCE-MANIFEST.sha256').read().decode()
        for line in manifest.splitlines():
            digest, name = line.split('  ', 1)
            assert hashlib.sha256(bundle.extractfile(prefix + name).read()).hexdigest() == digest, name
        for name in ['.PKGINFO', '.INSTALL', 'Makefile', 'LEGAL-NOTICES.txt', 'MODIFICATIONS.txt',
                     'LICENSE', 'LICENSE.CC-BY-3.0', 'vendor/flufflinux-plasma-keyboard/LICENSES/GPL-3.0-only.txt']:
            assert prefix + name in bundle.getnames(), name
        bundle.extractall(temp, filter='data')
    source = Path(temp) / prefix
    build = Path(temp) / 'build'
    command = ['cmake', f'-DFLLM_SOURCE_DIR={source}', f'-DFLLM_BUILD_DIR={build}']
    subprocess.run(command + ['-DFLLM_PREPARE_SOURCE=ON', '-P', str(source / 'cmake/SourcePackage.cmake')], check=True)
    with (source / 'README.md').open('a') as f:
        f.write('\nTest source change after compilation.\n')
    result = subprocess.run(command + [f'-DFLLM_STAGING_DIR={temp}/stage', '-P', str(source / 'cmake/SourcePackage.cmake')], capture_output=True, text=True)
    assert result.returncode and 'Sources changed during the build' in result.stderr, result.stderr
if len(sys.argv) > 1:
    stage = Path(sys.argv[1])
    licenses = stage / 'usr/share/licenses/flufflinux-login-manager'
    for name in ['LEGAL-NOTICES.txt', 'MODIFICATIONS.txt', 'LICENSE', 'LICENSE.CC-BY-3.0',
                 'fllm/LGPL-2.0-or-later.txt', 'fllm/LGPL-2.1-or-later.txt', 'plasma-keyboard/GPL-3.0-only.txt']:
        assert (licenses / name).is_file(), name
    packaged = stage / 'usr/share/doc/flufflinux-login-manager/source' / archive.name
    assert packaged.read_bytes() == archive.read_bytes(), 'Source archive differs from package copy'
    metadata = (stage / '.PKGINFO').read_text()
    assert f'pkgver = {version}' in metadata
    assert 'license = GPL-3.0-only\n' in metadata
    assert 'license = GPL-3.0-or-later\n' not in metadata
print(f'PASS: {version} corresponding source, licenses, checksums and stale-source rejection')
