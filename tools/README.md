# Host utilities

Russian version: [README_RU.md](README_RU.md).

The Python utilities in this directory were written by
[Petteri Aimonen](https://github.com/PetteriAimonen). They are included
unchanged from the `bootloader` directory of his OWON XDM2041 repository:

- Source: [PetteriAimonen/owon-xdm2041-info — bootloader](https://github.com/PetteriAimonen/owon-xdm2041-info/tree/main/bootloader)
- Upstream license: [CC0 1.0 Universal](https://github.com/PetteriAimonen/owon-xdm2041-info/blob/main/LICENSE)

| File | Purpose |
|---|---|
| `xdm2041_bootloader.py` | Upload an application image over UART |
| `xdm2041_load_calibration.py` | Upload a calibration image over UART |

Both utilities require `pyserial`. Usage is described in the main
[English](../README.md) and [Russian](../README_RU.md) documentation.
