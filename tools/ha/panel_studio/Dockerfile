FROM python:3.12-slim-bookworm
RUN apt-get update && apt-get install -y --no-install-recommends chromium \
      fonts-noto-core fonts-noto-color-emoji fonts-dejavu-core fonts-liberation2 fonts-lobster fonts-comfortaa \
      fonts-roboto-slab fonts-open-sans fonts-cantarell fonts-firacode fonts-play \
    && rm -rf /var/lib/apt/lists/* \
    && pip install --no-cache-dir playwright==1.49.1 pillow==11.0.0 aiohttp==3.11.11
WORKDIR /app
COPY server.py screen.lua festive.html /app/
CMD ["python", "-u", "/app/server.py"]
