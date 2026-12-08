# Exp 1 — Configurar uma rede IP

## Topologia

```
172.16.50.0/24

tux53 (tuxY3)              tux54 (tuxY4)
if_e1: 172.16.50.1/24      if_e1: 172.16.50.254/24
MAC: ec:75:0c:c2:51:4b     MAC: ec:75:0c:c2:10:59
        |                          |
     [ether3]               [ether4]
        +------- bridge50 ---------+
              MikroTik CRS326
```

## Cabos (patch panel → switch)

| Patch panel | Label     | Switch  |
|-------------|-----------|---------|
| Porta 16    | TUX53 E1  | ether3  |
| Porta 19    | TUX54 E1  | ether4  |

## Configuração do switch (MikroTik CRS326)

Acesso via gtkterm no Tux52: `sudo gtkterm -p /dev/ttyS0 -s 115200`  
Serial path: porta 12 (TUX52 S0) → porta 7 (CROSS PC) → porta 6 (CROSS CONS) → porta 2 (SW CONS) → switch console

```routeros
/interface bridge port remove [find]
/interface bridge remove [find]
/interface bridge add name=bridge50
/interface bridge port add bridge=bridge50 interface=ether3
/interface bridge port add bridge=bridge50 interface=ether4
/ip address add address=192.168.88.1/24 interface=bridge50
```

## Configuração Linux (tuxes)

```bash
# tux53
sudo systemctl restart networking
sudo ip addr flush dev if_e1
sudo ip neigh flush all
sudo ip addr add 172.16.50.1/24 dev if_e1
sudo ip link set if_e1 up

# tux54
sudo systemctl restart networking
sudo ip addr flush dev if_e1
sudo ip neigh flush all
sudo ip addr add 172.16.50.254/24 dev if_e1
sudo ip link set if_e1 up
```

## Resultados

### Endereços IP e MAC

| Host  | Interface | IP              | MAC               |
|-------|-----------|-----------------|-------------------|
| tux53 | if_e1     | 172.16.50.1/24  | ec:75:0c:c2:51:4b |
| tux54 | if_e1     | 172.16.50.254/24| ec:75:0c:c2:10:59 |
| tux53 | lo        | 127.0.0.1/8     | —                 |
| tux54 | lo        | 127.0.0.1/8     | —                 |

### Tabelas de encaminhamento

**tux53:**
```
Destination     Gateway  Genmask          Iface
172.16.50.0     0.0.0.0  255.255.255.0    if_e1
```

**tux54:**
```
Destination     Gateway  Genmask          Iface
172.16.50.0     0.0.0.0  255.255.255.0    if_e1
```

### Teste de conectividade (ping tux53 → tux54)

```
PING 172.16.50.254 — 3 packets transmitted, 3 received, 0% packet loss
rtt min/avg/max = 0.232/0.240/0.249 ms
```

### Tabela ARP após ping

**tux53:** `172.16.50.254  ether  ec:75:0c:c2:10:59  if_e1`  
**tux54:** `172.16.50.1    ether  ec:75:0c:c2:51:4b  if_e1`

---

## Respostas às questões

**O que são os pacotes ARP e para que servem?**  
ARP (Address Resolution Protocol) é usado para mapear endereços IP em endereços MAC na mesma rede local. Quando um host quer comunicar com outro IP da sua sub-rede, envia um ARP Request em broadcast ("quem tem este IP?") e o destino responde com um ARP Reply contendo o seu MAC.

**Quais são os endereços MAC e IP dos pacotes ARP e porquê?**  
- ARP Request: MAC src = tux53 (`ec:75:0c:c2:51:4b`), MAC dst = `ff:ff:ff:ff:ff:ff` (broadcast), IP src = 172.16.50.1, IP dst = 172.16.50.254  
- ARP Reply: MAC src = tux54 (`ec:75:0c:c2:10:59`), MAC dst = tux53, IP src = 172.16.50.254, IP dst = 172.16.50.1  
O broadcast é necessário no Request porque o MAC de destino ainda é desconhecido.

**Que pacotes são gerados pelo comando ping?**  
ICMP Echo Request (tipo 8) e ICMP Echo Reply (tipo 0), encapsulados em IP e depois em Ethernet.

**Quais são os endereços MAC e IP dos pacotes de ping?**  
- MAC src/dst: MACs de tux53 e tux54 (unicast, já conhecidos após o ARP)  
- IP src = 172.16.50.1, IP dst = 172.16.50.254 (e vice-versa no reply)

**Como determinar se uma trama Ethernet é ARP, IP ou ICMP?**  
- Pelo campo **EtherType** do cabeçalho Ethernet: `0x0800` = IP, `0x0806` = ARP  
- Para ICMP: dentro do IP, o campo **Protocol** = `1` indica ICMP

**Como determinar o comprimento de uma trama recebida?**  
Pelo campo **Length** no cabeçalho IP (comprimento do datagrama IP), ou pela captura Wireshark que mostra o tamanho total da trama Ethernet (incluindo cabeçalho de 14 bytes + payload).

**O que é a interface de loopback e qual é a sua importância?**  
A interface `lo` (127.0.0.1/8) é uma interface virtual que permite a um host comunicar consigo próprio sem tráfego na rede física. É usada por processos locais para comunicar entre si (ex: servidor e cliente no mesmo host) e para diagnóstico (`ping 127.0.0.1`).
