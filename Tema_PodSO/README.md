# Podul cu greutate limitată

Varianta: **W = 7, K = 3, P = 1**, cu ambulanțe.
Linux: numai semafoare POSIX. Windows: CRITICAL_SECTION + CONDITION_VARIABLE.

## Structura
Starea podului (sens, număr de mașini, greutate) și coada mașinilor care așteaptă (în ordinea
cererii) sunt protejate de un semafor binar (Windows: secțiune critică). Fiecare mașină așteaptă
blocant pe semaforul ei privat (Windows: variabila ei de condiție). După fiecare REQ și fiecare
EXIT rulează `dispecer()`. Acesta parcurge coada de la cea mai veche mașină și lasă să intre,
pe rând, toate mașinile pentru care `poateIntra()` întoarce adevărat. ENTER se scrie în log chiar
în momentul admiterii, sub excludere mutuală. Nu există așteptare activă.

## Cum se respectă f) și g)
Fiecare mașină obișnuită care așteaptă are două contoare, actualizate la fiecare intrare:
- `opuse`: câte mașini din sens opus au intrat de la cererea ei (regula f);
- `depasiri`: câte mașini din același sens, care au cerut după ea, au intrat (regula g).

O mașină C nu primește voie să intre dacă:
- în sens opus așteaptă o mașină cu `opuse == K`, pentru că C ar fi a (K+1)-a;
- în același sens așteaptă o mașină mai veche cu `depasiri == P`, pentru că C ar fi a (P+1)-a
  depășire.

Contoarele nu pot depăși deci limitele. Mașina „protejată” nu rămâne blocată: cele din fața ei
ies într-un timp finit (regula c), iar când greutatea îi permite, ea intră. Cea mai veche mașină
dintr-un sens nu e niciodată oprită de regula g). Așa fiecare mașină intră în cele din urmă.

## De ce f) și g) nu contrazic e)
Regula e) interzice doar așteptarea *fără motiv*.
- f) blochează o mașină doar când în sens opus așteaptă o mașină care și-a epuizat limita K.
  Atunci a treia condiție din e) („nu așteaptă nicio mașină din sens opus”) nu e îndeplinită,
  deci e) nu obligă mașina să intre.
- g) blochează o mașină doar când în același sens o așteaptă o mașină mai veche, depășită deja
  de P ori. Motivul este chiar respectarea lui g). Fără această excepție, o mașină grea ar fi
  depășită la nesfârșit, exact situația pe care g) o interzice.

În toate celelalte cazuri, `poateIntra()` verifică doar a) și b). O mașină care încape intră deci
imediat, în aceeași secțiune critică în care s-a schimbat starea. Verificatorul atașat confirmă
că nicio mașină nu a fost ținută pe loc altfel.

## Ambulanțe (h)
Cât timp așteaptă o ambulanță, nicio mașină obișnuită nu intră, din niciun sens. Ambulanțele
respectă doar a) și b). Între ele, o ambulanță cedează unei ambulanțe mai vechi din sens opus, ca
să nu se înfometeze una pe alta. La f) și g) se numără doar mașinile obișnuite: regulile rămân
valabile între mașinile obișnuite, iar ambulanțele au prioritate.

## Observație: limita teoretică a regulii f)
Dacă așteaptă simultan K+1 mașini în fiecare sens, f) nu poate fi respectată pentru toate:
ultima care intră ar vedea K+1 mașini opuse intrând înaintea ei. Ca să nu apară blocaj,
dispecerul are o ieșire de siguranță: dacă podul e gol și nimeni nu poate intra, intră cea mai
veche mașină. Programul afișează de câte ori s-a întâmplat. La încărcarea folosită (60 de fire,
cereri la 0–100 ms, traversare 40–120 ms) valoarea a fost 0 în toate testele.
