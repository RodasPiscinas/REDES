# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Lab Overview

RCOM (Redes de Computadores) Lab 2 — FEUP 2026/2027. Two independent components:

1. **Part 1 — FTP Download Application**: a C program that downloads a file from an FTP server given a URL
2. **Part 2 — Computer Network Configuration**: a series of network experiments on physical lab machines (tuxes), involving IP configuration, routing, and packet capture

---

## Lab Infrastructure

### Tux Machines (SSH)
```
ssh -x netedu@10.227.20.52   # Tux52 (tux2)
ssh -x netedu@10.227.20.53   # Tux53 (tux3)
ssh -x netedu@10.227.20.54   # Tux54 (tux4)
# Password: alanturing
```
Shorthand with password: `sshpass -p alanturing ssh -x -o PreferredAuthentications=password -o PubkeyAuthentication=no netedu@10.227.20.5x`

Each tux has three network interfaces:
- `if_e1`, `if_e2` — lab experiment interfaces (configured per experiment)
- `if_mng` — management interface on `10.227.20.0/24` (always up, lab network access)

### FTP Servers for Testing
- **NetLab** (lab network only, requires Exp 6 network config):
  - Anonymous: `ftp://ftp.netlab.fe.up.pt/pub/teste.txt`
  - Authenticated: `ftp://rcom:rcom@ftp.netlab.fe.up.pt/var/ftp/pub/teste.txt`
- **Public** (always accessible):
  - `ftp://demo:password@test.rebex.net/readme.txt`
  - `ftp://anonymous:anonymous@ftp.bit.nl/speedtest/100mb.bin`

If DNS fails, use nameservers: `193.136.28.10`, `193.136.28.9`, or `8.8.8.8`.

---

## Part 1: FTP Download Application

Written from scratch on 2026-12-08 in `ftp/download.c` (build with `make`). Tested against the NetLab server (anonymous and `rcom`) and public servers. On the NetLab server, `teste.txt` in `rcom` mode is at `/var/ftp/pub/pub/teste.txt`, not at the Moodle path.

The `netedu` account on the tuxes is shared between groups. `~/rcom-lab2-ftp/` and the pre-existing exp 2/3/4 pcaps there belong to ANOTHER group: do not read, copy or reuse them.

Base it on the guide, the RFCs and `resources/code-examples/` (`clientTCP.c`, `getip.c`).

---

## Part 2: Network Experiments

Experiments are documented in `experimentos/expN/` with:
- `README.md` — step-by-step procedure + answers to guide questions
- `screenshots/` — Wireshark captures and terminal output

**Status (2026-12-08):** exp 1-6 done and documented. Pending: user studies the code and experiments for the demo, uploads the code, report (max 8 A4 pages, 11 pt). Cabling photo for exp 4-6: `resources/rack_cabos_exp4.jpg`.

### Common Linux Network Commands
```sh
# Interface configuration
sudo ip addr add 172.16.Y0.1/24 dev if_e1   # assign IP (Y = bench number)
sudo ip addr flush dev if_e1                  # remove all IPs from interface
sudo ip link set if_e1 up

# Routing
sudo ip route add 172.16.Y1.0/24 via 172.16.Y0.254   # add static route
sudo route -n                                           # view routing table

# ARP
sudo ip neigh flush all                       # flush ARP cache
sudo arp -n                                   # view ARP table

# Packet capture (from tux terminal or via SSH)
sudo tshark -i if_e1                          # live capture
# or use Wireshark GUI on the tux
```

### Network Reset (run as root on a tux)
```sh
systemctl restart networking
ip addr flush dev if_e1
ip addr flush dev if_e2
ip neigh flush all
route -n
```

### MikroTik Configuration
MikroTik templates for GNS3 are in `resources/mikrotik-templates/`:
- `GNS3-mikrotik-router-configuration.rsc` — 11-port router default config
- `GNS3-mikrotik-switch-configuration.rsc` — 26-port switch default config

Applied via GNS3 console or gtkterm (`gtkterm -p /dev/ttyS0 -s 115200`).

### Experiment Structure (Bancada Y=5, addresses use `172.16.5x.x`)
The guide (`resources/Lab2_Guiao_PT_2026-2027.pdf` / `Lab2_Guide_EN_2026-2027.pdf`) defines the full experiment sequence. Typical pattern:

| Exp | Topic |
|---|---|
| 1 | Interface IP assignment, ARP observation |
| 2 | Broadcast ping, Wireshark ARP/ICMP analysis |
| 3 | Static routing between subnets via tux acting as router |
| 4 | MikroTik router integration, DNS, NAT |
| 5–6 | Full topology with internet access via NetLab |

Each experiment resets tux interfaces before starting (flush IPs, flush ARP, restart networking).

---

## Resources (`resources/`)
| File | Contents |
|---|---|
| `Lab2_Guiao_PT_2026-2027.pdf` | Main lab guide (PT) — primary reference |
| `Lab2_Guide_EN_2026-2027.pdf` | Main lab guide (EN) |
| `Configuracao_rede_GNS3.pdf` | GNS3 network setup guide |
| `Criar_templates_Router_Switch_MikroTik.pdf` | MikroTik GNS3 template creation |
| `code-examples/getip.c` | DNS resolution via `gethostbyname` |
| `code-examples/clientTCP.c` | Minimal TCP client using `socket`/`connect`/`write` |
| `FTP_Servers_for_Demo.txt` | FTP server URLs and credentials |
| `Guide_1st_Class_Text_Protocols.txt` | FTP/HTTP manual session examples (telnet) |
