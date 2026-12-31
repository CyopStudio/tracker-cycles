# Upcoming Changes (Beta / Unreleased)

> **ℹ️ Note:** The features and fixes listed below have been merged since the **[v1.1.1](CHANGELOG.md)** stable release. They are **not yet in the stable release download**, but you can try them today via the **[Latest Beta Builds](README.md#latest-beta-builds)**.
>
> Looking for what's included in the current stable release? See **[`CHANGELOG.md`](CHANGELOG.md)**.

---

### Added

* **Built-in `CP303` Synth (Original Tracker, experimental)**
	* The first synth on the Original Tracker: one mono TB-303 style synth as instrument **`S1`**, after the 16 MIDI instruments, with the same sound code and patch files as the `CP303` plugin of the Tracker+ and Mini.
	* **`Instrument Params`** opens its own screen while `S1` is selected: all parameters, level, pan, reverb / delay send, 11 built-in patches, saving patches of your own to `/System/Synths/Patches/CP303`. Patches in the `TB303` folder of CE303 1.2.0b are listed as well.
	* Overlapping notes slide, a velocity of 101 or more is an accent. The step effects `a`-`f` are cutoff, resonance, env mod, slide, accent and octave. The last three only count for the step that they are on.
	* **`Gate Len`** on its screen: how long pattern notes last, 5 to 100 % of a step (50 % at first) or **`Full`**, until the next note. A note lasts until the next one if that slides; the gate length step effect goes first.
	* Held notes die away in a fixed 3 to 4 seconds, as on a TB-303, whatever Decay is. A slide goes on with the volume of the note before it. At its end a note goes on for 8 ms and fades in 8 more.
	* Step effect `d` also ties: 16 to 63 (such as 32) holds the note of its step past `Gate Len`, until the next note or note off; 80 to 111 (such as 96) slides and ties. The other values from 64 on only slide, as before.
	* Left out with `make original TB303=0`.
* **USB Bus Speed Selector & 2-Channel Stereo USB Audio Modes** (Tracker+ & Tracker Mini)**
	* **`Config → USB → Speed`**: Choose between **`High-Speed`** (`480 Mbps`, default, required for 28-channel USB Audio) and **`Full-Speed`** (`12 Mbps`, for improved compatibility with embedded/portable USB hosts such as the Teenage Engineering OP-XY).
	* **2-Channel Stereo USB Audio Output**: Added **`Output (2 out)`** and **`In/Out (2 in, 2 out)`** alongside the 28-channel multitrack modes so Tracker+ and Tracker Mini can stream stereo Master L/R audio in both High-Speed and Full-Speed modes.
	* **Reordered `Config → USB → Audio` List (Tracker+ & Tracker Mini)**: If you previously saved a 28-channel USB Audio mode on v1.1.x, re-select your preferred mode once after updating.
	* **Developer USB Debug Logging (`-DUSB_DEBUG_LOG`)**: Added opt-in `make mini-usb-debug` / `make plus-usb-debug` targets that log USB enumeration, control transfers, hardware port registers, and audio/MIDI stats to `/usb_debug.log` (see [`docs/developer_guide.md`](docs/developer_guide.md)).

### Changed & Fixed

* **Fixed Static Bursts During SD Sample Preview (All 3 Devices)**: Fixed an issue where previewing samples from the SD card (especially when adjusting `Start` on the Sample Loader crop/import screen with high-bitrate or 24-bit WAV files) could briefly play a burst of static noise before the audio recovered. [Bug Report](https://backstage.polyend.com/t/sample-import-preview-distortion/6100).
