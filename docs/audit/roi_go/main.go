// Runs against the actual Go binding and the roi_dxgi_window --serve fixture.
package main

import (
	"fmt"
	"os"
	"strconv"

	capture "maa_capture"
)

func main() {
	if len(os.Args) != 4 {
		panic("expected HWND, PID and DLL path")
	}
	hwnd, err := strconv.ParseUint(os.Args[1], 10, 64)
	if err != nil {
		panic(err)
	}
	pid, err := strconv.ParseUint(os.Args[2], 10, 64)
	if err != nil {
		panic(err)
	}
	capture.SetLibPath(os.Args[3])
	target, err := capture.WindowTarget(hwnd)
	if err != nil {
		panic(err)
	}
	target.Process_id = pid
	manager, err := capture.NewManager(target, 8)
	if err != nil {
		panic(err)
	}
	if !manager.Connect() {
		panic(fmt.Sprintf("connect failed: %+v", manager.LastError()))
	}
	first, err := manager.Screencap()
	if err != nil {
		panic(err)
	}
	frame, err := manager.Screencap()
	if err != nil {
		panic(err)
	}
	manager.Close()
	check(first, "first", 5, hwnd, pid)
	check(frame, "new", 1, hwnd, pid)
	if first.Sample.Session_id == 0 || frame.Sample.Session_id != first.Sample.Session_id || frame.Sample.Sample_id <= first.Sample.Sample_id {
		panic("unexpected sample sequence")
	}
}

func check(frame *capture.CaptureFrame, label string, flags uint32, hwnd, pid uint64) {
	fmt.Printf("go %s: step=%d bytes=%d flags=%d\n", label, frame.Step, len(frame.Data), frame.Sample.Flags)
	if frame.Width != 100 || frame.Height != 80 || frame.Channels != 3 || frame.Step != 300 || len(frame.Data) != 24000 ||
		frame.Sample.Flags != flags || frame.Source.Native_id != hwnd || frame.Source.Process_id != pid {
		panic(label + ": unexpected frame metadata")
	}
	for i := 0; i < len(frame.Data); i += 3 {
		if frame.Data[i] != 0 || frame.Data[i+1] != 0 || frame.Data[i+2] != 255 {
			panic(label + ": unexpected fixture pixels")
		}
	}
}
