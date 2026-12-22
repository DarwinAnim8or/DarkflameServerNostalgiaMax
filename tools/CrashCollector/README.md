# Crash collector

Receives the crash reports the alpha client sends when it dies, and groups them by crash address.
It is one Python file with no packages to install (Python 3.9+), separate from NexusDashboard and its database.

The client has to be patched first (`patch_crash_upload.py` in lwoPatchGen); unpatched, it reports to a
netdevil.com address.

## Install on Linux

Run it on the machine where `cloudflared` runs. From this folder:

```sh
sudo mkdir -p /opt/crash-collector
sudo cp crash_collector.py /opt/crash-collector/
sudo cp crash-collector.service /etc/systemd/system/
sudo systemctl daemon-reload
sudo systemctl enable --now crash-collector
```

On Windows, `python crash_collector.py` is enough; reports go in a `data` folder next to it.

## Tunnel

Add this above the final 404 rule in the cloudflared config, then restart cloudflared:

```yaml
  - hostname: dmp.lbbstudios.net
    path: ^/dyn/lucrash\.php$
    service: http://localhost:8095
```

Create the DNS record with `cloudflared tunnel route dns <tunnel name> dmp.lbbstudios.net`. For a tunnel managed
in the Cloudflare dashboard, add a public hostname with the same values instead.

Turn off Browser Integrity Check for this hostname with a configuration rule. If Bot Fight Mode is on and blocks
uploads, it has to go off for the whole domain.

## Check it

From a Windows PC. This sends a report the same way the client does and should print `200 ok`:

```powershell
python send_test_report.py https://dmp.lbbstudios.net
```

## View the crashes

The pages only answer on the machine itself, never through the tunnel. From your own PC:

```sh
ssh -L 8095:localhost:8095 <server>
```

Then open http://localhost:8095. Client addresses are shown as Ghidra shows them.

## Limits

10 reports an hour per player, 300 an hour in total, 4 MB each. Reports are deleted after 90 days, or oldest first
above 500 MB; change that with `--max-days` and `--max-mb`. Player IP addresses are not stored, but every report
names the player's PC, character, location in the world and graphics card, and dumps can contain a Windows user name
in file paths. Tell players that crash reports are sent, and what is in them.
