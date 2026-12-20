"""Test npm's registry script policy with a loopback-only registry and harmless fixtures."""
import base64
import hashlib
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import io
import json
from pathlib import Path
import os
import sys
import subprocess
import tarfile
import tempfile
import threading


VERSION = '3.99.0'  # Deliberately different from the version originally reviewed.


def fixture(name, phase):
    package = {'name': name, 'version': VERSION}
    files = {}
    if phase == 'transitive':
        package['dependencies'] = {'unapproved-fixture': VERSION}
    elif phase == 'implicit':
        package['gypfile'] = True
        files['binding.gyp'] = '{"targets":[]}'
    else:
        package['scripts'] = {phase: 'node mark.js'}
        files['mark.js'] = "require('node:fs').writeFileSync(process.env.POLICY_MARKER, 'yes')"
    files['package.json'] = json.dumps(package)
    buf = io.BytesIO()
    with tarfile.open(fileobj=buf, mode='w:gz') as archive:
        for path, text in files.items():
            item = tarfile.TarInfo('package/' + path)
            data = text.encode()
            item.size = len(data)
            archive.addfile(item, io.BytesIO(data))
    return package, buf.getvalue()


class Registry(BaseHTTPRequestHandler):
    def do_GET(self):
        asset = self.server.assets.get(self.path)
        if not asset:
            self.send_error(404)
            return
        self.send_response(200)
        self.send_header('Content-Type', 'application/octet-stream' if self.path.endswith('.tgz') else 'application/json')
        self.send_header('Content-Length', str(len(asset)))
        self.end_headers()
        self.wfile.write(asset)


def register(server, registry, name, phase):
    package, data = fixture(name, phase)
    digest = base64.b64encode(hashlib.sha512(data).digest()).decode()
    package['dist'] = {'tarball': registry + name + '.tgz', 'integrity': 'sha512-' + digest}
    server.assets['/' + name + '.tgz'] = data
    server.assets['/' + name] = json.dumps({
        'name': name, 'dist-tags': {'latest': VERSION}, 'versions': {VERSION: package},
    }).encode()


def check_install_script_policy(server, policy, case):
    registry = f'http://127.0.0.1:{server.server_port}/'
    server.assets = {}
    register(server, registry, 'koffi', 'install')
    dependencies = {'koffi': VERSION}
    if case != 'approved':
        if case == 'transitive':
            register(server, registry, 'parent-fixture', 'transitive')
            dependencies['parent-fixture'] = VERSION
        else:
            dependencies['unapproved-fixture'] = VERSION
        register(server, registry, 'unapproved-fixture', 'install' if case == 'transitive' else case)
    root = Path(tempfile.mkdtemp(prefix='npm-policy-'))
    marker = root / 'ran'
    (root / 'package.json').write_text(json.dumps({
        'private': True, 'allowScripts': policy, 'dependencies': dependencies,
    }), encoding='utf-8')
    env = dict(os.environ, POLICY_MARKER=str(marker), npm_config_registry=registry,
               npm_config_cache=str(root / 'cache'), npm_config_update_notifier='false', npm_config_fetch_retries='0')
    result = subprocess.run([sys.executable, '-BI', str(INSTALLER)], cwd=root, env=env,
                            capture_output=True, text=True, timeout=45)
    if case == 'implicit' and ('node-gyp rebuild' in result.stderr or (root / 'node_modules/unapproved-fixture/build').exists()):
        raise RuntimeError('Unapproved node-gyp build started')
    allowed = case == 'approved'
    if (result.returncode == 0) != allowed or marker.exists() != allowed or (
            not allowed and ('Unapproved install script:' not in result.stderr or 'unapproved-fixture' not in result.stderr)):
        raise RuntimeError(f'{case}: exit={result.returncode}, ran={marker.exists()}\n{result.stderr}')
    print(f'{case}: exit={result.returncode}, ran={marker.exists()}')


if __name__ == '__main__':
    repo = Path(__file__).resolve().parents[1]
    INSTALLER = repo / 'scripts/install-node-deps.py'
    workflow = (repo / '.github/workflows/build.yml').read_text(encoding='utf-8')
    if 'python -BI ../../scripts/install-node-deps.py' not in workflow.split('Push-Location bindings/nodejs', 1)[-1].split('Pop-Location', 1)[0]:
        raise RuntimeError('CI must use the tested dependency installer')
    policy = json.loads((repo / 'bindings/nodejs/package.json').read_text(encoding='utf-8'))['allowScripts']
    with ThreadingHTTPServer(('127.0.0.1', 0), Registry) as server:
        threading.Thread(target=server.serve_forever, daemon=True).start()
        try:
            for case in ('approved', 'preinstall', 'install', 'postinstall', 'transitive', 'implicit'):
                check_install_script_policy(server, policy, case)
        finally:
            server.shutdown()
