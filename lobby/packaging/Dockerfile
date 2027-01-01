# The CvS2 lobby server in a container. Released as ghcr.io/dalves408/cvs2-lobby.
# Run (host networking, so the web UI sees who is really asking; see packaging/README.md):
#   docker run -d --name cvs2-lobby --network host -v /srv/cvs2-lobby:/data ghcr.io/dalves408/cvs2-lobby
# Build it yourself from the lobby folder:
#   docker build -f packaging/Dockerfile -t cvs2-lobby .
FROM debian:bookworm-slim AS build
RUN apt-get update && apt-get install -y --no-install-recommends cmake gcc libc6-dev make \
    && rm -rf /var/lib/apt/lists/*
WORKDIR /src
COPY CMakeLists.txt embed.cmake cvs2_lobby.c lobby_crypto.c lobby_web.c lobby_stats.c lobby_net.c lobby_usage.c lobby_bots.c lobby_update.c lobby_version.h lobby_tray_linux.c lobby_qr.c lcd_cvs2.c lcd_art.h webui.html chat_words.txt ./
COPY lcdserverhub/ lcdserverhub/
COPY packaging/cvs2-server.png packaging/
RUN cmake -S . -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build -j && strip build/cvs2_lobby

FROM debian:bookworm-slim
ARG VERSION=dev
# source: GitHub links the registry's package to the repository with it
LABEL org.opencontainers.image.title="CvS2 room server" \
      org.opencontainers.image.source="https://github.com/dalves408/CapVSnk2EO-XB" \
      org.opencontainers.image.description="The lobby room for the Capcom vs. SNK 2 EO recomp: a line where the winner stays, spectators, chat, and a web page to run it. No game code." \
      org.opencontainers.image.licenses="MIT" \
      org.opencontainers.image.version="${VERSION}"
# tzdata: the log's times in the TZ given to the container (Unraid passes its own)
# curl, ca-certificates: looking on GitHub for a newer version (lobby_update.c)
RUN apt-get update && apt-get install -y --no-install-recommends ca-certificates curl tzdata && rm -rf /var/lib/apt/lists/*
RUN useradd --system --uid 1000 --home-dir /data lobby && mkdir -p /data && chown lobby /data
COPY --from=build /src/build/cvs2_lobby /usr/local/bin/cvs2_lobby
COPY --chmod=755 packaging/docker-entrypoint.sh /usr/local/bin/docker-entrypoint.sh
VOLUME /data
# 7500: the game (TCP and UDP; let both in through the router for players outside). 7501: the web UI (never forward it).
EXPOSE 7500/tcp 7500/udp 7501/tcp
ENV CVS2_LOBBY_DATA=/data \
    CVS2_LOBBY_DOCKER=1 \
    CVS2_LOBBY_WEB_ACCESS=lan+tailscale
STOPSIGNAL SIGTERM
# as the owner of /data, never as root
ENTRYPOINT ["/usr/local/bin/docker-entrypoint.sh"]
