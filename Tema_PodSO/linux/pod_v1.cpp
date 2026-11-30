// pod_v1.cpp - Podul cu greutate limitata, VERSIUNEA 1 (FARA protectie la infometare)
// Varianta: W = 7. Respecta doar regulile a), b), c), e). Toate masinile sunt NORM.
// Sincronizare: numai semafoare POSIX.
//
// Compilare: g++ -O2 -Wall -pthread pod_v1.cpp -o pod_v1
// Rulare:    ./pod_v1 opus     -> o masina S asteapta cat timp vin mereu masini N
//            ./pod_v1 greu     -> o masina N de 3 t e depasita mereu de masini usoare N
//            ./pod_v1 aleator [nr_masini] [seed]
// Log:       pod_log.txt
//
// Structura e aceeasi ca la versiunea finala; difera doar poateIntra()
// (lipsesc verificarile pentru f, g, h) si nu exista contoarele opuse/depasiri.

#include <pthread.h>
#include <semaphore.h>
#include <time.h>
#include <unistd.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

const int W = 7;
enum { NORD = 0, SUD = 1 };

struct Masina {
    int id, sens, g;
    int plecare_ms, traversare_ms;
    sem_t semPrivat;
};

sem_t mutexSem;
int sensPod = NORD, nrPePod = 0, greutatePePod = 0;
std::vector<Masina*> coada;      // in ordinea cererii
FILE* flog;
struct timespec t0;

long long acum_us() {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (t.tv_sec - t0.tv_sec) * 1000000LL + (t.tv_nsec - t0.tv_nsec) / 1000;
}

void scrieLog(Masina* m, const char* ev) {
    char linie[128];
    snprintf(linie, sizeof linie, "%lld %d %c %d NORM %s %d\n", acum_us(), m->id,
             m->sens == NORD ? 'N' : 'S', m->g, ev, greutatePePod);
    fputs(linie, flog);
    fputs(linie, stdout);
}

bool poateIntra(Masina* m) {
    if (nrPePod > 0 && sensPod != m->sens) return false;   // a)
    if (greutatePePod + m->g > W) return false;           // b)
    return true;                                          // nimic despre f) si g)
}

void lasaSaIntre(Masina* m) {
    for (size_t i = 0; i < coada.size(); i++)
        if (coada[i] == m) { coada.erase(coada.begin() + i); break; }
    sensPod = m->sens;
    nrPePod++;
    greutatePePod += m->g;
    scrieLog(m, "ENTER");
    sem_post(&m->semPrivat);
}

void dispecer() {
    for (;;) {
        Masina* ales = nullptr;
        for (Masina* m : coada)
            if (poateIntra(m)) { ales = m; break; }
        if (!ales) return;
        lasaSaIntre(ales);
    }
}

void* firMasina(void* arg) {
    Masina* m = (Masina*)arg;
    sem_wait(&mutexSem);
    coada.push_back(m);
    scrieLog(m, "REQ");
    dispecer();
    sem_post(&mutexSem);

    sem_wait(&m->semPrivat);
    usleep(m->traversare_ms * 1000);

    sem_wait(&mutexSem);
    nrPePod--;
    greutatePePod -= m->g;
    scrieLog(m, "EXIT");
    dispecer();
    sem_post(&mutexSem);
    return nullptr;
}

void adauga(std::vector<Masina>& v, int plecare, int sens, int g, int trav) {
    Masina m;
    m.id = (int)v.size() + 1; m.sens = sens; m.g = g;
    m.plecare_ms = plecare; m.traversare_ms = trav;
    v.push_back(m);
}

int main(int argc, char** argv) {
    const char* scenariu = argc > 1 ? argv[1] : "aleator";
    std::vector<Masina> masini;

    if (!strcmp(scenariu, "opus")) {
        // un flux continuu de masini N (1 t, la 30 ms, traverseaza 100 ms):
        // podul nu se goleste niciodata, iar masina S (id 5) asteapta pana se termina fluxul
        for (int i = 0; i < 25; i++) {
            if (i == 4) adauga(masini, 100, SUD, 2, 100);
            adauga(masini, i * 30, NORD, 1, 100);
        }
    } else if (!strcmp(scenariu, "greu")) {
        // masini N de 1 t la 12 ms, traverseaza 100 ms: podul sta la 6-7 t.
        // Masina grea (id 7, 3 t) intra doar cand greutatea scade la 4 t - adica la final.
        for (int i = 0; i < 40; i++) {
            if (i == 6) adauga(masini, 62, NORD, 3, 100);
            adauga(masini, i * 12, NORD, 1, 100);
        }
    } else {
        int n = argc > 2 ? atoi(argv[2]) : 60;
        int seed = argc > 3 ? atoi(argv[3]) : (int)time(nullptr);
        srand(seed);
        int t = 0;
        for (int i = 0; i < n; i++) {
            t += rand() % 101;
            adauga(masini, t, rand() % 2, 1 + rand() % 3, 40 + rand() % 81);
        }
    }

    flog = fopen("pod_log.txt", "w");
    if (!flog) { perror("pod_log.txt"); return 1; }
    sem_init(&mutexSem, 0, 1);
    for (auto& m : masini) sem_init(&m.semPrivat, 0, 0);

    int n = (int)masini.size();
    clock_gettime(CLOCK_MONOTONIC, &t0);
    std::vector<pthread_t> fire(n);
    for (int i = 0; i < n; i++) {
        long long asteapta = masini[i].plecare_ms * 1000LL - acum_us();
        if (asteapta > 0) usleep(asteapta);
        pthread_create(&fire[i], nullptr, firMasina, &masini[i]);
    }
    for (int i = 0; i < n; i++) pthread_join(fire[i], nullptr);
    fclose(flog);
    return 0;
}
