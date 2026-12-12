# SPDX-License-Identifier: GPL-3.0-only
"""Read back the production atlas; catch rotated cells, crop and alpha errors."""
from math import atan2, cos, degrees, radians
from subprocess import check_output
from pathlib import Path
src = Path(__file__).with_name("ayaori-knob.png")
pixels = check_output(["magick",str(src),"-depth","8","RGBA:-"])
assert len(pixels) == 1024*1024*4
max_error = 0
for i in range(64):
    amber = []
    for y in range(128):
        off = ((i//8 * 128 + y)*1024 + (i%8)*128)*4
        for x in range(128):
            r,g,b,a = pixels[off+x*4:off+x*4+4]
            if i>=61 or min(x,y,127-x,127-y)<4:
                assert a==0, (i,x,y,a)
            if r>180 and r-b>70 and a>200:
                amber.append((x+.5, y+.5))
    if i<61:
        assert len(amber)>25
        x,y = (sum(pair[k] for pair in amber)/len(amber) for k in (0,1))
        tilt = radians(9)
        theta = degrees(atan2(x-64,(64-2.5-y)/cos(tilt)))
        delta = abs(theta - (4.5*i-135))
        assert delta < 1., (i,theta,delta)
        max_error = max(max_error,delta)
print(f"Verified 61 index positions (maximum error {max_error:.2f}°), transparent edges and 3 empty cells.")
