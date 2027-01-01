FROM python:3.12-slim-bookworm
RUN apt-get update && apt-get install -y --no-install-recommends chromium curl ca-certificates fontconfig \
      fonts-noto-core fonts-noto-color-emoji fonts-dejavu-core fonts-liberation2 fonts-lobster fonts-comfortaa \
      fonts-roboto-slab fonts-open-sans fonts-cantarell fonts-firacode fonts-play \
    && mkdir -p /usr/share/fonts/truetype/festive && cd /usr/share/fonts/truetype/festive \
    && for f in lobster/Lobster-Regular pacifico/Pacifico-Regular caveat/Caveat%5Bwght%5D marckscript/MarckScript-Regular greatvibes/GreatVibes-Regular rubik/Rubik%5Bwght%5D comforter/Comforter-Regular russoone/RussoOne-Regular; do \
         curl -fsSL -o "$(basename $f | sed 's/%5B/[/;s/%5D/]/').ttf" "https://raw.githubusercontent.com/google/fonts/main/ofl/$f.ttf" || exit 1; done \
    && fc-cache -f && cd / \
    && rm -rf /var/lib/apt/lists/* \
    && pip install --no-cache-dir playwright==1.49.1 pillow==11.0.0 aiohttp==3.11.11
WORKDIR /app
COPY server.py screen.lua festive.html /app/
CMD ["python", "-u", "/app/server.py"]
