# Build guide

This guide lists every part needed to build the tracker from scratch and shows
how to put it together. The firmware and online setup are in
[README.md](README.md). This guide covers the hardware and points to the README
for the software steps.

The 3D-print box files are in `hardware/box/`. The box is a hinged clamshell:
the lid swings on a hinge along the back long side, and two finger-tab clasps
on the front hold it shut. It needs no screws or other fasteners. It has the
same zip-tie eyelets on the floor, ceiling, and both long side walls. Its
sizes, print settings, and fit notes are in section 4.

---

## 1. Parts list

### Parts to get

| Part | Qty | Specification | Notes |
| --- | --- | --- | --- |
| LILYGO T-A7670G R2 board with L76K GPS | 1 | SKU **Q425**. ESP32-WROVER-E, A7670G-LLSE LTE modem, and a Quectel L76K GPS module on a small board on the back. Board size 111 × 34 × 19 mm. Four 2 mm mounting holes. | **Must be the "with L76K GPS" version.** The Q380 "without GPS" board will not work with this firmware. Buy from LILYGO or a reseller that lists Q425. |
| Nano SIM with LTE data | 1 | An activated Hologram Hyper IoT SIM, or another data SIM that covers your area. | The board uses a **Nano SIM**, not a Micro SIM. The firmware APN is `hologram`. In the US it tries T-Mobile LTE (`310260`) and then AT&T LTE (`310410`) if auto selection fails. For another carrier, edit the APN and fallback networks in `firmware/tracker/config.h`. |
| Single-cell Li-ion or Li-Po battery | 1 | 3.7 V nominal, 4.2 V maximum. The pack in this build is a 10,000 mAh (37 Wh) Li-Po pouch marked `1160100`, about 11 × 60 × 100 mm. A simpler option is one 18650 Li-ion cell in the onboard holder. | The battery is not included with the board. Do not use a 2-cell pack, LiFePO4, or any pack that charges above 4.2 V. See **Battery options** in section 2 for the connection. |

### Part to print

| Part | Qty | File | Notes |
| --- | --- | --- | --- |
| Box with hinged lid, clasps, and pin | 1 set | `hardware/box/gps_tracker_box.3mf` | Three printed parts: same-size `Base` and `Lid` shells (76.4 × 144.0 × 24.0 mm each) and a `Hinge pin`. Closed box is 88.6 × 144.0 × 48.0 mm with the hinge and finger tabs. 5-lug hinge on the back, 2 easy front clasps, 12 floor eyelets, and 16 side eyelets (all 28 use the same tab style). The inside fits an item 2.5 × 5 × 1.5 in with zip-tie room. No screws. See section 4. |

### Included with the Q425 board

Check the box when it arrives. LILYGO lists these items with the "with GPS"
version. Sellers sometimes pack the kit differently.

| Included item | Qty | What it is for |
| --- | --- | --- |
| LTE FPC antenna | 1 | Thin flat antenna with a U.FL plug. About 700–2700 MHz. Connect it to the **SIM/LTE** socket on the front of the board near the A7670G modem. |
| Active GPS patch antenna | 1 | XY07-GPS ceramic patch, 25 × 25 × 6.5 mm, built-in amplifier, 2.8–3.5 V, 8–12 mA, 58 mm cable, U.FL plug. Connect it to the **GNSS** socket on the back of the board near the L76K. |
| PH2.0 2-pin cable | 1 | Cable for the **solar** input. Not used in this build. Leave the PH2.0 socket empty. |
| 2 × 16-pin headers | 2 strips | Not used. Leave them unsoldered unless you need the pins for another project. |

The SIM card and the battery are **not** included with the board.

### Wiring and mounting supplies

| Item | Qty | Notes |
| --- | --- | --- |
| 3D-printing filament, PLA or PETG | about 100 g | One box set (base, lid, and hinge pin) at 0.2 mm layers, 3 walls, and 20% infill in PLA. The thin walls and floors fill almost solid, so the set uses more plastic than its hollow shape suggests. Print all three parts in the same material. Slice the 3MF to check your printer's exact amount. |
| Flexible hookup wire, 20–22 AWG | As needed | Red and black, about 10 cm. Only needed if the battery pack has no leads or the leads are too short. Do not solder to bare cell tabs. |
| Heat-shrink tube | As needed | 2–3 mm size. Cover any soldered battery joints so they cannot short. |
| Battery disconnect for a `V_BAT` pack | 1 | A 2-pin connector or inline switch rated for at least 2 A. Needed only if you use a pouch pack and want to turn it off; put it where you can reach it when the lid is open. The printed box has no switch hatch. See **Battery options** in section 2. |
| Small cable ties (zip ties) | 8–16 | Up to 3.6 mm wide and 1.8 mm thick. Use the 12 floor eyelets and 16 side eyelets to hold the battery, board, GPS patch, and cables. Ties 250–300 mm long wrap around the 63.5 × 38.1 mm cross-section (for a side pair or a floor eyelet); a loop around the 127 mm length needs about 360–400 mm. Short ties work for cables. See section 4. |
| Thin double-sided foam tape | As needed | Optional. Use it to stop the battery from sliding or to help hold the GPS patch. Do not cover the GPS ceramic face. |
| Optional 1000 µF electrolytic capacitor | 1 | 10 V or higher. Fit across battery + and − near the board only if the board resets when the modem transmits. See README section 9. |

### Tools and software

| Tool or software | Notes |
| --- | --- |
| Computer with a USB-A port | Arduino IDE **2.3.11** and ESP32 core **2.0.17**. Do not update the core. No third-party libraries are needed. On Windows, install the CH9102 USB-serial driver if the board port does not appear. |
| USB-A to USB-C data cable | It must carry data, not just power. Use USB-A to USB-C; avoid USB-C to USB-C cables. Needed for flashing, serial logs, and charging. |
| 5 V USB-A power source | Rated for at least 2 A peak for bench tests and charging. A computer USB-A port works for flashing and serial logs. |
| Multimeter | Check battery voltage and polarity before you connect the pack. |
| Soldering iron, solder, wire strippers, heat gun | Only if you wire a pouch pack to `V_BAT` and `GND`. Use a fine tip and keep the heat brief. |
| Tweezers | For the small U.FL antenna plugs. The box needs no screws or other fasteners. |
| 3D printer or print service | FDM printer with a 0.4 mm nozzle, PLA or PETG, and a bed at least 200 × 155 mm to print all three parts together (layout footprint 188.2 × 144.0 mm). A bed at least 105 × 160 mm can print one shell at a time after you split the layout in your slicer. See section 4. |

### Online services

| Service | Required? | What it does |
| --- | --- | --- |
| Supabase | Yes | Stores the location rows and settings, and runs the function the board calls. Setup is in README section 3. Put the Project URL and **publishable** key in `firmware/tracker/secrets.h`. |
| Hologram Hyper, or another LTE data plan | Yes | Gives the Nano SIM mobile data. Activate the SIM and confirm it has a data plan before the first test. |
| Google Apps Script | No | Adds email commands and the stale-tracker email. You can test uploads, live tracking, and settings without it by using the Supabase Table Editor. Setup is in README section 4. |

### Not needed

* A separate GPS module. The Q425 board already has the L76K.
* Any microSD card. The firmware does not use one, and a card in the slot blocks
  Arduino uploads.
* A separate charger or power switch. The board has USB-C charging and a battery
  switch for the 18650 holder. A pouch pack needs its own disconnect; see
  **Battery options** in section 2.
* A solar panel. It is not part of this build.
* Any Arduino libraries. The sketch uses only the ESP32 core.
* Soldered headers. The 2 × 16-pin headers included with the board are not needed.
* Case screws, magnets, or other fasteners. The printed box has a hinged lid
  and snap clasps; use small cable ties for the parts inside.

---

## 2. Ports and wiring

The board has two U.FL antenna sockets that look the same. Use the right one.

| Connection | Where it goes | Notes |
| --- | --- | --- |
| LTE antenna | U.FL socket marked **SIM** or **LTE**, on the front near the A7670G modem | Push the plug on straight until it clicks. |
| GPS antenna | U.FL socket marked **GNSS**, on the back near the L76K GPS module | Use the **active** GPS antenna. This is not the LTE socket. |
| Nano SIM | SIM slot on the board | Insert it **before** you power the board. |
| USB-C | USB-C socket | Flashing, serial logs, and charging. The board can reset when USB is plugged or unplugged. This is normal. |
| Solar input | PH2.0 2-pin socket | **Leave empty.** Solar charging only. It cannot power the board from a battery. |

A common mistake is connecting the GPS antenna to the LTE socket, or the LTE
antenna to the GPS socket. The GPS socket is on the **back** of the board by the
L76K. `ANTENNA OPEN` in the GPS log means the GPS antenna is not on the GNSS
socket, or the plug is not seated.

### Battery options

Use **one** option. Do not install an 18650 cell and connect an external pack at
the same time.

| Option | Connection | How to turn it off |
| --- | --- | --- |
| 18650 cell in the onboard holder | Put one 18650 cell in the holder with + to + and − to −. | The board switch turns battery power on and off. |
| Pouch pack on `V_BAT` (pack in this build) | Wire the pack's + lead to the `V_BAT` pin and the − lead to a `GND` pin. Keep the leads short, add strain relief, and cover the joints with heat-shrink. | The board switch is bypassed. Use a 2-pin connector or inline switch inside the box so you can disconnect the pack when you open the lid. |

**Do not connect the battery to the PH2.0 solar socket.**

The board has its own battery protection, but a pack with a protection circuit
is still the safer choice.

Power notes:

* Use a 5 V USB-A port or charger. The board needs up to 2 A peak when the modem
  transmits. Low USB voltage can make the board reset.
* The board charges at up to 500 mA. A 10,000 mAh pack charges slowly.
* Use a 5 V USB-A to USB-C cable, not a USB-C to USB-C cable.

---

## 3. Build steps

### Step 1: Check the board and battery

1. Check the board label. It must be the **Q425** version with the small L76K
   GPS module on the back. The A7670G modem alone does **not** have GPS.
2. Measure the battery with the multimeter. It must be a single cell at 3.0–4.2 V
   and 3.7 V nominal.
3. Find the + and − leads. Check them with the multimeter. Do not trust wire
   colors alone.
4. Do not use a cell that is swollen, dented, torn, or wet.

### Step 2: Connect the battery

Choose one battery option from section 2 and connect it there. Check the voltage
and polarity before you connect anything. For a pouch pack, keep the leads short
and add strain relief so the solder joints carry no load. Never use a 2-cell
pack or a cell that charges above 4.2 V.

### Step 3: Fit the SIM and antennas

1. Activate the Nano SIM on a data plan first. Insert it into the SIM slot
   before powering the board.
2. Connect the LTE antenna to the **SIM/LTE** U.FL socket on the front near the
   A7670G.
3. Connect the active GPS antenna to the **GNSS** U.FL socket on the **back** near
   the L76K. Keep the plug straight and do not crush the thin cable.
4. Leave the GPS patch and its cable loose until you fit the box in section 4.
5. Connect both antennas before you power the board.

### Step 4: Set up services and flash the firmware

The software steps are kept in [README.md](README.md) so there is only one copy
to maintain. Do them in this order:

1. **Supabase**: create the free project, run `supabase/schema.sql`, and copy the
   Project URL and publishable key (README section 3). The URL in `secrets.h`
   must end in `/rest/v1/rpc/report`. Never put the Supabase secret key in the
   firmware or in git.
2. **SIM**: activate the Hologram SIM and confirm that it has data. Hologram's
   APN is `hologram`. For another carrier, set its APN and fallback LTE networks
   in `firmware/tracker/config.h`.
3. **Optional email**: set up Google Apps Script if you want email commands and
   alerts (README section 4). Skip it while testing if you do not need email.
4. **Secrets**: copy `firmware/tracker/secrets.example.h` to
   `firmware/tracker/secrets.h`, then fill in the APN, URL, publishable key, and
   device name (README section 6). `secrets.h` is ignored by git.
5. **Flash**: open `firmware/tracker/tracker.ino` in Arduino IDE 2.3.11. Select
   board **ESP32 Dev Module**, your serial port, and upload speed **115200**.
   Use ESP32 core **2.0.17** and install no libraries. Click **Upload**. If
   upload fails, hold **IO0**, press and release **RST**, release **IO0**, and
   upload again.
6. **Optional GPS bench test**: follow README section 5. Raw `$GNGGA` and
   `$GNRMC` lines should appear at once. A fix can take 30–120 s. You should see
   `antenna=OK`, peak signal above about 30 dB-Hz, and lat/lon. Set
   `GPS_SELF_TEST` back to `0` and flash the normal firmware when done.

### Step 5: Test before you close the box

1. Keep the battery connected and plug in USB. Watch Serial Monitor at 115200.
   Confirm `[upload] ok (HTTP 200)` and a new row in Supabase → Table Editor →
   `locations`.
2. Unplug USB. Wait for a report, or leave live tracking on for one minute.
   Check that a new row appears with `battery_v` near 3.7–4.2 V, `rssi_dbm`, and
   a current time.
3. Test the GPS outside with a clear view of the sky. The ceramic patch must
   face up. From a cold start, wait 30–120 s. Check that a row has
   `fix_valid = true`, `lat` and `lon` filled in, and `settings.last_fix_at`
   recent. If rows show `fix_valid = false`, check the GNSS socket and antenna
   placement (README section 9).
4. A new tracker starts in live tracking: it stays awake and sends a report
   every minute. After the test, set a normal check-in rate. With Apps Script,
   email `interval 15`. Without it, change `settings.interval_minutes` in the
   Supabase Table Editor. Changing the interval ends live tracking. Check that
   `alert_hours` is 24 unless you want a different alert limit.
5. Test battery charging with a 5 V USB-A source. Check that the battery voltage
   rises after some time.
6. If the board resets when the modem transmits, check that the battery is
   charged and the leads are short and thick. Fit the optional 1000 µF capacitor
   across battery + and − near the board if the problem remains.

### Step 6: Fit the box and run a final test

Print the box from `hardware/box/gps_tracker_box.3mf` and fit the tracker as
described in section 4. Then take the closed box outside and wait 1–2 minutes.
Confirm new live rows with `fix_valid = true` and the correct position. End live
tracking and set the normal interval before you store or carry the tracker.

---

## 4. Box files

The box is a hinged clamshell with two easy front clasps and zip-tie eyelets on
the floor, ceiling, and both long side walls. The lid swings open on a hinge
along the back long side. The files are in `hardware/box/`:

| File | What it is |
| --- | --- |
| `gps_tracker_box.3mf` | Print file with three objects: `Base`, `Lid`, and `Hinge pin`, laid out for printing. Base and Lid are open-side up. |
| `preview.png` | Picture of the closed box (hinge side) and the print layout. |
| `make_box.py` | Script that makes the 3MF. It needs Python with `manifold3d` and `numpy`. Edit it to change a size or clearance. |

The files were checked in software: the 3MF reads with no errors, all three
parts are watertight and manifold, all 28 eyelet slots and the hinge bores are
open, the pin clears the bores, and a slicer accepts all three parts. A
physical test print is still needed to confirm the hinge, pin, and clasp feel
on your printer.

### Size and features

The box is larger than the old 2.5 × 5 × 1.5 in outside size on purpose, so an
item with those measurements fits inside with room for zip ties.

| Item | Size or detail |
| --- | --- |
| Closed outside size | 88.6 × 144.0 × 48.0 mm (3.49 × 5.67 × 1.89 in), W × H × T, including the 7.8 mm back hinge and the 4.4 mm front finger tabs. The outer shells alone are 76.4 × 144.0 mm in W × H; the hinge adds 7.8 mm at the back and the clasp tabs add 4.4 mm at the front. |
| Base and lid | Same-size outer shells, 76.4 × 144.0 × 24.0 mm each (3.01 × 5.67 × 0.94 in). The lid is full size, not a small cover. When printed, the base is 32.6 mm tall, the lid is 27.4 mm tall, and the pin is 47.8 mm tall. |
| Inside space | 73.2 × 140.8 × 44.0 mm (W × H × T), before eyelets and hinge parts. The side eyelet tabs reach 2.2 mm in from each long wall, so the clear width between them is 68.8 mm. |
| Fit for a 2.5 × 5 × 1.5 in item | The item is 63.5 × 127.0 × 38.1 mm. Centered between the side eyelets, it has 5.3 mm total width to spare. The floor eyelet rows leave 132.0 mm clear length between them, so the item has 5.0 mm length to spare. The inside height leaves 5.9 mm to spare. With one 1.4 mm zip-tie layer on each side, 2.5 mm width, 2.2 mm length, and 3.1 mm height stay free. |
| Walls | 1.6 mm on the sides and ends, 2.0 mm floors. Outer corner radius 6 mm, inner radius 4.4 mm. |
| Hinge | 5 alternating lugs along the middle of the back long side (3 on the base, 2 on the lid), each with a 45° support gusset. A printed 2.6 mm pin goes through the 3.0 mm bores and has a 5.4 mm head. The pin is 47.8 mm long overall. It has a head on one end only, so secure the far end with a small drop of glue or a piece of tape after you push it in. A 2.5–2.9 mm metal rod or cut nail, 46–48 mm long, also works as a spare. |
| Clasps | 2 easy clasps on the front long side, at 38 and 106 mm from one end. Each has a 1.0 mm spring tongue outside the wall, a snap bump that clicks into a 0.6 mm groove in the lid, and a 3.0 mm finger tab (2.5 mm tall) that you pull outward to open. The tongue tip flexes about 0.25 mm. |
| Fasteners | None. The hinge pin is printed. No screws, magnets, or threaded inserts. |
| Floor and ceiling eyelets | 12 total: 6 on the base floor and 6 on the lid ceiling, in two rows of three near the ends. Clear span between the rows is 132.0 mm. Each tab is 9 × 2.4 × 8 mm with a 4.4 × 2.4 mm slot, and the slot centre sits 5 mm from the floor or ceiling. Each floor tab stays 2.0 mm from the end wall so a tie can pass through the slot on both sides. |
| Side eyelets | 16 total: 8 on the base and 8 on the lid, 4 on each long wall of each half in two pairs. They use the same 9 × 2.4 × 8 mm tab with a 4.4 × 2.4 mm slot. Each tab is embedded 0.2 mm into the wall and reaches 2.2 mm into the cavity. The two tabs in a pair are 12 mm apart, at 38 and 106 mm from one end. Matching 4.4 × 2.4 mm slots cut through both long walls. |
| Water resistance | No. The box is not sealed and has open eyelet slots. Keep it out of rain, or put it in a waterproof bag. |

The floor eyelets are in two rows of three near the two ends of each half. The
base eyelets stand up from the floor; the lid eyelets hang down from the
ceiling when the lid is closed. Keep parts and wires out of those end strips
(about 6 mm wide at each end), or use the eyelets to hold them.

All 28 eyelets use the same tab and slot, including the 16 side eyelets. The
side eyelets sit on the inside of both long walls in pairs, 12 mm apart. Each
side eyelet lines up with a slot through the wall. To hold a part with a side
pair, push a tie in through one wall slot and eyelet, wrap it around the part,
then push it out through the other eyelet and wall slot of the pair. Pull the
tie tight and close it on the outside of the box. A 250–300 mm tie is long
enough to go around the 63.5 × 38.1 mm cross-section; a loop around the 127 mm
length needs about 360–400 mm. The pairs sit at 38 and 106 mm from one end, so
you can strap across the 2.5 in item in two places on each long side. The base
side eyelets are near the floor; the lid side eyelets are near the ceiling.

To hold a part with the floor eyelets, thread a tie through a slot, loop it
around the part, and close the loop. Use one tie at each end of a long part, or
two ties side by side. You can also loop a tie through one eyelet to anchor a
cable.

### Print the box

Print all three parts with no supports. The base and lid print open-side up.
The 3MF places Base, Lid, and the pin side by side: the base is on the left
with its hinge lugs on the left and its clasp tongues on the right, the lid is
in the middle, and the pin stands upright on its head on the right. The gaps
are 5 mm. The values below are a good starting point:

| Setting | Value |
| --- | --- |
| Printer | FDM, 0.4 mm nozzle |
| Material | PLA or PETG. Print all three parts in the same material. |
| Layer height | 0.2 mm |
| Walls (perimeters) | 3 |
| Infill | 20% |
| Supports | None |
| Bed | At least 200 × 155 mm for all three parts together (layout footprint 188.2 × 144.0 mm). For a smaller bed, split the layout in your slicer and print one shell at a time on a bed at least 105 × 160 mm. |
| Filament | About 100 g of PLA for the set (base about 50 g, lid about 49 g, pin about 1 g) at 0.2 mm layers, 3 walls, and 20% infill. The walls and floors are thin, so the slicer fills much of them solid. Slice the 3MF to check your printer. |

### Fit and assembly

1. Print the base, lid, and pin. Before you load the electronics, line up the
   hinge lugs and push the pin through from one end. Trim any rough spots in
   the hinge bores or on the pin with fine sandpaper first. The pin has 0.2 mm
   of radial clearance in the bores and should slide in by hand. It has a head
   on one end only: after you push it in, put a small drop of glue on the far
   end, or tape over the far end, so the pin cannot slide back out. If the
   printed pin snaps along its layer lines, a 2.5–2.9 mm metal rod or a cut
   nail about 46–48 mm long works instead.
2. Close the lid: swing it down on the hinge and press the front edge until
   both clasps click. To open it, pull the two front finger tabs outward
   together, then lift the lid. If the clasps are too tight, lightly sand the
   bumps or the groove edges. If they are too loose, put a small piece of tape
   in each groove. To change the fit in the model, edit `SNAP_OVERLAP`,
   `SNAP_GAP`, or `GROOVE_DEPTH` in `make_box.py` and run it again. If the hinge
   is tight, make `PIN_D` smaller or `HINGE_BORE_D` larger.
3. Put the item to carry (up to 63.5 × 127 × 38.1 mm) between the two floor
   eyelet rows and between the side eyelet tabs. Hold it with ties through the
   floor eyelets, with ties through a side eyelet pair, or with thin foam tape.
   Do not let metal parts press into the battery pouch.
4. Keep the battery and board clear of the seam, the lid eyelets, and the lid
   side tabs. Check that no wire is pinched when the lid clicks shut, and that
   no wire crosses a side slot where a tie could cut it.
5. For a pouch pack, put its 2-pin connector or inline switch where you can
   reach it when the lid is open. The box has no separate switch hatch. An
   18650 build uses the switch on the board.
6. The box has no USB-C port cutout. Open the hinged lid to reach the USB-C
   port, the battery connector, or the board switches. Check that the antenna
   cables and battery leads move freely when the lid opens.
7. Put the GPS patch against a plastic face with the ceramic side toward the
   sky: the lid is a good place. Hold it with a cable tie or thin foam tape. Do
   not put metal screws, foil, carbon-filled parts, or the LTE antenna above
   the ceramic face.
8. Keep the LTE antenna flat and away from the GPS patch and the battery. Route
   both antenna cables in gentle curves. Keep the U.FL plugs seated and add
   strain relief so a pulled cable cannot pull a plug.

### Check the fit before printing

The inside size is 73.2 × 140.8 × 44.0 mm. The side eyelet tabs reduce the
clear width at the walls to 68.8 mm, and the floor eyelet rows leave 132.0 mm
between them. An item 2.5 × 5 × 1.5 in (63.5 × 127 × 38.1 mm) centered between
the side eyelets and floor rows fits with room for one zip-tie layer, as the
table above shows.

For the tracker parts:

* **Board plus pouch pack:** the Q425 board is 19 mm thick and the 10,000 mAh
  pouch pack is about 11 mm thick. The stack is about 30 mm, which leaves about
  14 mm above it. The GPS patch is 6.5 mm thick, so the board, pack, and patch
  fit in one stack with about 7.5 mm to spare. The board (111 × 34 mm) and pack
  (about 100 × 60 mm) fit on the 68.8 × 140.8 mm clear floor between the eyelet
  rows and side tabs.
* **Board with an 18650 cell:** the board and cell are one 19 mm thick unit, so
  there is more room above it for the other parts.
* **Your own item:** if it is 2.5 × 5 × 1.5 in or smaller, it fits between the
  floor eyelet rows and the side eyelet tabs. The hinge lugs and clasp tongues
  stay outside the shell, and the front lid grooves leave 1.0 mm of the 1.6 mm
  wall in place.
* If your part is larger than these sizes, change `W`, `H`, and `T` in
  `make_box.py` before you print. The outside size changes with it. Keep room
  for the side eyelet tabs (4.4 mm total) and the item.

The box outside is 76.4 × 144.0 × 48.0 mm for the shells, and 88.6 mm wide
across the hinge and finger tabs. It is larger than the old 2.5 × 5 × 1.5 in
box on purpose, so an item of that size fits inside. Dry-fit your parts first.

---

## 5. Build checklist

- [ ] Board is the Q425 version with the L76K GPS module on the back.
- [ ] SIM is Nano size, activated, and inserted before power-on.
- [ ] Battery is a single 3.7 V cell, checked for polarity and not damaged.
- [ ] Battery is connected as in **Battery options** in section 2, not to the
      solar socket.
- [ ] LTE antenna is on the SIM/LTE socket.
- [ ] Active GPS antenna is on the GNSS socket.
- [ ] `secrets.h` has the Supabase URL and publishable key, and is not tracked by
      git.
- [ ] Battery-only test produced a row with `fix_valid = true` and lat/lon.
- [ ] Live tracking was ended and a normal interval plus 24 h alert were set.
- [ ] Box is printed from `hardware/box/gps_tracker_box.3mf`; Base, Lid, and
      Hinge pin use the same material, the pin is through the hinge, and the
      clasps open and close without forcing.
- [ ] Battery, board, and GPS patch are held with cable ties or tape; no wire
      is pinched at the seam; the GPS ceramic face points up under plastic.
- [ ] Box rules in section 4 are met, and the final outdoor test produced
      correct live rows.

---

## 6. Sources and more detail

* [LILYGO product page: T-A7670E/G/SA R2](https://lilygo.cc/en-us/products/t-sim-a7670e)
  — choose **T-A7670G R2 With L76K GPS [Q425]**.
* [LILYGO wiki: T-A7670X](https://wiki.lilygo.cc/products/t-sim-series/t-a7670)
  — board size, mounting holes, Nano SIM, pinout, schematic.
* [LILYGO board notes](https://github.com/Xinyuan-LilyGO/LilyGo-Modem-Series/blob/main/docs/en/esp32/a7670-esp32/README.MD)
  — Q425 model list, battery and solar rules, antenna names, charging limits.
* [Project README](README.md) — Supabase, Apps Script, firmware, GPS check, tests,
  and troubleshooting.

Safety: use a protected single-cell pack. Never charge a Li-ion cell below 0 °C.
Do not use a swollen or damaged cell. Do not leave the first charge unattended.
Only track property you own or people who have agreed to it.
