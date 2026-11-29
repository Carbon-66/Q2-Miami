# Q2A Miami

An open-world driving game set in the real Miami, running on the Shanling Q2 as a Q2 Pod card game. Drive, walk, take taxi fares and stay ahead of the police across a full-size city built from real map data. It's a port of an open-world game that boots straight from UEFI. The original source is at [github.com/eklavya-raj/gta6-uefi](https://github.com/eklavya-raj/gta6-uefi).

## Install

1. Copy the `.miami` folder to the root of the card. On a Mac, press ⌘⇧. in Finder to see dot-folders.
2. Eject the card and open **Library → Games → Q2A Miami**.

## Controls

| Control | On foot | Driving | On the map |
| --- | --- | --- | --- |
| **Thumb on the screen** | Walk | Gas | Drag to move, tap for a waypoint |
| **Lift the thumb** | Stop | Brake to a halt | |
| **Slide it down** | Back off | Brake, then reverse | |
| **Slide it sideways** | Swing the camera | Swing the camera | |
| **Wheel** | Turn | Steer (keep spinning to keep turning) | Zoom |
| **Centre** | Fire | Handbrake | Waypoint at the cross |
| **Play/Pause** | Get in a car or boat | Get out | Clear the waypoint |
| **Previous** | Map | Map | Close the map |
| **Next** | Next weapon | Taxi fares on/off (in a taxi) | |
| **Return** | Camera behind you | Camera behind you | Close the map |
| **Hold Return** | Quit | Quit | Quit |

### Controller

An Xbox controller (or another Bluetooth gamepad) works through [Devices](https://github.com/DiamondBond/q2-devices), which the App Store installs with the game. Pair it in **System settings → Bluetooth**. The Q2's own controls keep working alongside it.

| Controller | On foot | Driving | On the map |
| --- | --- | --- | --- |
| **Left stick, D-pad** | Walk and turn | Steer | Move the map |
| **Right stick** | Camera | Camera | |
| **RT** | Fire | Gas | Zoom in |
| **LT** | | Brake, then reverse | Zoom out |
| **A** | Fire | Handbrake | Waypoint at the cross |
| **Y** | Get in a car or boat | Get out | Clear the waypoint |
| **X** | | Taxi fares on/off (in a taxi) | |
| **LB / RB** | Previous / next weapon | | |
| **Right stick click** | Camera behind you | Camera behind you | |
| **View, Menu** | Map | Map | Close the map |
| **B** | | | Close the map |
| **Xbox button** | Return (hold to quit) | Return (hold to quit) | |

## Features

- All of Miami's streets, buildings, parks and coast, from real map data
- Cars, boats, traffic, people, taxi fares, weapons and a five-star wanted level
- Day and night, with sky, clouds and street lights
- A map with waypoints and a GPS route on the radar
- Xbox and other Bluetooth controllers, through Devices
- Full screen, with the HUD kept clear of the screen's rounded corners
- Uses both of the Q2's cores; about 30 fps on a Q2
- Loads in about 4 seconds and uses about 30 MB of memory

**Options:** an empty file in `.miami` changes a setting.

| File | What it does |
| --- | --- |
| `quality-high` | Renders at the screen's full 375 × 320 instead of 250 × 213. Sharper, slower. |
| `quality-low` | Renders at 188 × 160. Faster. |
| `controls-drag` | An older layout: drag up for gas, a quick tap gets in or out. |
| `controls-stick` | An older layout: the touchscreen steers and the wheel swings the camera. |

`miami.log` in the same folder records each run, including the frame rate.

## Building

```sh
./build.sh        # the card folder, in dist/.miami
./test/run.sh     # tests on a PC with a fake Q2 screen
```

Needs `clang`, `ld.lld` and `python3`.

## Credits

Original game: [github.com/eklavya-raj/gta6-uefi](https://github.com/eklavya-raj/gta6-uefi). Map data © OpenStreetMap contributors (ODbL), with Miami-Dade County open data, NOAA lidar and USDA NAIP aerial photos. People: MakeHuman (CC0). Full credits are in `MAP_DATA.txt` and `PEOPLE_DATA.txt`.
