# Qt6 UART API – PC ↔ FPGA serial link

[![Build](https://github.com/amine-belkacem/qt6-uart-fpga-api/actions/workflows/build.yml/badge.svg)](https://github.com/amine-belkacem/qt6-uart-fpga-api/actions/workflows/build.yml)

A small C++/Qt6 class (`FpgaUart`) that handles the serial link between a PC and a Basys3 FPGA board over UART.
It opens and configures the port, sends ASCII or raw bytes, and reports everything the FPGA sends back in both raw and hex form so the link is easy to debug.

## Project context

I wrote this during my Master 1 (M1 CSEC, Université de Lorraine, 2025–2026), as my part of a larger hardware project.
That project is covered by a confidentiality agreement, so with my supervisor's agreement I'm only publishing the piece I wrote myself: the PC-side communication API.
Nothing about the rest of the system (FPGA design, analog stage, application) is in this repository.

The job was to learn Qt6 from scratch and build an API that lets a PC application exchange data with the FPGA, in both directions, without dealing with serial port details. I worked on it alone.

## Why a dedicated API, and why keep the protocol simple?

I didn't want the future GUI to deal with `QSerialPort` settings, buffers and error codes directly. So I put all of the serial logic in one `QObject` class. The rest of the program only calls `connectPort()`, `sendAscii()` or `sendBytes()` and listens to Qt signals.

For the data format I looked at three options:

| Format | Good | Bad |
|---|---|---|
| Plain ASCII | Very easy to read and debug | Inefficient (several characters per value) |
| Raw binary | Fast, compact | Unreadable, easy to lose sync |
| Structured frame (STX / LEN / DATA / XOR checksum / ETX) | Sync and error detection | Much harder to decode on the FPGA side |

I actually wrote the full framed protocol first. I then dropped it (it is still in the code, commented out) because it made the FPGA receiver much more complicated at a stage where the goal was just to get bytes flowing reliably. I kept ASCII and raw bytes, plus a lighter `[TYPE][LEN][PAYLOAD]` format as the next step.

## Architecture

```
 main.cpp            console test program: pick a port, send test messages
     │
     ▼
 FpgaUart            the API (QObject): connect, send, receive, errors, debug logs
     │
     ▼
 QSerialPort         Qt6::SerialPort, real access to the COM port
     │  USB
     ▼
 Basys3 board        FTDI USB-UART bridge → Artix-7 FPGA (TX/RX on pins B18/A18)
```

| Layer | File(s) | Role |
|---|---|---|
| Test program | `src/main.cpp` | Creates the `FpgaUart` object, lets the user pick a COM port, sends test messages |
| API | `src/fpgauart.h`, `src/fpgauart.cpp` | Port setup, sending, asynchronous reception, error reporting, console debug logs |
| Qt serial layer | `QSerialPort` (Qt6::SerialPort) | Real access to the COM port |

The link is 8N1 at 9600 baud by default, which gives about 104 µs per bit and roughly 1.04 ms per character.

Main functions of the API:

| Function | What it does |
|---|---|
| `connectPort(name, baud)` | Opens a known port in 8N1, no flow control |
| `pickPortInteractif()` / `connectInteractive(baud)` | Lists the available COM ports in the console, lets the user pick one and connects |
| `isConnected()` / `disconnectPort()` | Checks or closes the connection |
| `sendAscii(text)` | Sends a string, 1 character = 1 byte |
| `sendBytes(data)` | Sends any byte array |
| `sendTypeLenPayload(type, payload)` | Sends a `[TYPE][LEN][PAYLOAD]` message (payload ≤ 255 bytes) |
| `onReadyRead()` | Slot called by Qt when bytes arrive, emits `bytesReceived` |
| `parseTypeLenPayload()` | Decodes `[TYPE][LEN][PAYLOAD]` messages from the receive buffer |
| `setupDebugConsoleSignals()` | Prints connection events, RX data (raw + hex) and errors to the console |

Every function has a short comment in the code (in French) saying what it takes in (E), what it returns (S) and what it is for (R).

Example:

```cpp
FpgaUart uart;
uart.setupDebugConsoleSignals();      // logs to the console

if (!uart.connectInteractive(9600))   // pick COM port + open it
    return 0;

uart.sendAscii("HELLO\n");            // 48 45 4C 4C 4F 0A on the wire
```

## Results

Test on the real board (Basys3 seen as `COM7 - USB Serial Port (FTDI)`):

![Console output](docs/images/console_rx_tx_result.png)

- `sendAscii("a")` wrote 1 byte and `sendAscii("HELLO\n")` wrote 6 bytes, as expected.
- The FPGA answered and the PC received `00` then `31 0a 0d` ("1\n\r"), so both directions work.

What was validated and what wasn't:

| Feature | Status |
|---|---|
| Opening the port (COM7, 9600 baud) | Validated on hardware |
| Interactive port selection and connection | Validated |
| ASCII and raw byte sending | Validated |
| Asynchronous reception with `readyRead` | Validated |
| Raw + hex debug logs | Validated |
| `[TYPE][LEN][PAYLOAD]` parser | Written, **not tested with the real FPGA** (not enabled in `onReadyRead()` yet) |

### Automated tests

I don't have the board anymore, so I turned my hardware test into a QTest program (`tests/tst_fpgauart.cpp`) that GitHub Actions runs on every push. It reuses the same inputs as on the Basys3: `"a"`, `"HELLO\n"`, the bytes `01 02 03`, the message `01 05 HELLO` and the `"OK"` reply. Each check prints `OK ...`, or `ECHEC ... : obtenu X, attendu Y` and the test fails.

| Test | What it checks |
|---|---|
| `sendWithoutPort` | Every send function returns -1 and emits the right error when no port is open |
| `connectPortInvalid` | A port that doesn't exist gives `false`, no `connected` signal, and an `Open failed` error |
| `xorChecksum` | `01^02^03 = 0x00`, `"HELLO" = 0x42` (checked by hand) |
| `parseTypeLenPayload` | One message, two messages glued together, a message cut in two, an empty payload |
| `loopbackWithVirtualPorts` | Two serial ports linked with `socat` replace the FPGA: the bytes sent by the API arrive intact, and an `"OK"` sent back comes out of `bytesReceived` |

The loopback test only runs where the two virtual ports exist (the Linux CI), it is skipped on Windows.
To reach the private parser and buffer, I added one line to the header: `friend class TestFpgaUart;`. Nothing else in the API changed.

The hardest part was the beginning: I sent data and nothing showed up on the PC. I couldn't tell if the problem came from my code or from the FPGA. To find out, I wrote a temporary blocking receive function (`waitForReadyRead` + `QElapsedTimer`) and watched the RX/TX LEDs on the board. Once I was sure the FPGA was answering, I removed that helper and went back to the asynchronous signal/slot version.

## Repository structure

```
qt6-uart-fpga-api/
├── src/
│   ├── CMakeLists.txt      # Qt6 Core + SerialPort, C++17
│   ├── main.cpp            # console test program
│   ├── fpgauart.h          # API declaration
│   └── fpgauart.cpp        # API implementation
├── tests/
│   ├── CMakeLists.txt      # builds the test program with Qt6::Test
│   └── tst_fpgauart.cpp    # self-checking QTest tests
├── docs/
│   └── images/             # console capture from the hardware test
├── .github/workflows/
│   └── build.yml           # CI: build + tests on Ubuntu
├── .gitignore
├── LICENSE
└── README.md
```

## How to run

You need Qt 6 with the **Qt Serial Port** module and CMake ≥ 3.16. I used Qt 6.10.1 with MinGW 64-bit.

**With Qt Creator:** open `src/CMakeLists.txt`, choose a Qt6 kit, then build and run.
The program asks for the port index on the keyboard. If Qt Creator doesn't accept the input, tick *Projects → Run → Run in terminal*.

**From a terminal:**

```bash
cmake -S src -B build -DCMAKE_PREFIX_PATH=C:/Qt/6.10.1/mingw_64
cmake --build build
./build/projet_clean
```

On Linux, Qt is usually found without `CMAKE_PREFIX_PATH`, and the port shows up as `/dev/ttyUSB0`.

**Run the tests:**

```bash
cmake -S tests -B build-tests -DCMAKE_PREFIX_PATH=C:/Qt/6.10.1/mingw_64
cmake --build build-tests
ctest --test-dir build-tests --output-on-failure
```

On Linux you can also run the loopback test, the same way as in `.github/workflows/build.yml`:

```bash
socat pty,raw,echo=0,link=/tmp/ttyV0 pty,raw,echo=0,link=/tmp/ttyV1 &
FPGAUART_PORT_A=/tmp/ttyV0 FPGAUART_PORT_B=/tmp/ttyV1 ctest --test-dir build-tests --output-on-failure
```

Expected output with the board plugged in:

```
Ports disponibles:
  [0] COM7 - USB Serial Port (FTDI)
Choisis l'index du port: 0
UART connected.
TX bytes a= 1  HELLO= 6
```

## Limitations and possible improvements

- The `[TYPE][LEN][PAYLOAD]` parser is not wired into `onReadyRead()` and was never tested against the FPGA. It also has no way to resync if one byte is lost.
- No checksum on the active formats, so a corrupted byte goes unnoticed. The framed protocol with XOR checksum is in the code but commented out.
- 9600 baud is slow. The API accepts other baud rates but I only tested 9600.
- It's a console program. The next step was plugging the class into a Qt GUI.
- No automatic reconnection if the cable is unplugged.
- The automated tests use virtual ports, not the real board. They check my code, not the FPGA side or real line timing.
- Things I'd add: timestamped logs that can be exported, and an automatic port scan.

## Author

**Mohamed Amine Belkacem**, engineering student in embedded and communicating electronic systems, Université de Lorraine.

- GitHub: [amine-belkacem](https://github.com/amine-belkacem)
- LinkedIn: [mohamed-amine-belkacem](https://www.linkedin.com/in/mohamed-amine-belkacem-262582391)
