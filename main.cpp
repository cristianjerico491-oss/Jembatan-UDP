#include <mod/amlmod.h>
#include <android/log.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <fcntl.h>
#include <cstring>
#include <cstdio>
#include <cmath>

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "GodotPhysics", __VA_ARGS__)

MYMOD(net.user.godotphysics, GodotPhysicsBridge, 1.0, User)

int sockfd = -1;
struct sockaddr_in godotAddr;
uintptr_t pGameLib = 0;

struct CVector { float x, y, z; };
struct CMatrix {
    CVector right; uint32_t pad1;
    CVector up;    uint32_t pad2;
    CVector at;    uint32_t pad3;
    CVector pos;   uint32_t pad4;
};

void* (*FindPlayerPed)(int playerId) = nullptr;
uintptr_t* pPedPool = nullptr;

// Helper untuk membaca matriks posisi Entity (Player/NPC)
CMatrix* GetEntityMatrix(void* entity) {
    if (!entity) return nullptr;
    return *(CMatrix**)((uintptr_t)entity + 0x14);
}

// Cari 1 NPC terdekat dalam radius 5 meter dari CJ
void* FindNearestPed(void* player, float maxDist) {
    if (!pPedPool || !*pPedPool) return nullptr;
    CMatrix* pMat = GetEntityMatrix(player);
    if (!pMat) return nullptr;

    uintptr_t pool = *pPedPool;
    uintptr_t objects = *(uintptr_t*)(pool + 0x00);
    uint8_t* byteMap  = *(uint8_t**)(pool + 0x04);
    int size          = *(int*)(pool + 0x08);

    void* bestPed = nullptr;
    float bestDist = maxDist;

    for (int i = 0; i < size; i++) {
        if ((byteMap[i] & 0x80) == 0) {
            void* ped = (void*)(objects + i * 0x7C4); // Ukuran CPed GTA SA Android
            if (ped == player) continue;

            CMatrix* mat = GetEntityMatrix(ped);
            if (!mat) continue;

            float dx = mat->pos.x - pMat->pos.x;
            float dy = mat->pos.y - pMat->pos.y;
            float dz = mat->pos.z - pMat->pos.z;
            float dist = sqrtf(dx*dx + dy*dy + dz*dz);

            if (dist < bestDist) {
                bestDist = dist;
                bestPed = ped;
            }
        }
    }
    return bestPed;
}

void InitUDP() {
    sockfd = socket(AF_INET, SOCK_DGRAM, 0);
    if (sockfd < 0) return;

    int flags = fcntl(sockfd, F_GETFL, 0);
    fcntl(sockfd, F_SETFL, flags | O_NONBLOCK);

    memset(&godotAddr, 0, sizeof(godotAddr));
    godotAddr.sin_family = AF_INET;
    godotAddr.sin_port = htons(8888);
    inet_pton(AF_INET, "127.0.0.1", &godotAddr.sin_addr);
}

void* activeTargetPed = nullptr;
CVector basePos = {0, 0, 0};

void (*ProcessGame)() = nullptr;
void HookOf_ProcessGame() {
    if (ProcessGame) ProcessGame();

    if (sockfd < 0 || !FindPlayerPed) return;
    void* player = FindPlayerPed(-1);
    if (!player) return;

    // Cari NPC terdekat dalam jarak 3 meter
    void* nearest = FindNearestPed(player, 3.0f);
    if (nearest) {
        CMatrix* nMat = GetEntityMatrix(nearest);
        if (nMat) {
            if (activeTargetPed != nearest) {
                activeTargetPed = nearest;
                basePos = nMat->pos;
                // Kirim gaya dorong kuat ke Godot saat target baru terkunci
                CMatrix* pMat = GetEntityMatrix(player);
                float fx = pMat ? pMat->up.x * 12.0f : 5.0f;
                float fy = pMat ? pMat->up.y * 12.0f : 5.0f;
                char hitMsg[64];
                snprintf(hitMsg, sizeof(hitMsg), "HIT,%.2f,%.2f,8.0", fx, fy);
                sendto(sockfd, hitMsg, strlen(hitMsg), 0, (struct sockaddr*)&godotAddr, sizeof(godotAddr));
            } else {
                // Kirim ping ringan agar Godot terus membalas posisi terbarunya
                const char* ping = "PING";
                sendto(sockfd, ping, strlen(ping), 0, (struct sockaddr*)&godotAddr, sizeof(godotAddr));
            }
        }
    } else {
        activeTargetPed = nullptr;
    }

    // Terima hasil fisika dari Godot dan terapkan ke NPC target
    char buffer[128];
    socklen_t len = sizeof(godotAddr);
    int n = recvfrom(sockfd, buffer, sizeof(buffer) - 1, 0, (struct sockaddr*)&godotAddr, &len);
    if (n > 0 && activeTargetPed) {
        buffer[n] = '\0';
        float gx, gy, gz, rx, ry, rz;
        if (sscanf(buffer, "POS,%f,%f,%f,%f,%f,%f", &gx, &gy, &gz, &rx, &ry, &rz) == 6) {
            CMatrix* tMat = GetEntityMatrix(activeTargetPed);
            if (tMat) {
                // Terapkan pergeseran posisi & kemiringan rotasi dari fisika Godot
                tMat->pos.x = basePos.x + gx;
                tMat->pos.y = basePos.y + gy;
                tMat->up.z  = sinf(rx);
                tMat->at.z  = cosf(rx);
            }
        }
    }
}

extern "C" void OnModLoad() {
    pGameLib = aml->GetLib("libGTASA.so");
    if (!pGameLib) return;

    InitUDP();

    uintptr_t symFindPlayer = aml->GetSym(pGameLib, "_Z13FindPlayerPedi");
    if (symFindPlayer != 0) SET_TO(FindPlayerPed, symFindPlayer);

    uintptr_t symPedPool = aml->GetSym(pGameLib, "_ZN6CPools11ms_pPedPoolE");
    if (symPedPool != 0) SET_TO(pPedPool, symPedPool);

    uintptr_t symProcess = aml->GetSym(pGameLib, "_ZN5CGame7ProcessEv");
    if (symProcess != 0) HOOK(ProcessGame, symProcess);
}
