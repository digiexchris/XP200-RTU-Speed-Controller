# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## What this is

Zephyr RTOS (v4.5.1, C++20) firmware for a panel that controls an XP200 AC servo drive, used as a spindle in speed mode, over Modbus RTU (RS-485). The controller is the Modbus client; the drive is the server.

Required inputs:

- rotary encoder: changes speed, as 0-100% of the drive's highest speed (Pr075)
- 3-position switch: Fwd / Off / Rev
- latching e-stop button: **pressing it must always result in a stop command reaching the drive**
- jog forward and jog reverse buttons
- alarm clear button
- hold button (momentary): each press turns position hold on or off. On: brake to a stop, then hold the position. Off: brake to a stop, then disable the drive so the spindle turns freely

- previous and next gear buttons (optional)

Required output: an I2C display showing the drive's state (alarm, fwd, rev, stopped) and rpm. Chris has a small OLED, probably an SSD1306 (to be confirmed).

The display must stay optional: a missing or broken one must never stop the program. Chris also wants a web page over Wi-Fi, for configuration only, see [Web version](#web-version). This is primarily a piece of hardware that someone operates.

The encoder's push switch (`EncSwitch`) exists, but Chris hasn't decided what it does; ignore it for now.

`XP200-english-manual.pdf` is the authority on drive behaviour. Chapter 9 (PDF pages 86-97; PDF page = printed page + 7) covers communication, chapter 5 the parameters. Use `pdftotext -layout`; some passages are full-width characters that plain `grep` misses.

## Working in the dev container

Chris runs Claude inside the dev container (`.devcontainer/`), so that it can't reach the rest of the machine. `.git`, `.devcontainer`, `.vscode` and `.claude` are mounted read-only there, and most root privileges are removed. Failures from this are intended: don't look for workarounds. Leave changes uncommitted; Chris reviews, commits and pushes from outside.

## How Chris wants the code written

- **Test-driven development is required.** For every change in behaviour, write the test first and see it fail for the right reason, then write the least code that passes it, then tidy up. No untested behaviour. Code that doesn't depend on a device is tested on `native_sim`, in `tests/<area>/`.
- **Names**: classes, functions and methods `CamelCase`; member variables `myName`; parameters `aName`, `anItem`, `someItems`; local variables `camelCase` with no prefix.
- **Member variables are ordered for the least padding**, largest first.
- **MIT licence.** New files start with `SPDX-License-Identifier: MIT`.
- **MISRA C++:2023.** It is written for C++17, so our own code stays within C++17; the firmware builds as C++20 only because Zephyr's macros need it. Avoid dynamic memory, use fixed-width types and explicit conversions. Zephyr's macros are accepted deviations.
- `scripts/analyse.sh` checks the code that doesn't need Zephyr (`src/machine/`, `src/control/`, `src/panel/panel.cpp`, `src/display/screen.cpp`, and `src/service/` except `port`, `station`, `console`, `drivetask` and `flashstore`) with clang-tidy (`.clang-tidy` enforces the names and the padding) and cppcheck. Neither checks MISRA.
- `scripts/misra.sh` checks the same code against MISRA C++:2023 with CodeQL (about 15 s). It can't check Dir 0.3.2 (function preconditions), and leaves 5.13.7, 19.0.1 and 19.1.2 to the compiler. CodeQL's licence covers open-source codebases only. Keep it at 0 findings. The overflow rule doesn't follow `std::clamp` or the result of a multiplication; comparisons with literal constants satisfy it, but it doesn't know the value of a `static constexpr` member, so repeat it as a literal with a `static_assert`. Write `Message message;` rather than `Message message{};` for structs whose members all have defaults: the braces cause false reports for 5.13.4.
- **`scripts/misrazephyr.py`** checks all of our code against MISRA, including what needs Zephyr (about 40 s). It takes the compile settings from `native_sim` builds of the web version and of the tests for the encoder, Wi-Fi and upgrades, which `native_sim` itself lacks; it only generates their headers. It compiles the files one after another on purpose: in parallel, the findings vary. Keep it at 0 findings. `scripts/misrazephyr.toml` lists the exceptions: what Zephyr's macros expand to, what its functions prescribe, a few choices of our own, and CodeQL's mistakes. Fix our own code rather than adding one; Chris wants Zephyr itself left alone. An exception is for certain rules on certain lines, and one that isn't needed any more is an error. Tests: `tests/misra/`.
- CodeQL's own markers (`// codeql::misra_deviation_begin(...)` around code) also work, but need a line before and after each use of a macro, and an XML file with the rules. Around the includes they do nothing, because the findings are where a macro is used.

## TODO

1. The redesign that Chris agreed on (state machine, drive thread, parameter saving, console, configuration-only page): **done and tested**, on `native_sim`, on the emulated ESP32-S3 (Modbus link) and in a browser. **No board's firmware has been compiled since**, so those in `build/` are out of date.
2. **Next: try it on the hardware**, first with the drive disconnected. Nothing has run on a board or a real drive yet.
3. **The web version builds for the Waveshare board**, but hasn't run on one. In QEMU, MCUboot accepts it, refuses a damaged copy, and starts it. Wi-Fi hangs there, because QEMU has no radio, but the control and drive threads run: an enabled drive is disabled 1.6 s after power-up. The image has Espressif's libraries for all chips, because Zephyr's Wi-Fi driver checks for all of them.

## Agreed design

- Phase 1 assumes the drive is already set up as `README.md` lists. Keep that list up to date.
- **Board**: ESP32-S3 (`esp32s3_devkitc/esp32s3/procpu`), chosen by Chris over the Pico because it can run in QEMU as `esp32s3_devkitc/esp32s3/procpu/qemu`. That needs Espressif's QEMU fork (`ESPRESSIF_QEMU_PATH`). It emulates the CPU, UART, flash and timers, but **not GPIO inputs, I2C, SPI or the pulse counter**, so the buttons, encoder and display can't be tested there. Twister can't run it as a simulator yet; use `west build -t run`. See `boards/espressif/common/qemu.rst` in Zephyr.
- **Target against current state** (Chris's design). The panel says what the operator wants, `Machine` decides what the drive should be doing (`Target`), and `Drive` works until the drive has confirmed that. They share only the latest `Target` and `DriveStatus`: no queues, so nothing goes stale. Things that happen once (alarm clear, lost connections) are counted as totals. `Machine` never sees messages or retries.
- **Threads**: the control thread (every 10 ms) reads the pins and runs `Machine`, and never waits for the drive. The drive's thread (`DriveTask`) is the only one that uses Modbus. The display, console and web page have lower-priority threads.
- **`Drive` sends at most one message per step.** Disabling goes first; other writes take turns with status reads. It resends what isn't confirmed and never gives up on a stop. Without a new target for 200 ms it disables the drive. After any failure it ignores "enabled" until it has seen a target with the drive disabled.
- **Pins** (agreed by Chris, who wants the JTAG pins kept free: GPIO 39-42, and 19/20 for the USB JTAG): encoder A/B 1/2, e-stop 4, Fwd/Rev 5/6, jog fwd/rev 7/15, hold 14, alarm clear 21, RS-485 direction/TX/RX 16/17/18, display SDA/SCL 8/9. Previous/next gear 10/11; 12 and 13 are free. Zephyr's board file puts `spi3` on 40, 41, 14 and 21, so the overlay disables it.
- **Contacts** connect the pin to ground, with the internal pull-up. Both selector contacts closed is a wiring fault (`SelectorPosition::Unknown`): the drive is disabled until the switch is at Off. Pressing the e-stop counts on the first reading; everything else has to be steady for 20 ms, and the e-stop's release for 50 ms. A pin that can't be read counts as e-stop pressed.
- **Encoder**: an EC11, used at 3.3 V. Counted in hardware by the pulse counter (`pcnt`), 2 counts per click (1 for the EC11 variants with twice as many clicks as pulses, set in the overlay). One click is 1% of Pr075, which the controller reads from the drive; the selection starts at 0%.
- **Gears**: a fixed reduction and up to 8 gears, stored in the controller. They only change the speeds that are shown, never what is sent to the drive.
- **Modbus**: 19200 baud, 8E1, unit 1, 100 ms timeout. Read status with FC04 from `0x0000`; a good reply means connected. A failed message always takes the full 100 ms, so that a late reply can't be taken for the answer to the next one; without that, a drive that needs 20 ms to respond was lost for good after one late reply. Three failures in a row count as disconnected; one doesn't, because that stops the spindle.
- **Start and stop with Pr098** (1 = enabled, 0 = follows the SON input), written with FC06. Don't use `0x42`: the manual doesn't say whether it can stop a drive that has Pr098=1. Pr098=0 only stops the drive if SON is off; the e-stop wiring below ensures that. Write Pr098=0 first thing at boot. Never send `0x41` (save) while Pr098 is 1.
- **Normal stop**: speed 0 with the drive still enabled, so it brakes; disable once stopped, or after a time limit.
- **E-stop: the drive is disabled and the motor coasts** (Pr136=0 and Pr164=0). The button has two normally-closed contacts:
  - One goes to drive input DI1 with Pr100=-15 (EMG, inverted), so pressing it or a broken wire stops the motor without the controller. This also removes DI1's default SON function; an unassigned SON is off unless forced by Pr120-Pr124.
  - The other goes to the controller, which writes Pr098=0 first, then Pr137=0, and repeats until confirmed.
- **Every fault stops the motor and lasts until its reset condition is met. Nothing restarts by itself.** Lost connection: once it is back, the switch at Off. E-stop, drive alarm, mismatch, refused commands and a silent console: the switch at Off, then alarm clear. That does nothing before the drive has confirmed that it is disabled. After power-up only the switch must be at Off. `Advice` says what to do next, `GetDetail` which alarm or parameter it is.
- **Lost connection**: three messages in a row without a usable reply. **Refused**: the drive answers, but refuses the same command three times.
- **Mismatch** (Chris's decision: a fault, not a silent correction): Pr098 and Pr137 are read back in turn. If one differs from what the drive had confirmed, the drive is disabled as with an e-stop. A write that wasn't confirmed is no mismatch: it is sent again. Pr121 isn't read back. The actual speed isn't compared with the requested one: Chris doesn't want that.
- **Locks live only in `Machine`**: setup (one minute, renewed by use), synchronizing, failed, restart needed, manual and raw. The e-stop always works. After any of them the switch must be seen at Off.
- **Manual mode is for the USB console only.** `manual on` gives it the controls through `Machine`; `manual raw` stops `Drive`'s own messages. It ends by the e-stop or, except in raw mode, any fault. Without typing it ends after 30 s with the motor on, as a fault, or 5 minutes with it off: a pulled USB cable can't be noticed in another way on every board.
- **Saving parameters**: the changes go in one piece from the page or console through `Machine` (is it allowed?) to `Drive`, which writes only what differs, reads it back, and stores it with `0x41`. `Station` keeps them in flash (`ChangeStore`) as pending until that is done, so it goes on after a power failure; only the changes, not all parameters, or it would undo what someone changes on the front panel. After three tries: `SyncFailed`, with the choice to try again, undo or keep the drive's values. The page's columns are Config and Drive, as Chris wants.
- **Noticing the drive's restart**: when the new parameters need one, `Drive` changes Pr153 (hysteresis of NEAR, only used for position control) without storing it. When the stored value is back, the drive has restarted. Chris didn't want a parameter that has to do with speed for this. The motor stays off until then. The page and console show the stored value of Pr153, not the marker.
- **Hold** uses the drive's zero speed clamp (ZCLAMP), which fixes the position "at the moment the function is turned on". So it is requested only once the motor has stopped (`Target::myIsPositionHeld`): write Pr121=`00100` then, and `00000` otherwise. Never leave it on permanently.
- **Jog** works only with the switch at Off, while a jog button is held. Its speed is a percentage of the selected speed, 10% by default. Turning the encoder while jogging changes the percentage, up to 100%, not the selected speed.
- **Alarm clear** is function code `0x43`, which Zephyr's client doesn't support. Use the public `modbus_raw_backend_txn()` (needs `CONFIG_MODBUS_RAW_ADU=y`) for this command only. Zephyr still does the CRC, timing, RS-485 direction and timeout, but returns success for any well-formed reply: we must check the unit ID and function code (`0xC3` is a refusal). The reply has no data, so its length is 0.
- **Status takes two reads**, because the drive allows 8 values per read: speed at `0x0000` (1 value) and alarm code at `0x001A` (read 2 values, so a late reply to one can't pass as the other). Don't use the finer speed at `0x001B`: in 0.1 r/min, 3500 doesn't fit in 16 signed bits.
- **The display never holds up control.** It gets its own lower-priority thread, which draws from a copy of the state that the control thread publishes. A missing or stuck display must not delay a stop. It is started by its own thread (`zephyr,deferred-init`), so it can be connected after power-up; Zephyr's driver can't restart one that lost its power, so that takes a reset of the controller.

To test on the real drive:

- whether releasing the e-stop restarts the motor if Pr098 is still 1 (controller dead)
- whether a value of Pr153 that wasn't stored is gone after the drive restarts, and whether the drive accepts writes to it in speed mode
- how long the drive needs to store its parameters, and whether it replies meanwhile: `Drive` sends nothing for 5 s
- whether the drive itself ever changes Pr098 or Pr137, for instance on an alarm or an e-stop, or changes the speed it was sent: each would show as a mismatch
- whether Pr121 takes effect at once over Modbus, and whether `00100` is sent as decimal 100
- what the drive does if the RS-485 cable fails while running: the manual describes no timeout, so it probably keeps running until the e-stop is pressed

## Web version

Chris dropped the SD card: all configuration goes through the web page. The normal firmware has no Wi-Fi and no bootloader; `scripts/buildweb.sh` builds the version with the page.

- **The page is for configuration and looking only** (Chris's decision, for safety): it can't run the motor. Gears can be changed at any time, everything else that matters needs the switch at Off.
- **`Port` passes requests to the control thread and messages to the drive's thread.** `Permit` decides which messages someone may send by hand; `src/control/settings.cpp` lists the parameters and values that are refused because the e-stop, start and stop or the connection depend on them. `tests/page/test_parameters.py` checks that `web/parameters.json` agrees with it.
- **Passwords**: the whole page needs one. The default is `xp200-panel`, for the page and the panel's own network. Until the page's is changed, one can only look. Five wrong tries lead to a wait. The login returns a random key for the header `X-Key`; everything except the page itself is a POST. Passwords are stored unencrypted. `web reset` on the console restores the defaults.
- **Wi-Fi**: joins the stored network, or is an access point (`XP200-panel`, 192.168.4.1) if there is none or it can't be joined within 20 s. Once nobody has joined the access point or used the page for 5 minutes, it tries the stored network again (`NetworkPlan`).
- **List of networks**: the chip can't search while it is an access point (`CONFIG_ESP32_WIFI_AP_STA_MODE` is off, as it needs a second interface), so it searches at power-up and before each time that it becomes one. The page shows that list, and has a text field for hidden networks.
- **The panel's address** (Chris's choice): the display shows it while alarm clear and both jog buttons are held. Alarm clear blocks jogging until both jog buttons are released, so that the motor can't turn if they aren't pressed or released at the same time. The command `status` shows the network, the contacts and the drive.
- **Wi-Fi can't hold up control.** The web thread starts the chip (`zephyr,deferred-init`), after it has passed on the stored gears. Zephyr only sets up an interface at boot, so `SetUpInterface` in `network.cpp` does the same later, and switches on the `.local` name. Zephyr's binding for the ESP32's Wi-Fi silently ignores `zephyr,deferred-init`; `dts/bindings/deferred-wifi.yaml` declares it, and the build stops if it is missing. The library's own thread has priority 5: below control (3) and the drive (2), but above the display (10) and console (14), which would stop if it hangs.
- **Upgrades**: MCUboot, **without signatures** (Chris's decision: it is an open project, and anyone should be able to install their own firmware). MCUboot only checks the hash; the page refuses firmware for another board, by the board name inside the file. New firmware is only kept after someone has logged in; otherwise the old one returns at the next restart.
- **Files**: `web/` has the page, the parameter list and the build settings. `scripts/buildpage.py` joins the page into one file.
- **Random numbers**: the login keys need the chip's own generator. If a board doesn't enable it (`trng0` on an ESP32), Zephyr silently takes its test generator, so `src/web/web.cmake` stops the build.
- **Trying it in QEMU**: a flash image of 16 MB with MCUboot at `0x0` and the firmware at `0x20000`. Don't give QEMU PSRAM (`-m 8M`): it then misreads flash addresses that contain `9F`, and MCUboot refuses good firmware.
- To measure on the hardware: whether Wi-Fi ever delays the control thread. The page and `drive status` show the longest pass.

## Adding a board

Chris expects a new board to need only a board definition and an overlay, no C++: that is what Zephyr is for. Keep board differences in the devicetree and Kconfig. The project's own boards are found through `BOARD_ROOT`, set in `CMakeLists.txt`; sysbuild doesn't read that, so `scripts/buildweb.sh` passes it too.

## Waveshare ESP32-S3-RS485-CAN

`boards/waveshare/esp32s3_rs485_can/` defines the board (`esp32s3_rs485_can/esp32s3/procpu`), and `boards/esp32s3_rs485_can_procpu.overlay` the panel's pins, agreed by Chris. The normal firmware builds for it without warnings, but **hasn't been tried on one**.

- Same chip as the DevKitC. RS-485 is on board and isolated (SP3485EN: TX 17, RX 18, direction 21, high to send).
- Pins that differ from the DevKitC: encoder 8/9, jog reverse 44 (marked RXD), alarm clear 3, display 1/2 (the small plug with 3.3 V and ground). Gear buttons 10/11. Free: 12, 13, and 43, but the chip sends messages on that one while it boots.
- The log goes to the USB-C port. With no computer connected, Zephyr's driver gives up after 50 ms, and only the log thread waits.
- It has no terminal for the drive's RS-485 ground. To test: whether the link is reliable without it while the motor runs.

## LilyGO T-CAN485 (kept as an option)

`boards/lilygo/t_can485/` defines it (`t_can485/esp32/procpu`): an ESP32 with an RS-485 transceiver that switches direction by itself (MAX13487E: TX 22, RX 21). GPIO 16, 17 and 19 must be high for it to work; GPIO hogs do that at boot. The devicetree is checked, but nothing has been built for it or tried on one.

**There is no panel overlay yet, so the firmware doesn't build for it.** The header has only GPIO 5, 12, 18, 25, 32, 33, 34 and 35, and the panel needs 11 pins. 34 and 35 have no pull-ups; 12 is a JTAG pin and must be low at boot. Proposed, not yet agreed: the selector and the four buttons as two resistor ladders on 34 and 35 (analogue inputs), e-stop 25, encoder 18/5, display 32/33. That needs new code in `src/panel/`. Don't put the buttons on an I2C expander on the display's bus: a stuck display would hold up control.

## ESP32-DevKitC and Raspberry Pi Pico

Chris wants people to have a choice of chip, so these two were brought back with new overlays: `esp32_devkitc_procpu.overlay`, and `rpi_pico.overlay` with `rpi_pico.conf`. Both configure without errors and use no pin twice, but **neither has been compiled or tried yet** (the Pico's storage partition, 16 KB at the end of its flash, not even configured), and Chris hasn't confirmed the pins. The normal firmware only: no web version.

- **ESP32**: encoder 32/33 (`pcnt`), e-stop 25, Fwd/Rev 26/27, jog 18/19, hold 23, alarm clear 5, RS-485 direction/TX/RX 4/17/16 (`uart2`), display 21/22. That is every suitable pin; gear buttons would need 34/35 with external pull-ups. WROOM modules only, because WROVER uses 16/17. JTAG (12-15) stays free, so `spi2` and `spi3` are off. Flash at `0x1000`, not `0x0`.
- **Pico**: encoder 6/7, Fwd/Rev 8/9, hold 10, jog 12/11, alarm clear 13, e-stop 14, gears 16/17, display 20/21, RS-485 direction/TX/RX 3/4/5 (`uart1`). `spi0` is off. The console is on USB through Zephyr's snippet `cdc-acm-console`, which the preset adds; without it, it is on GP 0/1. The snippet uses Zephyr's own USB vendor ID, which is for development only.
- **Encoder on the Pico**: Zephyr has no counter driver for the RP2040, so it uses `gpio-qdec`, which reports movements through the input subsystem. `GpioPanel` picks that or the sensor API by the `compatible` of the node that `encoder` points to, so it works on any chip. `tests/encoder/` covers it with the real driver on emulated pins.

## Known faults in the board overlays

`qemu_cortex_m3` and `arm/` date from before the redesign and no longer build: `qemu_cortex_m3` lacks the `zephyr,user` node that lists the panel's pins, and Zephyr doesn't use `arm/` at all.

## Drive connectors

From the manual, PDF pages 12, 14, 17, 18 and 86. `docs/wiring.svg` draws it; its text and lines are edited by hand.

- CN1 is two RJ45 sockets: 4 = A, 5 = B, 7 and 8 = ground. The table on page 18 only lists 8. The purpose of the second socket isn't explained.
- CN2 has 44 pins: 11 = COM+ (12-24 V DC, supplied from outside), 9 = DI1. An input is on when its pin is connected to 0 V.

## Drive protocol facts

- Parameter `PrNNN` is at Modbus address NNN in decimal (Pr137 = `0x0089`). Read with FC03 (max 8 per request), write with FC06 or FC16 (max 10).
- Speed is Pr137, signed r/min; negative is reverse. Needs Pr004=1 (speed mode; needs a drive power cycle) and Pr025=1 (internal speeds). Pr075 caps speed (default 3500).
- XP200-specific function codes, each with exception code `FC | 0x80`:
  - `0x41` save parameters to EEPROM, no data; wait at least 5 s afterwards
  - `0x42` enable (`0x55`) or disable (`0xAA`), 1 data byte, echoed on success
  - `0x43` clear alarm, no data
- Zephyr's `modbus_register_user_fc()` is for servers and doesn't help here.

## Architecture

- `src/machine/`: the state machine. No Zephyr in it. `Machine::Decide` takes the inputs, the drive's status and the elapsed time, and returns the `Target`. `Config` holds all limits and defaults; an invalid one is replaced by the defaults (`IsValid`).
- `src/control/`: `Drive` makes the drive follow the `Target` and saves parameters. It reaches it only through the abstract `DriveProtocol`, one message per call, so it has no Zephyr in it either. `settings` and `permit` say what may be written.
- `src/modbus/`: `ModbusProtocol` implements `DriveProtocol` with Zephyr's Modbus client. Its calls block for up to the 100 ms timeout.
- `src/panel/`: `GpioPanel` reads the pins and encoder that the devicetree's `zephyr,user` node lists; `Panel` debounces them and turns them into `Inputs`, without Zephyr.
- `src/display/`: `Compose` decides what the screen says, without Zephyr; `DisplayTask` draws it from its own low-priority thread. `Publish` never waits.
- `src/service/`: `Station` is what the control thread runs: panel, `Machine`, gears and the record of new parameters. `DriveTask` runs `Drive` in its own thread. `Port` passes requests, messages and states between threads (`Mailbox`). `FlashStore` implements `ChangeStore`; all boards need a `storage_partition` for it. `Commands` and `Saving` are shared by the console and the page. `Site` answers the page's requests, `Session` and `Preferences` handle passwords and settings. Only `Port`, `Station`, `Console`, `DriveTask` and `FlashStore` need Zephyr.
- `src/web/`: Zephyr's side of the web version: server, Wi-Fi, log, stored preferences and upgrades. `WebTask` runs it from a low-priority thread.
- `src/main.cpp`: the main thread is the control thread.
- `tests/machine/`, `tests/control/` (with the fake `DriveProtocol` in `tests/common/`), `tests/panel/` (fake GPIO controller and encoder), `tests/encoder/` (an encoder on emulated pins), `tests/display/` (fake display; prints the screen to the log), and `tests/modbus/` (a simulated drive on Zephyr's Modbus server, joined to the client by two emulated UARTs; also checks the exact bytes, and the whole system together). `tests/service/`, `tests/station/`, `tests/storage/`, `tests/web/`, `tests/network/` and `tests/upgrade/` cover the newer parts. `tests/firmware/` runs the whole firmware on `native_sim` against the simulated drive, through its console. `tests/qemu/`, `tests/simulator/`, `tests/page/`, `tests/misra/`, `tests/buildweb/` and `tests/firmware/` aren't run by twister, see Build.

The serial port comes from the devicetree `zephyr,modbus-serial` chosen node, set per board in `boards/*.overlay`.

## Build

**Don't start builds (firmware or container) unless Chris asks**, except the tests, which are part of working test-driven. `native_sim` and both ESP32-S3 boards build; `esp32_devkitc` and `rpi_pico` have only been configured. Don't build the normal firmware with `--sysbuild`: it adds MCUboot, which only the web version uses.

The dev container image has the toolchain, Zephyr and Python packages, all pinned. To upgrade Zephyr, change `west.yml` together with the pins listed at the top of `.devcontainer/Dockerfile`, then rebuild the container.

Zephyr is in the image at `/workspaces/zephyr`, not in this repo; `west` finds it through `ZEPHYR_BASE`. Changing `west.yml` has no effect until the image is rebuilt. VS Code's user setting `dev.containers.stateVolume.enabled` (or `chat.agentHost.devContainer.stateVolume.enabled`) mounts a volume over all of `/workspaces`, which Docker fills only once: with it on, a rebuild doesn't update Zephyr and its modules. Keep it off.

```sh
west twister -T tests -p native_sim                      # all tests; needs natsort in the image
west build -p always -b native_sim tests/machine -t run  # one test app, without twister
west build -p always -b esp32s3_devkitc/esp32s3/procpu/qemu tests/control -t run  # on the emulated ESP32-S3; not tests/modbus, use scripts/qemutest.py
scripts/misrazephyr.py                                   # MISRA for all of our code; scripts/misra.sh is the quick part
scripts/analyse.sh                                       # needs clang-tidy and cppcheck in the image
west build -p auto -b esp32s3_devkitc/esp32s3/procpu -d build/esp32s3   # or native_sim, in build/native_sim
cmake --preset waveshare && cmake --build --preset waveshare   # the same with a preset, as VS Code does
scripts/qemutest.py                                      # Modbus tests on the emulated ESP32-S3, about 45 s
scripts/qemutest.py --firmware                           # the firmware there instead, until Ctrl-C
pytest -p no:cacheprovider tests/simulator tests/page tests/misra tests/buildweb    # tests of the simulated drive, the web page and the scripts
pytest -p no:cacheprovider tests/firmware                # the whole firmware, about 90 s; builds in build/firmwaretest
scripts/buildweb.sh                                      # the web page on this computer, http://localhost:8080; add a board for the real one
west build -t pristine                               # clean
clang-format -i <file>                               # style is in .clang-format
```

The container has no USB access, so flash from outside it: `esptool --chip esp32s3 write-flash 0x0 build/esp32s3/zephyr/zephyr.bin`.

- `native_sim` talks Modbus over a pseudo-terminal and prints its name at startup (`uart2 connected to pseudotty: /dev/pts/N`). Connect the simulated drive to it with `scripts/drivesimulator.py --serial /dev/pts/N`. `socat.sh` no longer works for this: Linux pseudo-terminals refuse even parity.
- **The page can't be seen with QEMU**: it doesn't emulate Wi-Fi, and Zephyr has no driver for its emulated Ethernet. Use `scripts/buildweb.sh`, whose `native_sim` build uses the computer's own network.
- `tests/page/test_browser.py` needs Playwright and Chrome, which the image doesn't have, so it is skipped there.
- **`scripts/drivesimulator.py`** is a simulated XP200 with a motor, in plain Python. Writing to its test addresses (from `0xF000`) sets an alarm, or makes it ignore, refuse, corrupt or delay the next messages, respond more slowly, or restart. It can't notice a wrong baud rate or parity, or a fault in the RS-485 direction: only the real drive can.
- **`scripts/qemutest.py`** starts QEMU with UART1 connected to that simulator over TCP. `tests/qemu/` has the real UART driver, the board's overlay, `ModbusProtocol`, `Drive` and `Machine`, but not the panel or display. In the firmware on QEMU all pins read 0, so the e-stop seems released and both selector contacts closed: it connects and polls, but can't start the motor. What the script takes care of:
  - QEMU counts CPU cycles at 40 MHz, so the clock setting has to match, or time runs 6 times too slowly.
  - The timing is real, so don't run it next to twister or a build: replies then arrive too late and tests fail.
  - Replies take as long as at 19200 baud. Zephyr throws away what arrives before it has finished sending.
  - `nodelay=on`, or TCP adds 40 ms to each message.

- **`CMakePresets.json`** lists the devices to choose from, for VS Code's CMake Tools. Each preset builds in `build/<preset>`, the same folders that `west` and `scripts/buildweb.sh` use here. A new board needs a configure and a build preset. The web version for a board can't be a preset, because sysbuild has another source folder; use `scripts/buildweb.sh`.
- **`.vscode/tasks.json`** has tasks for the tests, the web version for a board and the simulated drive. A board that gets a web version has to be added to its list. `devcontainer-workspace.patch` adds it, corrects `.vscode/settings.json` and removes `zephyr.code-workspace`; until Chris has applied it from outside, the old files are still there.
