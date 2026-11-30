// pod_windows.cpp - Podul cu greutate limitata, VERSIUNEA FINALA (Windows)
// Varianta: W = 7, K = 3, P = 1, cu ambulante (*)
// Sincronizare: NUMAI CRITICAL_SECTION + CONDITION_VARIABLE.
//
// Compilare (Visual Studio, Developer Command Prompt): cl /EHsc /O2 pod_windows.cpp
// Compilare (MinGW-w64):                              g++ -O2 pod_windows.cpp -o pod.exe
// Rulare:    pod.exe [nr_masini=60] [seed=time] [procent_ambulante=10] [interval_max_ms=100]
// Log:       pod_log.txt  (si pe ecran)
//
// Aceeasi logica ca in varianta Linux:
//  - cs (CRITICAL_SECTION) protejeaza starea comuna;
//  - fiecare masina are variabila ei de conditie si un flag aPrimitVoie;
//    asteapta cu SleepConditionVariableCS (blocant, fara busy-waiting);
//  - dispecer() ruleaza dupa fiecare REQ si EXIT si da voie masinilor care pot intra.

#define _CRT_SECURE_NO_WARNINGS
#include <windows.h>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <vector>

const int W = 7;   // greutatea maxima pe pod (regula b)
const int K = 3;   // max masini din sens opus care intra inaintea unei masini (regula f)
const int P = 1;   // max masini din acelasi sens, venite dupa ea, care o depasesc (regula g)

enum { NORD = 0, SUD = 1 };

struct Masina {
    int  id, sens, g;
    bool amb;
    int  plecare_ms, traversare_ms;
    long nrCerere;
    int  opuse;                 // (f)
    int  depasiri;              // (g)
    bool aPrimitVoie;           // setat de dispecer
    CONDITION_VARIABLE cv;      // aici asteapta voia de intrare
};

// ---------------- starea comuna (protejata de cs) ----------------
CRITICAL_SECTION cs;
int  sensPod = NORD, nrPePod = 0, greutatePePod = 0;
std::vector<Masina*> coada;
long contorCereri = 0;
int  nrFortari = 0;

FILE* flog;
LARGE_INTEGER t0, frecventa;

long long acum_us() {
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return (t.QuadPart - t0.QuadPart) * 1000000LL / frecventa.QuadPart;
}

void scrieLog(Masina* m, const char* ev) {
    char linie[128];
    snprintf(linie, sizeof linie, "%lld %d %c %d %s %s %d\n", acum_us(), m->id,
             m->sens == NORD ? 'N' : 'S', m->g, m->amb ? "AMB" : "NORM", ev, greutatePePod);
    fputs(linie, flog);
    fputs(linie, stdout);
}

bool poateIntra(Masina* m) {
    if (nrPePod > 0 && sensPod != m->sens) return false;          // a)
    if (greutatePePod + m->g > W)         return false;          // b)

    for (Masina* x : coada) {
        if (x == m) continue;
        if (m->amb) {
            if (x->amb && x->sens != m->sens && x->nrCerere < m->nrCerere) return false;
            continue;
        }
        if (x->amb) return false;                                   // h)
        if (x->sens != m->sens && x->opuse >= K) return false;      // f)
        if (x->sens == m->sens && x->nrCerere < m->nrCerere
            && x->depasiri >= P) return false;                      // g)
    }
    return true;
}

void lasaSaIntre(Masina* m) {
    for (size_t i = 0; i < coada.size(); i++)
        if (coada[i] == m) { coada.erase(coada.begin() + i); break; }

    if (!m->amb)
        for (Masina* x : coada) {
            if (x->amb) continue;
            if (x->sens != m->sens)              x->opuse++;
            else if (x->nrCerere < m->nrCerere)  x->depasiri++;
        }

    sensPod = m->sens;
    nrPePod++;
    greutatePePod += m->g;
    scrieLog(m, "ENTER");
    m->aPrimitVoie = true;
    WakeConditionVariable(&m->cv);
}

void dispecer() {
    for (;;) {
        Masina* ales = nullptr;
        for (Masina* m : coada)
            if (poateIntra(m)) { ales = m; break; }

        if (!ales && nrPePod == 0 && !coada.empty()) {
            // iesire de siguranta anti-blocaj (vezi comentariul din varianta Linux / README)
            ales = coada.front();
            nrFortari++;
        }
        if (!ales) return;
        lasaSaIntre(ales);
    }
}

DWORD WINAPI firMasina(LPVOID arg) {
    Masina* m = (Masina*)arg;

    EnterCriticalSection(&cs);
    m->nrCerere = contorCereri++;
    m->opuse = m->depasiri = 0;
    coada.push_back(m);
    scrieLog(m, "REQ");
    dispecer();
    while (!m->aPrimitVoie)                       // bucla: protectie la treziri false
        SleepConditionVariableCS(&m->cv, &cs, INFINITE);
    LeaveCriticalSection(&cs);

    Sleep(m->traversare_ms);                      // traversarea

    EnterCriticalSection(&cs);
    nrPePod--;
    greutatePePod -= m->g;
    scrieLog(m, "EXIT");
    dispecer();
    LeaveCriticalSection(&cs);
    return 0;
}

int main(int argc, char** argv) {
    int n    = argc > 1 ? atoi(argv[1]) : 60;
    int seed = argc > 2 ? atoi(argv[2]) : (int)time(nullptr);
    int pAmb = argc > 3 ? atoi(argv[3]) : 10;
    int dMax = argc > 4 ? atoi(argv[4]) : 100;
    srand(seed);

    flog = fopen("pod_log.txt", "w");
    if (!flog) { perror("pod_log.txt"); return 1; }
    InitializeCriticalSection(&cs);

    std::vector<Masina> masini(n);
    int t = 0;
    for (int i = 0; i < n; i++) {
        Masina& m = masini[i];
        m.id = i + 1;
        m.sens = rand() % 2;
        m.g = 1 + rand() % 3;
        m.amb = (rand() % 100) < pAmb;
        t += rand() % (dMax + 1);
        m.plecare_ms = t;
        m.traversare_ms = 40 + rand() % 81;
        m.aPrimitVoie = false;
        InitializeConditionVariable(&m.cv);
    }

    QueryPerformanceFrequency(&frecventa);
    QueryPerformanceCounter(&t0);
    std::vector<HANDLE> fire(n);
    for (int i = 0; i < n; i++) {
        long long asteapta = masini[i].plecare_ms * 1000LL - acum_us();
        if (asteapta > 0) Sleep((DWORD)(asteapta / 1000));
        fire[i] = CreateThread(nullptr, 0, firMasina, &masini[i], 0, nullptr);
    }
    // WaitForMultipleObjects accepta max 64 de handle-uri, asa ca asteptam pe rand
    for (int i = 0; i < n; i++) {
        WaitForSingleObject(fire[i], INFINITE);
        CloseHandle(fire[i]);
    }

    fclose(flog);
    DeleteCriticalSection(&cs);
    fprintf(stderr, "Gata: %d masini, seed=%d, iesiri de siguranta=%d\n", n, seed, nrFortari);
    return 0;
}
