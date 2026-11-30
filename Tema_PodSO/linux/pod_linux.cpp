// pod_linux.cpp - Podul cu greutate limitata, VERSIUNEA FINALA (Linux)
// Varianta: W = 7, K = 3, P = 1, cu ambulante (*)
// Sincronizare: NUMAI semafoare POSIX (sem_t, sem_wait, sem_post).
//
// Compilare: g++ -O2 -Wall -pthread pod_linux.cpp -o pod
// Rulare:    ./pod [nr_masini=60] [seed=time] [procent_ambulante=10] [interval_max_ms=100]
// Log:       pod_log.txt  (si pe ecran)
//
// Ideea: "semafor privat" + dispecer.
//  - mutexSem (semafor binar) protejeaza toata starea comuna.
//  - fiecare masina are semaforul ei privat, initializat cu 0; asteapta pe el
//    (blocant, fara busy-waiting) pana cand dispecerul ii da voie sa intre.
//  - dispecer() ruleaza cu mutexSem luat, dupa fiecare REQ si fiecare EXIT,
//    si lasa sa intre, una cate una, masinile care au voie (poateIntra()).

#include <pthread.h>
#include <semaphore.h>
#include <time.h>
#include <unistd.h>
#include <cstdio>
#include <cstdlib>
#include <vector>

const int W = 7;   // greutatea maxima pe pod (regula b)
const int K = 3;   // max masini din sens opus care intra inaintea unei masini (regula f)
const int P = 1;   // max masini din acelasi sens, venite dupa ea, care o depasesc (regula g)

enum { NORD = 0, SUD = 1 };   // N = de la nord la sud, S = de la sud la nord

struct Masina {
    int  id, sens, g;
    bool amb;                 // ambulanta?
    int  plecare_ms;          // cand cere accesul (fata de pornirea programului)
    int  traversare_ms;       // cat dureaza traversarea
    long nrCerere;            // ordinea in care a cerut accesul
    int  opuse;               // masini obisnuite din sens opus intrate dupa REQ-ul ei   (f)
    int  depasiri;            // masini obisnuite din acelasi sens, cerute dupa ea, intrate (g)
    sem_t semPrivat;          // aici asteapta voia de intrare
};

// ---------------- starea comuna (protejata de mutexSem) ----------------
sem_t mutexSem;
int   sensPod = NORD, nrPePod = 0, greutatePePod = 0;
std::vector<Masina*> coada;   // masinile care asteapta, in ordinea cererii
long  contorCereri = 0;
int   nrFortari = 0;          // de cate ori a fost nevoie de iesirea de siguranta (vezi dispecer)

FILE* flog;
struct timespec t0;

long long acum_us() {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (t.tv_sec - t0.tv_sec) * 1000000LL + (t.tv_nsec - t0.tv_nsec) / 1000;
}

// se apeleaza DOAR cu mutexSem luat, deci liniile din log sunt in ordinea reala
void scrieLog(Masina* m, const char* ev) {
    char linie[128];
    snprintf(linie, sizeof linie, "%lld %d %c %d %s %s %d\n", acum_us(), m->id,
             m->sens == NORD ? 'N' : 'S', m->g, m->amb ? "AMB" : "NORM", ev, greutatePePod);
    fputs(linie, flog);
    fputs(linie, stdout);
}

// Poate masina m sa intre ACUM fara sa incalce vreo regula?
bool poateIntra(Masina* m) {
    if (nrPePod > 0 && sensPod != m->sens) return false;          // a) sensuri opuse
    if (greutatePePod + m->g > W)         return false;          // b) greutate

    for (Masina* x : coada) {
        if (x == m) continue;
        if (m->amb) {
            // h) ambulanta trece de masinile obisnuite; cedeaza doar unei
            //    ambulante mai vechi din sens opus (ca ambulantele sa nu se infometeze intre ele)
            if (x->amb && x->sens != m->sens && x->nrCerere < m->nrCerere) return false;
            continue;
        }
        if (x->amb) return false;                                   // h) asteapta o ambulanta
        if (x->sens != m->sens && x->opuse >= K) return false;      // f) x a "vazut" deja K opuse
        if (x->sens == m->sens && x->nrCerere < m->nrCerere
            && x->depasiri >= P) return false;                      // g) x a fost depasita de P ori
    }
    return true;
}

void lasaSaIntre(Masina* m) {
    for (size_t i = 0; i < coada.size(); i++)
        if (coada[i] == m) { coada.erase(coada.begin() + i); break; }

    // actualizam contoarele masinilor obisnuite care raman sa astepte
    // (ambulantele nu se numara la f/g - vezi README)
    if (!m->amb)
        for (Masina* x : coada) {
            if (x->amb) continue;
            if (x->sens != m->sens)              x->opuse++;     // f
            else if (x->nrCerere < m->nrCerere)  x->depasiri++;  // g
        }

    sensPod = m->sens;
    nrPePod++;
    greutatePePod += m->g;
    scrieLog(m, "ENTER");
    sem_post(&m->semPrivat);      // trezim masina
}

void dispecer() {
    for (;;) {
        Masina* ales = nullptr;
        for (Masina* m : coada)                  // in ordinea cererii -> cea mai veche are prioritate
            if (poateIntra(m)) { ales = m; break; }

        if (!ales && nrPePod == 0 && !coada.empty()) {
            // Iesire de siguranta: podul e gol si nimeni nu poate intra fara sa incalce f).
            // Se intampla doar daca in AMBELE sensuri exista cate o masina care a vazut
            // deja K masini opuse - atunci f) nu poate fi respectata pentru toate (README).
            // Lasam sa intre cea mai veche, ca sa nu apara blocaj (deadlock).
            ales = coada.front();
            nrFortari++;
        }
        if (!ales) return;
        lasaSaIntre(ales);
    }
}

void* firMasina(void* arg) {
    Masina* m = (Masina*)arg;

    // ---- cerere de acces ----
    sem_wait(&mutexSem);
    m->nrCerere = contorCereri++;
    m->opuse = m->depasiri = 0;
    coada.push_back(m);
    scrieLog(m, "REQ");
    dispecer();                   // poate chiar m intra imediat
    sem_post(&mutexSem);

    sem_wait(&m->semPrivat);      // asteptare blocanta pana primeste voie

    // ---- traversare (in afara sectiunii critice) ----
    usleep(m->traversare_ms * 1000);

    // ---- iesire ----
    sem_wait(&mutexSem);
    nrPePod--;
    greutatePePod -= m->g;
    scrieLog(m, "EXIT");
    dispecer();                   // s-a eliberat loc: poate intra cineva
    sem_post(&mutexSem);
    return nullptr;
}

int main(int argc, char** argv) {
    int n    = argc > 1 ? atoi(argv[1]) : 60;
    int seed = argc > 2 ? atoi(argv[2]) : (int)time(nullptr);
    int pAmb = argc > 3 ? atoi(argv[3]) : 10;
    int dMax = argc > 4 ? atoi(argv[4]) : 100;   // pauza maxima intre doua cereri
    srand(seed);

    flog = fopen("pod_log.txt", "w");
    if (!flog) { perror("pod_log.txt"); return 1; }
    sem_init(&mutexSem, 0, 1);

    // parametrii aleatori se genereaza aici, inainte de a porni firele
    std::vector<Masina> masini(n);
    int t = 0;
    for (int i = 0; i < n; i++) {
        Masina& m = masini[i];
        m.id = i + 1;
        m.sens = rand() % 2;
        m.g = 1 + rand() % 3;
        m.amb = (rand() % 100) < pAmb;
        t += rand() % (dMax + 1);           // intre doua cereri: 0..dMax ms
        m.plecare_ms = t;
        m.traversare_ms = 40 + rand() % 81; // traversare: 40..120 ms
        sem_init(&m.semPrivat, 0, 0);
    }

    clock_gettime(CLOCK_MONOTONIC, &t0);
    std::vector<pthread_t> fire(n);
    for (int i = 0; i < n; i++) {
        long long asteapta = masini[i].plecare_ms * 1000LL - acum_us();
        if (asteapta > 0) usleep(asteapta);
        pthread_create(&fire[i], nullptr, firMasina, &masini[i]);
    }
    for (int i = 0; i < n; i++) pthread_join(fire[i], nullptr);

    fclose(flog);
    for (auto& m : masini) sem_destroy(&m.semPrivat);
    sem_destroy(&mutexSem);
    fprintf(stderr, "Gata: %d masini, seed=%d, iesiri de siguranta=%d\n", n, seed, nrFortari);
    return 0;
}
