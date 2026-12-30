<img src="uwp/assets/Square150x150Logo.png" width="96" alt="Duskbeam logo">

# Duskbeam

Play your PS5 or PS4 on an Xbox Series S in Developer Mode. Duskbeam is an unofficial, experimental app built on the
[chiaki-ng](https://github.com/streetpea/chiaki-ng) protocol library. It is not affiliated with or endorsed by Sony,
Microsoft or the chiaki-ng project.
**Home network only, PS5 or PS4. It builds on Windows 10 and has been used on an Xbox Series S with a PS5.**

## 1a. Build it on a Windows 10/11 PC

Download `BUILD-ON-WINDOWS.cmd` and double-click it. It needs 64-bit Windows and about 40 GB free on C:, installs
Microsoft's free Visual Studio 2022 Build Tools, and keeps everything else in `C:\ChiakiBuild`.
The finished package appears in a `ChiakiXbox` folder on the desktop. Run the same file again to retry or update.

## 1b. Or build it with GitHub Actions


1. Create an empty repository on github.com (private is fine).
2. In Terminal, inside this folder:

       git init -b main && git add . && git commit -m "Xbox port"
       git remote add origin https://github.com/YOUR_NAME/YOUR_REPO.git
       git push -u origin main

   Use git rather than browser drag-and-drop: Finder hides the `.github` folder.
   If the push is rejected for the workflow file, your token needs the `workflow` scope.
3. Open the repository's **Actions** tab. The push starts "Build Xbox package".
   The first run compiles FFmpeg and OpenSSL and is slow.
4. Download the `ChiakiXbox-package` artifact and unzip it.

Private repositories have a limited free allowance of Actions minutes, and Windows minutes use it faster.

## 2. Install it

1. Put the Series S in Developer Mode (needs a Microsoft developer account; follow Microsoft's activation steps).
2. In Dev Home, enable remote access, set a username and password, and open the shown `https://<xbox-ip>:11443`
   address in a browser on the Mac (accept the certificate warning for your own console).
3. **Add** an app: choose the `Duskbeam_….msix`, then add `Microsoft.VCLibs.x64.14.00.appx` as its dependency.
4. In Dev Home, highlight the app, press View, and set its **type to Game**. The default "App" type gets
   fewer resources and may not decode 1080p60.

## 3. Pair with the PS5

1. PS5: Settings > System > Remote Play, turn it on.
2. Get your PSN account ID (base64, 12 characters) on the Mac with `scripts/psn-account-id.py`
   from the original chiaki-ng source (needs `python3` and `requests`; it asks you to sign in to Sony).
3. In the app, the large button on the home screen leads through the setup: **Search**, **Enter ID**, then on the PS5
   choose Remote Play > Pair Device and use **Enter PIN** in the app for the 8-digit PIN.
4. **Connect**.

A USB keyboard works in the text fields. You can also create `chiaki.ini` on the Mac and upload it with the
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
type (PS5/PS4). The app can also type into the console's own on-screen keyboard. For a PS4, set Console type to PS4
before pairing and use
Settings > Remote Play Connection Settings > Add Device on the console.

## If it is unstable

Turn on **Stream statistics** in Settings and try 720p with automatic bitrate first, then raise one setting at a time.
On Wi-Fi, use the 5 GHz band for both consoles. When data is lost, the picture holds for a moment and then recovers;
if that happens often, lower the bitrate. A wired connection for either console helps.

## Licence

chiaki-ng is AGPL-3.0 with an OpenSSL exception (see `COPYING` and `LICENSES/`). This port is under the same terms.
If you give the package to someone else, give them the source too.
