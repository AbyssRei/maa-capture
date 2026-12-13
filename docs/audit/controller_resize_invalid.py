"""Independent OpenCV reference for the target sizes from controller_touch_mapping.

This does not load or execute the upstream framework or its OpenCV dependency.
"""
import cv2
import numpy as np


image = np.zeros((1080, 3840, 3), dtype=np.uint8)
print(f"OpenCV {cv2.__version__}")
for target in ((1, 0), (-2560, -720)):
    try:
        cv2.resize(image, target, fx=0, fy=0, interpolation=cv2.INTER_AREA)
    except cv2.error as error:
        print(f"target={target}: rejected: {str(error).splitlines()[-1]}")
    else:
        raise SystemExit(f"Unexpectedly accepted target {target}")

result = cv2.resize(image, (1, 1), fx=0, fy=0, interpolation=cv2.INTER_AREA)
assert result.shape == (1, 1, 3)
print(f"target=(1, 1): accepted shape={result.shape}")
