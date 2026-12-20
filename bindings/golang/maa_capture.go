//go:build windows && amd64

// Package maa_capture provides the ABI 4 Windows x64 binding.
package maa_capture

import (
	"errors"
	"fmt"
	"runtime"
	"strings"
	"sync"
	"syscall"
	"unicode/utf8"
	"unsafe"
)

var libraryPath = "maa-capture.dll"
var configMutex sync.RWMutex

func SetLibPath(path string) { configMutex.Lock(); libraryPath = path; configMutex.Unlock() }
func load() (map[string]*syscall.LazyProc, uint64, error) {
	configMutex.RLock()
	path := libraryPath
	configMutex.RUnlock()
	library := syscall.NewLazyDLL(path)
	procedures := map[string]*syscall.LazyProc{}
	abi := library.NewProc("MaaWSGetAbiVersion")
	if e := abi.Find(); e != nil {
		return nil, 0, fmt.Errorf("maa-capture binding native unknown: ABI query: %w", e)
	}
	value, _, _ := abi.Call()
	if value != 4 {
		return nil, 0, fmt.Errorf("expected ABI 4, got %d", value)
	}
	for _, name := range []string{"MaaWSManagerCreate", "MaaWSManagerDestroy", "MaaWSManagerConnect", "MaaWSManagerScreencap", "MaaWSManagerRegisterCustomUnit", "MaaWSManagerGetLastError", "MaaWSManagerInactive", "MaaWSFrameGetImage", "MaaWSFrameGetInfo", "MaaWSFrameDestroy"} {
		p := library.NewProc(name)
		if e := p.Find(); e != nil {
			return nil, 0, e
		}
		procedures[name] = p
	}
	featuresProc := library.NewProc("MaaWSGetApiFeatures")
	if e := featuresProc.Find(); e != nil {
		return nil, 0, e
	}
	features, _, _ := featuresProc.Call()
	for name, bit := range map[string]uintptr{"MaaWSFrameGetSampleInfo": 8, "MaaWSGetMethodBehavior": 64, "MaaWSManagerGetCancellationHandle": 128, "MaaWSCancelRequest": 128, "MaaWSCancelHandleDestroy": 128} {
		if features&bit != 0 {
			p := library.NewProc(name)
			if e := p.Find(); e != nil {
				return nil, 0, e
			}
			procedures[name] = p
		}
	}
	return procedures, uint64(features), nil
}

//go:uintptrescapes
func (m *Manager) call(name string, args ...uintptr) uintptr {
	r, _, _ := m.api[name].Call(args...)
	return r
}
func Text(out []byte, value string) error {
	if len(value) >= len(out) || strings.ContainsRune(value, 0) || !utf8.ValidString(value) {
		return errors.New("invalid UTF-8 key length or NUL")
	}
	clear(out)
	copy(out, value)
	return nil
}
func CustomTarget(key string, scope uint32) (MaaWSCaptureTarget, error) {
	t := MaaWSCaptureTarget{Struct_size: uint32(unsafe.Sizeof(MaaWSCaptureTarget{})), Type: 5, Scope: scope}
	e := Text(t.Source_key[:], key)
	return t, e
}
func MonitorTarget(key string) (MaaWSCaptureTarget, error) {
	t := MaaWSCaptureTarget{Struct_size: uint32(unsafe.Sizeof(MaaWSCaptureTarget{})), Type: 1}
	e := Text(t.Source_key[:], key)
	return t, e
}
func WindowTarget(id uint64) (MaaWSCaptureTarget, error) {
	t := MaaWSCaptureTarget{Struct_size: uint32(unsafe.Sizeof(MaaWSCaptureTarget{})), Type: 2, Platform: 1, Window_id: id}
	if id == 0 {
		return t, errors.New("window ID is required")
	}
	return t, nil
}

type CaptureFrame struct {
	Data                    []byte
	Width, Height, Channels uint32
	Step                    uint64
	Source                  MaaWSFrameInfo
	Sample                  FrameSampleInfo
}

func ProviderFrame(key string, data []byte, width, height, channels uint32, step uint64, scope uint32) (CaptureFrame, error) {
	source := MaaWSFrameInfo{Struct_size: uint32(unsafe.Sizeof(MaaWSFrameInfo{})), Target_type: 5, Scope: scope}
	e := Text(source.Source_key[:], key)
	return CaptureFrame{Data: data, Width: width, Height: height, Channels: channels, Step: step, Source: source}, e
}

type Manager struct {
	api            map[string]*syscall.LazyProc
	features       uint64
	handle         uintptr
	scope          uint32
	release        []func()
	callbackMutex  sync.Mutex
	callbackErrors []CallbackFailure
}

// CallbackFailure describes a recovered provider callback panic.
type CallbackFailure struct {
	Phase string
	Value any
}

// CallbackErrors returns a snapshot without consuming the diagnostics.
func (m *Manager) CallbackErrors() []CallbackFailure {
	m.callbackMutex.Lock()
	defer m.callbackMutex.Unlock()
	return append([]CallbackFailure(nil), m.callbackErrors...)
}
func (m *Manager) resetCallbackErrors() {
	m.callbackMutex.Lock()
	m.callbackErrors = nil
	m.callbackMutex.Unlock()
}
func (m *Manager) recordCallbackError(phase string, value any) {
	m.callbackMutex.Lock()
	m.callbackErrors = append(m.callbackErrors, CallbackFailure{Phase: phase, Value: value})
	m.callbackMutex.Unlock()
}

// RegistrationError preserves the native provider registration diagnostic.
type RegistrationError struct{ Native MaaWSError }

func (e *RegistrationError) Error() string {
	return fmt.Sprintf("provider registration failed (code=%d stage=%d method=%d native=%d domain=%s): %s", e.Native.Code, e.Native.Stage, e.Native.Method, e.Native.Native_code, strings.TrimRight(string(e.Native.Native_domain[:]), "\x00"), strings.TrimRight(string(e.Native.Message[:]), "\x00"))
}

// CapturePolicy is embedded by value in ABI 4 options. Durations are nanoseconds; zero disables a limit.
type CapturePolicy struct {
	Flags, MaxSampleAgeNs, MaxNativeSampleAgeNs             uint64
	ConnectTimeoutNs, CaptureTimeoutNs, FirstFrameTimeoutNs uint64
}

type CaptureOptions struct {
	Target  MaaWSCaptureTarget
	Methods uint64
	Policy  CapturePolicy
}

type FrameSampleInfo = MaaWSFrameSampleInfo

const (
	ProtectedContentUnknown uint32 = iota
	ProtectedContentNotReportedMasked
	ProtectedContentMasked
)

const (
	PolicyFramePoolCache    uint64 = 1
	PolicyDxgiCache         uint64 = 2
	PolicyStrictBackground  uint64 = 4
	PolicyFreshOnly         uint64 = 8
	PolicyDiagnostics       uint64 = 16
	PolicyPipeWireCache     uint64 = 32
	FeaturePipeWireCache    uint64 = 1 << 12
	FeatureProtectedContent uint64 = 1 << 13
	FeatureNativeSampleAge  uint64 = 1 << 14
)

type Cancellation struct {
	api    map[string]*syscall.LazyProc
	handle uintptr
	mutex  sync.Mutex
}

func (c *Cancellation) Request() bool {
	c.mutex.Lock()
	defer c.mutex.Unlock()
	if c.handle == 0 {
		panic("Cancellation handle is closed")
	}
	r, _, _ := c.api["MaaWSCancelRequest"].Call(c.handle)
	return r&0xff != 0
}
func (c *Cancellation) Close() {
	c.mutex.Lock()
	defer c.mutex.Unlock()
	if c.handle != 0 {
		c.api["MaaWSCancelHandleDestroy"].Call(c.handle)
		c.handle = 0
	}
}
func (m *Manager) CancellationHandle() (*Cancellation, error) {
	if m.api["MaaWSManagerGetCancellationHandle"] == nil {
		return nil, errors.New("native library does not support cancellation")
	}
	h := m.call("MaaWSManagerGetCancellationHandle", m.require())
	if h == 0 {
		return nil, errors.New("cancellation handle creation failed")
	}
	return &Cancellation{api: m.api, handle: h}, nil
}
func MethodBehavior(method uint64) (MaaWSMethodBehavior, error) {
	api, _, e := load()
	b := MaaWSMethodBehavior{Struct_size: uint32(unsafe.Sizeof(MaaWSMethodBehavior{}))}
	if e != nil {
		return b, e
	}
	if api["MaaWSGetMethodBehavior"] == nil {
		return b, errors.New("native library does not support method behavior queries")
	}
	m := Manager{api: api}
	err := MaaWSError{Struct_size: uint32(unsafe.Sizeof(MaaWSError{}))}
	if m.call("MaaWSGetMethodBehavior", uintptr(method), uintptr(unsafe.Pointer(&b)), uintptr(unsafe.Pointer(&err)))&0xff == 0 {
		return b, errors.New(strings.TrimRight(string(err.Message[:]), "\x00"))
	}
	return b, nil
}

func validatePolicy(policy CapturePolicy, features uint64) error {
	if policy.Flags&PolicyFramePoolCache != 0 && features&16 == 0 {
		return errors.New("native library does not support FramePool caching")
	}
	if policy.Flags&PolicyPipeWireCache != 0 && features&FeaturePipeWireCache == 0 {
		return errors.New("native library does not support PipeWire caching")
	}
	if policy.MaxNativeSampleAgeNs != 0 && features&FeatureNativeSampleAge == 0 {
		return errors.New("native library does not support native sample age limits")
	}
	return nil
}

// NewManager creates a manager from an immutable copy of options.
func NewManager(options CaptureOptions) (*Manager, error) {
	api, features, err := load()
	if err != nil {
		return nil, err
	}
	if err := validatePolicy(options.Policy, features); err != nil {
		return nil, err
	}
	m := &Manager{api: api, features: features, scope: options.Target.Scope}
	p := options.Policy
	native := MaaWSCaptureOptions{
		Struct_size: uint32(unsafe.Sizeof(MaaWSCaptureOptions{})), Target: options.Target, Methods: options.Methods,
		Policy: MaaWSCapturePolicy{Flags: p.Flags, Max_sample_age_ns: p.MaxSampleAgeNs, Max_native_sample_age_ns: p.MaxNativeSampleAgeNs,
			Connect_timeout_ns: p.ConnectTimeoutNs, Capture_timeout_ns: p.CaptureTimeoutNs, First_frame_timeout_ns: p.FirstFrameTimeoutNs},
	}
	e := MaaWSError{Struct_size: uint32(unsafe.Sizeof(MaaWSError{}))}
	h := m.call("MaaWSManagerCreate", uintptr(unsafe.Pointer(&native)), uintptr(unsafe.Pointer(&e)))
	runtime.KeepAlive(native)
	if h == 0 {
		return nil, fmt.Errorf("create: %s", strings.TrimRight(string(e.Message[:]), "\x00"))
	}
	m.handle = h
	return m, nil
}
func (m *Manager) require() uintptr {
	if m.handle == 0 {
		panic("Manager is closed")
	}
	return m.handle
}
func (m *Manager) Connect() bool {
	h := m.require()
	m.resetCallbackErrors()
	return m.call("MaaWSManagerConnect", h)&0xff != 0
}
func (m *Manager) LastError() MaaWSError {
	e := MaaWSError{Struct_size: uint32(unsafe.Sizeof(MaaWSError{}))}
	m.call("MaaWSManagerGetLastError", m.require(), uintptr(unsafe.Pointer(&e)))
	return e
}
func protectedContentStatus(features uint64, status uint32) uint32 {
	if features&FeatureProtectedContent == 0 || status > ProtectedContentMasked {
		return ProtectedContentUnknown
	}
	return status
}

func (m *Manager) Screencap() (*CaptureFrame, error) {
	h := m.require()
	m.resetCallbackErrors()
	var f uintptr
	if m.call("MaaWSManagerScreencap", h, uintptr(unsafe.Pointer(&f)))&0xff == 0 {
		return nil, errors.New("capture failed; inspect LastError")
	}
	defer m.call("MaaWSFrameDestroy", f)
	i := MaaWSImageView{Struct_size: uint32(unsafe.Sizeof(MaaWSImageView{}))}
	info := MaaWSFrameInfo{Struct_size: uint32(unsafe.Sizeof(MaaWSFrameInfo{}))}
	if m.call("MaaWSFrameGetImage", f, uintptr(unsafe.Pointer(&i)))&0xff == 0 || m.call("MaaWSFrameGetInfo", f, uintptr(unsafe.Pointer(&info)))&0xff == 0 {
		return nil, errors.New("invalid frame")
	}
	if i.Data_size > uint64(^uint(0)>>1) {
		return nil, errors.New("frame exceeds Go address space")
	}
	pixels := append([]byte(nil), unsafe.Slice((*byte)(unsafe.Pointer(i.Data)), int(i.Data_size))...)
	sample := FrameSampleInfo{Struct_size: uint32(unsafe.Sizeof(FrameSampleInfo{}))}
	if m.api["MaaWSFrameGetSampleInfo"] != nil && m.call("MaaWSFrameGetSampleInfo", f, uintptr(unsafe.Pointer(&sample)))&0xff == 0 {
		return nil, errors.New("invalid sample metadata")
	}
	sample.Protected_content_status = protectedContentStatus(m.features, sample.Protected_content_status)
	return &CaptureFrame{pixels, i.Width, i.Height, i.Channels, i.Step, info, sample}, nil
}
func (m *Manager) Inactive() {
	h := m.require()
	m.resetCallbackErrors()
	m.call("MaaWSManagerInactive", h)
}
func (m *Manager) Close() {
	if m.handle != 0 {
		m.resetCallbackErrors()
		m.call("MaaWSManagerDestroy", m.handle)
		m.handle = 0
		for _, f := range m.release {
			f()
		}
		m.release = nil
	}
}
