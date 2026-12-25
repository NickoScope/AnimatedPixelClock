From https://components.espressif.com/components/espressif/esp_h264, version 1.3.6, Apache-2.0 (LICENSE);
the archive's SHA-256 is 8207b4b9f4f17df6346fdfbdb01aceb94138a5583243757a7eef05cb35800060.

Only what the ESP32-S3 needs to encode is kept. `esp32s3/libopenh264.a` is theirs with the debugging information
removed (`xtensa-esp32s3-elf-strip -g`). `h264_color_convert.S` is named `h264_color_convert_s3.S` here: PlatformIO would build two objects of one name. Nothing else is changed.
