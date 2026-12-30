<img src="uwp/assets/Square150x150Logo.png" width="96" alt="Duskbeam logo">

# Duskbeam

Play your PS5 or PS4 on your Xbox, over your home network. Duskbeam works on Xbox consoles from the Xbox One onwards:
Xbox One, One S, One X, Series S and Series X. The Xbox must be in **Developer Mode**.

Duskbeam is an unofficial, experimental app built on the [chiaki-ng](https://github.com/streetpea/chiaki-ng) protocol
library. It is not affiliated with or endorsed by Sony, Microsoft or the chiaki-ng project.

It has been tested on an Xbox Series S with a PS5. Reports from other Xbox models and from PS4 owners are welcome.

## Install

You need one file, and it contains everything the app uses.

1. Download `Duskbeam_….msix` from [Releases](https://github.com/ryanarunll7-svg/Duskbeam/releases). If there is no
   release yet, see [Build it yourself](#build-it-yourself).
2. Put the Xbox in Developer Mode by following
   [Microsoft's steps](https://learn.microsoft.com/windows/uwp/xbox-apps/devkit-activation).
3. In Dev Home on the Xbox, turn on remote access and set a username and password. Open the address it shows
   (`https://<xbox-ip>:11443`) in a browser on your computer. The browser warns about the certificate because the page
   comes from your own Xbox.
4. Choose **Add**, drag the `.msix` onto the page, then choose **Next** and **Start**. If it asks for dependencies, there are none.
5. In Dev Home, highlight Duskbeam, press View, and set its **type to Game**. The default "App" type gets fewer
   resources and may not play 1080p at 60 fps.

To update, install the newer file the same way without removing the old one. Your pairing and settings stay.

## Pair with your console

1. On the PS5, turn on Settings > System > Remote Play. For a PS4, first set **Console type** to PS4 in Duskbeam's settings.
2. Get your PSN account ID (12 characters). On a computer with Python and the `requests` package, run
   `scripts/psn-account-id.py` from this repository. It asks you to sign in to Sony in your own browser.
3. The large button on Duskbeam's home screen leads through the rest: **Search**, **Enter ID**, then **Enter PIN**.
   The PIN comes from Remote Play > Pair Device on the PS5, or Settings > Remote Play Connection Settings > Add Device on a PS4.
4. Choose **Connect**.

A USB keyboard works in the text fields. You can also create `chiaki.ini` on a computer and upload it with the
Device Portal file explorer to this app's `LocalState` folder:

    host=192.168.1.20
    account_id=XXXXXXXXXXX=

The same folder holds `chiaki-xbox.log`. `chiaki.ini` contains your pairing keys after registration,
and the log may contain network details, so do not post either publicly.

## Controls

| Xbox | PS5 |
|---|---|
| A / B / X / Y | Cross / Circle / Square / Triangle |
| LB, RB, LT, RT, sticks, D-pad | L1, R1, L2, R2, sticks, D-pad |
| Menu | Options |
| View (tap or hold) | Touchpad click |
| View + Menu | PS |
| View + LB | Create (Share) |
| View + D-pad | Touchpad swipe |
| Hold View+Menu+LB+RB for 1 s | Disconnect |

## Not included

Internet play through PSN, HDR, microphone, free touchpad movement, motion (Xbox pads have no gyro),
adaptive triggers and DualSense haptics, software video decoding.

## Settings

Resolution (360p to 1080p), frame rate, video format, bitrate, stream statistics, rest mode on disconnect and console
type (PS5/PS4). The app can also type into the console's own on-screen keyboard.

**HEVC** is the default for PS5 and gives the better picture. A PS4 only sends H.264, and the original Xbox One cannot
decode HEVC, so Duskbeam uses H.264 in both cases.

## If it is unstable

Turn on **Stream statistics** in Settings and try 720p with automatic bitrate first, then raise one setting at a time.
On Wi-Fi, use the 5 GHz band for both consoles. When data is lost, the picture holds for a moment and then recovers;
if that happens often, lower the bitrate. A wired connection for either console helps.

## Build it yourself

**On a Windows 10/11 PC:** download `BUILD-ON-WINDOWS.cmd` and double-click it. It needs 64-bit Windows and about 40 GB
free on C:, installs Microsoft's free Visual Studio 2022 Build Tools, and keeps everything else in `C:\ChiakiBuild`.
The finished package appears in a `Duskbeam` folder on the desktop. Run the same file again to retry or update.

**On GitHub:** fork this repository, open the fork's **Actions** tab, choose **Build Xbox package** and **Run workflow**.
The first run compiles FFmpeg and OpenSSL and is slow. Download the `Duskbeam` artifact and unzip it to get the `.msix`.

## Licence

chiaki-ng is AGPL-3.0 with an OpenSSL exception (see `COPYING` and `LICENSES/`). This port is under the same terms.
If you give the package to someone else, give them the source too.
