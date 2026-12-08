# Exp 5 — DNS

Mesma topologia e mesmos cabos da exp 4.

## Configuração (tux52, tux53 e tux54)

```bash
echo "nameserver 10.227.20.3" | sudo tee /etc/resolv.conf
```

Nos tux, `/etc/resolv.conf` aponta para um ficheiro gerido pelo systemd-resolved, por isso a alteração pode perder-se quando a máquina reinicia.

## Resultados

| Teste | Resultado |
|---|---|
| `ping ftp.netlab.fe.up.pt` nos 3 tux | resolve para 172.16.1.10, 2/2 respostas |
| `ping www.wikipedia.org` no tux53 | resolve para 185.15.58.224, 4/4 respostas |
| `ping www.fe.up.pt` nos 3 tux | falhou na primeira tentativa ("Name or service not known"); repetido minutos depois, resolve para 193.136.38.80, 2/2 respostas |

O servidor DNS (10.227.20.3) está na rede de gestão, por isso a captura foi feita em `if_mng` e não em `if_e1`. O ping para a Internet também sai por essa interface, que tem a rota predefinida.

Ficheiros em `screenshots/`:
- `exp5_dns_config.txt` — configuração e testes nos 3 tux
- `exp5_ping.txt` — ping a www.wikipedia.org
- `exp5_dns_tux53` (pcap e png), `exp5_dns_detalhe.txt` — captura filtrada só com os pacotes deste teste
- `exp5_dns_tux53_completa.pcap` — captura original, com tráfego de outras máquinas do laboratório

---

## Respostas às questões

**Como configurar o serviço DNS num computador?**
Em Linux, indica-se o IP do servidor DNS no ficheiro `/etc/resolv.conf`:

```
nameserver 10.227.20.3
```

**Que pacotes são trocados pelo DNS e que informação transportam?**
São pares de pergunta e resposta, neste caso sobre UDP, para a porta 53 do servidor. Cada par tem o mesmo identificador (ID), que permite associar a resposta à pergunta.

| ID | Pergunta (tux53 → 10.227.20.3) | Resposta (10.227.20.3 → tux53) |
|---|---|---|
| 55163 | A: IPv4 de www.wikipedia.org? | CNAME dyna.wikimedia.org, A 185.15.58.224 |
| 53112 | AAAA: IPv6 de www.wikipedia.org? | CNAME dyna.wikimedia.org, AAAA 2a02:ec80:600:ed1a::1 |
| 35500 | PTR: nome de 185.15.58.224? | PTR text-lb.drmrs.wikimedia.org |

As perguntas A e AAAA acontecem antes do primeiro pacote ICMP, porque o ping precisa do IP para começar. A pergunta PTR (resolução inversa) vem depois da primeira resposta, para o ping poder mostrar o nome da máquina.
