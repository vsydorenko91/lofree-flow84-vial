# Source and notices

The combined firmware is distributed under [GNU GPL version 2](../LICENSE). Keep the original file notices. MIT files and the browser protocol reused from [lofree-flow-via](https://github.com/vsydorenko91/lofree-flow-via) use the [MIT notice](flasher-MIT.txt).

| Component | Purpose | License |
|---|---|---|
| [Vial QMK](https://github.com/vial-kb/vial-qmk/tree/dd43959ae5c08d8a28d38a1acf7b04e86b14a344) | Key processing and Vial | GPL v2 |
| [Vial GUI](https://github.com/vial-kb/vial-gui/tree/aef8222a2d0429a183b2ed692d5f9efcfd383f08) | Host profile tools and tests | GPL v2 |
| [micro-ecc](https://github.com/kmackay/micro-ecc/tree/3345d505ad0b4e677230fe82eef95fc0c4652a4f) | Pairing | [BSD](micro-ecc.txt) |
| [tiny-AES-c](https://github.com/kokke/tiny-AES-c/tree/23856752fbd139da0b8ca6e471a13d5bcc99a08d) | AES | [Unlicense](tiny-aes.txt) |

These projects served as references for the Logi Bolt support: [Solaar](https://github.com/pwr-Solaar/Solaar), [EC34](https://github.com/chandler5314/ec34-4in1) and [logi-bolt-receiver](https://github.com/kolezka/logi-bolt-receiver). Logi Bolt is a trademark of Logitech. The drawing of a receiver in this project is my own.

The build adds a cooperative scheduling call to the generated copy of micro-ecc. [build.py](../build.py) contains the change and all pinned revisions. The release source bundle contains the firmware sources and required upstream trees. The installed compiler and Python packages are separate build tools.
