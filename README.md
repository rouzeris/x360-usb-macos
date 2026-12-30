# Xbox 360 wireless co-op on macOS

In Kingdom Two Crowns, one of us could stop the other player just by moving a stick. One recording showed a held direction dropping to zero for nearly six seconds. The receiver still worked when we read it directly.

This project gives each player a separate USB input stream inside the game. It builds a local copy from your Steam installation and leaves the original alone.

| Game | What we've checked |
| --- | --- |
| [Kingdom Two Crowns](adapters/kingdom-two-crowns) | The private build reached gameplay with both pads connected through Rewired. Simulated tests covered simultaneous movement, sprint triggers and D-pad releases. |
| [ROUNDS](adapters/rounds) | Experimental. InControl detected two pads in an earlier build. The shared launcher passed offline checks. A two-player match still needs testing. |

## Try it

You'll need an Xbox 360 wireless receiver with USB ID `045e:0719`, a matching Steam build and a Mac with Python 3.9+ and Xcode Command Line Tools. Tested on Apple silicon with macOS 26. Keep the checkout on the same APFS volume as the game.

From the repo directory, run the build for your game. It downloads and verifies libusb 1.0.30, compiles the adapter and runs a controller test without touching the receiver.

```sh
python3 build.py kingdom-two-crowns
./play kingdom-two-crowns --check
```

For ROUNDS, substitute `rounds`. For another Steam library, pass `--app "/path/to/Game.app"` to the build. If the version check fails, stop there. A game update can move the input settings.

Quit Steam completely, then run

```sh
./play kingdom-two-crowns
```

Leave Terminal open. The game claims the receiver first, then starts Steam for login. Wake both pads and look for **USB OK**. If Steam asks to launch a second copy, cancel. The local copy can use your normal saves.

While the game is open, it has exclusive use of the receiver. If Steam can't see the pads afterward, unplug the receiver for five seconds and reconnect it with Steam open. To uninstall, delete the checkout, including its local `build/` folder. Keep the game copies and logs private.

## Port another game

Copy this prompt into your coding agent and fill in the game name.

```text
Port this repo to [GAME] on my Mac. Inspect my installed copy read-only.
Identify the input library and check whether the Unity launcher in src/main.cpp
fits this build. Explain any incompatibility before editing.

Work in adapters/<game>/ and a private build directory. Reuse src/receiver.hpp.
Verify the exact game files and input settings before patching a copy. Never
reuse another game's offsets. Leave Steam settings, saves and installed games
alone. Keep Steam login intact. Ask before quitting Steam or taking the receiver.

Test opposite stick holds, independent releases, both sprint triggers, D-pad
releases and reconnects. Report which checks ran offline and which ran in-game.
Keep game files, logs, personal paths and account details out of Git.
```

## Credits

The [GamepadBridge contributors](https://github.com/DerGeorg/GamepadBridge-xbox-mac/tree/b46705268c254dc6306c74c3c7ee5438d8c73b64/src) wrote the two packet and state headers in `vendor/`. This project uses [libusb](https://github.com/libusb/libusb) for USB access. The source here is [GPL-2.0-or-later](LICENSE). Bring your own game files.
