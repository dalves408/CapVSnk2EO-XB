# Running the CvS2 lobby server

One server is one room. It needs no game files. Two ports:

| Port | Protocol | What | Open it to |
|------|----------|------|------------|
| 7500 | TCP and UDP | the game: players connect here; on UDP the server helps the two players of a match reach each other, and relays their match when nothing else works | players: forward both on the router for players outside your network |
| 7501 | TCP | the web UI: the operator and moderators | **never forward it**: it answers only this PC, the local network and VPNs (the `web_access` setting) |

The players' matches go directly between their two PCs when they can (UDP, the game's netplay port, 7100 by
default). The server tells each game the other's address as the internet sees it, so most home routers let the
connection through without a port forward. When that fails, the server relays the match's packets (about 20 KB/s
each way); its log says when it does.

The operator's web UI account is `operator`. On the first run its password is `CVS2_LOBBY_ADMIN_PASSWORD` if that is set,
otherwise a random one printed in the log. Change it in the web UI (Team).

Settings given in the environment (`CVS2_LOBBY_NAME`, `CVS2_LOBBY_PORT`, `CVS2_LOBBY_MAX`, `CVS2_LOBBY_STREAKCAP`,
`CVS2_LOBBY_SELECT`, `CVS2_LOBBY_MOTD`, `CVS2_LOBBY_WEB_PORT`, `CVS2_LOBBY_WEB_ACCESS`) apply on the first run only,
when the data folder has no `lobby.ini` yet. After that, change them in the web UI (Settings).
`CVS2_LOBBY_WEB_ACCESS` is one of `local`, `lan`, `vpn`, `lan+vpn` (`tailscale` and `lan+tailscale` mean the same as
the `vpn` ones).

## VPNs

Players can join through a VPN the server's machine is on: Tailscale, ZeroTier, LogMeIn Hamachi, SoftEther VPN,
NetBird or Radmin VPN. The server answers on every network the machine has, so nothing needs setting; at the start
its log names each VPN it finds and the address players there join at. The game's server search finds it there too.
For the web UI, `vpn` lets in Tailscale and NetBird (100.64.0.0/10), Hamachi (25.0.0.0/8) and Radmin (26.0.0.0/8),
only through this machine's own address on that VPN; ZeroTier and SoftEther use local network addresses (`lan`).

## Windows

Unpack `CvS2-Server-Windows-x64.zip` anywhere. In it:

- `cvs2_server.exe` (Start menu: "Capcom vs. SNK 2 EO Server"): an icon in the notification area. Its menu has
  Console (a window with the log and a command line; also a double-click), Open the web page, Copy the join address,
  Start with Windows and Quit; its tooltip says who is in the room. The log goes to `lobby.log` in the data folder.
  `cvs2_server.exe -cli` runs it in a console window instead.
- `cvs2_server_cli.exe`: the same server in the terminal it is started from (`help` lists the commands), and the one
  to install as a service.

The data folder is `server` beside the exe (`data`, if a `data\lobby.ini` is already there from an older version).
One server runs per data folder. `cvs2_lobby.exe` (built from `lobby/` on its own) is the terminal server too.

As a service that starts with Windows (in an administrator console):

    cvs2_server_cli.exe --install-service [--data <folder>] [--port <n>]
    cvs2_server_cli.exe --uninstall-service

The service is `CvS2Lobby`, runs as Local Service, restarts if it stops by itself, and keeps its data and log
(`lobby.log`) in `%ProgramData%\CvS2 Lobby` unless `--data` says otherwise. Uninstalling keeps the data. Installing
also adds its Windows Firewall rules, on every kind of network (VPN adapters are often "Public" ones): the game port
(TCP and UDP) from anywhere, the web UI only from the local network and the VPN ranges; uninstalling removes them. Run
in a console instead, allow it on both private and public networks when Windows asks.

## Linux

The AppImage, `CvS2-Server-x86_64.AppImage` (glibc 2.35 or later: Ubuntu 22.04, Debian 12, Fedora 35 and newer):

    chmod +x CvS2-Server-x86_64.AppImage
    ./CvS2-Server-x86_64.AppImage                 # on a desktop: an icon in the panel's tray
    ./CvS2-Server-x86_64.AppImage -cli            # in this terminal only
    ./CvS2-Server-x86_64.AppImage console [cmd]   # the running server's console

The tray's menu: the room's state, Console (a terminal with the server's console), Open the web page, Copy the join
address, Start at login and Quit. The icon needs GTK 3 and libayatana-appindicator3 (most desktops have them; GNOME
also needs the AppIndicator extension); without them, or with no desktop, the server runs in its terminal. Started
from a desktop, the AppImage adds "CvS2 Server" and "CvS2 Server (Terminal)" to the app menu. Its data and its log
(`lobby.log`, with the icon) are in `~/.local/share/cvs2-server`.

Build it in WSL, as root, in the Ubuntu 22.04 chroot (`/root/jammy`): 
`packaging/appimage/jammy_build.sh`, then `packaging/appimage/build_appimage.sh`; it lands in `installer/Output`.
With `ARCH=aarch64` before both, the same makes `CvS2-Server-aarch64.AppImage`, for 64-bit ARM (a Raspberry Pi 3, 4
or 5 on 64-bit Raspberry Pi OS, from Bookworm on), cross-compiled with the chroot's `gcc-aarch64-linux-gnu`.

From source: `cmake -S lobby -B build && cmake --build build` (CMake 3.21, gcc or clang). Run `build/cvs2_lobby` (the
tray on a desktop, as the AppImage) or `build/cvs2_lobby --headless` (no tray, in the terminal; `-cli` is the same).

### Headless, as a service (systemd or SysVinit)

    sudo ./CvS2-Server-x86_64.AppImage --install-service [--data <folder>] [--port <n>] [--web-access <who>]
    sudo cvs2_lobby --uninstall-service

(or `sudo build/cvs2_lobby --install-service` from source). It copies the program to `/usr/local/bin/cvs2_lobby`,
makes the system user `cvs2-lobby`, keeps the data in `/var/lib/cvs2-lobby`, and starts the server now and at boot:

- **systemd** (when it is the running init): `/etc/systemd/system/cvs2-lobby.service`, restarted if it stops by
  itself; log in `journalctl -u cvs2-lobby`.
- **SysVinit** (otherwise, or `--init sysv`): `/etc/init.d/cvs2-lobby` (start, stop, restart, status), put in the
  runlevels by `update-rc.d`, `chkconfig` or `insserv`, or by `rc?.d` links where none is there; log in
  `/var/log/cvs2-lobby.log`.

With no desktop on the server, its web page is opened from another computer: on the first run it answers the local
network and VPNs (`lan+vpn`, as in Docker); `--web-access local|lan|vpn|lan+vpn` picks another. The operator's first
password is in the log. The console: `sudo cvs2_lobby console --data /var/lib/cvs2-lobby`. Installing again updates
the program and the service; `--uninstall-service` stops and removes the service and keeps the data, the user and the
program. `cvs2-lobby.service` in this folder is the same unit for installing by hand.

Every Linux server, however started, takes console commands through `console.sock` in its data folder (its owner and
root only): `cvs2_lobby console` with no command is interactive (Ctrl+D leaves, `quit` stops the server); with one, it
prints that command's answer and exits.

## Docker

The released image, `ghcr.io/dalves408/cvs2-lobby`, holds one for PCs and servers (amd64) and two for ARM boards such
as the Raspberry Pi (arm64, and arm/v7 for 32-bit Raspberry Pi OS): `docker pull` takes the one for its machine.

From the `lobby` folder:

    docker build -f packaging/Dockerfile -t cvs2-lobby .
    docker run -d --name cvs2-lobby --network host -e TZ=America/Los_Angeles -v /srv/cvs2-lobby:/data cvs2-lobby

or `docker compose -f packaging/docker-compose.yml up -d --build`. The data is in the `/data` volume, the log in
`docker logs cvs2-lobby`, the console in `docker exec -it cvs2-lobby cvs2_lobby console --data /data`. In the image the web UI answers the local network and Tailscale (`lan+tailscale`).

Use host networking (`--network host`). The web UI decides who may use it by the address a connection comes from;
behind Docker's port mapping some connections can arrive from the bridge's address instead of the real one.

## Unraid

Build the image on the Unraid server (above), copy `unraid/cvs2-lobby.xml` to
`/boot/config/plugins/dockerMan/templates-user/my-cvs2-lobby.xml`, then Docker > Add Container > Template:
cvs2-lobby. The data goes to `/mnt/user/appdata/cvs2-lobby`. The template uses host networking.

## A Raspberry Pi with the Waveshare 1.3inch LCD HAT

```
sudo ./CvS2-Server-aarch64.AppImage --install-service --lcd
```

The screen shows the fight, the line and the Pi; its menu runs the room. SPI is switched on by the installer if it is off.

- Joystick: move, press to open. **KEY1** open or OK, **KEY2** back, **KEY3** home.
- Anyone may look. A change asks for an admin PIN of four joystick moves, set at the first change.
- Several game servers on one Pi share the screen through [lcdserverhub](https://github.com/dalves408/lcdserverhub): the Pi starts in its list, and left
  alone it shows each server in turn. "Back to the hub" is in the room's menu.
- `lcd.ini` in the data folder: `rotate=180` for a HAT mounted the other way round, `timeout=` seconds until the screen goes dark.

Without cmake, a Pi can build the server itself: `sh lobby/build_here.sh` (a C compiler and python3, half a minute on a Pi 4).
