# BTD5-Save-Transfer-Tool

A simple C++ tool for transferring Bloons Tower Defense 5 save files between a PC and an Android/iOS device, or vice versa. Uses the Qt framework for GUI.

## Requirements
* A Windows or Linux computer with ADB installed and available in your system's PATH.
* Either:
  * A rooted Android device running Android 5.0 or later, with root access available to ADB shell; or
  * A jailbroken iOS device.

> Note: This tool does not provide rooting or jailbreaking instructions. Please ensure your device is ready before use.

## Usage

1. Connect your Android device to the computer.
2. Run the application.
3. Use the GUI to transfer save files between your PC and your Android device.

## Build

1. Install Qt and the required development dependencies for the platforms and features you intend to build.
2. Clone the repository.
3. Open the project in Qt Creator.
4. Build the project.

## iOS (jailbroken devices)

The mobile-device selector also offers **iOS (jailbreak)**. This backend connects to the device's SSH/SFTP server over USB, discovers the Bloons TD 5 application container by reading its `MCMMetadataIdentifier` from `.com.apple.mobile_container_manager.metadata.plist`, and transfers `Documents/Profile.save`.

The iOS backend requires:

* A jailbroken iPhone/iPad with an SSH server and SFTP subsystem enabled.
* USB pairing/trust between the computer and device.
* `iproxy` (provided by libusbmuxd) available in `PATH` for physical USB connections.
* Development libraries for libssh2 and libplist when building the application.
* An SSH account that can list application containers and read/write the BTD5 container's `Documents` directory. The default username prompt is `mobile`; the username and password can be changed at connection time.

On Arch Linux, or other distributions based on it, install the dependencies with:

```bash
sudo pacman -S libusbmuxd libssh2 libplist pkgconf
```

Then reconfigure and rebuild with CMake. The build enables iOS transfer support when both libssh2 and libplist are found through pkg-config. If either development library is missing, the rest of the application still builds, but selecting iOS reports that the feature was not enabled.

For testing against iDroid without a physical iPhone, forward its SSH port through ADB and launch the application with an SSH endpoint override:

```bash
adb forward tcp:2222 tcp:22
BTD5_IOS_SSH_HOST=127.0.0.1 BTD5_IOS_SSH_PORT=2222 ./BTD5-Save-Transfer-Tool
```

This bypasses `iproxy` and connects to the forwarded endpoint. The iDroid SFTP server may expose a different filesystem namespace from a real iOS SSH server, so successful login does not guarantee that container enumeration will work there.

On each connection, the application displays the SSH server's SHA-256 host-key fingerprint for confirmation before asking for credentials. The upload is written to a temporary file and verified before the existing save is renamed to a timestamped backup and the new save is installed.

**Testing limitation:** the iOS transport has not been validated against a physical jailbroken iPhone. iDroid was used to test compatible SSH/SFTP and container metadata behavior, but device pairing, SSH permissions, and filesystem behavior may differ on a real jailbreak.
