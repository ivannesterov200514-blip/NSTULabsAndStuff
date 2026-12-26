# TaskManager — HTTP API (практика 3)

Отдельный HTTP-сервис на C++17 для управления задачами. Web API принимает JSON,
проверяет авторизацию клиента и передаёт команды TCP-серверу второй практики
по бинарному протоколу TSK1. Сам Web API не хранит задачи и не читает файл состояния.

## Требования

- Linux, компилятор C++17 (например, GCC), CMake 3.16+, Git;
- интернет при первой настройке CMake для загрузки зависимостей;
- для автоматических тестов Python 3.8+ и пакеты из `tests/requirements.txt`;
- исходники второй практики должны находиться рядом: `../pr2`.

Используются cpp-httplib 0.18.3, nlohmann/json 3.11.3 и стандартная библиотека C++.
В тестах используются стандартный Python unittest, PyYAML и jsonschema.

## Сборка

Сначала соберите TCP-сервер. Команды выполняются из корня репозитория:

```bash
cd COMPLEXPRACS/pr2
cmake -S . -B build
cmake --build build --target server_app -j 4
cd ../pr3
```

Для сборки Web API и тестов:

```bash
python3 -m venv .venv
.venv/bin/python -m pip install -r tests/requirements.txt
cmake -S . -B build -DPython3_EXECUTABLE="$PWD/.venv/bin/python"
cmake --build build -j 4
```

На Ubuntu при отсутствии необходимых программ:

```bash
sudo apt install build-essential cmake git python3 python3-venv curl
```

Для сборки только сервера можно задать `-DBUILD_TESTING=OFF` при настройке CMake.
Если CMake уже настроен, после изменения C++ обычно достаточно
`cmake --build build -j 4`. При замене CMakeLists.txt CMake нужно перенастроить.

Результаты сборки: `pr2/build/server_app`, `pr3/build/web_api`, а при включённых тестах —
`pr3/build/test_web_units`.

## Запуск двух серверов

По умолчанию TCP-сервер работает на порту 8080, HTTP-сервер — на 8081.
Для локальной демонстрации оба лучше слушать только 127.0.0.1.

### 1. Подготовка токенов

В каталоге `COMPLEXPRACS/pr3`:

```bash
umask 077
cp -n examples/http_tokens.example.txt http_tokens.local.txt
cp -n examples/backend_tokens.example.txt backend_tokens.local.txt
```

Файлы-примеры содержат публичные учебные заглушки, НЕ реальные секреты.
Для запуска не только на localhost замените их разными случайными токенами
(например, полученными через `openssl rand -hex 32`), не добавляйте локальные
файлы токенов в Git. Каждый разрешённый токен занимает одну строку.
Пустые строки и комментарии с # игнорируются; пробелы по краям удаляются.
Список HTTP-токенов загружается один раз при запуске. Для изменения списка
требуется перезапуск Web API.

### 2. Терминал № 1: запуск TCP-сервера в защищённом режиме

Находясь в `COMPLEXPRACS/pr3`:

```bash
DEMO_DIR=$(mktemp -d)
../pr2/build/server_app --host 127.0.0.1 --port 8080 \
  --protected "$PWD/backend_tokens.local.txt" \
  --state-file "$DEMO_DIR/tasks.dat"
```

В демонстрации используется новый временный файл задач, поэтому существующие
данные второй практики не изменяются. В обычной работе можно передать
свой путь к постоянному файлу состояния.

### 3. Терминал № 2: запуск HTTP-сервера

Также из `COMPLEXPRACS/pr3`:

```bash
BACKEND_TOKEN="$(tail -n 1 backend_tokens.local.txt)" \
  ./build/web_api --host 127.0.0.1 --port 8081 \
  --backend 127.0.0.1:8080 --token-file http_tokens.local.txt
```

При правильном подключении сервер сообщит количество готовых TCP-соединений.
Web API использует служебный токен из переменной окружения BACKEND_TOKEN,
а не токен HTTP-клиента. Служебный токен не передаётся параметром командной строки.

Если TCP-сервер запущен с `--open`, Web API запускается без BACKEND_TOKEN:

```bash
env -u BACKEND_TOKEN ./build/web_api --host 127.0.0.1 --port 8081 \
  --backend 127.0.0.1:8080 --token-file http_tokens.local.txt
```

Не задавайте BACKEND_TOKEN при открытом режиме TCP-сервера: команда AUTH
в этом режиме не предусмотрена протоколом второй практики.

## Параметры запуска Web API

Каждый параметр задаётся как `--имя значение`.

| Параметр | По умолчанию | Назначение |
|---|---|---|
| `--host` | `0.0.0.0` | IPv4-адрес HTTP-сервера |
| `--port` | 8081 | HTTP-порт (1–65535) |
| `--token-file` | `http_tokens.txt` | Файл клиентских токенов |
| `--backend` | `127.0.0.1:8080` | Адрес TCP-сервера IPv4:порт |
| `--min-connections` | 2 | Минимальное число TCP-соединений (1–1024) |
| `--max-connections` | 8 | Максимальное число TCP-соединений (1–1024) |
| `--max-waiters` | 32 | Максимум ожидающих выдачи соединения (0–10000) |
| `--connect-timeout` | 5 | Тайм-аут подключения, секунды (1–300) |
| `--acquire-timeout` | 1000 | Время получения готового соединения, миллисекунды (1–300000) |
| `--read-timeout` | 5 | Тайм-аут чтения бинарного ответа, секунды (1–300) |
| `--write-timeout` | 5 | Тайм-аут отправки бинарного запроса, секунды (1–300) |
| `--response-timeout` | 5 | Совместимый параметр, задаёт одновременно read и write timeout |
| `--idle-timeout` | 30 | Максимальное время простоя, секунды (1–86400) |
| `--health-interval` | 10 | Интервал проверки PING, секунды (1–86400) |
| `--shutdown-timeout` | 5 | Срок ожидания активных TCP-операций при остановке, секунды (1–300) |
| `--max-request-body` | 1048576 | Максимум тела HTTP-запроса, байты (1–1048576) |
| `--log-level` | info | error, info или debug |

`BACKEND_TOKEN` — отдельная переменная окружения служебного токена.
В защищённом режиме она должна содержать корректный токен из файла TCP-сервера.
`--min-connections` не может превышать `--max-connections`.
Параметры тайм-аутов применяются в порядке аргументов: последующее значение
перезаписывает предыдущее. Например, `--response-timeout 5 --read-timeout 2`
означает 2 секунды на чтение и 5 на запись.
Уровень error выводит только запросы с HTTP-статусом >=400; info и debug
в текущей реализации выводят все HTTP-запросы.

## Маршруты

| Метод | Путь | Результат |
|---|---|---|
| GET | /health/live | 200, процесс работает |
| GET | /health/ready | 200, TCP готов; иначе 503 |
| POST | /api/v1/tasks | 201, создана задача, ID и Location |
| GET | /api/v1/tasks/{id} | 200, задача |
| GET | /api/v1/tasks | 200, страница списка |
| POST | /api/v1/tasks/claim | 200, следующая задача; 204, если очередь пуста |
| POST | /api/v1/tasks/{id}/complete | 200, завершённая задача |
| POST | /api/v1/tasks/{id}/fail | 200, задача с ошибкой |
| POST | /api/v1/tasks/{id}/cancel | 200, отменённая задача |
| GET | /api/v1/stats | 200, статистика |

GET-маршруты поддерживают HEAD без тела ответа. Известный маршрут с неверным
методом возвращает 405 и Allow. Для неизвестных маршрутов предусмотрен 404.
Завершающий слеш не нормализуется, поэтому обращайтесь по путям из таблицы.

Все маршруты /api/v1 защищены Bearer-авторизацией. Health-маршруты открыты.
Статусы задач: queued, running, completed, failed, cancelled.
CREATE принимает ровно type, payload, priority; тип до 64 символов,
приоритет — целое число 0–100. FAIL принимает ровно error (1–512 символов).
Для claim, complete и cancel тело отсутствует. ID задач — строка из цифр
в диапазоне uint64_t.

Формальное описание маршрутов, параметров и схем находится в
[openapi.yaml](openapi.yaml), его можно открыть в локальном Swagger Editor.
В запросах и ответах JSON используется UTF-8.

## Демонстрация через curl

В третьем терминале из pr3:

```bash
URL=http://127.0.0.1:8081
HTTP_TOKEN="$(tail -n 1 http_tokens.local.txt)"

# Health без авторизации
curl -i "$URL/health/live"
curl -i "$URL/health/ready"

# 401 без токена и с неверным токеном; 200 с правильным
curl -i "$URL/api/v1/stats"
curl -i -H 'Authorization: Bearer wrong' "$URL/api/v1/stats"
curl -i -H "Authorization: Bearer $HTTP_TOKEN" "$URL/api/v1/stats"

# Идентификатор запроса возвращается в заголовке
curl -i -H 'X-Request-ID: demo-123' "$URL/health/live"

# Создание двух задач, сохранение ID первой
ID=$(curl -fsS -X POST -H "Authorization: Bearer $HTTP_TOKEN" \
  -H 'Content-Type: application/json' \
  -d '{"type":"email","payload":"Письмо","priority":90}' "$URL/api/v1/tasks" \
  | python3 -c 'import json,sys; print(json.load(sys.stdin)["id"])')

ID2=$(curl -fsS -X POST -H "Authorization: Bearer $HTTP_TOKEN" \
  -H 'Content-Type: application/json' \
  -d '{"type":"backup","payload":"Копирование","priority":30}' "$URL/api/v1/tasks" \
  | python3 -c 'import json,sys; print(json.load(sys.stdin)["id"])')

# Получение по ID и пагинация
curl -i -H "Authorization: Bearer $HTTP_TOKEN" "$URL/api/v1/tasks/$ID"
curl -i -H "Authorization: Bearer $HTTP_TOKEN" "$URL/api/v1/tasks?status=queued&limit=1&offset=0"
curl -i -H "Authorization: Bearer $HTTP_TOKEN" "$URL/api/v1/tasks?status=queued&limit=1&offset=1"

# 409: завершаем задачу, которая ещё не выполняется
curl -i -X POST -H "Authorization: Bearer $HTTP_TOKEN" "$URL/api/v1/tasks/$ID/complete"

# Взять и завершить наиболее приоритетную задачу
curl -i -X POST -H "Authorization: Bearer $HTTP_TOKEN" "$URL/api/v1/tasks/claim"
curl -i -X POST -H "Authorization: Bearer $HTTP_TOKEN" "$URL/api/v1/tasks/$ID/complete"
curl -i -X POST -H "Authorization: Bearer $HTTP_TOKEN" "$URL/api/v1/tasks/claim"
curl -i -X POST -H "Authorization: Bearer $HTTP_TOKEN" \
  -H 'Content-Type: application/json; charset=utf-8' \
  -d '{"error":"Ошибка выполнения"}' "$URL/api/v1/tasks/$ID2/fail"

# 204: очередь закончилась
curl -i -X POST -H "Authorization: Bearer $HTTP_TOKEN" "$URL/api/v1/tasks/claim"

# 405 + Allow
curl -i -X DELETE -H "Authorization: Bearer $HTTP_TOKEN" "$URL/api/v1/tasks"
```

Для отмены создайте отдельную ожидающую задачу и отправьте
`POST /api/v1/tasks/<id>/cancel`.

Параллельная нагрузка (20 запросов, до 8 одновременно; только учебные токены):

```bash
export URL HTTP_TOKEN
seq 1 20 | xargs -P 8 -I {} sh -c 'curl -fsS -H "Authorization: Bearer $HTTP_TOKEN" -H "X-Request-ID: parallel-$1" "$URL/api/v1/stats"; echo' _ {}
```

Посмотрите журналы Web API: видны идентификаторы соединений, время ожидания
пула и результат обращения к TCP. Не должно создаваться по новому TCP-соединению
на каждый HTTP-запрос. После остановки TCP-сервера (Ctrl+C в терминале №1)
`/health/live` продолжает отвечать 200, `/health/ready` — 503 после обнаружения отказа,
а защищённый запрос — 503 при недоступности зависимости. Затем перезапустите
TCP-сервер с тем же адресом и файлом состояния; пул должен восстановиться
без перезапуска Web API.

## Ошибки

Пример:

```json
{
  "error": {
    "code": "task_not_found",
    "message": "Задача не найдена",
    "request_id": "demo-123",
    "details": null
  }
}
```

| Статус | Код | Причина |
|---:|---|---|
| 400 | invalid_json / bad_request | Некорректный JSON или HTTP |
| 401 | unauthorized | Нет правильного токена; WWW-Authenticate: Bearer |
| 404 | task_not_found / route_not_found | Нет задачи или маршрута |
| 405 | method_not_allowed | Неподдерживаемый метод; Allow |
| 409 | invalid_transition | Недопустимый переход состояния |
| 413 | payload_too_large | Лимит тела или бинарных данных |
| 415 | unsupported_media_type | Неверный Content-Type |
| 422 | validation_failed | Неправильные поля, ID или параметры |
| 500 | internal_error | Внутренняя ошибка |
| 502 | backend_protocol_error | Нарушение бинарного протокола |
| 503 | backend_unavailable | TCP-сервер недоступен или отказ служебной авторизации |
| 503 | backend_pool_exhausted | Исчерпано ожидание пула; Retry-After: 1 |
| 504 | backend_timeout | Тайм-аут TCP-операции |

У health/ready особое тело ответа 503: {"status":"not_ready"}.

## Автоматические тесты

Вручную запускать сервисы перед тестами не нужно. Каждый интеграционный тест
создаёт свои свободные порты, временный файл задач и разные клиентский/служебный
токены. Реальный TCP-сервер практики 2 запускается как отдельный процесс.

Из pr3:

```bash
ctest --test-dir build --output-on-failure
```

Отдельные наборы:

```bash
ctest --test-dir build -R web_units --output-on-failure
ctest --test-dir build -R openapi_contract --output-on-failure
ctest --test-dir build -R web_integration_real --output-on-failure
ctest --test-dir build -R web_integration_faults --output-on-failure
```

Можно запустить напрямую (используйте тот Python, в который установлены зависимости):

```bash
.venv/bin/python tests/test_contract.py
.venv/bin/python tests/test_integration.py --web build/web_api --tcp ../pr2/build/server_app --suite real
.venv/bin/python tests/test_integration.py --web build/web_api --suite fake
```

Если сервер второй практики собран не в ../pr2/build, при конфигурации
укажите `-DPR2_SERVER=/абсолютный/путь/server_app`.

| Набор | Проверки |
|---|---|
| web_units | X-Request-ID, ошибки, авторизация, конфигурация, статусы, формат времени, маппинг, пагинация |
| openapi_contract | Ссылки и схемы OpenAPI, примеры ответов, перечень маршрутов, защита, ограничения |
| web_integration_real | Все основные маршруты, авторизация, JSON, пагинация, параллельность, смена статусов, правильный/неправильный/отсутствующий служебный токен, отказ и восстановление реального TCP-сервера |
| web_integration_faults | Контролируемый TSK1-имитатор: предел пула, очередь и acquire timeout, HELLO/AUTH/PING, битые ответы, UTF-8, медленный ответ, отсутствие повтора CREATE, idle timeout, остановка при активном запросе |

Интеграционные тесты сверяют реальные JSON-ответы со схемами OpenAPI.
При падении выводятся диагностические сообщения. Для полной проверки сдачи
необходимо, чтобы все четыре группы CTest завершились успешно.

## Структура

- api/ — HTTP-маршруты и middleware;
- auth/ — авторизация HTTP-клиентов;
- backend/ — клиент TSK1;
- pool/ — пул и обслуживание соединений;
- mapping/ — преобразование моделей;
- config/ — параметры запуска;
- logs/ — журналирование;
- tests/ — модульные, контрактные и интеграционные тесты;
- examples/ — безопасные файлы-примеры токенов;
- main.cpp — настройка и запуск HTTP-сервера;
- CMakeLists.txt — сборка сервера и регистрация тестов;
- openapi.yaml — контракт API;
- ARCHITECTURE.md — устройство системы и ограничения.

## Остановка и ограничения

Ctrl+C или SIGTERM останавливает приём новых HTTP-подключений. Пул запрещает
новые выдачи, закрывает свободные соединения, ждёт занятые до shutdown timeout,
затем прерывает оставшиеся TCP-операции. Остановка всего процесса также
зависит от внутренних HTTP-операций cpp-httplib; для них установлены
сетевые тайм-ауты и конечный keep-alive.

API рассчитан на доверенную учебную сеть: TLS не настроен. LIST получает полный
список от TCP-сервера, поэтому размер бинарного сообщения ограничивает число
и объём задач. Нет автоматического повторения изменяющих команд после сбоя.
Подробнее в [ARCHITECTURE.md](ARCHITECTURE.md).
