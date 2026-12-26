package main

import (
	"fmt"
	"os"
	"strconv"
	"strings"

	capture "maa_capture"
)

func main() {
	capture.SetLibPath(os.Getenv("MAA_WS_LIB"))
	method, err := strconv.ParseUint(os.Args[2], 10, 64)
	if err != nil {
		panic(err)
	}
	if os.Args[3] == "age" {
		for _, entry := range os.Args[4:] {
			v := strings.Split(entry, ":")
			age(os.Args[1], method, v[0], capture.CapturePolicy{
				Flags:                policyFlags(uint64Value(v[1])),
				MaxSampleAgeNs:       uint64Value(v[2]),
				MaxNativeSampleAgeNs: uint64Value(v[3]),
			})
		}
		// uint64 precludes an out-of-range duration; native validates raw flags.
		age(os.Args[1], method, "unknown-flags", capture.CapturePolicy{Flags: 64})
		return
	}
	count, err := strconv.Atoi(os.Args[3])
	if err != nil {
		panic(err)
	}
	target, err := capture.MonitorTarget(os.Args[1])
	if err != nil {
		panic(err)
	}
	manager, err := capture.NewManager(capture.CaptureOptions{Target: target, Methods: method})
	if err != nil {
		panic(err)
	}
	defer manager.Close()
	if !manager.Connect() {
		panic("fixture connect failed")
	}
	for range count {
		frame, err := manager.Screencap()
		if err != nil {
			panic(err)
		}
		fmt.Println("MASK", frame.Sample.Session_id, frame.Sample.Sample_id, frame.Sample.Protected_content_status)
	}
}

func uint64Value(s string) uint64 {
	value, err := strconv.ParseUint(s, 10, 64)
	if err != nil {
		panic(err)
	}
	return value
}

func policyFlags(wire uint64) uint64 {
	var flags uint64
	if wire&2 != 0 {
		flags |= capture.PolicyDxgiCache
	}
	if wire&8 != 0 {
		flags |= capture.PolicyFreshOnly
	}
	return flags
}

func age(key string, method uint64, name string, policy capture.CapturePolicy) {
	target, err := capture.MonitorTarget(key)
	if name == "custom" {
		target, err = capture.CustomTarget(key, 8)
		method = 0
	}
	if err != nil {
		panic(err)
	}
	manager, err := capture.NewManager(capture.CaptureOptions{Target: target, Methods: method, Policy: policy})
	if err != nil {
		fmt.Println("AGE", name, err)
		return
	}
	defer manager.Close()
	if !manager.Connect() {
		panic("fixture connect failed")
	}
	frame, err := manager.Screencap()
	if err != nil {
		panic(err)
	}
	sample := frame.Sample
	fmt.Println("AGE", name, sample.Session_id, sample.Delivered_at_ns, sample.Sampled_at_ns, sample.Native_sampled_at_ns)
}
