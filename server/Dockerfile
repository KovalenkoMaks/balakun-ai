# Builds the server for the Home Assistant app. Keep io.hass.version equal to version in config.yaml.
FROM node:24-alpine

WORKDIR /app
COPY package.json package-lock.json ./
RUN npm ci --omit=dev
COPY src ./src
COPY prompts ./prompts

ENV NODE_ENV=production
CMD ["node", "src/main.ts"]

LABEL \
  io.hass.version="0.1.0" \
  io.hass.type="app" \
  io.hass.arch="aarch64|amd64"
