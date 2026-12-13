package main

import (
	"fmt"
	maa "maa_capture"
	"unicode/utf8"
)

func main() {
	// Invalid UTF-8 byte sequence encoding a surrogate; Go strings are bytes.
	invalid := string([]byte{0xed, 0xa0, 0x80})
	if utf8.ValidString(invalid) {
		panic("invalid test input")
	}
	if _, err := maa.CustomTarget(invalid, 8); err == nil {
		panic("invalid UTF-8 was accepted")
	}
	if err := maa.Text(make([]byte, 512), "audit\x00suffix"); err == nil {
		panic("embedded NUL was accepted")
	}
	for _, value := range []string{"\ufffd", "\U0001f600"} {
		if _, err := maa.CustomTarget(value, 8); err != nil {
			panic(err)
		}
	}
	fmt.Println("Go invalid UTF-8 and embedded NUL rejected; valid replacement character and emoji accepted")
}
