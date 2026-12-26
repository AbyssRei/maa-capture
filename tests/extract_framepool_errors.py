from pathlib import Path
import sys


# Exercise the helpers extracted from the working source.
source, base_source, output = map(Path, sys.argv[1:])
text = source.read_text(encoding='utf-8')
base = base_source.read_text(encoding='utf-8')
helpers = text[text.index('MaaWSError framepool_error('):text.index('\n}\n\nstruct FramePoolScreencap::Worker')]
evidence = text[text.index('namespace detail {\nstruct FramePoolImageEvidence'):text.index('\nnamespace {')]


def function(signature, source=text):
    start = source.index(signature)
    return source[start:source.index('\n}', start) + 2]


worker_start = text.index('struct FramePoolScreencap::Worker {')
worker = text[worker_start:text.index('\n};', worker_start) + 3]
destructor = next(line for line in text.splitlines() if line.startswith('FramePoolScreencap::~FramePoolScreencap()'))
methods = [worker, destructor] + [function(signature) for signature in (
    'void FramePoolScreencap::inactive()',
    'std::optional<CaptureFrame> FramePoolScreencap::screencap()',
    'bool FramePoolScreencap::validate_pending_frame(',
    'std::optional<Image> FramePoolScreencap::capture_image()',
    'std::optional<Image> FramePoolScreencap::capture_on_worker(',
    'std::optional<Image> FramePoolScreencap::read_frame_on_worker(',
    'bool FramePoolScreencap::validate_native_time(',
    'bool FramePoolScreencap::report_closed_item()',
    'bool FramePoolScreencap::init()',
    'void FramePoolScreencap::uninit()',
    'bool FramePoolScreencap::check_and_handle_size_changed()',
    'bool FramePoolScreencap::init_texture(',
)]
# Retain the production sampling, cache validation, replay, and publication logic.
methods += [function(signature, base) for signature in (
    'void TargetScreencapBase::invalidate_cache(',
    'bool TargetScreencapBase::validate_pending_frame(',
    'std::optional<CaptureFrame> TargetScreencapBase::screencap()',
    'std::optional<CaptureFrame> TargetScreencapBase::sample_frame(',
)]
output.write_text('namespace mws {\n' + evidence + '\n}\n'
    'namespace current_probe {\nusing mws::detail::FramePoolImageEvidence;\n'
    + helpers + '\n'.join(methods) + '\n}\n', encoding='utf-8', newline='\n')
