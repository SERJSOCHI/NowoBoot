# Хост-утилиты

Английская версия: [README.md](README.md).

Python-утилиты в этом каталоге написаны
[Петтери Аймоненом (Petteri Aimonen)](https://github.com/PetteriAimonen). Они
включены без изменений из каталога `bootloader` его репозитория по внутреннему
устройству OWON XDM2041:

- Исходный код: [PetteriAimonen/owon-xdm2041-info — bootloader](https://github.com/PetteriAimonen/owon-xdm2041-info/tree/main/bootloader)
- Лицензия исходного репозитория: [CC0 1.0 Universal](https://github.com/PetteriAimonen/owon-xdm2041-info/blob/main/LICENSE)

| Файл | Назначение |
|---|---|
| `xdm2041_bootloader.py` | Загрузка образа приложения по UART |
| `xdm2041_load_calibration.py` | Загрузка образа калибровки по UART |

Для обеих утилит требуется `pyserial`. Порядок использования описан в основной
документации на [русском](../README_RU.md) и [английском](../README.md) языках.
