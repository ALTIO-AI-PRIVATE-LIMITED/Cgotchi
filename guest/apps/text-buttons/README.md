# Text Buttons

Big buttons on the CGotchi (two by default, up to six). Each one types a saved text, as a Bluetooth keyboard, into every computer
paired with the Gotchi. Two computers can be connected at the same time (for example a Mac mini and a
MacBook), and a press types into both.

Needs firmware from this branch: the Bluetooth keyboard keeps two computers connected and sends every key to
both.

## Set up

1. Flash the Host firmware from this branch, then install the App:

   ```sh
   python3 tools/micropixel --transport usb run guest/apps/text-buttons --no-follow
   ```

2. Open **Text Buttons** on the Gotchi.
3. On the first Mac: **System Settings > Bluetooth**, connect **CGotchi**. If the Keyboard Setup Assistant
   opens, pick **ANSI (US)**.
4. Do the same on the second Mac. The Gotchi keeps advertising until two computers are connected.

## Use

- Each press types the text and then presses Enter.
- Tap a button, or press **VOL-** (button 1) / **VOL+** (button 2).
- Each Mac types into whatever window has focus.

## Change the texts from a Mac

The Gotchi must be on Wi-Fi (its address shows at the bottom of the screen) with Text Buttons open. From
either Mac, on the same network:

```sh
python3 guest/apps/text-buttons/mac/textbuttons.py                        # show the buttons
python3 guest/apps/text-buttons/mac/textbuttons.py set 1 "Good morning!"
python3 guest/apps/text-buttons/mac/textbuttons.py set 2 "git pull"        # Enter is pressed after every text
python3 guest/apps/text-buttons/mac/textbuttons.py name 1 "Greeting"       # label on the button
python3 guest/apps/text-buttons/mac/textbuttons.py count 4                 # show 4 buttons (1-6)
python3 guest/apps/text-buttons/mac/textbuttons.py edit                    # asks for each text
```

The script needs only the Python that ships with macOS. It finds the Gotchi with Bonjour; if that fails, add
`--host <ip>`. To shorten the command, add an alias to `~/.zshrc`:

```sh
alias textbuttons="python3 ~/path/to/textbuttons.py"
```

Texts are saved on the Gotchi (up to 600 characters each) and survive a restart. Only US-keyboard characters
are typed; anything else (emoji, accented letters) is skipped.
