import subprocess, re, sys
from PIL import Image, ImageDraw, ImageFont

PCAP = sys.argv[1]
OUT  = sys.argv[2]

# run tcpdump to get packet list
raw = subprocess.check_output(
    ["sudo", "tcpdump", "-r", PCAP, "-n", "--number", "-tt"],
    stderr=subprocess.DEVNULL
).decode()

rows = []
for line in raw.strip().splitlines():
    line = line.strip()
    m = re.match(r'^(\d+)\s+([\d.]+)\s+(.+)$', line)
    if not m:
        continue
    num, ts, info = m.group(1), m.group(2), m.group(3)

    # determine protocol and color
    if info.startswith("ARP"):
        proto = "ARP"
        color = "#faf0be"   # yellow
    elif "ICMP echo request" in info:
        proto = "ICMP"
        color = "#e8f4e8"   # light green
    elif "ICMP echo reply" in info:
        proto = "ICMP"
        color = "#c8e6c9"   # green
    elif "STP" in info:
        proto = "STP"
        color = "#f0e8ff"   # purple
    else:
        proto = "IP"
        color = "#ffffff"

    # shorten info
    info_short = info
    if len(info_short) > 90:
        info_short = info_short[:87] + "..."

    rows.append((num, ts, proto, info_short, color))

# layout
COL_W = [45, 130, 60, 750]
HEADERS = ["No.", "Time", "Protocol", "Info"]
ROW_H = 22
HEADER_H = 28
PAD = 8
W = sum(COL_W) + PAD * 2
H = HEADER_H + len(rows) * ROW_H + PAD * 2 + 20

img = Image.new("RGB", (W, H), "#f5f5f5")
draw = ImageDraw.Draw(img)
font = ImageFont.load_default()

# title
title = f"Captura: {PCAP.split('/')[-1]}   ({len(rows)} pacotes)"
draw.rectangle([0, 0, W, 20], fill="#2c3e50")
draw.text((PAD, 3), title, fill="white", font=font)

# header
y = 20
draw.rectangle([0, y, W, y + HEADER_H], fill="#34495e")
x = PAD
for i, (h, cw) in enumerate(zip(HEADERS, COL_W)):
    draw.text((x + 3, y + 7), h, fill="white", font=font)
    x += cw

# rows
y = 20 + HEADER_H
for row in rows:
    num, ts, proto, info, bg = row
    draw.rectangle([0, y, W, y + ROW_H - 1], fill=bg)
    # grid line
    draw.line([0, y + ROW_H - 1, W, y + ROW_H - 1], fill="#cccccc")
    x = PAD
    for val, cw in zip([num, ts, proto, info], COL_W):
        draw.text((x + 3, y + 5), str(val), fill="#111111", font=font)
        x += cw
    y += ROW_H

# column separators
x = PAD
for cw in COL_W[:-1]:
    x += cw
    draw.line([x, 20, x, H], fill="#bbbbbb")

# legend
draw.rectangle([0, H - 18, W, H], fill="#ecf0f1")
legend = "  Amarelo=ARP   Verde claro=ICMP Request   Verde=ICMP Reply   Roxo=STP"
draw.text((PAD, H - 14), legend, fill="#555555", font=font)

img.save(OUT)
print(f"Saved {OUT}  ({W}x{H}px,  {len(rows)} rows)")
