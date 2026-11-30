# Shared Display Switcher

When you switch a shared monitor to another computer, the first computer can still send windows and the pointer to the screen you can no longer see. Shared Display Switcher removes that monitor from the local desktop until you switch back. Use the monitor’s own input menu as usual. Run the app on each computer whose desktop you want to follow the switch.

| Build from source | What happens when you switch away | Hardware tested |
| --- | --- | --- |
| [Windows (x64)](#windows) | The tray app moves ordinary windows to a display you choose and makes that display primary. On return, the shared monitor becomes primary again. | NVIDIA GeForce RTX 3090, Samsung Odyssey G93SC and a second Samsung C34H89x monitor |
| [macOS (Apple Silicon)](#macos) | The menu-bar app removes only the shared display while another independent screen is awake. On return, the shared display rejoins the current desktop. | M2 MacBook Air with the lid open, CalDigit TS4 dock and Samsung Odyssey G93SC |

**Will it work with my monitor?** The app reads the selected input through the monitor’s DDC/CI interface. For automatic return, the monitor and its connection need to keep answering while the other computer is showing and the local display output is disabled. Docks and adapters can affect this. The simplest check is to pair the monitor, switch away, and switch back once.

## Windows

Install Microsoft C++ Build Tools with the **Desktop development with C++** workload, including the x64 compiler and a Windows SDK. Start with Windows showing on the shared monitor and the desktop **extended** across that monitor and the one that will stay active. From PowerShell in the repository root, build, run the layout tests, and open setup.

```powershell
.\windows\build.ps1 -Test
.\build\windows\G9DisplaySwitcher.exe --configure
```

1. Choose the **Shared monitor** and the **Monitor that stays active**. Put the setup dialog on the monitor that stays active so you can see it while switching.
2. With Windows visible on the shared monitor, select **Learn this PC**. Leave **Other input** set to **Any** to follow every other input. To follow just one other input, switch to it, choose **Learn other**, then switch back to Windows.
3. With both displays still extended, choose **Save**. Use **Configure displays…** in the tray menu to change the setup later.

To start the app at sign-in, put a shortcut to `G9DisplaySwitcher.exe` in your `shell:startup` folder and add `--background` to the shortcut target. Use **Pause and restore both screens** in the tray menu if you need the full desktop back. The app stores its settings and logs in `%LOCALAPPDATA%\G9 Display Switcher`. It reads the input through the NVIDIA driver when available and can also use Windows DDC/CI. [Windows startup shortcuts](https://support.microsoft.com/en-us/windows/experience/startup-boot/configure-startup-applications-in-windows)

## macOS

The app targets macOS 13 or later on Apple Silicon. Install Xcode or its Command Line Tools, then build and open the app from the repository root. The first build fetches a pinned revision of m1ddc and compiles it into the app. [Apple’s Command Line Tools instructions](https://developer.apple.com/documentation/xcode/installing-the-command-line-tools)

```bash
bash macos/build.command
open "build/macos/Shared Display Switcher.app"
```

1. Show the Mac on the shared monitor. From the menu-bar icon, open **Choose shared display** and select it. Identically named displays show their identifiers locally. A dimmed entry means the app cannot uniquely match the monitor.
2. Choose **Learn this Mac’s input** and wait for the menu to show the learned input. This works with HDMI, DisplayPort and monitor-specific input codes that the monitor reports. Repeat this step if you move the Mac to another input.
3. Switch to the other computer. After two matching input readings, the shared monitor should disappear from the Mac desktop. Switch back and confirm it returns. **Pause and restore display** and **Quit Shared Display Switcher** also restore a display the app removed. If the input becomes unreadable, the app attempts a restore after ten seconds.

To launch at login, copy the app to Applications and add that copy under **System Settings → General → Login Items**. Version 1.0 installations retain their paired display and HDMI assignment.

On a docked MacBook with the lid closed, a second, awake external monitor can carry the desktop while the shared one is away. With the lid open, the built-in display can stay active as well. If you unplug the second monitor, the app keeps or restores the shared display when it is the only screen available and the Mac is awake. The docked MacBook Pro configuration still needs a hardware test.

### Permissions and privacy

The app runs as the signed-in user. It reads the monitor identity and input locally, stores pairing and recovery information in user preferences, and asks WindowServer to change the desktop layout. Monitor data stays on the Mac. The local build uses an ad-hoc signature and the hardened runtime. It runs outside the App Sandbox and ships without Apple notarization. Its private display APIs may change with macOS updates. [Apple’s App Sandbox overview](https://developer.apple.com/documentation/security/app-sandbox) · [Apple’s notarization guide](https://developer.apple.com/documentation/security/notarizing-macos-software-before-distribution)

### Optional dock diagnostic

To see how macOS handles an input switch on its own, pause the app and run `bash macos/probe.command`. Start with the Mac visible, switch away for about 15 seconds, then switch back. The probe records which screens macOS sees. It can also read the selected input if the standalone `m1ddc` tool is installed and you select a monitor by its EDID text serial. Keep the temporary report local because it can contain hardware serial numbers. [m1ddc input readback](https://github.com/waydabber/m1ddc#displays-showing-another-input)

## License

Shared Display Switcher uses the [MIT License](LICENSE). The macOS bundle includes both the project license and m1ddc’s MIT notice. The Windows build embeds the project license and places a readable copy alongside the executable.
