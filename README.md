This is a copy of https://github.com/ljessendk/CanFestival, and I optimzie it, to make it great again!


My purpose is:
 1. Make it work on linux (Using CMake, finished)
 2. Make it work on STM32 MCU based on CubeMX(finished)
 3. ...

## Build

CanFestival is built with CMake:

```sh
cmake -S . -B build
cmake --build build
```

On Windows, CMake builds the `canfestival_can_pcan_basic` driver using the
PEAK-System PCAN-Basic API. Install the PEAK driver and PCAN-Basic SDK first;
set `PCAN_BASIC_ROOT` if CMake cannot find the SDK automatically. It also
builds the `win32test` example. For example, with Visual Studio:

```sh
cmake -S . -B build -G "Visual Studio 18 2026" -A x64
cmake --build build --config Release
```

On other platforms, CMake builds the `canfestival_can_socket` driver
(SocketCAN) and the Linux DCF examples (`slave`, `master`). PCAN-Basic is
not required outside Windows. Use `-DBUILD_EXAMPLES=OFF` to skip examples.


