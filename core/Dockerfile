# syntax=docker/dockerfile:1
FROM eclipse-temurin:21-jdk AS build
RUN apt-get update && apt-get install -y --no-install-recommends gcc libc6-dev && rm -rf /var/lib/apt/lists/*
WORKDIR /src
COPY . .
RUN --mount=type=cache,target=/root/.gradle ./gradlew installDist publicationHelper --no-daemon

FROM eclipse-temurin:21-jre
RUN useradd --system --no-create-home --shell /usr/sbin/nologin app
RUN install -d -m 1777 /var/lib/knowledge/identity
COPY --from=build /src/build/install/knowledge-backend /opt/knowledge-backend
COPY --from=build /src/build/vault-exchange /usr/local/bin/vault-exchange
ENV VAULT_ROOT=/vault PORT=8080 ADMIN_HOST=0.0.0.0 ADMIN_PORT=8081 IDENTITY_DIR=/var/lib/knowledge/identity
VOLUME /var/lib/knowledge/identity
COPY --chmod=755 pair devices /usr/local/bin/
USER app
EXPOSE 8080
HEALTHCHECK --interval=10s --timeout=3s --start-period=30s CMD curl -kfsS "https://127.0.0.1:${PORT}/health" || exit 1
CMD ["/opt/knowledge-backend/bin/knowledge-backend"]
