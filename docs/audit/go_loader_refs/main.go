// Dedicated subprocess: all Managers are closed before the program balances
// only the module references created by this probe. No cancellation handles,
// other users of the library, or capture callbacks exist in this process.
package main

import (
	"fmt"
	"os"
	"runtime"
	"strconv"
	"syscall"
	"unsafe"

	maa "maa_capture"
)

func main() {
	if len(os.Args) != 4 {
		panic("usage: go_loader_refs <library path> <count> <success|failure|query>")
	}
	count, err := strconv.Atoi(os.Args[2])
	if err != nil || count < 0 || count > 16 {
		panic("invalid manager count")
	}
	kernel := syscall.NewLazyDLL("kernel32.dll")
	get := kernel.NewProc("GetModuleHandleW")
	name, err := syscall.UTF16PtrFromString("maa-capture.dll")
	if err != nil {
		panic(err)
	}
	module := func() syscall.Handle {
		h, _, _ := get.Call(uintptr(unsafe.Pointer(name)))
		return syscall.Handle(h)
	}
	if module() != 0 {
		panic("library already loaded before probe")
	}
	maa.SetLibPath(os.Args[1])
	for n := 0; n < count; n++ {
		switch os.Args[3] {
		case "success", "failure":
			scope := uint32(8)
			if os.Args[3] == "failure" {
				scope = 3
			} // Invalid combined scope.
			target, err := maa.CustomTarget("audit", scope)
			if err != nil {
				panic(err)
			}
			manager, err := maa.NewManager(target, 0)
			if os.Args[3] == "failure" {
				if err == nil || manager != nil {
					panic("invalid target unexpectedly accepted")
				}
			} else {
				if err != nil {
					panic(err)
				}
				manager.Close()
			}
		case "query":
			if _, err := maa.MethodBehavior(1); err != nil {
				panic(err)
			}
		default:
			panic("invalid mode")
		}
	}
	runtime.GC()
	runtime.GC()
	freeCalls := 0
	for module() != 0 && freeCalls <= count {
		if err := syscall.FreeLibrary(module()); err != nil {
			panic(err)
		}
		freeCalls++
	}
	remaining := module() != 0
	fmt.Printf("mode=%s calls=%d free_calls_until_absent=%d still_loaded=%v\n", os.Args[3], count, freeCalls, remaining)
	if freeCalls != count || remaining {
		os.Exit(1)
	}
}
