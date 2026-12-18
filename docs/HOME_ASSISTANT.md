# Сервер у Home Assistant

Сервер працює на Raspberry Pi як застосунок Home Assistant (раніше їх називали доповненнями). Ключ Gemini і токен іграшки вводяться в налаштуваннях застосунку, у файлах їх немає.

Файли застосунку — це тека `server/`: `config.yaml` описує його для Home Assistant, `Dockerfile` — як зібрати.

## Перше встановлення

1. У Home Assistant встановіть і запустіть застосунок **Samba share**, задайте йому пароль.
2. На Mac у Finder натисніть Cmd+K, введіть `smb://homeassistant.local` і відкрийте спільну теку для локальних застосунків (`local_apps`, у старих версіях `addons`).
3. Скопіюйте туди теку `server` під назвою `balakun`, **без** `.env`, `node_modules`, `test` і `tools`:
   ```
   rsync -a --exclude .env --exclude node_modules --exclude test --exclude tools server/ /Volumes/<тека>/balakun/
   ```
4. У Home Assistant: **Налаштування → Застосунки → Магазин застосунків → ⋮ → Перевірити оновлення**. Унизу з'явиться розділ **Локальні застосунки** з Balakun.
5. Встановіть Balakun. На вкладці **Конфігурація** заповніть `gemini_api_key` і `device_token` (той самий, що в прошивці), збережіть і запустіть.
6. На вкладці **Журнал** має з'явитися `listening on port 8787`.
7. У прошивці в `firmware/main/server_secrets.h` залиште `SERVER_HOST "homeassistant"` і вкажіть той самий токен.

## Оновлення

Скопіюйте файли ще раз (крок 3), підніміть `version` у `config.yaml` і `io.hass.version` у `Dockerfile`, потім у Home Assistant натисніть **Перевірити оновлення** й оновіть застосунок.

## Адреса Pi

Іграшка знаходить Pi за ім'ям `homeassistant.local` (mDNS), тому IP-адресу ніде вказувати не треба. Якщо сервер зникає на 15 секунд, іграшка шукає його знову: так вона переживе зміну адреси Pi.

## Доступ через SSH

На Pi встановлено застосунок **Advanced SSH & Web Terminal** (або **Terminal & SSH**), вхід `root@homeassistant.local` за ключем. Через нього можна скопіювати файли без Samba і керувати застосунком: `ha apps info local_balakun`, `ha apps logs local_balakun`, `ha apps rebuild local_balakun`.
