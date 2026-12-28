G21 G90 G17
M3 S10000
G0 X10 Y10 Z5      ; Z5 = 5 mm sobre la superficie real
G1 Z-1 F100        ; perfora 1 mm dentro de la PCB
G1 X50 Y10 F500
G1 X50 Y40
G1 X10 Y40
G1 X10 Y10
G0 Z5
M5
M30
