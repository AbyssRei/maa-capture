//go:build windows && amd64

package maa_capture

import (
	"os"
	"strings"
	"testing"
	"unsafe"
)

func TestABI4Layouts(t *testing.T) {
	var p MaaWSCapturePolicy
	var o MaaWSCaptureOptions
	var s FrameSampleInfo
	if unsafe.Sizeof(p) != 48 || unsafe.Offsetof(p.Max_native_sample_age_ns) != 16 || unsafe.Sizeof(o) != 880 || unsafe.Offsetof(o.Policy) != 832 || unsafe.Sizeof(s) != 64 || unsafe.Offsetof(s.Protected_content_status) != 56 {
		t.Fatalf("incorrect ABI 4 layout: policy=%d options=%d sample=%d", unsafe.Sizeof(p), unsafe.Sizeof(o), unsafe.Sizeof(s))
	}
}

func TestNativeAgeFeatureGate(t *testing.T) {
	p := CapturePolicy{MaxSampleAgeNs: 5, MaxNativeSampleAgeNs: 1}
	if validatePolicy(p, 0) == nil {
		t.Fatal("unadvertised native age accepted")
	}
	if err := validatePolicy(p, FeatureNativeSampleAge); err != nil {
		t.Fatal(err)
	}
	if err := validatePolicy(CapturePolicy{MaxSampleAgeNs: 5}, 0); err != nil {
		t.Fatal(err)
	}
}

func TestPipeWireCacheFeatureGate(t *testing.T) {
	p := CapturePolicy{Flags: PolicyPipeWireCache}
	if validatePolicy(p, FeatureNativeSampleAge) == nil {
		t.Fatal("unadvertised PipeWire cache accepted")
	}
	if err := validatePolicy(p, FeaturePipeWireCache); err != nil {
		t.Fatal(err)
	}
}

func TestRuntimeRejectsPipeWireCache(t *testing.T) {
	if path := os.Getenv("MAA_WS_LIB"); path != "" {
		SetLibPath(path)
	}
	target, err := CustomTarget("test", 8)
	if err != nil {
		t.Fatal(err)
	}
	m, err := NewManager(CaptureOptions{Target: target, Policy: CapturePolicy{Flags: PolicyPipeWireCache}})
	if m != nil {
		m.Close()
		t.Fatal("unavailable PipeWire cache accepted")
	}
	if err == nil || !strings.Contains(err.Error(), "PipeWire caching") {
		t.Fatalf("expected PipeWire cache rejection, got %v", err)
	}
}

func TestProtectedContentStatus(t *testing.T) {
	for _, c := range []struct{ input, want uint32 }{{0, 0}, {1, 1}, {2, 2}, {99, 0}} {
		if protectedContentStatus(FeatureProtectedContent, c.input) != c.want || protectedContentStatus(0, c.input) != 0 {
			t.Fatalf("unexpected protected content status for %d", c.input)
		}
	}
}
