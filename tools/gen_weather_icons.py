#!/usr/bin/env python3
"""Convert docs/weather-icons.png into the 24x24 1-bit weather icon header.

The source sheet is a 3x3 grid, ordered:

    clear day      clear night    partly cloudy day
    partly night   cloudy         fog
    rain           snow           thunder

Each cell is cropped to its white bounding box, scaled to fit inside a 24x24
frame with a one-pixel margin, centered, and thresholded to 1-bit. The result
is emitted as MSB-first, byte-aligned C arrays (three bytes per row).

Usage:
    python3 tools/gen_weather_icons.py

Requirements: Pillow and numpy (only needed to regenerate the header).
"""

from pathlib import Path

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "docs" / "weather-icons.png"
OUT = ROOT / "src" / "ui" / "weather_icons.h"

SIZE = 24
PADDING = 1
THRESHOLD = 128
SOURCE_THRESHOLD = 80

NAMES = [
    ("clear_day", "weatherClearDay"),
    ("clear_night", "weatherClearNight"),
    ("partly_day", "weatherPartlyDay"),
    ("partly_night", "weatherPartlyNight"),
    ("cloudy", "weatherCloudy"),
    ("fog", "weatherFog"),
    ("rain", "weatherRain"),
    ("snow", "weatherSnow"),
    ("thunder", "weatherThunder"),
]


def extract_icons():
    image = Image.open(SOURCE).convert("L")
    pixels = np.array(image)
    mask = pixels > SOURCE_THRESHOLD
    height, width = mask.shape
    icons = {}

    for index, (key, _) in enumerate(NAMES):
        row, col = divmod(index, 3)
        x0 = width * col // 3
        x1 = width * (col + 1) // 3
        y0 = height * row // 3
        y1 = height * (row + 1) // 3

        ys, xs = np.where(mask[y0:y1, x0:x1])
        if len(xs) == 0:
            raise RuntimeError(f"no icon found in cell {row},{col}")

        box = (
            int(xs.min()) + x0,
            int(ys.min()) + y0,
            int(xs.max()) + x0 + 1,
            int(ys.max()) + y0 + 1,
        )
        cell = image.crop(box)
        cell_w, cell_h = cell.size
        scale = (SIZE - 2 * PADDING) / max(cell_w, cell_h)
        new_w = max(1, round(cell_w * scale))
        new_h = max(1, round(cell_h * scale))

        resized = cell.resize((new_w, new_h), Image.Resampling.LANCZOS)
        frame = Image.new("L", (SIZE, SIZE), 0)
        frame.paste(resized, ((SIZE - new_w) // 2, (SIZE - new_h) // 2))
        icons[key] = np.array(frame) > THRESHOLD

    return icons


def c_array(name, rows):
    lines = [f"static const uint8_t {name}[{SIZE} * 3] = {{"]
    for row in rows:
        values = [int(row[i:i + 8], 2) for i in range(0, SIZE, 8)]
        lines.append("  " + ", ".join(f"0b{value:08b}" for value in values) + ",")
    lines.append("};")
    return lines


def main():
    icons = extract_icons()
    lines = [
        "// 24x24 1-bit weather icons for the clock screen.",
        "// Layout: MSB-first, three bytes per row, no padding.",
        "// Generated from docs/weather-icons.png by tools/gen_weather_icons.py;",
        "// edit the source image or the script instead of this file.",
        "#ifndef GEMINI_ESP32_WEATHER_ICONS_H",
        "#define GEMINI_ESP32_WEATHER_ICONS_H",
        "",
        "#include <stdint.h>",
        "",
        '#include "weather.h"',
        "",
        f"static constexpr int kWeatherIconSize = {SIZE};",
        "",
    ]

    for key, name in NAMES:
        rows = [
            "".join("1" if icons[key][y, x] else "0" for x in range(SIZE))
            for y in range(SIZE)
        ]
        lines.extend(c_array(name, rows))
        lines.append("")

    lines.extend([
        "// Select the bitmap for a WMO-derived condition. Only clear and partly",
        "// cloudy conditions have separate day/night artwork.",
        "inline const uint8_t* WeatherIconBitmap(WeatherCondition condition, bool isDay) {",
        "    switch (condition) {",
        "        case WeatherCondition::Clear:",
        "            return isDay ? weatherClearDay : weatherClearNight;",
        "        case WeatherCondition::PartlyCloudy:",
        "            return isDay ? weatherPartlyDay : weatherPartlyNight;",
        "        case WeatherCondition::Fog: return weatherFog;",
        "        case WeatherCondition::Rain: return weatherRain;",
        "        case WeatherCondition::Snow: return weatherSnow;",
        "        case WeatherCondition::Thunder: return weatherThunder;",
        "        case WeatherCondition::Cloudy:",
        "        default: return weatherCloudy;",
        "    }",
        "}",
        "",
        "#endif  // GEMINI_ESP32_WEATHER_ICONS_H",
    ])

    OUT.write_text("\n".join(lines) + "\n", encoding="utf-8")
    print(f"Wrote {OUT}")


if __name__ == "__main__":
    main()
