// pod_v1_windows.cpp - Podul cu greutate limitata, VERSIUNEA 1 (FARA protectie la infometare)
// Varianta: W = 7. Respecta doar regulile a), b), c), e). Toate masinile sunt NORM.
// Sincronizare: numai CRITICAL_SECTION + CONDITION_VARIABLE.
//
// Compilare (Visual Studio): cl /EHsc /O2 pod_v1_windows.cpp
// Compilare (MinGW-w64):     g++ -O2 pod_v1_windows.cpp -o pod_v1.exe
// Rulare:    pod_v1_windows.exe opus     -> o masina S asteapta cat timp vin mereu masini N
//            pod_v1_windows.exe greu     -> o masina N de 3 t e depasita mereu de masini usoare
//            pod_v1_windows.exe aleator [nr_masini] [seed]
// Log:       pod_log.txt
//
// Aceeasi structura ca versiunea finala; difera doar poateIntra()
// (lipsesc verificarile pentru f, g, h) si nu exista contoarele opuse/depasiri.

#define _CRT_SECURE_NO_WARNINGS
#include <windows.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <vector>

const int W = 7;
enum { NORD = 0, SUD = 1 };

struct Masina {
    int  id, sens, g;
    int  plecare_ms, traversare_ms;
    bool aPrimitVoie;
    CONDITION_VARIABLE cv;
};

CRITICAL_SECTION cs;
int sensPod = NORD, nrPePod = 0, greutatePePod = 0;
std::vector<Masina*> coada;      // in ordinea cererii
FILE* flog;
LARGE_INTEGER t0, frecventa;

long long acum_us() {
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return (t.QuadPart - t0.QuadPart) * 1000000LL / frecventa.QuadPart;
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
    m->aPrimitVoie = true;
    WakeConditionVariable(&m->cv);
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

DWORD WINAPI firMasina(LPVOID arg) {
    Masina* m = (Masina*)arg;
    EnterCriticalSection(&cs);
    coada.push_back(m);
    scrieLog(m, "REQ");
    dispecer();
    while (!m->aPrimitVoie)
        SleepConditionVariableCS(&m->cv, &cs, INFINITE);
    LeaveCriticalSection(&cs);

    Sleep(m->traversare_ms);

    EnterCriticalSection(&cs);
    nrPePod--;
    greutatePePod -= m->g;
    scrieLog(m, "EXIT");
    dispecer();
    LeaveCriticalSection(&cs);
    return 0;
}

void adauga(std::vector<Masina>& v, int plecare, int sens, int g, int trav) {
    Masina m;
    m.id = (int)v.size() + 1; m.sens = sens; m.g = g;
    m.plecare_ms = plecare; m.traversare_ms = trav;
    m.aPrimitVoie = false;
    v.push_back(m);
}

int main(int argc, char** argv) {
    const char* scenariu = argc > 1 ? argv[1] : "aleator";
    std::vector<Masina> masini;

    if (!strcmp(scenariu, "opus")) {
        // flux continuu de masini N (1 t, la 30 ms, traverseaza 100 ms):
        // podul nu se goleste, iar masina S (id 5) asteapta pana se termina fluxul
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
    InitializeCriticalSection(&cs);
    for (auto& m : masini) InitializeConditionVariable(&m.cv);

    int n = (int)masini.size();
    QueryPerformanceFrequency(&frecventa);
    QueryPerformanceCounter(&t0);
    std::vector<HANDLE> fire(n);
    for (int i = 0; i < n; i++) {
        long long asteapta = masini[i].plecare_ms * 1000LL - acum_us();
        if (asteapta > 0) Sleep((DWORD)(asteapta / 1000));
        fire[i] = CreateThread(nullptr, 0, firMasina, &masini[i], 0, nullptr);
    }
    for (int i = 0; i < n; i++) {
        WaitForSingleObject(fire[i], INFINITE);
        CloseHandle(fire[i]);
    }
    fclose(flog);
    DeleteCriticalSection(&cs);
    return 0;
}
