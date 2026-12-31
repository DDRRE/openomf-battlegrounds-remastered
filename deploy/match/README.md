# OpenBG match host • Protocol 4

One host process runs one match. The dedicated mode leaves every slot available to clients. Use a protocol 4 client built from the same revision with the same game data and add-ons. Keep each match on a separate UDP port with its own status file and profile directory. No graphics, sound, controller, desktop session or audio module is needed.

## Build a local host

From the repository root, configure a host-only build using the dependencies in the engine build guide. On Linux, for example, run

```sh
cmake -S engine -B build/host -DOPENBG_HOST_ONLY=ON -DOPENBG_AUDIO_EXTENSIONS=OFF -DCMAKE_BUILD_TYPE=Release
cmake --build build/host --target openbg-host --config Release
mkdir -p deploy/match/linux
cp build/host/openbg-host deploy/match/linux/
cd deploy/match
```

On Windows, use the same CMake arguments. Put the resulting executable and any required runtime libraries in `deploy/match/windows` and run the examples from `deploy/match`. Set `OMFBG_ROOT` to your installation directory. The container example requires extra static linking as described below.

## Start a match

Use a copy of the installed game with Data and Engine beside each other. Keep Engine/Core.ModuleDLL available as a data resource. The examples start on loopback. On Linux x86-64 run

```sh
./linux/openbg-host --data /srv/openbg/Data --list
./linux/openbg-host --data /srv/openbg/Data --arena "The Desert" --limit 2 --validate
./linux/openbg-host --data /srv/openbg/Data --name "Home match" --port 2002 --max-players 8 --limit 2 --status-file status.json --log-format json --drain-seconds 10
```

On Windows x64, from a writable directory, use PowerShell

```powershell
$data = Join-Path $env:OMFBG_ROOT 'Data'
.\windows\openbg-host.exe --data $data --list
.\windows\openbg-host.exe --data $data --name 'Home match' --max-players 8 --limit 2 --status-file status.json --log-format json --drain-seconds 10
```

For a private LAN choose the host's IPv4 address with `--bind`. `--lan` listens on every IPv4 interface. Clients can join with `openbg.exe DATA --no-mods --join IP:2002` or `openbg-couch.exe DATA --join IP:2002`. Replace DATA with the full Data path and IP with the reachable host address. Use distinct names for each player. One couch needs two free places. A hardware reconnect stays in the same network slot. Each seat is admitted separately. For locked sessions use the regular join UI. The paired launch does not currently accept passwords.

## Rules and operation

* Use `--host "Team Demolition" --arena "The Blade Pit" --limit 1000 --rule "Normal Speed"` for points. Limits are whole numbers. For named rules containing commas pass each as its own quoted `--rule` argument.
* The binary reads single-value settings such as OPENBG_HOST_HOST for the mode, OPENBG_HOST_ARENA, OPENBG_HOST_BIND, OPENBG_HOST_PORT and OPENBG_HOST_MAX_PLAYERS. Command flags override those variables. See match.env.example. Explicit add-ons must match on all peers.
* Read `--password-file` and `--identity-file` from separate operator-managed files when needed. Keep these and the original game outside the image and repository.
* JSON mode writes phase changes to stdout and engine diagnostics to stderr. A local status file has a fresh timestamp about once a second. `--probe live` checks progress including startup and draining. `--probe ready` checks that the match is serving. `--probe available` also needs at least one free slot. For two seats read capacity and remote_players on a dedicated host, then recheck the room before joining. Probe exit 0 means success. Old files fail after 10 seconds by default.
* Use Ctrl+C or SIGTERM to stop admissions and wait for peers up to the drain limit. `--exit-empty N` can finish after the last remote leaves. `--frames N` is for smoke tests.

```sh
./linux/openbg-host --probe ready --status-file status.json
python3 check_host.py ./linux/openbg-host /srv/openbg/Data
```

The Python 3.10+ check uses temporary files and a private loopback match. Run it separately from the production process.

## Deploy locally

**Compose.** Use the Linux tarball. Set OMFBG_ROOT to an absolute path holding Data and Engine, then run `docker compose build` and `docker compose up`. The template publishes UDP only on loopback by default. For a private network use OPENBG_PUBLISH_IP and keep OPENBG_PUBLISH_PORT equal to the advertised port. For different host and container ports, join the published address explicitly. A bridged network may not carry discovery broadcasts.

**Kubernetes.** The example needs an existing read-only PVC called openbg-game with the same directory layout. Load the amd64 image on the selected nodes under openbg-match:proto4 before applying the template. Use one Service per match. The Service here is cluster-internal. Recreate replaces the match and disconnects peers. Use separate endpoints to scale out, and drain one match at a time. Use readiness for routing so existing players keep their endpoint even when the room fills.

**systemd.** Place the executable at /usr/local/bin/openbg-host, give the service read access to /srv/openbg/Data and /srv/openbg/Engine, and use the included unit and optional /etc/openbg/match.env. The service writes state under /run/openbg. The default is loopback.

**Build inputs.** The Dockerfile uses a static x86-64 Linux binary in linux/openbg-host. Set OPENBG_HOST_ONLY=ON and OPENBG_AUDIO_EXTENSIONS=OFF when building it with CMake. Link the runtime and zlib statically. `python3 image.py local.oci.tar` creates a standalone OCI archive without a registry or a daemon. Game files, profiles and plug-ins are excluded. The image expects the read-only installation at /game and a writable /run/openbg owned by 65532. Run one process with the supplied ENTRYPOINT so it receives shutdown signals.

## Verification scope

Run `check_host.py` against your build to check the catalog, busy port, precedence and lifecycle. Validate the container image separately with the static binary you intend to ship. Compose, systemd and Kubernetes are templates. No service was installed or deployed. Network tests used Windows loopback and an isolated virtual Ethernet switch. A physical LAN, complete team rounds and a scored Laser Ball goal still need validation.
