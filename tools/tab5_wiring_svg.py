#!/usr/bin/env python3
"""Draws images/tab5_m5bus_wiring.svg (tools/tab5_wiring_svg.py images/tab5_m5bus_wiring.svg): the Tab5's 30-pin socket and the four
connections the scale needs. Pin names are M5Stack's (docs.m5stack.com/en/core/Tab5)."""
import sys
PINS = {1:"GND",2:"G16",3:"GND",4:"G17",5:"GND",6:"RST",7:"G18",8:"G45",9:"G19",10:"G52",
        11:"G5",12:"3V3",13:"G38",14:"G37",15:"G7",16:"G6",17:"G31",18:"G32",19:"G3",20:"G4",
        21:"G2",22:"G48",23:"G47",24:"G35",25:"HVIN",26:"G51",27:"HVIN",28:"5V",29:"HVIN",30:"BAT"}
USED = {1:"GND", 20:"SCL  (G4)", 22:"SDA  (G48)", 28:"5 V out"}
NOTE = {17:"G31  internal bus", 18:"G32  internal bus"}
W, H = 1100, 690
INK, GREY, PALE = "#111111", "#6b6b6b", "#f1f1f1"
FONT = "font-family='Helvetica, Arial, sans-serif'"
o = []
def t(x, y, s, size=15, anchor="start", weight="normal", fill=INK):
    o.append(f"<text x='{x}' y='{y}' font-size='{size}' text-anchor='{anchor}' font-weight='{weight}' fill='{fill}'>{s}</text>")
o.append(f"<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 {W} {H}' width='{W}' height='{H}' {FONT}>")
o.append(f"<rect width='{W}' height='{H}' fill='#ffffff'/>")
t(40, 40, "Tab5 M5-Bus socket: the four connections the scale needs", 22, weight="bold")
t(40, 64, "All 30 pins are shown with M5Stack's names. Only the four in heavy boxes are used.", 15, fill=GREY)

ROW0, STEP = 122, 30
OX, EX, BW, BH = 258, 302, 40, 24          # odd column, even column, box size
t(OX + BW/2, ROW0 - 24, "odd", 13, "middle", fill=GREY)
t(EX + BW/2, ROW0 - 24, "even", 13, "middle", fill=GREY)
o.append(f"<rect x='{OX-8}' y='{ROW0-18}' width='{EX+BW+8-(OX-8)}' height='{14*STEP+36}' rx='6' fill='{PALE}' stroke='{INK}' stroke-width='1.5'/>")
ypin = {}
for n in range(1, 31):
    r = (n - 1) // 2
    y = ROW0 + r * STEP
    ypin[n] = y
    odd = n % 2 == 1
    x = OX if odd else EX
    used = n in USED
    o.append(f"<rect x='{x}' y='{y-BH/2}' width='{BW}' height='{BH}' rx='3' fill='#ffffff' stroke='{INK}' stroke-width='{3.5 if used else 1}'/>")
    t(x + BW/2, y + 5, str(n), 14, "middle", "bold" if used else "normal", INK if used else GREY)
    label = USED.get(n) or NOTE.get(n) or PINS[n]
    if used:
        tw = 150
        tx = OX - 14 - tw if odd else EX + BW + 14
        o.append(f"<rect x='{tx}' y='{y-BH/2-1}' width='{tw}' height='{BH+2}' rx='5' fill='#ffffff' stroke='{INK}' stroke-width='3'/>")
        t(tx + tw/2, y + 5, f"pin {n}:  {label}", 15, "middle", "bold")
    else:
        t(OX - 14 if odd else EX + BW + 14, y + 5, label, 14, "end" if odd else "start", fill=GREY)

# The two units, each with its four Grove wires ending in a tag naming the pin.
WIRES = [("black", "GND", 1), ("red", "5 V", 28), ("yellow", "SDA", 22), ("white", "SCL", 20)]
UX, UW, TAGX, TAGW = 800, 262, 560, 132
def unit(top, name, sub, extra=None):
    h = 190 if extra else 164
    o.append(f"<rect x='{UX}' y='{top}' width='{UW}' height='{h}' rx='8' fill='{PALE}' stroke='{INK}' stroke-width='2'/>")
    t(UX + UW/2, top + 26, name, 17, "middle", "bold")
    t(UX + UW/2, top + 45, sub, 13, "middle", fill=GREY)
    for i, (colour, sig, pin) in enumerate(WIRES):
        y = top + 72 + i * 26
        o.append(f"<line x1='{TAGX+TAGW}' y1='{y}' x2='{UX}' y2='{y}' stroke='{INK}' stroke-width='2.5'/>")
        o.append(f"<circle cx='{UX}' cy='{y}' r='4.5' fill='{INK}'/>")
        t(UX + 14, y + 5, f"{sig}", 15, weight="bold")
        t(UX + 62, y + 5, f"{colour} wire", 14, fill=GREY)
        o.append(f"<rect x='{TAGX}' y='{y-12}' width='{TAGW}' height='24' rx='5' fill='#ffffff' stroke='{INK}' stroke-width='3'/>")
        t(TAGX + TAGW/2, y + 5, f"to pin {pin}", 15, "middle", "bold")
    if extra:
        t(UX + UW/2, top + h - 12, extra, 13, "middle", fill=GREY)
unit(104, "M5 Unit RFID2", "tag reader, I2C address 0x28")
unit(318, "M5 Unit Weight I2C", "load cell amplifier, I2C address 0x26", "load cell: to the unit's own terminals")
t(TAGX, 96, "Grove cable of each unit", 13, fill=GREY)

notes = [
    "Each of the four pins takes two wires, one from each unit.",
    "Pins 3 and 5 are ground as well; any of the three will do.",
    "Pins 17 and 18 are the tablet's own internal bus (the touch screen is on it): leave them unconnected.",
    "Pin 28 is a 5 V output that the firmware switches on at start-up. It does not power the tablet.",
    "For where pin 1 sits on the socket, see M5Stack's pin map: docs.m5stack.com/en/core/Tab5",
]
for i, s in enumerate(notes):
    t(40, 588 + i * 21, s, 14)
o.append("</svg>")
open(sys.argv[1], "w").write("\n".join(o) + "\n")
