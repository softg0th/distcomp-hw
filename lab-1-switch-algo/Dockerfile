# Dockerfile

# Используем легковесный образ с Linux и компилятором
FROM alpine:latest AS builder

# Установка зависимостей: gcc, make, cmake
RUN apk add --no-cache gcc musl-dev cmake make libc-dev

# Рабочая директория в контейнере
WORKDIR /app

# Копируем исходный код
COPY . .

# Создаём директорию build и собираем проект
RUN mkdir -p build && \
    cd build && \
    cmake .. && \
    cmake --build . --target lab-1

# ———————————————————————————————————————
# Второй этап: минимальный образ с бинарём (опционально)
# Но мы хотим только извлечь бинарь, поэтому можно остановиться на builder
# ———————————————————————————————————————

# Экспорт: оставляем бинарь в /app/build/lab-1
# Мы его вытащим через docker cp
