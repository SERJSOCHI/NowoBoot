# NowoBoot

Russian version: [README_RU.md](README_RU.md).

> [!CAUTION]
> STOP! STOP! STOP!
>
> As a rule, a bootloader should only be written to a microcontroller's
> flash to restore the device to working order.
>
> This bootloader was developed to restore the operation of the OWON
> XDM2041, but it can also be used in other projects.
>
> Do not install a bootloader on a device that is working properly 
> just out of curiosity — do not do anything rash!
>
> Calibration is individual to each instrument. Do not upload an arbitrary or
> third-party calibration image: command `0x02` erases the calibration page
> immediately, and incorrect data will produce incorrect measurements. After
> flashing, verify the device and recalibrate if necessary.
>
> A UART application update erases the entire 234 KiB application region, even
> when the new image is smaller. An interrupted or failed upload does not
> restore the previous contents.
>
> Do not disconnect power or the UART line during erase or programming. Use a
> stable power supply and a working USB-UART adapter with 3.3 V TTL levels. Do
> not connect RS-232 or a 5 V UART directly.
>
> Do not use a device with modified firmware in safety-critical or emergency
> systems without independent verification. Measurement accuracy and data
> preservation after flashing are not guaranteed.
>
> The project was written in Visual Studio Code with PlatformIO using
> GD32 SPL; part of the code was written with the help of DeepSeek.
>
> The project is provided "as is", without any claims or warranties.

## 1. Purpose

NowoBoot is a UART flash bootloader for the **GD32F303CCT6** microcontroller
(Cortex-M4, 256 KiB Flash, 48 KiB SRAM). It starts an application from internal
Flash and accepts application or calibration images over USART0 using the
OWON XDM2041 host protocol.

The firmware is built with PlatformIO and the official GigaDevice GD32F30x
Standard Peripheral Library (SPL). The application area starts at `0x08002800`;
the bootloader occupies the first 10 KiB of Flash.

> [!NOTE]
> **OWON XDM2041 recovery example**
>
> Hardware configuration: GD32F303CCT6 processor, ILI9488 display, XDM2041_dig_v2.3 front-panel board, XDM2041_analog_v2.3 analog board.
>
> Starting state: fully erased GD32F303CCT6; a backup copy of the calibration file is available.
>
> 1. The bootloader must be programmed over SWD. The `NowoBoot.bin` image is written at address `0x08000000`; `NowoBoot.hex` contains its load address. A J-Link or another SWD programmer can be used.
> 2. The application must be programmed. No official application is available for this revision yet; in the future it can be written with the `tools/xdm2041_bootloader.py` host utility over USART0. The current priority is the open source [OpenOWON](https://github.com/halucinatedhex/OpenOWON) application (OpenOWON-Installer utility tested with NowoBoot). The project is under active development. Official support for XDM2041 in OpenOWON is not available yet, [check for updates](https://www.eevblog.com/forum/testgear/owon-xdm1041-the-unknown-multimeter), or build the application yourself. Hardware differences are minimal; once the relay pins have been remapped and the screen rotation adjusted, the application can be built and run.
> 3. The calibration must be programmed. The `tools/xdm2041_load_calibration.py` host utility is used for this over USART0 with the saved backup copy of the calibration file.
>
> **Photos**
>
> *Application upload: `WRITING APP...`*
>
> ![Bootloader screen showing WRITING APP...](images/photo_writing_app.JPG)
>
> *Calibration upload: `WRITING CAL...`*
>
> ![Bootloader screen showing WRITING CAL...](images/photo_writing_cal.JPG)
>
> *Bootloader screen: `LOADING...`*
>
> ![Bootloader screen showing LOADING...](images/photo_loading.JPG)
>
> *OpenOWON, Utility menu*
>
> ![OpenOWON Utility menu](images/photo_OpenOWON.JPG)
>

## 2. System clock

The system clock is generated without an external crystal:

| Item | Value |
|---|---|
| Source | IRC8M, internal 8 MHz RC oscillator |
| PLL input | IRC8M / 2 = 4 MHz |
| PLL multiplier | 18 |
| SYSCLK / AHB | 72 MHz |
| APB2 | 72 MHz |
| APB1 | 36 MHz |
| HXTAL | Disabled |

`SystemInit()` configures the clock tree before `main()`. `SystemCoreClockUpdate()`
in `main()` refreshes `SystemCoreClock` from the RCU registers. SysTick delays
and the USART0 baud-rate divider use the resulting 72 MHz value.

## 3. Flash and SRAM layout

The GD32F303CC uses high-density Flash with **2 KiB pages**. Five contiguous
regions cover the complete 256 KiB Flash:

| Region | Inclusive address range | End (exclusive) | Size | Pages |
|---|---|---|---:|---:|
| Bootloader | `0x08000000..0x080027FF` | `0x08002800` | 10 KiB | 5 |
| Application | `0x08002800..0x0803CFFF` | `0x0803D000` | 234 KiB | 117 |
| Reserved gap | `0x0803D000..0x0803EFFF` | `0x0803F000` | 8 KiB | 4 |
| Metadata | `0x0803F000..0x0803F7FF` | `0x0803F800` | 2 KiB | 1 |
| Calibration | `0x0803F800..0x0803FFFF` | `0x08040000` | 2 KiB | 1 |

The end column is the first address after the region. Equivalently, the whole
Flash is `[0x08000000, 0x08040000)`, or 256 KiB.

The bootloader linker script sets the Flash length to `0x2800`, so an image
that grows into the application area fails to link.

### 3.1 Runtime erase boundaries

Only the application, metadata and calibration regions can be erased by the
running bootloader. Ranges in this table are inclusive; the end column is the
first byte that is not erased.

| Region | First erased byte | End (exclusive) | Pages | Trigger and timing |
|---|---|---|---:|---|
| Bootloader | None | None | 0 | No runtime erase path |
| Application | `0x08002800` | `0x0803D000` | 117 | On command `0x05`, after it is recognized and before its ACK and the packet count; the whole region is targeted regardless of image size |
| Reserved gap | None | None | 0 | No runtime erase path |
| Metadata | `0x0803F000` | `0x0803F800` | 1 | Full-page rewrite after a successful final application packet, before its ACK; or during exit processing when the stay flag is set |
| Calibration | `0x0803F800` | `0x08040000` | 1 | On command `0x02`, after it is recognized and before its ACK and the packet count; the whole page is targeted |

The application erase boundary is fixed at `0x0803D000` (exclusive) and
applies regardless of the uploaded image size. Command `0x05` destroys all
data in the 117-page region even if the upload never completes; a failed or
abandoned transfer does not restore it. The application may use the full
234 KiB window; section 5 describes packet placement.

Command `0x02` similarly erases its one page before the packet count. An
invalid count or an aborted transfer does not restore the previous contents,
and calibration writes do not modify metadata. A metadata rewrite erases only
its own page. The bootloader and reserved regions have no runtime erase or
programming path.

Programming stays inside the same regions. Before each application packet is
programmed, its destination range is checked against the exclusive end
`0x0803D000`. Calibration writes start at `0x0803F800` and cover at most 2048
bytes, leaving the unwritten suffix of the erased page at `0xFF`. A metadata
rewrite programs all 512 32-bit words of its 2 KiB page. No runtime operation
programs the bootloader or reserved regions.

SRAM occupies `0x20000000..0x2000C000` (48 KiB). The bootloader stack starts at
`0x2000C000`; its `.bss` contains a shared 10 KiB receive buffer and a 2 KiB
metadata page image.

Hardware definitions live in `src/board_config.h`:

- Flash geometry, SRAM geometry and the partition map;
- USART0 peripheral, clock and pin selection.

## 4. Startup sequence

`main()` performs these steps in order:

1. Refresh `SystemCoreClock`.
2. Initialise USART0 and enable its receive interrupt.
3. Call `bootloader_lcd_init()`: initialise the ILI9488, clear GRAM to black,
   turn the backlight on, draw an empty ten-tile progress bar, and wait 50 ms.
4. Read the metadata object and enter the active host-protocol state if the
   stay flag is set.
5. Run the bootloader state machine.

USART0 is initialised before the LCD so a `start` sequence sent while the
display is being initialised is captured by the interrupt handler. The full
display initialisation, including the black GRAM clear and the empty progress
bar, also runs before metadata is read, including on stay-mode boots.

With the stay flag clear, the wait state displays the `LOADING APP` caption.
For the first ten passes it increments the filled-tile count, updates the bar,
and waits 50 ms. A subsequent pass polls for `start` for 100 ms in 1 ms steps.
A `start` detected during the animation is acknowledged at the next wait-state
check. The retry loop checks for `start` before each 1 ms delay and once more
after the final delay. A sequence completed during that last wait is therefore
accepted before exit is selected. Only if no start is detected does the state
change to exit; that pass still requests the full bar and waits 50 ms. The exit
state then requests the caption and full bar and waits 50 ms again before
metadata handling and the launch attempt. The LCD layer skips updates whose
displayed state has not changed, so these delays are not extended by redundant
redraws on every pass. A real screen change is still synchronous and adds its
drawing time to the nominal delay.

With the stay flag set, loading metadata sends the automatic `'7'` and enters
the active state; the ten-step progress animation, the `LOADING APP` caption,
and the normal wait for `start` are skipped. The empty bar drawn during the
common LCD initialisation remains on screen, and the active state does not
refresh the display. The active-state pass limit is described in section 5.
Startup reads the metadata object and leaves the metadata page unchanged.

## 5. Host protocol

USART0 operates at **115200 baud, 8 data bits, no parity, 1 stop bit**. TX is
PA9 and RX is PA10. The acknowledge character is ASCII `'7'` (`0x37`).

| Host action | Host sends | Bootloader response |
|---|---|---|
| Enter bootloader | ASCII `start` | `'7'` |
| Erase application area | `0x05` | `'7'` after erase |
| Application packet count | one byte, 1..24 | `'7'` |
| Application non-final packet | exactly 10240 bytes | `'7'` after programming |
| Application final packet | 1..10240 bytes, including exactly 10240 | `'7'` after the quiet interval, programming and metadata write |
| Erase calibration area | `0x02` | `'7'` after erase |
| Calibration packet count | `0x01` | `'7'` |
| Calibration data | up to 2048 bytes | `'7'` after the quiet interval and write |
| Exit bootloader | `0x14` | `'7'`, then an application-launch attempt (section 7) |

### 5.1 Session entry and stay mode

- `start` is matched as a five-byte sequence and is recognized only while the
  bootloader is waiting to enter a session. The sliding-window matcher retains
  overlapping bytes, so a valid sequence that starts inside a failed candidate
  window is still accepted.
- If the stay flag is clear, a detected `start` is acknowledged with `'7'` and
  enters the active state. A `start` sequence received while the display is
  being initialised is retained and processed once the session is prepared.
- If the stay flag is set, the bootloader sends `'7'` immediately after loading
  metadata and enters the active state. The initial ten-step progress
  animation, the `LOADING APP` caption, and the normal wait for `start` are
  skipped; the empty bar from LCD initialisation remains. In this state the
  literal `start` serves as ordinary input. Until a valid command is accepted,
  the active state is limited to 10,000,000 passes of the main loop. Commands
  `0x05`, `0x02` and `0x14` mark the host session as started and disable this
  limit; unknown bytes, including `start`, leave the session in that
  pre-command state. The limit counts main-loop passes; its wall-clock duration
  depends on loop execution speed.
- If the 10,000,000-pass limit expires, the bootloader enters the exit state
  without sending an ACK and attempts to clear the stay flag. If that metadata
  write succeeds, it validates the vectors and attempts to launch the
  application; section 5.3 describes the fallback on failure. After a command
  has marked the session as started, the pass limit is disabled. The active
  session then ends normally with `0x14`.
- Unknown command bytes in the active state are ignored without an ACK.

### 5.2 Application and calibration transfers

- Packet counts are one byte. For an application, values 1..24 are accepted
  and acknowledged; 0 and values above 24 are not acknowledged, and the
  bootloader waits for another count byte. For calibration, only 1 is accepted;
  other values are ignored without an ACK and the bootloader waits again. An
  invalid count does not undo an erase that has already completed.
- Command `0x05` erases all 117 pages of the application region before it is
  acknowledged and before the count is received. The range does not depend on
  the image size and includes everything after the actual image; an abandoned
  or failed transfer does not restore it. See section 3.
- Application packet `n` (zero-based) is written at
  `0x08002800 + n * 10240`. Every non-final packet must be exactly 10240
  bytes; a full non-final packet is programmed and acknowledged immediately.
  A shorter non-final packet is not committed, and the bootloader continues
  waiting within that packet.
- The final packet may contain 1..10240 bytes. Its destination range must end
  no higher than `0x0803CFFF`. It is committed after its received byte count
  stays unchanged for 1000 ms, including when it is exactly 10240 bytes long.
  After the packet is programmed, the CRC and metadata page are updated; the
  ACK is sent after those updates.
- The full 234 KiB window is writable. The first 18 full packets end at
  `0x0802F7FF`. The 19th packet starts at `0x0802F800` and is accepted; a full
  19th packet occupies `0x0802F800..0x08031FFF`. The 24th packet starts at
  `0x0803C000` and may contain at most 4096 bytes. There is no early write
  limit at `0x0802F800` or at `0x08030000`.
- Command `0x02` erases the dedicated one-page calibration region before it is
  acknowledged and before the count is received. The single data packet has
  no explicit length and is committed after the same 1000 ms of unchanged
  byte count. Normally it contains 2048 bytes. Images of 1..2048 bytes write
  their received prefix and leave the remainder of the page at `0xFF`; bytes
  beyond 2048 are ignored. A zero-byte transfer never commits. Calibration
  does not modify metadata.

### 5.3 Failure and exit responses

- The protocol has no negative-acknowledge character. During an application or
  calibration transfer, a Flash erase or programming error, or an application
  packet whose destination would exceed `0x0803CFFF`, aborts the transfer
  without an ACK and returns the bootloader to the wait-for-start state.
  Transfer bookkeeping is discarded. The affected region or page can remain
  erased or partially programmed.
- The exit command `0x14` follows a separate path: `'7'` is sent immediately
  in the active state, before the exit screen refresh and metadata handling.
  On the next state-loop pass the bootloader draws `LOADING APP` and the full
  bar and waits 50 ms. It then clears the stay flag if it is set, validates the
  application vectors and launches the application if they are valid. If
  clearing the metadata page fails, it keeps the stay request in memory, does
  not launch and returns to wait-for-start. Invalid vectors also return to
  wait-for-start without launching. No second ACK or negative acknowledgement
  is sent.
- An exit without a host command, either after the normal no-start wait or
  after the stay-mode pass limit, performs the same screen refresh, metadata
  handling and launch attempt without sending an ACK.
- Consequently, the ACK for `0x14` confirms receipt of the command. Metadata
  update and application launch happen later and can fail without a separate
  UART response.

The sequence is stop-and-wait: the host waits for each `'7'` before sending
the next command or packet. The supplied host utilities follow this sequence.

### 5.4 Protocol limitations

The exchange is fixed for compatibility with the existing host utilities.
The following limitations are intentional parts of the current protocol;
host software must account for them.

| Limitation | Consequence |
|---|---|
| No image-integrity check | The CRC accumulator exists for metadata compatibility only. The host supplies no expected value, launch does not verify it, and the protocol has no expected image-length field. A truncated or corrupted image whose MSP and reset vector remain valid can be accepted and launched. |
| No UART receive-error handling | USART0 handles receive-buffer-not-empty only. Framing, noise and overrun status flags are not inspected, so damaged received bytes are not rejected as a protocol error. |
| No receive-inactivity timeout after a session starts | Commands `0x05`, `0x02` and `0x14` mark the session as started. If the host then stops before supplying a packet count, fewer than 10240 bytes of a non-final application packet, or any calibration byte, the bootloader waits indefinitely for more data. `0x14` is not processed in those receive states; a device reset is required to recover. |
| No error response in the protocol | There is no NACK. A Flash erase or programming failure, metadata write failure, invalid application vectors or aborted transfer produces no ACK or other error byte. The bootloader returns to wait-for-start and resumes its normal wait-state display. The host can only time out or check whether the application actually started. |
| Early ACK for `0x14` | `'7'` confirms command receipt before metadata clearance and vector validation. A missing second ACK or NACK must not be expected; a failed launch is not reported over UART. |
| No runtime fault reporting after handoff | After a valid application receives control, fault reporting over this protocol ends. |

The normal no-start retry window and the stay-mode pass limit give the host an
opportunity to enter the bootloader; they belong to boot entry. Host-transfer
timeouts are handled separately by the host software. Progress and status
captions on the LCD are local indicators; protocol acknowledgements and error
behaviour are defined by the UART exchange. Checking integrity before launch,
detecting incomplete transfers and reporting errors to the host would require
protocol changes and are outside the current implementation.

## 6. Metadata and CRC

The metadata page at `0x0803F000` begins with a 44-byte object:

| Offset | Size | Meaning |
|---:|---:|---|
| 0 | 4 | Reserved; loaded and stored unchanged |
| 4 | 4 | Application CRC accumulator |
| 8 | 4 | `0x0000A5A5` requests the stay-in-bootloader state |
| 12 | 32 | Reserved; loaded and stored unchanged |

The object is copied into `g_metadata`. Writing the metadata page erases the
2 KiB page and programs a full-page image: the 44-byte object followed by zero
padding. Bytes outside the 44-byte object are therefore deterministic.

### 6.1 Metadata write lifecycle

At startup, including an ordinary boot, the bootloader reads the first
44 bytes of the metadata page. It rewrites the page in two cases:

1. After the final application packet has been programmed successfully and the
   CRC accumulator has been updated, before the final application ACK. This
   still happens when the stay flag is set; an application upload does not
   clear it.
2. During exit processing whenever the stay flag is set, including an explicit
   `0x14`, the stay-mode pass limit, and a fallback to waiting after a failed
   transfer that later reaches the exit state. The bootloader clears that
   field, preserves the other bytes of the 44-byte object and rewrites the
   full zero-padded page. If this write fails, the exit is aborted without
   launching.

No metadata rewrite is performed for ordinary startup or launch with the flag
clear, for waiting or session entry, or for a calibration upload. The commit
rewrite is also skipped when a transfer fails before a successful final
packet commit. If the stay flag was set during an application upload, it
remains set until a later exit performs the second rewrite.

The CRC routine in `src/metadata_crc.c` implements the metadata format:

- polynomial `0x1021`;
- test mask `0x8000`;
- 32-bit accumulator with no truncation to 16 bits after each shift;
- each input byte is sign-extended before being inserted at bit 8.

This CRC format is specific to the metadata. The application expects this exact
value, and a generic CRC implementation produces a different result. Packet
zero starts the accumulator at zero; subsequent packets continue from metadata
offset 4. Calibration transfers leave the accumulator unchanged.

Each successfully programmed application packet advances the in-memory
accumulator. Only the final packet commit writes it to metadata. The host
does not supply an expected CRC, and launch does not recompute or compare the
accumulator against the image.

## 7. Application launch

The bootloader validates the application vectors at `0x08002800` before
handing control to the application:

- initial MSP satisfies
  `(initial_msp & 0x2FFE0000) == 0x20000000`;
- initial MSP is greater than `0x20000000`, no greater than `0x2000C000`, and
  4-byte aligned;
- reset vector has the Thumb bit set and points inside
  `0x08002800..0x0803CFFF`.

Vector validation covers the initial stack pointer and reset vector. Image
authentication and checksum verification fall outside the bootloader's scope;
launch relies on the vector values. The CRC accumulator is stored for metadata
compatibility and is not consulted during launch.

Before launch, USART0 and its NVIC line remain configured for the application.
Already received bytes are drained and the latched USART0 pending interrupt is
cleared. The vector table is relocated with
`nvic_vector_table_set(NVIC_VECTTAB_FLASH, 0x2800)`. The launch helper calls
the CMSIS intrinsic `__set_MSP()` and tail-calls the application reset handler.
The helper is non-inlined and compiled with `optimize("Os")`, which gives the
required `msr MSP` followed by `bx` instruction sequence without a saved
link-register stack slot.

The application must be linked at `0x08002800`, begin with its vector table,
and fit in the 234 KiB application window. The application may relocate or
replace the USART0 interrupt handler and may disable SWD if required.

If vector validation fails, the bootloader does not transfer control. It
returns to the wait-for-start state and continues to poll for `start`, so a
blank or damaged application can be replaced over UART. An ACK for `0x14`, if
sent, has already been emitted before this check. If the stay flag was set
and its metadata update succeeded, it has already been cleared before
validation. The same fallback occurs on a no-host startup that tries to launch
an invalid application. The exit state draws `LOADING APP` and the full bar
before validation. Vector validation determines whether the bootloader
attempts to launch the application. After a failed validation the progress
counter remains at ten: subsequent wait passes skip the incremental animation,
poll for `start` for 100 ms, and return to the exit state if none is detected.

The bootloader itself leaves SWD/JTAG enabled because the ILI9488 wiring does
not use PA13 or PA14. SysTick is left disabled after each blocking delay.

## 8. Display

The display is an ILI9488, 480 x 320 pixels, connected through an 8-bit
8080-style parallel bus:

| Signal | Pin |
|---|---|
| D0..D7 | PA0..PA7 |
| BL (active high) | PA11 |
| CS (active low) | PB1 |
| RS / DC (0 = command, 1 = data) | PB2 |
| WR (active low) | PB10 |

Pin assignment follows the GD32F303CCT6 reference design in `123-2903`
(`wiring.h` and `ILI9488.c`), and the initialisation sequence is based on that
design. The controller is initialised with commands F7, C0, C1, C5, B1, B4,
B6, B7, BE, 36, 3A, 11, a 10 ms delay, 29, a black GRAM clear, and a 100 ms
settle delay. The current driver sends C5 data `00 12 80 00` and B7 data `06`.
After the settle delay the backlight is switched on and stays on throughout
bootloader execution. It then draws the initial empty progress bar and waits
50 ms.

The captions are six embedded 80 x 7 bitmap masks. Each mask cell is drawn as
a 3 x 3 px rectangle at a 5 px pitch from (25, 25), using RGB565 `0xFFE0`
(yellow) or `0x0000` (black). The progress bar is a row of ten 35 x 10 px tiles
at `y = 290`, starting at `x = 24` with a 44 px pitch:

| Property | Value |
|---|---|
| Unfilled tile | RGB565 `0x52AA` grey |
| Filled tile | RGB565 `0xFFE0` yellow |
| Startup step | Increment the filled count, update the bar, wait 50 ms |
| Final host retry window | 100 ms, polled for `start` in 1 ms steps |

The `images/captions/*.bmp` files are the editable sources for the six
captions: six monochrome 80 x 8 BMP images. They are not compiled directly.
The firmware uses the arrays in `src/lcd.c`, generated with
[image2cpp](https://javl.github.io/image2cpp/) in `vertical 1-bit-per-pixel`
format. Drawing uses the upper seven rows; the eighth BMP row is ignored.
After editing a BMP, regenerate the corresponding array and rebuild the
firmware. The current BMP files match the embedded arrays bit for bit.

The FSM selects the caption and progress-bar update for each stage:

| State | Caption | Progress bar |
|---|---|---|
| `WAIT_FOR_START` | `LOADING APP`; repeated passes are cached | Fills one additional tile per pass up to ten |
| `ACTIVE` | Unchanged | Unchanged; no LCD calls |
| `ERASE_APP` | `ERASING APP` | Starts at zero and advances with confirmed erased pages, scaled from 117 pages to ten tiles |
| `WAIT_APP_PACKET_COUNT` | `WRITING APP`; repeated passes are cached | Reset to empty for the application phase |
| `RECEIVE_APP` | `WRITING APP` | Updated from the completed non-final packet count, then set to full after the final packet and metadata commit succeed |
| `ERASE_CALIBRATION` | `ERASING CAL` | Starts empty and becomes full only after the single page is erased |
| `WAIT_CALIBRATION_PACKET_COUNT` | `RECEIVING CAL` | Reset for the 2048-byte receive phase |
| `RECEIVE_CALIBRATION` | `RECEIVING CAL`, then `WRITING CAL` after the quiet interval confirms the packet | Received bytes out of 2048, then reset to programmed bytes out of the received length |
| `EXIT` | `LOADING APP` and the full bar | Set to ten tiles; unchanged content is not rewritten |

The application bar tracks completed non-final application packets. After a
non-final application packet has been programmed, the completed-packet count
is rescaled to the ten tiles. Because of this scaling, several packets can
share one tile and the bar may not change after a particular packet. The final
packet does not increment the completed-packet count while it is being
received, so a single-packet image leaves the bar empty during reception.
After the final packet and the metadata page have been written successfully,
the bar is set to full before the final ACK. The exit state also requests the
full bar.

Calibration has separate byte-based phases. The bar tracks received bytes
during `RECEIVING CAL`, holds at the received count during the quiet interval,
then resets when `WRITING CAL` starts. During the quiet wait the receive bar is
refreshed every 10 ms so it advances as the interrupt fills the buffer. During
programming it advances with bytes confirmed written in 128-byte steps and
becomes full only after the complete write succeeds. Calibration erase is a
single hardware page, so its bar moves from empty to full only after that page
completes; no intermediate percentage is invented. A full receive bar shows
that the receive buffer has been filled. Flash programming follows in a later
phase with its own progress.

Flash callbacks drive these updates only after confirmed page erases or
programming chunks. The final full bar is reported only after the complete
operation succeeds. If an operation fails, its last confirmed progress is
retained until another screen state replaces it. The UART ACK remains the
transfer-status signal.

UART reception remains interrupt-driven while the main loop drives the LCD.
The high-level status functions cache what is already displayed. Repeating the
same caption or progress state returns without any LCD bus access; busy polling
loops therefore redraw when the displayed state changes. A caption change is
still blocking and issues 560 filled-rectangle operations. A progress change
updates the tiles whose filled state changed; if the scaled tile count is
unchanged, no pixels are written. Real screen changes therefore add CPU time to
boot, command acknowledgement and exit processing. Unchanged frames add no
latency. Direct rectangle or full-screen drawing invalidates the cache. The
bootloader leaves the backlight on and leaves its last screen visible until
the application changes it.

## 9. Flash driver

`src/flash_driver.c` uses the GD32F30x FMC SPL only:

- page erase uses `fmc_page_erase()`;
- byte streams are programmed as half-words with `fmc_halfword_program()`;
  an odd final byte leaves the unused high byte at `0xFF`;
- optional progress observers run after confirmed erased pages and at
  128-byte programming intervals; a full-progress callback is issued only
  after the complete operation succeeds;
- metadata is written as 512 little-endian 32-bit words with
  `fmc_word_program()` after erasing the metadata page;
- the FMC is unlocked, status flags are cleared, and the controller is locked
  again around each operation.

The metadata write masks interrupts for the erase and programming sequence so
USART activity cannot overlap FMC accesses. Buffer length, address alignment
and region bounds are checked before any Flash operation.

## 10. Build

The project targets the `genericGD32F303CC` PlatformIO board definition with
the `spl` framework. `platformio.ini` sets `F_CPU` to 72 MHz and selects the
custom linker script `ld/GD32F303CC_NowoBoot.ld`.

Requirements:

- PlatformIO Core;
- platform `gd32` (tested with 1.0.0);
- `framework-spl-gd32` (tested with 2.10000.0);
- `toolchain-gccarmnoneeabi` (tested with 9.2.1).

```bash
cd NowoBoot
pio run
```

Outputs:

- `.pio/build/NowoBoot_GD32F303CC/firmware.elf` - ELF image with symbols;
- `.pio/build/NowoBoot_GD32F303CC/firmware.bin` - raw load image;
- `NowoBoot.bin` - raw image for Flash address `0x08000000`;
- `NowoBoot.hex` - Intel HEX image with load address.

`scripts/post_build.py` copies the final image to the project root and checks
that it does not exceed 10240 bytes. The linker script enforces the same limit.

## 11. Programming with J-Link

The raw image is loaded at the start of Flash:

```text
device GD32F303CC
si SWD
speed 4000
connect
halt
erase
loadfile NowoBoot.bin 0x08000000
r
g
qc
```

For the HEX image the address is embedded:

```text
loadfile NowoBoot.hex
```

`platformio.ini` also selects `upload_protocol = jlink` and
`debug_tool = jlink`, enabling `pio run -t upload` when a J-Link is connected.

## 12. Host utilities

The Python utilities in `tools/` implement the host side of the protocol:

```bash
python tools/xdm2041_bootloader.py COM5 firmware.bin
python tools/xdm2041_load_calibration.py COM5 calibration.bin
```

Both tools require `pyserial`. Start either tool while the device is being
reset: the host repeatedly sends `start` and waits for `'7'`. The application
uploader sends `0x14` at the end without waiting for the final ACK. The
calibration uploader checks every ACK, sends `0x14`, waits for the application
to start, and requests the SCPI identity (`*IDN?`).

The utilities were written by Petteri Aimonen and are included unchanged; see
[`tools/README.md`](tools/README.md) (English) or
[`tools/README_RU.md`](tools/README_RU.md) (Russian) for attribution and the
source repository.

## 13. Project layout

| Path | Responsibility |
|---|---|
| `platformio.ini` | PlatformIO environment, SPL framework, J-Link settings |
| `src/main.c` | Initialisation order and entry to the state machine |
| `src/system_gd32f30x.c` | GD32F30x system clock setup for 72 MHz IRC8M |
| `src/board_config.h` | Hardware configuration: target, memory map, USART0 resources |
| `src/bootloader.c/.h` | Host protocol, USART0 ISR, state machine, metadata handling, application launch |
| `src/flash_driver.c/.h` | FMC erase and programming wrappers |
| `src/metadata_crc.c/.h` | CRC routine for metadata compatibility |
| `src/lcd.c/.h` | ILI9488 driver, bitmap captions, ten-tile progress bar |
| `src/delay.c/.h` | Blocking SysTick delay |
| `ld/GD32F303CC_NowoBoot.ld` | Linker script with 10 KiB Flash limit |
| `images/captions/*.bmp` | Caption source bitmaps for image2cpp |
| `scripts/post_build.py` | Image publication and size check |
| `tools/*.py` | Host upload utilities |
| `tools/README.md`, `tools/README_RU.md` | Host utility attribution and source repository |
| `.vscode/*.json` | VS Code IntelliSense, launch and extension settings |
| `README.md`, `README_RU.md` | English and Russian documentation |
| `images/*.JPG` | Photos for the recovery example |

Compile-time checks in `board_config.h` validate Flash size, application page
alignment, calibration-page size, metadata/calibration adjacency and the final
page position. Checks in `bootloader.c` validate the packet-count byte width
and the shared receive-buffer capacity.

## 14. Operational notes

- An application upload first erases all 117 pages of the application region,
  regardless of image size. This destroys all data in the 234 KiB window, and
  an abandoned or failed transfer does not restore it. At a typical GD32F303
  page erase time of about 45 ms the erase itself is roughly 5.3 s, before the
  time spent drawing progress and other overhead; the host utility waits up to
  10 s for the ACK after command `0x05`. Measure the actual total time on the
  target board if Flash erase characteristics differ.
- Command `0x02` immediately erases the dedicated calibration page, before
  the packet count. An invalid count or an aborted calibration transfer does
  not restore the previous contents; send this command only when the
  calibration page is to be replaced.
- The host protocol is stop-and-wait. Sending commands or packets before the
  corresponding ACK is not supported.
- The application image must fit the full 234 KiB window; the bootloader
  checks every destination range before programming. Application packet
  counts above 24 are ignored without an ACK, and the bootloader waits for
  another count byte.
- USART0 and its interrupt remain configured when the application starts. The
  application must provide a valid `USART0_IRQHandler` or reinitialise the UART
  for its own use.
- The bootloader turns the LCD backlight on during initialisation and leaves it
  on when the application starts. The display keeps the last bootloader screen
  until the application changes it. The full bar and `LOADING APP` are drawn
  before vector validation. Vector validation determines whether the bootloader
  attempts to launch the application.
- Display updates are synchronous when the caption or filled-tile count
  changes. Repeated updates with the same state are cached and do not touch
  the LCD bus. Actual changes add boot, ACK and exit latency. The application
  progress bar is packet-level. Calibration receives and programs in separate
  byte-based phases; its one-page erase has no intermediate hardware progress.
  Use the UART ACK bytes as the transfer status.
- The bootloader leaves SWD enabled. An application may disable SWD itself.

## 15. License

The original NowoBoot source code and documentation are licensed under the
[MIT License](LICENSE).

The host utilities in `tools/` were written by Petteri Aimonen and remain under
their original [CC0 1.0 Universal](https://github.com/PetteriAimonen/owon-xdm2041-info/blob/main/LICENSE)
license; see [`tools/README.md`](tools/README.md). The GD32F30x SPL components
retain their upstream license notices.
