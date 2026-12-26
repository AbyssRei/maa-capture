//go:build windows && amd64 && cgo

package maa_capture

import (
	"os"
	"reflect"
	"runtime"
	"strings"
	"testing"
	"time"
)

type retainedObject struct{ payload [1024]byte }

func useTestLibrary() {
	if path := os.Getenv("MAA_WS_LIB"); path != "" {
		SetLibPath(path)
	} else {
		SetLibPath("maa-capture.dll")
	}
}

func TestCloseReleasesCallback(t *testing.T) {
	useTestLibrary()
	target, _ := CustomTarget("release", 8)
	m, err := NewManager(CaptureOptions{Target: target})
	if err != nil {
		t.Fatal(err)
	}
	done := make(chan struct{}, 1)
	func() {
		obj := &retainedObject{}
		runtime.SetFinalizer(obj, func(*retainedObject) { done <- struct{}{} })
		if err := m.RegisterCustomUnit("release", func() *CaptureFrame { runtime.KeepAlive(obj); return nil }, nil); err != nil {
			t.Fatal(err)
		}
	}()
	runtime.GC()
	select {
	case <-done:
		t.Fatal("callback released before close")
	default:
	}
	m.Close()
	for i := 0; i < 30; i++ {
		runtime.GC()
		select {
		case <-done:
			return
		case <-time.After(20 * time.Millisecond):
		}
	}
	t.Fatal("callback retained after close")
}

func TestProviderLifecycle(t *testing.T) {
	useTestLibrary()
	target, _ := CustomTarget("life", 8)
	m, err := NewManager(CaptureOptions{Target: target})
	if err != nil {
		t.Fatal(err)
	}
	data := []byte{10, 20, 30, 255}
	stop := &retainedObject{}
	cb := func() *CaptureFrame { f, _ := ProviderFrame("life", data, 1, 1, 4, 4, 8); return &f }
	if err = m.RegisterCustomUnit("life", cb, func() { panic(stop) }); err != nil {
		t.Fatal(err)
	}
	if err = m.RegisterCustomUnit("life", cb, nil); err == nil {
		t.Fatal("duplicate accepted")
	} else if native, ok := err.(*RegistrationError); !ok || native.Native != m.LastError() {
		t.Fatalf("registration diagnostic mismatch: %v", err)
	}
	runtime.GC()
	if !m.Connect() {
		t.Fatalf("connect: %+v", m.LastError())
	}
	frame, err := m.Screencap()
	if err != nil || len(frame.Data) != 3 || frame.Data[0] != 10 {
		t.Fatalf("frame %v %v", frame, err)
	}
	data[0] = 99
	if frame.Data[0] != 10 {
		t.Fatal("frame was not copied")
	}
	m.Inactive()
	failures := m.CallbackErrors()
	if len(failures) != 1 || failures[0].Phase != "inactive" || failures[0].Value != stop {
		t.Fatalf("inactive: %#v", failures)
	}
	m.Inactive()
	if len(m.CallbackErrors()) != 0 {
		t.Fatal("inactive diagnostics not reset")
	}
	if !m.Connect() {
		t.Fatalf("reconnect: %+v", m.LastError())
	}
	m.Close()
	failures = m.CallbackErrors()
	if len(failures) != 1 || failures[0].Value != stop {
		t.Fatalf("close: %#v", failures)
	}
	m.Close()
	if len(m.CallbackErrors()) != 1 {
		t.Fatal("repeated close reset diagnostics")
	}
}

func TestCaptureAndInactiveDiagnostics(t *testing.T) {
	useTestLibrary()
	target, _ := CustomTarget("dual", 8)
	m, err := NewManager(CaptureOptions{Target: target})
	if err != nil {
		t.Fatal(err)
	}
	capturePanic, stopPanic := &retainedObject{}, &retainedObject{}
	err = m.RegisterCustomUnit("dual", func() *CaptureFrame { panic(capturePanic) }, func() { panic(stopPanic) })
	if err != nil {
		t.Fatal(err)
	}
	if m.Connect() {
		t.Fatal("expected connect failure")
	}
	failures := m.CallbackErrors()
	if len(failures) != 2 || failures[0].Phase != "capture" || failures[0].Value != capturePanic || failures[1].Phase != "inactive" || failures[1].Value != stopPanic {
		t.Fatalf("failures: %#v native=%+v", failures, m.LastError())
	}
	failures[0].Phase = "modified"
	if m.CallbackErrors()[0].Phase != "capture" {
		t.Fatal("diagnostics not copied")
	}
	m.Close()
	m.Close()
}

func TestCallbackPanicDiagnostics(t *testing.T) {
	useTestLibrary()
	target, _ := CustomTarget("panic", 8)
	m, err := NewManager(CaptureOptions{Target: target})
	if err != nil {
		t.Fatal(err)
	}
	defer m.Close()
	marker := &retainedObject{}
	if err := m.RegisterCustomUnit("panic", func() *CaptureFrame { panic(marker) }, nil); err != nil {
		t.Fatal(err)
	}
	if m.Connect() {
		t.Fatal("panic must fail connect")
	}
	if m.LastError().Code == 0 {
		t.Fatal("native failure lost")
	}
	method := reflect.ValueOf(m).MethodByName("CallbackErrors")
	if !method.IsValid() {
		t.Fatal("callback panic was swallowed; CallbackErrors unavailable")
	}
	failures := method.Call(nil)[0]
	if failures.Len() != 1 || failures.Index(0).FieldByName("Phase").String() != "capture" || failures.Index(0).FieldByName("Value").Interface() != marker {
		t.Fatalf("failures: %#v", failures.Interface())
	}
}

func TestRegistrationReportsNativeError(t *testing.T) {
	useTestLibrary()
	target, _ := CustomTarget("expected", 8)
	m, err := NewManager(CaptureOptions{Target: target})
	if err != nil {
		t.Fatal(err)
	}
	defer m.Close()
	err = m.RegisterCustomUnit("wrong", func() *CaptureFrame { return nil }, nil)
	native := m.LastError()
	msg := strings.TrimRight(string(native.Message[:]), "\x00")
	if err == nil || native.Code == 0 || msg == "" || !strings.Contains(err.Error(), msg) {
		t.Fatalf("error=%v native code=%d stage=%d message=%q", err, native.Code, native.Stage, msg)
	}
}

func TestClosedRegistrationDoesNotRetainCallback(t *testing.T) {
	useTestLibrary()
	target, err := CustomTarget("closed", 8)
	if err != nil {
		t.Fatal(err)
	}
	m, err := NewManager(CaptureOptions{Target: target})
	if err != nil {
		t.Fatal(err)
	}
	m.Close()
	done := make(chan struct{}, 1)
	func() {
		obj := &retainedObject{}
		runtime.SetFinalizer(obj, func(*retainedObject) { done <- struct{}{} })
		defer func() {
			if recover() == nil {
				t.Error("expected closed manager panic")
			}
		}()
		_ = m.RegisterCustomUnit("closed", func() *CaptureFrame { runtime.KeepAlive(obj); return nil }, nil)
	}()
	for i := 0; i < 30; i++ {
		runtime.GC()
		select {
		case <-done:
			return
		case <-time.After(20 * time.Millisecond):
		}
	}
	t.Fatal("closed registration retained callback after panic")
}
