# Exp 4 — Configurar um router comercial e implementar NAT

## Topologia

```
172.16.50.0/24            172.16.51.0/24                172.16.1.0/24

tux53 ------- tux54 ------+------- RC (MikroTik) ------- servidor FTP
.1        .254 | .253     |    .254 ether2 | ether1 .51          .10
                          |
                        tux52 .1
```

RC = router comercial (MikroTik RB3011, RouterOS 6.43.16). Fotografia dos cabos: `resources/rack_cabos_exp4.jpg`.

| Cabo novo | De | Para |
|---|---|---|
| Rede do laboratório | RC ETH1 | patch panel porta 24 (P5.24) |
| Rede 172.16.51.0/24 | RC ETH2 | switch ether23 (bridge51) |
| Consola | patch panel porta 6 (CROSS CONS) | patch panel porta 1 (ROUTER CONS) |

## Configuração

```routeros
# Switch
/interface bridge port add bridge=bridge51 interface=ether23

# RC (consola série, 115200 bps). O NAT já vem ativo por predefinição.
/ip address add address=172.16.1.51/24 interface=ether1
/ip address add address=172.16.51.254/24 interface=ether2
/ip route add dst-address=172.16.50.0/24 gateway=172.16.51.253
```

```bash
# tux53 (a rota para 172.16.51.0/24 já vinha da exp 3)
sudo ip route replace 172.16.1.0/24 via 172.16.50.254
# tux54
sudo ip route replace 172.16.1.0/24 via 172.16.51.254
# tux52 (a rota para 172.16.50.0/24 via tux54 já vinha da exp 3)
sudo ip route replace 172.16.1.0/24 via 172.16.51.254
```

## Resultados

**Passo 3 — conectividade a partir do tux53:** 172.16.50.254, 172.16.51.253, 172.16.51.1, 172.16.51.254 e 172.16.1.51 respondem todos (2/2).

**Passo 4 — caminho tux52 → tux53:**

| Caso | accept_redirects | Rota configurada | Caminho (traceroute) |
|---|---|---|---|
| A | 0 | via RC | tux52 → RC → tux54 → tux53 |
| B | 0 | via tux54 | tux52 → tux54 → tux53 |
| C | 1 | via RC | após o redirect: tux52 → tux54 → tux53 |

**Passos 5 a 7 — ping do tux53 ao servidor FTP (172.16.1.10):**

| NAT no RC | Resultado |
|---|---|
| ativo | 4/4 respostas |
| desativado | 0/4 respostas |

No fim, o NAT foi reativado e a rota do tux52 voltou a ser via tux54.

Ficheiros em `screenshots/`:
- `exp4_3_*` — passo 3
- `exp4_4a_sem_redirect_via_RC`, `exp4_4c_com_redirect_via_RC` — capturas no tux52
- `exp4_4_redirects.txt`, `exp4_4_traceroute.txt` — pings e traceroutes
- `exp4_5_*` (com NAT), `exp4_7_*` (sem NAT)

---

## Respostas às questões

**Como configurar uma rota estática num router comercial?**
Na consola do router indica-se a rede de destino e o próximo salto:

```routeros
/ip route add dst-address=172.16.50.0/24 gateway=172.16.51.253
/ip route print
```

**Que percursos seguem os pacotes nas experiências realizadas, com e sem ICMP redirect ativo, e porquê?**
- **Sem redirect (caso A):** os Echo Requests vão sempre pelo RC (MAC de destino `74:4d:28:ea:74:f5`), que os reenvia ao tux54. O RC repara que o tux54 está na mesma rede que o tux52 e envia mensagens ICMP Redirect ("usa 172.16.51.253"), mas o tux52 ignora-as. As respostas vêm diretamente do tux54 (MAC de origem `ec:75:0c:c2:17:3e`), sem passar pelo RC, porque o tux54 está ligado à rede do tux52. O caminho é, portanto, assimétrico.
- **Com redirect (caso C):** os três primeiros pedidos vão pelo RC. O Redirect chega durante o terceiro, o tux52 aceita-o e guarda uma rota temporária (`cache <redirected>`). Do quarto pedido em diante, envia diretamente para o tux54 (MAC de destino `ec:75:0c:c2:17:3e`), poupando um salto. A rota configurada não é alterada.

**Como configurar NAT num router comercial?**
No RC já existia a regra predefinida, que bastou manter ativa:

```routeros
/ip firewall nat print
/ip firewall nat disable 0
/ip firewall nat enable 0
```

Para criar uma regra de raiz:

```routeros
/ip firewall nat add chain=srcnat action=masquerade out-interface=ether1
```

**O que faz o NAT?**
Traduz endereços IP. Quando um pacote sai para 172.16.1.0/24, o RC troca o IP de origem privado (por exemplo, 172.16.50.1) pelo seu (172.16.1.51) e guarda a correspondência numa tabela, usando portas ou, no ICMP, o identificador. Quando chega a resposta, faz a troca inversa e entrega-a ao computador certo. Assim, várias máquinas partilham um único endereço e as redes internas não precisam de ser conhecidas no exterior.

**O que acontece quando o tuxY3 executa ping para o servidor FTP com NAT desativado? Porquê?**
Não há resposta (100% de perda): na captura do tux53 só aparecem Echo Requests. Sem NAT, os pedidos saem do RC com origem 172.16.50.1, e o servidor FTP não tem rota para 172.16.50.0/24 através do nosso RC, por isso as respostas não conseguem voltar. Com NAT, a origem passa a ser 172.16.1.51, que está na rede do servidor.

(A captura foi feita no tux53, por isso não mostra o que se passa do lado do servidor. A falta de rota de regresso é a explicação que encaixa no resultado.)

![alt text](image.png)