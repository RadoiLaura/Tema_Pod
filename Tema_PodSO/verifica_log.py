#!/usr/bin/env python3
"""Verificator pentru log-ul temei "Podul cu greutate limitata".
Utilizare: python3 verifica_log.py pod_log.txt [W K P]   (implicit 7 3 1)

Verifica: formatul, ordinea REQ->ENTER->EXIT pentru fiecare fir, coloana
greutate_pe_pod, regulile a) b) c) e) f) g) h).
Interpretare folosita (vezi README): la f) si g) se numara doar masinile
obisnuite; ambulantele au prioritate (nicio masina obisnuita nu intra cat timp
asteapta o ambulanta). Ca informatie, se afiseaza si f/g numarand toate masinile.
"""
import re
import sys

LINIE = re.compile(r"^(\d+) (\d+) ([NS]) ([123]) (NORM|AMB) (REQ|ENTER|EXIT) (\d+)$")


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return 2
    W, K, P = (map(int, sys.argv[2:5]) if len(sys.argv) >= 5 else (7, 3, 1))
    erori, info = [], []

    def eroare(nr, msg):
        erori.append(f"linia {nr}: {msg}")

    with open(sys.argv[1], encoding="ascii", errors="replace") as f:
        linii = [l.rstrip("\r\n") for l in f if l.strip()]

    ev = []
    for nr, l in enumerate(linii, 1):
        m = LINIE.match(l)
        if not m:
            eroare(nr, f"format gresit: {l!r}")
            continue
        ts, fid, s, g, tip, e, gp = m.groups()
        ev.append((nr, int(ts), int(fid), s, int(g), tip, e, int(gp)))
    if erori:
        print("\n".join(erori[:20]))
        print(f"RESPINS: {len(erori)} linii nu respecta formatul")
        return 1

    masini = {}          # id -> dict
    asteapta = []        # id-uri in ordinea REQ
    pe_pod = {}          # id -> (sens, g)
    greutate = 0
    ts_prec = -1

    def sens_pod():
        return next(iter(pe_pod.values()))[0] if pe_pod else None

    def verifica_e(nr):
        """Nicio masina care asteapta nu trebuie sa fie 'libera' (regula e),
        tinand cont de exceptiile cerute de f), g), h)."""
        sp = sens_pod()
        for i in asteapta:
            x = masini[i]
            if sp is not None and sp != x["s"]:
                continue
            if greutate + x["g"] > W:
                continue
            if any(masini[j]["s"] != x["s"] for j in asteapta):
                continue                                     # asteapta cineva din sens opus
            if x["tip"] == "NORM":
                if any(masini[j]["tip"] == "AMB" for j in asteapta):
                    continue                                 # h)
                if any(masini[j]["tip"] == "NORM" and masini[j]["seq"] < x["seq"]
                       and masini[j]["dep"] >= P for j in asteapta):
                    continue                                 # g)
            eroare(nr, f"regula e): firul {i} putea intra dar a fost tinut pe loc")

    for k, (nr, ts, fid, s, g, tip, e, gp) in enumerate(ev):
        if ts < ts_prec:
            eroare(nr, "timestamp descrescator")
        ts_prec = ts

        # starea de dinaintea unui REQ/EXIT trebuie sa fie "stabila" (regula e)
        if e in ("REQ", "EXIT"):
            verifica_e(nr)

        if e == "REQ":
            if fid in masini:
                eroare(nr, f"firul {fid} cere accesul a doua oara")
                continue
            masini[fid] = dict(s=s, g=g, tip=tip, seq=len(masini), opu=0, dep=0,
                               opu_tot=0, dep_tot=0, stare="REQ", nr=nr)
            asteapta.append(fid)
        else:
            x = masini.get(fid)
            if x is None:
                eroare(nr, f"firul {fid}: {e} fara REQ")
                continue
            if (x["s"], x["g"], x["tip"]) != (s, g, tip):
                eroare(nr, f"firul {fid}: sens/greutate/tip diferite fata de REQ")
            if e == "ENTER":
                if x["stare"] != "REQ":
                    eroare(nr, f"firul {fid}: ENTER dupa {x['stare']}")
                    continue
                sp = sens_pod()
                if sp is not None and sp != s:
                    eroare(nr, f"regula a): firul {fid} ({s}) intra peste sens {sp}")
                if greutate + g > W:
                    eroare(nr, f"regula b): greutate {greutate + g} > {W}")
                if tip == "NORM" and any(masini[j]["tip"] == "AMB" for j in asteapta):
                    eroare(nr, f"regula h): firul {fid} (NORM) intra cat timp asteapta o ambulanta")
                if tip == "NORM":
                    if x["opu"] > K:
                        eroare(nr, f"regula f): firul {fid} a fost depasit de {x['opu']} masini opuse (> {K})")
                    if x["dep"] > P:
                        eroare(nr, f"regula g): firul {fid} a fost depasit de {x['dep']} masini venite dupa el (> {P})")
                    if x["opu_tot"] > K or x["dep_tot"] > P:
                        info.append(f"linia {nr}: firul {fid} - numarand si ambulantele: "
                                    f"opuse={x['opu_tot']}, depasiri={x['dep_tot']}")
                asteapta.remove(fid)
                for j in asteapta:                       # contoare f / g
                    y = masini[j]
                    if y["s"] != s:
                        y["opu_tot"] += 1
                        if tip == "NORM":
                            y["opu"] += 1
                    elif y["seq"] < x["seq"]:
                        y["dep_tot"] += 1
                        if tip == "NORM":
                            y["dep"] += 1
                pe_pod[fid] = (s, g)
                greutate += g
                x["stare"] = "ENTER"
            else:  # EXIT
                if x["stare"] != "ENTER":
                    eroare(nr, f"firul {fid}: EXIT dupa {x['stare']}")
                    continue
                del pe_pod[fid]
                greutate -= g
                x["stare"] = "EXIT"
        if gp != greutate:
            eroare(nr, f"ultima coloana {gp}, dar pe pod sunt {greutate} tone")

    verifica_e(len(linii) + 1)
    for i, x in masini.items():
        if x["stare"] != "EXIT":
            eroare(x["nr"], f"regula c): firul {i} nu a terminat (ultima stare {x['stare']})")

    n_amb = sum(1 for x in masini.values() if x["tip"] == "AMB")
    print(f"{len(ev)} evenimente, {len(masini)} fire ({n_amb} ambulante), W={W} K={K} P={P}")
    for l in info[:10]:
        print("  info:", l)
    if erori:
        print("\n".join(erori[:30]))
        print(f"RESPINS: {len(erori)} erori")
        return 1
    print("OK: toate regulile sunt respectate")
    return 0


if __name__ == "__main__":
    sys.exit(main())
