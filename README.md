# Traffic Simulation

Приложение на C++17 и Qt 6 моделирует движение автомобилей и пешеходов на регулируемом перекрёстке. В графическом интерфейсе можно выбирать конфигурацию полос, настраивать интенсивность потоков, переключать статическое и адаптивное управление светофорами, наблюдать очереди и экспортировать показатели в CSV.

В состав проекта входит консольная программа `experiment_runner` для пакетных запусков модели и сохранения результатов в CSV.

## Сборка

Нужны компилятор C++17, CMake 3.16 или новее, Ninja и Qt 6 с компонентами Core, Gui и Widgets.

```bash
git clone https://github.com/egomalt/Traffic-Simulation.git
cd Traffic-Simulation
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

На Linux зависимости также можно получить через `nix-shell`, затем выполнить команды CMake выше.

## Запуск

```bash
./build/TrafficSimulation
```

Для пакетных запусков:

```bash
./build/experiment_runner
```

`experiment_runner` записывает CSV-файлы в текущий каталог.

Версию для сдачи подготовил Егор Мальцев.
