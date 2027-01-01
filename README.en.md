[日本語](README.md) | English

# pomera-stock

This package lets you use the Pomera DM250's own stock editor and the ATOK Japanese input method from Debian running on the DM250. No reboot is needed: type `pomera` on the console and the stock editor opens.

**The package contains none of the stock software (editor, ATOK, dictionaries or fonts).** A one-time setup reads it from the internal memory of your own Pomera, for use on that same machine. Nothing is written to the internal memory.

This is an unofficial package developed by an individual. It is not connected with KING JIM CO., LTD. or JustSystems Corporation. It comes with no warranty; use it at your own risk.

The editor's own screens are in Japanese. The messages of `pomera` and `pomera-stock-setup` follow `LANG`, but some, such as the progress of the setup, appear only in Japanese.

## Requirements

- A Pomera DM250 (Japanese model) running Debian 13 from an SD card
- At least 400 MB free on the SD card (about 175 MB is used after the setup)
- Stock software Ver. 1.1.0.0, 1.2.0.0, 1.3.0.0 or 1.4.0.0, or a unit that has never been updated (with a newer version the setup shows a note and goes on, but it has not been tested). The Pomera's original system shows the version under 設定 > 本体情報
- A user who is in the `video` group

If you do not have Debian on your Pomera yet, an SD card image for the DM250 is available: https://github.com/yasoteien/pomera-dm250-image/releases/latest

## Installation

### 1. Register the apt repository

If you use the SD card image above or [pomera-kernel](https://github.com/yasoteien/pomera-kernel), the repository is already registered. Go on to step 2.

Otherwise, download the public key and check its fingerprint.

```sh
wget -O pomera-kernel.asc https://yasoteien.github.io/pomera-kernel-apt/pomera-kernel.asc
gpg --show-keys pomera-kernel.asc
```

If the key shown has the fingerprint `E851 1EBF A0BC C987 4407 189F A48C DB2C B35D CF76` (it may be shown without spaces), register the key and the repository.

```sh
sudo install -m 0644 pomera-kernel.asc /usr/share/keyrings/pomera-kernel.asc
sudo tee /etc/apt/sources.list.d/pomera-kernel.sources <<'EOF'
Types: deb
URIs: https://yasoteien.github.io/pomera-kernel-apt/
Suites: stable
Components: main
Architectures: armhf
Signed-By: /usr/share/keyrings/pomera-kernel.asc
EOF
```

### 2. Install the package

```sh
sudo apt update
sudo apt install pomera-stock
```

### 3. Extract the stock editor from your Pomera

Run this once. It takes about five minutes.

```sh
sudo pomera-stock-setup
```

The extracted files go to `/var/lib/pomera-stock/`. If the stock editor itself is a different build, or a file it needs is missing, the setup stops and leaves no extracted files behind; this version of pomera-stock cannot be used then.

Updating the stock software later does not affect the extracted files; the editor keeps working with them. To replace the libraries with the updated ones, run `sudo pomera-stock-setup --force`.

| Command | What it does |
|---|---|
| `sudo pomera-stock-setup` | Extracts the files (does nothing if already set up) |
| `sudo pomera-stock-setup --force` | Extracts them again |
| `sudo pomera-stock-setup --remove` | Deletes the extracted files (your documents stay) |
| `pomera-stock-setup --check` | Reports by exit code whether the setup is done (0 if done, 1 if not) |

## Usage

Log in on the Pomera's own console (the text-only screen) and run the following. `sudo` is not needed.

```sh
pomera
```

| Action | Key |
|---|---|
| Quit and return to Debian | Alt+Esc |
| Menu | menu |
| Save / Open | Ctrl+S / Ctrl+O |

**The menu item 編集終了 does not return to Debian.** It only closes the document. To leave the editor and return to Debian, press Alt+Esc.

If you quit without saving, the unfinished text is kept and restored the next time you run `pomera`.

It cannot be started from:

- **An ssh connection alone**: the same user must be logged in on the console shown on the Pomera's screen.
- **A desktop (XFCE and so on)**: log out to return to the console, or switch to another console, for example with Ctrl+Alt+F2, and log in there.

### Opening a document by name

```sh
pomera ~/Documents/Pomera/draft.txt
```

- Documents outside `~/Documents/Pomera/` can be opened too.
- The document needs an extension of 1 to 3 letters (`.txt`, `.md` and so on) and can be up to 1.5 MB. The file name without the extension can be up to 144 bytes in UTF-8.
- If the file does not exist, a new document is created. If you quit without writing anything, no empty file is left.
- The stock editor saves UTF-8 documents with a byte order mark (BOM). For new documents, and for documents that had no BOM, it is removed when you quit.
- For a file name that starts with `-`, put `--` first: `pomera -- -memo.txt`.

If you quit without saving the document, the changes are kept.

| What you open next | What happens |
|---|---|
| The same document | You go on from where you were |
| Another document | It is not opened. A message asks you to open and save the first document |
| The same document, but another application has changed it | The kept changes are moved to `~/.local/share/pomera-stock/kept-<number>`, and the current document is opened |
| Another document, when the first one has been deleted or moved | The kept changes are moved in the same way, and the document you named is opened |

What is moved to `kept-<number>` is in the stock editor's internal format, and there is no function to get the text out of it. While a document has unsaved changes, it is best not to change it in another application.

Unfinished text from starting `pomera` without a document is kept separately.

### Exit codes

Exit codes of `pomera`:

| Code | Meaning |
|---|---|
| 0 | Ended normally (without a document name, also when unfinished text is kept) |
| 1 | Could not start, or the stock editor ended abnormally |
| 2 | Wrong usage |
| 3 | The named document has unsaved changes |
| 4 | Not opened, because another document has unsaved changes |

Exit codes of `pomera-stock-setup`:

| Code | Meaning |
|---|---|
| 0 | Ended normally |
| 1 | Failed (no `sudo`, not enough space, the stock editor is running, and so on). With `--check`: not set up |
| 2 | Wrong usage |
| 3 | This machine is not supported (a required file was not found or could not be read, or the stock editor itself is a different build) |

### File locations

| Location | Contents |
|---|---|
| `~/Documents/Pomera/` | Documents. Saved as UTF-8 with a BOM when the editor was started without a document name |
| `~/Documents/Pomera/内蔵メモリ` ("internal memory") | Documents written in the Pomera's original system (read-only) |
| `~/Documents/Pomera/内蔵メモリの日記` ("diary in the internal memory") | Diary entries written in the Pomera's original system (read-only) |
| `~/Documents/Pomera_memo/` | Diary entries of the calendar |
| `~/.local/share/pomera-stock/` | Editor settings, unfinished text, and what ATOK has learned |

Diary entries written in the Pomera's original system are imported into `~/Documents/Pomera_memo/` when `pomera` starts. Entries you have rewritten in Debian are not overwritten; the version from the internal memory is put in `~/Documents/Pomera/内蔵メモリの日記（別版）/` ("other versions").

The internal memory links and the diary import work when Debian has the internal memory mounted at `/mnt/pomera-internal`.

### Resetting the settings

To return the display and other settings to their initial state, save any unfinished text, quit the editor and run:

```sh
rm -f ~/.local/share/pomera-stock/sys/sys.bin ~/.local/share/pomera-stock/sys_file/sys.bin
```

## Opening from FDTP

In the file manager [FDTP](https://github.com/yasoteien/fdtp) 1.22 or later, Alt+e opens a document in the stock editor. This works in FDTP running on the Pomera's own console.

- **File list**: opens the document under the cursor.
- **Book mode**: opens the document of the book on screen. For a diary, it opens that day's file.

Save with Ctrl+S and return to FDTP with Alt+Esc. In the book mode, the document is read again and shown at the place where you were. The conditions for documents and the handling of unsaved changes are the same as in "Opening a document by name".

## What does not work

The following functions are not expected to work. To use them, start the Pomera's original system.

- Pomera Link, upload, PC link, Bluetooth keyboards, and updates of the Pomera's software

The following are not possible:

- Copy and paste between the stock editor and Debian applications
- Showing diary entries written in Debian in the calendar of the Pomera's original system
- Using ATOK in other Debian applications

## Sleep, hibernation and power consumption

The Pomera can sleep or hibernate with the editor open, but each was tested only once. Saving your document first is recommended.

In short measurements, power consumption with the editor open was almost the same as with the console alone. To make the battery last longer, dim the screen under 設定 (Settings) → バックライト (Backlight) in the editor. Inverting black and white did not reduce power consumption.

## If it does not start

| Message | What to do |
|---|---|
| run this once first: sudo pomera-stock-setup | Run the setup |
| log in on the machine's own console and run it there | Run it on the Pomera's own console, not over ssh |
| another program (a desktop?) owns the screen | Log out of the desktop, or switch to another console |
| run it as a normal user, without sudo | Log in as your usual user, not as root, and run it |
| `Permission denied` | Add yourself to the `video` group with `sudo usermod -aG video USERNAME`, then log in again |
| only documents with an extension of 1 to 3 letters (.txt, .md) | Check the extension. This also appears when the file name is too long |
| the editor is running: close it first (from the setup) | Quit the stock editor with Alt+Esc first |

## How it works

The stock editor runs in a chroot, and a helper library (`shim.so`) replaces the display and other functions that only the stock kernel has. The screen is drawn through DRM/KMS of Debian's kernel. No kernel changes are needed.

The helper library is made for one particular build of the stock editor. The setup therefore checks the build by SHA-256 and stops if it does not match.

## Security

`/usr/bin/pomera` is a setuid root program. Taking over the screen and the keyboard, mounting and chroot need root privileges, and this method was chosen so that everyday use does not need `sudo`.

- Among ordinary users, only those in the `video` group can execute it. It also checks that the user is logged in on the console shown on the Pomera's screen.
- Root privileges are used to control the screen, keyboard and backlight, to prepare a private mount namespace, for chroot, and to restore the screen at the end.
- Files in the user's directories, such as documents and settings, are read and written with that user's privileges.
- The stock editor runs with the privileges of the user who started it. It is also set so that it cannot gain new privileges (`no_new_privs`).
- The stock editor cannot open the internal memory's device. If the internal memory is mounted, the editor sees it read-only.
- The setup opens the internal memory read-only.

**The chroot is there to show the stock editor the files it needs in their original places. It is not a sandbox that isolates the program for safety.** The stock editor can read and write documents and other files with the privileges of the user who started it. A flaw in a setuid root program can also affect the whole system. If this concerns you, read [pomera.c](pomera.c) before using it.

## Building it yourself

Cross-compile it on amd64 Debian. The compiler is `arm-linux-gnueabihf-gcc`.

```sh
sudo apt install git gcc-arm-linux-gnueabihf libc6-dev-armhf-cross linux-libc-dev fakeroot
git clone https://github.com/yasoteien/pomera-stock.git
cd pomera-stock
./make_deb.sh 1.0.1
```

This makes `pomera-stock_1.0.1_armhf.deb`. Copy it to the Pomera and install it.

```sh
sudo apt install ./pomera-stock_1.0.1_armhf.deb
```

No stock files are needed for the build, and none end up in the package.

## Uninstalling

```sh
sudo apt purge pomera-stock
```

This also deletes the files extracted from your Pomera. `apt remove` leaves them.

Either way, your documents, diary entries and `~/.local/share/pomera-stock/` stay. If you no longer need the settings, the unfinished text and what ATOK has learned, delete `~/.local/share/pomera-stock/`.

## What has been tested

It was tested on one Pomera DM250 (Japanese model, stock software Ver. 1.1.0.0) with Debian 13 and Linux 7.3.10. The tests covered ATOK input and conversion, saving, vertical writing, the outline, split and compare views, the calendar, showing QR codes, and looking up words in the Meikyo Japanese dictionary, among others.

On the same unit, the setup, typing, conversion and saving were also checked with the stock OS root file system (the libraries and commands that the updates replace) of Ver. 1.4.0.0, which are identical to those of 1.3.0.0. The root file systems of Ver. 1.2.0.0 and of a never-updated unit were checked only in a test environment on a PC.

The following have not been tested:

- Small differences from the editor of the product. The program used is an executable found in the internal memory, and it is not known whether it is the same version as the product's
- Long periods of use
- Kernels other than Linux 7.3.10 of pomera-kernel
- The Pomera DM250US and DM200, and other DM250 units
- Looking up words in the dictionaries other than Meikyo, and the scenario view

Please report problems in [Issues](https://github.com/yasoteien/pomera-stock/issues). Include the Pomera model and the version of its stock software, the Debian and kernel versions, the version shown by `dpkg -s pomera-stock`, the message you saw, and the steps to reproduce the problem. Do not attach stock files or documents you do not want to make public.

## About the stock software

The stock editor, ATOK, the dictionaries and the fonts are works of their respective rights holders. They are not included in this repository or in the package.

Extract the stock files from your own Pomera DM250 and use them only on that same machine. Do not give the extracted files to other people or copy them to other devices.

## Disclaimer

This software comes with no warranty. The author is not liable for any damage arising from its use. Back up important documents beforehand.

Please do not contact KING JIM CO., LTD. or JustSystems Corporation about pomera-stock.

## License

The programs written for this project are under the MIT License. The full text is in [LICENSE](LICENSE). It does not cover the stock software extracted from your Pomera.

## Trademarks

"Pomera", "ATOK" and other company and product names mentioned here are trademarks or registered trademarks of their respective owners.
