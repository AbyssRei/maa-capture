"""CI only: inspect unpacked registry packages before running Koffi's build."""
import json
from pathlib import Path
import shutil
import subprocess


def installed_packages(modules):
    for entry in modules.iterdir():
        if entry.name.startswith('.'):
            continue
        packages = entry.iterdir() if entry.name.startswith('@') else [entry]
        for package in packages:
            yield package
            nested = package / 'node_modules'
            if nested.is_dir():
                yield from installed_packages(nested)


def install():
    npm = shutil.which('npm.cmd') or shutil.which('npm')
    if not npm:
        raise RuntimeError('npm is required')
    manifest = json.loads(Path('package.json').read_text(encoding='utf-8'))
    if manifest.get('allowScripts') != {'koffi': True}:
        raise RuntimeError('Expected only Koffi in the install-script policy')
    # npm's strict preflight can miss implicit node-gyp builds until extraction.
    subprocess.run([npm, 'install', '--ignore-scripts', '--no-package-lock', '--no-audit', '--no-fund'], check=True)
    modules = Path('node_modules')
    for path in installed_packages(modules):
        package = json.loads((path / 'package.json').read_text(encoding='utf-8'))
        if path == modules / 'koffi' and package['name'] == 'koffi':
            continue
        if package['name'] == 'koffi':
            raise RuntimeError(f'Unexpected additional Koffi package: {path}')
        scripts = package.get('scripts') or {}
        implicit = (path / 'binding.gyp').is_file() and package.get('gypfile') is not False
        if implicit or any(scripts.get(key) for key in ('preinstall', 'install', 'postinstall')):
            raise RuntimeError(f'Unapproved install script: {path}')
    subprocess.run([npm, 'rebuild', 'koffi', '--strict-allow-scripts', '--ignore-scripts=false'], check=True)


if __name__ == '__main__':
    install()
