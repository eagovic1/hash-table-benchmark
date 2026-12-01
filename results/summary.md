# Rezultati mjerenja (n = 1.000.000)

Apple M5; medijana 5 seed-ova. Vremena su u nanosekundama po ključu ili po upitu.

- **Umetanje:** samo petlja umetanja, u tabelu unaprijed zadane veličine. FKS je statičan i nema umetanje.
- **Izgradnja od nule:** alokacija i inicijalizacija tabele i sva umetanja, podijeljeno s n; za FKS cijela izgradnja.

## Uniformno nasumični ključevi

| Algoritam | α | Umetanje | Izgradnja od nule | Uspješna pretraga | Neuspješna pretraga | Memorija (B/ključ) | Neuspješna, min–max |
|---|---:|---:|---:|---:|---:|---:|---:|
| Swiss Table | 0,5 | 5,9 | 6,3 | 2,9 | 3,2 | 18,0 | 3,2–3,3 |
| Swiss Table | 0,75 | 5,2 | 5,4 | 3,8 | 9,8 | 12,0 | 9,7–10,1 |
| Swiss Table | 0,875 | 6,1 | 6,3 | 5,6 | 19,9 | 10,3 | 19,6–20,1 |
| Cuckoo | 0,1 | 19,3 | 20,2 | 5,5 | 8,6 | 80,0 | 8,5–8,8 |
| Cuckoo | 0,2 | 16,4 | 16,9 | 4,8 | 6,7 | 40,0 | 6,5–6,8 |
| Cuckoo | 0,3 | 14,1 | 14,4 | 4,7 | 3,9 | 26,7 | 3,9–4,2 |
| Cuckoo | 0,4 | 11,2 | 11,3 | 5,1 | 2,8 | 20,0 | 2,7–2,9 |
| Cuckoo | 0,45 | 12,2 | 12,3 | 5,4 | 2,5 | 17,8 | 2,5–2,6 |
| Cuckoo | 0,49 | 16,1 | 16,3 | 5,7 | 2,2 | 16,3 | 2,2–2,3 |
| Universal Chaining | 0,5 | 6,4 | 6,7 | 7,2 | 9,2 | 32,0 | 8,9–9,4 |
| Universal Chaining | 1 | 8,8 | 9,0 | 9,8 | 12,2 | 24,0 | 11,9–12,7 |
| Universal Chaining | 2 | 10,9 | 11,0 | 15,1 | 16,7 | 20,0 | 16,3–17,3 |
| Universal Chaining | 4 | 15,2 | 15,3 | 20,8 | 24,1 | 18,0 | 23,8–24,7 |
| FKS | – | – | 13,0 | 11,2 | 12,3 | 40,0 | 12,3–12,5 |
| std::unordered_set | 1 | 32,0 | 32,1 | 17,7 | 24,5 | 32,0 | 24,4–24,8 |

Posebne metrike (medijana, osim gdje piše drugačije):

| Algoritam | α | Metrika |
|---|---:|---|
| Swiss Table | 0,5 | prosječna dužina ispitivanja 1,009 grupa, najduža 5 |
| Swiss Table | 0,75 | prosječna dužina ispitivanja 1,087 grupa, najduža 13 |
| Swiss Table | 0,875 | prosječna dužina ispitivanja 1,231 grupa, najduža 24 |
| Cuckoo | 0,1 | 0,10 izbacivanja po ključu; rehashova ukupno u 5 seed-ova: 0 |
| Cuckoo | 0,2 | 0,19 izbacivanja po ključu; rehashova ukupno u 5 seed-ova: 0 |
| Cuckoo | 0,3 | 0,30 izbacivanja po ključu; rehashova ukupno u 5 seed-ova: 0 |
| Cuckoo | 0,4 | 0,44 izbacivanja po ključu; rehashova ukupno u 5 seed-ova: 0 |
| Cuckoo | 0,45 | 0,56 izbacivanja po ključu; rehashova ukupno u 5 seed-ova: 0 |
| Cuckoo | 0,49 | 0,70 izbacivanja po ključu; rehashova ukupno u 5 seed-ova: 0 |
| Universal Chaining | 0,5 | najduža lista 7 (najviše 7) |
| Universal Chaining | 1 | najduža lista 8 (najviše 9) |
| Universal Chaining | 2 | najduža lista 12 (najviše 13) |
| Universal Chaining | 4 | najduža lista 16 (najviše 17) |
| FKS | – | prosječno 1,155 pokušaja po nepraznoj kanti, najviše 12; pokušaja na 1. nivou najviše 1 |

## Uzastopni (gusti) ključevi

| Algoritam | α | Umetanje | Izgradnja od nule | Uspješna pretraga | Neuspješna pretraga | Memorija (B/ključ) | Neuspješna, min–max |
|---|---:|---:|---:|---:|---:|---:|---:|
| Swiss Table | 0,5 | 5,7 | 6,0 | 2,8 | 2,4 | 18,0 | 2,1–11,5 |
| Swiss Table | 0,75 | 4,3 | 4,5 | 2,4 | 4,1 | 12,0 | 2,1–7,8 |
| Swiss Table | 0,875 | 3,2 | 3,4 | 2,5 | 9,9 | 10,3 | 5,1–13,2 |
| Cuckoo | 0,1 | 17,3 | 18,3 | 3,9 | 8,7 | 80,0 | 7,0–9,0 |
| Cuckoo | 0,2 | 14,1 | 14,6 | 2,6 | 6,7 | 40,0 | 5,1–7,0 |
| Cuckoo | 0,3 | 12,6 | 12,9 | 5,0 | 4,0 | 26,7 | 3,9–4,2 |
| Cuckoo | 0,4 | 6,5 | 6,7 | 3,2 | 2,8 | 20,0 | 2,8–2,9 |
| Cuckoo | 0,45 | 5,8 | 5,9 | 2,8 | 2,6 | 17,8 | 2,5–2,7 |
| Cuckoo | 0,49 | 6,8 | 6,9 | 3,2 | 2,2 | 16,3 | 2,2–2,3 |
| Universal Chaining | 0,5 | 3,7 | 4,0 | 6,0 | 6,6 | 32,0 | 3,5–8,1 |
| Universal Chaining | 1 | 2,7 | 2,9 | 8,5 | 6,3 | 24,0 | 3,4–11,0 |
| Universal Chaining | 2 | 2,5 | 2,6 | 10,0 | 8,2 | 20,0 | 3,4–12,8 |
| Universal Chaining | 4 | 2,4 | 2,5 | 16,3 | 13,7 | 18,0 | 3,2–19,3 |
| FKS | – | – | 11,8 | 10,8 | 9,7 | 37,5 | 4,2–11,7 |
| std::unordered_set | 1 | 12,2 | 12,3 | 15,6 | 15,4 | 32,0 | 7,0–17,9 |

Posebne metrike (medijana, osim gdje piše drugačije):

| Algoritam | α | Metrika |
|---|---:|---|
| Swiss Table | 0,5 | prosječna dužina ispitivanja 1,000 grupa, najduža 2 |
| Swiss Table | 0,75 | prosječna dužina ispitivanja 1,007 grupa, najduža 6 |
| Swiss Table | 0,875 | prosječna dužina ispitivanja 1,018 grupa, najduža 8 |
| Cuckoo | 0,1 | 0,00 izbacivanja po ključu; rehashova ukupno u 5 seed-ova: 1 |
| Cuckoo | 0,2 | 0,02 izbacivanja po ključu; rehashova ukupno u 5 seed-ova: 1 |
| Cuckoo | 0,3 | 0,31 izbacivanja po ključu; rehashova ukupno u 5 seed-ova: 2 |
| Cuckoo | 0,4 | 0,15 izbacivanja po ključu; rehashova ukupno u 5 seed-ova: 1 |
| Cuckoo | 0,45 | 0,13 izbacivanja po ključu; rehashova ukupno u 5 seed-ova: 0 |
| Cuckoo | 0,49 | 0,19 izbacivanja po ključu; rehashova ukupno u 5 seed-ova: 0 |
| Universal Chaining | 0,5 | najduža lista 1 (najviše 6) |
| Universal Chaining | 1 | najduža lista 2 (najviše 11) |
| Universal Chaining | 2 | najduža lista 3 (najviše 11) |
| Universal Chaining | 4 | najduža lista 6 (najviše 11) |
| FKS | – | prosječno 1,173 pokušaja po nepraznoj kanti, najviše 11; pokušaja na 1. nivou najviše 2 |
