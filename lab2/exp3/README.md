# Exp 3 — Configurar um router em Linux

## Topologia

```
 172.16.50.0/24 (bridge50)          172.16.51.0/24 (bridge51)

 tux53 ------------- tux54 (router) ------------- tux52
 .1              .254 if_e1 | if_e2 .253              .1
```

| Host  | Interface | IP               | MAC               | Porta do switch | Bridge   |
|-------|-----------|------------------|-------------------|-----------------|----------|
| tux53 | if_e1     | 172.16.50.1/24   | ec:75:0c:c2:51:4b | ether3          | bridge50 |
| tux54 | if_e1     | 172.16.50.254/24 | ec:75:0c:c2:10:59 | ether4          | bridge50 |
| tux54 | if_e2     | 172.16.51.253/24 | ec:75:0c:c2:17:3e | ether24         | bridge51 |
| tux52 | if_e1     | 172.16.51.1/24   | ec:75:0c:c2:10:4b | ether16         | bridge51 |

Cabo novo: patch panel porta 20 (TUX54 E2) → switch ether24.

## Configuração

```routeros
/interface bridge port add bridge=bridge51 interface=ether24
```

```bash
# tux54 (router)
sudo ip addr flush dev if_e2
sudo ip addr add 172.16.51.253/24 dev if_e2
sudo ip link set if_e2 up
sudo sysctl net.ipv4.ip_forward=1
sudo sysctl net.ipv4.icmp_echo_ignore_broadcasts=0
sudo iptables -P FORWARD ACCEPT
sudo iptables -F FORWARD

# tux53
sudo ip route replace 172.16.51.0/24 via 172.16.50.254

# tux52
sudo ip route replace 172.16.50.0/24 via 172.16.51.253
```

## Resultados

| Ping a partir do tux53 | Resultado | TTL da resposta |
|---|---|---|
| 172.16.50.254 (tux54 if_e1) | 3/3 | 64 |
| 172.16.51.253 (tux54 if_e2) | 3/3 | 64 |
| 172.16.51.1 (tux52) | 3/3 | 63 (passou por um router) |

Ficheiros em `screenshots/`:
- `exp3_rotas.txt` — `route -n` nos 3 tux
- `exp3_ping.txt`, `exp3_ping_tux53` — passos 5 a 7
- `exp3_ping_router.txt`, `exp3_router_tux54_if_e1`, `exp3_router_tux54_if_e2` — passos 8 a 11 (tabelas ARP limpas antes do ping)
- `exp3_arp.txt` — tabelas ARP no fim

---

## Respostas às questões

**Que rotas existem nos tux? Qual é o seu significado?**

| Tux | Destino | Gateway | Interface | Significado |
|---|---|---|---|---|
| tux53 | 172.16.50.0/24 | — | if_e1 | rede ligada diretamente |
| tux53 | 172.16.51.0/24 | 172.16.50.254 | if_e1 | chega-se à outra rede através do tux54 |
| tux52 | 172.16.51.0/24 | — | if_e1 | rede ligada diretamente |
| tux52 | 172.16.50.0/24 | 172.16.51.253 | if_e1 | chega-se à outra rede através do tux54 |
| tux54 | 172.16.50.0/24 | — | if_e1 | rede ligada diretamente |
| tux54 | 172.16.51.0/24 | — | if_e2 | rede ligada diretamente |

O tux54 não precisa de rotas adicionais, porque está ligado às duas redes. Os três têm ainda rotas que não fazem parte da experiência: a rede de gestão (10.227.20.0/24 e a rota predefinida por 10.227.20.254, em if_mng), 169.254.0.0/16 (link-local) e 172.17.0.0/16 (docker).

**Que informação contém uma entrada da tabela de encaminhamento?**
- **Destination** e **Genmask**: rede de destino e respetiva máscara
- **Gateway**: próximo salto (0.0.0.0 = rede ligada diretamente)
- **Flags**: U = rota ativa, G = usa gateway
- **Metric**: custo da rota
- **Ref** e **Use**: contadores de referências e de utilização
- **Iface**: interface de saída

**Que mensagens ARP e respetivos endereços MAC se observam e porquê?**
O ARP só funciona dentro de cada rede, por isso há uma resolução de cada lado do router:

| Captura | Pedido (broadcast) | MAC de quem pergunta | Resposta |
|---|---|---|---|
| tux54 if_e1 | "quem tem 172.16.50.254?" | tux53 `ec:75:0c:c2:51:4b` | tux54 if_e1 `ec:75:0c:c2:10:59` |
| tux54 if_e2 | "quem tem 172.16.51.1?" | tux54 if_e2 `ec:75:0c:c2:17:3e` | tux52 `ec:75:0c:c2:10:4b` |

O tux53 nunca pergunta pelo MAC do tux52: como o destino está noutra rede, só precisa do MAC do gateway. Cerca de 5 s depois vêem-se também pedidos ARP em unicast, do tux54 para o tux53 e do tux52 para o tux54, para confirmar entradas da tabela ARP.

**Que pacotes ICMP se observam e porquê?**
Echo Request e Echo Reply, nas duas interfaces do tux54, porque as rotas estão corretas e o tux54 encaminha os pacotes nos dois sentidos. Não há mensagens de erro (por exemplo, Destination Unreachable).

**Quais são os endereços IP e MAC associados aos pacotes ICMP e porquê?**

| Pacote | Captura | IP origem → destino | MAC origem → destino |
|---|---|---|---|
| Request | if_e1 | 172.16.50.1 → 172.16.51.1 | tux53 → tux54 if_e1 |
| Request | if_e2 | 172.16.50.1 → 172.16.51.1 | tux54 if_e2 → tux52 |
| Reply | if_e2 | 172.16.51.1 → 172.16.50.1 | tux52 → tux54 if_e2 |
| Reply | if_e1 | 172.16.51.1 → 172.16.50.1 | tux54 if_e1 → tux53 |

Os IPs identificam a origem e o destino finais e não mudam. Os MACs só são válidos dentro de cada rede, por isso o router coloca o pacote numa nova trama Ethernet em cada salto.
