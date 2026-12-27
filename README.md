# XP200 RTU Spindle Controller

Firmware for a control panel that runs an XP200 AC servo drive as a spindle, in speed mode, over Modbus RTU (RS-485). The panel has a speed encoder, a Fwd/Off/Rev switch, jog buttons, a hold button, an alarm clear button, an e-stop and a small display. Its settings can be changed from a phone or computer, with a [web page](#web-page) over Wi-Fi. The motor can only be run from the panel itself.

**Not ready for use yet.** Everything has been tested against a simulated drive, but nothing on a real one, and the firmware hasn't run on a board yet.

There is a choice of boards. All run the same code:

| Board | Chip | Web page over Wi-Fi | RS-485 |
| --- | --- | --- | --- |
| Waveshare ESP32-S3-RS485-CAN | ESP32-S3 | Yes | On board |
| Espressif ESP32-S3-DevKitC | ESP32-S3 | Yes | Separate module |
| Espressif ESP32-DevKitC, with a WROOM module | ESP32 | No | Separate module |
| Raspberry Pi Pico | RP2040 | No, it has no Wi-Fi | Separate module |

# Setting up the drive

Set these on the drive's front panel. The motor itself must already be selected and working. The controller assumes that the settings are correct; to compare them with these tables, use the command `check`, on the [web page](#web-page) or the [USB console](#usb-console).

Pr181 to Pr183 have to be set on the front panel, because the controller can't reach the drive without them. The rest can also be set on the web page.

| Parameter | Set to | Default | What it does |
| --- | --- | --- | --- |
| Pr004 | 1 | 0 | Speed mode |
| Pr025 | 1 | 0 | Take the speed from the drive's internal setting, which the controller writes |
| Pr100 | -15 | 1 | Input DI1 is the e-stop, for a normally-closed contact |
| Pr181 | 1 | -1 | Modbus station number. The default turns Modbus off |

These must still have their default values:

| Parameter | Value | What it does |
| --- | --- | --- |
| Pr098 | 0 | Drive not enabled at power-up. The controller changes this to start and stop the motor |
| Pr120-Pr124 | 00000 | No inputs forced on |
| Pr136 | 0 | Coast when disabled or on an alarm |
| Pr160 | 10 | Position hold only works below this speed (r/min) |
| Pr162 | 0 | Hold the position, not just zero speed |
| Pr164 | 0 | Coast on e-stop |
| Pr182 | 2 | Modbus at 19200 baud |
| Pr183 | 1 | Modbus with 8 data bits, even parity, 1 stop bit |

Adjust these to suit the machine:

| Parameter | Default | What it does |
| --- | --- | --- |
| Pr060 | 100 | Time to speed up by 1000 r/min, in ms |
| Pr061 | 100 | Time to slow down by 1000 r/min, in ms. Keep it at 1200 or less: the controller disables the drive if stopping takes more than 5 seconds |
| Pr075 | 3500 | Highest speed, in r/min. This is 100% on the panel's speed encoder |

Then save the parameters in the drive and turn it off and on again. Some, including Pr004 and Pr181, only take effect after that. The web page does the saving itself, and says when the drive has to be turned off and on.

The controller changes Pr153 for a while after such a save, to notice that the drive has restarted. The drive only uses that parameter for position control.

**Only save parameters while Pr098 is 0.** If it is saved as 1, the drive enables the motor as soon as it has power.

# Wiring the e-stop

Use a latching button with two separate normally-closed contacts:

1. One in the circuit of the drive's DI1 input, so that the button works even if the controller has failed. This needs a 24 V DC supply: + to pin 11 (COM+) of the drive's connector CN2, and pin 9 (DI1) through the contact to 0 V. See the [diagram](#wiring-the-drive).
2. One to the controller, between its e-stop pin and ground. **Never connect this contact to the 24 V supply**: that would destroy the controller.

A broken wire on either then counts as pressed. Leave the drive's other inputs (DI2-DI6) unconnected.

The e-stop makes the motor coast. **It doesn't disconnect the drive from the mains**, and the drive stays live inside.

Before relying on it, test both contacts separately with the motor running slowly. Also test that releasing the button doesn't restart the motor, including with the controller unplugged.

# Wiring the panel

Connect each button and switch between its pin and ground. The controller has its own pull-up resistors. The pins only accept 3.3 V.

| Signal | ESP32-S3-DevKitC | Waveshare | ESP32-DevKitC | Pico | Contact |
| --- | --- | --- | --- | --- | --- |
| Encoder A / B | GPIO 1 / 2 | GPIO 8 / 9 | GPIO 32 / 33 | GP 6 / 7 | |
| E-stop | GPIO 4 | GPIO 4 | GPIO 25 | GP 14 | Normally closed |
| Switch at Fwd / Rev | GPIO 5 / 6 | GPIO 5 / 6 | GPIO 26 / 27 | GP 8 / 9 | Normally open |
| Jog forward / reverse | GPIO 7 / 15 | GPIO 7 / **the pin marked RXD** (GPIO 44) | GPIO 18 / 19 | GP 12 / 11 | Normally open |
| Hold | GPIO 14 | GPIO 14 | GPIO 23 | GP 10 | Normally open |
| Alarm clear | GPIO 21 | GPIO 3 | GPIO 5 | GP 13 | Normally open |
| Previous / next gear (optional) | GPIO 10 / 11 | GPIO 10 / 11 | None, see below | GP 16 / 17 | Normally open |
| Display SDA / SCL (optional) | GPIO 8 / 9 | GPIO 1 / 2, on the small plug | GPIO 21 / 22 | GP 20 / 21 | |
| RS-485 | GPIO 16, 17 and 18, to a separate module | On board: A+ and B- | GPIO 4, 17 and 16, to a separate module | GP 3, 4 and 5, to a separate module | |
| Free | GPIO 12 and 13 | GPIO 12 and 13 | None | GP 2, 15, 18, 19, 22 and 26-28 | |

- **Encoder:** an EC11. Connect its middle pin (C) to ground, and leave the two pins of its push switch unconnected. If it is on a small module, connect the module's + to 3.3 V, not 5 V. If the speed changes the wrong way, swap A and B. If it takes two clicks for 1%, set `encoder-counts-per-step` to 1 in the board's file in `boards/`.
- **Display:** a 128x64 OLED with an SSD1306 chip, at I2C address 0x3C. Everything else works without it; the log says once if it does not respond. Its pins aren't in the same order on every module, so go by their names.
- **Keep free for JTAG debugging:** GPIO 19, 20 and 39-42 on the ESP32-S3, and GPIO 12-15 on the ESP32. The Pico has separate debug pins.

## Wiring the drive

![Wiring of the RS-485 link and the e-stop](docs/wiring.svg)

The drive's RS-485 port is CN1, which has two RJ45 sockets. An ordinary network cable with one plug cut off fits: its blue pair is A and B, whether it follows T568A or T568B.

| Drive, CN1 | Wire | On a separate RS-485 module | Waveshare |
| --- | --- | --- | --- |
| Pin 4, A | Blue | A | A+ |
| Pin 5, B | White/blue | B | B- |
| Pins 7 and 8, ground | White/brown and brown | GND | No terminal |

- **It isn't Ethernet.** Never connect CN1 to a computer's or router's network port.
- Insulate the wires that aren't used. Check the colours with a multimeter, because not every cable follows the standard.
- The manual only shows the pins of the upper socket, and doesn't say what the lower one is for. Use the upper one.
- If the drive never answers, try swapping A and B.

## Differences between the boards

| | ESP32-S3-DevKitC | [Waveshare ESP32-S3-RS485-CAN](https://www.waveshare.com/wiki/ESP32-S3-RS485-CAN) |
| --- | --- | --- |
| RS-485 | Needs a separate module for 3.3 V, such as one with a MAX3485 or SP3485. Connect GPIO 16 to its direction pins (DE and /RE), 17 to its transmit input (DI) and 18 to its receive output (RO). If it has no direction pins, leave GPIO 16 unconnected | On board, and isolated from the rest |
| RS-485 ground | On the module, if it has a terminal for it | **No terminal.** Whether the link is reliable without it hasn't been tested |
| 120 ohm resistor at the end of the cable | Depends on the module | On board; a jumper turns it on. Try it if the link is unreliable |
| CAN | None | Not used. Leave it unconnected |
| Power | 5 V, for instance over USB | 7-36 V DC on its terminals, or USB-C |
| Pins | 2.54 mm apart | **2.0 mm apart**, so ordinary jumper wires don't fit. They are inside the DIN rail case |
| Display | Any 3.3 V and ground pins | Small plug with 3.3 V, ground, GPIO 1 (SDA) and GPIO 2 (SCL) |
| Jog reverse | GPIO 15 | The pin marked **RXD**. It is GPIO 44, which works as an ordinary pin here because the log uses USB instead |
| The pin marked TXD | Log and console | Leave it unconnected: GPIO 43 sends messages while the board starts |
| Log and [console](#usb-console) | The USB port marked UART | The USB-C port |

The other two boards need a separate 3.3 V RS-485 module as well, wired like the ESP32-S3-DevKitC's:

| | ESP32-DevKitC | Raspberry Pi Pico |
| --- | --- | --- |
| RS-485 module | GPIO 4 to DE and /RE, 17 to DI, 16 to RO | GP 3 to DE and /RE, GP 4 to DI, GP 5 to RO |
| Module on the board | Only WROOM. **A WROVER module uses GPIO 16 and 17 itself** | |
| Gear buttons | No pins with a pull-up are left. With a 10 kilohm resistor from each pin to 3.3 V, they can go on GPIO 34 and 35: see the board's file in `boards/` | Like the other buttons |
| Encoder | Counted by the chip | Read by the program, once per millisecond while it turns. If it is turned very fast, it may miss steps |
| Log and [console](#usb-console) | The USB port | The USB port |

`boards/lilygo` also describes the LilyGO T-CAN485, but there is **no firmware for it yet**: it has too few pins for this panel.

# Using it

- **Speed:** the encoder selects 0 to 100% of the highest speed that is set in the drive (Pr075). It starts at 0%, so turn it up before starting the motor.
- **Fwd / Off / Rev:** starts the motor, or brakes it to a stop. After power-up, turn the switch to Off first.
- **Jog:** only with the switch at Off, for as long as the button is held. It runs at 10% of the selected speed; turning the encoder meanwhile changes that percentage.
- **Hold:** each press turns it on or off. On: brake to a stop and hold the position. Off: brake to a stop and let the spindle turn freely.
- **Gears:** the display and the web page show the speed of the spindle, not of the motor. Enter the fixed reduction and up to 8 gears on the web page, then select the gear that the machine is in there or with the buttons. This only changes what is shown, never the motor's speed.

## When something goes wrong

Every fault stops the motor, and it never starts again by itself. The display and the web page say what happened and what to do next.

| Display | What happened | To run again |
| --- | --- | --- |
| NO DRIVE | The drive doesn't answer. **The motor may still be running**, because the controller can't reach the drive to stop it: use the e-stop | Once the drive answers again, turn the switch to Off |
| E-STOP | The e-stop was pressed | Release it, turn the switch to Off, press alarm clear |
| ALARM | The drive has an alarm; the display shows its code | Switch to Off, press alarm clear |
| MISMATCH | Someone enabled, disabled or changed the speed of the drive in another way, such as on its front panel | Switch to Off, press alarm clear |
| REFUSED | The drive answers, but refuses a command | Switch to Off, press alarm clear |
| CONSOLE | The motor was started from the [USB console](#usb-console), which then went silent | Switch to Off, press alarm clear |
| FAILED | The drive didn't take a new parameter; the display shows which | Choose what to do on the web page or console, see [Saving parameters](#saving-parameters) |
| RESTART | The drive only uses its new parameters after a restart | Switch the drive off and on |

The jog buttons have to be released as well. Alarm clear does nothing until the switch is at Off and the drive has confirmed that it is disabled.

# Web page

The page is for settings, and for seeing what the panel is doing. It can't start or stop the motor.

The normal firmware doesn't have Wi-Fi. The version with the web page is built separately, see [Developing](#developing).

1. Join the Wi-Fi network **XP200-panel**. The password is `xp200-panel`.
2. Open `http://192.168.4.1` and log in with the password `xp200-panel`.
3. Choose your own password. Until then, the page only lets you look.
4. On the tab **Settings**, also change the password of the panel's Wi-Fi network, or let the panel [join your own network](#joining-your-network).

| Tab | What it is for |
| --- | --- |
| Status | What the panel and the drive are doing |
| Parameters | All of the drive's parameters with their names, descriptions and possible values. Read, change and save them, or download and upload them as CSV. An uploaded file only changes what you see, until you review the changes and save them |
| Gears | The gear ratios, for the speeds that are shown. They can be changed at any time, also while the motor runs |
| Log | What the controller reports |
| Commands | Checks such as the drive's status, its settings and the quality of the link |
| Settings | Wi-Fi, passwords and new firmware |

- **Security:** the page uses HTTP, so only the Wi-Fi network's own encryption protects it, and the passwords are stored unencrypted in the controller. Only let it join a network that you trust, and never make it reachable from the internet.
- **Forgotten password:** enter `web reset` on the USB console. This also forgets the Wi-Fi network, but keeps the gears.

## Joining your network

Then a computer can use the page without leaving its own network.

1. On the tab **Settings**, under **Wi-Fi**, choose the network from the list, or type its name if it is hidden. The panel looks for networks when it starts, so restart it to look again. It can only join 2.4 GHz networks, with WPA2 or without a password.
2. Enter its password, press **Join after a restart** and restart the panel.
3. Open `http://xp200.local`. If your computer can't find that name, use the panel's address.

**To see the address on the display, hold alarm clear, and then both jog buttons as well,** until you have read it. Press alarm clear first: the jog buttons then don't turn the motor until you have released them both. Alarm clear still clears a fault as usual. The command `status` on the [USB console](#usb-console) shows the address too.

If the panel can't join within 20 seconds, it makes its own network again. It tries yours again once nobody has used its own network or the page for 5 minutes, for instance because your router starts more slowly after a power failure. Its own network is then gone for about half a minute.

## Saving parameters

Turn the panel's switch to Off first. While the parameters are being saved, the panel is locked and the display shows SAVING; only the e-stop still works. Afterwards the switch has to be at Off before the motor can run.

- **Only what differs is written.** The panel reads each parameter back, and then has the drive store them. That last step takes about 5 seconds.
- **The page isn't needed once it has started.** The panel remembers the new values, and finishes the job if the phone or even the power drops out.
- **Refused values:** the panel doesn't write values that would break the e-stop, starting and stopping, or the connection.
- **If the drive doesn't take a value** after three tries, the motor stays off and the page shows a table of what is left. **Config** is the value you chose, **Drive** is what the drive has now. Choose *Try again*, *Undo* to give the drive its old values back, or *Keep the drive's values*.
- **Restart:** if a parameter only takes effect after a restart, the motor stays off until the drive has been switched off and on. The message then goes away by itself. If it doesn't, use the button below it.

## Installing new firmware

On the tab **Settings**, choose the file that `scripts/buildweb.sh` made for your board, such as `spindle-panel-esp32s3_rs485_can.bin`. The page refuses firmware for another board, the bootloader refuses a damaged file, and the switch has to be at Off. After the restart, **log in once**: that confirms the new firmware. If nobody does before the next restart, the old one comes back.

# USB console

For trying out the link by hand. Connect a terminal at 115200 baud to the port that the [table](#differences-between-the-boards) names, for example with `python3 -m serial.tools.miniterm PORT 115200`. The commands are the same as on the web page's tab, with `drive` in front, except that `status` also works without it:

| Command | What it does |
| --- | --- |
| `drive help` | Lists all commands |
| `drive link` | Sends 20 messages and shows how fast the drive replies |
| `status` or `drive status` | Shows the network and the panel's address, the switch and buttons, and what the drive is doing |
| `drive inputs` | Shows the panel's contacts and encoder, to check the wiring |
| `drive check` | Compares the drive's settings with this README |
| `drive params` | Shows all parameters |
| `drive read 75` | Reads parameter Pr075. `drive read 60 8` reads 8, from Pr060 |
| `drive state 0` | Reads a status value. Addresses can also be written as `0x1A` |
| `drive setup on` | Keeps the motor off for a minute, to change settings |
| `drive set 75 3000` | Saves a parameter in the drive, as the web page does |
| `drive changes` | Shows what the drive hasn't taken yet. Then `drive retry`, `drive undo` or `drive keep` |
| `drive restarted` | Says that the drive has been switched off and on, if the panel didn't notice |

These only work on the USB console, not on the web page:

| Command | What it does |
| --- | --- |
| `drive manual on` | Takes the controls from the panel, whose switch and buttons then do nothing |
| `drive run 10` | Runs the motor at 10% of its highest speed; `drive run -10` in reverse |
| `drive stop` | Brakes to a stop |
| `drive manual raw` | Stops the controller's own messages, to send every message by hand |
| `drive raw 04 00 00 00 01` | Sends a function code and data, in hexadecimal, and shows the reply. The station number and CRC are added |
| `drive write 75 3000` | In raw mode: changes a parameter until the drive loses its power |
| `drive clear` | In raw mode: clears the drive's alarm |
| `drive manual off` | Stops the motor and gives the controls back. The switch has to be at Off before the motor can run |

- **In manual mode the panel's switch doesn't stop the motor.** The e-stop does, and any fault.
- **In raw mode nothing watches the motor,** and `drive write` and `drive raw` can start it. Only the e-stop, `drive manual off` and the time limit below stop it. Reading works in every mode.
- **Without a key press on the console for 30 seconds, a running motor stops** and the display shows CONSOLE, because the cable may have come loose. With the motor off, manual mode ends after 5 minutes.
- Messages that could break the e-stop or the connection are refused in every mode.

# Developing

Open the project in its dev container, which has Zephyr and the toolchain.

```sh
west twister -T tests -p native_sim   # run the tests
pytest -p no:cacheprovider tests/simulator tests/page tests/misra tests/buildweb   # tests of the simulated drive, the web page and the scripts
pytest -p no:cacheprovider tests/firmware   # the whole firmware against the simulated drive, about 90 seconds
scripts/qemutest.py                   # test the Modbus link on an emulated ESP32-S3 with a simulated drive
scripts/analyse.sh                    # static analysis
scripts/misra.sh                      # quick MISRA C++:2023 check, without the code that needs Zephyr
scripts/misrazephyr.py                # MISRA C++:2023 check of everything
west build -p auto -b esp32s3_devkitc/esp32s3/procpu -d build/esp32s3   # build the firmware for the DevKitC
west build -p auto -b esp32s3_rs485_can/esp32s3/procpu -d build/waveshare   # or for the Waveshare board
west build -p auto -b esp32_devkitc/esp32/procpu -d build/esp32   # the plain ESP32
west build -p auto -b rpi_pico -S cdc-acm-console -d build/rpi_pico   # the Pico, with its console on USB
cmake --preset waveshare && cmake --build --preset waveshare   # the same with a preset; cmake --list-presets shows them all
```

The container can't reach USB, so flash the board from outside it, with [esptool](https://docs.espressif.com/projects/esptool/):

```sh
esptool --chip esp32s3 write-flash 0x0 build/esp32s3/zephyr/zephyr.bin   # or build/waveshare
esptool --chip esp32 write-flash 0x1000 build/esp32/zephyr/zephyr.bin   # the plain ESP32: another address
```

The Pico needs no program for it: hold its BOOTSEL button while connecting USB, then copy `build/rpi_pico/zephyr/zephyr.uf2` to the drive that appears.

## The version with the web page

```sh
scripts/buildweb.sh                                 # for this computer, to see the page without any hardware
scripts/buildweb.sh esp32s3_rs485_can/esp32s3/procpu   # for the Waveshare board
scripts/buildweb.sh esp32s3_devkitc/esp32s3/procpu     # for the DevKitC
```

- **On this computer:** start `build/web_native_sim/zephyr/zephyr.exe`. It names the port for the drive (`uart2`), for example `/dev/pts/3`. Start the simulated drive with `scripts/drivesimulator.py --serial /dev/pts/3`, and open `http://localhost:8080`. This isn't possible with QEMU, because it doesn't emulate the ESP32's Wi-Fi.
- **For a board:** the script says how to flash it over USB the first time. It has a bootloader, so don't use the address `0x0` for the firmware itself.
- **No signing key:** the firmware isn't signed, so you can install your own build on any panel whose password you have. That password is the only protection against someone else's firmware, and the page isn't encrypted: use a Wi-Fi network that you trust.

# License

[MIT](LICENSE). The XP200 manual belongs to its publisher.
