# AirWatch firmware builder: checks GitHub for new firmware commits, builds
# them with your secrets.h (mounted read-only, never stored in the image) and
# leaves the newest build in /data/firmware for the receiver to hand out.
# The image holds only the public toolchain: ESP32 core and libraries at the
# versions the firmware is tested with. --no-deps: otherwise installing the
# SSD1306 library pulls in the newest GFX (2.x) over the pinned 1.13.0.
FROM debian:bookworm-slim

RUN apt-get update \
 && apt-get install -y --no-install-recommends ca-certificates curl git python3 tzdata \
 && rm -rf /var/lib/apt/lists/*

ARG ARDUINO_CLI_VERSION=1.3.1
ARG TARGETARCH
# Checked against the hashes published with that release (1.3.1-checksums.txt),
# pinned here: a changed download stops the image build.
RUN case "${TARGETARCH:-amd64}" in \
      amd64) a=Linux_64bit; sum=376428d7d45be640c00812a71612e1742edc2f5f9ee3742a2d6da7870e079588 ;; \
      arm64) a=Linux_ARM64; sum=cf4f668b1add7a20310d79e83a1f3eb148031f95e5673d9171c65f5e9a126a94 ;; \
      *) echo "unsupported arch ${TARGETARCH}"; exit 1 ;; \
    esac \
 && curl -fsSL -o /tmp/arduino-cli.tgz \
      "https://github.com/arduino/arduino-cli/releases/download/v${ARDUINO_CLI_VERSION}/arduino-cli_${ARDUINO_CLI_VERSION}_${a}.tar.gz" \
 && echo "${sum}  /tmp/arduino-cli.tgz" | sha256sum -c - \
 && tar -xzf /tmp/arduino-cli.tgz -C /usr/local/bin arduino-cli \
 && rm /tmp/arduino-cli.tgz

ENV TZ=America/New_York
# Part of every build's name: a new toolchain means a new build reaches the board.
ENV AIRWATCH_TOOLCHAIN="esp32-3.3.13 nimble-2.6.0 gfx-1.13.0 busio-1.17.4 ssd1306-2.5.17 neopixel-1.15.5"
ENV ESP32_INDEX=https://espressif.github.io/arduino-esp32/package_esp32_index.json
RUN arduino-cli core update-index --additional-urls "$ESP32_INDEX" \
 && arduino-cli core install esp32:esp32@3.3.13 --additional-urls "$ESP32_INDEX" \
 && arduino-cli lib install --no-deps "Adafruit NeoPixel@1.15.5" "Adafruit GFX Library@1.13.0" \
                            "Adafruit BusIO@1.17.4" "Adafruit SSD1306@2.5.17" "NimBLE-Arduino@2.6.0" \
 && rm -rf /root/.arduino15/staging

# Runs as root: the toolchain above is installed under /root, your secrets.h
# is mounted as whoever owns it, and ./data/firmware is shared with the
# receiver. docker-compose.yml drops every capability but the two for files
# and forbids new privileges. Not read-only: it clones and compiles in /work.
WORKDIR /app
COPY builder.py ./
CMD ["python3", "-u", "builder.py"]
