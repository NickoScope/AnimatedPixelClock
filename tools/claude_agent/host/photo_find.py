#!/usr/bin/env python3
"""What the panel's show_photo would answer, on this computer: photo_find.py "query" [pick]"""
import json, re, sys, urllib.parse, urllib.request
q, pick = sys.argv[1], int(sys.argv[2]) if len(sys.argv) > 2 else 1
u = "https://commons.wikimedia.org/w/api.php?" + urllib.parse.urlencode({
    "action": "query", "format": "json", "formatversion": 2, "generator": "search", "gsrnamespace": 6, "gsrlimit": 10,
    "prop": "imageinfo", "iiprop": "url|mime|extmetadata", "iiurlwidth": 330, "iiextmetadatafilter": "ImageDescription",
    "gsrsearch": "filetype:bitmap " + q})
try:
    d = json.load(urllib.request.urlopen(urllib.request.Request(u, headers={"User-Agent": "led-matrix-panel/1.0"}), timeout=15))
except Exception:
    print("библиотека фотографий не ответила: нарисуй через draw_scene"); sys.exit(1)
P = [p for p in sorted(d.get("query", {}).get("pages", []), key=lambda p: p["index"]) if p["imageinfo"][0]["mime"] == "image/jpeg"][:6]
if not P:
    print("ничего не нашлось: попробуй другие слова"); sys.exit(1)
pick = pick if 1 <= pick <= len(P) else 1
name = lambda p: re.sub(r"\\.jpe?g$", "", p["title"].replace("File:", ""), flags=re.I)[:90]
about = re.sub("<[^>]+>", "", P[pick - 1]["imageinfo"][0].get("extmetadata", {}).get("ImageDescription", {}).get("value", ""))[:140]
print(f"фото на экране, номер {pick}: {name(P[pick - 1])}. Описание: {about}. Другие находки:")
for i, p in enumerate(P, 1):
    if i != pick: print(f"{i}. {name(p)}")
