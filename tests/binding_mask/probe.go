package main

import (
	"fmt"
	"os"
	"strconv"

	capture "maa_capture"
)

func main() {
	capture.SetLibPath(os.Getenv("MAA_WS_LIB"))
	method, err := strconv.ParseUint(os.Args[2], 10, 64)
	if err != nil {
		panic(err)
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
