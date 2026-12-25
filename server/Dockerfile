FROM python:3.12-alpine
# Time zone data: times shown are US Eastern (AIRWATCH_TZ to change)
RUN apk add --no-cache tzdata
ENV TZ=America/New_York
WORKDIR /app
COPY *.py ./
COPY static ./static
EXPOSE 8077
# Runs as root on purpose: Docker creates the ./data bind mount owned by root,
# and a non-root user could not write uploads there without manual chown; the
# builder writes ./data/firmware as root too, and both must be able to write
# there. docker-compose.yml takes root's powers away instead: every capability
# dropped but the two for files (cap_drop / cap_add), no new privileges, and a
# read-only system with /data the only place it writes (nothing below writes
# into the image: no .pyc files either).
ENV PYTHONDONTWRITEBYTECODE=1
HEALTHCHECK --interval=60s --timeout=5s --start-period=20s \
  CMD wget -q -O /dev/null "http://127.0.0.1:${AIRWATCH_PORT:-8077}/healthz" || exit 1
CMD ["python3", "-u", "receiver.py"]
