# Pengu on iPhone

The preview builds from the same qmake project and resources as Android.
It uses a private save on the phone. The preview has no notification
scheduler, camera QR scanner or automatic updates. Keep your existing
installation and save backed up when testing updates.

## Get the preview from GitHub

1. Open the repository's Actions tab and choose **Pengu iOS**.
2. Select a successful run for the desired commit on `ios-preview`.
3. Download **Pengu-iOS-unsigned** under **Artifacts** and unzip it once.
4. Sign `Pengu-unsigned.ipa` for the target device with an iOS signing
   and installation tool. Downloading the file alone will not install it.
   Keep Apple credentials on your own computer, outside the repository.

Only pushes to `ios-preview` trigger this workflow automatically. It has
read-only repository access and uses no signing secrets. The existing
release workflow stays separate.

## Build on a Mac

Install Xcode and matching Qt kits for macOS and iOS. From the repository
root, adjust the Qt path if needed and run

```sh
IOS_QMAKE="$HOME/Qt/6.10.2/ios/bin/qmake" bin/ios-build
```

The script verifies the device platform and arm64 executable, then packages
`Payload/pengu.app` in `build/ios/Pengu-unsigned.ipa`. To use Xcode for
development signing, open `build/ios/pengu.xcodeproj`, select your signing
team and a unique bundle identifier, choose the connected iPhone and run.

## First device check

Open the island and check that sprites load and controls clear the notch.
Complete a habit, background Pengu, reopen it and check the reward.
Close and relaunch the app to verify that the save survives.
