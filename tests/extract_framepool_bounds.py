from pathlib import Path
import sys


framepool, base, output = map(Path, sys.argv[1:])
framepool = framepool.read_text(encoding='utf-8')
base = base.read_text(encoding='utf-8')


def between(source, first, following):
    start = source.index(first)
    return source[start:source.index(following, start)]


# Extract the real crop and both publication checks. The harness supplies the
# mapped image and native API substitutes, not a second implementation of the crop.
evidence = between(framepool, 'namespace detail {\nstruct FramePoolImageEvidence', '\nnamespace {')
helpers = between(framepool, 'MaaWSError framepool_error(', '\nvoid pump_framepool_messages() {')
report = between(framepool, 'struct ForegroundReport {', '\nstruct IdleRefreshScope {')
validation_helper = between(framepool, 'bool validate_crop_evidence(', '\n}') + '\n}'
crop = between(framepool, '    RECT client_rect {};', '\nbool FramePoolScreencap::init()')
closed = between(framepool, 'bool FramePoolScreencap::report_closed_item()', '\nstd::optional<Image> FramePoolScreencap::capture_on_worker(')
validate = between(framepool, 'bool FramePoolScreencap::validate_pending_frame(', '\nvoid FramePoolScreencap::inactive()')
base_validate = between(base, 'bool TargetScreencapBase::validate_pending_frame(', '\nbool TargetScreencapBase::validate_source()')
transaction = between(framepool, 'std::optional<CaptureFrame> FramePoolScreencap::screencap()', '\nbool FramePoolScreencap::validate_source()')
sample = base[base.index('std::optional<CaptureFrame> TargetScreencapBase::sample_frame('):base.rindex('\n}')]
output.write_text('\n'.join(('} // namespace\nnamespace mws {\n' + evidence + '\n}\nnamespace {',
    'using mws::detail::FramePoolImageEvidence;', helpers, report, validation_helper, closed, validate, base_validate, transaction, sample,
    'std::optional<Image> FramePoolScreencap::crop(const Image& raw, int64_t native_time, uint64_t native_ns) {', crop)),
    encoding='utf-8', newline='\n')
