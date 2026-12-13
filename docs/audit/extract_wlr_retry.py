from pathlib import Path
import hashlib
import sys


def checked(path, expected):
    data = Path(path).read_bytes().replace(b'\r\n', b'\n')
    digest = hashlib.sha1(b'blob ' + str(len(data)).encode() + b'\0' + data).hexdigest()
    if digest != expected:
        raise SystemExit(f'Unexpected source blob for {path}: {digest}')
    return data.decode('utf-8')


manager_path, wlr_path, client_path, output = sys.argv[1:]
manager = checked(manager_path, '778ea5db1e858db6e0c81c60afb60a2a3300e4b5')
wlr = checked(wlr_path, '12be788298c3f384e0b1fd7c20339d0ca22609a9')
client = checked(client_path, 'cc40610d6769363854eba0e4a2733050171b3f9a')
signatures = ['connect()', 'connected() const', 'screencap(cv::Mat& image)',
              'create_screencap()', 'create_input()', 'create_wl_client()']
parts = []
for signature in signatures:
    begin = manager.index('bool LinuxControlUnitMgr::' + signature)
    end = manager.index('\n}', begin) + 2
    parts.append(manager[begin:end])
begin = wlr.index('bool WlrScreencap::screencap(')
end = wlr.index('    std::unique_ptr<zwlr_screencopy_frame_v1>', begin)
prefix = wlr[begin:end]
parts.append(prefix + '    return fake_connected_capture(image);\n}\n')
begin = client.index('bool WaylandClient::process_requests() const')
end = client.index('\nstd::shared_ptr<zwlr_screencopy_manager_v1>', begin)
parts.append(client[begin:end])
Path(output).write_text('\n\n'.join(parts) + '\n', encoding='utf-8', newline='\n')
