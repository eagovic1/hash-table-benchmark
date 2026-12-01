# NASP – Heš tabele

Projekat iz predmeta **Napredni algoritmi i strukture podataka** (ETF Sarajevo, 2026/27).

## Tema

Upoređivanje brzine i efikasnosti različitih heš algoritama nad većim skupovima podataka.

Cilj je implementirati četiri heš tabele u C++ i eksperimentalno uporediti njihove performanse:
vrijeme umetanja, vrijeme pretrage i zauzeće memorije, za skupove od 10³ do 10⁷ ključeva.

## Algoritmi

- **Universal Chaining** ([include/chaining.hpp](include/chaining.hpp)): kolizije se rješavaju povezanim
  listama, uz univerzalnu heš funkciju (CLRS, pogl. 11).
- **FKS Perfect Hashing** ([include/fks.hpp](include/fks.hpp)): dvonivojska tabela bez kolizija za statički
  skup, pretraga O(1) u najgorem slučaju (Fredman, Komlós, Szemerédi, 1984).
- **Cuckoo Hashing** ([include/cuckoo.hpp](include/cuckoo.hpp)): dvije tabele i dvije heš funkcije, pretraga
  provjerava najviše dva mjesta (Pagh i Rodler, 2004).
- **Swiss Table** ([include/swiss_table.hpp](include/swiss_table.hpp)): otvoreno adresiranje s jednim
  kontrolnim bajtom po mjestu i grupama od 8 mjesta. Kontrolni bajtovi grupe porede se odjednom,
  bitovskim operacijama nad 64-bitnom riječi. Dizajn je Googleov (Abseil, 2017); na njemu je i Rustov
  `HashMap` (od 2019) i ugrađeni `map` u Go-u od verzije 1.24 (2025).
- Referenca: `std::unordered_set` ([include/std_reference.hpp](include/std_reference.hpp)) sa istom heš
  funkcijom, za provjeru ispravnosti i kao dodatna tačka poređenja.

## Struktura

```
include/   heš funkcija, četiri tabele, referenca i generisanje ključeva (header-only)
src/       test.cpp (provjera ispravnosti), bench.cpp (mjerenje, CSV izlaz)
scripts/   plot.py (grafici i tabela iz CSV-a)
results/   lv3.csv, lv3_meta.txt (procesor, kompajler), summary.md, plots/*.png
```

## Pokretanje

Potrebni su C++17 kompajler (g++ ili clang++) i `make`, a za grafike Python 3. Na Windowsu se koristi
g++ iz MSYS2/MinGW; grafici se tada prave sa `make plots PYTHON=.venv/Scripts/python`.

```bash
make test            # provjera ispravnosti prema std::unordered_set
make test-sanitize   # isto, uz AddressSanitizer i UndefinedBehaviorSanitizer
make bench           # mjerenja za n = 10^3..10^6 → results/lv3.csv i results/lv3_meta.txt
make venv            # jednom: virtualno okruženje s matplotlib
make plots           # grafici → results/plots/, tabela → results/summary.md
```

Program za mjerenje prima i opcije, npr. za mjerenja do 10⁷:

```bash
./build/bench --n 1e3,1e4,1e5,1e6,1e7 --dist uniform,dense --seeds 5 --queries 1e6 --out results/lv4.csv
```

## Metodologija

- **Heš funkcija:** h(k) = ((a·k + b) mod p) mod m, p = 2⁶¹ − 1, ista familija za sve tabele.
  Swiss Table iz iste vrijednosti x = (a·k + b) mod p uzima 7 nižih bita kao otisak (H2), a ostatak
  bira grupu (H1). `std::unordered_set` dobija x i sam radi "mod broj kanti".
- **Ključevi:** 64-bitni cijeli brojevi iz opsega [0, p − 1], jer je familija univerzalna samo za
  ključeve manje od p. Uniformni ključevi su nasumični bez ponavljanja. Uzastopni ključevi su
  0, 1, …, n − 1 i umeću se redom.
- **Pretrage:** 10⁶ uspješnih (nasumičan uzorak iz skupa) i 10⁶ neuspješnih (ključevi koji nisu u
  skupu), nasumičnim redom.
- **Umetanje** ima skupovnu semantiku kod svih tabela, kao `std::unordered_set`: duplikat se odbija.
  Zato je umetanje kod Chaininga O(1 + α), a ne O(1).
- **Veličina tabele** se zadaje unaprijed prema α, pa tabele ne rastu tokom mjerenja.
- **Dvije mjere izgradnje:** *umetanje* je samo petlja umetanja u već napravljenu tabelu. *Izgradnja
  od nule* uključuje i alokaciju i inicijalizaciju tabele. Ona je direktno uporediva s FKS-om, koji je
  statičan i nema umetanje, pa se kod njega mjeri cijela izgradnja. `std::unordered_set` u oba
  slučaja alocira čvor za svaki ključ.
- **Ponavljanja:** za malo n umetanje se ponavlja na novoj tabeli dok ukupno ne bude bar 10⁶ umetanja.
  Svako ponavljanje koristi drugu funkciju iz familije, a pretrage se mjere na tabeli iz zadnjeg
  ponavljanja. Kad bi se isti ključevi umetali istim redom s istom funkcijom, procesor bi naučio taj
  niz, pa bi umetanje za malo n izgledalo i do 5× brže nego što jeste.
- **Seed-ovi:** svako mjerenje se radi sa 5 seed-ova (novi ključevi i nova funkcija iz familije) i uzima
  se medijana. Usput se provjerava da su svi pogoci nađeni i da nijedan promašaj nije prijavljen.
- **Stabilnost mjerenja:** prije mjerenja ide 1 s zagrijavanja. Seed-ovi su najvanjska petlja, pa je
  pet mjerenja iste konfiguracije raspoređeno kroz cijelo izvođenje. Na macOS-u proces traži najviši
  QoS prioritet. Prije i poslije svakog bloka kratka kalibracija provjerava da je proces na brzom
  jezgru. Ako nije, program čeka i blok mjeri ponovo, a blok koji ni iz trećeg pokušaja nije čist
  dobija status `slow` i izostavlja se iz grafika. Dva uzastopna pokretanja razlikuju se u medijani
  za oko 1–2%. Za čista mjerenja laptop treba biti na punjaču, a ostali programi zatvoreni.
- **Memorija** je logička veličina struktura, bez režije alokatora. Za `std::unordered_set` mjeri se
  alokatorom koji broji tražene bajtove.
- **Vremena** su propusnost: prosjek po operaciji kad se izvršava niz nezavisnih operacija.
- **Swiss Table:** grupe se obilaze trouglastim nizom g, g+1, g+3, g+6, … kao u Abseil-u i Go-u.
  Broj grupa se ovdje bira tačno prema α (nije stepen dvojke), pa niz nakon G koraka prelazi u
  linearni, da bi se prazno mjesto uvijek našlo. Brisanje nije implementirano jer nije dio eksperimenta.

## Prvi rezultati (LV3)

Apple M5, 16 GB RAM, Apple clang 21 (to je `g++` na macOS-u), `-O2`. Medijane 5 seed-ova za n = 10⁶,
uniformni ključevi:

| Algoritam | α | Umetanje (ns/ključ) | Izgradnja od nule (ns/ključ) | Uspješna pretraga (ns) | Neuspješna pretraga (ns) | Memorija (B/ključ) |
|---|---:|---:|---:|---:|---:|---:|
| Swiss Table | 0,5 | 5,9 | 6,3 | 2,9 | 3,2 | 18,0 |
| Swiss Table | 0,875 | 6,1 | 6,3 | 5,6 | 19,9 | 10,3 |
| Cuckoo | 0,45 | 12,2 | 12,3 | 5,4 | 2,5 | 17,8 |
| Universal Chaining | 1 | 8,8 | 9,0 | 9,8 | 12,2 | 24,0 |
| FKS | – | – | 13,0 | 11,2 | 12,3 | 40,0 |
| std::unordered_set | 1 | 32,0 | 32,1 | 17,7 | 24,5 | 32,0 |

Sve konfiguracije i posebne metrike su u [results/summary.md](results/summary.md), a grafici u
[results/plots](results/plots).

Zapažanja:

1. **Swiss Table pri istoj memoriji kao Cuckoo** (α = 0,5 prema α = 0,45, oko 18 B po ključu): umetanje
   je oko 2× brže, a uspješna pretraga oko 1,8× brža. Neuspješna pretraga je oko 1,3× sporija.
2. **Swiss Table pri α = 0,875** troši najmanje memorije (10,3 B po ključu, 42% manje od Cuckooa s
   α = 0,45 i 57% manje od Chaininga s α = 1), uz brzo umetanje i uspješnu pretragu. Neuspješna
   pretraga je tada spora, jer pri popunjenosti od 87,5% češće obiđe više grupa dok ne nađe prazno mjesto.
3. **Cuckoo** ima najbrže neuspješne pretrage (uvijek tačno dvije provjere), ali sporije umetanje i
   više memorije.
4. **FKS** garantuje O(1) u najgorem slučaju. Do n = 10⁵ ima drugu najbržu uspješnu pretragu među
   konfiguracijama iz tabele iznad, iza Swiss Table s α = 0,5. Brži su još samo Cuckoo s α = 0,1 (80 B
   po ključu) i Swiss Table s α = 0,75. Pri n = 10⁶ uspješna pretraga je oko 2× sporija nego kod Swiss Table (α = 0,875) i
   Cuckooa (α = 0,45), a neuspješna oko 5× sporija nego kod Cuckooa. Svaka pretraga ima dva zavisna
   pristupa memoriji (prvo opis kante, pa mjesto), a struktura od oko 40 MB vjerovatno više ne staje u
   keš. Sa oko 40 B po ključu FKS troši više memorije od svih konfiguracija u gornjoj tabeli: 24 B po
   kanti (a, b, pomak, veličina) i oko 16 B za sekundarne tabele. Samo Cuckoo s α ≤ 0,2 troši još
   više. Izgradnja je oko 2× sporija od izgradnje Swiss Table. Nepraznoj kanti u prosjeku treba 1,16
   pokušaja, a teorija daje očekivano najviše 2. Kanta s jednim ključem uvijek uspije iz prvog pokušaja.
5. **Uzastopni ključevi:** rezultat jako zavisi od toga koja je funkcija izabrana iz familije, iako je
   skup ključeva uvijek isti (vidi `stability.png`). Kod Chaininga (α = 1) najduža lista ide od 2 do 11,
   a neuspješna pretraga u Swiss Table (α = 0,5) od 2,1 do 11,5 ns. Univerzalnost garantuje samo
   prosjek preko izbora funkcije, a ne ponašanje svake pojedinačne funkcije. Za linearno ispitivanje,
   koje je po obrascu pristupa najbliže Swiss Table, poznato je da linearna 2-nezavisna familija nije
   dovoljna za dobre garancije. Pătraşcu i Thorup (ICALP 2010) pokazuju da je potrebna 5-nezavisnost,
   što se poklapa s gornjom granicom koju su dali Pagh, Pagh i Ružić (STOC 2007).
