# Exp 2 — Implementar duas bridges num switch

## Topologia

```
      172.16.50.0/24                    172.16.51.0/24

 tux53            tux54                     tux52
 .1               .254                      .1
  |                 |                         |
[ether3]        [ether4]                  [ether16]
  +---- bridge50 ---+                      bridge51
                 MikroTik CRS326
```

| Host  | Interface | IP               | MAC               | Porta do switch | Bridge   |
|-------|-----------|------------------|-------------------|-----------------|----------|
| tux53 | if_e1     | 172.16.50.1/24   | ec:75:0c:c2:51:4b | ether3          | bridge50 |
| tux54 | if_e1     | 172.16.50.254/24 | ec:75:0c:c2:10:59 | ether4          | bridge50 |
| tux52 | if_e1     | 172.16.51.1/24   | ec:75:0c:c2:10:4b | ether16         | bridge51 |

## Configuração

A bridge predefinida já tinha sido removida e a bridge50 criada na exp 1. Nesta experiência:

```routeros
/interface bridge add name=bridge51
/interface bridge port add bridge=bridge51 interface=ether16
```

```bash
# tux52
sudo ip addr flush dev if_e1
sudo ip neigh flush all
sudo ip addr add 172.16.51.1/24 dev if_e1
sudo ip link set if_e1 up
```

## Resultados

| Teste | Resultado | Ficheiros (`screenshots/`) |
|---|---|---|
| tux53 → tux54 (`ping 172.16.50.254`) | 4/4 respostas | `exp2_ping_tux53` |
| tux53 → tux52 (`ping 172.16.51.1`) | 0/4 respostas | `exp2_ping_tux53` |
| tux53 `ping -b 172.16.50.255` | 6/6, responde o tux54 | `exp2_broadcast_de_tux53_em_tux5{2,3,4}` |
| tux52 `ping -b 172.16.51.255` | 0/6 respostas | `exp2_broadcast_de_tux52_em_tux5{2,3,4}` |

Onde apareceram os pedidos ICMP em broadcast:

| Broadcast enviado por | Captura no tux53 | Captura no tux54 | Captura no tux52 |
|---|---|---|---|
| tux53 | sim | sim | **não** (só STP) |
| tux52 | **não** (só STP) | **não** (só STP) | sim |

Notas:
- O ping tux53 → tux52 não aparece na captura de `if_e1`: o tux53 não tem rota para 172.16.51.0/24, por isso usa a rota predefinida da rede de gestão (`10.227.20.254`, via `if_mng`), onde não obtém resposta.
- O tux54 responde ao broadcast porque tem `icmp_echo_ignore_broadcasts = 0`. No tux52 e no tux53 está a 1. Por isso a conclusão sobre os domínios baseia-se em onde os **pedidos** foram capturados, e não só em quem respondeu.

---

## Respostas às questões

**Como configurar bridgeY0?**
Cria-se a bridge, retiram-se as portas do tuxY3 e do tuxY4 da bridge predefinida e adicionam-se à nova:

```routeros
/interface bridge add name=bridge50
/interface bridge port remove [find interface=ether3]
/interface bridge port remove [find interface=ether4]
/interface bridge port add bridge=bridge50 interface=ether3
/interface bridge port add bridge=bridge50 interface=ether4
```

(Na exp 1 retirámos todas as portas de uma vez, com `/interface bridge port remove [find]`.)

**Quantos domínios de broadcast existem? Como se pode concluir isso a partir dos registos?**
Dois, um por bridge: bridge50 (tux53 e tux54) e bridge51 (tux52). Os pedidos em broadcast do tux53 (MAC de destino `ff:ff:ff:ff:ff:ff`) foram capturados no tux54, mas não no tux52. Os do tux52 não foram capturados nem no tux53 nem no tux54. O broadcast chega a todas as portas da mesma bridge e não passa para a outra.


O que tens de saber explicar: cada bridge funciona como se fosse um switch separado. Um broadcast chega a todos os que estão na mesma bridge, mas não passa para a outra. Por isso há dois domínios de broadcast. O ping do tux53 para o tux52 falhar é o esperado, porque ainda não há nenhum router a ligar as duas redes.