from pathlib import Path
import hashlib
import sys


def source_checked(path, expected):
    data = Path(path).read_bytes().replace(b'\r\n', b'\n')
    blob = hashlib.sha1(b'blob ' + str(len(data)).encode() + b'\0' + data).hexdigest()
    if blob != expected:
        raise SystemExit(f'Unexpected source blob for {path}: {blob}')
    return data.decode('utf-8')


def extract(path, expected, cls, namespace):
    source = source_checked(path, expected)
    methods = []
    signatures = [f'bool {cls}::connected() const', f'bool {cls}::screencap(cv::Mat& image)', f'bool {cls}::inactive()']
    if namespace == 'linux_probe':
        signatures.append(f'bool {cls}::connect()')
    for signature in signatures:
        begin = source.index(signature)
        end = source.index('\n}', begin) + 2
        methods.append(source[begin:end].replace(cls + '::', 'Manager::'))
    return f'namespace {namespace} {{\n' + '\n'.join(methods) + '\n}\n'


win, linux, mac, custom, controller, output = sys.argv[1:]
result = extract(win, '35383e4c3b6c0b82f717feb6c431cfbf8fcdedd7', 'Win32ControlUnitMgr', 'win_probe')
result += extract(linux, '778ea5db1e858db6e0c81c60afb60a2a3300e4b5', 'LinuxControlUnitMgr', 'linux_probe')
result += extract(mac, '1d30e69a7aa2e0fe57c4a235bd2aaf4e53446ded', 'MacOSControlUnitMgr', 'mac_probe')
for path, expected, signature, replacement, namespace in [
    (custom, 'ccd3adcc5819822058ded3ea60a405b25405790f', 'bool CustomControlUnitMgr::inactive()', 'Manager::', 'custom_probe'),
    (controller, 'f17428126f057b678a07a4a8c9dcdf41af683fee', 'bool ControllerAgent::handle_inactive()', 'Agent::', 'custom_probe'),
]:
    source = source_checked(path, expected)
    begin = source.index(signature)
    end = source.index('\n}', begin) + 2
    original_class = signature.split('::')[0].split()[-1] + '::'
    result += f'namespace {namespace} {{\n' + source[begin:end].replace(original_class, replacement) + '\n}\n'
Path(output).write_text(result, encoding='utf-8', newline='\n')
