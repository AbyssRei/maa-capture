// Public Go binding constructor; no cgo or desktop required.
package main

import (
	"fmt"
	capture "maa_capture"
)

func main() {
	bytes := []byte{10, 20, 30, 255}
	frame, err := capture.ProviderFrame("audit", bytes, 1, 1, 4, 4, 8)
	if err != nil {
		panic(err)
	}
	bytes[0] = 99
	if frame.Data[0] != 99 {
		panic("input was unexpectedly copied")
	}
	short, err := capture.ProviderFrame("audit", []byte{1}, 1, 1, 4, 4, 8)
	if err != nil || len(short.Data) != 1 {
		panic("short frame unexpectedly rejected")
	}
	s := frame.Source
	fmt.Printf("go constructor unit=%d space=%d axis=%d valid=%d input_alias=%d short_accepted=true\n",
		s.Coordinate_unit, s.Coordinate_space, s.Axis, s.Valid_fields, frame.Data[0])
}
