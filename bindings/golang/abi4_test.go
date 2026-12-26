//go:build windows && amd64

package maa_capture

import (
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
