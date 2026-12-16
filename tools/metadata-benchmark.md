# Замеры каталога и очереди изображений

На Mac, Clang `-O2`, медиана восьми прогонов после прогрева. Для очереди
использовано 100 прогонов с 512 заданиями и 60 приоритетными путями.

| Операция | До | После |
|---|---:|---:|
| Разбор каталога PSVitaAlive, 1 646 записей | 21,527 мс | 17,134 мс |
| Разбор синтетического фида NeoVitaDB, 1 646 записей | 1,995 мс | 1,943 мс |
| Приоритизация очереди | 111 мкс | 38 мкс |

Контрольные суммы результатов каталога и фида совпали до и после.
Фид NeoVitaDB создан из записей PSVitaAlive для сравнения парсера.
Замеры отражают работу CPU на Mac, без сети и GPU. На Vita результат может отличаться.

Для повторения соберите `benchmark_metadata.cpp` из каталога `launcher`.
Передайте путь к каталогу JSON первым аргументом, к фиду NeoVitaDB — вторым
необязательным аргументом. Используется тот же SDL и набор библиотек, что в
`build_mac.sh`.

```sh
SDL="$PWD/../prototype/third_party/sdl2"
clang++ -std=c++17 -O2 -I"$SDL/include/SDL2" tools/benchmark_metadata.cpp \
  -o /tmp/benchmark_metadata $("$SDL/bin/sdl2-config" --static-libs) -framework OpenGL -lz
/tmp/benchmark_metadata /path/to/catalog.json
```

Исходный каталог: [PSVitaAlive](https://raw.githubusercontent.com/VegettoSan/PSVitaAlive/main/catalog.json).
SHA-256 использованного файла:
`54b5f0332569c6b2310ba5e3835c5ce4d3267fe73a7b8c8fcb395ecde8b3da05`.
